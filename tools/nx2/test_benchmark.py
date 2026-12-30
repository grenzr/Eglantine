#!/usr/bin/env python3

# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

import configparser
import contextlib
import hashlib
import io
import json
import os
from pathlib import Path
import sys
import tempfile
import threading
import time
from types import SimpleNamespace
import unittest
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent))
import benchmark

HERE = Path(__file__).resolve().parent


def read_ini(path):
    config = configparser.ConfigParser(interpolation=None, strict=False, delimiters=("=",))
    config.optionxform = str
    with path.open() as stream:
        config.read_file(stream)
    return config


class ConfigTest(unittest.TestCase):
    def make_config(self, source_text, variant, frame_limit):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        root = Path(temp.name)
        source = root / "base.ini"
        source.write_text(source_text)
        profile = root / "profile"
        profile.mkdir()
        destination = root / "trial.ini"
        benchmark.isolated_config(source, destination, profile, variant, None,
                                  frame_limit=frame_limit)
        return read_ini(destination)

    def test_unlocked_is_default_and_overrides_ini_and_variant_vsync(self):
        config = self.make_config(
            "[Core]\nuse_speed_limit=true\nspeed_limit=50\ncurrent_speed_mode=2\n"
            "[Renderer]\nuse_vsync=2\n",
            {"gpu": "emulated", "ini": {"Renderer": {"use_vsync": 1}}},
            "unlocked",
        )
        self.assertEqual(config.get("Core", "use_speed_limit"), "false")
        self.assertEqual(config.get("Renderer", "use_vsync"), "0")

    def test_default_call_is_unlocked(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            source = root / "base.ini"
            source.write_text("[Core]\nuse_speed_limit=true\n[Renderer]\nuse_vsync=2\n")
            profile = root / "profile"
            profile.mkdir()
            destination = root / "trial.ini"
            benchmark.isolated_config(source, destination, profile,
                                      {"gpu": "emulated", "ini": {"Renderer": {"use_vsync": 1}}},
                                      None)
            config = read_ini(destination)
            self.assertEqual(config.get("Core", "use_speed_limit"), "false")
            self.assertEqual(config.get("Renderer", "use_vsync"), "0")

    def test_capped_forces_limiter_but_leaves_vsync(self):
        config = self.make_config(
            "[Core]\nuse_speed_limit=false\nspeed_limit=50\ncurrent_speed_mode=1\n"
            "[Renderer]\nuse_vsync=3\n",
            {"gpu": "emulated", "ini": {"Renderer": {"use_vsync": 1}}},
            "capped",
        )
        self.assertEqual(config.get("Core", "use_speed_limit"), "true")
        self.assertEqual(config.get("Core", "speed_limit"), "100")
        self.assertEqual(config.get("Core", "current_speed_mode"), "0")
        self.assertEqual(config.get("Renderer", "use_vsync"), "1")

    def test_variants_cannot_set_the_frame_limiter(self):
        for key in ("use_speed_limit", "speed_limit", "current_speed_mode"):
            with self.subTest(key):
                with self.assertRaises(ValueError) as caught:
                    benchmark.validate_variant(
                        {"gpu": "emulated", "ini": {"Core": {key: 1}}})
                self.assertIn("--capped", str(caught.exception))


class SwitchOverrideTest(unittest.TestCase):
    def test_scarletnx_overrides_reach_the_emulator_and_are_recorded_in_variants(self):
        original = {"emulated": {"gpu": "emulated", "env": {"EDEN_NX2_PIPELINE_WORKERS": "4"}}}
        variants = benchmark.apply_switch_overrides(
            original, ["EDEN_SCARLETNX_PROFILE=1", "EDEN_SCARLETNX_JIT_BUDGET=8192",
                       "EDEN_SCARLETNX_DISK_CACHE=0",
                       "EDEN_NX2_PIPELINE_WORKERS=8"])
        self.assertEqual(original["emulated"]["env"]["EDEN_NX2_PIPELINE_WORKERS"], "4")
        self.assertEqual(variants["emulated"]["env"]["EDEN_NX2_PIPELINE_WORKERS"], "8")
        with mock.patch.dict(os.environ, {"EDEN_SCARLETNX_PROFILE": "0"}, clear=True):
            env = benchmark.benchmark_environment(Path("/scratch"), Path("/cache"),
                                                  variants["emulated"], {})
        rest, arguments = benchmark.switches.split(env)
        self.assertNotIn("EDEN_SCARLETNX_PROFILE", rest)
        self.assertIn("EDEN_SCARLETNX_PROFILE=1", arguments)
        self.assertIn("EDEN_SCARLETNX_JIT_BUDGET=8192", arguments)
        self.assertIn("EDEN_SCARLETNX_DISK_CACHE=0", arguments)
        self.assertIn("EDEN_NX2_PIPELINE_WORKERS=8", arguments)

    def test_managed_and_undeclared_switches_are_rejected(self):
        variants = {"emulated": {"gpu": "emulated"}}
        for assignment in ("EDEN_SCARLETNX_UNKNOWN=1", "EDEN_NX2_DEBUG_SERVER=127.0.0.1:0",
                           "EDEN_SCARLETNX_PROFILE", "EDEN_SCARLETNX_PROFILE=1\0bad",
                           "PATH=/tmp"):
            with self.subTest(assignment=assignment), self.assertRaises(ValueError):
                benchmark.apply_switch_overrides(variants, [assignment])


class AtCapTest(unittest.TestCase):
    def check(self, frame_limit, rates):
        result = {}
        cap = benchmark.apply_at_cap(result, frame_limit, [{"game_fps": rate} for rate in rates])
        self.assertEqual(result["at_cap"], cap is not None)
        return cap

    def test_a_movie_at_60_before_an_unlocked_race_is_flagged(self):
        movie = [60.98, 59.5, 59.1, 60.2, 61.0, 60.9, 59.8, 60.1]
        self.assertEqual(self.check("unlocked", movie + [85.0, 104.0, 81.0, 71.0]), 60)

    def test_a_game_held_at_30_is_flagged(self):
        self.assertEqual(self.check("unlocked", [30.0, 29.8, 30.4, 22.0]), 30)

    def test_unlocked_play_and_capped_runs_are_not_flagged(self):
        for frame_limit, rates in (("unlocked", [85.0, 104.0, 60.2, 71.0, 83.0]),
                                   ("unlocked", []), ("unlocked", [float("nan")]),
                                   ("capped", [60.0, 60.0])):
            with self.subTest((frame_limit, rates)):
                self.assertIsNone(self.check(frame_limit, rates))


class StartupTest(unittest.TestCase):
    def write_trace(self, text):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        path = Path(temp.name) / "benchmark-perf.123.csv"
        path.write_text(text)
        return path

    def test_leading_zero_line_and_thresholds_before_measurement(self):
        path = self.write_trace(
            "0\n"
            "monotonic_seconds,presents,game_fps,speed_percent,frametime_ms\n"
            "100.000000,10,60.0000,100.0000,16.6000\n"
            "100.500000,60,60.0000,100.0000,16.6000\n"
            "101.000000,300,60.0000,100.0000,16.6000\n"
            "102.500000,600,60.0000,100.0000,16.6000\n"
            "105.000000,1200,60.0000,100.0000,16.6000\n"
            "106.000000,1300,60.0000,100.0000,16.6000\n"
        )
        rows = benchmark.read_benchmark_trace(path)
        self.assertEqual(len(rows), 6)
        self.assertEqual(rows[0], (100.0, 10))
        self.assertEqual(benchmark.startup_times(rows, 104.0),
                         {"60": 0.5, "300": 1.0, "600": 2.5})
        self.assertEqual(benchmark.startup_times(rows, 106.0),
                         {"60": 0.5, "300": 1.0, "600": 2.5, "1200": 5.0})
        self.assertEqual(benchmark.startup_times(rows, 100.2), {})

    def test_missing_trace_is_none(self):
        with tempfile.TemporaryDirectory() as folder:
            self.assertIsNone(benchmark.read_startup(Path(folder) / "missing.csv"))

    def test_comparison_csv_has_startup_600(self):
        with tempfile.TemporaryDirectory() as folder:
            output = Path(folder)
            trials = [{
                "case": "case", "variant": "emulated", "status": "ok",
                "result": {"presents_per_second": 60.0, "startup": {"600": 4.5},
                           "median_game_fps": 60.0},
            }]
            benchmark.summarize(output, trials, "emulated")
            with (output / "comparison.csv").open() as stream:
                rows = list(benchmark.csv.DictReader(stream))
            self.assertEqual(rows[0]["startup_600_s"], "4.5")


class BuildIdentityTest(unittest.TestCase):
    def test_binary_sha256(self):
        with tempfile.TemporaryDirectory() as folder:
            path = Path(folder) / "binary"
            data = b"eglantine test binary\n"
            path.write_bytes(data)
            self.assertEqual(benchmark.sha256_file(path), hashlib.sha256(data).hexdigest())


class WaitForServerTest(unittest.TestCase):
    def test_a_split_log_line_still_finds_the_debug_server(self):
        with tempfile.TemporaryDirectory() as folder:
            log_path = Path(folder) / "emulator.log"
            log_path.write_bytes(b"booting\nDebug server listening on 127.0.0.1:")

            class Process:
                exited = False

                def poll(self):
                    return 0 if self.exited else None

            process = Process()
            outcome = {}

            def wait():
                try:
                    outcome["client"] = benchmark.wait_for_server(
                        process, log_path, time.monotonic() + 5)
                except Exception as error:
                    outcome["error"] = error

            thread = threading.Thread(target=wait)
            thread.start()
            time.sleep(0.3)
            with log_path.open("ab") as stream:
                stream.write(b"45678, dump dir /tmp\n")
                stream.flush()
            time.sleep(0.5)
            process.exited = True
            thread.join(5)
            self.assertFalse(thread.is_alive())
            self.assertNotIn("error", outcome)
            self.assertEqual((outcome["client"].host, outcome["client"].port),
                             ("127.0.0.1", 45678))


class FakeClient:
    def __init__(self, presents_per_second):
        self.rate = presents_per_second
        self.sent = []

    def call(self, method, params, timeout):
        if method == "status":
            return {"presents": int(time.monotonic() * self.rate)}
        self.sent.append((method, params))
        return {}


class MenuInputTest(unittest.TestCase):
    def press_frames(self, rate):
        client = FakeClient(rate)
        benchmark.mkw.press(client, ["A"], 18)
        (_, params), = client.sent
        return params["steps"][0]["frames"]

    def test_a_press_lasts_as_long_on_an_unlocked_menu(self):
        self.assertAlmostEqual(self.press_frames(60), 18, delta=3)
        self.assertAlmostEqual(self.press_frames(325), 97, delta=5)
        self.assertEqual(self.press_frames(0), 18)

    def test_the_yellow_entry_on_a_dark_banner_is_the_highlighted_one(self):
        def screen(row):
            pixels = bytearray(b"\xe0\xc8\x96" * (640 * 360))
            for y in range(360):
                for x in range(72, 190):
                    if row is not None and abs(y - row) <= 10:
                        color = b"\xff\xe6\x28" if x % 4 == 0 else b"\x14\x14\x14"
                        pixels[(y * 640 + x) * 3:(y * 640 + x) * 3 + 3] = color
            return bytes(pixels)

        for name, row in benchmark.mkw.MENU_ROWS.items():
            with self.subTest(name), mock.patch.object(benchmark.mkw, "raw_rgb",
                                                       return_value=screen(row // 2)):
                self.assertAlmostEqual(benchmark.mkw.highlighted_row(b""), row, delta=10)
        with mock.patch.object(benchmark.mkw, "raw_rgb", return_value=screen(None)):
            self.assertIsNone(benchmark.mkw.highlighted_row(b""))

    def test_a_wait_sends_no_input(self):
        client = FakeClient(60)
        benchmark.mkw.send(client, [{"frames": 1}])
        self.assertEqual(client.sent, [])


class MarioKartSuiteTest(unittest.TestCase):
    def load(self, name):
        suite = json.loads((HERE / "benchmarks" / name).read_text())
        for case in suite["cases"]:
            with self.subTest(name, case=case["id"]):
                benchmark.validate_case({**suite.get("case_defaults", {}), **case})
        return suite

    def test_every_course_case_validates_without_waiting_for_a_character_or_kart(self):
        suite = self.load("mario-kart-world.json")
        for case in suite["cases"]:
            for stage in case.get("boot", []):
                self.assertNotEqual(stage.get("wait_menu"), "Mario")
                self.assertNotEqual(stage.get("wait_menu"), "Standard Kart")
                self.assertNotEqual(stage.get("wait_text"), "Mario")
                self.assertNotEqual(stage.get("wait_text"), "Standard Kart")
        course_cases = [case for case in suite["cases"] if "expected_scene" in case
                        and case["id"] != "mkw-grand-prix"]
        self.assertEqual(len(course_cases), 48)
        for case in course_cases:
            waits = [stage.get("wait_select") for stage in case["boot"]]
            self.assertIn("character", waits)
            self.assertIn("kart", waits)

    def test_grand_prix_case_is_opt_in(self):
        suite = self.load("mario-kart-world.json")
        case = next(case for case in suite["cases"] if case["id"] == "mkw-grand-prix")
        self.assertIs(case["enabled"], False)
        self.assertEqual(case["measure"], [{"frames": 1500, "buttons": ["A"]}])
        first = case["boot"][0]
        self.assertEqual((first["wait_menu"], first["timeout_s"]), ("to start", 180))
        self.assertFalse(any("wait_s" in stage for stage in case["boot"]))
        presses = [stage for stage in case["boot"]
                   if stage.get("steps") == [{"frames": 18, "buttons": ["A"]}]]
        self.assertEqual(len(presses), 8)

    def test_calibration_looks_for_the_courses_the_suite_selects(self):
        names = benchmark.mkw.course_names()
        self.assertEqual(len(names), 48)
        self.assertIn("Crown City", names)

    def test_every_enabled_course_is_on_the_calibrated_map(self):
        courses = json.loads((HERE / "benchmarks/mkw-course-map.json").read_text())["courses"]
        self.assertEqual({tuple(spot) for spot in courses.values()},
                         set(benchmark.mkw.COURSE_SPOTS))
        enabled = {stage["select_course"] for case in self.load("mario-kart-world.json")["cases"]
                   if case.get("enabled", True)
                   for stage in case["boot"] if "select_course" in stage}
        self.assertEqual(enabled, set(courses))

    def test_calibration_and_probe_cases_also_validate(self):
        for name in ("mkw-calibrate.json", "mkw-probe.json"):
            with self.subTest(name):
                self.load(name)

    def test_wait_select_values_are_validated(self):
        case = {"id": "x", "program_id": "0400C3F00006E000", "game": "x.nup",
                "boot": [{"wait_select": "character"}]}
        benchmark.validate_case(case)
        case["boot"] = [{"wait_select": "Mario"}]
        with self.assertRaises(ValueError):
            benchmark.validate_case(case)


class SuiteStopTest(unittest.TestCase):
    def make_args(self, root, **changes):
        binary = root / "eden-cli"
        binary.write_bytes(b"binary")
        scratch = root / "scratch"
        scratch.mkdir()
        data = root / "data"
        data.mkdir()
        args = SimpleNamespace(
            binary=binary, background=True, clear_shader_cache=False, config=None,
            resolution=None, output=root / "out", scratch_dir=scratch, data_dir=data,
            load_dir=None, video_fps=30, overlay_layout=benchmark.OVERLAY_DEFAULT,
            overlay_corner="top-left", progress=False, hold=False, hold_minutes=20,
            keep_going=False, skip_screens=True, frame_limit="unlocked", capped=False,
        )
        for key, value in changes.items():
            setattr(args, key, value)
        return args

    def cases(self):
        return {
            name: {"id": name, "program_id": "0400C3F00006E000", "game": "game.nup",
                   "measure": [{"frames": 1}]}
            for name in ("a", "b")
        }

    def test_first_failure_stops_the_suite_and_reports_what_was_not_run(self):
        with tempfile.TemporaryDirectory() as folder:
            args = self.make_args(Path(folder), progress=True)
            calls = []

            def run_trial(_args, _capture, _seed, case, name, _variant, _out, _trial, _cache):
                calls.append((case["id"], name, 1))
                if case["id"] == "a":
                    raise RuntimeError("boom")

            stdout, stderr = io.StringIO(), io.StringIO()
            with mock.patch.object(benchmark, "check_idle"), \
                    mock.patch.object(benchmark, "run_trial", side_effect=run_trial), \
                    contextlib.redirect_stdout(stdout), contextlib.redirect_stderr(stderr):
                code = benchmark.run_suite(args, self.cases(),
                                           {"emulated": {"gpu": "emulated"}}, 1, "emulated")
            self.assertEqual(code, 1)
            self.assertEqual(calls, [("a", "emulated", 1)])
            trials = json.loads((args.output / "trials.json").read_text())
            self.assertEqual([(trial["status"], trial["error"]) for trial in trials],
                             [("failed", "boom")])
            result = json.loads((args.output / "a/emulated/01/result.json").read_text())
            self.assertEqual(result["status"], "failed")
            self.assertFalse((args.output / "b").exists())
            self.assertTrue((args.output / "comparison.csv").is_file())
            self.assertIn("b / emulated / repeat 1", stdout.getvalue())
            events = [json.loads(line[len(benchmark.PROGRESS_PREFIX):])
                      for line in stdout.getvalue().splitlines()
                      if line.startswith(benchmark.PROGRESS_PREFIX)]
            self.assertEqual(events, [{"running": "a/emulated/01"}, {"status": "failed"}])

    def test_keep_going_runs_every_trial(self):
        with tempfile.TemporaryDirectory() as folder:
            args = self.make_args(Path(folder), keep_going=True)
            calls = []

            def run_trial(_args, _capture, _seed, case, name, _variant, _out, _trial, _cache):
                calls.append((case["id"], name, 1))
                if case["id"] == "a":
                    raise RuntimeError("boom")

            stdout = io.StringIO()
            with mock.patch.object(benchmark, "check_idle"), \
                    mock.patch.object(benchmark, "run_trial", side_effect=run_trial), \
                    contextlib.redirect_stdout(stdout), \
                    contextlib.redirect_stderr(io.StringIO()):
                code = benchmark.run_suite(args, self.cases(),
                                           {"emulated": {"gpu": "emulated"}}, 1, "emulated")
            self.assertEqual(code, 1)
            self.assertEqual(calls, [("a", "emulated", 1), ("b", "emulated", 1)])
            trials = json.loads((args.output / "trials.json").read_text())
            self.assertEqual([trial["status"] for trial in trials], ["failed", "ok"])
            self.assertNotIn("not run after failure", stdout.getvalue())


class HoldValidationTest(unittest.TestCase):
    def test_hold_needs_one_case_one_variant_and_one_repeat(self):
        benchmark.validate_hold({"a": {}}, {"emulated": {}}, 1, True, 20)
        bad = (
            ({"a": {}, "b": {}}, {"emulated": {}}, 1, "--hold requires exactly one case"),
            ({"a": {}}, {"emulated": {}, "hle": {}}, 1, "--hold requires exactly one variant"),
            ({"a": {}}, {"emulated": {}}, 2, "--hold requires --repeats 1"),
        )
        for cases, variants, repeats, message in bad:
            with self.subTest(message), self.assertRaises(ValueError) as caught:
                benchmark.validate_hold(cases, variants, repeats, True, 20)
            self.assertIn(message, str(caught.exception))
        for minutes in (0, 61):
            with self.subTest(minutes), self.assertRaises(ValueError):
                benchmark.validate_hold({"a": {}}, {"emulated": {}}, 1, True, minutes)

    def test_hold_flag_rejects_multiple_cases_before_launch(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            manifest = root / "suite.json"
            manifest.write_text(json.dumps({
                "variants": {"emulated": {"gpu": "emulated"}},
                "cases": [{"id": name, "program_id": "0400C3F00006E000", "game": "game.nup"}
                          for name in ("a", "b")],
            }))
            stderr = io.StringIO()
            with mock.patch.object(sys, "argv", ["benchmark.py", str(manifest), "--hold"]), \
                    contextlib.redirect_stderr(stderr):
                code = benchmark.main()
            self.assertEqual(code, 1)
            self.assertIn("--hold requires exactly one case", stderr.getvalue())


class HoldTrialTest(unittest.TestCase):
    class Process:
        returncode = None
        pid = 4321

        def poll(self):
            return None

    class Client:
        host = "127.0.0.1"
        port = 6545

        def __init__(self, case):
            self.case = case
            self.closed = False

        def call(self, method, _params, _timeout):
            return {"switch2": True, "program_id": self.case["program_id"].upper()}

        def close(self):
            self.closed = True

    def run_hold(self, failed=None):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        root = Path(folder.name)
        scratch = root / "scratch"
        scratch.mkdir()
        out = root / "out"
        out.mkdir()
        seed = root / "seed"
        seed.mkdir()
        binary = root / "eden-cli"
        binary.write_bytes(b"binary")
        manifest = root / "suite.json"
        manifest.write_text("{}")
        case = {"id": "c", "program_id": "0400C3F00006E000", "game": "game.nup",
                "measure": [{"frames": 1}]}
        args = SimpleNamespace(
            scratch_dir=scratch, config=None, resolution=None, binary=binary, background=True,
            overlay_layout=benchmark.OVERLAY_DEFAULT, overlay_corner="top-left",
            frame_limit="unlocked", hold=True, hold_minutes=1, manifest=manifest,
            binary_sha256="deadbeef", ignored_pids=(),
        )

        def fake_copy(source, destination):
            destination.mkdir(parents=True, exist_ok=True)

        def prepare(*_args):
            if failed is not None:
                raise benchmark.StageError(*failed)

        capture = SimpleNamespace(background_environment=lambda _out: {})
        with mock.patch.object(benchmark.subprocess, "Popen", return_value=self.Process()), \
                mock.patch.object(benchmark, "wait_for_server",
                                  return_value=self.Client(case)), \
                mock.patch.object(benchmark, "verify_title"), \
                mock.patch.object(benchmark, "prepare_scene", side_effect=prepare), \
                mock.patch.object(benchmark, "measure",
                                  side_effect=AssertionError("must not measure")), \
                mock.patch.object(benchmark, "copy_tree", side_effect=fake_copy), \
                mock.patch.object(benchmark, "share_unpacked_games"), \
                mock.patch.object(benchmark, "check_idle"), \
                mock.patch.object(benchmark, "stop_process"), \
                mock.patch.object(benchmark.time, "sleep", side_effect=KeyboardInterrupt):
            cache = root / "cache"
            cache.mkdir()
            with contextlib.redirect_stdout(io.StringIO()):
                benchmark.run_trial(args, capture, seed, case, "emulated", {"gpu": "emulated"},
                                    out, {}, cache)
        return out

    def test_hold_writes_hold_json_and_does_not_measure(self):
        out = self.run_hold()
        data = json.loads((out / "hold.json").read_text())
        self.assertEqual(data["address"], "127.0.0.1:6545")
        self.assertEqual(data["pid"], os.getpid())
        self.assertEqual(data["case"], "c")
        self.assertIsNone(data["failed_stage"])
        self.assertIsNone(data["error"])
        self.assertEqual(data["binary_sha256"], "deadbeef")
        self.assertTrue(Path(data["manifest"]).is_file())
        self.assertFalse((out / "result.json").exists())

    def test_failed_stage_is_recorded_but_still_held(self):
        out = self.run_hold((2, "stage failed"))
        data = json.loads((out / "hold.json").read_text())
        self.assertEqual(data["failed_stage"], 2)
        self.assertEqual(data["error"], "stage failed")

    def test_held_trial_is_not_summarised_as_passed_or_measured(self):
        with tempfile.TemporaryDirectory() as folder:
            output = Path(folder)
            benchmark.summarize(output, [{"case": "c", "variant": "emulated",
                                          "status": "held"}], "emulated")
            with (output / "comparison.csv").open() as stream:
                row = next(benchmark.csv.DictReader(stream))
            self.assertEqual(row["passed"], "0")
            self.assertEqual(row["presents_per_second"], "")
            self.assertEqual(row["median_game_fps"], "")
            self.assertEqual(row["startup_600_s"], "")


class CalibrationTest(unittest.TestCase):
    def test_incomplete_calibration_leaves_the_course_map_untouched(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            out = root / "out"
            out.mkdir()
            course_map = root / "mkw-course-map.json"
            original = b'{"screen": [1280, 720], "courses": {"old": [1, 2]}}\n'
            course_map.write_bytes(original)
            spot = benchmark.mkw.COURSE_SPOTS[0]
            partial = {"Crown City": [spot[0], spot[1]]}
            args = SimpleNamespace(course_map=course_map)
            with mock.patch.object(benchmark.mkw, "scan", return_value=partial), \
                    mock.patch.object(benchmark.mkw, "screenshot", return_value=b"shot"), \
                    mock.patch.object(benchmark.mkw, "course_names", return_value=["Crown City"]), \
                    contextlib.redirect_stderr(io.StringIO()):
                with self.assertRaises(benchmark.StageError) as caught:
                    benchmark.run_stage(None, None, {"calibrate": True},
                                        time.monotonic() + 60, out, args, index=0)
            self.assertIn("missing", str(caught.exception))
            self.assertEqual(caught.exception.stage, 0)
            self.assertEqual(course_map.read_bytes(), original)
            self.assertEqual((out / "checkpoint-failed.png").read_bytes(), b"shot")


class CourseMapStepTest(unittest.TestCase):
    def test_scan_stops_after_five_consecutive_misses(self):
        spots = tuple((100 + index, 50) for index in range(6))
        with mock.patch.object(benchmark.mkw, "COURSE_SPOTS", spots), \
                mock.patch.object(benchmark.mkw, "open_map", return_value=True), \
                mock.patch.object(benchmark.mkw, "go_to", return_value=None), \
                contextlib.redirect_stdout(io.StringIO()):
            with self.assertRaises(RuntimeError) as caught:
                benchmark.mkw.scan(object(), ["Course"])
        self.assertIn("100", str(caught.exception))
        self.assertEqual(benchmark.mkw.MAX_MISSES, 5)

    def test_a_hit_resets_the_miss_count(self):
        spots = tuple((100 + index, 50) for index in range(9))
        answers = [None, None, None, None, "Course A", None, None, None, None]
        with mock.patch.object(benchmark.mkw, "COURSE_SPOTS", spots), \
                mock.patch.object(benchmark.mkw, "open_map", return_value=True), \
                mock.patch.object(benchmark.mkw, "go_to", side_effect=answers), \
                contextlib.redirect_stdout(io.StringIO()):
            found = benchmark.mkw.scan(object(), ["Course A"])
        self.assertEqual(found, {"Course A": [104, 50]})

    def test_go_to_gives_up_without_a_cursor(self):
        with mock.patch.object(benchmark.mkw, "screenshot", return_value=b"png") as shot, \
                mock.patch.object(benchmark.mkw, "cursor_position", return_value=None), \
                mock.patch.object(benchmark.mkw, "move_cursor") as move, \
                mock.patch.object(benchmark.mkw.time, "sleep"):
            self.assertIsNone(benchmark.mkw.go_to(object(), (100, 100), ["Course"]))
        self.assertEqual(shot.call_count, 8)
        move.assert_not_called()

    def test_go_to_gives_up_when_the_cursor_is_stuck(self):
        with mock.patch.object(benchmark.mkw, "screenshot", return_value=b"png"), \
                mock.patch.object(benchmark.mkw, "cursor_position", return_value=(10.0, 10.0)), \
                mock.patch.object(benchmark.mkw, "move_cursor") as move, \
                mock.patch.object(benchmark.mkw.time, "sleep"):
            self.assertIsNone(benchmark.mkw.go_to(object(), (100, 100), ["Course"]))
        self.assertEqual(move.call_count, 4)

    def test_screens_are_numbered_with_reader_and_value(self):
        with tempfile.TemporaryDirectory() as folder:
            out = Path(folder)
            benchmark.mkw.save_screen(out, "menu", "Single Player", b"one")
            benchmark.mkw.save_screen(out, "timer", "running", b"two")
            benchmark.mkw.save_screen(out, "course", "Rainbow Road", b"three")
            names = sorted(path.name for path in (out / "screens").iterdir())
            self.assertEqual(names, ["01-menu-single-player.png", "02-timer-running.png",
                                     "03-course-rainbow-road.png"])


if __name__ == "__main__":
    unittest.main()
