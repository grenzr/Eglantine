#!/usr/bin/env python3

# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

import contextlib
import io
import json
import os
from pathlib import Path
import signal
import subprocess
import sys
import tempfile
import time
import unittest
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent))
import flame

ROOT = flame.ROOT
MODULES = [
    {"name": "emulated-gpu", "title": "Emulated GPU", "home": "src/video_core",
     "paths": ["src/video_core"]},
    {"name": "cpu", "title": "CPU", "home": "src/dynarmic", "paths": ["src/dynarmic"]},
    {"name": "shaders", "title": "Shaders", "home": "src/shader_recompiler",
     "paths": ["src/shader_recompiler"]},
]


def make_sample(comm, tid, frames, weight=1, time=None):
    frame_list = []
    for item in frames:
        if isinstance(item, flame.Frame):
            frame_list.append(item)
        else:
            values = list(item) + [None] * 5
            frame_list.append(flame.Frame(values[0], values[1], values[2],
                                          values[3], values[4]))
    return flame.Sample(comm, tid, weight, tuple(frame_list), time)


def ticks_for(seconds):
    return int(round(seconds * flame.clock_ticks()))


def thread_entry(tid, comm, utime, stime, **extra):
    entry = {
        "tid": tid, "comm": comm,
        "utime_before": 0, "stime_before": 0,
        "utime_after": ticks_for(utime), "stime_after": ticks_for(stime),
        "cpu_before": 0.0, "cpu_after": utime + stime,
        "cpu_seconds": utime + stime,
        "busy_pct": None, "born": False, "ended": False,
    }
    entry.update(extra)
    return entry


def make_meta(process_cpu=10.0, wall=5.0, frames=None, threads=None, **extra):
    debug = {
        "available": frames is not None,
        "presents_before": None,
        "presents_after": None,
        "presents": frames,
        "graphics_path_before": "emulated",
        "graphics_path_after": "emulated",
        "note": "debug server answered" if frames is not None else "debug server unavailable",
    }
    if threads is None:
        threads = [{
            "tid": 1, "comm": "gpu", "cpu_seconds": process_cpu,
            "busy_pct": 100.0 * process_cpu / wall if wall else None,
        }]
    meta = {
        "version": 1,
        "wall_seconds": wall,
        "rate": 199,
        "binary": "/build/bin/eglantine",
        "build_id": "b1",
        "has_line_tables": True,
        "any_build": False,
        "repo_root": str(ROOT),
        "git_commit": "c1",
        "perf_cpu_seconds": 0.02,
        "lost_samples": 0,
        "size_limit_hit": False,
        "interrupted": False,
        "process": {"cpu_seconds": process_cpu},
        "threads": threads,
        "debug_server": debug,
        "warnings": [],
    }
    meta.update(extra)
    return meta


def build_recording(module_counts, process_cpu=10.0, frames=100, wall=5.0, **extra):
    meta = make_meta(process_cpu=process_cpu, wall=wall, frames=frames, **extra)
    samples = []
    for name, count in module_counts.items():
        for index in range(count):
            samples.append(make_sample("gpu", 1, [("work", name)]))
    return flame.build_summary(meta, samples, root=ROOT, modules=MODULES)


def setUpModule():
    state = tempfile.TemporaryDirectory()
    unittest.addModuleCleanup(state.cleanup)
    patch = mock.patch.dict(os.environ, {"XDG_STATE_HOME": state.name})
    patch.start()
    unittest.addModuleCleanup(patch.stop)


class PerfScriptParseTest(unittest.TestCase):
    def test_parse_symbols_with_spaces_templates_lambdas_and_lost_mmap(self):
        text = (
            "worker 1  123  10.500000:          7 \n"
            "\t    401122 namespace::Outer<int, std::vector<long, std::allocator<long> > >::run() "
            "const+0x12 (/opt/build-profile/bin/eglantine+0x1122)\n"
            "\t    401000 lambda at /home/x/main.cpp:42 {lambda(int)#1}::operator()(int)+0x4 "
            "(/opt/build-profile/bin/eglantine+0x1000)\n"
            "\n"
            "main-loop  124  10.600000: PERF_RECORD_LOST lost 12\n"
            "main-loop  125  10.700000: PERF_RECORD_MMAP2 123/123: "
            "[0x7f00(0x1000) @ 0 00:00 0 0]: rwxp //anon\n"
            "main-loop  126  10.800000:          3 \n"
            "\t    7f0010 [unknown] (/tmp/perf-123.map+0x10)\n"
            "\n"
        )
        parsed = flame.parse_perf_script(text)
        self.assertEqual(len(parsed.samples), 2)
        first = parsed.samples[0]
        self.assertEqual(first.comm, "worker 1")
        self.assertEqual(first.tid, 123)
        self.assertEqual(first.period, 7)
        self.assertAlmostEqual(first.time, 10.5)
        self.assertEqual(len(first.frames), 2)
        outer = first.frames[0]
        self.assertIn("std::vector<long, std::allocator<long> >", outer.sym)
        self.assertIn("::run() const", outer.sym)
        self.assertFalse(outer.sym.endswith("+0x12"))
        self.assertEqual(outer.symoff, 0x12)
        self.assertEqual(outer.dso, "/opt/build-profile/bin/eglantine")
        self.assertEqual(outer.dsoff, 0x1122)
        lam = first.frames[1]
        self.assertIn("{lambda(int)#1}::operator()(int)", lam.sym)
        self.assertEqual(lam.dsoff, 0x1000)
        second = parsed.samples[1]
        self.assertEqual(second.comm, "main-loop")
        self.assertEqual(second.period, 3)
        self.assertEqual(second.frames[0].sym, "[unknown]")
        self.assertEqual(second.frames[0].dso, "/tmp/perf-123.map")
        self.assertEqual(second.frames[0].dsoff, 0x10)
        self.assertEqual(parsed.lost, 12)
        self.assertEqual(len(parsed.guest_ranges), 1)
        start, end, name = parsed.guest_ranges[0]
        self.assertEqual((start, end, name), (0x7f00, 0x8f00, "//anon"))

    def test_count_lost_samples_sums_records(self):
        completed = subprocess.CompletedProcess(
            ["perf"], 0,
            "a 1 2.0: PERF_RECORD_LOST lost 67\nb 2 2.1: 4 \nc 3 2.2: PERF_RECORD_LOST lost 40\n",
            "")
        self.assertEqual(flame.count_lost_samples("perf.data", runner=lambda cmd: completed), 107)


class AttributionTest(unittest.TestCase):
    def test_charged_skips_system_driver_third_party_unknown_and_root(self):
        modules = {"emulated-gpu", "cpu", "shaders"}
        self.assertEqual(
            flame.charged_module([
                flame.Frame("memcpy", "system"),
                flame.Frame("texture_copy", "emulated-gpu"),
                flame.Frame("helper", "root"),
            ], modules),
            "emulated-gpu")
        self.assertEqual(
            flame.charged_module([
                flame.Frame("malloc", "system"),
                flame.Frame("driver", "gpu driver"),
                flame.Frame("external", "third-party"),
                flame.Frame("mystery", "unknown"),
                flame.Frame("cpu_hot", "cpu"),
            ], modules),
            "cpu")
        self.assertEqual(
            flame.charged_module([
                flame.Frame("helper", "root"),
                flame.Frame("memcpy", "system"),
                flame.Frame("shader_hot", "shaders"),
            ], modules),
            "shaders")
        self.assertEqual(
            flame.charged_module([flame.Frame("memcpy", "system")], modules),
            "system")
        self.assertEqual(
            flame.charged_module([flame.Frame("helper", "root")], modules),
            "root")
        self.assertEqual(
            flame.charged_module([flame.Frame("guest", "guest code"), flame.Frame("host", "cpu")],
                                 modules),
            "guest code")
        self.assertEqual(flame.charged_module([], modules), "unknown")

    def test_summary_charged_and_self_both_sum_to_100_and_sort_by_charged(self):
        samples = [
            make_sample("gpu", 1, [("memcpy", "system"), ("texture_copy", "emulated-gpu"),
                                   ("root_helper", "root")]),
            make_sample("gpu", 1, [("helper", "root"), ("memcpy", "system"),
                                   ("shader_hot", "shaders")]),
            make_sample("gpu", 1, [("guest_fn", "guest code"), ("host", "emulated-gpu")]),
            make_sample("gpu", 1, [("malloc", "system"), ("wait", "gpu driver")]),
            make_sample("gpu", 1, []),
        ]
        summary = flame.build_summary(make_meta(), samples, root=ROOT, modules=MODULES)
        by_name = {item["name"]: item for item in summary["modules"]}
        self.assertAlmostEqual(summary["modules"][0]["charged_pct"], 20.0)
        self.assertAlmostEqual(by_name["emulated-gpu"]["charged_pct"], 20.0)
        self.assertAlmostEqual(by_name["emulated-gpu"]["self_pct"], 0.0)
        self.assertAlmostEqual(by_name["system"]["charged_pct"], 20.0)
        self.assertAlmostEqual(by_name["system"]["self_pct"], 40.0)
        self.assertAlmostEqual(by_name["shaders"]["charged_pct"], 20.0)
        self.assertAlmostEqual(by_name["guest code"]["charged_pct"], 20.0)
        self.assertAlmostEqual(by_name["guest code"]["self_pct"], 20.0)
        self.assertAlmostEqual(by_name["unknown"]["charged_pct"], 20.0)
        self.assertAlmostEqual(by_name["unknown"]["self_pct"], 20.0)
        self.assertAlmostEqual(by_name["root"]["charged_pct"], 0.0)
        self.assertAlmostEqual(by_name["root"]["self_pct"], 20.0)
        self.assertAlmostEqual(sum(item["charged_pct"] for item in summary["modules"]), 100.0)
        self.assertAlmostEqual(sum(item["self_pct"] for item in summary["modules"]), 100.0)
        names = [item["name"] for item in summary["modules"]]
        project_names = [name for name in names if not summary["modules"][names.index(name)]["special"]]
        special_names = [name for name in names if summary["modules"][names.index(name)]["special"]]
        self.assertEqual(project_names, ["emulated-gpu", "shaders"])
        self.assertEqual(special_names, ["guest code", "system", "root", "unknown"])
        project_charged = [item["charged_pct"] for item in summary["modules"]
                           if not item["special"]]
        self.assertEqual(project_charged, sorted(project_charged, reverse=True))
        self.assertEqual(names.index("system") < names.index("root") < names.index("unknown"),
                         True)

    def test_source_file_classification_uses_modules_and_specials(self):
        real = flame.load_modules_config(ROOT)
        self.assertEqual(flame.classify_source(ROOT, real, "src/video_core/foo.cpp"), "emulated-gpu")
        self.assertEqual(flame.classify_source(ROOT, real, "src/dynarmic/x.cpp"), "cpu")
        self.assertEqual(flame.classify_source(ROOT, real, str(ROOT / "src/shader_recompiler/y.cpp")),
                         "shaders")
        self.assertEqual(flame.classify_source(ROOT, real, "src/common/helper.cpp"), "root")
        self.assertEqual(flame.classify_source(ROOT, real, "externals/foo/bar.cpp"), "third-party")
        self.assertEqual(flame.classify_source(ROOT, real, "/usr/include/c++/v1/vector"),
                         "system")
        self.assertEqual(flame.classify_source(
            ROOT, real, "/usr/bin/../lib64/gcc/x86_64-pc-linux-gnu/16/include/c++/16/stop_token"),
            "system")
        self.assertEqual(flame.classify_source(ROOT, real, "??"), "unknown")
        self.assertEqual(flame.classify_source(ROOT, real, ""), "unknown")
        self.assertEqual(flame.classify_main_symbol("_init", "", ROOT, real), "system")
        self.assertEqual(flame.classify_main_symbol("_fini", "", ROOT, real), "system")
        self.assertEqual(flame.classify_main_symbol("helper", "", ROOT, real), "unknown")

    def test_guest_code_and_dso_detection(self):
        self.assertEqual(flame.dso_bucket("/tmp/perf-1234.map"), "guest code")
        self.assertEqual(flame.dso_bucket("/memfd:jitcode (deleted)"), "guest code")
        self.assertEqual(flame.dso_bucket("//anon"), "guest code")
        self.assertEqual(flame.dso_bucket("[JIT]"), "guest code")
        self.assertEqual(
            flame.dso_bucket("[unknown]", 0x7f0010, [(0x7f0000, 0x7f1000, "//anon")]),
            "guest code")
        self.assertEqual(
            flame.dso_bucket("[unknown]", 0x1000, [(0x7f0000, 0x7f1000, "//anon")]),
            "unknown")
        self.assertEqual(flame.dso_bucket("/usr/lib/libnvidia-glcore.so.550.54"), "gpu driver")
        self.assertEqual(flame.dso_bucket("/usr/lib/libvulkan_radeon.so"), "gpu driver")
        self.assertEqual(flame.dso_bucket("/usr/lib/libGLX.so.0"), "gpu driver")
        self.assertEqual(flame.dso_bucket("/usr/lib/libc.so.6"), "system")
        self.assertEqual(flame.dso_bucket("/usr/lib/libQt6Core.so.6"), "system")
        self.assertEqual(flame.dso_bucket("/usr/lib/libdav1d.so.7.0.0"), "video decode")
        self.assertEqual(flame.dso_bucket("/usr/lib/libavcodec.so.63"), "video decode")
        self.assertEqual(flame.dso_bucket("/usr/lib/libswscale.so.10"), "video decode")
        self.assertEqual(flame.dso_bucket("/tmp/perf-vdso.so-HDPrDf"), "system")
        self.assertEqual(flame.dso_bucket("[vdso]"), "system")
        self.assertEqual(flame.dso_bucket("[unknown]"), "unknown")

    def test_video_decode_fallback_only_when_no_real_module(self):
        modules = {"emulated-gpu", "cpu"}
        self.assertEqual(
            flame.charged_module([
                flame.Frame("decode", "video decode"),
                flame.Frame("pthread_cond_wait", "system"),
            ], modules),
            "video decode")
        self.assertEqual(
            flame.charged_module([
                flame.Frame("decode", "video decode"),
                flame.Frame("caller", "emulated-gpu"),
            ], modules),
            "emulated-gpu")


