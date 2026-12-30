#!/usr/bin/env python3

# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-License-Identifier: GPL-3.0-or-later
"""MCP server (stdio) for Eglantine's in-process debug server (docs/nx2/debug-mcp.md).

Run eglantine.exe or eden-cli.exe with --set EDEN_NX2_DEBUG_SERVER=127.0.0.1:6545, then register this
script as a stdio MCP server for the agent:  py -I tools/nx2/debug_mcp.py [--server 127.0.0.1:6545]
or run one request from a shell:
  py -I tools/nx2/debug_mcp.py --call '{"method":"screenshot","params":{}}' --out shot.png

Standard library only. Each tool call is forwarded as one JSON line to the emulator, which may
be restarted between calls: the adapter reconnects on demand.
"""

import argparse
import atexit
import base64
import contextlib
import datetime
import importlib.util
import json
import os
import socket
import struct
import subprocess
import sys
import threading
import time
import uuid

PROTOCOL_VERSIONS = ("2025-06-18", "2025-03-26", "2024-11-05")
DEFAULT_SERVER = "127.0.0.1:6545"
HERE = os.path.dirname(os.path.abspath(__file__))
LEDGER_VERSION = 1
LEDGER_FILE = "debug-ledger.json"
LEDGER_ENV = "EDEN_NX2_DEBUG_LEDGER_DIR"
PRE_WINDOW_S = 0.25
SETTLE_S = 0.4
WATCH_RISE = 2
WATCH_TIMEOUT_S = 3.0
WATCH_POLL_S = 0.25
RECOVER_TIMEOUT_S = 3.0
RECOVER_POLL_S = 0.25
FREEZE_TOOLS = {"reject_shaders", "nvn_draw_skip", "nvn_switches", "astc_fusion"}
FLAME_STATUS_TIMEOUT_S = 2.0


def load_local_module(name, filename):
    if name in sys.modules:
        return sys.modules[name]
    spec = importlib.util.spec_from_file_location(name, os.path.join(HERE, filename))
    module = importlib.util.module_from_spec(spec)
    sys.modules[name] = module
    spec.loader.exec_module(module)
    return module


flame = load_local_module("flame", "flame.py")

BUTTONS = ["A", "B", "X", "Y", "L", "R", "ZL", "ZR", "Plus", "Minus", "Up", "Down", "Left", "Right",
           "StickL", "StickR"]
STICK = {"type": "array", "items": {"type": "number", "minimum": -1, "maximum": 1},
         "minItems": 2, "maxItems": 2, "description": "[x, y], up is +y"}

