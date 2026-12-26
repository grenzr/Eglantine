#!/usr/bin/env python3

# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

import base64
import contextlib
import io
import json
import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent))
import benchmark
import benchmark_step


def fixture(root, stages):
    manifest = root / "suite.json"
    manifest.write_text(json.dumps({
        "variants": {"emulated": {"gpu": "emulated"}},
        "cases": [{"id": "c", "program_id": "0400C3F00006E000", "game": "game.nup",
                   "boot": stages}],
    }))
    hold = {"address": "127.0.0.1:6545", "pid": 4321, "manifest": str(manifest),
            "case": "c", "failed_stage": None, "error": None, "binary_sha256": None}
    hold_path = root / "hold.json"
    hold_path.write_text(json.dumps(hold))
    return manifest, hold_path


class FakeClient:
    def __init__(self, address):
        self.address = address
        self.closed = False

    def call(self, method, _params, _timeout):
        if method == "screenshot":
            return {"png_base64": base64.b64encode(b"png").decode()}
        return {"presents": 1}

    def close(self):
        self.closed = True


class StageRangeTest(unittest.TestCase):
    def test_ranges_are_inclusive(self):
        self.assertEqual(benchmark_step.parse_stages("0:2", 5), [0, 1, 2])
        self.assertEqual(benchmark_step.parse_stages("2", 5), [2])
        self.assertEqual(benchmark_step.parse_stages("3:", 5), [3, 4])

    def test_out_of_range_and_bad_specs_are_clear(self):
        for spec in ("5", "2:5", "3:1", ":2", "-1", "a", "1:2:3", ""):
            with self.subTest(spec), self.assertRaises(ValueError) as caught:
                benchmark_step.parse_stages(spec, 5)
            self.assertRegex(str(caught.exception), r"stages|range")


class ListAndStopTest(unittest.TestCase):
    def test_list_prints_numbered_stages(self):
        with tempfile.TemporaryDirectory() as folder:
            _manifest, hold_path = fixture(Path(folder), [{"wait_s": 0}, {"wait_s": 1}])
            stdout = io.StringIO()
            with contextlib.redirect_stdout(stdout):
                code = benchmark_step.main([str(hold_path), "--list"])
            self.assertEqual(code, 0)
            lines = stdout.getvalue().splitlines()
            self.assertTrue(lines[0].startswith("0: "))
            self.assertTrue(lines[1].startswith("1: "))
            self.assertIn("wait_s", lines[0])

    def test_stop_refuses_a_pid_that_is_not_a_held_benchmark(self):
        with tempfile.TemporaryDirectory() as folder:
            _manifest, hold_path = fixture(Path(folder), [{"wait_s": 0}])
            data = json.loads(hold_path.read_text())
            data["pid"] = os.getpid()
            hold_path.write_text(json.dumps(data))
            stderr = io.StringIO()
            with contextlib.redirect_stderr(stderr):
                code = benchmark_step.main([str(hold_path), "--stop"])
            self.assertEqual(code, 1)
            self.assertIn("refusing to stop PID", stderr.getvalue())


class StagesTest(unittest.TestCase):
    def test_stages_run_in_order_and_stop_at_first_failure(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            manifest, hold_path = fixture(root, [{"wait_s": 0}, {"wait_s": 1}, {"wait_s": 2}])
            calls = []

            def run_stage(_client, _process, stage, _deadline, _out, _args):
                calls.append(stage["wait_s"])
                if stage["wait_s"] == 1:
                    raise RuntimeError("stage broke")

            with mock.patch.object(benchmark_step, "Emulator", FakeClient), \
                    mock.patch.object(benchmark, "run_stage", side_effect=run_stage), \
                    contextlib.redirect_stdout(io.StringIO()):
                code = benchmark_step.main([str(hold_path), "--stages", "0:2"])
            self.assertEqual(code, 1)
            self.assertEqual(calls, [0, 1])
            self.assertEqual((root / "checkpoint-failed.png").read_bytes(), b"png")
            self.assertTrue(manifest.is_file())

    def test_stages_report_each_ok_stage(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            _manifest, hold_path = fixture(root, [{"wait_s": 0}, {"wait_s": 1}])
            orders = []

            def run_stage(_client, _process, stage, _deadline, _out, _args):
                orders.append(stage["wait_s"])

            stdout = io.StringIO()
            with mock.patch.object(benchmark_step, "Emulator", FakeClient), \
                    mock.patch.object(benchmark, "run_stage", side_effect=run_stage), \
                    contextlib.redirect_stdout(stdout):
                code = benchmark_step.main([str(hold_path), "--stages", "1"])
            self.assertEqual(code, 0)
            self.assertEqual(orders, [1])
            self.assertIn("stage 1: ok", stdout.getvalue())


if __name__ == "__main__":
    unittest.main()
