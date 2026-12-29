#!/usr/bin/env python3

# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

import contextlib
import io
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
import frame_compare


def write_zst(path, data):
    try:
        import zstandard
    except ImportError:
        subprocess.run(["zstd", "-q", "-f", "-o", str(path)], input=data, check=True)
        return
    path.write_bytes(zstandard.ZstdCompressor().compress(data))


def write_capture(root, entries, truncated=False, malformed=(), raw_files=None):
    root.mkdir(parents=True, exist_ok=True)
    lines = [line if isinstance(line, str) else json.dumps(line) for line in entries]
    for text in malformed:
        lines.insert(1, text)
    lines.append(json.dumps({"kind": "summary", "images": 1, "passes": 1, "draws": 1,
                             "dispatches": 0, "bytes": 0, "truncated": truncated}))
    (root / "manifest.jsonl").write_text("\n".join(lines) + "\n")
    for name, data in (raw_files or {}).items():
        write_zst(root / name, data)


def emu_frame(extra=None):
    entry = {"kind": "frame", "frame": 1, "seconds": 0.0}
    entry.update(extra or {})
    return entry


def nvn_frame(extra=None):
    entry = {"kind": "frame", "frame": 7, "seconds": 10.0, "vtx_hle": True,
             "image": "present.png", "width": 64, "height": 64}
    entry.update(extra or {})
    return entry


def draw_args_emu(pass_id, draw, keys, **extra):
    slots = ["", "", "", "", "", ""]
    if len(keys) == 2:
        slots[1], slots[5] = keys
    elif len(keys) == 1:
        slots[1] = keys[0]
    else:
        for i, key in enumerate(keys):
            if i < 6:
                slots[i] = key
    entry = {"kind": "draw_args", "pass": pass_id, "draw": draw, "keys": slots,
             "topology": 4, "indexed": True, "vertex_first": 0, "vertex_count": 0,
             "index_first": 0, "index_count": 3, "index_format": 0, "base_vertex": 0,
             "base_instance": 0, "instance_count": 1, "attributes": [], "streams": [[0, "0x00001010"]]}
    entry.update(extra)
    return entry


def draw_args_nvn(pass_id, draw, keys, stages=None, **extra):
    if stages is None:
        stages = ["vertex", "fragment"] if len(keys) == 2 else ["vertex"]
    entry = {"kind": "draw_args", "pass": pass_id, "draw": draw, "keys": keys, "stages": stages,
             "topology": 4, "indexed": True, "mesh": False, "vertex_first": 0, "vertex_count": 0,
             "index_first": 0, "index_count": 3, "index_format": 0, "base_vertex": 0,
             "base_instance": 0, "instance_count": 1, "attributes": [], "streams": [[0, "0x00001010"]],
             "stream_info": []}
    entry.update(extra)
    return entry


def pass_emu(pass_id, target_format="R8G8B8A8_UNORM", width=16, height=16, slot=0, **extra):
    entry = {"kind": "pass", "pass": pass_id, "first_draw": 0, "draw_count": 1, "slot": slot,
             "shaders": [], "keys": [], "format": target_format, "width": width, "height": height,
             "depth": 1, "level": 0, "layer": 0, "raw": None, "png": None,
             "min": [0.0, 0.0, 0.0, 1.0], "max": [0.0, 0.0, 0.0, 1.0],
             "mean": [0.0, 0.0, 0.0, 1.0], "nan": [0, 0, 0, 0], "inf": [0, 0, 0, 0]}
    entry.update(extra)
    return entry


def pass_nvn(pass_id, target_format="R8G8B8A8_UNORM", width=16, height=16, slot=0, **extra):
    entry = pass_emu(pass_id, target_format, width, height, slot)
    entry.update(extra)
    return entry


def buffer_emu(pass_id, draw, buf_type, stage=None, index=0, slot=None, hash_value="00000000000000aa",
               size=16, raw=None, **extra):
    entry = {"kind": "buffer", "pass": pass_id, "draw": draw, "type": buf_type,
             "hash": hash_value, "size": size, "bound_size": size}
    if buf_type in ("uniform", "storage"):
        entry.update({"stage": stage, "shader": "1111111111111111", "key": "k1", "index": index,
                      "written": False, "gpu_addr": "0x1000", "device_addr": "0x2000"})
    else:
        entry["slot"] = slot if slot is not None else (0 if buf_type == "vertex" else -1)
        entry.update({"gpu_addr": "0x1000", "device_addr": "0x2000", "gpu_modified": False,
                      "source": "guest"})
    if raw:
        entry["raw"] = raw
    entry.update(extra)
    return entry


