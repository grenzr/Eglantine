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
for item in config.get("write", []):
    target = root / item["path"]
    target.parent.mkdir(parents=True, exist_ok=True)
    target.write_text(item["content"], encoding="utf-8")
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

    def post(self, tool, tool_input=None, tool_response=None, session="s1", **extra):
        event = {
            "session_id": session,
            "hook_event_name": "PostToolUse",
            "tool_name": tool,
            "tool_input": tool_input if tool_input is not None else {},
            "tool_response": tool_response,
        }
        event.update(extra)
        return self.run_hook(event)

    def delegate(self, task_id, session="s1", response=None, shape="dict"):
        if response is None:
            response = self.shape(task_id, shape)
        return self.post("mcp__t3-code__delegate_task", {}, response, session=session)

    def shape(self, task_id, shape):
        payload = {"taskId": task_id, "workState": "working", "status": "working"}
        if shape == "dict":
            return payload
        if shape == "string":
            return json.dumps(payload)
        if shape == "list":
            return [{"type": "text", "text": json.dumps(payload)}]
        return payload

    def finish_shape(self, task_id, shape):
        payload = {"taskId": task_id, "workState": "result_available", "status": "completed"}
        if shape == "dict":
            return payload
        if shape == "string":
            return json.dumps(payload)
        if shape == "list":
            return [{"type": "text", "text": json.dumps(payload)}]
        return payload

    def portability_config(self, config):
        (self.repo / "portability.json").write_text(json.dumps(config), encoding="utf-8")

    def lint_config(self, config):
        (self.repo / "lint.json").write_text(json.dumps(config), encoding="utf-8")

    def calls(self):
        log = self.repo / "calls.log"
        if not log.exists():
            return []
        return [json.loads(line) for line in log.read_text(encoding="utf-8").splitlines() if line]

    def error_output(self, message="new error", file="src/a.cpp"):
        return {
            "errors": [{"target": "host", "file": file, "line": 1, "message": message}],
            "warnings": [],
            "timeouts": [],
            "unverified": [],
            "skipped": {},
            "notes": [],
        }

    def write_source(self, content):
        (self.repo / "src" / "a.cpp").write_text(content, encoding="utf-8")

    def test_tool_response_shapes_track_and_clear_child(self):
        for index, shape in enumerate(("dict", "string", "list")):
            session = f"shape-{shape}"
            self.start(session)
            self.delegate(f"task-{shape}", session=session, shape=shape)
            records = MODULE.load_records(session)
            self.assertIn(f"task-{shape}", records["children"])
            self.post(
                "mcp__t3-code__task_status",
                {"taskId": f"task-{shape}"},
                self.finish_shape(f"task-{shape}", shape),
                session=session,
            )
            records = MODULE.load_records(session)
            self.assertNotIn(f"task-{shape}", records["children"])
        self.start("unknown")
        self.post("mcp__t3-code__delegate_task", {}, {"nothing": "here"}, session="unknown")
        self.post("mcp__t3-code__delegate_task", {}, "not json", session="unknown")
        self.post(
            "mcp__t3-code__delegate_task", {},
            [{"type": "image", "text": '{"taskId":"hidden"}'}], session="unknown")
        self.assertEqual(MODULE.load_records("unknown")["children"], {})
        self.delegate("task-cancel", session="unknown")
        self.post("mcp__t3-code__task_cancel", {"taskId": "task-cancel"}, {}, session="unknown")
        self.assertEqual(MODULE.load_records("unknown")["children"], {})

    def test_child_status_working_keeps_child(self):
        self.start()
        self.delegate("t1")
        self.post(
            "mcp__t3-code__task_status",
            {"taskId": "t1"},
            {"taskId": "t1", "workState": "working", "status": "running"},
        )
        self.assertIn("t1", MODULE.load_records("s1")["children"])
        self.post(
            "mcp__t3-code__task_status",
            {"taskId": "t1"},
            {"taskId": "t1", "workState": "waiting_for_children"},
        )
        self.assertIn("t1", MODULE.load_records("s1")["children"])

    def test_running_child_file_deferred_then_blocks_when_finished(self):
        self.start()
        self.delegate("t1")
        self.portability_config({"output": self.error_output("child error")})
        self.write_source("int a; int child;\n")
        code, stdout, _ = self.stop()
        self.assertEqual(code, 0)
        payload = json.loads(stdout)
        self.assertNotIn("decision", payload)
        self.assertIn("deferred", payload["systemMessage"])
        state = MODULE.load_state("s1")
        self.assertNotIn("src/a.cpp", state["accepted"])
        self.assertNotIn("child error", " ".join(state["known"]))
        code, stdout, _ = self.stop()
        self.assertEqual((code, stdout), (0, ""))
        self.post(
            "mcp__t3-code__task_status",
            {"taskId": "t1"},
            {"taskId": "t1", "workState": "result_available", "status": "completed"},
        )
        code, stdout, _ = self.stop()
        payload = json.loads(stdout)
        self.assertEqual(payload["decision"], "block")
        self.assertIn("child error", payload["reason"])

    def test_completion_message_clears_only_that_child(self):
        self.start()
        tail = "delegated-task:command%3Amcp%3Aabc%3Adelegate-task%3A"
        for name in ("one", "two"):
            self.delegate(f"node:{tail}{name}")
        event = {"session_id": "s1", "hook_event_name": "UserPromptSubmit"}
        self.run_hook({**event, "prompt": f"look at thread:{tail}one please"})
        self.assertEqual(len(MODULE.load_records("s1")["children"]), 2)
        self.run_hook({
            **event,
            "prompt": f'Delegated task "C: guard" [completed] in child thread thread:{tail}one (x):\nDone',
        })
        self.assertEqual(list(MODULE.load_records("s1")["children"]), [f"node:{tail}two"])

    def test_own_file_broken_while_child_runs_blocks(self):
        self.start()
        self.delegate("t1")
        self.post(
            "Edit",
            {"file_path": str(self.repo / "src" / "a.cpp")},
            {"ok": True},
        )
        self.portability_config({"output": self.error_output("own error")})
        self.write_source("int a; int own;\n")
        code, stdout, _ = self.stop()
        payload = json.loads(stdout)
        self.assertEqual(payload["decision"], "block")
        self.assertIn("own error", payload["reason"])

    def test_edit_write_notebook_record_own_files(self):
        for tool, key in (("Edit", "file_path"), ("Write", "path"),
                          ("NotebookEdit", "notebook_path")):
            session = f"edit-{tool}"
            self.start(session)
            self.post(tool, {key: str(self.repo / "src" / "a.cpp")}, {"ok": True},
                      session=session)
            self.assertIn("src/a.cpp", MODULE.load_records(session)["edited"])

    def test_drift_without_file_deferred_while_child_runs(self):
        self.start()
        self.delegate("t1")
        self.lint_config({"knowledge.py": {"exit": 1, "stdout": "something without a path\n"}})
        self.write_source("int a; int drift;\n")
        code, stdout, _ = self.stop()
        self.assertEqual(code, 0)
        payload = json.loads(stdout)
        self.assertNotIn("decision", payload)
        self.assertIn("deferred", payload["systemMessage"])
        self.post(
            "mcp__t3-code__task_cancel", {"taskId": "t1"}, {}, session="s1")
        code, stdout, _ = self.stop()
        payload = json.loads(stdout)
        self.assertEqual(payload["decision"], "block")
        self.assertIn("something without a path", payload["reason"])

    def test_file_changing_during_check_is_deferred(self):
        self.start()
        self.write_source("int a; int before;\n")
        self.portability_config({
            "sleep": 0.15,
            "write": [{"path": "src/a.cpp", "content": "int a; int during;\n"}],
            "output": self.error_output("during error"),
        })
        code, stdout, _ = self.stop()
        self.assertEqual(code, 0)
        payload = json.loads(stdout)
        self.assertNotIn("decision", payload)
        self.assertIn("deferred", payload["systemMessage"])
        self.assertNotIn("src/a.cpp", MODULE.load_state("s1")["accepted"])
        self.portability_config({"output": self.error_output("during error")})
        code, stdout, _ = self.stop()
        payload = json.loads(stdout)
        self.assertEqual(payload["decision"], "block")
        self.assertIn("during error", payload["reason"])

    def test_corrupt_records_file_is_ignored(self):
        self.start()
        path = MODULE.records_file("s1")
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text("{not json", encoding="utf-8")
        self.assertEqual(MODULE.load_records("s1"), {"children": {}, "edited": {}})
        self.portability_config({"output": self.error_output("record error")})
        self.write_source("int a; int broken;\n")
        code, stdout, _ = self.stop()
        payload = json.loads(stdout)
        self.assertEqual(payload["decision"], "block")
        self.assertIn("record error", payload["reason"])

    def test_expired_child_does_not_defer(self):
        self.start()
        self.delegate("t1")
        path = MODULE.records_file("s1")
        path.write_text(json.dumps({
            "children": {"t1": time.time() - 4 * 60 * 60},
            "edited": {},
        }), encoding="utf-8")
        self.portability_config({"output": self.error_output("expired error")})
        self.write_source("int a; int expired;\n")
        code, stdout, _ = self.stop()
        payload = json.loads(stdout)
        self.assertEqual(payload["decision"], "block")
        self.assertIn("expired error", payload["reason"])

    def test_old_state_without_last_deferred_loads(self):
        self.start()
        path = MODULE.state_file("s1")
        data = json.loads(path.read_text(encoding="utf-8"))
        data.pop("last_deferred", None)
        path.write_text(json.dumps(data), encoding="utf-8")
        state = MODULE.load_state("s1")
        self.assertIsNone(state["last_deferred"])

    def test_errors_visible_with_many_notes(self):
        findings = {
            "errors": ["error one", "error two", "error three"],
            "warnings": [],
            "drift": [],
            "unchecked": [f"unchecked {index}" for index in range(100)],
            "could_not_check": [f"missing {index}" for index in range(100)],
        }
        reason = MODULE.build_reason(findings)
        lines = reason.splitlines()
        self.assertLessEqual(len(lines), MODULE.MAX_REASON_LINES)
        for text in ("error one", "error two", "error three"):
            self.assertIn(text, reason)
        note_lines = [line for line in lines if "checked" in line or "not-checked" in line]
        self.assertLessEqual(len(note_lines), MODULE.MAX_NOTES_LINES)
        self.assertGreater(len(note_lines), 0)
        self.assertEqual(lines[-len(MODULE.INSTRUCTIONS):], MODULE.INSTRUCTIONS)
        self.assertLess(reason.index("error three"), reason.index("Not checked:"))

    def test_long_line_is_truncated(self):
        findings = {
            "errors": ["e" * 5000],
            "warnings": ["w" * 5000],
            "drift": ["d" * 5000],
            "unchecked": ["u" * 5000],
            "could_not_check": [],
        }
        reason = MODULE.build_reason(findings)
        self.assertTrue(all(len(line) <= MODULE.MAX_LINE_CHARS for line in reason.splitlines()))
        summary = MODULE.summary_message(findings, 1)
        self.assertTrue(all(len(line) <= MODULE.MAX_LINE_CHARS for line in summary.splitlines()))

    def test_findings_cut_errors_last_with_counts(self):
        findings = {
            "errors": [f"error {index}" for index in range(20)],
            "warnings": [f"warning {index}" for index in range(30)],
            "drift": [f"drift {index}" for index in range(30)],
            "unchecked": ["note"],
            "could_not_check": [],
        }
        reason = MODULE.build_reason(findings)
        lines = reason.splitlines()
        self.assertLessEqual(len(lines), MODULE.MAX_REASON_LINES)
        for index in range(20):
            self.assertIn(f"error {index}", reason)
        marker = [line for line in lines if "more lines omitted" in line]
        self.assertEqual(len(marker), 1)
        self.assertIn("0 errors", marker[0])
        self.assertIn("16 warnings", marker[0])
        self.assertIn("30 drift", marker[0])

    def test_summary_message_same_order_and_counts(self):
        findings = {
            "errors": ["err"],
            "warnings": ["warn"],
            "drift": ["drift " + "x" * 5000],
            "unchecked": [],
            "could_not_check": [],
        }
        text = MODULE.summary_message(findings, 2)
        lines = text.splitlines()
        self.assertIn("err", text)
        self.assertIn("warn", text)
        self.assertLess(lines.index("err"), lines.index("warn"))
        self.assertTrue(all(len(line) <= MODULE.MAX_LINE_CHARS for line in lines))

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