TOOLS = [
    {
        "name": "status",
        "description": "Game title, program id, build, renderer, paused state, 'presents' (guest "
                       "presents since the game booted: nx2:vi2 presents on the emulated GPU, "
                       "successful NVN window presents on VTX-HLE; not frames the window showed) "
                       "and fps over fps_window_ms from that counter, dump directory, live log "
                       "filter and the shader hashes rejected at runtime. 'vtx_hle': the game "
                       "booted on VTX-HLE (replay context created or NVN hooks running); "
                       "'vtx_hle_hooks': the NVN hooks are running; 'graphics_path': where "
                       "capture_frame and read_gpu_memory go now (vtx_hle, emulated or none); "
                       "'unrestored': live changes still held by the adapter's ledger for this "
                       "game run.",
        "inputSchema": {
            "type": "object",
            "properties": {"fps_window_ms": {"type": "integer", "minimum": 0, "maximum": 5000}},
        },
    },
    {
        "name": "screenshot",
        "description": "PNG of the next presented frame (16:9, default 720 lines), also while the "
                       "window is hidden or minimized. The emulated GPU renders the guest layers "
                       "with the window's scaling filter; VTX-HLE reads back the presented "
                       "picture. Fails when no frame is presented within timeout_s (paused or "
                       "loading; the request is then withdrawn) or when the renderer reports "
                       "that the readback failed.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "height": {"type": "integer", "minimum": 144, "maximum": 2160},
                "save": {"type": "boolean", "description": "Also write it into the dump directory."},
                "inline": {"type": "boolean",
                           "description": "Return the image (default true); false with save "
                                          "returns only the path."},
                "timeout_s": {"type": "integer", "minimum": 1, "maximum": 30},
            },
        },
    },
    {
        "name": "log_tail",
        "description": "Log lines kept in memory since the game booted. Without 'after', the newest "
                       "'limit' lines; with 'after' (the 'next' of an earlier call), the lines "
                       "logged since, oldest first. 'contains' keeps lines with that substring.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "after": {"type": "integer", "minimum": 0},
                "limit": {"type": "integer", "minimum": 1, "maximum": 5000},
                "contains": {"type": "string"},
            },
        },
    },
    {
        "name": "log_filter",
        "description": "Replaces the live log filter, e.g. '*:Info HW.GPU:Debug Shader:Debug'. "
                       "Returns the previous one. Lines filtered out are never logged.",
        "inputSchema": {
            "type": "object",
            "properties": {"filter": {"type": "string"}},
            "required": ["filter"],
        },
    },
    {
        "name": "capture_frame",
        "description": "EDEN_NX2_FRAME_DUMP for the next frame, now: every pass colour target, "
                       "dispatch storage image and the present source as PNG and .raw.zst, plus "
                       "manifest.jsonl. 'sampled' also reads back every sampled texture with its "
                       "sampler state; 'buffers' records every draw's and dispatch's uniform and "
                       "storage buffers (kind: buffer, buffer_<hash>.bin.zst) and dispatch group "
                       "counts (kind: launch). 'sampled_max_mib' lists larger sampled "
                       "textures (skipped: size) without reading them back, so the capture "
                       "stays under the 2 GiB cap. 'sampled_tics' filters sampled captures and "
                       "includes raw host BC mip levels and array layers for the listed descriptors. Returns "
                       "the directory, summary, entry counts and the first manifest entries. "
                       "'index' builds index.html with frame_dump_index.py. On VTX-HLE it saves "
                       "present.png (the window picture at guest crop size, tone-mapped), a "
                       "'present' entry with the guest image before upscaling, filtering and "
                       "tone mapping, every render-target group's colour, depth and stencil "
                       "targets (kind: pass) and compute storage images (kind: dispatch with a "
                       "name) as .raw.zst and PNG with min/max/mean (or 'skipped' with the "
                       "reason), and the frame's draw census as pipeline and unnamed dispatch "
                       "entries. 'sampled' reads back the bound level and layer of each sampled "
                       "texture (BC blocks with host_format and a decoded PNG); 'sampled_tics' "
                       "takes NVN texture IDs (handle bits 0-19) there and 'sampled_max_mib' "
                       "works as on the emulated GPU. Every VkPipeline's first draw is a pipeline "
                       "entry with a 'draw', NVN stage hashes ('shaders') and native program "
                       "keys ('keys'). 'buffers' adds draw_args per draw (NVN mode, counts, "
                       "instances, index and indirect arguments, attributes, streams) and "
                       "launch per dispatch (grid, block, shared memory, push constants), and "
                       "buffer entries with the bytes of each bound uniform, storage, vertex, "
                       "index and indirect range, copied from the buffer the GPU reads "
                       "('source': imported, mirror, shadow, uniform_snapshot, arena_copy, "
                       "staged, ...); draw buffers are copied at render pass end "
                       "('timing'). 'index' works on both paths.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "sampled": {"type": "boolean"},
                "buffers": {"type": "boolean"},
                "sampled_max_mib": {"type": "integer", "minimum": 0, "maximum": 65536},
                "sampled_tics": {"type": "array", "items": {"type": "integer", "minimum": 0}},
                "timeout_s": {"type": "integer", "minimum": 1, "maximum": 600},
                "manifest_lines": {"type": "integer", "minimum": 0, "maximum": 5000},
                "index": {"type": "boolean"},
            },
        },
    },
    {
        "name": "capture_image",
        "description": "One PNG of a capture made in this session, by entry name (the manifest "
                       "'name', without extension), e.g. '0042_pass007_d120-180_rt0'.",
        "inputSchema": {
            "type": "object",
            "properties": {"directory": {"type": "string"}, "name": {"type": "string"}},
            "required": ["directory", "name"],
        },
    },
    {
        "name": "reject_shaders",
        "description": "EDEN_NX2_REJECT_HASH at runtime: rejects (or with reject=false restores) "
                       "native programs by native program key (shader dump names) or shader hash "
                       "(frame dump 'shaders'); their cached pipelines are dropped at the next "
                       "frame end. With no hashes, lists the rejected ones. Emulated GPU path "
                       "only: under VTX-HLE it changes nothing and says so; use nvn_draw_skip.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "hashes": {"type": "array", "items": {"type": "string"}},
                "reject": {"type": "boolean"},
                "timeout_s": {"type": "integer", "minimum": 0, "maximum": 60},
                "watch": {"type": "boolean",
                          "description": "Watch presents after a change and undo a freeze "
                                         "(default true)."},
            },
        },
    },
    {
        "name": "astc_fusion",
        "description": "Query or switch ASTC-to-BC fusion in the emulated Vulkan GPU. Changes "
                       "apply at a frame boundary and mark eligible cached textures for "
                       "re-transcoding on next use. Omit 'enable' to query. Every answer has "
                       "supported, enabled (null when unknown), requested, applied, queued, "
                       "marked_for_refresh and graphics_path; 'note' says why nothing applied "
                       "(not Vulkan, VTX-HLE active, no frame within timeout_s so it stays "
                       "queued, or no GPU support).",
        "inputSchema": {
            "type": "object",
            "properties": {
                "enable": {"type": "boolean"},
                "timeout_s": {"type": "integer", "minimum": 1, "maximum": 60},
                "watch": {"type": "boolean",
                          "description": "Watch presents after a change and undo a freeze "
                                         "(default true)."},
            },
        },
    },
    {
        "name": "sample",
        "description": "Sampling profiler: pauses the named host threads about 1000 times a second "
                       "for the given seconds and returns where they were (self, self <- caller, "
                       "inclusive counts per function). Also writes the report and its folded "
                       "stacks to the dump directory ('file'). 'report' is cut to max_chars "
                       "(default 60000; 'truncated' and 'report_chars' say so). Windows only: "
                       "elsewhere it fails.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "threads": {"type": "string",
                            "description": "Comma separated thread names; default GPU,GPUBack "
                                           "on the emulated GPU, NvnReplay,NvnComplete,NvnEncode "
                                           "on VTX-HLE"},
                "seconds": {"type": "number", "minimum": 1, "maximum": 60},
                "max_chars": {"type": "integer", "minimum": 0, "maximum": 4000000},
            },
        },
    },
    {
        "name": "read_memory",
        "description": "Reads up to 64 KiB of the game's guest virtual memory, read only and "
                       "while it runs. 'as' formats it: hex (default), u32, u64 (hex strings) or "
                       "f32. An unmapped page fails with the first unmapped address. Addresses "
                       "are hex strings ('0x8012345000') or numbers.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "address": {"type": ["string", "integer"]},
                "size": {"type": "integer", "minimum": 1, "maximum": 65536},
                "as": {"type": "string", "enum": ["hex", "u32", "u64", "f32"]},
            },
            "required": ["address", "size"],
        },
    },
    {
        "name": "search_memory",
        "description": "Finds a byte pattern (hex pairs in memory order: little endian, so 1.0f "
                       "is '0000803f') in the mapped guest memory of the heap region (default) or "
                       "the whole address space, optionally narrowed by start and end. Returns up "
                       "to max_hits (at most 256) addresses; it stops after budget_ms and then "
                       "returns 'next', the start for the following call.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "pattern": {"type": "string"},
                "start": {"type": ["string", "integer"]},
                "end": {"type": ["string", "integer"]},
                "max_hits": {"type": "integer", "minimum": 1, "maximum": 256},
                "regions": {"type": "string", "enum": ["heap", "all"]},
                "budget_ms": {"type": "integer", "minimum": 1, "maximum": 10000},
            },
            "required": ["pattern"],
        },
    },
    {
        "name": "write_memory",
        "description": "For experiments only: writes 1 to 4096 bytes of the game's guest memory "
                       "and returns what was there before. Refused unless the emulator was "
                       "started with --set EDEN_NX2_DEBUG_WRITE=1 (status shows write_memory). Give "
                       "'hex' (byte pairs in memory order) or 'f32' (floats, little endian). "
                       "Restore the 'before' bytes when done.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "address": {"type": ["string", "integer"]},
                "hex": {"type": "string"},
                "f32": {"type": "array", "items": {"type": "number"}},
            },
            "required": ["address"],
        },
    },
    {
        "name": "read_gpu_memory",
        "description": "Reads up to 64 KiB of GPU virtual memory (e.g. query report and semaphore "
                       "buffers the game reads back) at the next frame end. On the emulated GPU "
                       "GPU-modified buffer, texture and query data in the range is written back "
                       "first, as for a guest CPU read; tries the bound channel's address space "
                       "first; 'as' as for read_memory. On VTX-HLE it resolves the NVN address "
                       "through the memory pools (virtual pools through their mappings, split at "
                       "mapping boundaries) and reads the guest memory behind them at the next "
                       "present; GPU writes not yet written back are not visible. Errors say "
                       "whether an address is outside every pool or an unmapped page of a "
                       "virtual pool.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "gpu_address": {"type": ["string", "integer"]},
                "size": {"type": "integer", "minimum": 1, "maximum": 65536},
                "as": {"type": "string", "enum": ["hex", "u32", "u64", "f32"]},
                "timeout_s": {"type": "integer", "minimum": 1, "maximum": 60},
            },
            "required": ["gpu_address", "size"],
        },
    },
    {
        "name": "input",
        "description": "Holds buttons and sticks on player 1 (or the handheld controller) for "
                       "'frames' presented frames from the next present on, then releases; returns "
                       "when done. Buttons are added to the owner's; a given stick replaces the "
                       "owner's. Fails and releases when frames stop (paused or loading) for "
                       "timeout_s (default frames / 20 + 10).",
        "inputSchema": {
            "type": "object",
            "properties": {**{
                "buttons": {"type": "array", "items": {"type": "string", "enum": BUTTONS}},
                "left_stick": STICK,
                "right_stick": STICK,
                "frames": {"type": "integer", "minimum": 1, "maximum": 36000},
            },
                           "timeout_s": {"type": "integer", "minimum": 1, "maximum": 900}},
            "required": ["frames"],
        },
    },
    {
        "name": "input_sequence",
        "description": "Runs input steps back to back, each for exactly its 'frames' presented "
                       "frames, so a camera pan or walk replays identically for an A/B test. A "
                       "step without buttons or sticks leaves the owner's input alone. At most "
                       "1000 steps and 36000 frames.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "steps": {"type": "array", "minItems": 1, "maxItems": 1000,
                          "items": {"type": "object", "properties": {
                "buttons": {"type": "array", "items": {"type": "string", "enum": BUTTONS}},
                "left_stick": STICK,
                "right_stick": STICK,
                "frames": {"type": "integer", "minimum": 1, "maximum": 36000},
            },
                                    "required": ["frames"]}},
                "timeout_s": {"type": "integer", "minimum": 1, "maximum": 900},
            },
            "required": ["steps"],
        },
    },
    {
        "name": "nvn_draws",
        "description": "VTX-HLE only. Distinct pipelines of the last recorded present: stage hashes "
                       "(vertex/fragment/task/mesh/..., the 16-hex-digit keys of shader dumps and "
                       "EDEN_NX2_NVN_ONLY_VS; 'hash' takes 1 to 16 hex digits), draw count, summed vertex/index count, primitive "
                       "mode, indexed/indirect/mesh, and for the first draw its vertex streams "
                       "(guest address, pool and offset, staged copy) and index range. Most draws "
                       "first, 'limit' rows (default 40); 'hash' keeps rows having that hash. Also "
                       "'dispatches': one row per compute program hash (the hash the gpuprof "
                       "report prints) with count, groups (summed x*y*z of the direct ones), "
                       "indirect (indirect dispatches) and skipped (dropped by nvn_draw_skip), "
                       "most dispatches first, same 'limit' and 'hash'. The first call arms the "
                       "census for 'arm_presents' presents (default 600) and waits up to 3 s for a "
                       "full frame.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "limit": {"type": "integer", "minimum": 1, "maximum": 2000},
                "hash": {"type": "string", "pattern": "^(0[xX])?[0-9a-fA-F]{1,16}$"},
                "arm_presents": {"type": "integer", "minimum": 1, "maximum": 100000},
            },
        },
    },
    {
        "name": "nvn_draw_skip",
        "description": "VTX-HLE only. Draws whose stage hashes (any stage) match the set are not "
                       "recorded, from the next draw on; no relaunch. 'action': get (default, "
                       "read only, refuses 'mode'), set (replaces the list; mode skip unless "
                       "given), add, remove (keep the current mode unless given), clear (also "
                       "resets mode to skip). 'hashes': stage hashes "
                       "as nvn_draws lists them. 'mode': skip (skip listed) or only (skip "
                       "every draw except those having a listed hash; an empty list in only mode "
                       "skips every draw). Compute dispatches whose compute hash (nvn_draws "
                       "'dispatches', gpuprof) is listed are skipped in both modes; only mode "
                       "never skips an unlisted dispatch. A skipped direct dispatch is recorded "
                       "with zero workgroups (its barriers stay), a skipped indirect one is not "
                       "recorded. 'first' and 'count' (set, add) narrow skip mode to the matching "
                       "draws numbered first..first+count-1 in each frame, counted from 0 (the "
                       "number nvn_draw_dump prints for each draw); without them every matching "
                       "draw is skipped. Returns the mode, set and range. Clear it when done; it "
                       "is also cleared when the game stops.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "action": {"type": "string", "enum": ["get", "set", "add", "remove", "clear"]},
                "hashes": {"type": "array", "items": {"type": "string", "pattern": "^(0[xX])?[0-9a-fA-F]{1,16}$"}, "maxItems": 256},
                "mode": {"type": "string", "enum": ["skip", "only"]},
                "first": {"type": "integer", "minimum": 0},
                "count": {"type": "integer", "minimum": 1},
                "watch": {"type": "boolean",
                          "description": "Watch presents after a change and undo a freeze "
                                         "(default true)."},
            },
        },
    },
    {
        "name": "nvn_switches",
        "description": "VTX-HLE only. Turns replay caches and shortcuts off or on in the running "
                       "game, no relaunch; the replay applies a change at the start of its next "
                       "command list. 'action': get (default), set, clear (every switch back to "
                       "the value the game started with). 'switches' (set): an object of name: "
                       "true | false | null (null = startup value). Names: vtx_mirror (vertex and "
                       "index ranges from read-only VRAM mirrors, EDEN_NX2_TRY_VTX_MIRROR), vtxcov "
                       "(in-pass mirror binds, EDEN_NX2_TRY_VTXCOV; needs vtx_mirror), "
                       "vertex_stage, index_stage (per-pass device-local copies), "
                       "mirror_hash_always (mirror pool pages are hashed at every use instead of "
                       "trusted by the page tracker; switching it on drops the trust of every "
                       "page), tex_hash_always (textures hashed at every check), "
                       "condition_prefetch (render conditions computed ahead), relax_depth_equal (depth func "
                       "EQUAL tested as LESS_OR_EQUAL, dynamic depth state only), ubo_mirror "
                       "(uniform ranges of imported pools served from VRAM mirrors; off binds "
                       "guest memory directly), ubo_snapshot_all (every bound uniform range copied "
                       "at submit, also pages the CPU has not written lately), mkw_lazy_raw (Mario Kart "
                       "World keeps mirror pages trusted after raw-global writes into split pools; off "
                       "drops that trust as for other titles), storage_snapshot (read-only storage "
                       "bindings up to 1 MiB copied at submit like uniforms), submit_hashes "
                       "(hash every bound uniform, storage, vertex and indexed-draw range at submit "
                       "so draw dumps can report CHANGED since submit), sync_replay (guest submit "
                       "waits until the replay has recorded that submission and read its guest "
                       "buffers; does not wait for GPU completion or parked event waits, 5 s timeout), "
                       "storage_mirror (read-only storage buffers of imported pools bind guest memory "
                       "directly instead of their VRAM mirror; writes still mirror), state_cache (off: "
                       "no state elision and no per-slot descriptor buffer cache), sync_gpu (guest "
                       "present waits up to 100 ms for GPU completion of the last submitted work). "
                       "Returns per switch "
                       "the override and the value the replay uses, and 'applied'. Cleared when "
                       "the game stops.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "action": {"type": "string", "enum": ["get", "set", "clear"]},
                "switches": {"type": "object",
                             "additionalProperties": {"type": ["boolean", "null"]}},
                "watch": {"type": "boolean",
                          "description": "Watch presents after a change and undo a freeze "
                                         "(default true)."},
            },
        },
    },
    {
        "name": "nvn_draw_dump",
        "description": "VTX-HLE only. Arms a dump of 'count' (default 1, max 512) recorded draws "
                       "from the start of the next frame having 'hash' in any stage, or dispatches of the compute program "
                       "'hash' (nvn_draws 'dispatches', gpuprof cs=), into one text file. A "
                       "dispatch section: group counts (indirect: the argument address and its "
                       "guest bytes), thread-group size, push constants. A draw section: vertex "
                       "input layout, each vertex stream's first 256 vertices (hex, and 32-bit "
                       "float attributes of the first 32), the index range's min/max. Both then "
                       "list every descriptor binding: constant buffers (cN = uniform slot N-3; c0 "
                       "driver bank of a dispatch and c1 program constants as built by the replay, "
                       "game buffers up to 4 KiB), storage buffers (first 256 bytes, written flag) "
                       "with guest address, size and where the GPU reads them (imported, mirror "
                       "pool, VRAM mirror, device shadow, uniform snapshot, private copy with "
                       "inline updates), as 16-byte rows of hex, f32 and u32 the CPU sees when the "
                       "call is recorded (bytes of a VRAM copy the GPU wrote are not read back); "
                       "with submit_hashes on it also prints submit-time and replay-time hashes for "
                       "each binding, marked SAME or CHANGED since submit, plus the replay lag; "
                       "textures and images (handle, texture, guest address, format, size, view "
                       "type, sampler); raw global table state. Written to the dump directory; "
                       "waits up to wait_ms (default 3000) and returns the path and how many "
                       "sections were written. Without 'hash': the state of the last dump.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "hash": {"type": "string", "pattern": "^(0[xX])?[0-9a-fA-F]{1,16}$"},
                "count": {"type": "integer", "minimum": 1, "maximum": 512},
                "wait_ms": {"type": "integer", "minimum": 0, "maximum": 10000},
            },
        },
    },
    {
        "name": "nvn_stats",
        "description": "VTX-HLE health in one call, from the log: the latest '[nvn] memory:', "
                       "'[nvn] status:' and 'replay stage' heartbeat lines, the latest 'gpuprof 10 "
                       "s window' report and the latest storage census (its first census_lines "
                       "lines, default 12, 'storage_census_total' lines in all), as raw log "
                       "lines, which may be seconds old. 'presents' is the live guest present "
                       "counter (as status), 'vtx_hle' whether the NVN hooks run, 'log_lines' "
                       "the lines searched.",
        "inputSchema": {
            "type": "object",
            "properties": {"census_lines": {"type": "integer", "minimum": 0, "maximum": 200}},
        },
    },
    {
        "name": "flame_graph",
        "description": "CPU flame graph of the running game on Linux, attached read-only to "
                       "the emulator that owns this debug server port (perf record -p; never "
                       "pauses, freezes or changes the game and adds no ledger entry). 'action' "
                       "is required: record attaches for 'seconds' (default 10, 1 to 60), "
                       "builds the report and returns the compact result; start begins a "
                       "background rolling recording that keeps roughly the last "
                       "'keep_seconds' (default 30, 1 to 120) with bounded disk use, ends by "
                       "itself when the game exits, when the adapter exits or after "
                       "'max_minutes' (default 30), and keeps the adapter answering other "
                       "tools; grab returns the compact result for the last kept seconds and "
                       "leaves the rolling recording running; stop ends it and removes its "
                       "temporary files; state reports whether one is running, since when and "
                       "its disk use. The result has directory, absolute paths flame_html and "
                       "summary_json, fps, frame_ms and cpu_ms_per_frame (all threads "
                       "together) when the debug server answered, "
                       "waiting_pct, the top 8 modules, busiest threads, top 15 functions by "
                       "own and by total time (plumbing hidden, optional thread and module "
                       "filters) and warnings (few samples, lost samples, wrong build). "
                       "Needs the profiling binary with line tables; errors say whether perf "
                       "or line tables are missing, no game runs, or a recording is already "
                       "active.",
        "inputSchema": {
            "type": "object",
            "properties": {
                "action": {"type": "string",
                           "enum": ["record", "start", "grab", "stop", "state"]},
                "seconds": {"type": "integer", "minimum": 1, "maximum": 60, "default": 10},
                "keep_seconds": {"type": "integer", "minimum": 1, "maximum": 120,
                                 "default": 30},
                "max_minutes": {"type": "integer", "minimum": 1, "default": 30},
                "thread": {"type": "string"},
                "module": {"type": "string"},
            },
            "required": ["action"],
        },
    },
    {
        "name": "changes",
        "description": "Lists the adapter's ledger of live changes still held for the running "
                       "game: each entry has tool, changed arguments, original value, exact "
                       "restore calls, time and an uncertain flag for a lost reply. Entries "
                       "disappear when their tool call restores the original value and when a "
                       "new game run starts.",
        "inputSchema": {"type": "object", "properties": {}},
    },
    {
        "name": "restore_all",
        "description": "Undoes every live change in the ledger, newest first, by its recorded "
                       "restore calls. Reports each result and keeps entries whose restore "
                       "failed. Entries whose restore succeeded are removed.",
        "inputSchema": {"type": "object", "properties": {}},
    },
]