class ProcStatTest(unittest.TestCase):
    def test_stat_parsing_with_spaces_and_parentheses_in_comm(self):
        comm = "weird (name) ) with space"
        rest = ["S"] + ["0"] * 10 + ["120", "80"] + ["0"] * 6
        text = f"4321 ({comm}) " + " ".join(rest)
        parsed_comm, utime, stime = flame.parse_proc_stat(text)
        self.assertEqual(parsed_comm, comm)
        self.assertEqual(utime, 120)
        self.assertEqual(stime, 80)
        self.assertAlmostEqual(
            flame.stat_cpu_seconds(utime, stime), 200.0 / flame.clock_ticks())

    def test_merge_threads_before_after_born_and_ended(self):
        before = {"threads": {
            10: {"comm": "w 1", "utime": 100, "stime": 0, "cpu_seconds": 1.0},
            11: {"comm": "gone", "utime": 5, "stime": 5, "cpu_seconds": 0.1},
        }}
        after = {"threads": {
            10: {"comm": "w 1", "utime": 200, "stime": 0, "cpu_seconds": 2.0},
            12: {"comm": "born", "utime": 10, "stime": 10, "cpu_seconds": 0.2},
        }}
        merged = {entry["tid"]: entry for entry in flame.merge_thread_stats(before, after, 2.0)}
        self.assertAlmostEqual(merged[10]["cpu_seconds"], 1.0)
        self.assertAlmostEqual(merged[10]["busy_pct"], 50.0)
        self.assertEqual(merged[10]["utime_before"], 100)
        self.assertEqual(merged[10]["utime_after"], 200)
        self.assertIsNone(merged[11]["cpu_seconds"])
        self.assertIsNone(merged[11]["busy_pct"])
        self.assertTrue(merged[11]["ended"])
        self.assertAlmostEqual(merged[12]["cpu_seconds"], 0.2)
        self.assertAlmostEqual(merged[12]["busy_pct"], 10.0)
        self.assertTrue(merged[12]["born"])

    def test_thread_name_truncation_and_grouping(self):
        self.assertEqual(len(flame.thread_comm({"comm": "x" * 40})), 15)
        self.assertEqual(flame.thread_base_name("worker 1"), "worker")
        self.assertEqual(flame.thread_base_name("worker 12"), "worker")
        self.assertEqual(flame.thread_base_name("worker-2"), "worker")
        self.assertEqual(flame.thread_base_name("worker_3"), "worker")
        self.assertEqual(flame.thread_base_name("worker"), "worker")
        self.assertEqual(flame.thread_base_name("guest worker 7"), "guest worker")
        self.assertEqual(flame.thread_base_name("123"), "123")
        display, base = flame.thread_group_for("long-name-" + "a" * 20)
        self.assertLessEqual(len(display), 15)
        self.assertTrue(base)

    def test_summary_groups_numeric_threads_and_marks_limiting_threads(self):
        threads = [
            {"tid": 1, "comm": "worker 1", "cpu_seconds": 0.3, "busy_pct": 30.0},
            {"tid": 2, "comm": "worker 2", "cpu_seconds": 0.3, "busy_pct": 30.0},
            {"tid": 3, "comm": "jit-worker", "cpu_seconds": 0.9, "busy_pct": 90.0},
        ]
        samples = [
            make_sample("worker 1", 1, [("gpu_work", "emulated-gpu")]),
            make_sample("worker 2", 2, [("gpu_work", "emulated-gpu")]),
            make_sample("jit-worker", 3, [("cpu_work", "cpu")]),
        ]
        summary = flame.build_summary(
            make_meta(process_cpu=1.5, wall=1.0, frames=None, threads=threads),
            samples, root=ROOT, modules=MODULES)
        groups = {item["name"]: item for item in summary["threads"]}
        self.assertEqual([item["name"] for item in summary["threads"]],
                         ["jit-worker", "worker"])
        self.assertEqual(groups["worker"]["count"], 2)
        self.assertAlmostEqual(groups["worker"]["busy_pct"], 60.0)
        self.assertFalse(groups["worker"]["limiting"])
        self.assertTrue(groups["jit-worker"]["limiting"])
        self.assertEqual(groups["jit-worker"]["top"][0]["name"], "cpu")
        self.assertEqual(groups["worker"]["top"][0]["name"], "emulated-gpu")

    def test_no_frames_and_no_samples(self):
        meta = make_meta(process_cpu=2.0, wall=4.0, frames=None)
        summary = flame.build_summary(
            meta, [make_sample("gpu", 1, [("work", "cpu")])], root=ROOT, modules=MODULES)
        self.assertEqual(summary["metric"], "CPU ms per second")
        self.assertIsNone(summary["cpu"]["ms_per_frame"])
        self.assertAlmostEqual(summary["cpu"]["cpu_ms_per_s"], 500.0)
        self.assertEqual(summary["modules"][0]["charged_ms"], 500.0)
        text = flame.report_text(summary)
        self.assertIn("presents: unavailable", text)
        empty_meta = make_meta(process_cpu=0.0, wall=0.0, frames=None, threads=[])
        empty = flame.build_summary(empty_meta, [], root=ROOT, modules=MODULES)
        self.assertEqual(empty["modules"], [])
        self.assertEqual(empty["samples"]["total"], 0)
        empty_text = flame.report_text(empty)
        self.assertIn("no samples recorded", empty_text)
        empty_html = flame.render_html(empty, [])
        self.assertIn("No samples recorded.", empty_html)
        zero_frames = make_meta(process_cpu=1.0, wall=1.0, frames=0)
        zero_summary = flame.build_summary(
            zero_frames, [make_sample("gpu", 1, [("work", "cpu")])], root=ROOT, modules=MODULES)
        self.assertEqual(zero_summary["metric"], "CPU ms per second")
        self.assertFalse(flame.valid_frames(zero_summary))


class CompareTest(unittest.TestCase):
    def test_compare_uses_ms_per_frame_and_flags_within_noise(self):
        a = build_recording({"emulated-gpu": 50, "cpu": 50}, process_cpu=10.0, frames=100)
        b = build_recording({"emulated-gpu": 52, "cpu": 48}, process_cpu=10.0, frames=100)
        result = flame.compare_summaries(a, b)
        self.assertEqual(result["unit"], "ms per frame")
        self.assertTrue(result["both_have_frames"])
        self.assertEqual(result["warnings"], [])
        rows = {item["name"]: item for item in result["modules"]}
        gpu = rows["emulated-gpu"]
        self.assertAlmostEqual(gpu["a_charged"], 50.0)
        self.assertAlmostEqual(gpu["b_charged"], 52.0)
        self.assertAlmostEqual(gpu["charged_diff"], 2.0)
        self.assertTrue(gpu["charged_within_noise"])
        self.assertGreater(gpu["charged_noise"], 2.0)
        text = flame.compare_text(result)
        self.assertIn("ms per frame", text)
        self.assertIn("noise", text)

    def test_compare_flags_change_outside_noise(self):
        a = build_recording({"emulated-gpu": 50, "cpu": 50}, process_cpu=10.0, frames=100)
        b = build_recording({"emulated-gpu": 95, "cpu": 5}, process_cpu=10.0, frames=100)
        result = flame.compare_summaries(a, b)
        rows = {item["name"]: item for item in result["modules"]}
        gpu = rows["emulated-gpu"]
        self.assertAlmostEqual(gpu["charged_diff"], 45.0)
        self.assertFalse(gpu["charged_within_noise"])
        self.assertLess(gpu["charged_noise"], abs(gpu["charged_diff"]))
        self.assertEqual({item["name"] for item in result["modules"][:2]},
                         {"emulated-gpu", "cpu"})

    def test_compare_falls_back_to_cpu_ms_per_second_without_frame_counts(self):
        a = build_recording({"emulated-gpu": 50, "cpu": 50}, process_cpu=10.0, frames=100, wall=5.0)
        b = build_recording({"emulated-gpu": 50, "cpu": 50}, process_cpu=10.0, frames=None, wall=5.0)
        result = flame.compare_summaries(a, b)
        self.assertEqual(result["unit"], "CPU ms per second")
        self.assertTrue(any("frame counts are not available" in item for item in result["warnings"]))
        row = {item["name"]: item for item in result["modules"]}["emulated-gpu"]
        self.assertAlmostEqual(row["a_charged"], 1000.0)
        self.assertAlmostEqual(row["b_charged"], 1000.0)
        self.assertAlmostEqual(row["charged_diff"], 0.0)
        self.assertTrue(row["charged_within_noise"])

    def test_compare_warns_when_build_or_mode_conditions_differ(self):
        a = build_recording({"cpu": 10}, process_cpu=1.0, frames=10, build_id="a",
                            git_commit="one", rate=199, binary="/a/eglantine")
        b = build_recording({"cpu": 10}, process_cpu=1.0, frames=10, build_id="b",
                            git_commit="two", rate=99, binary="/b/eglantine")
        b["meta"]["debug_server"]["graphics_path_after"] = "vtx_hle"
        b["meta"]["debug_server"]["graphics_path_before"] = "vtx_hle"
        result = flame.compare_summaries(a, b)
        joined = "\n".join(result["warnings"])
        self.assertIn("binary differs", joined)
        self.assertIn("build id differs", joined)
        self.assertIn("git commit differs", joined)
        self.assertIn("sample rate differs", joined)
        self.assertIn("graphics mode differs", joined)

    def test_compare_threads_normalisation_and_noise(self):
        threads_a = [{"tid": 1, "comm": "worker", "cpu_seconds": 4.0, "busy_pct": 80.0}]
        threads_b = [{"tid": 1, "comm": "worker", "cpu_seconds": 6.0, "busy_pct": 90.0}]
        a = flame.build_summary(
            make_meta(process_cpu=8.0, wall=5.0, frames=100, threads=threads_a),
            [make_sample("worker", 1, [("work", "cpu")], weight=100)],
            root=ROOT, modules=MODULES)
        b = flame.build_summary(
            make_meta(process_cpu=12.0, wall=6.666666666666667, frames=100, threads=threads_b),
            [make_sample("worker", 1, [("work", "cpu")], weight=100)],
            root=ROOT, modules=MODULES)
        result = flame.compare_summaries(a, b)
        row = {item["name"]: item for item in result["threads"]}["worker"]
        self.assertAlmostEqual(row["a_value"], 40.0)
        self.assertAlmostEqual(row["b_value"], 60.0)
        self.assertAlmostEqual(row["diff"], 20.0)
        self.assertAlmostEqual(row["a_busy_pct"], 80.0)
        self.assertAlmostEqual(row["b_busy_pct"], 90.0)
        self.assertAlmostEqual(row["busy_diff"], 10.0)
        self.assertFalse(row["a_limiting"])
        self.assertTrue(row["b_limiting"])

    def test_compare_no_sample_recordings_do_not_fail(self):
        empty = flame.build_summary(
            make_meta(process_cpu=0.0, wall=0.0, frames=None, threads=[]),
            [], root=ROOT, modules=MODULES)
        result = flame.compare_summaries(empty, empty)
        self.assertEqual(result["modules"], [])
        self.assertEqual(result["threads"], [])
        text = flame.compare_text(result)
        self.assertIn("no module samples", text)
        self.assertIn("no thread samples", text)


