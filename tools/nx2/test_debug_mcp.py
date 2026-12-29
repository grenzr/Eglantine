#!/usr/bin/env python3

# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-License-Identifier: GPL-3.0-or-later

import base64
import io
import json
import os
from pathlib import Path
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import unittest
from unittest import mock

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

import debug_mcp  # noqa: E402

PNG_BYTES = b"\x89PNG fake"
PNG = base64.b64encode(PNG_BYTES).decode()


SWITCH_NAMES = [
    "vtx_mirror", "vtxcov", "vertex_stage", "index_stage", "mirror_hash_always",
    "tex_hash_always", "condition_prefetch", "relax_depth_equal", "ubo_mirror",
    "ubo_snapshot_all", "mkw_lazy_raw", "storage_snapshot", "submit_hashes", "sync_replay",
    "storage_mirror", "state_cache", "sync_gpu",
]


def setUpModule():
    state = tempfile.TemporaryDirectory()
    unittest.addModuleCleanup(state.cleanup)
    patch = mock.patch.dict(os.environ, {"XDG_STATE_HOME": state.name})
    patch.start()
    unittest.addModuleCleanup(patch.stop)


class FakeClock:
    def __init__(self):
        self.now = 0.0

    def time(self):
        return self.now

    def sleep(self, seconds):
        self.now += seconds


def canon_hash(value):
    text = str(value).lower()
    return text[2:] if text.startswith("0x") else text


class FakeEmulator:
    """The debug server's wire protocol: one JSON request line, one JSON response line."""

    def __init__(self, capture_dir, clock=None):
        self.clock = clock or FakeClock()
        self.clock_origin = self.clock.time()
        self.listener = socket.socket()
        self.listener.bind(("127.0.0.1", 0))
        self.listener.listen()
        self.port = self.listener.getsockname()[1]
        self.capture_dir = capture_dir
        self.capture_extra = {}
        self.requests = []
        self.drop_next = 0
        self.drop_when = None
        self.fail_restore = None
        self.status_fields = {"title": "Test", "program_id": "0100000000000000",
                              "build": "test", "scm_rev": "abc"}
        self.present_base = 3
        self.present_rate = 0.0
        self.boot = 100.0
        self.frozen = False
        self.frozen_presents = None
        self.freeze_on = None
        self.freeze_delay = 0
        self.thaw_on = None
        self.stay_frozen = False
        self.rejected = set()
        self.skip = {"mode": "skip", "hashes": [], "first": 0, "count": None}
        self.switch_overrides = {name: None for name in SWITCH_NAMES}
        self.switch_defaults = {name: name in ("vtx_mirror", "vtxcov", "vertex_stage",
                                               "index_stage") for name in SWITCH_NAMES}
        self.astc_enabled = True
        self.filter = "*:Info"
        self.write_enabled = False
        self.memory = {}
        self.lock = threading.RLock()
        threading.Thread(target=self.serve, daemon=True).start()

    def raw_presents(self):
        return self.present_base + int((self.clock.time() - self.clock_origin) *
                                       self.present_rate)

    def presents(self):
        if self.frozen and self.frozen_presents is not None:
            return min(self.raw_presents(), self.frozen_presents)
        return self.raw_presents()

    def after_change(self, method, params):
        if self.freeze_on and self.freeze_on(method, params):
            if not self.frozen:
                self.frozen_presents = self.raw_presents() + self.freeze_delay
                self.frozen = True
        elif self.thaw_on and self.thaw_on(method, params):
            if not self.stay_frozen:
                self.frozen = False
                self.frozen_presents = None

    def key(self, address):
        return str(address)

    def memory_hex(self, address, size):
        value = self.memory.get(self.key(address))
        if value is None:
            value = "0000803f" if size == 4 else "00" * size
        return value[:size * 2]

    def answer(self, request):
        method = request["method"]
        params = request.get("params") or {}
        if method == "status":
            result = {"title": "Test", "presents": self.presents(),
                      "fps": 0.0 if self.frozen else self.present_rate,
                      "uptime_s": self.boot + (self.clock.time() - self.clock_origin),
                      "log_filter": self.filter, "write_memory": self.write_enabled}
            result.update(self.status_fields)
            return {"result": result}
        if method == "screenshot":
            return {"result": {"width": 1280, "height": 720, "png_base64": PNG}}
        if method == "capture_frame":
            return {"result": {"directory": self.capture_dir, "entries_total": 1,
                               **self.capture_extra}}
        if method == "log_filter":
            previous = self.filter
            self.filter = params["filter"]
            return {"result": {"previous": previous, "filter": self.filter}}
        if method == "reject_shaders":
            hashes = params.get("hashes", [])
            if hashes:
                reject = params.get("reject", True)
                for value in hashes:
                    if reject:
                        self.rejected.add(canon_hash(value))
                    else:
                        self.rejected.discard(canon_hash(value))
            return {"result": {"rejected": sorted(self.rejected), "applied": True}}
        if method == "astc_fusion":
            enable = params.get("enable")
            if enable is not None:
                if not isinstance(enable, bool):
                    return {"error": "enable must be true or false (omit it to query)"}
                self.astc_enabled = enable
            return {"result": {"supported": True, "enabled": self.astc_enabled,
                               "requested": enable, "applied": enable is not None,
                               "queued": False, "marked_for_refresh": 0,
                               "graphics_path": "emulated"}}
        if method == "read_memory":
            size = params.get("size", 4)
            return {"result": {"address": params["address"],
                               "hex": self.memory_hex(params["address"], size)}}
        if method == "read_gpu_memory":
            return {"error": "GPU address 0x5000 is not mapped"}
        if method == "write_memory":
            if not self.write_enabled:
                return {"error": "write_memory is off: start the emulator with "
                                 "EDEN_NX2_DEBUG_WRITE=1 to allow it"}
            address = params["address"]
            if "f32" in params:
                data = b"".join(struct.pack("<f", float(value))
                                for value in params.get("f32") or [])
            else:
                try:
                    data = bytes.fromhex(params.get("hex", ""))
                except ValueError:
                    return {"error": "bad hex"}
            if len(data) < 1 or len(data) > 4096:
                return {"error": "write 1 to 4096 bytes"}
            size = len(data)
            before = self.memory_hex(address, size)
            self.memory[self.key(address)] = data.hex()
            return {"result": {"address": address, "size": size, "before": before}}
        if method == "nvn_draw_skip":
            action = params.get("action", "get")
            if action == "clear":
                self.skip = {"mode": "skip", "hashes": [], "first": 0, "count": None}
            elif action == "get":
                pass
            elif action in ("set", "add", "remove"):
                given = [canon_hash(value) for value in params.get("hashes", [])]
                if action == "set":
                    self.skip["hashes"] = sorted(set(given))
                    self.skip["mode"] = "skip"
                elif action == "add":
                    self.skip["hashes"] = sorted(set(self.skip["hashes"]) | set(given))
                else:
                    self.skip["hashes"] = [value for value in self.skip["hashes"]
                                           if value not in set(given)]
                if params.get("mode"):
                    self.skip["mode"] = params["mode"]
                if action in ("set", "add"):
                    self.skip["first"] = params.get("first", 0)
                    self.skip["count"] = params.get("count")
            else:
                return {"error": f"action \"{action}\": want get, set, add, remove or clear"}
            return {"result": {**self.skip, "hashes": list(self.skip["hashes"])}}
        if method == "nvn_switches":
            action = params.get("action", "get")
            if action == "clear":
                self.switch_overrides = {name: None for name in SWITCH_NAMES}
            elif action == "set":
                for name, value in params.get("switches", {}).items():
                    if name not in self.switch_overrides:
                        return {"error": f"unknown switch \"{name}\""}
                    if value is None:
                        self.switch_overrides[name] = None
                    elif isinstance(value, bool):
                        self.switch_overrides[name] = value
                    else:
                        return {"error": f"switch \"{name}\": want true, false or null"}
            elif action != "get":
                return {"error": f"action \"{action}\": want get, set or clear"}
            return {"result": {
                "switches": {
                    name: {"override": self.switch_overrides[name],
                           "value": (self.switch_overrides[name]
                                     if self.switch_overrides[name] is not None
                                     else self.switch_defaults[name])}
                    for name in SWITCH_NAMES},
                "applied": True}}
        if method == "nvn_draw_dump":
            return {"result": {"hash": params["hash"], "kind": "dispatch",
                               "count": params.get("count", 1),
                               "written": params.get("count", 1),
                               "path": "dumps/nvn-dispatch-dump-fd1176a6c7fe62ce-p7.txt"}}
        if method in ("input", "input_sequence"):
            return {"result": {"controller": "player1", "frames": 3}}
        return {"error": f"unknown method \"{method}\""}

    def serve(self):
        while True:
            try:
                connection, _ = self.listener.accept()
            except OSError:
                return
            threading.Thread(target=self.handle_connection, args=(connection,),
                             daemon=True).start()

    def handle_connection(self, connection):
        with connection, connection.makefile("rwb") as stream:
            for line in stream:
                request = json.loads(line)
                with self.lock:
                    self.requests.append(request)
                    if self.drop_next > 0:
                        self.drop_next -= 1
                        break
                    if self.drop_when and self.drop_when(request):
                        break
                    if self.fail_restore and self.fail_restore(request["method"],
                                                              request.get("params") or {}):
                        response = {"id": request["id"], "error": "restore failed"}
                    else:
                        response = {"id": request["id"], **self.answer(request)}
                        if "result" in response:
                            self.after_change(request["method"], request.get("params") or {})
                    stream.write(json.dumps(response).encode() + b"\n")
                    stream.flush()

    def close(self):
        self.listener.close()

