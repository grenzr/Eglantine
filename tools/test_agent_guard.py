#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

import contextlib
import importlib.util
import io
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time
import unittest
from unittest import mock

SCRIPT = Path(__file__).resolve().parent / "agent-guard.py"
SPEC = importlib.util.spec_from_file_location("agent_guard", SCRIPT)
MODULE = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(MODULE)

PORTABILITY_FAKE = """import json
import sys
import time
from pathlib import Path

root = Path(__file__).resolve().parent.parent
with open(root / "calls.log", "a", encoding="utf-8") as log:
    log.write(json.dumps(["portability-check.py", *sys.argv[1:]]) + "\\n")
config_path = root / "portability.json"
config = json.loads(config_path.read_text(encoding="utf-8")) if config_path.exists() else {}
time.sleep(float(config.get("sleep", 0)))
if "raw" in config:
    print(config["raw"])
    sys.exit(int(config.get("exit", 0)))
print(json.dumps(config.get("output", {
    "errors": [], "warnings": [], "timeouts": [], "unverified": [], "skipped": {}, "notes": [],
})))
sys.exit(int(config.get("exit", 0)))
"""

LINT_FAKE = """import json
import sys
import time
from pathlib import Path

name = {name!r}
root = Path(__file__).resolve().parent.parent
with open(root / "calls.log", "a", encoding="utf-8") as log:
    log.write(json.dumps([name, *sys.argv[1:]]) + "\\n")
config_path = root / "lint.json"
configs = json.loads(config_path.read_text(encoding="utf-8")) if config_path.exists() else {{}}
config = configs.get(name, configs.get("*", {{}}))
time.sleep(float(config.get("sleep", 0)))
sys.stdout.write(config.get("stdout", ""))
sys.stderr.write(config.get("stderr", ""))
sys.exit(int(config.get("exit", 0)))
"""


