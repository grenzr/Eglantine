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

SCRIPT = Path(__file__).resolve().parent / "todo-guard.py"

TODO_STUB = """import json
from pathlib import Path


def items_touching(root, paths):
    config = Path(root) / "touching.json"
    if not config.exists():
        return []
    data = json.loads(config.read_text(encoding="utf-8"))
    wanted = set(paths)
    result = []
    for item in data.get("items", []):
        if set(item.get("files", [])) & wanted:
            matched = sorted(set(item.get("files", [])) & wanted)
            entry = dict(item)
            entry.pop("files", None)
            entry["matched"] = matched if len(matched) > 1 else matched[0]
            result.append(entry)
    return result
"""


class TodoGuardTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        spec = importlib.util.spec_from_file_location("todo_guard", SCRIPT)
        cls.module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(cls.module)

    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.repo = Path(self.temporary.name) / "repo"
        self.repo.mkdir()
        self.old_root = self.module.ROOT
        self.module.ROOT = self.repo
        self.git("init", "-q", "-b", "main")
        self.git("config", "user.email", "test@example.com")
        self.git("config", "user.name", "Test")
        (self.repo / "tools").mkdir()
        (self.repo / "tools" / "todo.py").write_text(TODO_STUB, encoding="utf-8")
        (self.repo / "src" / "mod").mkdir(parents=True)
        (self.repo / "todo.txt").write_text(
            "(A) 2026-01-01 Fix overlap id:nvn-1 mod:src/mod\n", encoding="utf-8")
        (self.repo / "src" / "mod" / "todo.txt").write_text(
            "(A) 2026-01-01 Fix overlap id:nvn-1\n", encoding="utf-8")
        (self.repo / "src" / "mod" / "a.cpp").write_text("int a;\n", encoding="utf-8")
        (self.repo / ".gitignore").write_text("touching.json\n", encoding="utf-8")
        self.git("add", "-A")
        self.git("commit", "-q", "-m", "initial")

    def tearDown(self):
        self.module.ROOT = self.old_root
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
            code = self.module.hook_event(event)
        return code, stdout.getvalue(), stderr.getvalue()

    def prompt(self, session="s1"):
        return self.run_hook({
            "session_id": session,
            "hook_event_name": "UserPromptSubmit",
            "prompt": "go",
        })

    def stop(self, message, session="s1", active=False, transcript=None):
        event = {
            "session_id": session,
            "hook_event_name": "Stop",
            "last_assistant_message": message,
            "stop_hook_active": active,
        }
        if transcript is not None:
            event["transcript_path"] = str(transcript)
        return self.run_hook(event)

    def post(self, path, tool="Edit", session="s1"):
        return self.run_hook({
            "session_id": session,
            "hook_event_name": "PostToolUse",
            "tool_name": tool,
            "tool_input": {"file_path": str(self.repo / path)},
            "tool_response": {},
        })

    def touching(self, items):
        (self.repo / "touching.json").write_text(
            json.dumps({"items": items}), encoding="utf-8")

    def block(self, message, session="s1"):
        code, stdout, stderr = self.stop(message, session=session)
        self.assertEqual(code, 0, stderr)
        self.assertTrue(stdout.strip(), "expected a block, got no output")
        payload = json.loads(stdout)
        self.assertEqual(payload.get("decision"), "block", payload)
        return payload["reason"]

    def test_gap_detection_positive_cases(self):
        ids = {"nvn-1"}
        positives = [
            "The host-side barrier test is still missing.",
            "Rescale on AMD was not tested yet.",
            "The shader conversion path is not implemented.",
            "The pool cleanup is left for later.",
            "This needs a follow-up for the sparse image path.",
            "Follow-up needed for the timeline edge case.",
            "The DMA plane is still open.",
            "No tests exist for the indirect draw path.",
            "An expected field is missing from the status string.",
            "Only one sample is missing from the coverage grid.",
            "The new document has no entry for the format.",
            "The first run has not been checked on Windows yet.",
            "The hook is not documented yet.",
            "| Pass | Status |\n|---|---|\n| Depth copy | not done yet |",
        ]
        for text in positives:
            with self.subTest(text=text):
                self.assertTrue(self.module.detect_gaps(text, ids), text)

    def test_gap_detection_negative_cases(self):
        ids = {"nvn-1"}
        negatives = [
            "Should I add a test for this?",
            "```python\nif x is missing:\n    pass\n```",
            "> The barrier is not implemented yet.",
            "Nothing is missing now.",
            "The old ids are there, so there are no gaps.",
            "The fetch was missing, now added.",
            "Previously the cache was broken and now works.",
            "I still need your answer on whether to enable it.",
            "See nvn-1; that covers the missing part.",
            "The rest is recorded in todo.txt.",
            "The helper is still running and will report the untested cases.",
            "**Known gaps**",
            "All of it works in the game now.",
            "The boxes hold items.",
            "I haven't deleted the old copies, so I still need your yes or no.",
            "Ask testers for \"pass / fail / untested\" on every run.",
            "You haven't replayed the capture yet, so this build is only a suspect.",
            "Ordinary draws whose shader isn't ready yet are skipped for a frame.",
            "The running emulator doesn't have the fix yet.",
            "The audit gaps are listed in the report, including handlers no test calls.",
            "List of changes not yet undone.",
            "The rule is still being written by the helper.",
            "The generated files are missing an include.",
            "A pipeline whose shader isn't built yet is dropped.",
            "Once the helper finishes, the hook will be switched on.",
        ]
        for text in negatives:
            with self.subTest(text=text):
                self.assertEqual(self.module.detect_gaps(text, ids), [], text)

    def test_hook_blocks_on_gap_with_instructions(self):
        self.prompt()
        reason = self.block("The sparse image path is still missing.")
        self.assertIn("still missing", reason)
        self.assertIn("python3 -I tools/todo.py add --module <path> --priority <A|B|C>", reason)
        self.assertIn("done", reason)
        self.assertIn("edit", reason)
        self.assertIn("Do not invent", reason)
        self.assertIn("forbids editing files", reason)
        self.assertIn("Do not repeat your answer", reason)
        self.assertNotRegex(reason, r"(?i)answer again|complete final answer")
        for line in reason.splitlines():
            self.assertLessEqual(len(line), 240, line)

    def test_sentence_reminded_once_per_session(self):
        self.prompt()
        self.block("The DMA plane is still open.")
        code, stdout, _ = self.stop("the dma plane is still open!")
        self.assertEqual((code, stdout), (0, ""))
        self.prompt(session="s2")
        self.block("The DMA plane is still open.", session="s2")

    def test_gap_suppressed_when_todo_changed_since_snapshot(self):
        self.prompt()
        with open(self.repo / "todo.txt", "a", encoding="utf-8") as handle:
            handle.write("(B) 2026-01-01 Write barrier test id:mod-1 mod:src/mod\n")
        code, stdout, _ = self.stop("The timeline edge case is untested.")
        self.assertEqual((code, stdout), (0, ""))

    def test_item_edited_since_snapshot_suppresses_gap(self):
        self.prompt()
        (self.repo / "todo.txt").write_text(
            "(A) 2026-01-01 Fix overlap and add test id:nvn-1 mod:src/mod\n",
            encoding="utf-8")
        code, stdout, _ = self.stop("The sparse path is untested.")
        self.assertEqual((code, stdout), (0, ""))

    def test_entries_written_before_turn_count(self):
        self.prompt()
        code, stdout, _ = self.stop("All good.")
        self.assertEqual((code, stdout), (0, ""))
        with open(self.repo / "todo.txt", "a", encoding="utf-8") as handle:
            handle.write("(B) 2026-01-01 Check unaligned copy id:mod-2 mod:src/mod\n")
        self.prompt()
        code, stdout, _ = self.stop("The unaligned copy path is still open.")
        self.assertEqual((code, stdout), (0, ""))

    def test_finished_items_from_edited_files(self):
        self.prompt()
        self.post("src/mod/a.cpp")
        self.touching([{
            "id": "nvn-1",
            "text": "Fix overlap",
            "module": "src/mod",
            "files": ["src/mod/a.cpp"],
        }])
        reason = self.block("All good.")
        self.assertIn("nvn-1", reason)
        self.assertIn("python3 -I tools/todo.py done", reason)
        self.assertIn("leave it if", reason)
        code, stdout, _ = self.stop("All good.")
        self.assertEqual((code, stdout), (0, ""))

    def test_item_updated_this_turn_is_not_asked_about(self):
        self.prompt()
        self.post("src/mod/a.cpp")
        self.touching([{
            "id": "nvn-1",
            "text": "Fix overlap",
            "module": "src/mod",
            "files": ["src/mod/a.cpp"],
        }])
        (self.repo / "todo.txt").write_text(
            "(A) 2026-01-01 Fix overlap and verify id:nvn-1 mod:src/mod\n",
            encoding="utf-8")
        code, stdout, _ = self.stop("All good.")
        self.assertEqual((code, stdout), (0, ""))

    def test_commits_and_pushes_are_the_users_decision(self):
        for text in ("The fix is in your working folder, not committed yet.",
                     "The work is merged locally, but I haven't pushed it yet.",
                     "I wouldn't change any of the code yet."):
            self.assertEqual(self.module.detect_gaps(text), [], text)
        self.assertTrue(self.module.detect_gaps(
            "Nothing is committed yet, and the Windows path is untested."))

    def test_label_that_names_a_gap_keeps_its_text(self):
        found = self.module.detect_gaps(
            "**Not measured yet:** how much recording slows down a real game.\n"
            "Left out: the route for older Macs.\n"
            "I skipped the Intel case for now.\n"
            "Not tested yet:\n")
        self.assertEqual(len(found), 3, found)
        self.assertIn("how much recording", found[0])

    def test_reminder_caps_entries_and_cuts_lines(self):
        self.prompt()
        self.post("src/mod/a.cpp")
        self.touching([{
            "id": f"mod-{index}",
            "text": "x" * 400,
            "module": "src/mod",
            "files": ["src/mod/a.cpp"],
        } for index in range(20)])
        reason = self.block("The sparse path is still missing.")
        lines = reason.splitlines()
        bullets = [line for line in lines if line.startswith("- ")]
        self.assertLessEqual(len(bullets), 12)
        for line in lines:
            self.assertLessEqual(len(line), 240, line)
        self.assertIn("still missing", reason)
        self.assertIn("mod-0", reason)

    def test_combined_gap_and_finished_reminder(self):
        self.prompt()
        self.post("src/mod/a.cpp")
        self.touching([{
            "id": "nvn-1",
            "text": "Fix overlap",
            "module": "src/mod",
            "files": ["src/mod/a.cpp"],
        }])
        reason = self.block("The sparse path is still missing.")
        self.assertIn("still missing", reason)
        self.assertIn("nvn-1", reason)

    def test_committed_files_since_snapshot(self):
        self.prompt()
        (self.repo / "src" / "mod" / "b.cpp").write_text("int b;\n", encoding="utf-8")
        self.git("add", "src/mod/b.cpp")
        self.git("commit", "-q", "-m", "session commit")
        self.touching([{
            "id": "nvn-1",
            "text": "Fix overlap",
            "module": "src/mod",
            "files": ["src/mod/b.cpp"],
        }])
        reason = self.block("All good.")
        self.assertIn("nvn-1", reason)

    def test_stop_hook_active_exits_and_updates_snapshot(self):
        self.prompt()
        code, stdout, _ = self.stop("The sparse path is still missing.", active=True)
        self.assertEqual((code, stdout), (0, ""))
        state = self.module.load_state("s1")
        snapshot = state["snapshot"]
        current = self.module.snapshot_items(self.repo)
        self.assertEqual(snapshot["items"], current)
        reason = self.block("The timeline case is untested.")
        self.assertIn("timeline", reason)
        code, stdout, _ = self.stop("Another path is missing.", active=True)
        self.assertEqual((code, stdout), (0, ""))

    def test_malformed_input_and_internal_errors_exit_zero(self):
        stderr = io.StringIO()
        with mock.patch.object(sys, "stdin", io.StringIO("{not json")), \
                contextlib.redirect_stderr(stderr):
            code = self.module.main(["hook"])
        self.assertEqual(code, 0)
        self.assertEqual(stderr.getvalue(), "")
        with mock.patch.object(sys, "stdin", io.StringIO("[]")), \
                contextlib.redirect_stderr(stderr):
            self.assertEqual(self.module.main(["hook"]), 0)
        stdout = io.StringIO()
        stderr = io.StringIO()
        with mock.patch.object(
                sys, "stdin",
                io.StringIO(json.dumps({"session_id": "s1", "hook_event_name": "Stop"}))), \
                mock.patch.object(self.module, "hook_event", side_effect=RuntimeError("boom")), \
                contextlib.redirect_stdout(stdout), contextlib.redirect_stderr(stderr):
            code = self.module.main(["hook"])
        self.assertEqual(code, 0)
        self.assertEqual(stdout.getvalue(), "")
        self.assertIn("boom", stderr.getvalue())
        code, stdout, _ = self.run_hook({
            "session_id": "s1",
            "hook_event_name": "SomethingElse",
        })
        self.assertEqual((code, stdout), (0, ""))

    def test_state_location_corrupt_and_pruning(self):
        self.prompt()
        state_file = self.module.state_file("s1")
        self.assertIn("eglantine-todo-guard", str(state_file))
        state_file.write_text("{not json", encoding="utf-8")
        code, stdout, _ = self.stop("The sparse path is still missing.")
        self.assertEqual(code, 0)
        self.assertEqual(json.loads(stdout)["decision"], "block")
        state_file = self.module.state_file("s1")
        self.assertTrue(json.loads(state_file.read_text(encoding="utf-8")))
        old = state_file.parent / "old.json"
        old.write_text("{}", encoding="utf-8")
        stale = time.time() - 20 * 24 * 60 * 60
        os.utime(old, (stale, stale))
        self.prompt(session="s1")
        self.assertFalse(old.exists())

    def test_absent_todo_module_degrades_silently(self):
        (self.repo / "tools" / "todo.py").unlink()
        self.prompt()
        self.post("src/mod/a.cpp")
        code, stdout, _ = self.stop("All good.")
        self.assertEqual((code, stdout), (0, ""))
        reason = self.block("The sparse path is still missing.")
        self.assertIn("still missing", reason)

    def test_text_cli_file_and_stdin(self):
        source = self.repo / "answer.txt"
        source.write_text(
            "The sparse path is still missing.\nAll good.\n"
            "See nvn-1 for the missing part.\n", encoding="utf-8")
        stdout = io.StringIO()
        with contextlib.redirect_stdout(stdout):
            code = self.module.main(["text", str(source)])
        self.assertEqual(code, 0)
        output = stdout.getvalue()
        self.assertIn("The sparse path is still missing.", output)
        self.assertNotIn("All good", output)
        self.assertNotIn("See nvn-1", output)
        stdout = io.StringIO()
        with mock.patch.object(sys, "stdin", io.StringIO("The timeline case is untested.\n")), \
                contextlib.redirect_stdout(stdout):
            code = self.module.main(["text", "-"])
        self.assertEqual(code, 0)
        self.assertIn("timeline case is untested", stdout.getvalue())

    def test_staged_cli_prints_non_blocking_notice(self):
        (self.repo / "src" / "mod" / "a.cpp").write_text("int a; int staged;\n",
                                                         encoding="utf-8")
        self.git("add", "src/mod/a.cpp")
        self.touching([{
            "id": "nvn-1",
            "text": "Fix overlap",
            "module": "src/mod",
            "files": ["src/mod/a.cpp"],
        }])
        stdout = io.StringIO()
        with contextlib.redirect_stdout(stdout):
            code = self.module.main(["staged"])
        self.assertEqual(code, 0)
        output = stdout.getvalue()
        self.assertIn("not blocking", output)
        self.assertIn("nvn-1", output)
        self.assertIn("Fix overlap", output)
        self.touching([])
        stdout = io.StringIO()
        with contextlib.redirect_stdout(stdout):
            code = self.module.main(["staged"])
        self.assertEqual((code, stdout.getvalue()), (0, ""))

    def test_staged_cli_never_fails_when_todo_tool_breaks(self):
        (self.repo / "tools" / "todo.py").write_text(
            "def items_touching(root, paths):\n    raise RuntimeError('broken')\n",
            encoding="utf-8")
        (self.repo / "src" / "mod" / "a.cpp").write_text("int a; int staged;\n",
                                                         encoding="utf-8")
        self.git("add", "src/mod/a.cpp")
        stdout = io.StringIO()
        with contextlib.redirect_stdout(stdout):
            code = self.module.main(["staged"])
        self.assertEqual(code, 0)


if __name__ == "__main__":
    unittest.main()