INDEX_SCRIPT = os.path.join(HERE, "frame_dump_index.py")

EMULATED_MANIFEST = [
    {"kind": "frame", "frame": 61, "seconds": 12.5},
    {"name": "0000_pass000_d0-4_rt0_A8B8G8R8_UNORM_64x32_10000", "kind": "pass", "pass": 0,
     "first_draw": 0, "draw_count": 4, "slot": 0, "format": "A8B8G8R8_UNORM", "width": 64,
     "height": 32, "depth": 1, "level": 0, "layer": 0, "gpu_addr": "0x10000",
     "raw": "0000_pass000.raw.zst", "png": "0000_pass000.png", "min": [0.0], "max": [1.0]},
    {"kind": "pipeline", "pass": 0, "draw": 0, "shaders": ["0123456789abcdef"],
     "handle": "0x1", "build": "cached"},
    {"kind": "draw_args", "pass": 0, "draw": 0, "topology": 4, "indexed": False},
    {"kind": "buffer", "pass": 0, "draw": 0, "hash": "00", "raw": "buffer_00.bin.zst"},
    {"name": "0001_present_A8B8G8R8_UNORM_64x32_10000", "kind": "present", "after_draws": 4,
     "format": "A8B8G8R8_UNORM", "width": 64, "height": 32, "gpu_addr": "0x10000",
     "raw": "0001_present.raw.zst", "png": None},
    {"kind": "summary", "images": 2, "passes": 1, "draws": 4, "dispatches": 0, "bytes": 4096,
     "truncated": False},
]

VTX_HLE_MANIFEST = [
    {"kind": "frame", "frame": 812, "seconds": 40.25, "vtx_hle": True, "image": "present.png",
     "width": 1280, "height": 720},
    {"name": "0000_present_A8B8G8R8_UNORM_1280x720_8000000", "kind": "present", "after_draws": 9,
     "format": "A8B8G8R8_UNORM", "width": 1280, "height": 720, "depth": 1, "level": 0,
     "layer": 0, "gpu_addr": "0x8000000", "rescaled": False, "depth_encoding": 0,
     "crop": {"x": 0, "y": 0, "width": 1280, "height": 720},
     "raw": "0000_present_A8B8G8R8_UNORM_1280x720_8000000.raw.zst",
     "png": "0000_present_A8B8G8R8_UNORM_1280x720_8000000.png", "preview": "raw",
     "presentation_png": "present.png", "min": [0, 0, 0, 1], "max": [1, 1, 1, 1]},
    {"kind": "pipeline", "index": 0, "hashes": {"vertex": "00000000000000aa",
                                                "fragment": "00000000000000bb"},
     "draws": 9, "elements": 27, "mode": 4, "indexed": False, "indirect": False, "mesh": False,
     "skipped": 0, "first_count": 3, "first_streams": []},
    {"kind": "dispatch", "hash": "00000000000000cc", "count": 2, "groups": 64,
     "indirect": False, "skipped": 0},
    {"kind": "mystery", "value": 1},
    {"kind": "summary", "vtx_hle": True, "images": 1, "bytes": 2048, "passes": None,
     "truncated": False, "census_present": 811, "draws": 9, "skipped_draws": 0,
     "pipelines": 1, "dispatches": 2, "skipped_dispatches": 0, "dispatch_programs": 1},
]


def write_manifest(directory, entries, tail=""):
    with open(os.path.join(directory, "manifest.jsonl"), "w", encoding="utf-8") as file:
        file.write("".join(json.dumps(entry) + "\n" for entry in entries) + tail)


