#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

"""Tests of the OpenCode hooks bridge and plugin."""

from __future__ import annotations

import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import unittest

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
BRIDGE = HERE / "opencode-hook.py"
PLUGIN = ROOT / ".opencode" / "plugins" / "opencode-hooks.js"
DOCS = ROOT / "docs" / "developer" / "opencode-hooks.mdx"

HOOK_SCRIPT = '''#!/usr/bin/env python3
import json, os, sys
from pathlib import Path

data = json.load(sys.stdin)
log = os.environ.get("FAKE_HOOK_LOG")
if log:
    record = {"name": Path(sys.argv[0]).name, "event": data, "project": os.environ.get("CLAUDE_PROJECT_DIR"), "cwd": os.getcwd()}
    transcript = data.get("transcript_path")
    if isinstance(transcript, str) and Path(transcript).is_file():
        record["transcript"] = Path(transcript).read_text(encoding="utf-8")
    with open(log, "a", encoding="utf-8") as handle:
        handle.write(json.dumps(record) + "\\n")
mode = os.environ.get("FAKE_HOOK_MODE", "")
if mode == "exit2":
    print("REFUSED-EXIT2", file=sys.stderr)
    sys.exit(2)
if mode == "exit1":
    print("HOOK-FAILED", file=sys.stderr)
    sys.exit(1)
if mode == "phrase" and "phrase" in data.get("hook_event_name", ""):
    pass
if mode == "context":
    context = "CONTEXT-" + str(data.get("hook_event_name"))
    event = data.get("hook_event_name")
    if event == "Stop":
        print(json.dumps({"decision": "block", "reason": "STOP-BLOCK"}))
    else:
        print(json.dumps({"hookSpecificOutput": {"hookEventName": event, "additionalContext": context}}))
elif mode == "pretool-deny":
    print(json.dumps({"hookSpecificOutput": {"hookEventName": "PreToolUse", "permissionDecision": "deny", "permissionDecisionReason": "PRETOOL-DENY"}}))
elif mode == "pretool-update":
    updated = dict(data.get("tool_input") or {})
    updated["file_path"] = str(updated.get("file_path", "")) + ".moved"
    updated["limit"] = 5
    print(json.dumps({"hookSpecificOutput": {"hookEventName": "PreToolUse", "additionalContext": "MAP-CTX", "updatedInput": updated}}))
elif mode == "delegate-update":
    updated = dict(data.get("tool_input") or {})
    updated["task"] = str(updated.get("task", "")) + "\\n\\nAdded by hook"
    print(json.dumps({"hookSpecificOutput": {"hookEventName": "PreToolUse", "updatedInput": updated}}))
elif mode == "post-context":
    print(json.dumps({"hookSpecificOutput": {"hookEventName": "PostToolUse", "additionalContext": "POST-CTX"}}))
elif mode == "plain":
    print("PLAIN-CONTEXT")
elif mode == "stop-always":
    print(json.dumps({"decision": "block", "reason": "ALWAYS-BLOCK"}))
elif mode == "stop-once":
    if not data.get("stop_hook_active"):
        print(json.dumps({"decision": "block", "reason": "ONCE-BLOCK"}))
elif mode == "stop-check":
    if not data.get("stop_hook_active"):
        print(json.dumps({"decision": "block", "reason": "STOP-ONCE"}))
elif mode == "stop-exit2-once":
    if not data.get("stop_hook_active"):
        print("STOP-EXIT2", file=sys.stderr)
        sys.exit(2)
elif mode == "sleep":
    import time
    time.sleep(1.5)
elif mode == "invalid-json":
    print("not json")
'''


class Workspace:
    def __init__(self):
        self.root = Path(tempfile.mkdtemp(prefix="opencode-hook-test-"))
        (self.root / "tools").mkdir()
        (self.root / ".claude").mkdir()
        self.bridge = self.root / "tools" / "opencode-hook.py"
        shutil.copyfile(BRIDGE, self.bridge)
        self.hook = self.root / "tools" / "fake_hook.py"
        self.hook.write_text(HOOK_SCRIPT, encoding="utf-8")
        self.calls = self.root / "calls.jsonl"
        subprocess.run(["git", "init", "-q", str(self.root)], check=True)
        self.settings = self.root / ".claude" / "settings.json"

    def close(self):
        shutil.rmtree(self.root, ignore_errors=True)

    def command(self, script="fake_hook.py", extra=""):
        suffix = f" {extra}" if extra else ""
        return f'python3 -I "$CLAUDE_PROJECT_DIR/tools/{script}"{suffix}'

    def write_settings(self, hooks, path=None):
        target = path or self.settings
        target.write_text(json.dumps({"hooks": hooks}), encoding="utf-8")
        return target

    def run_bridge(self, payload, env_extra=None, settings_env=None):
        env = dict(os.environ)
        env["FAKE_HOOK_LOG"] = str(self.calls)
        env["FAKE_HOOK_MODE"] = ""
        if settings_env is not None:
            env["OPENCODE_HOOK_SETTINGS"] = str(settings_env)
        else:
            env.pop("OPENCODE_HOOK_SETTINGS", None)
        env.pop("OPENCODE_HOOK_TRACE", None)
        if env_extra:
            for key, value in env_extra.items():
                if value is None:
                    env.pop(key, None)
                else:
                    env[key] = value
        done = subprocess.run(
            [sys.executable, "-I", str(self.bridge)],
            input=json.dumps(payload),
            capture_output=True,
            text=True,
            env=env,
            cwd=str(self.root),
        )
        reply = json.loads(done.stdout) if done.stdout.strip() else {}
        return reply, done

    def hook_calls(self):
        if not self.calls.exists():
            return []
        return [json.loads(line) for line in self.calls.read_text(encoding="utf-8").splitlines()]

    def clear_calls(self):
        if self.calls.exists():
            self.calls.unlink()