TOOL_NAMES = {tool["name"] for tool in TOOLS}

READ_ONLY = {"status", "log_tail", "read_memory", "search_memory", "read_gpu_memory", "nvn_stats",
             "nvn_draws"}


def retry_safe(method, params):
    """Whether sending the request twice cannot do anything twice."""
    if method in READ_ONLY:
        return True
    if method == "screenshot":
        return not params.get("save", False)
    if method in ("nvn_draw_skip", "nvn_switches"):
        return params.get("action", "get") == "get"
    if method == "nvn_draw_dump":
        return "hash" not in params
    if method == "reject_shaders":
        return not params.get("hashes")
    if method == "astc_fusion":
        return params.get("enable") is None
    return False


class EmulatorError(Exception):
    pass


class MaybeApplied(EmulatorError):
    pass


def ledger_dir():
    env = os.environ.get(LEDGER_ENV)
    if env:
        return os.path.expanduser(env)
    if os.name == "nt":
        base = os.environ.get("LOCALAPPDATA") or os.path.join(
            os.path.expanduser("~"), "AppData", "Local")
    else:
        base = os.environ.get("XDG_STATE_HOME") or os.path.join(
            os.path.expanduser("~"), ".local", "state")
    return os.path.join(base, "eglantine")


def canonical_hash(value):
    text = str(value).lower()
    return text[2:] if text.startswith("0x") else text


