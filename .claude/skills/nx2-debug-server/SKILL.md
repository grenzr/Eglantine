---
name: nx2-debug-server
description: "Use when asking a running NX2 game questions without relaunching: screenshots, live shader rejects, frame captures, guest/GPU memory reads, injected input, log tail. Also covers the shader catalogue (tools/nx2/catalog) workflow."
version: 1.0.0
author: Eglantine contributors
license: MIT
---

# NX2 debug server, MCP adapter and shader catalogue

Full reference: `docs/nx2/debug-mcp.mdx`, `tools/nx2/catalog/README.md`.

## Rules

- Only talk to an emulator the user launched with the debug server enabled (Qt setting **Start Debug Session Automatically** / `mcp_debug_server`, or `EDEN_NX2_DEBUG_SERVER`) or one you started via `lab_ctl.py launch --max-seconds`. Never start or stop the user's emulator.
- Prefer live switches and tools (`nvn_switches`, `nvn_draw_skip`, `nvn_draw_dump`, `capture_frame`, `reject_shaders`) over asking for a relaunch. Do not ask for a restart when a live switch can test the hypothesis; the user works interactively and restarts lose state. Restart only when the knob is env-only, and name the exact env var and what it tests.
- Restore every hash you reject, every `nvn_draw_skip` and `nvn_switches` change, every injected input and every memory write before finishing.
- `reject_shaders` and `nvn_draw_skip` work on the user's game without asking first. Do not wait for a decision: say in one line what will look wrong while it runs (missing objects, sky colour through walls), then go on. The adapter watches `presents` after each change and undoes a change that stalls a presenting game; each live change is in the ledger (`changes`, `restore_all`).
- `write_memory` needs `EDEN_NX2_DEBUG_WRITE=1` on the emulator; leave it off unless needed.

## Access

Two MCP servers are registered in `.mcp.json` and enabled in `.claude/settings.json`; they complement each other:

- `eglantine` (HTTP, 127.0.0.1:6544, built into the emulator, PR #421): emulator-wide. Boot/pause/stop games, event timeline (logs, crashes, unimplemented service commands), IPC/SVC trace, memory watch, GDB breakpoints, GPU profile, routes, A/B tests. Needs the server enabled (Tools > MCP Server or `--mcp`); input and memory writes need Allow Writes. Client: `tools/mcp/scripts/mcp.py`.
- `nx2-debug` (stdio adapter to the loopback debug server on 6545): rendering and shaders. `capture_frame`, live `reject_shaders` by key/hash, `read_gpu_memory`, frame-exact `input_sequence`. Starts from the Qt setting **Tools → MCP Server → Start Debug Session Automatically** (`mcp_debug_server`, default port 6545) or `EDEN_NX2_DEBUG_SERVER`.

Use `eglantine` to start the game and watch its behaviour, `nx2-debug` to bisect shaders and inspect frames. Tool names overlap (status, screenshot, read_memory) but are namespaced per server. Prefer one input source at a time.

The debug server starts when the game boots, not when the app launches. When the Qt setting is on, `EDEN_NX2_DEBUG_SERVER` is absent from the process environment; that does not mean the server is off. Before claiming it is unavailable, check `ss -ltnp | grep 6545` and the log line `Debug server listening on 127.0.0.1:6545` after the game boots.

`nx2-debug` runs `python3 -I tools/nx2/debug_mcp.py`, which connects to `EDEN_NX2_DEBUG_SERVER` (default `127.0.0.1:6545`). It reconnects after a game restart. If the MCP tools are unavailable, use one-shot calls:

```sh
python3 -I tools/nx2/debug_mcp.py --call '{"method":"status"}'
python3 -I tools/nx2/debug_mcp.py --call '{"method":"screenshot","params":{"height":1080}}' --out shot.png
python3 -I tools/nx2/debug_mcp.py --call '{"method":"reject_shaders","params":{"hashes":["<hex16>"]}}'
python3 -I tools/nx2/debug_mcp.py --call '{"method":"reject_shaders","params":{"hashes":["<hex16>"],"reject":false}}'  # restore
python3 -I tools/nx2/debug_mcp.py --call '{"method":"reject_shaders"}'  # no hashes: list rejected
python3 -I tools/nx2/debug_mcp.py --call '{"method":"capture_frame","params":{"buffers":true}}'
```

Hashes and keys must be all 16 hex digits.

## Tools

| Tool | Use |
|---|---|
| `status` | title, program id, fps, paused, rejected hashes |
| `screenshot` | PNG of next presented frame |
| `log_tail`, `log_filter` | new log lines; change filter live |
| `capture_frame` | frame dump now (`sampled`, `buffers` options); `index` builds contact sheet |
| `capture_image` | one PNG of a capture made this session |
| `reject_shaders` | reject/restore programs by native key or shader hash |
| `astc_fusion` | query or toggle ASTC-to-BC fusion live |
| `flame_graph` | Linux CPU flame graph of the running game: `record` (1-60 s, default 10), rolling `start` / `grab` / `stop` / `state`; read-only, no ledger entry |
| `read_memory`, `search_memory`, `read_gpu_memory` | guest/GPU memory (<= 64 KiB per read) |
| `write_memory` | debug-write guest memory (`EDEN_NX2_DEBUG_WRITE=1`); restore previous bytes |
| `input`, `input_sequence` | buttons/sticks for exact numbers of presented frames |
| `sample` | profiler (Windows only) |
| `changes` | list live changes still held for this game run |
| `restore_all` | undo every live change, newest first, reporting failures |
| `nvn_stats` | VTX-HLE health from the log; `presents` is live |

Limits: `reject_shaders` does nothing on VTX-HLE (use `nvn_draw_skip`). On VTX-HLE `nvn_draw_dump` shows guest texture descriptors and CPU guest bytes, not the host image the draw bound (scaled twin or overlap-resolved storage), so zero bytes there do not prove the pass sampled zeros; check the `capture_frame` `pass` entries. Mirror-backed pools (`read_gpu_memory` reports `backing mirror`) can also read as zeros in `nvn_draw_dump`'s guest bytes; `capture_frame` with `buffers: true` gives the bytes the GPU actually binds (`source: mirror`). On VTX-HLE `capture_frame` gives `present.png` (window picture, tone-mapped), a `present` entry with the raw guest image (`.raw.zst`, PNG, min/max/mean), `pass` colour/depth/stencil targets per render-target group, compute storage images (named `dispatch` entries), `sampled` textures when asked (`tic` and `sampled_tics` are NVN texture IDs; BC stand-ins keep host blocks plus a decoded PNG) and the frame's draw census (`pipeline` rows with `hashes`, unnamed `dispatch` rows); per-pipeline `pipeline` entries with a `draw` carry NVN stage hashes plus native `keys` (catalogue keys); `buffers` adds `draw_args`, `launch` and `buffer` entries copied from the buffer the GPU reads (`source`, `timing: pass_end` for draws, so pass-written storage shows post-pass bytes); `index` works, and `read_gpu_memory` reads the guest memory behind the NVN pools (virtual pools resolved and split at mapping ends), so un-written-back GPU writes are not visible; on the emulated GPU it writes GPU-modified data back first. `screenshot` works with the window hidden; a timed-out one is withdrawn. The adapter only resends read-only requests after a dropped connection. Wait at least 1 s after `nvn_draw_skip` / `nvn_switches` changes before sampling: the replay can sit ~30 submissions behind event waits, and a `screenshot` spans several presented frames. fps and input follow Switch 2 presents; one request at a time; no pause or frame step.

## When presents stop (freeze or hang)

A fixed frame with `game_fps: 0.0` is not automatically a host deadlock. Re-read the timeline/log after the stall before concluding that: a guest panic is often logged seconds later as `Userspace PANIC`, `svcBreak`, `SetTerminateResult`, or `Emulation thread abandoned`. `report_list` only has data when `reporting_services` was on before the run. For a user-driven session, `python3 -I tools/nx2/session_watch.py --out DIR --no-pause` records the timeline; read `timeline.jsonl` after the stall.

## Bisecting a visual bug

Keep the camera still and compare downscaled or blurred screenshots (or a known-good reference), not raw per-pixel differences: dithering/noise changes pixels frame to frame.

- **Emulated GPU:** `references/emulated-gpu-bisect.md` (live `reject_shaders` by key/hash; restore every reject).
- **VTX-HLE (live switches, no relaunch):**
  1. `capture_frame` to find the pass and draw ordinals (`pass` entries, `pipeline` entries with `draw`, `shaders`, `keys`).
  2. `nvn_draws` lists distinct pipelines by stage hash; `nvn_draw_skip` skips by any stage hash. `first`/`count` count only matching draws; to skip a range of global draw ordinals from `capture_frame` (`first_draw`), pass every pipeline's stage hashes (≤256) so every draw matches.
  3. Halve the matching range until the artifact disappears; restore with `{"action":"clear"}`.
  4. `nvn_switches` A/Bs replay caches and stale-data hypotheses live (`mirror_hash_always`, `tex_hash_always`, `ubo_mirror`, `state_cache`, ...); `{"action":"clear"}` restores. Wait ≥1 s after changes.
  5. `nvn_draw_dump` gives bindings, depth state and guest bytes; `capture_frame {"buffers":true}` gives the bytes the GPU reads. Record the program in the catalogue.

## Keys vs hashes

- `key`: native program key, hash of the game's code, same in every build. Shader dump names, lab, `ablate.txt`.
- `hash`: shader hash of the lowered code; changes when that program's lowering changes. Frame dump `shaders`, `reject_shaders`.
- Both work in `reject_shaders` and `EDEN_NX2_REJECT_HASH`.

## Shader catalogue

`tools/nx2/catalog/<program id>.json` (one per game, Ocarina of Time = `0400486024DEC000`). Entries: key, hash, stage, object, group, how, notes, source, updated. Names, stages and short notes only; no shader code, textures or dumps.

The shader lab keeps a local copy (`EDEN_NX2_CATALOG_DIR`; default `%APPDATA%/eglantine/nx2-catalog` on Windows and `$XDG_DATA_HOME/eglantine/nx2-catalog` on Linux) and merges the repo copy at start.

```sh
python3 -I tools/nx2/catalog.py find <key or hash>
python3 -I tools/nx2/catalog.py show --title <id>
python3 -I tools/nx2/catalog.py add --title <id> --key <k> [--hash <h>] --object "..." --how "..."
python3 -I tools/nx2/catalog.py status   # before every commit; exit 1 = local has more
python3 -I tools/nx2/catalog.py merge    # then commit tools/nx2/catalog/*.json on its own:
                                         # "tools/nx2: catalogue: <game>: <n> programs"
```

`merge` only adds/updates; never delete entries from the repo copy. Look a program up with `find` before investigating it from scratch.