def buffer_nvn(pass_id, draw, buf_type, stage_name=None, index=0, slot=None,
               hash_value="00000000000000aa", size=16, raw=None, **extra):
    entry = {"kind": "buffer", "pass": pass_id, "draw": draw, "type": buf_type,
             "hash": hash_value, "size": size, "bound_size": size, "source": "staged"}
    if buf_type in ("uniform", "storage", "driver_bank", "program_constants"):
        entry.update({"stage": 1, "stage_name": stage_name or "fragment", "shader": "2222222222222222",
                      "key": "k1", "index": index, "written": False, "timing": "pass_end",
                      "gpu_addr": "0x1000", "device_addr": "0x2000"})
    else:
        entry["slot"] = slot if slot is not None else (0 if buf_type == "vertex" else -1)
        entry.update({"gpu_addr": "0x1000", "device_addr": "0x2000", "timing": "pass_end"})
    if raw:
        entry["raw"] = raw
    entry.update(extra)
    return entry


def simple_pair(tmp, emu_entries=None, nvn_entries=None, emu_trunc=False, nvn_trunc=False,
                emu_files=None, nvn_files=None, emu_frame_extra=None, nvn_frame_extra=None,
                emu_malformed=(), nvn_malformed=()):
    emu = Path(tmp) / "emu"
    nvn = Path(tmp) / "nvn"
    write_capture(emu, [emu_frame(emu_frame_extra)] + list(emu_entries or []), emu_trunc,
                  malformed=emu_malformed, raw_files=emu_files)
    write_capture(nvn, [nvn_frame(nvn_frame_extra)] + list(nvn_entries or []), nvn_trunc,
                  malformed=nvn_malformed, raw_files=nvn_files)
    return emu, nvn