def same_run(stored, status, wall_now):
    for key in ("program_id", "title", "build", "scm_rev"):
        if stored.get(key) is not None and status.get(key) is not None \
                and stored[key] != status[key]:
            return False
    if status.get("powered_on") is False:
        return False
    presents = status.get("presents")
    if isinstance(stored.get("presents"), int) and isinstance(presents, int) \
            and presents < stored["presents"]:
        return False
    uptime = status.get("uptime_s")
    stored_uptime = stored.get("uptime_s")
    if isinstance(uptime, (int, float)) and isinstance(stored_uptime, (int, float)) \
            and uptime + 1.0 < stored_uptime:
        return False
    if isinstance(uptime, (int, float)) and isinstance(stored_uptime, (int, float)) \
            and stored.get("boot_wall") is not None:
        if uptime > stored_uptime + 0.01 \
                and abs((wall_now - uptime) - stored["boot_wall"]) > 2.0:
            return False
    return True


def run_record(status, wall_now):
    uptime = status.get("uptime_s")
    return {
        "program_id": status.get("program_id"),
        "title": status.get("title"),
        "build": status.get("build"),
        "scm_rev": status.get("scm_rev"),
        "presents": status.get("presents"),
        "uptime_s": uptime,
        "boot_wall": wall_now - uptime if isinstance(uptime, (int, float)) else None,
    }


def empty_ledger():
    return {"version": LEDGER_VERSION, "run": None, "entries": []}