class AgentGuardTest(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.repo = Path(self.temporary.name) / "repo"
        self.repo.mkdir()
        self.old_root = MODULE.ROOT
        self.old_deadline = MODULE.DEADLINE
        MODULE.ROOT = self.repo
        MODULE.DEADLINE = 240.0
        self.git("init", "-q", "-b", "main")
        self.git("config", "user.email", "test@example.com")
        self.git("config", "user.name", "Test")
        (self.repo / "tools").mkdir()
        (self.repo / "src").mkdir()
        (self.repo / "docs").mkdir()
        (self.repo / "tools" / "portability-check.py").write_text(
            PORTABILITY_FAKE, encoding="utf-8")
        (self.repo / "tools" / "knowledge.py").write_text(
            LINT_FAKE.format(name="knowledge.py"), encoding="utf-8")
        (self.repo / "tools" / "comment-lint.py").write_text(
            LINT_FAKE.format(name="comment-lint.py"), encoding="utf-8")
        (self.repo / "tools" / "stack-lint.py").write_text(
            LINT_FAKE.format(name="stack-lint.py"), encoding="utf-8")
        (self.repo / ".gitignore").write_text(
            "calls.log\nportability.json\nlint.json\n", encoding="utf-8")
        (self.repo / "src" / "a.cpp").write_text("int a;\n", encoding="utf-8")
        (self.repo / "docs" / "a.mdx").write_text("# doc\n", encoding="utf-8")
        self.git("add", "-A")
        self.git("commit", "-q", "-m", "initial")

    def tearDown(self):
        MODULE.ROOT = self.old_root
        MODULE.DEADLINE = self.old_deadline
        self.temporary.cleanup()

    def git(self, *arguments):
        result = subprocess.run(
            ["git", *arguments],
            cwd=str(self.repo),
            capture_output=True,
            text=True,
            env={**os.environ, "GIT_OPTIONAL_LOCKS": "0"},
        )
        self.assertEqual(result.returncode, 0, result.stderr)
        return result.stdout.strip()

    def run_hook(self, event):
        stdout = io.StringIO()
        stderr = io.StringIO()
        with contextlib.redirect_stdout(stdout), contextlib.redirect_stderr(stderr):
            code = MODULE.hook_event(event)
        return code, stdout.getvalue(), stderr.getvalue()

    def start(self, session="s1"):
        return self.run_hook({"session_id": session, "hook_event_name": "SessionStart"})

    def stop(self, session="s1"):
        return self.run_hook({"session_id": session, "hook_event_name": "Stop"})

    def prompt(self, session="s1"):
        return self.run_hook({"session_id": session, "hook_event_name": "UserPromptSubmit"})

    def portability_config(self, config):
        (self.repo / "portability.json").write_text(json.dumps(config), encoding="utf-8")

    def lint_config(self, config):
        (self.repo / "lint.json").write_text(json.dumps(config), encoding="utf-8")

    def calls(self):
        log = self.repo / "calls.log"
        if not log.exists():
            return []
        return [json.loads(line) for line in log.read_text(encoding="utf-8").splitlines() if line]

    def error_output(self, message="new error"):
        return {
            "errors": [{"target": "host", "file": "src/a.cpp", "line": 1, "message": message}],
            "warnings": [],
            "timeouts": [],
            "unverified": [],
            "skipped": {},
            "notes": [],
        }

    def write_source(self, content):
        (self.repo / "src" / "a.cpp").write_text(content, encoding="utf-8")

    def test_baseline_dirt_is_not_blamed_but_new_edit_is(self):
        self.write_source("int a; int dirt;\n")
        (self.repo / "untracked.txt").write_text("dirt\n", encoding="utf-8")
        code, stdout, _ = self.start()
        self.assertEqual(code, 0)
        self.assertEqual(stdout, "")
        code, stdout, _ = self.stop()
        self.assertEqual((code, stdout), (0, ""))
        self.assertEqual(self.calls(), [])
        self.portability_config({"output": self.error_output()})
        self.write_source("int a; int dirt; int edit;\n")
        code, stdout, _ = self.stop()
        self.assertEqual(code, 0)
        payload = json.loads(stdout)
        self.assertEqual(payload["decision"], "block")
        self.assertIn("new error", payload["reason"])
        self.assertTrue(any(call[0] == "portability-check.py" for call in self.calls()))

    def test_plain_file_write_after_baseline_is_blamed(self):
        self.start()
        self.portability_config({"output": self.error_output("write error")})
        self.write_source("int a; int changed;\n")
        code, stdout, _ = self.stop()
        self.assertEqual(code, 0)
        payload = json.loads(stdout)
        self.assertEqual(payload["decision"], "block")
        self.assertIn("write error", payload["reason"])

    def test_commit_made_in_session_is_checked(self):
        self.start()
        self.portability_config({"output": self.error_output("committed error")})
        self.write_source("int a; int committed;\n")
        self.git("add", "src/a.cpp")
        self.git("commit", "-q", "-m", "session commit")
        code, stdout, _ = self.stop()
        self.assertEqual(code, 0)
        payload = json.loads(stdout)
        self.assertEqual(payload["decision"], "block")
        self.assertIn("committed error", payload["reason"])

    def test_branch_switch_does_not_blame_old_branch_commits(self):
        (self.repo / "docs" / "a.mdx").write_text("# second\n", encoding="utf-8")
        self.git("add", "docs/a.mdx")
        self.git("commit", "-q", "-m", "second")
        self.git("branch", "other", "HEAD~1")
        self.start()
        self.git("switch", "-q", "other")
        self.portability_config({"output": self.error_output("switched error")})
        code, stdout, _ = self.stop()
        self.assertEqual((code, stdout), (0, ""))
        self.assertEqual(self.calls(), [])

    def test_pulled_commits_are_not_blamed_but_own_commits_are(self):
        self.portability_config({"exit": 1, "output": self.error_output()})
        self.start()
        self.write_source("int pulled;\n")
        self.git("commit", "-q", "-a", "-m", "upstream")
        self.git("update-ref", "refs/remotes/origin/main", "HEAD")
        self.assertEqual(self.stop()[1], "")
        self.assertEqual(self.calls(), [])
        self.write_source("int own;\n")
        (self.repo / "src" / "b.cpp").write_text("int b;\n", encoding="utf-8")
        self.git("add", "-A")
        self.git("commit", "-q", "-m", "own")
        self.assertEqual(json.loads(self.stop()[1])["decision"], "block")
        files = [call for call in self.calls() if "src/a.cpp" in json.dumps(call)]
        self.assertTrue(files)
        self.assertIn("src/b.cpp", json.dumps(files[0]))

    def test_findings_given_up_on_do_not_return_later(self):
        self.lint_config({"knowledge.py": {"exit": 1, "stdout": "docs/x.mdx:1: stale path\n"}})
        self.start()
        self.write_source("int one;\n")
        first = json.loads(self.stop()[1])
        self.assertEqual(first["decision"], "block")
        self.assertIn("systemMessage", json.loads(self.stop()[1]))
        self.prompt()
        self.write_source("int two;\n")
        self.assertEqual(self.stop()[1], "")

    def test_block_then_fix_then_clean(self):
        self.start()
        self.portability_config({"output": self.error_output("fixable")})
        self.write_source("int a; int broken;\n")
        code, stdout, _ = self.stop()
        self.assertEqual(json.loads(stdout)["decision"], "block")
        state = MODULE.load_state("s1")
        self.assertEqual(state["attempts"], 1)
        self.portability_config({"output": {
            "errors": [], "warnings": [], "timeouts": [], "unverified": [], "skipped": {},
            "notes": []}})
        code, stdout, _ = self.stop()
        self.assertEqual((code, stdout), (0, ""))
        state = MODULE.load_state("s1")
        self.assertEqual(state["attempts"], 0)
        self.assertIsNone(state["last_findings"])
        calls_after_fix = len(self.calls())
        code, stdout, _ = self.stop()
        self.assertEqual((code, stdout), (0, ""))
        self.assertEqual(len(self.calls()), calls_after_fix)

    def test_three_block_limit(self):
        self.start()
        self.portability_config({"output": self.error_output("always broken")})
        for version in range(3):
            self.write_source(f"int a; int broken{version};\n")
            code, stdout, _ = self.stop()
            self.assertEqual(code, 0)
            payload = json.loads(stdout)
            self.assertEqual(payload["decision"], "block", payload)
        self.write_source("int a; int broken final;\n")
        code, stdout, _ = self.stop()
        self.assertEqual(code, 0)
        payload = json.loads(stdout)
        self.assertNotIn("decision", payload)
        self.assertIn("systemMessage", payload)
        self.assertIn("always broken", payload["systemMessage"])
        self.assertEqual(MODULE.load_state("s1")["attempts"], 0)

    def test_identical_findings_stop_blocking(self):
        self.start()
        self.portability_config({"output": self.error_output("same broken")})
        self.write_source("int a; int broken;\n")
        code, first, _ = self.stop()
        self.assertEqual(json.loads(first)["decision"], "block")
        code, second, _ = self.stop()
        self.assertEqual(code, 0)
        payload = json.loads(second)
        self.assertNotIn("decision", payload)
        self.assertIn("systemMessage", payload)
        self.assertIn("same broken", payload["systemMessage"])
        code, third, _ = self.stop()
        self.assertEqual((code, third), (0, ""))

    def test_timeouts_and_invalid_json_do_not_block(self):
        self.start()
        MODULE.DEADLINE = 0.5
        self.portability_config({"sleep": 5, "output": self.error_output("late")})
        self.write_source("int a; int timeout;\n")
        began = time.monotonic()
        code, stdout, _ = self.stop()
        elapsed = time.monotonic() - began
        self.assertEqual((code, stdout), (0, ""))
        self.assertLess(elapsed, 3.0)
        MODULE.DEADLINE = 240.0
        self.portability_config({"raw": "not json"})
        self.write_source("int a; int invalid;\n")
        self.assertEqual(self.stop()[1], "")
        self.portability_config({"raw": "boom", "exit": 2})
        self.write_source("int a; int crash;\n")
        self.assertEqual(self.stop()[1], "")
        self.lint_config({"*": {"exit": 2, "stderr": "traceback\n"}})
        self.portability_config({"output": {"errors": [], "warnings": [], "timeouts": [],
                                            "unverified": [], "skipped": {}, "notes": []}})
        self.write_source("int a; int lintcrash;\n")
        self.assertEqual(self.stop()[1], "")

    def test_docs_only_change_does_not_run_compiler(self):
        self.start()
        (self.repo / "docs" / "a.mdx").write_text("# changed\n", encoding="utf-8")
        code, stdout, _ = self.stop()
        self.assertEqual((code, stdout), (0, ""))
        names = [call[0] for call in self.calls()]
        self.assertNotIn("portability-check.py", names)
        self.assertIn("knowledge.py", names)
        self.assertIn("comment-lint.py", names)
        self.assertIn("stack-lint.py", names)

    def test_corrupt_state_is_treated_as_missing(self):
        path = MODULE.state_file("s1")
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text("{not json", encoding="utf-8")
        self.portability_config({"output": self.error_output()})
        self.write_source("int a; int dirty;\n")
        code, stdout, _ = self.stop()
        self.assertEqual((code, stdout), (0, ""))
        state = MODULE.load_state("s1")
        self.assertIsNotNone(state)
        self.assertEqual(state["accepted"]["src/a.cpp"], MODULE.file_hash("src/a.cpp"))

    def test_exception_in_hook_exits_zero(self):
        stderr = io.StringIO()
        with mock.patch.object(sys, "stdin", io.StringIO(
                json.dumps({"session_id": "s1", "hook_event_name": "Stop"}))), \
                mock.patch.object(MODULE, "hook_event", side_effect=RuntimeError("boom")), \
                contextlib.redirect_stderr(stderr):
            code = MODULE.main(["hook"])
        self.assertEqual(code, 0)
        self.assertIn("boom", stderr.getvalue())

    def test_check_mode_exit_codes_and_not_checked(self):
        self.git("branch", "base")
        self.write_source("int a; int changed;\n")
        self.git("add", "src/a.cpp")
        self.git("commit", "-q", "-m", "change")
        self.portability_config({"output": self.error_output("check error")})
        stdout = io.StringIO()
        with contextlib.redirect_stdout(stdout):
            code = MODULE.check_command("base")
        self.assertEqual(code, 1)
        self.assertIn("check error", stdout.getvalue())
        self.assertIn("not checked:", stdout.getvalue())
        self.assertFalse(MODULE.state_directory().exists())
        self.portability_config({"output": {
            "errors": [], "warnings": [], "timeouts": [{"target": "windows", "file": "src/a.cpp"}],
            "unverified": [], "skipped": {}, "notes": []}})
        stdout = io.StringIO()
        with contextlib.redirect_stdout(stdout):
            code = MODULE.check_command("base")
        self.assertEqual(code, 0)
        self.assertIn("not checked:", stdout.getvalue())
        self.assertIn("timed out", stdout.getvalue())

    def test_check_mode_no_findings_reports_nothing_unchecked(self):
        self.git("branch", "base")
        self.write_source("int a; int changed;\n")
        self.git("add", "src/a.cpp")
        self.git("commit", "-q", "-m", "change")
        stdout = io.StringIO()
        with contextlib.redirect_stdout(stdout):
            code = MODULE.check_command("base")
        self.assertEqual(code, 0)
        self.assertIn("not checked: nothing", stdout.getvalue())


if __name__ == "__main__":
    unittest.main()