class FrameCompareTest(unittest.TestCase):
    def test_same_draw_matches_despite_different_slots_and_stage_numbers(self):
        with tempfile.TemporaryDirectory() as tmp:
            data = b"\x01\x02\x03\x04" * 4
            emu = [pass_emu(0),
                   draw_args_emu(0, 0, ["k1", "k2"]),
                   buffer_emu(0, 0, "uniform", stage=4, index=4, hash_value="1111111111111111",
                              size=16, raw="buffer_1111111111111111.bin.zst"),
                   buffer_emu(0, 0, "storage", stage=4, index=0, hash_value="2222222222222222",
                              size=16, raw="buffer_2222222222222222.bin.zst"),
                   {"kind": "sampled", "name": "s", "pass": 0, "draw": 0, "stage": 4, "tic": 10,
                    "index": 0, "format": "R8_UNORM", "width": 4, "height": 4, "depth": 1,
                    "level": 0, "layer": 0,
                    "sampler": {"mag": "linear", "min": "linear"},
                    "min": [0.0], "max": [1.0], "mean": [0.5], "nan": [0], "inf": [0]}]
            nvn = [pass_nvn(0),
                   draw_args_nvn(0, 0, ["k1", "k2"]),
                   buffer_nvn(0, 0, "uniform", stage_name="fragment", index=1,
                              hash_value="1111111111111111", size=16,
                              raw="buffer_1111111111111111.bin.zst"),
                   buffer_nvn(0, 0, "storage", stage_name="fragment", index=3,
                              hash_value="2222222222222222", size=16,
                              raw="buffer_2222222222222222.bin.zst"),
                   {"kind": "sampled", "name": "s", "pass": 0, "draw": 0, "stage": 1, "tic": 99,
                    "index": 0, "slot": 0, "format": "R8_UNORM", "width": 4, "height": 4,
                    "depth": 1, "level": 0, "layer": 0,
                    "min": [0.0], "max": [1.0], "mean": [0.5], "nan": [0], "inf": [0]}]
            e, n = simple_pair(tmp, emu, nvn, emu_files={"buffer_1111111111111111.bin.zst": data,
                                                         "buffer_2222222222222222.bin.zst": data},
                               nvn_files={"buffer_1111111111111111.bin.zst": data,
                                          "buffer_2222222222222222.bin.zst": data})
            report = frame_compare.compare_paths(e, n)
            self.assertEqual(report["coverage"]["draws"]["matched"], 1)
            self.assertEqual(report["findings"], [])
            self.assertEqual(report["sides"][0]["label"], "emulated")
            self.assertEqual(report["sides"][1]["label"], "NVN")

    def test_repeats_are_disambiguated_by_counts_and_vertex_hashes(self):
        with tempfile.TemporaryDirectory() as tmp:
            emu = [pass_emu(0)]
            for draw, count, h in ((0, 3, "a" * 16), (1, 6, "b" * 16), (2, 9, "c" * 16)):
                emu += [draw_args_emu(0, draw, ["k1", "k2"], index_count=count),
                        buffer_emu(0, draw, "vertex", slot=0, hash_value=h, size=12)]
            nvn = [pass_nvn(0)]
            for draw, count, h in ((0, 6, "b" * 16), (1, 9, "c" * 16)):
                nvn += [draw_args_nvn(0, draw, ["k1", "k2"], index_count=count),
                        buffer_nvn(0, draw, "vertex", slot=0, hash_value=h, size=12)]
            e, n = simple_pair(tmp, emu, nvn)
            report = frame_compare.compare_paths(e, n)
            pairs = [(m["a"], m["b"]) for m in report["matches"]["draws"]]
            self.assertEqual(pairs, [(1, 0), (2, 1)])
            self.assertEqual(report["coverage"]["draws"]["matched"], 2)
            self.assertEqual(report["coverage"]["draws"]["unmatched_a"], 1)
            self.assertEqual(report["findings"], [])
            self.assertTrue(all(m["confidence"] == "strong" for m in report["matches"]["draws"]))

    def test_inserted_draw_is_unmatched_not_a_difference(self):
        with tempfile.TemporaryDirectory() as tmp:
            emu = [pass_emu(0),
                   draw_args_emu(0, 0, ["ka"]), draw_args_emu(0, 1, ["kb"]),
                   draw_args_emu(0, 2, ["kc"])]
            nvn = [pass_nvn(0),
                   draw_args_nvn(0, 0, ["ka"], stages=["vertex"]),
                   draw_args_nvn(0, 1, ["kx"], stages=["vertex"]),
                   draw_args_nvn(0, 2, ["kb"], stages=["vertex"]),
                   draw_args_nvn(0, 3, ["kc"], stages=["vertex"])]
            e, n = simple_pair(tmp, emu, nvn)
            report = frame_compare.compare_paths(e, n)
            self.assertEqual(report["coverage"]["draws"]["matched"], 3)
            self.assertEqual(report["coverage"]["draws"]["unmatched_a"], 0)
            self.assertEqual(report["coverage"]["draws"]["unmatched_b"], 1)
            self.assertEqual(report["findings"], [])

    def test_zero_vs_filled_rows_are_strongest_and_grouped(self):
        with tempfile.TemporaryDirectory() as tmp:
            a = bytearray(64)
            b = bytearray(64)
            for i in range(16, 48):
                b[i] = (i - 15) & 0xff
            emu = [pass_emu(0)]
            nvn = [pass_nvn(0)]
            for draw in (0, 1):
                emu += [draw_args_emu(0, draw, ["k1", "k2"]),
                        buffer_emu(0, draw, "uniform", stage=4, index=4,
                                   hash_value="aaaa00000000000%d" % draw, size=64,
                                   raw="buffer_%s.bin.zst" % ("aaaa00000000000%d" % draw))]
                nvn += [draw_args_nvn(0, draw, ["k1", "k2"]),
                        buffer_nvn(0, draw, "uniform", stage_name="fragment", index=1,
                                   hash_value="bbbb00000000000%d" % draw, size=64,
                                   raw="buffer_%s.bin.zst" % ("bbbb00000000000%d" % draw))]
            emu_files = {"buffer_aaaa00000000000%d.bin.zst" % d: bytes(a) for d in (0, 1)}
            nvn_files = {"buffer_bbbb00000000000%d.bin.zst" % d: bytes(b) for d in (0, 1)}
            e, n = simple_pair(tmp, emu, nvn, emu_files=emu_files, nvn_files=nvn_files)
            report = frame_compare.compare_paths(e, n)
            self.assertTrue(report["findings"])
            top = report["findings"][0]
            self.assertEqual(top["strength"], 1)
            self.assertEqual(top["class"], "zero-vs-filled")
            self.assertEqual(top["count"], 2)
            region = top["samples"][0]["regions"][0]
            self.assertEqual((region["start"], region["end"]), (16, 47))
            self.assertTrue(region["zero_a"])
            self.assertFalse(region["zero_b"])
            text = frame_compare.format_report(report)
            self.assertIn("zero-vs-filled", text)

    def test_zero_vs_filled_found_after_many_unrelated_differences(self):
        with tempfile.TemporaryDirectory() as tmp:
            a = bytearray(4096)
            b = bytearray(4096)
            for offset in range(0, 0x200, 16):
                a[offset:offset + 16] = bytes([offset // 16 + 1]) * 16
                b[offset:offset + 16] = bytes([offset // 16 + 2]) * 16
            for offset in range(0x600, 0x640):
                b[offset] = 0x5a
            emu = [pass_emu(0), draw_args_emu(0, 0, ["k1", "k2"]),
                   buffer_emu(0, 0, "uniform", stage=4, index=4, hash_value="a" * 16,
                              size=4096, raw="buffer_%s.bin.zst" % ("a" * 16))]
            nvn = [pass_nvn(0), draw_args_nvn(0, 0, ["k1", "k2"]),
                   buffer_nvn(0, 0, "uniform", stage_name="fragment", index=1,
                              hash_value="b" * 16, size=4096,
                              raw="buffer_%s.bin.zst" % ("b" * 16))]
            e, n = simple_pair(tmp, emu, nvn, emu_files={"buffer_%s.bin.zst" % ("a" * 16): bytes(a)},
                               nvn_files={"buffer_%s.bin.zst" % ("b" * 16): bytes(b)})
            report = frame_compare.compare_paths(e, n)
            top = next(f for f in report["findings"] if f["class"] == "zero-vs-filled")
            self.assertEqual(top["strength"], 1)
            self.assertIn("0x600", top["detail"])
            self.assertIn("zero on emulated", top["detail"])
            self.assertEqual(top["samples"][0]["regions"][0]["start"], 0x600)

    def test_skipped_data_is_not_captured_not_a_difference(self):
        with tempfile.TemporaryDirectory() as tmp:
            emu = [pass_emu(0, skipped="size"),
                   draw_args_emu(0, 0, ["k1", "k2"]),
                   {"kind": "sampled", "name": "s", "pass": 0, "draw": 0, "stage": 4, "tic": 10,
                    "index": 0, "format": "R8_UNORM", "width": 4, "height": 4, "depth": 1,
                    "skipped": "format"}]
            nvn = [pass_nvn(0),
                   draw_args_nvn(0, 0, ["k1", "k2"]),
                   {"kind": "sampled", "name": "s", "pass": 0, "draw": 0, "stage": 1, "tic": 99,
                    "index": 0, "slot": 0, "format": "R8_UNORM", "width": 4, "height": 4,
                    "depth": 1, "level": 0, "layer": 0,
                    "min": [0.5], "max": [0.5], "mean": [0.5], "nan": [0], "inf": [0]}]
            e, n = simple_pair(tmp, emu, nvn)
            report = frame_compare.compare_paths(e, n)
            self.assertEqual(report["findings"], [])
            reasons = json.dumps(report["not_captured"])
            self.assertIn("skipped", reasons)
            text = frame_compare.format_report(report)
            self.assertIn("not captured", text)

    def test_truncated_missing_pass_is_not_a_difference(self):
        with tempfile.TemporaryDirectory() as tmp:
            emu = [pass_emu(0, min=[0.2], max=[0.8], mean=[0.5]),
                   draw_args_emu(0, 0, ["k1", "k2"])]
            nvn = [draw_args_nvn(0, 0, ["k1", "k2"])]
            e, n = simple_pair(tmp, emu, nvn, nvn_trunc=True)
            report = frame_compare.compare_paths(e, n)
            self.assertEqual(report["findings"], [])
            self.assertTrue(report["sides"][1]["truncated"])
            self.assertTrue(any("truncated" in str(entry).lower()
                                for entry in report["not_captured"]))
            text = frame_compare.format_report(report)
            self.assertIn("not captured", text)
            self.assertIn("truncated", text.lower())

    def test_self_compare_reports_zero_differences(self):
        with tempfile.TemporaryDirectory() as tmp:
            data = b"\x05" * 16
            emu = [pass_emu(0),
                   draw_args_emu(0, 0, ["k1", "k2"]),
                   buffer_emu(0, 0, "uniform", stage=4, index=4, hash_value="3333333333333333",
                              size=16, raw="buffer_3333333333333333.bin.zst"),
                   {"kind": "sampled", "name": "s", "pass": 0, "draw": 0, "stage": 4, "tic": 10,
                    "index": 0, "format": "R8_UNORM", "width": 4, "height": 4, "depth": 1,
                    "min": [0.0], "max": [1.0], "mean": [0.5], "nan": [0], "inf": [0]}]
            root = Path(tmp) / "one"
            write_capture(root, [emu_frame()] + emu, raw_files={"buffer_3333333333333333.bin.zst": data})
            report = frame_compare.compare_paths(root, root)
            self.assertEqual(report["findings"], [])
            self.assertEqual(report["coverage"]["draws"]["matched"], 1)
            self.assertEqual(report["coverage"]["draws"]["unmatched_a"], 0)
            self.assertEqual(report["coverage"]["draws"]["unmatched_b"], 0)

    def test_data_missing_on_emulated_ranks_above_data_missing_on_nvn(self):
        with tempfile.TemporaryDirectory() as tmp:
            filled, empty = bytes(range(1, 65)), bytes(64)
            emu, nvn, emu_files, nvn_files = [pass_emu(0)], [pass_nvn(0)], {}, {}

            def add(draw, index, emu_bytes, nvn_bytes):
                emu_hash = "aaaa0000000%d000%d" % (index, draw)
                nvn_hash = "bbbb0000000%d000%d" % (index, draw)
                emu.append(buffer_emu(0, draw, "uniform", stage=4, index=index, size=64,
                                      hash_value=emu_hash, raw=f"buffer_{emu_hash}.bin.zst"))
                nvn.append(buffer_nvn(0, draw, "uniform", stage_name="fragment", index=index - 3,
                                      size=64, hash_value=nvn_hash,
                                      raw=f"buffer_{nvn_hash}.bin.zst"))
                emu_files[f"buffer_{emu_hash}.bin.zst"] = emu_bytes
                nvn_files[f"buffer_{nvn_hash}.bin.zst"] = nvn_bytes

            for draw in (0, 1, 2):
                emu.append(draw_args_emu(0, draw, ["k1", "k2"]))
                nvn.append(draw_args_nvn(0, draw, ["k1", "k2"]))
                add(draw, 4, filled, empty)
            add(2, 5, empty, filled)
            e, n = simple_pair(tmp, emu, nvn, emu_files=emu_files, nvn_files=nvn_files)
            for first, second in ((e, n), (n, e)):
                report = frame_compare.compare_paths(first, second)
                strong = [f for f in report["findings"] if f["strength"] == 1]
                self.assertEqual([f["count"] for f in strong], [1, 3])
                self.assertIn("zero on emulated", strong[0]["detail"])
                self.assertIn("missing or broken on emulated first",
                              frame_compare.format_report(report))

    def test_swapped_arguments_detect_roles_and_same_differences(self):
        with tempfile.TemporaryDirectory() as tmp:
            emu = [pass_emu(0),
                   draw_args_emu(0, 0, ["k1", "k2"]),
                   {"kind": "sampled", "name": "s", "pass": 0, "draw": 0, "stage": 4, "tic": 10,
                    "index": 0, "format": "R8_UNORM", "width": 4, "height": 4, "depth": 1,
                    "level": 0, "layer": 0,
                    "min": [0.0], "max": [1.0], "mean": [0.5], "nan": [0], "inf": [0]}]
            nvn = [pass_nvn(0),
                   draw_args_nvn(0, 0, ["k1", "k2"]),
                   {"kind": "sampled", "name": "s", "pass": 0, "draw": 0, "stage": 1, "tic": 99,
                    "index": 0, "slot": 0, "format": "R16_UNORM", "width": 4, "height": 4,
                    "depth": 1, "level": 0, "layer": 0,
                    "min": [0.0], "max": [1.0], "mean": [0.5], "nan": [0], "inf": [0]}]
            e, n = simple_pair(tmp, emu, nvn)
            normal = frame_compare.compare_paths(e, n)
            swapped = frame_compare.compare_paths(n, e)
            self.assertEqual(swapped["argument_order"], "swapped")
            self.assertEqual(swapped["sides"][0]["label"], "NVN")
            self.assertEqual(swapped["sides"][1]["label"], "emulated")
            self.assertEqual(swapped["coverage"]["draws"]["matched"], 1)
            self.assertEqual(len(swapped["findings"]), len(normal["findings"]))
            self.assertTrue(swapped["findings"])
            text = frame_compare.format_report(swapped)
            self.assertIn("swapped", text.lower())

    def test_malformed_line_is_reported_and_skipped(self):
        with tempfile.TemporaryDirectory() as tmp:
            emu = [pass_emu(0), draw_args_emu(0, 0, ["k1", "k2"])]
            nvn = [pass_nvn(0), draw_args_nvn(0, 0, ["k1", "k2"])]
            e, n = simple_pair(tmp, emu, nvn, emu_malformed=['{"kind": broken'])
            report = frame_compare.compare_paths(e, n)
            self.assertEqual(report["coverage"]["draws"]["matched"], 1)
            self.assertEqual(report["findings"], [])
            self.assertTrue(report["warnings"])
            self.assertTrue(any("malformed" in w.lower() for w in report["warnings"]))
            text = frame_compare.format_report(report)
            self.assertIn("malformed", text.lower())

    def test_conditions_difference_printed_before_findings(self):
        with tempfile.TemporaryDirectory() as tmp:
            emu = [pass_emu(0), draw_args_emu(0, 0, ["k1", "k2"])]
            nvn = [pass_nvn(0), draw_args_nvn(0, 0, ["k1", "k2"])]
            e, n = simple_pair(tmp, emu, nvn, emu_frame_extra={"scene": "tunnel night"},
                               nvn_frame_extra={"scene": "tunnel dusk", "build": "abc"})
            report = frame_compare.compare_paths(e, n)
            self.assertTrue(report["conditions"]["recorded"])
            self.assertTrue(any(d["field"] == "scene" for d in report["conditions"]["differences"]))
            text = frame_compare.format_report(report)
            self.assertLess(text.index("conditions"), text.index("findings"))

    def test_missing_conditions_are_named_and_present_paths_printed(self):
        with tempfile.TemporaryDirectory() as tmp:
            emu = [pass_emu(0, png="emu_present.png"),
                   draw_args_emu(0, 0, ["k1", "k2"]),
                   {"kind": "present", "after_draws": 1, "format": "A8B8G8R8_UNORM", "width": 16,
                    "height": 16, "png": "emu_present.png", "min": [0.0], "max": [1.0],
                    "mean": [0.5], "nan": [0], "inf": [0]}]
            nvn = [pass_nvn(0), draw_args_nvn(0, 0, ["k1", "k2"]),
                   {"kind": "present", "after_draws": 1, "format": "A8B8G8R8_UNORM", "width": 16,
                    "height": 16, "png": "nvn_present.png", "min": [0.0], "max": [1.0],
                    "mean": [0.5], "nan": [0], "inf": [0]}]
            e, n = simple_pair(tmp, emu, nvn)
            report = frame_compare.compare_paths(e, n)
            self.assertFalse(report["conditions"]["recorded"])
            text = frame_compare.format_report(report)
            self.assertIn("not recorded", text)
            self.assertIn("emu_present.png", text)
            self.assertIn("nvn_present.png", text)

    def test_cli_writes_json_and_prints_summary(self):
        with tempfile.TemporaryDirectory() as tmp:
            emu = [pass_emu(0), draw_args_emu(0, 0, ["k1", "k2"])]
            nvn = [pass_nvn(0), draw_args_nvn(0, 0, ["k1", "k2"])]
            e, n = simple_pair(tmp, emu, nvn)
            out = Path(tmp) / "report.json"
            stdout = io.StringIO()
            with contextlib.redirect_stdout(stdout):
                code = frame_compare.main([str(e), str(n), "--json", str(out), "--limit", "5"])
            self.assertEqual(code, 0)
            self.assertTrue(out.exists())
            payload = json.loads(out.read_text())
            self.assertIn("findings", payload)
            self.assertIn("coverage", payload)
            self.assertIn("matched", stdout.getvalue())


if __name__ == "__main__":
    unittest.main()