class Ledger:
    """One JSON file shared by adapter processes, locked and replaced atomically."""

    def __init__(self, state_dir=None):
        self.directory = os.path.abspath(os.path.expanduser(state_dir or ledger_dir()))
        self.path = os.path.join(self.directory, LEDGER_FILE)
        self.lock_path = self.path + ".lock"

    @contextlib.contextmanager
    def locked(self):
        os.makedirs(self.directory, exist_ok=True)
        descriptor = os.open(self.lock_path, os.O_RDWR | os.O_CREAT, 0o600)
        try:
            if os.name == "nt":
                import msvcrt
                if os.fstat(descriptor).st_size == 0:
                    os.write(descriptor, b"\0")
                os.lseek(descriptor, 0, os.SEEK_SET)
                while True:
                    try:
                        msvcrt.locking(descriptor, msvcrt.LK_LOCK, 1)
                        break
                    except OSError:
                        continue
                try:
                    yield
                finally:
                    os.lseek(descriptor, 0, os.SEEK_SET)
                    msvcrt.locking(descriptor, msvcrt.LK_UNLCK, 1)
            else:
                import fcntl
                fcntl.flock(descriptor, fcntl.LOCK_EX)
                try:
                    yield
                finally:
                    fcntl.flock(descriptor, fcntl.LOCK_UN)
        finally:
            os.close(descriptor)

    def _load(self):
        try:
            with open(self.path, "r", encoding="utf-8") as file:
                data = json.load(file)
        except (FileNotFoundError, ValueError):
            return empty_ledger()
        if not isinstance(data, dict):
            return empty_ledger()
        data.setdefault("version", LEDGER_VERSION)
        data.setdefault("run", None)
        if not isinstance(data.get("entries"), list):
            data["entries"] = []
        return data

    def _save(self, data):
        temporary = f"{self.path}.tmp.{os.getpid()}.{threading.get_ident()}.{uuid.uuid4().hex[:8]}"
        try:
            with open(temporary, "w", encoding="utf-8") as file:
                json.dump(data, file, indent=1, sort_keys=True)
                file.write("\n")
                file.flush()
                os.fsync(file.fileno())
            os.replace(temporary, self.path)
        finally:
            if os.path.exists(temporary):
                try:
                    os.unlink(temporary)
                except OSError:
                    pass

    def snapshot(self):
        with self.locked():
            return self._load()

    def entries_for(self, status, wall_now=None):
        wall_now = time.time() if wall_now is None else wall_now
        with self.locked():
            data = self._load()
            entries = data.get("entries", [])
            if not entries:
                return []
            run = data.get("run")
            if not run or not same_run(run, status, wall_now):
                data["entries"] = []
                data["run"] = run_record(status, wall_now)
                self._save(data)
                return []
            return entries

    def update(self, mutate):
        with self.locked():
            data = self._load()
            result = mutate(data)
            self._save(data)
            return result

    def remove(self, entry_id):
        with self.locked():
            data = self._load()
            entries = data.get("entries", [])
            kept = [entry for entry in entries if entry.get("id") != entry_id]
            if len(kept) != len(entries):
                data["entries"] = kept
                self._save(data)
                return True
            return False


def is_change(name, params):
    if name == "reject_shaders":
        return bool(params.get("hashes"))
    if name in ("nvn_draw_skip", "nvn_switches"):
        return params.get("action", "get") != "get"
    if name == "astc_fusion":
        return params.get("enable") is not None
    return name in ("log_filter", "write_memory")


def is_restore_hint(name, params):
    if name == "reject_shaders":
        return params.get("reject", True) is False
    if name in ("nvn_draw_skip", "nvn_switches"):
        return params.get("action") == "clear"
    return False


class Emulator:
    """One JSON line per request to the debug server, reconnecting when the game restarted."""

    def __init__(self, address):
        host, _, port = address.rpartition(":")
        self.host = host.strip("[]") or "127.0.0.1"
        self.port = int(port)
        self.sock = None
        self.buffer = b""
        self.next_id = 1

    def close(self):
        if self.sock is not None:
            self.sock.close()
        self.sock = None
        self.buffer = b""

    def drop_if_closed(self):
        """Forgets a connection the emulator closed (it restarted) before a request is sent."""
        if self.sock is None:
            return
        try:
            self.sock.setblocking(False)
            try:
                peek = self.sock.recv(1, socket.MSG_PEEK)
            finally:
                self.sock.setblocking(True)
        except (BlockingIOError, InterruptedError):
            return
        except OSError:
            self.close()
            return
        if not peek:
            self.close()

    def call(self, method, params, timeout):
        for attempt in (0, 1):
            sent = False
            try:
                self.drop_if_closed()
                if self.sock is None:
                    self.sock = socket.create_connection((self.host, self.port), timeout=5)
                self.sock.settimeout(timeout)
                request_id = self.next_id
                self.next_id += 1
                line = json.dumps({"id": request_id, "method": method, "params": params})
                sent = True
                self.sock.sendall(line.encode() + b"\n")
                while b"\n" not in self.buffer:
                    chunk = self.sock.recv(1 << 20)
                    if not chunk:
                        raise ConnectionResetError("the emulator closed the connection")
                    self.buffer += chunk
                raw, _, self.buffer = self.buffer.partition(b"\n")
                response = json.loads(raw)
                break
            except (ConnectionRefusedError, socket.timeout) as error:
                self.close()
                if isinstance(error, socket.timeout):
                    if sent and not retry_safe(method, params):
                        raise MaybeApplied(
                            f"no answer within {timeout} s; {method} may have run already: "
                            "check its effect (status, log_tail) before calling it again"
                        ) from error
                    raise EmulatorError(f"no answer within {timeout} s") from error
                raise EmulatorError(
                    f"nothing listens on {self.host}:{self.port}: start Eglantine with "
                    f"--set EDEN_NX2_DEBUG_SERVER={self.host}:{self.port} and boot a game") from error
            except OSError as error:
                self.close()
                if sent and not retry_safe(method, params):
                    raise MaybeApplied(
                        f"{error}; {method} was not sent again because it may have run already: "
                        "check its effect (status, log_tail) before calling it again") from error
                if attempt == 1:
                    raise EmulatorError(str(error)) from error
        if "error" in response:
            raise EmulatorError(response["error"])
        return response.get("result")


def default_timeout(name, params):
    """The emulator's own timeout_s default, so the adapter waits at least as long."""
    if name == "capture_frame":
        return 120
    if name == "sample":
        return int(params.get("seconds", 10)) + 90
    if name in ("input", "input_sequence"):
        steps = params.get("steps", []) if name == "input_sequence" else [params]
        return sum(int(step.get("frames", 0)) for step in steps) // 20 + 10
    if name == "nvn_draw_dump":
        return int(params.get("wait_ms", 3000)) // 1000 + 5
    return 5


def text(value):
    return {"type": "text", "text": value if isinstance(value, str) else json.dumps(value, indent=1)}