class EscapeAndHtmlTest(unittest.TestCase):
    def test_escape_html_and_json_for_script(self):
        escaped = flame.escape_html('<img src="x">&</img>')
        self.assertEqual(escaped, "&lt;img src=&quot;x&quot;&gt;&amp;&lt;/img&gt;")
        payload = "<script>alert(\"x\")</script> & </script>\u2028\u2029"
        encoded = flame.json_for_script({"name": payload})
        self.assertNotIn("<", encoded)
        self.assertNotIn(">", encoded)
        self.assertNotIn("&", encoded)
        self.assertNotIn("\u2028", encoded)
        self.assertNotIn("\u2029", encoded)
        self.assertEqual(json.loads(encoded)["name"], payload)

    def test_html_escapes_module_and_symbol_names_and_contains_single_script_tag(self):
        modules = [{"name": '<bad>&"module"', "title": "Bad", "home": "src/bad",
                    "paths": ["src/bad"]}]
        symbol = "</script><script>alert('x')</script>"
        meta = make_meta()
        samples = [make_sample("gpu", 1, [(symbol, '<bad>&"module"')])]
        summary = flame.build_summary(meta, samples, root=ROOT, modules=modules)
        html = flame.render_html(summary, samples)
        self.assertNotIn("</script><script>", html)
        self.assertNotIn(symbol, html)
        self.assertIn("\\u003c/script\\u003e", html)
        self.assertIn("&lt;bad&gt;&amp;&quot;module&quot;", html)
        self.assertEqual(html.count("</script>"), 1)
        self.assertNotIn("https://", html)
        self.assertNotIn("<script src", html)
        self.assertNotIn("<link", html)

    def test_html_merges_small_frames_and_keeps_size_small(self):
        meta = make_meta(threads=[{"tid": 1, "comm": "worker", "cpu_seconds": 2.0,
                                   "busy_pct": 40.0}])
        samples = [make_sample("worker", 1, [("big", "cpu")], weight=1000)]
        for index in range(2000):
            samples.append(make_sample("worker", 1, [(f"tiny_{index}", "cpu")], weight=1))
        summary = flame.build_summary(meta, samples, root=ROOT, modules=MODULES)
        roots, total = flame.build_tree(meta, samples)
        root = roots["worker"]
        pruned, count = flame.prune_roots(roots, total, 0.001, 100000)
        children = {item.name: item for item in pruned["worker"].children.values()}
        self.assertIn("big", children)
        self.assertIn("(other)", children)
        self.assertAlmostEqual(children["(other)"].weight, 2000.0 * 2.0 / 3000.0)
        self.assertAlmostEqual(sum(item.weight for item in children.values()),
                               pruned["worker"].weight)
        self.assertAlmostEqual(pruned["worker"].weight, 2.0)
        self.assertAlmostEqual(total, 10.0)
        self.assertLess(count, 12)
        html = flame.render_html(summary, samples)
        self.assertIn("(other)", html)
        self.assertLess(len(html), 1500000)

    def test_write_report_files_and_build_help(self):
        with tempfile.TemporaryDirectory() as tmp:
            directory = Path(tmp)
            meta = make_meta()
            samples = [make_sample("gpu", 1, [("work", "cpu")])]
            summary = flame.build_summary(meta, samples, root=ROOT, modules=MODULES)
            flame.write_report_files(directory, summary, samples)
            saved = json.loads((directory / "summary.json").read_text())
            self.assertEqual(saved["modules"][0]["name"], "cpu")
            self.assertTrue((directory / "flame.html").is_file())
            self.assertIn("Flame report", (directory / "flame.html").read_text())
        stdout = io.StringIO()
        with contextlib.redirect_stdout(stdout):
            self.assertEqual(flame.main(["build-help"]), 0)
        help_text = stdout.getvalue()
        self.assertIn("build-profile", help_text)
        self.assertIn("-fno-omit-frame-pointer", help_text)
        self.assertIn("-gline-tables-only", help_text)
        self.assertIn("-DYUZU_TESTS=OFF", help_text)
        self.assertIn("yuzu eden-cli", help_text)
        self.assertIn("CMAKE_IGNORE_PREFIX_PATH", help_text)
        self.assertIn("pcre2", help_text)
        self.assertEqual(flame.conda_prefixes("/opt/miniconda3/bin:/usr/bin:/opt/miniconda3/condabin"),
                         ["/opt/miniconda3"])
        with_conda = flame.build_instructions("/opt/miniconda3/bin:/usr/bin")
        self.assertIn('-DCMAKE_IGNORE_PREFIX_PATH="/opt/miniconda3"', with_conda)
        self.assertNotIn('-DCMAKE_IGNORE_PREFIX_PATH="', flame.build_instructions("/usr/bin"))

    def test_truncated_perf_data_message(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = Path(tmp) / "perf.data"
            path.write_bytes(b"PERFILE2 truncated")
            runner = lambda cmd: subprocess.CompletedProcess(
                cmd, 1, "", "Warning: file truncated or incomplete")
            with self.assertRaises(flame.FlameError) as caught:
                flame.read_perf_script(path, runner=runner)
            message = str(caught.exception)
            self.assertIn("truncated", message.lower())
            self.assertIn(str(path), message)
            empty = Path(tmp) / "empty.data"
            empty.write_bytes(b"")
            with self.assertRaises(flame.FlameError) as caught:
                flame.read_perf_script(empty)
            self.assertIn("empty or truncated", str(caught.exception))
            self.assertIn("truncated", flame.perf_script_error(path, "truncated").lower())
            self.assertIn("truncated",
                          flame.perf_script_error(path, "incompatible file format").lower())


class ReturnAddressTest(unittest.TestCase):
    def test_return_addresses_use_vaddr_minus_one_and_separate_cache_keys(self):
        self.assertEqual(flame.symbol_query_address(0x1000, False), 0x1000)
        self.assertEqual(flame.symbol_query_address(0x1000, True), 0x0fff)
        binary = sys.executable
        elf = flame.parse_elf(binary)
        segment = next(item for item in elf.segments if item[2] > 0x100)
        offset = segment[0] + 0x100
        exact = elf.offset_to_vaddr(offset)
        self.assertIsNotNone(exact)
        seen = []
        def fake_symbolizer(binary_path, addresses):
            seen.extend(addresses)
            result = {}
            for address in addresses:
                if address == exact:
                    result[address] = [("leaf_fn", "src/video_core/a.cpp")]
                elif address == exact - 1:
                    result[address] = [("caller_fn", "src/dynarmic/b.cpp")]
                else:
                    result[address] = [("other", "src/common/other.cpp")]
            return result
        meta = {"binary": binary, "repo_root": str(ROOT)}
        frame = flame.PerfFrame(0, "raw", 0, binary, offset)
        parsed = flame.ParsedScript([
            flame.RawSample("t", 1, 1.0, 1, (frame,)),
            flame.RawSample("t", 1, 2.0, 1, (frame, frame)),
        ], 0, [])
        attributed, _ = flame.attribute_script(meta, parsed, root=ROOT, symbolizer=fake_symbolizer)
        self.assertEqual(set(seen), {exact, exact - 1})
        self.assertEqual(attributed[0].frames[0].function, "leaf_fn")
        self.assertEqual(attributed[0].frames[0].module, "emulated-gpu")
        self.assertEqual([f.function for f in attributed[1].frames], ["leaf_fn", "caller_fn"])
        self.assertEqual([f.module for f in attributed[1].frames], ["emulated-gpu", "cpu"])
        self.assertEqual(attributed[1].frames[1].file, "src/dynarmic/b.cpp")

    def test_wait_list_files_exist_and_contain_function_names(self):
        required = {"PhysicalCore::Idle", "CpuManager::MultiCoreRunIdleThread",
                    "KSpinLock::Lock", "SpinPause", "CpuRelax", "WaitFor",
                    "WaitForFlag", "Event::SpinFor", "Pause", "GpuSplit::Backoff",
                    "Context::SetGuestMemory", "SpinLock::Lock", "LockContended"}
        names = {name for _path, name in flame.WAIT_FUNCTIONS}
        self.assertTrue(required <= names, required - names)
        for relative, name in flame.WAIT_FUNCTIONS:
            path = ROOT / relative
            self.assertTrue(path.is_file(), relative)
            self.assertIn(name, path.read_text(encoding="utf-8", errors="replace"), relative)
        idle_file = str(ROOT / "src/core/hle/kernel/physical_core.cpp")
        split_file = str(ROOT / "src/video_core/gpu_split.cpp")
        self.assertTrue(flame.frame_is_wait_function(
            flame.Frame("Kernel::PhysicalCore::Idle(Kernel::KernelCore&)", "kernel-services",
                        idle_file), ROOT))
        self.assertFalse(flame.frame_is_wait_function(
            flame.Frame("Kernel::PhysicalCore::Idle(Kernel::KernelCore&)", "kernel-services",
                        str(ROOT / "src/common/thread.cpp")), ROOT))
        self.assertTrue(flame.frame_is_wait_function(
            flame.Frame("Backoff", "emulated-gpu", split_file), ROOT))
        self.assertFalse(flame.frame_is_wait_function(
            flame.Frame("VideoCommon::GpuSplit::WaitFor(unsigned long, VideoCommon::DrainSite)",
                        "emulated-gpu", split_file), ROOT))
        progress_file = str(ROOT / "src/common/progress_counter.h")
        context_file = str(ROOT / "src/video_core/renderer_vulkan/nvn/nvn_context.cpp")
        self.assertTrue(flame.frame_is_wait_function(
            flame.Frame("Common::ProgressCounter::WaitFor(unsigned long, "
                        "std::chrono::duration<long, std::ratio<1, 1000000000> >)",
                        "root", progress_file), ROOT))
        self.assertTrue(flame.frame_is_wait_function(
            flame.Frame("Vulkan::Nvn::Context::SetGuestMemory(VideoCommon::Nvn::GuestMemory*)",
                        "nvn", context_file), ROOT))


class WaitingAndTimeModelTest(unittest.TestCase):
    def test_waiting_attribution_would_be_module_and_limit_marker(self):
        idle_file = str(ROOT / "src/core/hle/kernel/physical_core.cpp")
        common_file = str(ROOT / "src/common/progress_counter.h")
        split_file = str(ROOT / "src/video_core/gpu_split.cpp")
        threads = [
            thread_entry(1, "wait-thread", 0.8, 0.2),
            thread_entry(2, "busy-thread", 0.9, 0.0),
        ]
        meta = make_meta(process_cpu=1.9, wall=1.0, frames=None, threads=threads)
        samples = [
            make_sample("wait-thread", 1, [
                flame.Frame("CpuRelax", "root", common_file),
                flame.Frame("PhysicalCore::Idle", "kernel-services", idle_file),
            ]),
            make_sample("wait-thread", 1, [
                flame.Frame("CompileAhead", "kernel-services", idle_file),
                flame.Frame("PhysicalCore::Idle", "kernel-services", idle_file),
            ]),
            make_sample("wait-thread", 1, [
                flame.Frame("Backoff", "emulated-gpu", split_file),
            ]),
            make_sample("busy-thread", 2, [("gpu_work", "emulated-gpu")]),
        ]
        all_modules = flame.load_modules_config(ROOT)
        summary = flame.build_summary(meta, samples, root=ROOT, modules=all_modules)
        by_name = {item["name"]: item for item in summary["modules"]}
        self.assertAlmostEqual(by_name["waiting (spin)"]["charged_seconds"], 0.8 * 2 / 3, places=6)
        self.assertAlmostEqual(by_name["waiting (spin)"]["self_seconds"], 0.0)
        self.assertAlmostEqual(by_name["kernel-services"]["charged_seconds"], 0.8 / 3, places=6)
        self.assertAlmostEqual(by_name["kernel"]["charged_seconds"], 0.2, places=6)
        self.assertAlmostEqual(by_name["kernel"]["self_seconds"], 0.2, places=6)
        self.assertAlmostEqual(sum(item["charged_seconds"] for item in summary["modules"]), 1.9)
        self.assertAlmostEqual(sum(item["self_seconds"] for item in summary["modules"]), 1.9)
        waiting_by = {item["name"]: item for item in summary["waiting"]["by_module"]}
        self.assertAlmostEqual(waiting_by["kernel-services"]["seconds"], 0.8 / 3, places=6)
        self.assertAlmostEqual(waiting_by["emulated-gpu"]["seconds"], 0.8 / 3, places=6)
        threads_by = {item["name"]: item for item in summary["threads"]}
        wait_thread = threads_by["wait-thread"]
        self.assertAlmostEqual(wait_thread["busy_pct"], 100.0)
        self.assertAlmostEqual(wait_thread["waiting_pct"], 100.0 * (0.8 * 2 / 3), places=6)
        self.assertFalse(wait_thread["limiting"])
        self.assertTrue(threads_by["busy-thread"]["limiting"])
        text = flame.report_text(summary)
        self.assertIn("waiting (spin):", text)
        self.assertIn("would have been charged to:", text)

    def test_waitfor_progress_counter_is_waiting(self):
        progress_file = str(ROOT / "src/common/progress_counter.h")
        meta = make_meta(process_cpu=1.0, wall=1.0, frames=None,
                         threads=[thread_entry(1, "NvnEncode", 1.0, 0.0)])
        samples = [make_sample("NvnEncode", 1, [
            flame.Frame("Common::ProgressCounter::WaitFor(unsigned long, "
                        "std::chrono::duration<long, std::ratio<1, 1000000000> >)",
                        "root", progress_file, 130, None, 105, progress_file)
        ])]
        summary = flame.build_summary(meta, samples, root=ROOT, modules=MODULES)
        waiting = {entry["display"]: entry for entry in summary["functions"]["waiting"]}
        self.assertIn("Common::ProgressCounter::WaitFor", waiting)
        self.assertEqual(waiting["Common::ProgressCounter::WaitFor"]["module"],
                         "waiting (spin)")
        self.assertAlmostEqual(waiting["Common::ProgressCounter::WaitFor"]["own_seconds"], 1.0)
        modules = {item["name"]: item for item in summary["modules"]}
        self.assertAlmostEqual(modules["waiting (spin)"]["charged_seconds"], 1.0)

    def test_per_thread_utime_split_stime_kernel_ghost_remainder_and_unknown(self):
        threads = [
            thread_entry(1, "t1", 2.0, 0.5),
            thread_entry(2, "t2", 0.7, 0.3),
        ]
        meta = make_meta(
            process_cpu=4.5, wall=3.0, frames=300, threads=threads,
            timing={"snapshot_seconds": 3.0, "status_seconds": 3.0})
        samples = [
            make_sample("t1", 1, [("video", "emulated-gpu")], weight=1, time=1.0),
            make_sample("t1", 1, [("cpu", "cpu")], weight=3, time=2.0),
            make_sample("dav1d-worker", 3, [("decode", "video decode")], weight=2, time=2.5),
        ]
        summary = flame.build_summary(meta, samples, root=ROOT, modules=MODULES)
        self.assertAlmostEqual(summary["cpu"]["total_seconds"], 4.5)
        self.assertAlmostEqual(summary["cpu"]["known_thread_seconds"], 3.5)
        self.assertAlmostEqual(summary["cpu"]["remainder_seconds"], 1.0)
        self.assertAlmostEqual(sum(m["charged_seconds"] for m in summary["modules"]), 4.5)
        self.assertAlmostEqual(sum(m["self_seconds"] for m in summary["modules"]), 4.5)
        self.assertAlmostEqual(sum(m["charged_pct"] for m in summary["modules"]), 100.0)
        by_name = {item["name"]: item for item in summary["modules"]}
        self.assertAlmostEqual(by_name["emulated-gpu"]["charged_seconds"], 0.5)
        self.assertAlmostEqual(by_name["cpu"]["charged_seconds"], 1.5)
        self.assertAlmostEqual(by_name["video decode"]["charged_seconds"], 1.0)
        self.assertAlmostEqual(by_name["unknown"]["charged_seconds"], 0.7)
        self.assertAlmostEqual(by_name["unknown"]["self_seconds"], 0.7)
        self.assertAlmostEqual(by_name["kernel"]["charged_seconds"], 0.8)
        self.assertAlmostEqual(by_name["kernel"]["self_seconds"], 0.8)
        threads_by = {item["name"]: item for item in summary["threads"]}
        self.assertAlmostEqual(threads_by["t1"]["cpu_seconds"], 2.5)
        self.assertAlmostEqual(threads_by["t1"]["busy_pct"], 100.0 * 2.5 / 3.0)
        self.assertAlmostEqual(threads_by["t1"]["user_seconds"], 2.0)
        self.assertAlmostEqual(threads_by["t1"]["kernel_seconds"], 0.5)
        self.assertAlmostEqual(threads_by["t2"]["cpu_seconds"], 1.0)
        self.assertAlmostEqual(threads_by["dav1d-worker"]["cpu_seconds"], 1.0)
        top = {item["name"]: item for item in threads_by["t1"]["top"]}
        self.assertAlmostEqual(top["cpu"]["charged_pct"], 60.0)
        self.assertAlmostEqual(top["cpu"]["charged_ms"], 15.0 * 1.5 / 4.5)
        self.assertNotIn("(remainder)", threads_by)

    def test_no_sample_thread_utime_goes_to_unknown_and_remainder_line(self):
        threads = [thread_entry(1, "t1", 1.0, 0.0)]
        meta = make_meta(process_cpu=3.0, wall=2.0, frames=None, threads=threads)
        samples = [make_sample("t1", 1, [("work", "cpu")], weight=5)]
        summary = flame.build_summary(meta, samples, root=ROOT, modules=MODULES)
        self.assertAlmostEqual(sum(m["charged_seconds"] for m in summary["modules"]), 3.0)
        threads_by = {item["name"]: item for item in summary["threads"]}
        self.assertIn("(remainder)", threads_by)
        self.assertAlmostEqual(threads_by["(remainder)"]["cpu_seconds"], 2.0)
        self.assertAlmostEqual(threads_by["(remainder)"]["busy_pct"], 100.0)
        self.assertEqual(threads_by["(remainder)"]["top"][0]["name"], "unknown")
        self.assertAlmostEqual(threads_by["(remainder)"]["top"][0]["charged_pct"], 100.0)

    def test_timing_intervals_and_old_recording_fallback(self):
        threads = [thread_entry(1, "gpu", 2.0, 0.0)]
        meta = make_meta(
            process_cpu=2.0, wall=99.0, frames=100, threads=threads,
            timing={"snapshot_seconds": 2.0, "status_seconds": 4.0})
        samples = [make_sample("gpu", 1, [("work", "cpu")], weight=1)]
        summary = flame.build_summary(meta, samples, root=ROOT, modules=MODULES)
        self.assertAlmostEqual(summary["cpu"]["snapshot_seconds"], 2.0)
        self.assertAlmostEqual(summary["cpu"]["status_seconds"], 4.0)
        self.assertAlmostEqual(summary["cpu"]["cpu_rate"], 1.0)
        self.assertAlmostEqual(summary["cpu"]["frame_rate"], 25.0)
        self.assertAlmostEqual(summary["cpu"]["ms_per_frame"], 40.0)
        self.assertAlmostEqual(summary["modules"][0]["charged_ms"], 40.0)
        self.assertAlmostEqual(summary["threads"][0]["busy_pct"], 100.0)
        old_meta = make_meta(process_cpu=2.0, wall=5.0, frames=100, threads=threads)
        old_meta.pop("timing", None)
        old_threads = [{"tid": 1, "comm": "gpu", "cpu_seconds": 2.0}]
        old_meta["threads"] = old_threads
        old_summary = flame.build_summary(old_meta, samples, root=ROOT, modules=MODULES)
        self.assertAlmostEqual(old_summary["cpu"]["snapshot_seconds"], 5.0)
        self.assertAlmostEqual(old_summary["cpu"]["status_seconds"], 5.0)
        self.assertAlmostEqual(old_summary["cpu"]["ms_per_frame"], 20.0)
        self.assertAlmostEqual(old_summary["threads"][0]["busy_pct"], 40.0)

    def test_debug_status_asks_zero_fps_window(self):
        captured = []
        def runner(command):
            captured.append(command)
            return subprocess.CompletedProcess(
                command, 0, json.dumps({"presents": 12, "graphics_path": "emulated"}), "")
        result = flame.query_debug_status(runner=runner)
        self.assertTrue(result["available"])
        self.assertEqual(result["presents"], 12)
        self.assertIn('"fps_window_ms":0', captured[0][-1])
        self.assertIsNotNone(result["monotonic"])

    def test_block_noise_is_used_in_compare(self):
        def block_summary(per_block):
            threads = [thread_entry(1, "gpu", 10.0, 0.0)]
            meta = make_meta(
                process_cpu=10.0, wall=10.0, frames=1000, threads=threads,
                timing={"snapshot_seconds": 10.0, "status_seconds": 10.0})
            samples = []
            for block in range(10):
                shares = per_block[block]
                counts = {}
                allocated = 0
                names = list(shares)
                for name in names[:-1]:
                    count = int(round(shares[name] * 100))
                    counts[name] = count
                    allocated += count
                counts[names[-1]] = max(0, 100 - allocated)
                for offset in range(100):
                    time = block + (offset + 0.5) / 100.0
                    for name in names:
                        if offset < counts[name]:
                            samples.append(make_sample(
                                "gpu", 1, [("work", name)], weight=1, time=time))
            return flame.build_summary(meta, samples, root=ROOT, modules=MODULES)
        a_change = block_summary([{"emulated-gpu": 0.4, "cpu": 0.6}] * 10)
        b_change = block_summary([{"emulated-gpu": 0.2, "cpu": 0.8}] * 10)
        result = flame.compare_summaries(a_change, b_change)
        row = {item["name"]: item for item in result["modules"]}["emulated-gpu"]
        self.assertFalse(row["charged_within_noise"])
        self.assertGreater(abs(row["charged_diff"]), row["charged_noise"])
        self.assertLess(row["charged_noise"], 1.0)
        varying = [0.30, 0.50] * 5
        a_noisy = block_summary([
            {"emulated-gpu": share, "cpu": 1.0 - share} for share in varying])
        b_noisy = block_summary([{"emulated-gpu": 0.40, "cpu": 0.60}] * 10)
        noisy_result = flame.compare_summaries(a_noisy, b_noisy)
        noisy_row = {item["name"]: item for item in noisy_result["modules"]}["emulated-gpu"]
        self.assertTrue(noisy_row["charged_within_noise"])
        self.assertGreater(noisy_row["charged_noise"], 1.0)
        self.assertIn("weak evidence", flame.compare_text(result))
        self.assertIn("scenes must match", flame.compare_text(result))
        self.assertIn("within noise", flame.compare_text(result))

    def test_thread_row_without_samples_is_not_a_change(self):
        with_rest = make_meta(process_cpu=1.1, wall=1.0, frames=None,
                              threads=[thread_entry(1, "gpu", 1.0, 0.0)])
        without_rest = make_meta(process_cpu=1.0, wall=1.0, frames=None,
                                 threads=[thread_entry(1, "gpu", 1.0, 0.0)])
        samples = [make_sample("gpu", 1, [("work", "emulated-gpu")])]
        result = flame.compare_summaries(
            flame.build_summary(with_rest, samples, root=ROOT, modules=MODULES),
            flame.build_summary(without_rest, samples, root=ROOT, modules=MODULES))
        rows = {item["name"]: item for item in result["threads"]}
        self.assertIsNone(rows["(remainder)"]["within_noise"])


class ReportingLayoutTest(unittest.TestCase):
    def test_report_filters_top_rows_and_all_shows_them(self):
        threads = [
            thread_entry(1, "big-thread", 99.99, 0.0),
            thread_entry(2, "lil-thread", 0.01, 0.0),
        ]
        meta = make_meta(process_cpu=100.0, wall=100.0, frames=None, threads=threads)
        samples = [
            make_sample("big-thread", 1, [("big", "emulated-gpu")], weight=9999),
            make_sample("lil-thread", 2, [("tiny", "shaders")], weight=1),
        ]
        summary = flame.build_summary(meta, samples, root=ROOT, modules=MODULES)
        names = [item["name"] for item in summary["modules"]]
        self.assertEqual(names[:2], ["emulated-gpu", "shaders"])
        text = flame.report_text(summary)
        self.assertIn("project modules:", text)
        self.assertIn("special buckets:", text)
        self.assertIn("more, --all shows them", text)
        self.assertIn("big-thread", text)
        self.assertTrue(any(line.startswith("big-thread") for line in text.splitlines()))
        self.assertFalse(any(line.startswith("lil-thread") for line in text.splitlines()))
        module_text = text.split("functions (top 10", 1)[0]
        self.assertNotIn("shaders", module_text)
        all_text = flame.report_text(summary, show_all=True)
        self.assertTrue(any(line.startswith("lil-thread") for line in all_text.splitlines()))
        self.assertIn("shaders", all_text.split("functions (top 10", 1)[0])
        self.assertNotIn("more, --all shows them", all_text)
        html = flame.render_html(summary, samples)
        self.assertLess(html.index("Project modules"), html.index("Special buckets"))
        self.assertIn("wrap.clientWidth", html)
        self.assertIn("w*weightOf(ch[i])/fullWeight", html)
        self.assertIn("Math.max(weightOf(node),childTotal)", html)
        self.assertIn("width:100%", html)
        self.assertNotEqual(flame.module_color("waiting (spin)"), flame.module_color("kernel"))
        self.assertNotEqual(flame.module_color("video decode"), flame.module_color("guest code"))
        self.assertEqual(flame.module_color("emulated-gpu"), flame.module_color("emulated-gpu"))
        self.assertIn("Functions", html)
        self.assertLess(html.index("<h2 id=\"functions\">"), html.index("Flame graph"))
        self.assertIn("data-module", html)
        self.assertIn("Clear filters", html)
        self.assertIn("Clear selection", html)
        self.assertIn("uncertain", html)
        self.assertIn("keydown", html)
        self.assertNotIn("top frames", html)


class FunctionViewTest(unittest.TestCase):
    def test_symbolizer_start_line_and_start_file_separate_lambdas(self):
        import sys as test_sys
        binary = test_sys.executable
        elf = flame.parse_elf(binary)
        segment = next(item for item in elf.segments if item[2] > 0x400)
        offset_one = segment[0] + 0x200
        offset_two = segment[0] + 0x204
        vaddr_one = elf.offset_to_vaddr(offset_one)
        vaddr_two = elf.offset_to_vaddr(offset_two)
        relative = "src/video_core/a.cpp"
        def fake_symbolizer(binary_path, addresses):
            result = {}
            for address in addresses:
                if address == vaddr_one:
                    result[address] = [("operator()", relative, 434, 431, relative)]
                elif address == vaddr_two:
                    result[address] = [("operator()", relative, 434, 3318, relative)]
                else:
                    result[address] = [("operator()", relative, 80, None, None),
                                       ("std::__invoke_impl<void, (lambda at "
                                        "src/video_core/a.cpp:77:4)>", "system", 63, None,
                                        None)]
            return result
        meta = make_meta(process_cpu=1.0, wall=1.0, frames=None)
        meta["binary"] = binary
        meta["repo_root"] = str(ROOT)
        frame_one = flame.PerfFrame(0, "raw", 0, binary, offset_one)
        frame_two = flame.PerfFrame(0, "raw", 0, binary, offset_two)
        frame_three = flame.PerfFrame(0, "raw", 0, binary, offset_one + 1)
        parsed = flame.ParsedScript([
            flame.RawSample("t", 1, 1.0, 1, (frame_one,)),
            flame.RawSample("t", 1, 2.0, 1, (frame_two,)),
            flame.RawSample("t", 1, 3.0, 1, (frame_three,)),
        ], 0, [])
        attributed, _ = flame.attribute_script(
            meta, parsed, root=ROOT, symbolizer=fake_symbolizer)
        self.assertEqual(attributed[0].frames[0].start_line, 431)
        self.assertEqual(attributed[1].frames[0].start_line, 3318)
        self.assertEqual(attributed[0].frames[0].start_file, relative)
        self.assertEqual(attributed[2].frames[0].start_line, 77)
        self.assertEqual(attributed[2].frames[0].start_file, "src/video_core/a.cpp")
        key_one = flame.function_identity(attributed[0].frames[0], ROOT)
        key_two = flame.function_identity(attributed[1].frames[0], ROOT)
        self.assertNotEqual(key_one, key_two)
        summary = flame.build_summary(meta, attributed, root=ROOT, modules=MODULES)
        entries = [entry for entry in summary["functions"]["list"]
                   if entry["function"] == "operator()"]
        self.assertEqual(len(entries), 3)
        self.assertEqual(sorted(entry["line"] for entry in entries), [77, 431, 3318])
        self.assertEqual({entry["display"] for entry in entries},
                         {"lambda (a.cpp:77)", "lambda (a.cpp:431)",
                          "lambda (a.cpp:3318)"})
    def build_case(self):
        threads = [
            thread_entry(1, "gpu-main", 1.4, 0.2),
            thread_entry(2, "cpu-main", 0.5, 0.3),
        ]
        meta = make_meta(process_cpu=2.4, wall=2.0, frames=None, threads=threads,
                         timing={"snapshot_seconds": 2.0, "status_seconds": 2.0})
        outer_file = str(ROOT / "src/video_core/a.cpp")
        caller_file = str(ROOT / "src/dynarmic/b.cpp")
        split_file = str(ROOT / "src/video_core/gpu_split.cpp")
        plumbing_file = "/usr/include/c++/16/bits/invoke.h"
        samples = [
            make_sample("gpu-main", 1, [
                flame.Frame("outer", "emulated-gpu", outer_file, 10, None, 10, outer_file),
                flame.Frame("caller", "cpu", caller_file, 20, None, 20, caller_file),
            ], 1, time=0.1),
            make_sample("gpu-main", 1, [
                flame.Frame("outer", "emulated-gpu", outer_file, 10, None, 10, outer_file),
                flame.Frame("outer", "emulated-gpu", outer_file, 10, None, 10, outer_file),
                flame.Frame("caller", "cpu", caller_file, 20, None, 20, caller_file),
            ], 1, time=0.2),
            make_sample("gpu-main", 1, [
                flame.Frame("Backoff", "emulated-gpu", split_file, 363, None, 363, split_file),
            ], 1, time=0.3),
            make_sample("gpu-main", 1, [
                flame.Frame("operator()", "emulated-gpu", split_file, 123, None, 123,
                            split_file),
                flame.Frame("std::__invoke_impl<void, lambda>", "system", plumbing_file, None),
                flame.Frame("VideoCommon::GpuSplit::BackLoop(std::stop_token)",
                            "emulated-gpu", split_file, 942, None, 942, split_file),
            ], 1, time=0.4),
            make_sample("cpu-main", 2, [
                flame.Frame("[unknown]", "video decode", None, None,
                            "/usr/lib/libdav1d.so.7.0.0"),
                flame.Frame("[unknown]", "system", None, None, "/usr/lib/libc.so.6"),
            ], 1, time=0.5),
            make_sample("cpu-main", 2, [
                flame.Frame("[guest code]", "guest code", None, None, "//anon"),
            ], 1, time=0.6),
            make_sample("cpu-main", 2, [
                flame.Frame("[unknown]", "system", None, None, "/usr/lib/libc.so.6"),
            ], 1, time=0.7),
        ]
        return meta, samples

    def test_own_total_waiting_callers_callees_threads_and_sums(self):
        meta, samples = self.build_case()
        summary = flame.build_summary(meta, samples, root=ROOT, modules=MODULES)
        functions = summary["functions"]
        self.assertLessEqual(functions["listed_functions"], functions["cap"])
        self.assertEqual(functions["omitted_functions"], 0)
        regular = {entry["display"]: entry for entry in functions["list"]}
        outer = regular["outer"]
        self.assertAlmostEqual(outer["own_seconds"], 0.7)
        self.assertAlmostEqual(outer["total_seconds"], 0.7)
        self.assertEqual(outer["samples"], 2)
        self.assertTrue(outer["uncertain"])
        self.assertGreater(outer["relative_error"], 0.2)
        self.assertEqual(outer["file"], "src/video_core/a.cpp")
        self.assertEqual(outer["line"], 10)
        self.assertEqual(outer["source"], "src/video_core/a.cpp:10")
        self.assertEqual(outer["threads"][0]["name"], "gpu-main")
        self.assertAlmostEqual(outer["threads"][0]["pct"], 100.0)
        self.assertEqual(outer["callers"][0]["display"], "caller")
        self.assertAlmostEqual(outer["callers"][0]["seconds"], 0.7)
        self.assertEqual(outer["callees"], [])
        caller = regular["caller"]
        self.assertAlmostEqual(caller["own_seconds"], 0.0)
        self.assertAlmostEqual(caller["total_seconds"], 0.7)
        self.assertEqual(caller["samples"], 0)
        self.assertTrue(caller["uncertain"])
        self.assertEqual(caller["callees"][0]["display"], "outer")
        waiting = {entry["display"]: entry for entry in functions["waiting"]}
        self.assertIn("Backoff", waiting)
        self.assertEqual(waiting["Backoff"]["module"], "waiting (spin)")
        self.assertAlmostEqual(waiting["Backoff"]["own_seconds"], 0.35)
        self.assertNotIn("Backoff", regular)
        self.assertEqual(waiting["Backoff"]["source"], "src/video_core/gpu_split.cpp:363")
        self.assertEqual(waiting["Backoff"]["callers"], [])
        lambda_entry = regular["lambda in BackLoop (gpu_split.cpp:123)"]
        self.assertAlmostEqual(lambda_entry["own_seconds"], 0.35)
        self.assertEqual(lambda_entry["source"], "src/video_core/gpu_split.cpp:123")
        self.assertTrue(all("__invoke" not in item["function"]
                            for item in lambda_entry["callers"]))
        self.assertEqual(len(lambda_entry["callers"]), 1)
        self.assertEqual(lambda_entry["callers"][0]["display"],
                         "VideoCommon::GpuSplit::BackLoop")
        video = regular["libdav1d.so.7.0.0 (no symbols)"]
        self.assertEqual(video["module"], "video decode")
        self.assertAlmostEqual(video["own_seconds"], 0.5 / 3.0)
        self.assertEqual(regular["guest code"]["module"], "guest code")
        self.assertAlmostEqual(regular["guest code"]["own_seconds"], 0.5 / 3.0)
        system_row = regular["libc.so.6 (no symbols)"]
        self.assertEqual(system_row["module"], "system")
        self.assertAlmostEqual(system_row["own_seconds"], 0.5 / 3.0)
        self.assertAlmostEqual(system_row["total_seconds"], 2 * 0.5 / 3.0)
        driver_key = flame.function_identity(
            flame.Frame("[unknown]", "gpu driver", None, None,
                        "/usr/lib/libnvidia-glcore.so.7"), ROOT)
        self.assertEqual(driver_key[1], "libnvidia-glcore.so.7 (no symbols)")
        own_by_module = functions["module_own_seconds"]
        for module in summary["modules"]:
            if module["name"] == "kernel":
                self.assertNotIn("kernel", own_by_module)
                self.assertAlmostEqual(module["charged_seconds"], 0.5)
                continue
            self.assertAlmostEqual(own_by_module.get(module["name"], 0.0),
                                   module["charged_seconds"])
        self.assertAlmostEqual(sum(own_by_module.values()), 1.9)
        self.assertAlmostEqual(summary["cpu"]["total_seconds"], 2.4)
        listed_total = sum(entry["own_seconds"] for entry in functions["list"])
        waiting_total = sum(entry["own_seconds"] for entry in functions["waiting"])
        self.assertAlmostEqual(listed_total + waiting_total, 1.9)

    def test_cap_leaves_out_own_time_and_module_own_still_matches(self):
        meta, samples = self.build_case()
        full = flame.build_summary(meta, samples, root=ROOT, modules=MODULES)
        with mock.patch.object(flame, "FUNCTION_CAP", 2):
            capped = flame.build_summary(meta, samples, root=ROOT, modules=MODULES)
        section = capped["functions"]
        self.assertEqual(section["cap"], 2)
        self.assertEqual(section["listed_functions"], 2)
        self.assertGreater(section["omitted_functions"], 0)
        self.assertGreater(section["omitted_own_seconds"], 0.0)
        self.assertAlmostEqual(section["module_own_seconds"].get("emulated-gpu"),
                               full["functions"]["module_own_seconds"]["emulated-gpu"])
        listed_by_module = {}
        for entry in section["list"]:
            listed_by_module[entry["module"]] = (
                listed_by_module.get(entry["module"], 0.0) + entry["own_seconds"])
        for entry in section["waiting"]:
            listed_by_module[entry["module"]] = (
                listed_by_module.get(entry["module"], 0.0) + entry["own_seconds"])
        for module, seconds in section["module_own_seconds"].items():
            covered = listed_by_module.get(module, 0.0) + \
                section["omitted_by_module"].get(module, 0.0)
            self.assertAlmostEqual(covered, seconds)

    def test_uncertain_threshold_uses_sample_count(self):
        threads = [thread_entry(1, "gpu", 1.0, 0.0)]
        meta = make_meta(process_cpu=1.0, wall=1.0, frames=None, threads=threads)
        for count, uncertain in ((24, True), (25, False)):
            samples = [make_sample("gpu", 1, [
                flame.Frame("work", "cpu", str(ROOT / "src/dynarmic/b.cpp"), 5)
            ]) for _ in range(count)]
            summary = flame.build_summary(meta, samples, root=ROOT, modules=MODULES)
            entry = summary["functions"]["list"][0]
            self.assertEqual(entry["samples"], count)
            self.assertEqual(entry["uncertain"], uncertain)
            self.assertAlmostEqual(entry["relative_error"], 1.0 / (count ** 0.5))

    def test_bare_name_gets_enclosing_named_caller(self):
        threads = [thread_entry(1, "gpu", 1.0, 0.0)]
        meta = make_meta(process_cpu=1.0, wall=1.0, frames=None, threads=threads)
        lock_file = str(ROOT / "src/dynarmic/lock.h")
        sched_file = str(ROOT / "src/dynarmic/sched.cpp")
        samples = [make_sample("gpu", 1, [
            flame.Frame("Unlock", "cpu", lock_file, 45, None, 45, lock_file),
            flame.Frame("std::__invoke_impl<void, x>", "system",
                        "/usr/include/c++/16/bits/invoke.h", None),
            flame.Frame("Kernel::KScheduler::EnableScheduling(Kernel::KernelCore&, unsigned long)",
                        "cpu", sched_file, 100, None, 100, sched_file),
        ])]
        summary = flame.build_summary(meta, samples, root=ROOT, modules=MODULES)
        entry = next(item for item in summary["functions"]["list"] if item["own_seconds"] > 0)
        self.assertEqual(entry["display"], "Unlock in EnableScheduling (lock.h:45)")
        self.assertEqual(entry["callers"][0]["display"],
                         "Kernel::KScheduler::EnableScheduling")
        self.assertTrue(all("__invoke" not in item["function"] for item in entry["callers"]))

    def test_anonymous_namespace_names_keep_full_qualified_name(self):
        raw = ("Vulkan::Nvn::(anonymous namespace)::SubmissionItem::Advance(bool)")
        self.assertEqual(flame.function_base_name(raw),
                         "Vulkan::Nvn::SubmissionItem::Advance")
        threads = [thread_entry(1, "gpu", 1.0, 0.0)]
        meta = make_meta(process_cpu=1.0, wall=1.0, frames=None, threads=threads)
        file_name = str(ROOT / "src/video_core/a.cpp")
        samples = [make_sample("gpu", 1, [
            flame.Frame(raw, "nvn", file_name, 9449, None, 9389, file_name)
        ])]
        summary = flame.build_summary(meta, samples, root=ROOT, modules=MODULES)
        entry = summary["functions"]["list"][0]
        self.assertEqual(entry["display"], "Vulkan::Nvn::SubmissionItem::Advance")
        self.assertEqual(entry["source"], "src/video_core/a.cpp:9389")

    def test_two_lambdas_in_one_file_use_start_line_and_do_not_merge_enclosing(self):
        threads = [
            thread_entry(1, "NvnReplay", 0.6, 0.0),
            thread_entry(2, "gpu", 0.4, 0.0),
        ]
        meta = make_meta(process_cpu=1.0, wall=1.0, frames=None, threads=threads)
        file_name = str(ROOT / "src/video_core/renderer_vulkan/nvn/nvn_context.cpp")
        thread_entry_file = "/usr/include/c++/16/bits/std_thread.h"
        samples = [
            make_sample("NvnReplay", 1, [
                flame.Frame("operator()", "nvn", file_name, 434, None, 431, file_name),
                flame.Frame("std::__invoke_impl<void, (lambda at "
                            "/home/x/nvn_context.cpp:431:33)>", "system",
                            thread_entry_file, None),
            ], 1, time=0.1),
            make_sample("gpu", 2, [
                flame.Frame("operator()", "nvn", file_name, 3321, None, 3318, file_name),
                flame.Frame("Vulkan::Nvn::Context::Impl::RemovePendingPoolWritesWithin("
                            "unsigned long, unsigned long)", "nvn", file_name, 3318, None,
                            3315, file_name),
            ], 1, time=0.2),
        ]
        summary = flame.build_summary(meta, samples, root=ROOT, modules=MODULES)
        entries = [entry for entry in summary["functions"]["list"]
                   if entry["function"] == "operator()"]
        self.assertEqual(len(entries), 2)
        by_line = {entry["line"]: entry for entry in entries}
        self.assertIn(431, by_line)
        self.assertIn(3318, by_line)
        self.assertEqual(by_line[431]["display"], "lambda (nvn_context.cpp:431)")
        self.assertNotIn(" in ", by_line[431]["display"])
        self.assertEqual(by_line[3318]["display"],
                         "lambda in RemovePendingPoolWritesWithin (nvn_context.cpp:3318)")
        self.assertTrue(by_line[431]["line_known"])
        self.assertEqual(by_line[431]["source"],
                         "src/video_core/renderer_vulkan/nvn/nvn_context.cpp:431")
        self.assertAlmostEqual(by_line[431]["own_seconds"], 0.6)
        self.assertAlmostEqual(by_line[3318]["own_seconds"], 0.4)

    def test_sampled_line_fallback_is_marked_tilde(self):
        threads = [thread_entry(1, "gpu", 1.0, 0.0)]
        meta = make_meta(process_cpu=1.0, wall=1.0, frames=None, threads=threads)
        file_name = str(ROOT / "src/video_core/a.cpp")
        samples = [make_sample("gpu", 1, [
            flame.Frame("operator()", "cpu", file_name, 1002)
        ])]
        summary = flame.build_summary(meta, samples, root=ROOT, modules=MODULES)
        entry = summary["functions"]["list"][0]
        self.assertFalse(entry["line_known"])
        self.assertEqual(entry["source"], "src/video_core/a.cpp:~1002")
        self.assertEqual(entry["display"], "lambda (a.cpp:~1002)")

    def test_uncertainty_is_separate_for_own_and_total(self):
        threads = [thread_entry(1, "gpu", 1.0, 0.0)]
        meta = make_meta(process_cpu=1.0, wall=1.0, frames=None, threads=threads)
        file_name = str(ROOT / "src/video_core/a.cpp")
        leaf = str(ROOT / "src/dynarmic/b.cpp")
        samples = []
        for index in range(30):
            samples.append(make_sample("gpu", 1, [
                flame.Frame("leaf", "cpu", leaf, 20, None, 10, leaf),
                flame.Frame("ReplayMain", "emulated-gpu", file_name, 994, None, 994,
                            file_name),
            ]))
        samples.append(make_sample("gpu", 1, [
            flame.Frame("ReplayMain", "emulated-gpu", file_name, 994, None, 994, file_name),
        ]))
        summary = flame.build_summary(meta, samples, root=ROOT, modules=MODULES)
        entries = {entry["display"]: entry for entry in summary["functions"]["list"]}
        replay = entries["ReplayMain"]
        self.assertEqual(replay["samples"], 1)
        self.assertEqual(replay["total_samples"], 31)
        self.assertTrue(replay["uncertain"])
        self.assertFalse(replay["total_uncertain"])
        rows_total = flame.function_table_rows([replay], "ms", basis="total")
        self.assertFalse(rows_total[0][0].endswith(" ?"))
        self.assertNotIn("?", rows_total[0][4])
        self.assertIn("?", rows_total[0][3])
        self.assertEqual(rows_total[0][6], "1/31")
        rows_own = flame.function_table_rows([replay], "ms", basis="own")
        self.assertTrue(rows_own[0][0].endswith(" ?"))
        text = flame.report_text(summary)
        self.assertIn("Own and total samples are judged separately.", text)

    def test_thread_and_std_plumbing_filter_and_show_option(self):
        threads = [thread_entry(1, "gpu", 1.0, 0.0)]
        meta = make_meta(process_cpu=1.0, wall=1.0, frames=None, threads=threads)
        file_name = str(ROOT / "src/video_core/a.cpp")
        plumbing_cases = [
            ("operator()", "system", "/usr/include/c++/16/bits/std_thread.h", 310),
            ("__invoke_impl<void, x>", "system", "/usr/include/c++/16/bits/invoke.h", 63),
            ("__do_visit<...>", "system", "/usr/include/c++/16/variant", 70),
            ("_M_invoke<0UL>", "system", "/usr/include/c++/16/bits/std_thread.h", 303),
            ("libstdc++.so.6 (no symbols)", "system", "", 0),
        ]
        samples = [make_sample("gpu", 1, [
            flame.Frame("project_work", "cpu", file_name, 50, None, 40, file_name)
        ])]
        for name, module, source_file, start in plumbing_cases:
            frames = [flame.Frame(name, module, source_file or None, start, None,
                                  start or None, source_file or None)]
            if not source_file:
                frames = [flame.Frame("[unknown]", "system", None, None,
                                      "/usr/lib/libstdc++.so.6")]
            samples.append(make_sample("gpu", 1, frames))
        summary = flame.build_summary(meta, samples, root=ROOT, modules=MODULES)
        total_default = flame.select_functions(summary, sort="total", limit=50)
        displays = {entry["display"] for entry in total_default}
        self.assertIn("project_work", displays)
        self.assertNotIn("operator()", {entry["function"] for entry in total_default})
        for entry in total_default:
            self.assertFalse(entry["plumbing"])
        all_total = flame.select_functions(summary, sort="total", limit=50,
                                           show_plumbing=True)
        self.assertTrue(any(entry["plumbing"] for entry in all_total))
        self.assertGreater(len(all_total), len(total_default))
        own_default = flame.select_functions(summary, sort="own", limit=50)
        self.assertTrue(any(entry["plumbing"] for entry in own_default))
        analysis = flame.Analysis(summary, samples, meta, [])
        stdout = io.StringIO()
        with mock.patch.object(flame, "analyze_directory", return_value=analysis):
            with contextlib.redirect_stdout(stdout):
                code = flame.main(["functions", "rec", "--sort", "total", "--limit", "50"])
        self.assertEqual(code, 0)
        self.assertIn("plumbing hidden", stdout.getvalue())
        html = flame.render_html(summary, samples)
        self.assertIn("id=\"showplumbing\"", html)
        self.assertIn("Show thread/std plumbing", html)
        self.assertIn("entry.plumbing", html)

    def test_functions_cli_filters_threads_sort_limit_and_json(self):
        meta, samples = self.build_case()
        summary = flame.build_summary(meta, samples, root=ROOT, modules=MODULES)
        analysis = flame.Analysis(summary, samples, meta, [])
        selected = flame.select_functions(summary, module="video decode")
        self.assertEqual([entry["display"] for entry in selected],
                         ["libdav1d.so.7.0.0 (no symbols)"])
        selected = flame.select_functions(summary, module="waiting (spin)")
        self.assertEqual([entry["display"] for entry in selected], ["Backoff"])
        selected = flame.select_functions(summary, thread="cpu-main", sort="total")
        self.assertTrue(all(any(t["name"] == "cpu-main" for t in entry["threads"])
                            for entry in selected))
        limited = flame.select_functions(summary, module="emulated-gpu", sort="own", limit=1)
        self.assertEqual(limited[0]["display"], "outer")
        self.assertEqual(len(limited), 1)
        stdout = io.StringIO()
        with mock.patch.object(flame, "analyze_directory", return_value=analysis):
            with contextlib.redirect_stdout(stdout):
                code = flame.main(["functions", "rec", "--module", "emulated-gpu",
                                   "--sort", "total", "--limit", "1", "--json"])
        self.assertEqual(code, 0)
        payload = json.loads(stdout.getvalue())
        self.assertEqual(payload["cap"], 2000)
        self.assertEqual(len(payload["functions"]), 1)
        self.assertIn("functions", payload)


class FunctionCompareHtmlTest(unittest.TestCase):
    def test_compare_functions_threshold_noise_and_multiple_testing_note(self):
        def block_summary(function_counts):
            threads = [thread_entry(1, "gpu", 10.0, 0.0)]
            meta = make_meta(
                process_cpu=10.0, wall=10.0, frames=1000, threads=threads,
                timing={"snapshot_seconds": 10.0, "status_seconds": 10.0})
            samples = []
            for block in range(10):
                counts = function_counts[block]
                for offset in range(100):
                    time = block + (offset + 0.5) / 100.0
                    for name, count in counts.items():
                        if offset < count:
                            samples.append(make_sample(
                                "gpu", 1, [(name, "cpu")], weight=1, time=time))
            return flame.build_summary(meta, samples, root=ROOT, modules=MODULES)
        a = block_summary([{"hot": 40, "cold": 60}] * 10)
        b = block_summary([{"hot": 20, "cold": 80}] * 10)
        result = flame.compare_summaries(a, b)
        rows = {item["display"]: item for item in result["functions"]}
        self.assertIn("hot", rows)
        self.assertIn("cold", rows)
        self.assertFalse(rows["hot"]["within_noise"])
        self.assertGreater(abs(rows["hot"]["own_diff"]), rows["hot"]["own_noise"])
        self.assertIn("many functions", result["multiple_testing_note"].lower())
        text = flame.compare_text(result)
        self.assertIn("functions (own", text)
        self.assertIn("many functions", text.lower())
        tiny_a = block_summary([{"hot": 100}] * 10)
        tiny_b = block_summary([{"hot": 100}] * 10)
        threshold = flame.compare_summaries(tiny_a, tiny_b)
        self.assertTrue(threshold["functions"])
        self.assertEqual(threshold["function_threshold_pct"], 0.05)
        varying_a = block_summary([
            {"hot": 40, "cold": 60} if block % 2 == 0 else {"hot": 60, "cold": 40}
            for block in range(10)
        ])
        steady_b = block_summary([{"hot": 50, "cold": 50}] * 10)
        varying = flame.compare_summaries(varying_a, steady_b)
        varying_row = {item["display"]: item for item in varying["functions"]}["hot"]
        constant_row = rows["hot"]
        self.assertGreater(varying_row["own_noise"], 1.0)
        self.assertGreater(varying_row["own_noise"], constant_row["own_noise"])

    def test_compare_functions_below_threshold_are_omitted(self):
        samples = [
            make_sample("gpu", 1, [("hot", "cpu")], weight=9999),
            make_sample("gpu", 1, [("tiny", "cpu")], weight=1),
        ]
        meta = make_meta(process_cpu=10000.0, wall=100.0, frames=None,
                         threads=[thread_entry(1, "gpu", 10000.0, 0.0)])
        summary = flame.build_summary(meta, samples, root=ROOT, modules=MODULES)
        result = flame.compare_summaries(summary, summary)
        displays = {item["display"] for item in result["functions"]}
        self.assertIn("hot", displays)
        self.assertNotIn("tiny", displays)

    def test_html_functions_section_payload_controls_and_highlight_keys(self):
        meta, samples = FunctionViewTest().build_case()
        summary = flame.build_summary(meta, samples, root=ROOT, modules=MODULES)
        html = flame.render_html(summary, samples)
        self.assertIn("<h2 id=\"functions\">Functions</h2>", html)
        self.assertIn("Clear filters", html)
        self.assertIn("Clear selection", html)
        self.assertIn("data-module=", html)
        self.assertIn("fnfilter", html)
        self.assertIn("funthread", html)
        self.assertIn("fntable", html)
        self.assertIn("Highlighted", html)
        self.assertIn("uncertain", html)
        self.assertNotIn("top frames", html)
        data_match = html.split("var DATA=", 1)[1].split(";\nvar state", 1)[0]
        payload = json.loads(data_match)
        self.assertGreaterEqual(len(payload["functions"]), 3)
        self.assertGreaterEqual(len(payload["waiting_functions"]), 1)
        lambda_entry = next(item for item in payload["functions"]
                            if item["display"].startswith("lambda in BackLoop"))
        self.assertEqual(lambda_entry["function"], "operator()")
        self.assertEqual(lambda_entry["callers"][0]["display"],
                         "VideoCommon::GpuSplit::BackLoop")
        top_keys = [node[4] for node in payload["top"][0][3] if len(node) > 4]
        self.assertTrue(top_keys)
        self.assertIn("keyOf(node)===sel", html)
        self.assertIn("selectFunction", html)
        self.assertIn("renderFunctions", html)


class FakeRollingClock:
    def __init__(self, start=100.0):
        self.now = float(start)

    def time(self):
        return self.now

    def sleep(self, seconds):
        self.now += seconds


class FakeRollingProc:
    def __init__(self, out_dir, max_files, proc_state):
        self.pid = 2468
        self.out = Path(out_dir)
        self.max_files = int(max_files)
        self.proc_state = proc_state
        self.returncode = None
        self.signals = []

    def poll(self):
        return self.returncode

    def send_signal(self, sig):
        self.signals.append(sig)
        if sig == signal.SIGUSR2:
            self.proc_state["rotations"] += 1
            path = self.out / f"perf.data.2026010100{self.proc_state['rotations']:04d}"
            path.write_bytes(b"x" * self.proc_state["file_bytes"])
            files = sorted(self.out.glob("perf.data.*"))
            while len(files) > self.max_files:
                files.pop(0).unlink()
        elif sig in (signal.SIGINT, signal.SIGTERM):
            self.returncode = 0

    def kill(self):
        self.returncode = -9

    def wait(self, timeout=None):
        return self.returncode


class FakeFlameProc:
    def __init__(self):
        self.pid = 2468


def make_processor_snapshot(monotonic, cpu_seconds, tid=1, comm="worker"):
    ticks = int(round(cpu_seconds * flame.clock_ticks()))
    return {
        "monotonic": monotonic,
        "process": {"cpu_seconds": cpu_seconds, "utime": ticks, "stime": 0},
        "threads": {tid: {"comm": comm, "utime": ticks, "stime": 0,
                          "cpu_seconds": cpu_seconds}},
    }


class FlameToolRefactorTest(unittest.TestCase):
    def test_record_flame_core_writes_meta_with_fake_perf(self):
        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp) / "rec"
            clock = FakeRollingClock(500.0)
            commands = []
            proc_state = {"cpu": 10.0, "presents": 1000}

            def fake_snapshot(pid):
                return make_processor_snapshot(clock.time(), proc_state["cpu"])

            def fake_status():
                return {"available": True, "presents": proc_state["presents"],
                        "graphics_path": "emulated", "note": "debug server answered",
                        "monotonic": clock.time()}

            def fake_popen(command, **kwargs):
                commands.append(command)
                return FakeFlameProc()

            def fake_wait(proc, seconds, on_stop=None):
                clock.now += 2.0
                proc_state["cpu"] = 12.0
                proc_state["presents"] = 1100
                (out / "perf.data").write_bytes(b"fake perf data")
                return {
                    "wall_seconds": 2.0,
                    "perf_cpu_seconds": 0.01,
                    "stderr": "",
                    "returncode": 0,
                    "timed_out": False,
                    "interrupted": False,
                    "after_capture": on_stop() if on_stop else None,
                }

            class FakeElf:
                build_id = "build1"
                has_debug_line = True

            stdout = io.StringIO()
            with mock.patch.object(flame, "ensure_linux"), \
                    mock.patch.object(flame, "require_perf", return_value="perf"), \
                    mock.patch.object(flame, "resolve_target",
                                      return_value=(4321, "/build/fake-eglantine")), \
                    mock.patch.object(flame, "parse_elf", return_value=FakeElf()), \
                    mock.patch.object(flame, "snapshot_target", side_effect=fake_snapshot), \
                    mock.patch.object(flame, "wait_perf_record", side_effect=fake_wait), \
                    mock.patch.object(flame, "count_lost_samples", return_value=0), \
                    mock.patch.object(flame, "git_commit", return_value="commit1"), \
                    contextlib.redirect_stdout(stdout):
                result = flame.record_flame(
                    2.0, out=out, popen=fake_popen, status_provider=fake_status)
            self.assertEqual(stdout.getvalue(), "")
            self.assertEqual(result["directory"], out)
            self.assertIn("--max-size=256M", commands[0])
            self.assertEqual(commands[0][commands[0].index("-p") + 1], "4321")
            meta = json.loads((out / "meta.json").read_text())
            self.assertEqual(meta["pid"], 4321)
            self.assertEqual(meta["binary"], "/build/fake-eglantine")
            self.assertTrue(meta["has_line_tables"])
            self.assertEqual(meta["debug_server"]["presents"], 100)
            self.assertAlmostEqual(meta["timing"]["snapshot_seconds"], 2.0)
            self.assertAlmostEqual(meta["timing"]["status_seconds"], 2.0)
            self.assertAlmostEqual(meta["process"]["cpu_seconds"], 2.0)
            self.assertEqual((result["binary"], result["lost"]),
                             ("/build/fake-eglantine", 0))

    def test_run_record_cli_prints_the_same_result_lines(self):
        recorded = {
            "directory": Path("/tmp/example-rec"),
            "binary": "/build/eglantine",
            "wall_seconds": 2.0,
            "rate": 199,
            "lost": 0,
            "process": {"cpu_seconds": 1.5},
            "perf_cpu_seconds": 0.02,
            "debug_server": {"available": True, "presents": 42, "note": "answered"},
            "size_limit_hit": False,
            "max_size": "256M",
            "warnings": [],
        }
        args = type("Args", (), {
            "pid": None, "seconds": 2.0, "rate": 199, "out": None,
            "any_build": False, "max_size": "256M"})()
        stdout = io.StringIO()
        with mock.patch.object(flame, "record_flame", return_value=recorded), \
                contextlib.redirect_stdout(stdout):
            code = flame.run_record(args)
        self.assertEqual(code, 0)
        text = stdout.getvalue()
        self.assertIn("wrote /tmp/example-rec", text)
        self.assertIn("wall: 2.00 s, rate: 199 Hz, lost samples: 0", text)
        self.assertIn("process CPU: 1.50 s, perf CPU: 0.02 s", text)
        self.assertIn("presents: 42", text)
        self.assertIn("next: python3 -I tools/nx2/flame.py report /tmp/example-rec", text)

    def test_record_and_rolling_clear_errors(self):
        with mock.patch.object(flame.sys, "platform", "win32"):
            with self.assertRaises(flame.FlameError) as caught:
                flame.record_flame(1.0)
            self.assertIn("Linux", str(caught.exception))
            with self.assertRaises(flame.FlameError) as caught:
                flame.start_rolling_recording()
            self.assertIn("Linux", str(caught.exception))
        with mock.patch.object(flame, "require_perf",
                               side_effect=flame.FlameError(
                                   "perf not found on PATH; install perf")):
            with self.assertRaises(flame.FlameError) as caught:
                flame.record_flame(1.0)
            self.assertIn("perf not found", str(caught.exception))
        with mock.patch.object(flame, "ensure_linux"), \
                mock.patch.object(flame, "require_perf", return_value="perf"), \
                mock.patch.object(flame, "resolve_target",
                                  return_value=(99, "/build/eglantine")), \
                mock.patch.object(flame, "parse_elf",
                                  return_value=type("Elf", (), {
                                      "build_id": "b", "has_debug_line": False})()):
            with self.assertRaises(flame.FlameError) as caught:
                flame.record_flame(1.0)
            message = str(caught.exception)
            self.assertIn("has no line tables", message)
            self.assertIn("cmake -S . -B build-profile", message)
            self.assertIn("-gline-tables-only", message)
            self.assertIn("ninja -C build-profile", message)
            with self.assertRaises(flame.FlameError) as caught:
                flame.start_rolling_recording()
            self.assertIn("cmake -S . -B build-profile", str(caught.exception))
        helper = mock.Mock()
        helper.running_emulators.return_value = []
        with mock.patch.object(flame, "lab_ctl_helper", return_value=helper), \
                mock.patch.object(flame, "find_pid_for_debug_address",
                                  return_value=None):
            with self.assertRaises(flame.FlameError) as caught:
                flame.resolve_target(None)
            self.assertIn("no running eglantine or eden-cli", str(caught.exception))

    def test_debug_port_owner_resolution_and_single_process_fallback(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "net").mkdir()
            port = 6699
            line = ("   0: 0100007F:1A2B 00000000:0000 0A 00000000:00000000 "
                    "00:00000000 00000000 1000 0 999 1 0 0\n")
            (root / "net" / "tcp").write_text(
                "  sl  local_address rem_address st tx_queue rx_queue tr tm->when "
                "retrnsmt uid timeout inode\n" + line)
            (root / "net" / "tcp6").write_text(
                "  sl  local_address rem_address st tx_queue rx_queue tr tm->when "
                "retrnsmt uid timeout inode\n")
            pid_dir = root / "4321"
            (pid_dir / "fd").mkdir(parents=True)
            os.symlink("socket:[999]", pid_dir / "fd" / "7")
            self.assertEqual(
                flame.find_pid_for_debug_address(
                    f"127.0.0.1:{port}", proc_root=str(root)), 4321)
            self.assertIsNone(
                flame.find_pid_for_debug_address("127.0.0.1:7000", proc_root=str(root)))
            self.assertEqual(flame.parse_debug_address("[::1]:6545"), ("::1", 6545))
            self.assertEqual(flame.parse_debug_address("6545"),
                             ("127.0.0.1", 6545))
            self.assertIsNone(flame.parse_debug_address("bad"))
        current_pid = os.getpid()
        binary = os.readlink(f"/proc/{current_pid}/exe")
        with mock.patch.object(flame, "find_pid_for_debug_address",
                               return_value=current_pid) as finder, \
                mock.patch.object(flame, "lab_ctl_helper") as helper:
            pid, resolved = flame.resolve_target(None, "127.0.0.1:6545")
            self.assertEqual(pid, current_pid)
            self.assertEqual(resolved, binary)
            finder.assert_called_once_with("127.0.0.1:6545")
            helper.assert_not_called()
        helper_instance = mock.Mock()
        helper_instance.running_emulators.return_value = [(current_pid, "eglantine")]
        with mock.patch.object(flame, "find_pid_for_debug_address",
                               return_value=None), \
                mock.patch.object(flame, "lab_ctl_helper", return_value=helper_instance):
            pid, _ = flame.resolve_target(None, "127.0.0.1:6545")
            self.assertEqual(pid, current_pid)
            helper_instance.running_emulators.assert_called_once_with()

    def test_compact_report_limits_filters_warnings_and_paths(self):
        with tempfile.TemporaryDirectory() as tmp:
            directory = Path(tmp) / "rec"
            directory.mkdir()
            modules = [
                {"name": f"m{index}", "special": False,
                 "charged_seconds": float(index), "self_seconds": float(index),
                 "charged_pct": float(index), "self_pct": float(index),
                 "charged_ms": float(index), "self_ms": float(index),
                 "charged_samples": index}
                for index in range(12)
            ]
            threads = [
                {"name": f"t{index}", "count": 1, "busy_pct": float(index),
                 "waiting_pct": 0.0, "cpu_seconds": 1.0, "waiting_seconds": 0.0,
                 "samples": index}
                for index in range(10)
            ]
            functions = []
            for index in range(25):
                functions.append({
                    "id": f"f{index}", "display": f"fn{index}",
                    "function": f"fn{index}", "module": f"m{index % 3}",
                    "source": f"src/{index}.cpp:1", "file": f"src/{index}.cpp",
                    "line": 1, "line_known": True, "start_line": 1, "sampled_line": 1,
                    "waiting": False, "plumbing": False,
                    "own_seconds": float(25 - index), "total_seconds": float(index + 1),
                    "own_ms": float(25 - index), "total_ms": float(index + 1),
                    "own_pct": 1.0, "total_pct": 1.0,
                    "samples": 100, "total_samples": 100,
                    "uncertain": False, "own_uncertain": False,
                    "total_uncertain": False, "total_relative_error": 0.1,
                    "threads": [{"name": "t1" if index % 2 else "t2",
                                 "pct": 100.0, "ms": 1.0}],
                    "callers": [], "callees": [],
                })
            functions.append(dict(functions[0], id="plumb", display="plumbing",
                                  function="std::__invoke", plumbing=True,
                                  own_seconds=999.0, total_seconds=999.0))
            summary = {
                "directory": str(directory),
                "meta": {"has_line_tables": True, "git_commit": "c1",
                         "debug_server": {"available": True}},
                "cpu": {"frame_rate": 50.0, "ms_per_frame": 20.0},
                "samples": {"total": 1000},
                "waiting": {"pct": 12.5},
                "warnings": ["3 samples lost in perf.data; results are approximate"],
                "modules": modules,
                "threads": threads,
                "functions": {"list": functions, "waiting": []},
            }
            with mock.patch.object(flame, "git_commit", return_value="c1"):
                result = flame.compact_report(summary)
                filtered = flame.compact_report(
                    summary, thread="t1", module="m0")
                broken = flame.compact_report(dict(
                    summary,
                    meta={"has_line_tables": False, "git_commit": "older",
                          "debug_server": {"available": False}},
                    samples={"total": 5},
                    cpu={"frame_rate": None, "ms_per_frame": None}))
            self.assertEqual(Path(result["directory"]), directory.resolve())
            self.assertEqual(result["flame_html"],
                             str(directory.resolve() / "flame.html"))
            self.assertEqual(result["summary_json"],
                             str(directory.resolve() / "summary.json"))
            self.assertEqual((result["fps"], result["frame_ms"], result["cpu_ms_per_frame"]),
                             (50.0, 20.0, 20.0))
            self.assertEqual(result["waiting_pct"], 12.5)
            self.assertEqual([item["name"] for item in result["modules"]],
                             [f"m{index}" for index in range(11, 3, -1)])
            self.assertEqual([item["name"] for item in result["threads"]],
                             [f"t{index}" for index in range(9, 1, -1)])
            self.assertEqual(len(result["functions"]["own"]), 15)
            self.assertEqual(len(result["functions"]["total"]), 15)
            self.assertNotIn("plumbing",
                             {item["display"] for item in result["functions"]["total"]})
            self.assertNotIn("plumbing",
                             {item["display"] for item in result["functions"]["own"]})
            self.assertEqual(result["functions"]["own"][0]["display"], "fn0")
            self.assertTrue(filtered["functions"]["own"])
            self.assertTrue(all(item["threads"] and
                                item["threads"][0]["name"] == "t1"
                                for item in filtered["functions"]["own"]))
            self.assertTrue(all(item["module"] == "m0"
                                for item in filtered["functions"]["own"]))
            warning_text = " ".join(broken["warnings"])
            self.assertIn("few samples", warning_text)
            self.assertIn("samples lost", warning_text)
            self.assertIn("wrong build", warning_text)
            self.assertIn("debug server did not answer", warning_text)
            self.assertIn("samples lost", warning_text)

    def test_timing_window_mismatch_warns_and_omits_wrong_frame_rate(self):
        threads = [thread_entry(1, "gpu", 10.0, 0.0)]
        meta = make_meta(
            process_cpu=10.0, wall=10.0, frames=500, threads=threads,
            timing={
                "snapshot_before_monotonic": 100.0,
                "snapshot_after_monotonic": 130.0,
                "snapshot_seconds": 30.0,
                "status_before_monotonic": 100.0,
                "status_after_monotonic": 140.0,
                "status_seconds": 40.0,
            })
        samples = [make_sample("gpu", 1, [("work", "cpu")], weight=1, time=float(100 + i))
                   for i in range(11)]
        summary = flame.build_summary(meta, samples, root=ROOT, modules=MODULES)
        self.assertIsNone(summary["cpu"]["frame_rate"])
        self.assertIsNone(summary["cpu"]["ms_per_frame"])
        self.assertIsNone(summary["cpu"]["frames"])
        warnings = " ".join(summary["warnings"])
        self.assertIn("sample timestamps do not match", warnings)
        self.assertIn("frame timing window does not match", warnings)
        matching_meta = make_meta(
            process_cpu=10.0, wall=10.0, frames=500, threads=threads,
            timing={
                "snapshot_before_monotonic": 100.0,
                "snapshot_after_monotonic": 110.0,
                "snapshot_seconds": 10.0,
                "status_before_monotonic": 100.0,
                "status_after_monotonic": 110.0,
                "status_seconds": 10.0,
            })
        matching_samples = [
            make_sample("gpu", 1, [("work", "cpu")], weight=1, time=float(100 + i))
            for i in range(11)]
        matching = flame.build_summary(
            matching_meta, matching_samples, root=ROOT, modules=MODULES)
        self.assertEqual(matching["cpu"]["frames"], 500)
        self.assertAlmostEqual(matching["cpu"]["frame_rate"], 50.0)
        self.assertNotIn("match", " ".join(matching["warnings"]).lower())

    def _start_fake_rolling(self, tmp, clock, emu_state, proc_state, **overrides):
        elf = type("Elf", (), {"build_id": "build1", "has_debug_line": True})()
        proc_state.setdefault("commands", [])
        proc_state.setdefault("procs", [])

        def fake_popen(command, **kwargs):
            proc_state["commands"].append(command)
            max_files = 8
            for arg in command:
                if arg.startswith("--switch-max-files="):
                    max_files = int(arg.split("=", 1)[1])
            out_dir = Path(command[command.index("-o") + 1]).parent
            proc = FakeRollingProc(out_dir, max_files, proc_state)
            proc_state["procs"].append(proc)
            return proc

        def snapshot(pid):
            elapsed = max(0.0, clock.time() - emu_state["start_time"])
            cpu = emu_state["cpu_rate"] * elapsed
            return make_processor_snapshot(clock.time(), cpu, comm="NvnReplay")

        def status():
            elapsed = max(0.0, clock.time() - emu_state["start_time"])
            return {"available": True,
                    "presents": emu_state["presents_base"] + int(elapsed * 20),
                    "graphics_path": "emulated", "note": "debug server answered",
                    "monotonic": clock.time()}

        params = {
            "keep_seconds": 30, "max_minutes": 30,
            "debug_address": "127.0.0.1:6545", "status_provider": status,
            "popen": fake_popen, "clock": clock.time, "snapshot_fn": snapshot,
            "background": False, "now_wall": lambda: "2026-01-01T00:00:00",
            "flush_timeout": 0.1, "out": Path(tmp) / "rolling",
        }
        params.update(overrides)
        with mock.patch.object(flame, "ensure_linux"), \
                mock.patch.object(flame, "require_perf", return_value="perf"), \
                mock.patch.object(flame, "resolve_target",
                                  return_value=(2468, "/build/eglantine")), \
                mock.patch.object(flame, "parse_elf", return_value=elf), \
                mock.patch.object(flame, "git_commit", return_value="commit1"):
            return flame.start_rolling_recording(**params)

    def test_rolling_start_grab_window_matches_and_stays_running(self):
        with tempfile.TemporaryDirectory() as tmp:
            clock = FakeRollingClock(100.0)
            emu_state = {"start_time": 100.0, "cpu_rate": 0.05, "presents_base": 1000}
            proc_state = {"rotations": 0, "file_bytes": 2048}
            recorder = self._start_fake_rolling(tmp, clock, emu_state, proc_state)
            command = proc_state["commands"][0]
            self.assertIn("--switch-output=signal", command)
            self.assertIn("--switch-max-files=8", command)
            self.assertEqual(flame.rolling_rotation(30), (5, 8))
            self.assertEqual(flame.rolling_rotation(120), (20, 8))
            state = recorder.state()
            self.assertTrue(state["running"])
            self.assertEqual(state["since"], "2026-01-01T00:00:00")
            self.assertEqual(state["keep_seconds"], 30)
            self.assertEqual(state["game_pid"], 2468)
            self.assertGreaterEqual(state["disk_bytes"], 0)
            with mock.patch.object(flame, "pid_exists", return_value=True):
                for moment in range(105, 145, 5):
                    clock.now = float(moment)
                    self.assertTrue(recorder.poll())
                self.assertLessEqual(len(list((Path(tmp) / "rolling").glob("perf.data.*"))), 8)
                captured = {}

                def fake_report(directory, runner=None, symbolizer=None, perf_files=None,
                                sample_window=None, write=True):
                    meta = json.loads((Path(directory) / "meta.json").read_text())
                    captured.update({
                        "directory": Path(directory), "perf_files": list(perf_files),
                        "sample_window": sample_window, "meta": meta})
                    summary = {
                        "directory": str(directory), "meta": meta,
                        "cpu": {"frame_rate": None, "ms_per_frame": None},
                        "samples": {"total": 1000}, "waiting": {"pct": 8.0},
                        "warnings": [], "modules": [], "threads": [],
                        "functions": {"list": [], "waiting": []},
                    }
                    return flame.Analysis(summary, [], meta, [])

                clock.now = 145.0
                with mock.patch.object(flame, "report_recording",
                                       side_effect=fake_report):
                    result = recorder.grab()
            self.assertEqual(captured["sample_window"], (115.0, 145.0))
            meta = captured["meta"]
            self.assertAlmostEqual(meta["timing"]["snapshot_seconds"], 30.0)
            self.assertAlmostEqual(meta["timing"]["status_seconds"], 30.0)
            self.assertAlmostEqual(meta["process"]["cpu_seconds"], 1.5)
            self.assertEqual(meta["debug_server"]["presents"], 600)
            self.assertEqual(result["directory"], str(captured["directory"].resolve()))
            self.assertEqual(result["flame_html"],
                             str(captured["directory"].resolve() / "flame.html"))
            self.assertTrue(Path(result["flame_html"]).is_absolute())
            self.assertTrue(recorder.state()["running"])
            self.assertLessEqual(len(recorder._perf_files()), 8)
            stopped = recorder.stop()
            self.assertFalse(stopped["running"])
            self.assertTrue(stopped["stopped"])
            self.assertEqual(stopped["disk_bytes"], 0)
            self.assertFalse((Path(tmp) / "rolling").exists())
            self.assertIn(signal.SIGINT, proc_state["procs"][0].signals)

    def test_rolling_auto_ends_on_game_exit_max_time_disk_and_adapter_close(self):
        with tempfile.TemporaryDirectory() as tmp:
            clock = FakeRollingClock(100.0)
            emu_state = {"start_time": 100.0, "cpu_rate": 0.05, "presents_base": 10}
            proc_state = {"rotations": 0, "file_bytes": 2048}
            recorder = self._start_fake_rolling(tmp, clock, emu_state, proc_state)
            with mock.patch.object(flame, "pid_exists", return_value=False):
                self.assertFalse(recorder.poll())
            self.assertEqual(recorder.state()["last_reason"], "game exited")
            self.assertFalse((Path(tmp) / "rolling").exists())
            self.assertIn(signal.SIGINT, proc_state["procs"][0].signals)

            clock2 = FakeRollingClock(100.0)
            proc_state2 = {"rotations": 0, "file_bytes": 2048}
            recorder = self._start_fake_rolling(
                tmp, clock2, emu_state, proc_state2,
                out=Path(tmp) / "rolling2", max_minutes=0.01)
            clock2.now = 102.0
            with mock.patch.object(flame, "pid_exists", return_value=True):
                self.assertFalse(recorder.poll())
            self.assertEqual(recorder.state()["last_reason"], "maximum time reached")
            self.assertFalse((Path(tmp) / "rolling2").exists())

            clock3 = FakeRollingClock(100.0)
            proc_state3 = {"rotations": 0, "file_bytes": 2048}
            recorder = self._start_fake_rolling(
                tmp, clock3, emu_state, proc_state3,
                out=Path(tmp) / "rolling3", keep_seconds=1, max_bytes=100)
            clock3.now = 102.0
            with mock.patch.object(flame, "pid_exists", return_value=True):
                self.assertFalse(recorder.poll())
            self.assertEqual(recorder.state()["last_reason"], "disk limit reached")
            self.assertFalse((Path(tmp) / "rolling3").exists())

            clock4 = FakeRollingClock(100.0)
            proc_state4 = {"rotations": 0, "file_bytes": 2048}
            recorder = self._start_fake_rolling(
                tmp, clock4, emu_state, proc_state4, out=Path(tmp) / "rolling4")
            recorder.close()
            self.assertEqual(recorder.state()["last_reason"], "adapter exited")
            self.assertFalse((Path(tmp) / "rolling4").exists())
            self.assertIn(signal.SIGINT, proc_state4["procs"][0].signals)

    def test_rolling_disk_stays_bounded_by_rotation_max_files(self):
        with tempfile.TemporaryDirectory() as tmp:
            clock = FakeRollingClock(100.0)
            emu_state = {"start_time": 100.0, "cpu_rate": 0.05, "presents_base": 10}
            proc_state = {"rotations": 0, "file_bytes": 4096}
            recorder = self._start_fake_rolling(
                tmp, clock, emu_state, proc_state, keep_seconds=30, max_bytes=1024 * 1024)
            with mock.patch.object(flame, "pid_exists", return_value=True):
                for index in range(30):
                    clock.now = 100.0 + (index + 1) * 2.0
                    if not recorder.poll():
                        break
            rolling_dir = Path(tmp) / "rolling"
            self.assertTrue(recorder.state()["running"])
            self.assertLessEqual(len(list(rolling_dir.glob("perf.data.*"))), 8)
            self.assertLessEqual(recorder.state()["disk_bytes"], 8 * 4096 + 4096)
            recorder.close()
            self.assertEqual(recorder.state()["disk_bytes"], 0)
            self.assertFalse(rolling_dir.exists())

    def test_analyze_recording_filters_window_and_warns_when_no_sample_matches(self):
        with tempfile.TemporaryDirectory() as tmp:
            directory = Path(tmp)
            meta = make_meta()
            (directory / "meta.json").write_text(json.dumps(meta))
            first = directory / "perf.data.1"
            second = directory / "perf.data.2"
            first.write_bytes(b"one")
            second.write_bytes(b"two")
            scripts = {
                str(first): "worker 1 10.0: 1 cycles:u:\n  7f00 a (/bin/a)\n\n",
                str(second): "worker 1 20.0: 1 cycles:u:\n  7f00 b (/bin/b)\n\n",
            }
            captured = []

            def fake_read(path, runner=None):
                return scripts[str(path)]

            def fake_attribute(meta_value, parsed, root=None, symbolizer=None, runner=None):
                captured.append(parsed)
                return [], MODULES

            with mock.patch.object(flame, "read_perf_script", side_effect=fake_read), \
                    mock.patch.object(flame, "attribute_script",
                                      side_effect=fake_attribute):
                analysis = flame.analyze_recording(
                    directory, perf_files=[first, second], sample_window=(15.0, 25.0))
                self.assertEqual([sample.time for sample in captured[-1].samples], [20.0])
                self.assertEqual(analysis.meta["directory"], str(directory))
                empty = flame.analyze_recording(
                    directory, perf_files=[first, second], sample_window=(30.0, 40.0))
            warnings = " ".join(empty.summary["warnings"])
            self.assertIn("no samples fall inside the recording window", warnings)

    def test_report_recording_refactor_and_independent_warnings(self):
        with tempfile.TemporaryDirectory() as tmp:
            directory = Path(tmp)
            meta = make_meta(git_commit="c1")
            samples = [make_sample("gpu", 1, [("work", "cpu")], weight=1)]
            summary = flame.build_summary(meta, samples, root=ROOT, modules=MODULES)
            flame.write_report_files(directory, summary, samples)
            with mock.patch.object(flame, "analyze_recording") as analyze:
                analysis = flame.Analysis(summary, samples, meta, [])
                analyze.return_value = analysis
                result = flame.report_recording(directory)
            analyze.assert_called_once()
            self.assertIs(result, analysis)
            with self.assertRaises(flame.FlameError):
                flame.report_recording(Path(tmp) / "missing")


if __name__ == "__main__":
    unittest.main()