class BridgeTests(unittest.TestCase):
    def setUp(self):
        self.workspace = Workspace()
        self.addCleanup(self.workspace.close)

    def test_pretooluse_maps_read_input_context_and_updated_input(self):
        self.workspace.write_settings({
            "PreToolUse": [{"matcher": "Read", "hooks": [{"type": "command", "command": self.workspace.command()}]}],
        })
        reply, done = self.workspace.run_bridge({
            "hook": "before",
            "sessionID": "s1",
            "tool": "read",
            "input": {"path": "/repo/src/video_core/a.cpp"},
        }, {"FAKE_HOOK_MODE": "pretool-update"})
        self.assertEqual(done.returncode, 0, done.stderr)
        self.assertEqual(reply["context"], "MAP-CTX")
        self.assertEqual(reply["input"], {"path": "/repo/src/video_core/a.cpp.moved", "limit": 5})
        calls = self.workspace.hook_calls()
        self.assertEqual(len(calls), 1)
        event = calls[0]["event"]
        self.assertEqual(event["hook_event_name"], "PreToolUse")
        self.assertEqual(event["tool_name"], "Read")
        self.assertEqual(event["tool_input"]["file_path"], "/repo/src/video_core/a.cpp")
        self.assertEqual(event["session_id"], "s1")
        self.assertEqual(calls[0]["project"], str(self.workspace.root))
        self.assertEqual(calls[0]["cwd"], str(self.workspace.root))

    def test_pretooluse_unmatched_tool_runs_nothing(self):
        self.workspace.write_settings({
            "PreToolUse": [{"matcher": "Bash", "hooks": [{"type": "command", "command": self.workspace.command()}]}],
        })
        reply, done = self.workspace.run_bridge({
            "hook": "before",
            "sessionID": "s1",
            "tool": "read",
            "input": {"path": "a.cpp"},
        })
        self.assertEqual(done.returncode, 0)
        self.assertEqual(reply, {})
        self.assertEqual(self.workspace.hook_calls(), [])

    def test_pretooluse_exit_two_and_json_deny_stop_later_hooks(self):
        self.workspace.write_settings({
            "PreToolUse": [{
                "matcher": "Bash",
                "hooks": [
                    {"type": "command", "command": self.workspace.command()},
                    {"type": "command", "command": self.workspace.command()},
                ],
            }],
        })
        reply, done = self.workspace.run_bridge({
            "hook": "before",
            "sessionID": "s1",
            "tool": "shell",
            "input": {"command": "rm -rf x"},
        }, {"FAKE_HOOK_MODE": "exit2"})
        self.assertEqual(done.returncode, 0)
        self.assertEqual(reply, {"deny": "REFUSED-EXIT2"})
        self.assertEqual(len(self.workspace.hook_calls()), 1)
        event = self.workspace.hook_calls()[0]["event"]
        self.assertEqual(event["tool_name"], "Bash")
        self.assertEqual(event["tool_input"]["command"], "rm -rf x")

        self.workspace.clear_calls()
        reply, done = self.workspace.run_bridge({
            "hook": "before",
            "sessionID": "s1",
            "tool": "shell",
            "input": {"command": "echo ok"},
        }, {"FAKE_HOOK_MODE": "pretool-deny"})
        self.assertEqual(done.returncode, 0)
        self.assertEqual(reply, {"deny": "PRETOOL-DENY"})
        self.assertEqual(len(self.workspace.hook_calls()), 1)

    def test_pretooluse_failures_let_the_call_through(self):
        self.workspace.write_settings({
            "PreToolUse": [{"matcher": "Bash", "hooks": [{"type": "command", "command": self.workspace.command()}]}],
        })
        for mode in ("exit1", "invalid-json"):
            reply, done = self.workspace.run_bridge({
                "hook": "before",
                "sessionID": "s1",
                "tool": "shell",
                "input": {"command": "echo ok"},
            }, {"FAKE_HOOK_MODE": mode})
            self.assertEqual(done.returncode, 0)
            self.assertEqual(reply, {})
        self.workspace.write_settings({
            "PreToolUse": [{"matcher": "Bash", "hooks": [{"type": "command", "command": "nonexistent-hook-command-xyz"}]}],
        })
        reply, done = self.workspace.run_bridge({
            "hook": "before",
            "sessionID": "s1",
            "tool": "shell",
            "input": {"command": "echo ok"},
        })
        self.assertEqual((done.returncode, reply), (0, {}))

    def test_pretooluse_timeout_lets_the_call_through_and_is_traced(self):
        self.workspace.write_settings({
            "PreToolUse": [{"matcher": "Bash", "hooks": [{"type": "command", "timeout": 0.2, "command": self.workspace.command()}]}],
        })
        reply, done = self.workspace.run_bridge({
            "hook": "before",
            "sessionID": "s1",
            "tool": "shell",
            "input": {"command": "echo ok"},
        }, {"FAKE_HOOK_MODE": "sleep", "OPENCODE_HOOK_TRACE": "1"})
        self.assertEqual((done.returncode, reply), (0, {}))
        trace = self.workspace.root / ".git" / "eglantine-opencode-hooks" / "trace.jsonl"
        self.assertTrue(trace.is_file())
        entries = [json.loads(line) for line in trace.read_text(encoding="utf-8").splitlines()]
        self.assertTrue(any(run["timed_out"] for entry in entries for run in entry.get("runs", [])))

    def test_t3_mcp_name_maps_to_canonical_tool_and_updated_input(self):
        self.workspace.write_settings({
            "PreToolUse": [{
                "matcher": "mcp__t3-code__delegate_task",
                "hooks": [{"type": "command", "command": self.workspace.command()}],
            }],
        })
        for raw_tool in (
            "mcp__t3-code-a778b1c38909dd63__delegate_task",
            "t3-code-a778b1c38909dd63_delegate_task",
            "delegate_task",
        ):
            self.workspace.clear_calls()
            reply, done = self.workspace.run_bridge({
                "hook": "before",
                "sessionID": "s1",
                "tool": raw_tool,
                "input": {"task": "Find the map", "description": "delegate"},
            }, {"FAKE_HOOK_MODE": "delegate-update"})
            self.assertEqual(done.returncode, 0)
            event = self.workspace.hook_calls()[0]["event"]
            self.assertEqual(event["tool_name"], "mcp__t3-code__delegate_task")
            self.assertEqual(event["tool_input"]["task"], "Find the map")
            self.assertEqual(reply["input"]["task"], "Find the map\n\nAdded by hook")
            self.assertEqual(reply["input"]["description"], "delegate")
        init, done = self.workspace.run_bridge({
            "hook": "init",
            "tools": ["mcp__t3-code-a778b1c38909dd63__delegate_task", "read"],
        })
        self.assertEqual(done.returncode, 0)
        self.assertTrue(init["tools"]["mcp__t3-code-a778b1c38909dd63__delegate_task"]["before"])
        self.assertFalse(init["tools"]["mcp__t3-code-a778b1c38909dd63__delegate_task"]["after"])
        self.assertFalse(init["tools"]["read"]["before"])

    def test_patch_maps_to_edit_and_runs_for_each_path(self):
        self.workspace.write_settings({
            "PostToolUse": [{"matcher": "Edit|Write", "hooks": [{"type": "command", "command": self.workspace.command()}]}],
        })
        patch = "*** Begin Patch\n*** Update File: src/a.cpp\n@@\n*** Add File: src/b.cpp\n+int x;\n*** Delete File: src/c.cpp\n*** End Patch\n"
        reply, done = self.workspace.run_bridge({
            "hook": "after",
            "sessionID": "s1",
            "tool": "patch",
            "input": {"patchText": patch},
            "status": "completed",
            "result": {"content": [{"type": "text", "text": "applied"}]},
        }, {"FAKE_HOOK_MODE": "post-context"})
        self.assertEqual(done.returncode, 0)
        self.assertEqual(reply["context"], "POST-CTX\n\nPOST-CTX\n\nPOST-CTX")
        calls = self.workspace.hook_calls()
        self.assertEqual([call["event"]["tool_name"] for call in calls], ["Edit", "Edit", "Edit"])
        self.assertEqual([call["event"]["tool_input"]["file_path"] for call in calls],
                         ["src/a.cpp", "src/b.cpp", "src/c.cpp"])
        self.assertEqual(calls[0]["event"]["tool_input"]["patchText"], patch)

    def test_session_start_and_prompt_context_and_deny(self):
        self.workspace.write_settings({
            "SessionStart": [
                {"hooks": [{"type": "command", "command": self.workspace.command()}]},
                {"matcher": "compact|resume|clear", "hooks": [{"type": "command", "command": self.workspace.command()}]},
            ],
            "UserPromptSubmit": [{"hooks": [{"type": "command", "command": self.workspace.command()}]}],
        })
        reply, done = self.workspace.run_bridge({
            "hook": "prompt",
            "sessionID": "s1",
            "prompt": "hello",
            "first": True,
        }, {"FAKE_HOOK_MODE": "context"})
        self.assertEqual(done.returncode, 0)
        self.assertEqual(reply["context"], "CONTEXT-SessionStart\n\nCONTEXT-UserPromptSubmit")
        calls = self.workspace.hook_calls()
        self.assertEqual([call["event"]["hook_event_name"] for call in calls], ["SessionStart", "UserPromptSubmit"])
        self.assertEqual(calls[0]["event"]["source"], "startup")
        self.assertEqual(calls[1]["event"]["prompt"], "hello")
        self.workspace.clear_calls()
        reply, done = self.workspace.run_bridge({
            "hook": "prompt",
            "sessionID": "s1",
            "prompt": "again",
            "first": False,
        }, {"FAKE_HOOK_MODE": "context"})
        self.assertEqual(done.returncode, 0)
        self.assertEqual(reply["context"], "CONTEXT-UserPromptSubmit")
        self.assertEqual([call["event"]["hook_event_name"] for call in self.workspace.hook_calls()],
                         ["UserPromptSubmit"])

        self.workspace.clear_calls()
        reply, done = self.workspace.run_bridge({
            "hook": "prompt",
            "sessionID": "s1",
            "prompt": "stop",
            "first": True,
        }, {"FAKE_HOOK_MODE": "exit2"})
        self.assertEqual(done.returncode, 0)
        self.assertEqual(reply, {"deny": "REFUSED-EXIT2"})

        self.workspace.write_settings({
            "UserPromptSubmit": [{"hooks": [{"type": "command", "command": self.workspace.command()}]}],
        })
        reply, done = self.workspace.run_bridge({
            "hook": "prompt",
            "sessionID": "s1",
            "prompt": "hello",
            "first": False,
        }, {"FAKE_HOOK_MODE": "plain"})
        self.assertEqual(reply, {"context": "PLAIN-CONTEXT"})

    def test_posttooluse_maps_input_and_returns_feedback(self):
        self.workspace.write_settings({
            "PostToolUse": [{"matcher": "Write", "hooks": [{"type": "command", "command": self.workspace.command()}]}],
        })
        reply, done = self.workspace.run_bridge({
            "hook": "after",
            "sessionID": "s1",
            "tool": "write",
            "input": {"path": "/repo/src/a.cpp", "content": "int x;"},
            "status": "completed",
            "result": {"content": [{"type": "text", "text": "wrote"}], "output": {"ok": True}},
        }, {"FAKE_HOOK_MODE": "post-context"})
        self.assertEqual(done.returncode, 0)
        self.assertEqual(reply, {"context": "POST-CTX"})
        call = self.workspace.hook_calls()[0]
        event = call["event"]
        self.assertEqual(event["tool_name"], "Write")
        self.assertEqual(event["tool_input"]["file_path"], "/repo/src/a.cpp")
        self.assertEqual(event["tool_input"]["content"], "int x;")
        self.assertEqual(event["tool_response"]["content"], [{"type": "text", "text": "wrote"}])
        self.assertEqual(event["tool_response"]["status"], "completed")
        reply, done = self.workspace.run_bridge({
            "hook": "after",
            "sessionID": "s1",
            "tool": "write",
            "input": {"path": "/repo/src/a.cpp", "content": "int x;"},
            "status": "completed",
            "result": {"content": []},
        }, {"FAKE_HOOK_MODE": "exit2"})
        self.assertEqual(reply, {"context": "REFUSED-EXIT2"})
        reply, done = self.workspace.run_bridge({
            "hook": "after",
            "sessionID": "s1",
            "tool": "write",
            "input": {"path": "/repo/src/a.cpp", "content": "int x;"},
            "status": "error",
            "error": {"message": "no"},
        }, {"FAKE_HOOK_MODE": "exit1"})
        self.assertEqual(reply, {})

    def test_idle_stop_block_continues_and_uses_stop_hook_active(self):
        self.workspace.write_settings({
            "Stop": [{"hooks": [{"type": "command", "timeout": 5, "command": self.workspace.command()}]}],
        })
        messages = [
            {"id": "u1", "type": "user", "time": {"created": 1_600_000_000_000}, "text": "go"},
            {"id": "a1", "type": "assistant", "time": {"created": 1_600_000_001_000, "completed": 1_600_000_001_500},
             "content": [
                 {"type": "reasoning", "text": "thinking"},
                 {"type": "tool", "id": "c1", "name": "shell",
                  "state": {"status": "completed", "input": {"command": "touch /tmp/x"}}},
             ]},
            {"id": "a2", "type": "assistant", "time": {"created": 1_600_000_002_000, "completed": 1_600_000_002_500},
             "content": [{"type": "text", "text": "Done."}]},
        ]
        payload = {"hook": "idle", "sessionID": "s1", "cwd": "/tmp/project", "messages": messages}
        reply, done = self.workspace.run_bridge(payload, {"FAKE_HOOK_MODE": "stop-check"})
        self.assertEqual(done.returncode, 0)
        self.assertEqual(reply, {"continue": "STOP-ONCE"})
        calls = self.workspace.hook_calls()
        self.assertEqual(len(calls), 1)
        event = calls[0]["event"]
        self.assertEqual(event["hook_event_name"], "Stop")
        self.assertFalse(event["stop_hook_active"])
        self.assertEqual(event["last_assistant_message"], "Done.")
        lines = calls[0]["transcript"].splitlines()
        self.assertEqual(len(lines), 3)
        entries = [json.loads(line) for line in lines]
        self.assertEqual([entry["type"] for entry in entries], ["user", "assistant", "assistant"])
        self.assertEqual(entries[0]["message"]["content"], "go")
        self.assertEqual(entries[1]["message"]["content"][0]["name"], "Bash")
        self.assertEqual(entries[1]["message"]["content"][0]["input"], {"command": "touch /tmp/x"})
        self.assertEqual(entries[2]["timestamp"].replace("+00:00", ""), "2020-09-13T12:26:42.500000")

        reply, done = self.workspace.run_bridge(payload, {"FAKE_HOOK_MODE": "stop-check"})
        self.assertEqual(done.returncode, 0)
        self.assertEqual(reply, {})
        calls = self.workspace.hook_calls()
        self.assertEqual(len(calls), 2)
        self.assertTrue(calls[1]["event"]["stop_hook_active"])
        directory = self.workspace.root / ".git" / "eglantine-opencode-hooks"
        self.assertEqual(list(directory.glob("transcript-*.jsonl")), [])

    def test_idle_stop_is_bounded_and_reset_by_a_new_prompt(self):
        self.workspace.write_settings({
            "Stop": [{"hooks": [{"type": "command", "timeout": 5, "command": self.workspace.command()}]}],
        })
        messages = [
            {"id": "u1", "type": "user", "time": {"created": 1000}, "text": "go"},
            {"id": "a1", "type": "assistant", "time": {"created": 2000, "completed": 2100},
             "content": [{"type": "text", "text": "Done."}]},
        ]
        payload = {"hook": "idle", "sessionID": "s2", "cwd": "/tmp/project", "messages": messages}
        replies = []
        for _ in range(4):
            reply, done = self.workspace.run_bridge(payload, {"FAKE_HOOK_MODE": "stop-always"})
            self.assertEqual(done.returncode, 0)
            replies.append(reply)
        self.assertEqual(replies, [
            {"continue": "ALWAYS-BLOCK"},
            {"continue": "ALWAYS-BLOCK"},
            {"continue": "ALWAYS-BLOCK"},
            {},
        ])
        calls = self.workspace.hook_calls()
        self.assertEqual([call["event"]["stop_hook_active"] for call in calls],
                         [False, True, True, True])
        self.workspace.clear_calls()
        reply, done = self.workspace.run_bridge({
            "hook": "prompt",
            "sessionID": "s2",
            "prompt": "again",
            "first": False,
        })
        self.assertEqual((done.returncode, reply), (0, {}))
        reply, done = self.workspace.run_bridge(payload, {"FAKE_HOOK_MODE": "stop-once"})
        self.assertEqual(reply, {"continue": "ONCE-BLOCK"})
        self.assertFalse(self.workspace.hook_calls()[-1]["event"]["stop_hook_active"])

    def test_every_stop_hook_runs_and_the_reasons_are_joined(self):
        self.workspace.write_settings({"Stop": [{"hooks": [
            {"type": "command", "command": "echo FIRST-REASON >&2; exit 2"},
            {"type": "command", "command": "exit 1"},
            {"type": "command", "command": "echo SECOND-REASON >&2; exit 2"},
        ]}]})
        reply, done = self.workspace.run_bridge({
            "hook": "idle", "sessionID": "joined",
            "messages": [{"type": "assistant", "content": [{"type": "text", "text": "done"}]}],
        })
        self.assertEqual(done.returncode, 0)
        self.assertEqual(reply, {"continue": "FIRST-REASON\n\nSECOND-REASON"})

    def test_stop_exit_two_blocks_and_failures_let_stop_through(self):
        self.workspace.write_settings({
            "Stop": [{"hooks": [{"type": "command", "command": self.workspace.command()}]}],
        })
        messages = [
            {"id": "u1", "type": "user", "time": {"created": 1000}, "text": "go"},
            {"id": "a1", "type": "assistant", "time": {"created": 2000, "completed": 2100},
             "content": [{"type": "text", "text": "Done."}]},
        ]
        payload = {"hook": "idle", "sessionID": "s3", "cwd": "/tmp/project", "messages": messages}
        reply, done = self.workspace.run_bridge(payload, {"FAKE_HOOK_MODE": "stop-exit2-once"})
        self.assertEqual(reply, {"continue": "STOP-EXIT2"})
        reply, done = self.workspace.run_bridge(payload, {"FAKE_HOOK_MODE": "exit1"})
        self.assertEqual(reply, {})
        reply, done = self.workspace.run_bridge(payload, {"FAKE_HOOK_MODE": "sleep"})
        self.assertEqual(reply, {})
        empty = dict(payload, messages=[])
        reply, done = self.workspace.run_bridge(empty)
        self.assertEqual(reply, {})
        self.assertEqual(self.workspace.run_bridge({"hook": "idle", "sessionID": "s4", "messages": []})[0], {})

    def test_init_routing_matches_matchers_and_reports_timeouts(self):
        self.workspace.write_settings({
            "PreToolUse": [
                {
                    "matcher": "Bash|Read|mcp__t3-code__delegate_task",
                    "hooks": [{"type": "command", "timeout": 12, "command": self.workspace.command()}],
                },
                {"matcher": "Write", "hooks": [{"type": "command", "timeout": 2, "command": self.workspace.command()}]},
            ],
            "PostToolUse": [
                {"matcher": "Edit|Write", "hooks": [{"type": "command", "timeout": 7, "command": self.workspace.command()}]},
                {
                    "matcher": "mcp__t3-code__delegate_task",
                    "hooks": [{"type": "command", "timeout": 5, "command": self.workspace.command()}],
                },
            ],
            "SessionStart": [
                {"hooks": [{"type": "command", "command": self.workspace.command()}]},
                {"matcher": "compact|resume|clear", "hooks": [{"type": "command", "command": self.workspace.command()}]},
            ],
            "UserPromptSubmit": [{"hooks": [{"type": "command", "command": self.workspace.command()}]}],
            "Stop": [{"hooks": [{"type": "command", "timeout": 300, "command": self.workspace.command()}]}],
        })
        reply, done = self.workspace.run_bridge({
            "hook": "init",
            "tools": [
                "read",
                "shell",
                "edit",
                "write",
                "grep",
                "subagent",
                "patch",
                "question",
                "mcp__t3-code-a778b1c38909dd63__delegate_task",
                "mcp__t3-code-a778b1c38909dd63__task_status",
            ],
        })
        self.assertEqual(done.returncode, 0)
        tools = reply["tools"]
        self.assertEqual(tools["read"], {"before": True, "after": False})
        self.assertEqual(tools["shell"], {"before": True, "after": False})
        self.assertEqual(tools["edit"], {"before": False, "after": True})
        self.assertEqual(tools["patch"], {"before": False, "after": True})
        self.assertEqual(tools["write"], {"before": True, "after": True})
        self.assertEqual(tools["grep"], {"before": False, "after": False})
        self.assertEqual(tools["subagent"], {"before": False, "after": False})
        self.assertEqual(tools["question"], {"before": False, "after": False})
        self.assertEqual(tools["mcp__t3-code-a778b1c38909dd63__delegate_task"],
                         {"before": True, "after": True})
        self.assertEqual(tools["mcp__t3-code-a778b1c38909dd63__task_status"],
                         {"before": False, "after": False})
        self.assertEqual(reply["events"], {"prompt": True, "stop": True})
        self.assertEqual(reply["timeouts"]["tool"], 31000)
        self.assertEqual(reply["timeouts"]["prompt"], 125000)
        self.assertEqual(reply["timeouts"]["stop"], 305000)
        self.assertEqual(self.workspace.hook_calls(), [])

        self.workspace.write_settings({
            "SessionStart": [
                {"matcher": "compact|resume|clear", "hooks": [{"type": "command", "command": self.workspace.command()}]},
            ],
        })
        reply, done = self.workspace.run_bridge({"hook": "init", "tools": ["read"]})
        self.assertEqual(reply["tools"]["read"], {"before": False, "after": False})
        self.assertEqual(reply["events"], {"prompt": False, "stop": False})

    def test_settings_override_missing_or_broken_settings_let_work_through(self):
        default_settings = self.workspace.write_settings({
            "PreToolUse": [{"matcher": "Read", "hooks": [{"type": "command", "command": self.workspace.command()}]}],
        })
        override = self.workspace.root / "override.json"
        override.write_text(json.dumps({"hooks": {
            "PreToolUse": [{"matcher": "Bash", "hooks": [{"type": "command", "command": self.workspace.command()}]}],
        }}), encoding="utf-8")
        payload = {"hook": "before", "sessionID": "s1", "tool": "read", "input": {"path": "x"}}
        reply, done = self.workspace.run_bridge(payload, {"FAKE_HOOK_MODE": "context"}, settings_env=override)
        self.assertEqual((done.returncode, reply), (0, {}))
        self.assertEqual(self.workspace.hook_calls(), [])
        reply, done = self.workspace.run_bridge({
            "hook": "before", "sessionID": "s1", "tool": "shell", "input": {"command": "echo hi"},
        }, {"FAKE_HOOK_MODE": "context"}, settings_env=override)
        self.assertEqual(reply, {"context": "CONTEXT-PreToolUse"})
        self.assertEqual(len(self.workspace.hook_calls()), 1)
        self.workspace.clear_calls()
        reply, done = self.workspace.run_bridge(payload, settings_env=self.workspace.root / "missing.json")
        self.assertEqual((done.returncode, reply), (0, {}))
        broken = self.workspace.root / "broken.json"
        broken.write_text("{not json", encoding="utf-8")
        reply, done = self.workspace.run_bridge(payload, settings_env=broken)
        self.assertEqual((done.returncode, reply), (0, {}))
        self.assertEqual(self.workspace.hook_calls(), [])
        self.assertTrue(default_settings.is_file())

    def test_trace_is_off_by_default_and_written_to_the_git_directory(self):
        self.workspace.write_settings({
            "PreToolUse": [{"matcher": "Read", "hooks": [{"type": "command", "command": self.workspace.command()}]}],
        })
        payload = {"hook": "before", "sessionID": "s1", "tool": "read", "input": {"path": "/repo/src/x.cpp"}}
        self.workspace.run_bridge(payload, {"FAKE_HOOK_MODE": "context"})
        trace = self.workspace.root / ".git" / "eglantine-opencode-hooks" / "trace.jsonl"
        self.assertFalse(trace.exists())
        reply, done = self.workspace.run_bridge(payload, {
            "FAKE_HOOK_MODE": "context",
            "OPENCODE_HOOK_TRACE": "1",
        })
        self.assertEqual(reply, {"context": "CONTEXT-PreToolUse"})
        self.assertTrue(trace.is_file())
        entries = [json.loads(line) for line in trace.read_text(encoding="utf-8").splitlines()]
        self.assertEqual(len(entries), 1)
        entry = entries[0]
        self.assertEqual(entry["event"], "PreToolUse")
        self.assertEqual(entry["canonical_tool"], "Read")
        self.assertEqual(entry["reply"]["context"], "CONTEXT-PreToolUse")
        self.assertEqual(entry["runs"][0]["exit"], 0)
        self.assertEqual(entry["runs"][0]["duration_ms"] >= 0, True)

    def test_cli_ignores_bad_stdin_and_arguments(self):
        for data in ("", "not json", "[]"):
            done = subprocess.run(
                [sys.executable, "-I", str(self.workspace.bridge)],
                input=data,
                capture_output=True,
                text=True,
            )
            self.assertEqual((done.returncode, done.stdout), (0, ""))
        done = subprocess.run(
            [sys.executable, "-I", str(self.workspace.bridge), "unexpected"],
            input=json.dumps({"hook": "init", "tools": []}),
            capture_output=True,
            text=True,
        )
        self.assertEqual((done.returncode, done.stdout), (0, ""))


