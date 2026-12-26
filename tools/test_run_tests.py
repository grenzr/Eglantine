#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

import json
import os
from pathlib import Path
import signal
import subprocess
import sys
import tempfile
import time
import unittest

SCRIPT = Path(__file__).resolve().parent / "run-tests.py"

FAKE = '''#!/usr/bin/env python3
import json
import os
import signal
import subprocess
import sys
import time

CONFIG = json.loads(r"""{config}""")
args = sys.argv[1:]
shard_count = None
shard_index = None
list_tests = False
xml_out = None
i = 0
while i < len(args):
    a = args[i]
    if a == "--shard-count":
        shard_count = int(args[i + 1]); i += 2
    elif a == "--shard-index":
        shard_index = int(args[i + 1]); i += 2
    elif a == "--list-tests":
        list_tests = True; i += 1
    elif a == "--allow-running-no-tests":
        i += 1
    elif a == "--reporter":
        value = args[i + 1]
        if value.startswith("xml::out="):
            xml_out = value[len("xml::out="):]
        i += 2
    else:
        i += 1

tests = CONFIG.get("tests", [])
if list_tests:
    print('<?xml version="1.0"?>')
    print("<MatchingTests>")
    for name in tests:
        print("  <TestCase><Name>" + name + "</Name></TestCase>")
    print("</MatchingTests>")
    sys.exit(0)

if shard_count:
    if CONFIG.get("shuffle") or "decl" not in args:
        tests = tests[shard_index:] + tests[:shard_index]
    chosen = [t for n, t in enumerate(tests) if n % shard_count == shard_index]
else:
    chosen = list(tests)

if CONFIG.get("sleep_part") == shard_index:
    child = subprocess.Popen([sys.executable, "-c", "import time; time.sleep(60)"])
    if CONFIG.get("pidfile"):
        with open(CONFIG["pidfile"], "w") as handle:
            handle.write(str(child.pid))
    time.sleep(60)
if CONFIG.get("kill_part") == shard_index:
    os.kill(os.getpid(), signal.SIGKILL)

print("fake tests part " + str(shard_index))
missing = CONFIG.get("missing", 0)
if missing and shard_index == shard_count - 1:
    chosen = chosen[:len(chosen) - missing]
shown = chosen
fails = set(CONFIG.get("fail", []))
skips = set(CONFIG.get("skip", []))
passed = failed = skipped = 0
rows = []
for name in shown:
    if name in fails:
        result = '<OverallResult success="false" skips="0"/>'
        failed += 1
    elif name in skips:
        result = '<OverallResult success="true" skips="1"/>'
        skipped += 1
    else:
        result = '<OverallResult success="true" skips="0"/>'
        passed += 1
    rows.append('<TestCase name="' + name + '">' + result + "</TestCase>")
if xml_out:
    with open(xml_out, "w") as handle:
        handle.write('<?xml version="1.0"?>\\n<Catch2TestRun>\\n')
        handle.write("\\n".join(rows))
        handle.write(
            '\\n<OverallResultsCases successes="%d" failures="%d" skips="%d"/>\\n</Catch2TestRun>\\n'
            % (passed, failed, skipped)
        )
sys.exit(1 if failed else 0)
'''


def make_fake(directory, config):
    path = Path(directory) / "fake_tests"
    path.write_text(FAKE.replace("{config}", json.dumps(config)))
    path.chmod(0o755)
    return path


def run_fake(directory, config, *args, timeout=8):
    binary = make_fake(directory, config)
    cmd = [sys.executable, "-I", str(SCRIPT), "--binary", str(binary), *args]
    env = dict(os.environ, TMPDIR=directory)
    started = time.monotonic()
    result = subprocess.run(cmd, capture_output=True, text=True, timeout=timeout, env=env)
    return result, time.monotonic() - started


TESTS8 = ["test 0", "test 1", "test 2", "test 3", "test 4", "test 5", "test 6", "test 7"]