class Adapter:
    def __init__(self, emulator, ledger=None, clock=None, sleep=None, wall_clock=None,
                 ledger_dir=None, flame_api=None):
        self.emulator = emulator
        self.captures = set()
        self.ledger = ledger or Ledger(ledger_dir)
        self.clock = clock or time.monotonic
        self.sleep = sleep or time.sleep
        self.wall_clock = wall_clock or time.time
        self.flame_api = flame_api or flame
        self.flame_rolling = None
        self._flame_record_active = False
        self._flame_lock = threading.RLock()
        self._flame_atexit = False

    def _flame_address(self):
        return f"{self.emulator.host}:{self.emulator.port}"

    def _flame_status(self):
        status_emulator = Emulator(self._flame_address())
        try:
            result = status_emulator.call(
                "status", {"fps_window_ms": 0}, FLAME_STATUS_TIMEOUT_S)
            answered_at = time.monotonic()
            presents = result.get("presents")
            graphics_path = result.get("graphics_path")
            return {
                "available": True,
                "presents": presents if isinstance(presents, int)
                and not isinstance(presents, bool) else None,
                "graphics_path": graphics_path if isinstance(graphics_path, str) else None,
                "note": "debug server answered",
                "monotonic": answered_at,
            }
        except (EmulatorError, OSError, ValueError) as error:
            return {
                "available": False,
                "presents": None,
                "graphics_path": None,
                "note": f"debug server did not answer: {error}",
                "monotonic": time.monotonic(),
            }
        finally:
            status_emulator.close()

    @staticmethod
    def _flame_number(arguments, key, default, minimum=None, maximum=None):
        value = arguments.get(key, default)
        if isinstance(value, bool) or not isinstance(value, (int, float)):
            raise EmulatorError(f"{key} must be a number")
        number = float(value)
        if minimum is not None and number < minimum:
            raise EmulatorError(f"{key} must be at least {minimum}")
        if maximum is not None and number > maximum:
            raise EmulatorError(f"{key} must be at most {maximum}")
        return number

    def _flame_arguments(self, arguments):
        if not isinstance(arguments, dict):
            raise EmulatorError("flame_graph arguments must be an object")
        action = arguments.get("action")
        if action not in ("record", "start", "grab", "stop", "state"):
            raise EmulatorError(
                "flame_graph action must be record, start, grab, stop or state")
        seconds = self._flame_number(arguments, "seconds", 10.0, 1.0, 60.0)
        keep = self._flame_number(
            arguments, "keep_seconds", flame.DEFAULT_KEEP_SECONDS, 1.0,
            flame.MAX_KEEP_SECONDS)
        if int(keep) != keep:
            raise EmulatorError("keep_seconds must be an integer")
        max_minutes = self._flame_number(
            arguments, "max_minutes", flame.DEFAULT_MAX_MINUTES, 1.0)
        thread = arguments.get("thread")
        module = arguments.get("module")
        if thread is not None and not isinstance(thread, str):
            raise EmulatorError("thread must be a string")
        if module is not None and not isinstance(module, str):
            raise EmulatorError("module must be a string")
        return action, seconds, int(keep), max_minutes, thread, module

    def _flame_raise(self, error):
        if isinstance(error, EmulatorError):
            raise error
        raise EmulatorError(str(error)) from error

    def _flame_record(self, arguments):
        action, seconds, keep, max_minutes, thread, module = self._flame_arguments(arguments)
        if action == "state":
            return self._flame_state()
        if action == "stop":
            return self._flame_stop()
        if action == "grab":
            return self._flame_grab(thread, module)
        with self._flame_lock:
            rolling = self.flame_rolling
            if rolling is not None and rolling.state().get("running"):
                raise EmulatorError(
                    "two recordings at once are not supported: a rolling recording is "
                    "already running; call flame_graph action stop first")
            if rolling is not None:
                self.flame_rolling = None
                self._flame_unregister_atexit()
            if self._flame_record_active:
                raise EmulatorError(
                    "two recordings at once are not supported: another flame recording is "
                    "running")
            if action == "record":
                self._flame_record_active = True
            else:
                try:
                    recorder = self.flame_api.start_rolling_recording(
                        keep_seconds=keep, max_minutes=max_minutes,
                        debug_address=self._flame_address(),
                        status_provider=self._flame_status)
                except (flame.FlameError, OSError, ValueError) as error:
                    self._flame_raise(error)
                self.flame_rolling = recorder
                self._flame_register_atexit()
                return recorder.state()
        try:
            recorded = self.flame_api.record_flame(
                seconds, debug_address=self._flame_address(),
                status_provider=self._flame_status)
            analysis = self.flame_api.report_recording(recorded["directory"])
            return self.flame_api.compact_report(
                analysis.summary, thread=thread, module=module)
        except (flame.FlameError, OSError, ValueError) as error:
            self._flame_raise(error)
        finally:
            with self._flame_lock:
                self._flame_record_active = False

    def _flame_state(self):
        with self._flame_lock:
            recorder = self.flame_rolling
            if recorder is None:
                return {"running": False, "since": None, "disk_bytes": 0, "disk_mb": 0.0}
            state = recorder.state()
            if not state.get("running"):
                self.flame_rolling = None
                self._flame_unregister_atexit()
            return state

    def _flame_stop(self):
        with self._flame_lock:
            recorder = self.flame_rolling
            if recorder is None:
                return {"running": False, "since": None, "disk_bytes": 0, "disk_mb": 0.0,
                        "stopped": False}
            self.flame_rolling = None
            self._flame_unregister_atexit()
        try:
            return recorder.stop()
        except (flame.FlameError, OSError) as error:
            self._flame_raise(error)

    def _flame_grab(self, thread, module):
        with self._flame_lock:
            recorder = self.flame_rolling
        if recorder is None:
            raise EmulatorError(
                "no rolling recording is running; call flame_graph action start first")
        try:
            result = recorder.grab(thread=thread, module=module)
        except (flame.FlameError, OSError, ValueError) as error:
            self._flame_raise(error)
        if not recorder.state().get("running"):
            with self._flame_lock:
                if self.flame_rolling is recorder:
                    self.flame_rolling = None
                    self._flame_unregister_atexit()
        return result

    def _flame_register_atexit(self):
        if not self._flame_atexit:
            atexit.register(self.close)
            self._flame_atexit = True

    def _flame_unregister_atexit(self):
        if self._flame_atexit:
            atexit.unregister(self.close)
            self._flame_atexit = False

    def flame_graph(self, arguments):
        return self._flame_record(arguments)

    def close(self):
        with self._flame_lock:
            recorder = self.flame_rolling
            self.flame_rolling = None
            self._flame_unregister_atexit()
        if recorder is not None:
            try:
                recorder.close()
            except (OSError, subprocess.SubprocessError):
                pass

    def _timeout(self, name, params):
        return max(int(params.get("timeout_s", default_timeout(name, params))), 1) + 30

    def _fetch_status(self):
        return self.emulator.call("status", {"fps_window_ms": 0}, 15)

    def _fetch_presents(self):
        result = self._fetch_status()
        presents = result.get("presents")
        if not isinstance(presents, (int, float)):
            raise EmulatorError("status carries no presents count")
        return presents

    @staticmethod
    def _skip_state(state):
        return {"mode": state.get("mode", "skip"),
                "hashes": sorted(canonical_hash(value) for value in state.get("hashes", [])),
                "first": state.get("first", 0),
                "count": state.get("count")}

    @staticmethod
    def _switches_state(result):
        switches = result.get("switches", {})
        if not isinstance(switches, dict):
            return {}
        return {name: info.get("override") if isinstance(info, dict) else info
                for name, info in switches.items()}

    @staticmethod
    def _write_hex(params):
        if "f32" in params:
            data = b"".join(struct.pack("<f", float(value)) for value in params.get("f32") or [])
            return data.hex()
        return str(params.get("hex", "")).lower()

    def _read_original(self, name, params, status_before):
        if name == "log_filter":
            return status_before.get("log_filter", "")
        if name == "reject_shaders":
            result = self.emulator.call("reject_shaders", {}, self._timeout(name, {}))
            return sorted(canonical_hash(value) for value in result.get("rejected", []))
        if name == "nvn_draw_skip":
            result = self.emulator.call("nvn_draw_skip", {"action": "get"},
                                        self._timeout(name, {"action": "get"}))
            return self._skip_state(result)
        if name == "nvn_switches":
            result = self.emulator.call("nvn_switches", {"action": "get"},
                                        self._timeout(name, {"action": "get"}))
            return self._switches_state(result)
        if name == "astc_fusion":
            result = self.emulator.call("astc_fusion", {}, self._timeout(name, {}))
            return result.get("enabled")
        if name == "write_memory":
            data = self._write_hex(params)
            size = len(data) // 2
            if size < 1 or size > 4096:
                raise EmulatorError("write 1 to 4096 bytes")
            query = {"address": params["address"], "size": size, "as": "hex"}
            result = self.emulator.call("read_memory", query, self._timeout("read_memory", query))
            return str(result.get("hex", "")).lower()
        return None

    def _state_after(self, name, params, result, original):
        if name == "reject_shaders":
            if "rejected" not in result:
                return original
            return sorted(canonical_hash(value) for value in result.get("rejected", []))
        if name == "nvn_draw_skip":
            if "mode" not in result or "hashes" not in result:
                return original
            return self._skip_state(result)
        if name == "nvn_switches":
            if "switches" not in result:
                return original
            return self._switches_state(result)
        if name == "astc_fusion":
            if result.get("applied"):
                return result.get("enabled")
            if result.get("queued"):
                return result.get("requested")
            return original
        if name == "log_filter":
            return result.get("filter", params.get("filter"))
        if name == "write_memory":
            return self._write_hex(params)
        return original

    @staticmethod
    def _restore_calls(name, params, original, after):
        if name == "reject_shaders":
            original = original or []
            after = after or []
            added = [value for value in after if value not in original]
            removed = [value for value in original if value not in after]
            calls = []
            if added:
                calls.append({"method": "reject_shaders",
                              "params": {"hashes": added, "reject": False}})
            if removed:
                calls.append({"method": "reject_shaders",
                              "params": {"hashes": removed, "reject": True}})
            return calls
        if name == "nvn_draw_skip":
            state = original or {"mode": "skip", "hashes": [], "first": 0, "count": None}
            restore = {"action": "set", "hashes": list(state.get("hashes", [])),
                       "mode": state.get("mode", "skip")}
            if state.get("count") is not None:
                restore["first"] = state.get("first", 0)
                restore["count"] = state["count"]
            return [{"method": name, "params": restore}]
        if name == "nvn_switches":
            overrides = original or {}
            if not any(value is not None for value in overrides.values()):
                restore = {"action": "clear"}
            else:
                restore = {"action": "set", "switches": dict(overrides)}
            return [{"method": name, "params": restore}]
        if name == "astc_fusion":
            enable = original if isinstance(original, bool) else False
            return [{"method": name, "params": {"enable": enable}}]
        if name == "log_filter":
            return [{"method": name, "params": {"filter": original}}]
        if name == "write_memory":
            return [{"method": name,
                     "params": {"address": params["address"], "hex": original}}]
        return []

    def _uncertain_restore_calls(self, name, params, original):
        if name == "reject_shaders":
            original = original or []
            hashes = sorted({canonical_hash(value) for value in params.get("hashes", [])})
            if params.get("reject", True):
                added = [value for value in hashes if value not in original]
                return [{"method": name, "params": {"hashes": added, "reject": False}}] \
                    if added else []
            removed = [value for value in hashes if value in original]
            return [{"method": name, "params": {"hashes": removed, "reject": True}}] \
                if removed else []
        return self._restore_calls(name, params, original, original)

    @staticmethod
    def _time_text(wall_now):
        return datetime.datetime.fromtimestamp(
            wall_now, datetime.timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")

    def _record_change(self, status_before, status_wall, name, params, original, after,
                       restore):
        wall_now = self.wall_clock()
        stamp = self._time_text(wall_now)

        def same_target(entry):
            return entry.get("tool") == name and (
                name != "write_memory"
                or entry["changed"].get("address") == params.get("address"))

        def mutate(data):
            run = data.get("run")
            if not run or not same_run(run, status_before, status_wall):
                data["entries"] = []
                data["run"] = run_record(status_before, status_wall)
            entries = data["entries"]
            match = None
            for index, entry in enumerate(entries):
                if same_target(entry) and entry.get("original") == after:
                    match = index
                    break
            if match is not None:
                data["entries"] = [entry for index, entry in enumerate(entries)
                                   if not (index >= match and same_target(entry))]
                return None
            entry = {"id": uuid.uuid4().hex[:12], "tool": name, "changed": params,
                     "original": original, "after": after, "restore": restore,
                     "time": stamp, "uncertain": False}
            entries.append(entry)
            return entry["id"]

        return self.ledger.update(mutate)

    def _record_uncertain(self, status_before, status_wall, name, params, original, restore):
        wall_now = self.wall_clock()
        stamp = self._time_text(wall_now)

        def mutate(data):
            run = data.get("run")
            if not run or not same_run(run, status_before, status_wall):
                data["entries"] = []
                data["run"] = run_record(status_before, status_wall)
            entry = {"id": uuid.uuid4().hex[:12], "tool": name, "changed": params,
                     "original": original, "after": None, "restore": restore,
                     "time": stamp, "uncertain": True}
            data["entries"].append(entry)
            return entry["id"]

        return self.ledger.update(mutate)

    def _invoke_restore(self, calls):
        errors = []
        for call in calls:
            method = call["method"]
            params = dict(call.get("params") or {})
            try:
                self.emulator.call(method, params, self._timeout(method, params))
            except (EmulatorError, KeyError) as error:
                errors.append(f"{method}: {error}")
        if errors:
            raise EmulatorError("; ".join(errors))

    def _read_presents(self, fallback):
        try:
            return self._fetch_presents()
        except EmulatorError:
            return fallback

    def _check_freeze(self, entry_id, restore, baseline, rising):
        watch = {"presents_before": baseline, "presents_after": baseline,
                 "frozen": False, "undone": False, "recovered": False}
        if not rising:
            watch["presents_after"] = self._read_presents(baseline)
            return watch
        self.sleep(SETTLE_S)
        settled = last = self._read_presents(baseline)
        healthy = False
        deadline = self.clock() + WATCH_TIMEOUT_S
        while self.clock() < deadline:
            remaining = deadline - self.clock()
            self.sleep(min(WATCH_POLL_S, max(remaining, 0.0)))
            last = self._read_presents(last)
            if last - settled >= WATCH_RISE:
                healthy = True
                break
        watch["presents_after"] = last
        if healthy:
            return watch
        watch["frozen"] = True
        try:
            self._invoke_restore(restore)
        except EmulatorError as error:
            watch["undo_error"] = str(error)
            return watch
        watch["undone"] = True
        self.ledger.remove(entry_id)
        recovered = False
        recovered_presents = last
        current = self._read_presents(last)
        if current > last:
            recovered = True
            recovered_presents = current
        else:
            deadline = self.clock() + RECOVER_TIMEOUT_S
            while self.clock() < deadline:
                remaining = deadline - self.clock()
                self.sleep(min(RECOVER_POLL_S, max(remaining, 0.0)))
                current = self._read_presents(recovered_presents)
                if current > last:
                    recovered = True
                    recovered_presents = current
                    break
        watch["recovered"] = recovered
        if recovered:
            watch["presents_recovered"] = recovered_presents
        return watch

    def _attach_unrestored(self, result):
        result["unrestored"] = self.ledger.entries_for(result, self.wall_clock())
        return result

    def changes(self):
        entries = self.ledger.snapshot().get("entries", [])
        if entries:
            try:
                status = self._fetch_status()
            except EmulatorError:
                status = None
            if status is not None:
                entries = self.ledger.entries_for(status, self.wall_clock())
        return {"count": len(entries), "entries": entries, "unrestored": entries}

    def restore_all(self, arguments):
        entries = self.ledger.snapshot().get("entries", [])
        if entries:
            status = self._fetch_status()
            entries = self.ledger.entries_for(status, self.wall_clock())
        results = []
        restored = failed = 0
        for entry in reversed(entries):
            calls = entry.get("restore") or []
            try:
                if not calls and not entry.get("uncertain"):
                    raise EmulatorError("no restore call recorded")
                if calls:
                    self._invoke_restore(calls)
            except EmulatorError as error:
                failed += 1
                results.append({"id": entry.get("id"), "tool": entry.get("tool"),
                                "restored": False, "error": str(error)})
            else:
                restored += 1
                self.ledger.remove(entry.get("id"))
                results.append({"id": entry.get("id"), "tool": entry.get("tool"),
                                "restored": True})
        remaining = self.ledger.snapshot().get("entries", [])
        return {"restored": restored, "failed": failed, "results": results,
                "remaining": remaining, "count": len(remaining)}

    def run(self, name, arguments):
        """Runs one tool; returns its result and the PNG it produced, if any."""
        if name not in TOOL_NAMES:
            raise EmulatorError(f"unknown tool {name}")
        if name == "capture_image":
            return self.capture_image(arguments)
        if name == "flame_graph":
            return self.flame_graph(arguments), None
        if name == "changes":
            return self.changes(), None
        if name == "restore_all":
            return self.restore_all(arguments), None
        params = dict(arguments)
        watch = params.pop("watch", True) is not False
        index = params.pop("index", False)
        timeout = self._timeout(name, params)
        changing = is_change(name, params)
        restore_hint = is_restore_hint(name, params)
        status_before = original = None
        status_wall = None
        baseline = None
        rising = False
        if changing:
            status_before = self._fetch_status()
            status_wall = self.wall_clock()
            original = self._read_original(name, params, status_before)
            if watch and name in FREEZE_TOOLS and not restore_hint:
                try:
                    before = self._fetch_presents()
                    self.sleep(PRE_WINDOW_S)
                    baseline = self._fetch_presents()
                    rising = baseline > before
                except EmulatorError:
                    baseline = None
        try:
            result = self.emulator.call(name, params, timeout)
        except MaybeApplied as error:
            if changing:
                restore = self._uncertain_restore_calls(name, params, original)
                self._record_uncertain(status_before, status_wall, name, params, original,
                                       restore)
            raise
        if name == "status":
            result = self._attach_unrestored(result)
        if changing:
            after = self._state_after(name, params, result, original)
            if after != original:
                restore = self._restore_calls(name, params, original, after)
                entry_id = self._record_change(status_before, status_wall, name, params,
                                               original, after, restore)
                if entry_id is not None and watch and name in FREEZE_TOOLS \
                        and not restore_hint and baseline is not None:
                    result["watch"] = self._check_freeze(entry_id, restore, baseline, rising)
        if name == "screenshot":
            png = result.pop("png_base64", None)
            return result, base64.b64decode(png) if png else None
        if name == "capture_frame":
            self.captures.add(os.path.realpath(result["directory"]))
            if index:
                result["index"] = self.build_index(result["directory"])
        return result, None

    def call_tool(self, name, arguments):
        result, png = self.run(name, arguments)
        content = [text(result)]
        if png is not None:
            content.insert(0, {"type": "image", "data": base64.b64encode(png).decode(),
                               "mimeType": "image/png"})
        return content

    def build_index(self, directory):
        script = os.path.join(HERE, "frame_dump_index.py")
        done = subprocess.run([sys.executable, "-I", script, directory], capture_output=True,
                              text=True, timeout=600)
        if done.returncode != 0:
            return f"frame_dump_index.py failed: {done.stderr.strip()[-2000:]}"
        return os.path.join(directory, "index.html")

    def capture_image(self, arguments):
        directory = os.path.realpath(arguments["directory"])
        if directory not in self.captures:
            raise EmulatorError("not a capture made in this session; run capture_frame first")
        path = os.path.realpath(os.path.join(directory, arguments["name"] + ".png"))
        if os.path.dirname(path) != directory or not os.path.isfile(path):
            raise EmulatorError(f"no image {arguments['name']}.png in {directory}")
        with open(path, "rb") as file:
            return {"path": path}, file.read()

    def handle(self, message):
        """Returns the response to one JSON-RPC message, or None for a notification."""
        method = message.get("method")
        if "id" not in message:
            return None
        reply = {"jsonrpc": "2.0", "id": message["id"]}
        params = message.get("params") or {}
        if method == "initialize":
            wanted = params.get("protocolVersion")
            reply["result"] = {
                "protocolVersion": wanted if wanted in PROTOCOL_VERSIONS else PROTOCOL_VERSIONS[0],
                "capabilities": {"tools": {}},
                "serverInfo": {"name": "eglantine-debug", "version": "1"},
            }
        elif method == "ping":
            reply["result"] = {}
        elif method == "tools/list":
            reply["result"] = {"tools": TOOLS}
        elif method == "tools/call":
            try:
                content = self.call_tool(params.get("name"), params.get("arguments") or {})
                reply["result"] = {"content": content, "isError": False}
            except (EmulatorError, KeyError, ValueError) as error:
                message_text = f"missing argument {error}" if isinstance(error, KeyError) else str(error)
                reply["result"] = {"content": [text(message_text)], "isError": True}
        else:
            reply["error"] = {"code": -32601, "message": f"method not found: {method}"}
        return reply


def serve(adapter, stdin, stdout):
    try:
        for line in stdin:
            if not line.strip():
                continue
            try:
                message = json.loads(line)
            except ValueError:
                response = {"jsonrpc": "2.0", "id": None,
                            "error": {"code": -32700, "message": "parse error"}}
            else:
                response = adapter.handle(message)
            if response is not None:
                stdout.write(json.dumps(response) + "\n")
                stdout.flush()
    finally:
        close = getattr(adapter, "close", None)
        if close is not None:
            close()


def call_once(adapter, request_text, out, stdout):
    """--call: one request, its JSON result on stdout, its PNG (if any) saved to `out`."""
    try:
        request = json.loads(request_text)
        result, png = adapter.run(request["method"], request.get("params") or {})
    except (EmulatorError, KeyError, ValueError, TypeError, AttributeError) as error:
        message = f"missing {error} in the request" if isinstance(error, KeyError) else str(error)
        stdout.write(json.dumps({"error": message}) + "\n")
        return 1
    if png is not None:
        if out:
            with open(out, "wb") as file:
                file.write(png)
            result["png"] = os.path.abspath(out).replace("\\", "/")
        else:
            result["png"] = "not saved: pass --out <path>"
    stdout.write(json.dumps(result, indent=1) + "\n")
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--server", default=os.environ.get("EDEN_NX2_DEBUG_SERVER", DEFAULT_SERVER),
                        help="host:port of EDEN_NX2_DEBUG_SERVER (default: that variable, else "
                             f"{DEFAULT_SERVER})")
    parser.add_argument("--call", metavar="JSON",
                        help='run one request and exit, e.g. \'{"method":"screenshot","params":{}}\'')
    parser.add_argument("--out", metavar="PNG", help="with --call: where to save the PNG")
    args = parser.parse_args()
    adapter = Adapter(Emulator(args.server))
    try:
        if args.call is not None:
            sys.exit(call_once(adapter, args.call, args.out, sys.stdout))
        serve(adapter, sys.stdin, sys.stdout)
    finally:
        adapter.close()


if __name__ == "__main__":
    main()