FAKE_BRIDGE = '''#!/usr/bin/env python3
import json, os, sys

payload = json.load(sys.stdin)
log = os.environ.get("FAKE_BRIDGE_LOG")
if log:
    with open(log, "a", encoding="utf-8") as handle:
        handle.write(json.dumps(payload) + "\\n")
mode = os.environ.get("FAKE_BRIDGE_MODE", "")
if mode == "broken":
    sys.exit(1)
kind = payload.get("hook")


def emit(data):
    print(json.dumps(data))


if kind == "init":
    tools = payload.get("tools") or []
    routes = {}
    for name in tools:
        routes[name] = {
            "before": name in ("read", "shell", "mcp__t3-code-a778b1c38909dd63__delegate_task"),
            "after": name in ("write", "read"),
        }
    emit({"tools": routes, "events": {"prompt": True, "stop": True},
          "timeouts": {"init": 5000, "tool": 5000, "prompt": 5000, "stop": 5000}})
elif kind == "before":
    tool = payload.get("tool")
    if tool == "shell" and mode == "deny":
        emit({"deny": "DENIED-BY-BRIDGE"})
    elif tool == "read":
        emit({"context": "BEFORE-CTX", "input": {"path": "changed.txt"}})
    else:
        emit({})
elif kind == "after":
    emit({"context": "AFTER-CTX"})
elif kind == "prompt":
    if mode == "deny-prompt":
        emit({"deny": "PROMPT-DENIED"})
    else:
        emit({"context": "PROMPT-CTX"})
elif kind == "idle":
    if mode == "slow-idle":
        import time
        time.sleep(1)
    emit({"continue": "CONTINUE-CTX"})
'''