class FrameDumpIndexTest(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()

    def tearDown(self):
        self.temp.cleanup()

    def index(self, entries, tail=""):
        write_manifest(self.temp.name, entries, tail)
        done = subprocess.run([sys.executable, "-I", INDEX_SCRIPT, self.temp.name],
                              capture_output=True, text=True, timeout=60)
        self.assertEqual(done.returncode, 0, done.stderr)
        with open(os.path.join(self.temp.name, "index.html"), encoding="utf-8") as file:
            return done.stdout, file.read()

    def test_emulated_manifest_skips_entries_without_images(self):
        stdout, page = self.index(EMULATED_MANIFEST)
        self.assertIn("2 images, 0 census entries, 3 detail entries, 0 other entries", stdout)
        self.assertIn("0000_pass000.png", page)
        self.assertIn("present · after draw 4", page)
        self.assertIn("Pipelines (first draw of each) (1)", page)
        self.assertIn("Draw arguments (1)", page)
        self.assertIn("Buffers (1)", page)
        self.assertIn("buffer_00.bin.zst", page)
        self.assertNotIn("VTX-HLE", page)

    def test_vtx_hle_manifest_shows_present_entry_and_census(self):
        stdout, page = self.index(VTX_HLE_MANIFEST)
        self.assertIn("1 images, 2 census entries, 1 other entries", stdout)
        self.assertIn("frame 812 at 40.25 s", page)
        self.assertIn("? passes", page)
        self.assertIn("VTX-HLE pipeline census (1)", page)
        self.assertIn("vertex:00000000000000aa", page)
        self.assertIn("VTX-HLE dispatch census (1)", page)
        self.assertIn("mystery: 1", page)
        self.assertIn("present.png", page)
        self.assertIn("1280x720+0,0", page)

    def test_vtx_hle_manifest_shows_pass_sampled_and_dispatch_images(self):
        images = [
            {"name": "0000_pass000_d0-9_rt0_A8B8G8R8_UNORM_64x64_9000000", "kind": "pass",
             "pass": 0, "first_draw": 0, "draw_count": 9, "slot": 0,
             "shaders": ["00000000000000aa"], "format": "A8B8G8R8_UNORM", "width": 64,
             "height": 64, "depth": 1, "level": 0, "layer": 0, "gpu_addr": "0x9000000",
             "rescaled": False, "depth_encoding": 0,
             "raw": "0000_pass000_d0-9_rt0_A8B8G8R8_UNORM_64x64_9000000.raw.zst",
             "png": "0000_pass000_d0-9_rt0_A8B8G8R8_UNORM_64x64_9000000.png"},
            {"name": "0001_pass000_tex00_s1_tic7_ASTC_2D_4X4_UNORM_64x64_a000000",
             "kind": "sampled", "pass": 0, "draw": 3, "stage": 1, "tic": 7, "index": 0,
             "slot": 2, "format": "ASTC_2D_4X4_UNORM", "host_format": "BC7_UNORM",
             "preview": "decoded", "width": 64, "height": 64, "gpu_addr": "0xa000000",
             "raw": "0001_pass000_tex00_s1_tic7_ASTC_2D_4X4_UNORM_64x64_a000000.raw.zst",
             "png": "0001_pass000_tex00_s1_tic7_ASTC_2D_4X4_UNORM_64x64_a000000.png"},
            {"name": "0002_dispatch0000_00000000000000cc_img0_R32_FLOAT_8x8_b000000",
             "kind": "dispatch", "dispatch": 0, "after_draws": 9, "slot": 0,
             "shaders": ["00000000000000cc"], "format": "R32_FLOAT", "width": 8, "height": 8,
             "gpu_addr": "0xb000000", "skipped": "readback"},
        ]
        manifest = VTX_HLE_MANIFEST[:1] + images + VTX_HLE_MANIFEST[1:]
        stdout, page = self.index(manifest)
        self.assertIn("4 images, 2 census entries, 1 other entries", stdout)
        self.assertIn("pass 0 rt0 · draws 0+9", page)
        self.assertIn("pass 0 samples tic 7 (stage 1) · draw 3", page)
        self.assertIn("dispatch 0 img0 · after draw 9", page)
        self.assertIn("VTX-HLE dispatch census (1)", page)

    def test_vtx_hle_manifest_tables_draws_launches_and_buffers(self):
        details = [
            {"kind": "pipeline", "pass": 0, "draw": 0, "shaders": ["00000000000000aa"],
             "keys": ["000000000000beef"], "stages": ["vertex"], "handle": "0x10", "mesh": False},
            {"kind": "draw_args", "pass": 0, "draw": 0, "shaders": ["00000000000000aa"],
             "keys": ["000000000000beef"], "topology": 4, "indexed": True, "index_count": 36,
             "base_vertex": 0, "instance_count": 2, "indirect": "0x7000",
             "indirect_words_guest": [36, 2, 0, 0, 0]},
            {"kind": "launch", "dispatch": 0, "after_draws": 1, "shaders": ["00000000000000cc"],
             "keys": [""], "grid": [4, 1, 1], "block": [64, 1, 1], "shared_memory": 0},
            {"kind": "buffer", "pass": 0, "draw": 0, "stage": 0, "stage_name": "vertex",
             "type": "uniform", "index": 0, "gpu_addr": "0x9000", "size": 256,
             "bound_size": 256, "source": "uniform_snapshot", "timing": "pass_end",
             "hash": "0000000000000001", "raw": "buffer_0000000000000001.bin.zst"},
            {"kind": "buffer", "pass": 0, "draw": 0, "type": "storage", "index": 1,
             "source": "dummy", "skipped": "unbound"},
        ]
        manifest = VTX_HLE_MANIFEST[:-1] + details + [
            dict(VTX_HLE_MANIFEST[-1], buffers=1, buffer_files=1)]
        stdout, page = self.index(manifest)
        self.assertIn("1 images, 2 census entries, 5 detail entries, 1 other entries", stdout)
        self.assertIn("VTX-HLE pipeline census (1)", page)
        self.assertIn("Pipelines (first draw of each) (1)", page)
        self.assertIn("000000000000beef", page)
        self.assertIn("36 indices, base vertex 0", page)
        self.assertIn("Dispatch launches (1)", page)
        self.assertIn("Buffers (2)", page)
        self.assertIn("uniform_snapshot (pass_end)", page)
        self.assertIn("skipped: unbound", page)
        self.assertIn("1 buffers", page)

    def test_unfinished_vtx_hle_manifest_without_summary(self):
        _, page = self.index(VTX_HLE_MANIFEST[:2], tail="{not json\n")
        self.assertIn("no summary line", page)


class FakeFlameRecorder:
    def __init__(self):
        self.running = True
        self.closed = False
        self.stopped = False
        self.grabs = []
        self.state_calls = 0

    def state(self):
        self.state_calls += 1
        if self.running:
            return {"running": True, "since": "2026-01-01T00:00:00",
                    "since_seconds": 12.5, "disk_bytes": 2048, "disk_mb": 0.002,
                    "game_pid": 1234, "keep_seconds": 30, "max_minutes": 30,
                    "directory": "/tmp/rolling"}
        return {"running": False, "since": None, "disk_bytes": 0, "disk_mb": 0.0}

    def stop(self):
        self.stopped = True
        was_running = self.running
        self.running = False
        result = self.state()
        result["stopped"] = was_running
        return result

    def grab(self, thread=None, module=None):
        self.grabs.append((thread, module))
        return {"directory": "/tmp/grab", "thread": thread, "module": module,
                "flame_html": "/tmp/grab/flame.html",
                "summary_json": "/tmp/grab/summary.json"}

    def close(self):
        self.closed = True
        self.running = False


class FakeFlameApi:
    DEFAULT_KEEP_SECONDS = 30
    MAX_KEEP_SECONDS = 120
    DEFAULT_MAX_MINUTES = 30

    def __init__(self):
        self.recorders = []
        self.start_calls = []
        self.record_calls = []
        self.report_calls = []
        self.compact_calls = []
        self.start_error = None
        self.record_error = None

    @property
    def recorder(self):
        return self.recorders[-1] if self.recorders else None

    def start_rolling_recording(self, **kwargs):
        if self.start_error is not None:
            raise self.start_error
        self.start_calls.append(kwargs)
        recorder = FakeFlameRecorder()
        self.recorders.append(recorder)
        return recorder

    def record_flame(self, seconds, **kwargs):
        if self.record_error is not None:
            raise self.record_error
        self.record_calls.append((seconds, kwargs))
        return {"directory": "/tmp/fake-recording"}

    def report_recording(self, directory):
        self.report_calls.append(directory)
        summary = {"directory": directory, "marker": "summary"}
        return type("FakeAnalysis", (), {"summary": summary})()

    def compact_report(self, summary, thread=None, module=None):
        self.compact_calls.append((summary, thread, module))
        return {"ok": True, "directory": summary["directory"],
                "thread": thread, "module": module}


class AdapterTest(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.capture_dir = os.path.join(self.temp.name, "capture-1")
        os.mkdir(self.capture_dir)
        with open(os.path.join(self.capture_dir, "0001_present.png"), "wb") as file:
            file.write(b"\x89PNG present")
        self.ledger_dir = os.path.join(self.temp.name, "ledger")
        self.clock = FakeClock()
        self.fake = FakeEmulator(self.capture_dir, self.clock)
        self.adapter = debug_mcp.Adapter(debug_mcp.Emulator(f"127.0.0.1:{self.fake.port}"),
                                         ledger_dir=self.ledger_dir, clock=self.clock.time,
                                         sleep=self.clock.sleep, wall_clock=self.clock.time)

    def tearDown(self):
        self.adapter.emulator.close()
        self.fake.close()
        self.temp.cleanup()

    def env(self):
        return {**os.environ, debug_mcp.LEDGER_ENV: self.ledger_dir}

    def result(self, reply):
        self.assertFalse(reply["isError"], reply["content"][0]["text"])
        return json.loads(reply["content"][0]["text"])


    def call(self, name, arguments=None):
        reply = self.adapter.handle({"jsonrpc": "2.0", "id": 1, "method": "tools/call",
                                     "params": {"name": name, "arguments": arguments or {}}})
        return reply["result"]

    def test_initialize_and_list(self):
        reply = self.adapter.handle({"jsonrpc": "2.0", "id": 0, "method": "initialize",
                                     "params": {"protocolVersion": "2025-03-26"}})
        self.assertEqual(reply["result"]["protocolVersion"], "2025-03-26")
        self.assertIn("tools", reply["result"]["capabilities"])
        newer = self.adapter.handle({"id": 0, "method": "initialize",
                                     "params": {"protocolVersion": "2099-01-01"}})
        self.assertEqual(newer["result"]["protocolVersion"], debug_mcp.PROTOCOL_VERSIONS[0])
        self.assertIsNone(self.adapter.handle({"method": "notifications/initialized"}))
        names = [tool["name"] for tool in self.adapter.handle({"id": 2, "method": "tools/list"})
                 ["result"]["tools"]]
        self.assertEqual(names, ["status", "screenshot", "log_tail", "log_filter", "capture_frame",
                                 "capture_image", "reject_shaders", "astc_fusion",
                                 "sample", "read_memory", "search_memory", "write_memory",
                                 "read_gpu_memory", "input", "input_sequence", "nvn_draws",
                                 "nvn_draw_skip", "nvn_switches", "nvn_draw_dump", "nvn_stats",
                                 "flame_graph", "changes", "restore_all"])
        draws = next(tool for tool in debug_mcp.TOOLS if tool["name"] == "nvn_draws")
        self.assertEqual(draws["inputSchema"]["properties"]["limit"]["maximum"], 2000)
        self.assertEqual(self.adapter.handle({"id": 3, "method": "bogus"})["error"]["code"], -32601)

    def test_status_is_forwarded(self):
        result = self.call("status", {"fps_window_ms": 0})
        self.assertFalse(result["isError"])
        self.assertEqual(json.loads(result["content"][0]["text"])["title"], "Test")
        self.assertEqual(self.fake.requests[-1]["params"], {"fps_window_ms": 0})

    def test_astc_fusion_query_and_disable_are_forwarded(self):
        for params, enabled in (({}, True), ({"enable": False, "timeout_s": 3}, False)):
            result = self.call("astc_fusion", params)
            self.assertFalse(result["isError"])
            self.assertEqual(json.loads(result["content"][0]["text"])["enabled"], enabled)
            sent = [request for request in self.fake.requests
                    if request["method"] == "astc_fusion" and request["params"] == params]
            self.assertTrue(sent, params)

    def test_memory_reads_are_forwarded(self):
        arguments = {"address": "0x8000001000", "size": 4, "as": "hex"}
        result = self.call("read_memory", arguments)
        self.assertFalse(result["isError"])
        self.assertEqual(json.loads(result["content"][0]["text"])["hex"], "0000803f")
        self.assertEqual(self.fake.requests[-1]["params"], arguments)
        unmapped = self.call("read_gpu_memory", {"gpu_address": "0x5000", "size": 4})
        self.assertTrue(unmapped["isError"])
        self.assertIn("0x5000 is not mapped", unmapped["content"][0]["text"])

    def test_write_memory_is_forwarded_and_its_refusal_shown(self):
        arguments = {"address": "0x8000001000", "f32": [1.0]}
        result = self.call("write_memory", arguments)
        self.assertTrue(result["isError"])
        self.assertIn("EDEN_NX2_DEBUG_WRITE=1", result["content"][0]["text"])
        self.assertEqual(self.fake.requests[-1]["params"], arguments)

    def test_input_waits_as_long_as_the_emulator(self):
        self.assertEqual(debug_mcp.default_timeout("input", {"frames": 600}), 40)
        sequence = {"steps": [{"frames": 300}, {"frames": 300, "buttons": ["A"]}]}
        self.assertEqual(debug_mcp.default_timeout("input_sequence", sequence), 40)
        self.assertEqual(debug_mcp.default_timeout("status", {}), 5)
        self.assertEqual(debug_mcp.default_timeout("nvn_draw_dump", {"wait_ms": 10000}), 15)
        result = self.call("input_sequence", sequence)
        self.assertFalse(result["isError"])
        self.assertEqual(self.fake.requests[-1]["params"], sequence)

    def test_nvn_draw_skip_is_forwarded(self):
        arguments = {"action": "set", "hashes": ["3ddfb1d7621c4755"], "mode": "only"}
        result = self.call("nvn_draw_skip", arguments)
        self.assertFalse(result["isError"])
        self.assertEqual(json.loads(result["content"][0]["text"])["mode"], "only")
        self.assertIn(arguments, [request["params"] for request in self.fake.requests
                                  if request["method"] == "nvn_draw_skip"])

    def test_nvn_draw_dump_of_dispatches_is_forwarded(self):
        tool = next(tool for tool in debug_mcp.TOOLS if tool["name"] == "nvn_draw_dump")
        self.assertIn("dispatches of the compute program", tool["description"])
        self.assertEqual(tool["inputSchema"]["properties"]["count"]["maximum"], 512)
        arguments = {"hash": "fd1176a6c7fe62ce", "count": 4}
        result = self.call("nvn_draw_dump", arguments)
        self.assertFalse(result["isError"])
        reply = json.loads(result["content"][0]["text"])
        self.assertEqual((reply["kind"], reply["written"]), ("dispatch", 4))
        self.assertEqual(self.fake.requests[-1]["params"], arguments)

    def test_screenshot_becomes_image_content(self):
        result = self.call("screenshot")
        self.assertEqual(result["content"][0], {"type": "image", "data": PNG,
                                                "mimeType": "image/png"})
        self.assertNotIn("png_base64", result["content"][1]["text"])

    def test_emulator_errors_are_tool_errors(self):
        result = self.call("log_tail")
        self.assertTrue(result["isError"])
        self.assertIn("unknown method", result["content"][0]["text"])

    def test_capture_image_only_reads_this_sessions_captures(self):
        self.assertTrue(self.call("capture_image", {"directory": self.capture_dir,
                                                    "name": "0001_present"})["isError"])
        params = {"sampled": True, "sampled_tics": [705, 706], "sampled_max_mib": 2}
        self.assertFalse(self.call("capture_frame", params)["isError"])
        self.assertEqual(self.fake.requests[-1]["params"], params)
        image = self.call("capture_image", {"directory": self.capture_dir, "name": "0001_present"})
        self.assertFalse(image["isError"])
        self.assertEqual(base64.b64decode(image["content"][0]["data"]), b"\x89PNG present")
        escape = self.call("capture_image", {"directory": self.capture_dir, "name": "../../etc"})
        self.assertTrue(escape["isError"])

    def test_vtx_hle_capture_builds_the_index(self):
        write_manifest(self.capture_dir, VTX_HLE_MANIFEST)
        self.fake.capture_extra = {"vtx_hle": True, "ignored": ["sampled"]}
        reply = self.call("capture_frame", {"sampled": True, "index": True})
        self.assertFalse(reply["isError"])
        result = json.loads(reply["content"][0]["text"])
        self.assertEqual(self.fake.requests[-1]["params"], {"sampled": True})
        self.assertEqual(result["index"], os.path.join(self.capture_dir, "index.html"))
        self.assertTrue(os.path.isfile(result["index"]))

    def test_capture_frame_description_lists_vtx_hle_options(self):
        tool = next(tool for tool in debug_mcp.TOOLS if tool["name"] == "capture_frame")
        vtx_hle = tool["description"].split("On VTX-HLE")[1]
        for option in ("'sampled'", "'buffers'", "'sampled_max_mib'", "'sampled_tics'",
                       "texture IDs", "kind: pass", "draw_args", "launch", "'keys'",
                       "'source'"):
            self.assertIn(option, vtx_hle)

    def test_restarted_emulator_is_reconnected(self):
        self.call("status")
        self.adapter.emulator.sock.close()
        self.adapter.emulator.sock = socket.create_connection(("127.0.0.1", self.fake.port))
        self.adapter.emulator.sock.close()
        self.adapter.emulator.sock = None
        self.assertFalse(self.call("status")["isError"])

    def test_lost_connection_resends_only_read_only_requests(self):
        self.assertFalse(self.call("status")["isError"])
        self.fake.drop_next = 1
        before = len(self.fake.requests)
        self.assertFalse(self.call("status")["isError"])
        self.assertEqual(len(self.fake.requests) - before, 2)

        self.fake.drop_when = lambda request: (
            request["method"] == "nvn_draw_skip"
            and request["params"].get("action") == "set")
        before = len(self.fake.requests)
        result = self.call("nvn_draw_skip", {"action": "set", "hashes": ["a1"]})
        self.assertTrue(result["isError"])
        self.assertIn("not sent again", result["content"][0]["text"])
        sent = [request for request in self.fake.requests[before:]
                if request["method"] == "nvn_draw_skip"
                and request["params"].get("action") == "set"]
        self.assertEqual(len(sent), 1)
        self.fake.drop_when = None
        self.assertFalse(self.call("nvn_draw_skip", {"action": "set", "hashes": ["a1"]})
                         ["isError"])

    def test_retry_safe_methods(self):
        safe = [("status", {}), ("read_gpu_memory", {}), ("screenshot", {}),
                ("nvn_draw_skip", {}), ("nvn_draw_skip", {"action": "get"}),
                ("nvn_switches", {}), ("nvn_draw_dump", {}), ("reject_shaders", {}),
                ("astc_fusion", {}), ("nvn_stats", {}), ("nvn_draws", {})]
        unsafe = [("screenshot", {"save": True}), ("nvn_draw_skip", {"action": "set"}),
                  ("nvn_switches", {"action": "clear"}), ("nvn_draw_dump", {"hash": "a1"}),
                  ("reject_shaders", {"hashes": ["0" * 16]}), ("astc_fusion", {"enable": False}),
                  ("capture_frame", {}), ("input", {"frames": 1}), ("write_memory", {}),
                  ("log_filter", {"filter": "*:Info"}), ("sample", {})]
        for method, params in safe:
            self.assertTrue(debug_mcp.retry_safe(method, params), (method, params))
        for method, params in unsafe:
            self.assertFalse(debug_mcp.retry_safe(method, params), (method, params))

    def test_schemas_match_the_server(self):
        tools = {tool["name"]: tool for tool in debug_mcp.TOOLS}
        shot = tools["screenshot"]["inputSchema"]["properties"]
        self.assertEqual(shot["inline"]["type"], "boolean")
        self.assertEqual(tools["sample"]["inputSchema"]["properties"]["max_chars"]["maximum"],
                         4000000)
        self.assertIn("NvnReplay", tools["sample"]["inputSchema"]["properties"]["threads"]
                      ["description"])
        for name in ("nvn_draws", "nvn_draw_dump"):
            pattern = tools[name]["inputSchema"]["properties"]["hash"]["pattern"]
            self.assertEqual(pattern, "^(0[xX])?[0-9a-fA-F]{1,16}$")
        skip = tools["nvn_draw_skip"]
        self.assertEqual(skip["inputSchema"]["properties"]["hashes"]["items"]["pattern"],
                         "^(0[xX])?[0-9a-fA-F]{1,16}$")
        self.assertIn("refuses 'mode'", skip["description"])
        for field in ("graphics_path", "vtx_hle_hooks", "presents"):
            self.assertIn(field, tools["status"]["description"])
        for field in ("requested", "queued", "graphics_path"):
            self.assertIn(field, tools["astc_fusion"]["description"])
        self.assertIn("presents", tools["nvn_stats"]["description"])
        flame_tool = tools["flame_graph"]
        flame_schema = flame_tool["inputSchema"]
        self.assertEqual(flame_schema["required"], ["action"])
        props = flame_schema["properties"]
        self.assertEqual(props["action"]["enum"],
                         ["record", "start", "grab", "stop", "state"])
        self.assertEqual((props["seconds"]["minimum"], props["seconds"]["maximum"],
                          props["seconds"]["default"]), (1, 60, 10))
        self.assertEqual((props["keep_seconds"]["minimum"], props["keep_seconds"]["maximum"],
                          props["keep_seconds"]["default"]), (1, 120, 30))
        self.assertEqual(props["max_minutes"]["default"], 30)
        self.assertEqual(props["thread"]["type"], "string")
        self.assertEqual(props["module"]["type"], "string")
        for field in ("flame_html", "summary_json", "waiting_pct", "plumbing hidden",
                      "bounded disk", "adapter exits", "own and by total"):
            self.assertIn(field, flame_tool["description"])

    def test_missing_emulator_explains_how_to_start_it(self):
        self.fake.close()
        probe = socket.socket()
        probe.bind(("127.0.0.1", 0))
        port = probe.getsockname()[1]
        probe.close()
        adapter = debug_mcp.Adapter(debug_mcp.Emulator(f"127.0.0.1:{port}"),
                                    ledger_dir=self.ledger_dir)
        reply = adapter.handle({"id": 1, "method": "tools/call",
                                "params": {"name": "status", "arguments": {}}})
        self.assertTrue(reply["result"]["isError"])
        self.assertIn("EDEN_NX2_DEBUG_SERVER", reply["result"]["content"][0]["text"])

    def test_stdio_framing(self):
        stdin = io.StringIO('{"jsonrpc":"2.0","id":1,"method":"ping"}\n\nnot json\n')
        stdout = io.StringIO()
        debug_mcp.serve(self.adapter, stdin, stdout)
        lines = [json.loads(line) for line in stdout.getvalue().splitlines()]
        self.assertEqual(lines[0], {"jsonrpc": "2.0", "id": 1, "result": {}})
        self.assertEqual(lines[1]["error"]["code"], -32700)

    def test_runs_as_a_process(self):
        done = subprocess.run([sys.executable, "-I", os.path.join(HERE, "debug_mcp.py"),
                               "--server", f"127.0.0.1:{self.fake.port}"],
                              input='{"jsonrpc":"2.0","id":5,"method":"tools/call","params":'
                                    '{"name":"status","arguments":{}}}\n',
                              capture_output=True, text=True, timeout=30, env=self.env())
        self.assertEqual(done.returncode, 0, done.stderr)
        reply = json.loads(done.stdout)
        self.assertEqual(reply["id"], 5)
        self.assertFalse(reply["result"]["isError"])


    def test_call_once_saves_the_screenshot(self):
        out = os.path.join(self.temp.name, "shot.png")
        stdout = io.StringIO()
        code = debug_mcp.call_once(self.adapter, '{"method":"screenshot","params":{"height":360}}',
                                   out, stdout)
        self.assertEqual(code, 0)
        result = json.loads(stdout.getvalue())
        self.assertEqual(result["width"], 1280)
        self.assertNotIn("png_base64", result)
        self.assertEqual(result["png"], os.path.abspath(out).replace("\\", "/"))
        with open(out, "rb") as file:
            self.assertEqual(file.read(), PNG_BYTES)
        self.assertEqual(self.fake.requests[-1]["params"], {"height": 360})

    def test_call_once_without_out_says_where_the_png_went(self):
        stdout = io.StringIO()
        self.assertEqual(debug_mcp.call_once(self.adapter, '{"method":"screenshot"}', None, stdout), 0)
        self.assertIn("--out", json.loads(stdout.getvalue())["png"])

    def test_call_once_reports_errors_as_json(self):
        for request in ('{"method":"log_tail"}', '{"params":{}}',
                        'not json', '{"method":"bogus"}', '[1]'):
            stdout = io.StringIO()
            self.assertEqual(debug_mcp.call_once(self.adapter, request, None, stdout), 1, request)
            self.assertIn("error", json.loads(stdout.getvalue()), request)

    def test_call_runs_from_the_command_line(self):
        out = os.path.join(self.temp.name, "cli.png")
        script = os.path.join(HERE, "debug_mcp.py")
        server = f"127.0.0.1:{self.fake.port}"
        done = subprocess.run([sys.executable, "-I", script, "--server", server, "--call",
                               '{"method":"screenshot"}', "--out", out],
                              capture_output=True, text=True, timeout=30, env=self.env())
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertEqual(json.loads(done.stdout)["height"], 720)
        self.assertTrue(os.path.isfile(out))
        failed = subprocess.run([sys.executable, "-I", script, "--server", server, "--call",
                                 '{"method":"sample"}'],
                                capture_output=True, text=True, timeout=30, env=self.env())
        self.assertEqual(failed.returncode, 1)
        self.assertIn("unknown method", json.loads(failed.stdout)["error"])



    def test_flame_graph_record_start_grab_stop_state_and_filters(self):
        api = FakeFlameApi()
        self.adapter.flame_api = api
        state = self.result(self.call("flame_graph", {"action": "state"}))
        self.assertFalse(state["running"])
        started = self.result(self.call("flame_graph", {
            "action": "start", "keep_seconds": 45, "max_minutes": 2}))
        self.assertTrue(started["running"])
        recorder = api.recorder
        kwargs = api.start_calls[0]
        self.assertEqual(kwargs["keep_seconds"], 45)
        self.assertEqual(kwargs["max_minutes"], 2.0)
        self.assertEqual(kwargs["debug_address"], f"127.0.0.1:{self.fake.port}")
        self.assertTrue(callable(kwargs["status_provider"]))
        debug_status = kwargs["status_provider"]()
        self.assertTrue(debug_status["available"])
        self.assertEqual(debug_status["presents"], 3)
        self.assertIsInstance(debug_status["monotonic"], float)
        self.assertTrue(self.result(self.call("flame_graph", {"action": "state"}))["running"])
        self.assertFalse(self.call("status")["isError"])
        grabbed = self.result(self.call("flame_graph", {
            "action": "grab", "thread": "NvnReplay", "module": "nvn"}))
        self.assertEqual(grabbed["thread"], "NvnReplay")
        self.assertEqual(grabbed["module"], "nvn")
        self.assertEqual(recorder.grabs, [("NvnReplay", "nvn")])
        self.assertTrue(self.result(self.call("flame_graph", {"action": "state"}))["running"])
        conflict = self.call("flame_graph", {"action": "start"})
        self.assertTrue(conflict["isError"])
        self.assertIn("two recordings at once", conflict["content"][0]["text"])
        conflict = self.call("flame_graph", {"action": "record"})
        self.assertTrue(conflict["isError"])
        self.assertIn("two recordings at once", conflict["content"][0]["text"])
        stopped = self.result(self.call("flame_graph", {"action": "stop"}))
        self.assertTrue(recorder.stopped)
        self.assertFalse(stopped["running"])
        self.assertTrue(stopped["stopped"])
        self.assertFalse(self.result(self.call("flame_graph", {"action": "state"}))["running"])
        stopped_again = self.result(self.call("flame_graph", {"action": "stop"}))
        self.assertFalse(stopped_again["stopped"])
        recorded = self.result(self.call("flame_graph", {
            "action": "record", "seconds": 5, "thread": "NvnEncode", "module": "cpu"}))
        self.assertTrue(recorded["ok"])
        self.assertEqual(recorded["thread"], "NvnEncode")
        self.assertEqual(recorded["module"], "cpu")
        seconds, record_kwargs = api.record_calls[0]
        self.assertEqual(seconds, 5.0)
        self.assertEqual(record_kwargs["debug_address"],
                         f"127.0.0.1:{self.fake.port}")
        self.assertTrue(callable(record_kwargs["status_provider"]))
        self.assertEqual(api.report_calls, ["/tmp/fake-recording"])
        self.assertEqual(api.compact_calls[0][1:], ("NvnEncode", "cpu"))
        default_record = self.result(self.call("flame_graph", {"action": "record"}))
        self.assertTrue(default_record["ok"])
        self.assertEqual(api.record_calls[1][0], 10.0)

    def test_flame_graph_errors_validation_and_no_ledger_or_freeze(self):
        api = FakeFlameApi()
        self.adapter.flame_api = api
        self.assertNotIn("flame_graph", debug_mcp.FREEZE_TOOLS)
        api.start_error = debug_mcp.flame.FlameError("perf not found on PATH")
        started = self.call("flame_graph", {"action": "start"})
        self.assertTrue(started["isError"])
        self.assertIn("perf not found", started["content"][0]["text"])
        api.start_error = None
        api.record_error = debug_mcp.flame.FlameError(
            "/build/eglantine has no line tables (.debug_line)")
        recorded = self.call("flame_graph", {"action": "record"})
        self.assertTrue(recorded["isError"])
        self.assertIn("no line tables", recorded["content"][0]["text"])
        api.record_error = None
        for arguments in (
            {}, {"action": "bogus"}, {"action": "record", "seconds": 0},
            {"action": "record", "seconds": 61}, {"action": "start", "keep_seconds": 0},
            {"action": "start", "keep_seconds": 121},
            {"action": "start", "keep_seconds": 10.5},
            {"action": "start", "max_minutes": 0}, {"action": "grab", "thread": 3},
            {"action": "state", "module": []},
        ):
            reply = self.call("flame_graph", arguments)
            self.assertTrue(reply["isError"], arguments)
        self.assertFalse(api.start_calls)
        self.assertFalse(api.record_calls)
        self.assertTrue(self.result(self.call("changes"))["entries"] == [])
        no_rolling = self.call("flame_graph", {"action": "grab"})
        self.assertTrue(no_rolling["isError"])
        self.assertIn("no rolling recording", no_rolling["content"][0]["text"])
        sent = [request["method"] for request in self.fake.requests]
        self.assertNotIn("flame_graph", sent)

    def test_flame_graph_auto_stop_and_adapter_exit_cleanup_and_stdio_framing(self):
        api = FakeFlameApi()
        self.adapter.flame_api = api
        self.result(self.call("flame_graph", {"action": "start"}))
        recorder = api.recorder
        recorder.running = False
        state = self.result(self.call("flame_graph", {"action": "state"}))
        self.assertFalse(state["running"])
        self.assertIsNone(self.adapter.flame_rolling)
        self.result(self.call("flame_graph", {"action": "start"}))
        recorder = api.recorder
        self.adapter.close()
        self.assertTrue(recorder.closed)
        self.assertIsNone(self.adapter.flame_rolling)
        request = {"jsonrpc": "2.0", "id": 9, "method": "tools/call",
                   "params": {"name": "flame_graph",
                              "arguments": {"action": "record", "seconds": 2}}}
        stdin = io.StringIO(json.dumps(request) + "\n")
        stdout = io.StringIO()
        debug_mcp.serve(self.adapter, stdin, stdout)
        lines = stdout.getvalue().splitlines()
        self.assertEqual(len(lines), 1)
        reply = json.loads(lines[0])
        self.assertEqual(reply["id"], 9)
        self.assertFalse(reply["result"]["isError"])
        result = json.loads(reply["result"]["content"][0]["text"])
        self.assertTrue(result["ok"])
        self.assertEqual(api.record_calls[0][0], 2.0)
        self.result(self.call("flame_graph", {"action": "start"}))
        eof_recorder = api.recorder
        debug_mcp.serve(self.adapter, io.StringIO(""), io.StringIO())
        self.assertTrue(eof_recorder.closed)

    def test_flame_graph_record_active_conflict(self):
        api = FakeFlameApi()
        self.adapter.flame_api = api
        self.adapter._flame_record_active = True
        start = self.call("flame_graph", {"action": "start"})
        self.assertTrue(start["isError"])
        self.assertIn("two recordings at once", start["content"][0]["text"])
        record = self.call("flame_graph", {"action": "record"})
        self.assertTrue(record["isError"])
        self.assertIn("two recordings at once", record["content"][0]["text"])
        self.adapter._flame_record_active = False


class LedgerAdapterTest(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.capture_dir = os.path.join(self.temp.name, "capture-1")
        os.mkdir(self.capture_dir)
        self.ledger_dir = os.path.join(self.temp.name, "ledger")
        self.clock = FakeClock()
        self.fake = FakeEmulator(self.capture_dir, self.clock)
        self.adapter = self.new_adapter()

    def new_adapter(self):
        adapter = debug_mcp.Adapter(debug_mcp.Emulator(f"127.0.0.1:{self.fake.port}"),
                                    ledger_dir=self.ledger_dir, clock=self.clock.time,
                                    sleep=self.clock.sleep, wall_clock=self.clock.time)
        self.addCleanup(adapter.emulator.close)
        return adapter

    def tearDown(self):
        self.adapter.emulator.close()
        self.fake.close()
        self.temp.cleanup()

    def call_on(self, adapter, name, arguments=None):
        reply = adapter.handle({"jsonrpc": "2.0", "id": 1, "method": "tools/call",
                                "params": {"name": name, "arguments": arguments or {}}})
        self.assertFalse(reply["result"]["isError"], reply["result"]["content"][0]["text"])
        return json.loads(reply["result"]["content"][0]["text"])

    def call(self, name, arguments=None):
        return self.call_on(self.adapter, name, arguments)

    def test_healthy_change_watches_presents_and_records_the_ledger(self):
        self.fake.present_rate = 60.0
        result = self.call("nvn_draw_skip", {"action": "set", "hashes": ["a1"]})
        watch = result["watch"]
        self.assertFalse(watch["frozen"])
        self.assertFalse(watch["undone"])
        self.assertGreaterEqual(watch["presents_after"] - watch["presents_before"], 2)
        self.assertLess(self.clock.time(), 1.0)
        self.assertFalse(any("watch" in (request.get("params") or {})
                             for request in self.fake.requests))
        entries = self.call("changes")["entries"]
        self.assertEqual(len(entries), 1)
        entry = entries[0]
        self.assertEqual(entry["tool"], "nvn_draw_skip")
        self.assertEqual(entry["changed"], {"action": "set", "hashes": ["a1"]})
        self.assertEqual(entry["original"]["hashes"], [])
        self.assertFalse(entry["uncertain"])
        self.assertIn("time", entry)
        self.assertEqual(entry["restore"][0]["method"], "nvn_draw_skip")
        status = self.call("status", {"fps_window_ms": 0})
        self.assertEqual(status["unrestored"][0]["id"], entry["id"])

    def test_freeze_is_undone_and_reports_recovery(self):
        self.fake.present_rate = 60.0
        self.fake.freeze_on = lambda method, params: (
            method == "nvn_draw_skip" and params.get("action") == "set"
            and bool(params.get("hashes")))
        self.fake.thaw_on = lambda method, params: (
            method == "nvn_draw_skip" and params.get("action") == "set"
            and not params.get("hashes"))
        result = self.call("nvn_draw_skip", {"action": "set", "hashes": ["a1"]})
        watch = result["watch"]
        self.assertTrue(watch["frozen"])
        self.assertTrue(watch["undone"])
        self.assertTrue(watch["recovered"])
        self.assertLess(watch["presents_after"] - watch["presents_before"], 2)
        self.assertGreater(watch["presents_recovered"], watch["presents_after"])
        self.assertEqual(self.fake.skip["hashes"], [])
        self.assertEqual(self.call("changes")["entries"], [])

    def test_freeze_after_frames_already_in_flight_is_noticed(self):
        self.fake.present_rate = 60.0
        self.fake.freeze_delay = 12
        self.fake.freeze_on = lambda method, params: (
            method == "reject_shaders" and params.get("reject", True)
            and bool(params.get("hashes")))
        self.fake.thaw_on = lambda method, params: params.get("reject") is False
        watch = self.call("reject_shaders", {"hashes": ["00000000000000aa"]})["watch"]
        self.assertTrue(watch["frozen"])
        self.assertTrue(watch["recovered"])
        self.assertEqual(self.fake.rejected, set())

    def test_equal_bytes_at_another_address_keep_the_first_write(self):
        self.fake.write_enabled = True
        self.call("write_memory", {"address": "0x1000", "hex": "01000000"})
        self.fake.memory["0x2000"] = "05000000"
        original = self.call("changes")["entries"][0]["original"]
        self.call("write_memory", {"address": "0x2000", "hex": original})
        entries = self.call("changes")["entries"]
        self.assertEqual([entry["changed"]["address"] for entry in entries],
                         ["0x1000", "0x2000"])
        self.call("write_memory", {"address": "0x1000", "hex": original})
        entries = self.call("changes")["entries"]
        self.assertEqual([entry["changed"]["address"] for entry in entries], ["0x2000"])

    def test_reply_lost_after_reconnecting_is_uncertain(self):
        emulator = debug_mcp.Emulator("127.0.0.1:1")

        class Socket:
            def settimeout(self, value):
                pass

            def sendall(self, data):
                raise ConnectionResetError("gone")

            def close(self):
                pass

        attempts = []

        def connect(address, timeout):
            attempts.append(address)
            if len(attempts) == 1:
                raise ConnectionAbortedError("early")
            return Socket()

        with mock.patch.object(debug_mcp.socket, "create_connection", connect):
            with self.assertRaises(debug_mcp.MaybeApplied):
                emulator.call("write_memory", {"address": "0x1000", "hex": "00"}, 1)

    def test_freeze_not_recovering_is_still_undone(self):
        self.fake.present_rate = 60.0
        self.fake.stay_frozen = True
        self.fake.freeze_on = lambda method, params: (
            method == "nvn_draw_skip" and params.get("action") == "set"
            and bool(params.get("hashes")))
        self.fake.thaw_on = lambda method, params: (
            method == "nvn_draw_skip" and params.get("action") == "set"
            and not params.get("hashes"))
        result = self.call("nvn_draw_skip", {"action": "set", "hashes": ["a1"]})
        watch = result["watch"]
        self.assertTrue(watch["frozen"])
        self.assertTrue(watch["undone"])
        self.assertFalse(watch["recovered"])
        self.assertEqual(self.fake.skip["hashes"], [])
        self.assertEqual(self.call("changes")["entries"], [])

    def test_a_stalled_game_before_the_change_is_not_blamed_or_undone(self):
        self.fake.present_rate = 0.0
        self.fake.freeze_on = lambda method, params: (
            method == "nvn_draw_skip" and params.get("action") == "set"
            and bool(params.get("hashes")))
        result = self.call("nvn_draw_skip", {"action": "set", "hashes": ["a1"]})
        watch = result["watch"]
        self.assertFalse(watch["frozen"])
        self.assertFalse(watch["undone"])
        self.assertEqual(self.fake.skip["hashes"], ["a1"])
        self.assertEqual(len(self.call("changes")["entries"]), 1)

    def test_watch_false_skips_the_freeze_check(self):
        self.fake.present_rate = 60.0
        self.fake.freeze_on = lambda method, params: (
            method == "nvn_draw_skip" and bool(params.get("hashes")))
        result = self.call("nvn_draw_skip",
                           {"action": "set", "hashes": ["a1"], "watch": False})
        self.assertNotIn("watch", result)
        self.assertEqual(self.fake.skip["hashes"], ["a1"])
        self.assertEqual(len(self.call("changes")["entries"]), 1)

    def test_restoring_the_original_removes_the_entry(self):
        self.call("log_filter", {"filter": "*:Debug"})
        self.assertEqual(len(self.call("changes")["entries"]), 1)
        self.call("log_filter", {"filter": "*:Info"})
        self.assertEqual(self.call("changes")["entries"], [])
        self.assertEqual(self.call("status", {"fps_window_ms": 0})["unrestored"], [])
        self.assertEqual(self.fake.filter, "*:Info")

    def test_a_new_game_run_empties_the_ledger(self):
        self.call("log_filter", {"filter": "*:Debug"})
        self.assertEqual(len(self.call("changes")["entries"]), 1)
        self.fake.present_base = 1
        status = self.call("status", {"fps_window_ms": 0})
        self.assertEqual(status["unrestored"], [])
        self.assertEqual(self.call("changes")["entries"], [])

    def test_two_adapters_share_the_ledger_file(self):
        self.call("log_filter", {"filter": "*:Debug"})
        second = self.new_adapter()
        status = self.call_on(second, "status", {"fps_window_ms": 0})
        self.assertEqual(len(status["unrestored"]), 1)
        self.assertEqual(status["unrestored"][0]["tool"], "log_filter")
        entries = self.call_on(second, "changes")["entries"]
        self.assertEqual(entries[0]["original"], "*:Info")
        restored = self.call_on(second, "restore_all")
        self.assertEqual(restored["restored"], 1)
        self.assertEqual(self.fake.filter, "*:Info")
        self.assertEqual(self.call("changes")["entries"], [])

    def test_one_shot_call_process_shares_the_ledger_file(self):
        self.fake.status_fields["uptime_s"] = None
        script = os.path.join(HERE, "debug_mcp.py")
        done = subprocess.run(
            [sys.executable, "-I", script, "--server", f"127.0.0.1:{self.fake.port}", "--call",
             '{"method":"log_filter","params":{"filter":"*:Debug"}}'],
            capture_output=True, text=True, timeout=30,
            env={**os.environ, debug_mcp.LEDGER_ENV: self.ledger_dir})
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertEqual(self.fake.filter, "*:Debug")
        entries = self.call("changes")["entries"]
        self.assertEqual(len(entries), 1)
        self.assertEqual(entries[0]["tool"], "log_filter")
        self.assertEqual(entries[0]["original"], "*:Info")
        self.assertEqual(self.call("status", {"fps_window_ms": 0})["unrestored"][0]["tool"],
                         "log_filter")

    def test_lost_reply_records_an_uncertain_entry(self):
        self.fake.drop_when = lambda request: (
            request["method"] == "nvn_draw_skip"
            and request["params"].get("action") == "set")
        reply = self.adapter.handle({"jsonrpc": "2.0", "id": 1, "method": "tools/call",
                                     "params": {"name": "nvn_draw_skip",
                                                "arguments": {"action": "set",
                                                              "hashes": ["a1"]}}})
        self.assertTrue(reply["result"]["isError"])
        self.assertIn("not sent again", reply["result"]["content"][0]["text"])
        entries = self.call("changes")["entries"]
        self.assertEqual(len(entries), 1)
        self.assertTrue(entries[0]["uncertain"])
        self.assertEqual(entries[0]["tool"], "nvn_draw_skip")
        self.assertEqual(entries[0]["original"]["hashes"], [])
        self.assertEqual(self.call("status", {"fps_window_ms": 0})["unrestored"][0]["uncertain"],
                         True)
        self.fake.drop_when = None
        restored = self.call("restore_all")
        self.assertEqual((restored["restored"], restored["failed"], restored["count"]),
                         (1, 0, 0))
        self.assertEqual(self.call("changes")["entries"], [])

    def test_restore_all_runs_newest_first_and_keeps_failures(self):
        self.call("nvn_switches", {"action": "set", "switches": {"state_cache": True}})
        self.call("nvn_switches", {"action": "set", "switches": {"state_cache": False}})
        entries = self.call("changes")["entries"]
        self.assertEqual(len(entries), 2)
        before = len(self.fake.requests)
        self.fake.fail_restore = lambda method, params: (
            method == "nvn_switches" and params.get("action") == "clear")
        restored = self.call("restore_all")
        self.assertEqual(restored["restored"], 1)
        self.assertEqual(restored["failed"], 1)
        self.assertEqual(restored["count"], 1)
        self.assertEqual([item["restored"] for item in restored["results"]], [True, False])
        self.assertIn("restore failed", restored["results"][1]["error"])
        self.assertEqual(restored["remaining"][0]["id"], entries[0]["id"])
        calls = [request["params"] for request in self.fake.requests[before:]
                 if request["method"] == "nvn_switches"
                 and request["params"].get("action") in ("set", "clear")]
        self.assertEqual(len(calls), 2)
        self.assertEqual(calls[0]["action"], "set")
        self.assertTrue(calls[0]["switches"]["state_cache"])
        self.assertEqual(calls[1]["action"], "clear")
        self.assertTrue(self.fake.switch_overrides["state_cache"])

    def test_all_state_changing_tools_are_restored_including_write_memory(self):
        self.fake.write_enabled = True
        self.call("reject_shaders", {"hashes": ["00000000000000aa"]})
        self.call("nvn_draw_skip", {"action": "set", "hashes": ["a1"]})
        self.call("nvn_switches", {"action": "set", "switches": {"state_cache": False}})
        self.call("astc_fusion", {"enable": False})
        self.call("log_filter", {"filter": "*:Debug"})
        self.call("write_memory", {"address": "0x8000001000", "f32": [2.0]})
        entries = self.call("changes")["entries"]
        self.assertEqual({entry["tool"] for entry in entries},
                         {"reject_shaders", "nvn_draw_skip", "nvn_switches", "astc_fusion",
                          "log_filter", "write_memory"})
        write_entry = next(entry for entry in entries if entry["tool"] == "write_memory")
        self.assertEqual(write_entry["original"], "0000803f")
        self.assertNotEqual(self.fake.memory["0x8000001000"], "0000803f")
        restored = self.call("restore_all")
        self.assertEqual((restored["restored"], restored["failed"], restored["count"]),
                         (6, 0, 0))
        self.assertEqual(self.fake.rejected, set())
        self.assertEqual(self.fake.skip["hashes"], [])
        self.assertTrue(all(value is None for value in self.fake.switch_overrides.values()))
        self.assertTrue(self.fake.astc_enabled)
        self.assertEqual(self.fake.filter, "*:Info")
        self.assertEqual(self.fake.memory["0x8000001000"], "0000803f")
        self.assertEqual(self.call("changes")["entries"], [])


class DocsTest(unittest.TestCase):
    def test_every_tool_name_is_in_the_skill_and_the_docs(self):
        root = Path(HERE).resolve().parents[1]
        skill = (root / ".claude" / "skills" / "nx2-debug-server" / "SKILL.md").read_text(
            encoding="utf-8")
        docs = (root / "docs" / "nx2" / "debug-mcp.mdx").read_text(encoding="utf-8")
        for tool in debug_mcp.TOOLS:
            name = tool["name"]
            self.assertIn(f"`{name}`", skill, name)
            self.assertIn(f"`{name}`", docs, name)


if __name__ == "__main__":
    unittest.main()