class RunTestsScript(unittest.TestCase):
    def test_all_pass(self):
        with tempfile.TemporaryDirectory() as tmp:
            result, _ = run_fake(tmp, {"tests": TESTS8, "skip": ["test 1"]}, "--parts", "4")
        self.assertEqual(result.returncode, 0, result.stderr + result.stdout)
        self.assertIn("part 0: ok", result.stdout)
        self.assertIn("part 3: ok", result.stdout)
        self.assertIn("total: passed=7 failed=0 skipped=1", result.stdout)

    def test_failing_part(self):
        with tempfile.TemporaryDirectory() as tmp:
            result, _ = run_fake(
                tmp, {"tests": TESTS8, "fail": ["test 3"]}, "--parts", "4", "[some][tag]"
            )
        self.assertEqual(result.returncode, 1)
        self.assertIn("part 3: FAILED", result.stdout)
        self.assertIn("failed tests: test 3", result.stdout)
        rerun = [line for line in result.stdout.splitlines() if "rerun:" in line]
        self.assertEqual(len(rerun), 1)
        self.assertIn("--part 3", rerun[0])
        self.assertIn("'[some][tag]'", rerun[0])
        self.assertIn("logs kept in", result.stdout)

    def test_signal_killed_part_fails(self):
        with tempfile.TemporaryDirectory() as tmp:
            result, _ = run_fake(tmp, {"tests": TESTS8, "kill_part": 1}, "--parts", "4")
        self.assertEqual(result.returncode, 1)
        self.assertIn("part 1: FAILED", result.stdout)
        self.assertIn("exit code -9", result.stdout)

    def test_timeout_fails_and_kills_children(self):
        with tempfile.TemporaryDirectory() as tmp:
            pidfile = Path(tmp) / "child.pid"
            result, elapsed = run_fake(
                tmp,
                {"tests": TESTS8, "sleep_part": 1, "pidfile": str(pidfile)},
                "--parts", "2", "--timeout", "0.5",
            )
            self.assertEqual(result.returncode, 1)
            self.assertIn("part 1: FAILED", result.stdout)
            self.assertIn("timed out", result.stdout)
            self.assertLess(elapsed, 5)
            child_pid = int(pidfile.read_text())
            deadline = time.monotonic() + 2
            alive = True
            while alive and time.monotonic() < deadline:
                try:
                    os.kill(child_pid, 0)
                    time.sleep(0.05)
                except ProcessLookupError:
                    alive = False
            self.assertFalse(alive)

    def test_missing_tests_detected(self):
        with tempfile.TemporaryDirectory() as tmp:
            result, _ = run_fake(tmp, {"tests": TESTS8, "missing": 1}, "--parts", "4")
        self.assertEqual(result.returncode, 1)
        self.assertIn("coverage mismatch: selected 8 tests, 1 did not run", result.stdout)
        self.assertIn("did not run: test 7", result.stdout)

    def test_overlapping_parts_detected(self):
        with tempfile.TemporaryDirectory() as tmp:
            result, _ = run_fake(tmp, {"tests": TESTS8, "shuffle": True}, "--parts", "4")
        self.assertEqual(result.returncode, 1)
        self.assertIn("total: passed=8 failed=0", result.stdout)
        self.assertIn("coverage mismatch", result.stdout)

    def test_interrupt_stops_running_parts(self):
        with tempfile.TemporaryDirectory() as tmp:
            pidfile = Path(tmp) / "child.pid"
            binary = make_fake(tmp, {"tests": TESTS8, "sleep_part": 1, "pidfile": str(pidfile)})
            script = subprocess.Popen(
                [sys.executable, "-I", str(SCRIPT), "--binary", str(binary), "--parts", "2"],
                stdout=subprocess.PIPE, text=True, env=dict(os.environ, TMPDIR=tmp),
                preexec_fn=lambda: signal.signal(signal.SIGINT, signal.default_int_handler),
            )
            deadline = time.monotonic() + 5
            while not (pidfile.exists() and pidfile.read_text()) and time.monotonic() < deadline:
                time.sleep(0.02)
            script.send_signal(signal.SIGINT)
            output, _ = script.communicate(timeout=5)
        self.assertEqual(script.returncode, 1)
        self.assertIn("interrupted", output)

    def test_zero_selected_tests_fails(self):
        with tempfile.TemporaryDirectory() as tmp:
            result, _ = run_fake(tmp, {"tests": []}, "--parts", "4", "[typo]")
        self.assertEqual(result.returncode, 1)
        self.assertIn("0 tests selected", result.stdout)

    def test_single_part_runs_only_one(self):
        with tempfile.TemporaryDirectory() as tmp:
            result, _ = run_fake(tmp, {"tests": TESTS8}, "--parts", "4", "--part", "2")
        self.assertEqual(result.returncode, 0, result.stderr + result.stdout)
        self.assertIn("part 2: ok", result.stdout)
        self.assertNotIn("part 0:", result.stdout)
        self.assertIn("total: passed=2 failed=0 skipped=0 parts=1", result.stdout)


if __name__ == "__main__":
    unittest.main()