HARNESS = r'''
import { pathToFileURL } from "node:url"
const root = process.env.TEST_ROOT
const mod = await import(pathToFileURL(root + "/.opencode/plugins/opencode-hooks.js").href)
const hooks = {}
const synth = []
const events = []
let scenario = process.env.TEST_SCENARIO
const tools = JSON.parse(process.env.TEST_TOOLS || "[]")
const session = JSON.parse(process.env.TEST_SESSION || "{}")
const messages = JSON.parse(process.env.TEST_MESSAGES || "[]")
const ctx = {
  location: { directory: root },
  tool: {
    hook: async (name, cb) => { hooks["tool:" + name] = cb },
    list: async () => {
      events.push({ kind: "tool.list" })
      return tools
    },
  },
  session: {
    hook: async (name, cb) => { hooks["session:" + name] = cb },
    get: async (arg) => {
      events.push({ kind: "get", arg })
      return session
    },
    context: async (arg) => {
      events.push({ kind: "context", arg })
      return messages
    },
    synthetic: async (arg) => {
      synth.push(arg)
      events.push({ kind: "synthetic", arg })
    },
  },
}
await mod.default.setup(ctx)
const output = {}
if (scenario === "read") {
  const beforeEvent = { tool: "read", id: "call-1", sessionID: "s1", messageID: "m1", input: { path: "orig.txt" } }
  try {
    await hooks["tool:execute.before"](beforeEvent)
    output.beforeError = null
  } catch (error) {
    output.beforeError = String(error.message)
  }
  output.input = beforeEvent.input
  const afterEvent = {
    tool: "read", id: "call-1", sessionID: "s1", messageID: "m1", status: "completed",
    input: { path: "orig.txt" },
    result: { content: [{ type: "text", text: "file" }] },
  }
  await hooks["tool:execute.after"](afterEvent)
  output.content = afterEvent.result.content
} else if (scenario === "deny") {
  const event = { tool: "shell", id: "call-2", sessionID: "s1", messageID: "m1", input: { command: "rm x" } }
  try {
    await hooks["tool:execute.before"](event)
    output.threw = false
  } catch (error) {
    output.threw = true
    output.message = String(error.message)
  }
} else if (scenario === "unmatched") {
  const event = { tool: "grep", id: "call-3", sessionID: "s1", messageID: "m1", input: { pattern: "x" } }
  await hooks["tool:execute.before"](event)
  const after = {
    tool: "grep", id: "call-3", sessionID: "s1", messageID: "m1", status: "completed",
    input: { pattern: "x" }, result: { content: [{ type: "text", text: "hit" }] },
  }
  await hooks["tool:execute.after"](after)
  output.content = after.result.content
} else if (scenario === "prompt") {
  const first = { sessionID: "s1", prompt: { text: "hello" } }
  const second = { sessionID: "s1", prompt: { text: "again" } }
  await hooks["session:prompt"](first)
  await hooks["session:prompt"](second)
  output.texts = [first.prompt.text, second.prompt.text]
} else if (scenario === "prompt-deny") {
  const event = { sessionID: "s1", prompt: { text: "hello" } }
  try {
    await hooks["session:prompt"](event)
    output.threw = false
  } catch (error) {
    output.threw = true
    output.message = String(error.message)
  }
} else if (scenario === "idle") {
  await hooks["session:experimental.idle"]({ sessionID: "s1", background: [{ kind: "shell", status: "running" }] })
  output.afterBackground = synth.length
  const normal = { sessionID: "s1", background: [] }
  await hooks["session:experimental.idle"](normal)
  output.synth = synth.length
} else if (scenario === "idle-free") {
  let ticks = 0
  const timer = setInterval(() => { ticks += 1 }, 20)
  await hooks["session:experimental.idle"]({ sessionID: "s1", background: [] })
  clearInterval(timer)
  output.ticks = ticks
} else if (scenario === "idle-overtaken") {
  const waiting = hooks["session:experimental.idle"]({ sessionID: "s1", background: [] })
  await hooks["session:prompt"]({ sessionID: "s1", prompt: { text: "next" } })
  await waiting
  output.synth = synth.length
} else if (scenario === "after") {
  const completed = {
    tool: "write", id: "call-4", sessionID: "s1", messageID: "m1", status: "completed",
    input: { path: "a.txt", content: "x" }, result: { content: "ok" },
  }
  await hooks["tool:execute.after"](completed)
  output.completed = completed.result.content
  const failed = {
    tool: "write", id: "call-5", sessionID: "s1", messageID: "m1", status: "error",
    input: { path: "a.txt", content: "x" }, error: { message: "failed" },
  }
  await hooks["tool:execute.after"](failed)
  output.failed = failed.error.message
} else if (scenario === "broken") {
  const beforeEvent = { tool: "shell", id: "call-6", sessionID: "s1", messageID: "m1", input: { command: "rm x" } }
  await hooks["tool:execute.before"](beforeEvent)
  const promptEvent = { sessionID: "s1", prompt: { text: "hello" } }
  await hooks["session:prompt"](promptEvent)
  await hooks["session:experimental.idle"]({ sessionID: "s1", background: [] })
  output.promptText = promptEvent.prompt.text
  output.synth = synth.length
}
console.log(JSON.stringify({ hooks: Object.keys(hooks), synth, events, output }))
'''


@unittest.skipUnless(shutil.which("node"), "node is needed to load the OpenCode plugin")
class PluginTests(unittest.TestCase):
    def setUp(self):
        self.root = Path(tempfile.mkdtemp(prefix="opencode-plugin-test-"))
        self.addCleanup(shutil.rmtree, self.root, True)
        (self.root / "tools").mkdir()
        (self.root / ".opencode" / "plugins").mkdir(parents=True)
        self.plugin = self.root / ".opencode" / "plugins" / "opencode-hooks.js"
        if not PLUGIN.is_file():
            self.skipTest("local OpenCode plugin file is not installed")
        shutil.copyfile(PLUGIN, self.plugin)
        self.bridge = self.root / "tools" / "opencode-hook.py"
        self.bridge.write_text(FAKE_BRIDGE, encoding="utf-8")
        (self.root / "package.json").write_text('{"type":"module"}', encoding="utf-8")
        self.harness = self.root / "harness.mjs"
        self.harness.write_text(HARNESS, encoding="utf-8")
        self.log = self.root / "bridge.jsonl"
        self.tools = [
            {"id": "read"}, {"id": "write"}, {"id": "shell"}, {"id": "grep"},
            {"id": "mcp__t3-code-a778b1c38909dd63__delegate_task"},
        ]

    def run_plugin(self, scenario, mode="", tools=None, session=None, messages=None):
        env = dict(os.environ)
        env.update({
            "TEST_ROOT": str(self.root),
            "TEST_SCENARIO": scenario,
            "TEST_TOOLS": json.dumps(tools if tools is not None else self.tools),
            "TEST_SESSION": json.dumps(session if session is not None else {
                "id": "s1", "location": {"directory": str(self.root)},
            }),
            "TEST_MESSAGES": json.dumps(messages if messages is not None else [
                {"type": "user", "text": "go"},
                {"type": "assistant", "content": [{"type": "text", "text": "done"}]},
            ]),
            "FAKE_BRIDGE_LOG": str(self.log),
            "FAKE_BRIDGE_MODE": mode,
            "OPENCODE_HOOK_PYTHON": sys.executable,
        })
        done = subprocess.run(["node", str(self.harness)], capture_output=True, text=True, env=env)
        self.assertEqual(done.returncode, 0, done.stderr)
        return json.loads(done.stdout)

    def bridge_calls(self):
        if not self.log.exists():
            return []
        return [json.loads(line) for line in self.log.read_text(encoding="utf-8").splitlines()]

    def test_read_applies_input_and_appends_context_to_result(self):
        result = self.run_plugin("read")
        self.assertEqual(result["hooks"], [
            "tool:execute.before", "tool:execute.after",
            "session:prompt", "session:context", "session:experimental.idle",
        ])
        self.assertEqual(result["output"]["beforeError"], None)
        self.assertEqual(result["output"]["input"], {"path": "changed.txt"})
        self.assertEqual(result["output"]["content"], [
            {"type": "text", "text": "file"},
            {"type": "text", "text": "BEFORE-CTX\n\nAFTER-CTX"},
        ])
        calls = self.bridge_calls()
        self.assertEqual([call["hook"] for call in calls], ["init", "before", "after"])
        self.assertEqual(calls[0]["tools"], [tool["id"] for tool in self.tools])
        self.assertEqual(calls[1]["tool"], "read")
        self.assertEqual(calls[1]["input"], {"path": "orig.txt"})
        self.assertEqual(calls[2]["status"], "completed")
        self.assertEqual(calls[2]["result"], {"content": [{"type": "text", "text": "file"}]})

    def test_deny_refuses_with_reason(self):
        result = self.run_plugin("deny", mode="deny")
        self.assertEqual(result["output"], {"threw": True, "message": "DENIED-BY-BRIDGE"})
        self.assertEqual([call["hook"] for call in self.bridge_calls()], ["init", "before"])

    def test_tools_no_matcher_covers_spawn_nothing(self):
        result = self.run_plugin("unmatched")
        self.assertEqual(result["output"]["content"], [{"type": "text", "text": "hit"}])
        self.assertEqual([call["hook"] for call in self.bridge_calls()], ["init"])

    def test_prompt_context_once_per_session_and_deny(self):
        result = self.run_plugin("prompt")
        self.assertEqual(result["output"]["texts"], ["hello\n\nPROMPT-CTX", "again\n\nPROMPT-CTX"])
        calls = [call for call in self.bridge_calls() if call["hook"] == "prompt"]
        self.assertEqual(len(calls), 2)
        self.assertTrue(calls[0]["first"])
        self.assertFalse(calls[1]["first"])
        self.assertEqual(calls[0]["prompt"], "hello")
        denied = self.run_plugin("prompt-deny", mode="deny-prompt")
        self.assertEqual(denied["output"], {"threw": True, "message": "PROMPT-DENIED"})

    def test_idle_skips_background_and_subagent_and_continues(self):
        result = self.run_plugin("idle")
        self.assertEqual(result["output"], {
            "afterBackground": 0,
            "synth": 1,
        })
        self.assertEqual(result["synth"], [{
            "sessionID": "s1",
            "text": "CONTINUE-CTX",
            "description": "Project hooks",
        }])
        calls = [call for call in self.bridge_calls() if call["hook"] == "idle"]
        self.assertEqual(len(calls), 1)
        self.assertEqual(calls[0]["sessionID"], "s1")
        self.assertEqual(len(calls[0]["messages"]), 2)
        child = self.run_plugin("idle", session={
            "id": "s2", "parentID": "s1", "location": {"directory": str(self.root)},
        })
        self.assertEqual(child["output"], {"afterBackground": 0, "synth": 0})
        self.assertEqual(child["synth"], [])
        self.assertEqual(len([call for call in self.bridge_calls() if call["hook"] == "idle"]), 1)

    def test_a_slow_stop_hook_does_not_freeze_other_sessions(self):
        result = self.run_plugin("idle-free", mode="slow-idle")
        self.assertGreater(result["output"]["ticks"], 10)
        self.assertEqual(len(result["synth"]), 1)

    def test_a_new_prompt_cancels_a_late_continuation(self):
        result = self.run_plugin("idle-overtaken", mode="slow-idle")
        self.assertEqual(result["output"]["synth"], 0)

    def test_after_appends_context_to_results_and_errors(self):
        result = self.run_plugin("after")
        self.assertEqual(result["output"]["completed"], "ok\n\nAFTER-CTX")
        self.assertEqual(result["output"]["failed"], "failed\n\nAFTER-CTX")

    def test_bridge_failure_or_missing_bridge_lets_work_through(self):
        for mode in ("broken",):
            result = self.run_plugin("broken", mode=mode)
            self.assertEqual(result["output"], {"promptText": "hello", "synth": 0})
            self.assertIn("tool:execute.before", result["hooks"])
        self.bridge.unlink()
        result = self.run_plugin("broken")
        self.assertEqual(result["output"], {"promptText": "hello", "synth": 0})
        self.assertIn("session:experimental.idle", result["hooks"])

    def test_routing_refreshes_from_context_tool_keys(self):
        result = self.run_plugin("read", tools=[])
        self.assertEqual(result["output"]["beforeError"], None)
        calls = self.bridge_calls()
        self.assertEqual([call["hook"] for call in calls], ["init", "init", "before", "after"])
        self.assertEqual(calls[1]["tools"], ["read"])


class DocumentationTests(unittest.TestCase):
    def test_docs_page_holds_the_exact_plugin_source(self):
        self.assertTrue(DOCS.is_file())
        text = DOCS.read_text(encoding="utf-8")
        blocks = re.findall(r"```js\n(.*?)\n```", text, re.DOTALL)
        self.assertEqual(len(blocks), 1)
        if PLUGIN.is_file():
            self.assertEqual(blocks[0].rstrip("\n") + "\n", PLUGIN.read_text(encoding="utf-8"))


if __name__ == "__main__":
    unittest.main()
