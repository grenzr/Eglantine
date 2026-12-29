#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

"""Bridge from OpenCode plugin events to the Claude Code hooks in settings."""

from __future__ import annotations

from concurrent.futures import ThreadPoolExecutor
import datetime
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parent.parent
SETTINGS_ENV = "OPENCODE_HOOK_SETTINGS"
TRACE_ENV = "OPENCODE_HOOK_TRACE"
STATE_DIRECTORY = "eglantine-opencode-hooks"
DEFAULT_TIMEOUT = 60.0
MAX_STOP_BLOCKS = 3
TRACE_MAX_STRING = 12000
TRACE_MAX_DEPTH = 8
TRACE_MAX_ITEMS = 60
STATE_MAX_AGE = 14 * 24 * 60 * 60

TOOL_ALIASES = {
    "read": "Read",
    "write": "Write",
    "edit": "Edit",
    "patch": "Edit",
    "apply_patch": "Edit",
    "shell": "Bash",
    "bash": "Bash",
    "grep": "Grep",
    "glob": "Glob",
    "subagent": "Task",
    "task": "Task",
    "agent": "Agent",
    "notebookedit": "NotebookEdit",
    "webfetch": "WebFetch",
    "websearch": "WebSearch",
    "opencode_worktree_create": "EnterWorktree",
    "mcp__opencode__worktree_create": "EnterWorktree",
}
T3_TOOL_NAMES = {
    "delegate_task",
    "task_status",
    "task_cancel",
    "task_cancel",
    "t3_thread_launch",
    "create_threads",
    "t3_thread_send",
    "t3_thread_read",
    "t3_thread_organize",
    "t3_thread_interrupt",
    "t3_thread_handoff",
    "t3_thread_list",
    "t3_environment_links",
    "t3_environment_link",
    "t3_background_wait",
    "request_secret",
    "t3_mcp_server_update",
    "t3_theme_set",
    "t3_feedback",
    "pull_request_create",
    "link_pull_request",
    "link_pull_requests",
    "link_issue",
    "watch_pull_request",
    "unwatch_pull_request",
}
PATCH_PATH = re.compile(r"^\*\*\* (?:Add File|Update File|Delete File|Move to):\s*(.+?)\s*$", re.MULTILINE)
T3_PREFIX = re.compile(r"^t3[-_]code(?:[-_][A-Za-z0-9]+)?(?:_|__)(.+)$")
T3_SERVER_PREFIX = ("t3-code", "t3_code")
FILE_PATH_KEYS = ("path", "filePath", "file_path")
EDIT_OLD_KEYS = ("oldString", "old_string")
EDIT_NEW_KEYS = ("newString", "new_string")
EDIT_ALL_KEYS = ("replaceAll", "replace_all")


def trace_enabled():
    value = os.environ.get(TRACE_ENV)
    if not value:
        return False
    return value.strip().lower() not in ("0", "false", "no", "off")


def git_directory():
    dot = ROOT / ".git"
    if dot.is_dir():
        return dot
    try:
        done = subprocess.run(
            ["git", "-C", str(ROOT), "rev-parse", "--absolute-git-dir"],
            capture_output=True,
            text=True,
            timeout=5,
        )
    except (OSError, subprocess.SubprocessError):
        return None
    if done.returncode == 0 and done.stdout.strip():
        return Path(done.stdout.strip())
    return None


def state_directory():
    directory = git_directory()
    if directory is None:
        return None
    return directory / STATE_DIRECTORY


def trim_value(value, depth=0):
    if depth > TRACE_MAX_DEPTH:
        return "..."
    if isinstance(value, str):
        if len(value) > TRACE_MAX_STRING:
            rest = len(value) - TRACE_MAX_STRING
            return value[:TRACE_MAX_STRING] + f"... [{rest} more chars]"
        return value
    if isinstance(value, list):
        trimmed = [trim_value(item, depth + 1) for item in value[:TRACE_MAX_ITEMS]]
        if len(value) > TRACE_MAX_ITEMS:
            trimmed.append(f"... [{len(value) - TRACE_MAX_ITEMS} more items]")
        return trimmed
    if isinstance(value, dict):
        items = list(value.items())
        trimmed = {str(key): trim_value(item, depth + 1) for key, item in items[:TRACE_MAX_ITEMS]}
        if len(items) > TRACE_MAX_ITEMS:
            trimmed["..."] = f"{len(items) - TRACE_MAX_ITEMS} more keys"
        return trimmed
    if isinstance(value, (int, float, bool)) or value is None:
        return value
    return str(value)


def write_trace(entry):
    if not trace_enabled():
        return
    directory = state_directory()
    if directory is None:
        return
    record = {"time": datetime.datetime.now(datetime.timezone.utc).isoformat(), **entry}
    try:
        directory.mkdir(parents=True, exist_ok=True)
        with (directory / "trace.jsonl").open("a", encoding="utf-8") as handle:
            handle.write(json.dumps(trim_value(record), ensure_ascii=False) + "\n")
    except OSError:
        pass


def load_settings():
    configured = os.environ.get(SETTINGS_ENV)
    path = Path(configured) if configured else ROOT / ".claude" / "settings.json"
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return None
    if not isinstance(data, dict):
        return None
    hooks = data.get("hooks")
    if not isinstance(hooks, dict):
        return {"hooks": {}}
    return data


def matcher_matches(matcher, value):
    if matcher is None:
        return True
    if isinstance(matcher, list):
        return any(matcher_matches(item, value) for item in matcher)
    if not isinstance(matcher, str):
        return False
    text = matcher.strip()
    if not text or text == "*":
        return True
    try:
        return re.fullmatch(text, value) is not None
    except re.error:
        return text == value


def iter_groups(settings, event_name):
    if not isinstance(settings, dict):
        return
    hooks = settings.get("hooks")
    if not isinstance(hooks, dict):
        return
    groups = hooks.get(event_name)
    if not isinstance(groups, list):
        return
    for group in groups:
        if isinstance(group, dict):
            yield group


def iter_command_hooks(settings, event_name, target=None):
    for group in iter_groups(settings, event_name):
        if target is not None and not matcher_matches(group.get("matcher"), target):
            continue
        entries = group.get("hooks")
        if not isinstance(entries, list):
            continue
        for hook in entries:
            if not isinstance(hook, dict):
                continue
            if hook.get("type", "command") != "command":
                continue
            command = hook.get("command")
            if isinstance(command, str) and command.strip():
                yield hook


def hook_timeout(hook):
    value = hook.get("timeout")
    if isinstance(value, (int, float)) and not isinstance(value, bool) and value > 0:
        return float(value)
    return DEFAULT_TIMEOUT


def canonical_tool_name(raw):
    if not isinstance(raw, str) or not raw:
        return raw if isinstance(raw, str) else ""
    name = raw
    if name.startswith("mcp__"):
        rest = name[len("mcp__"):]
        if "__" in rest:
            server, tool = rest.split("__", 1)
            if server in T3_SERVER_PREFIX or server.startswith(T3_SERVER_PREFIX):
                return "mcp__t3-code__" + tool
        return name
    lowered = name.lower()
    if lowered in TOOL_ALIASES:
        return TOOL_ALIASES[lowered]
    if name in T3_TOOL_NAMES:
        return "mcp__t3-code__" + name
    if name.startswith("mcp__t3-code-") and "__" in name:
        server, tool = name[len("mcp__"):].split("__", 1)
        if server.startswith(T3_SERVER_PREFIX):
            return "mcp__t3-code__" + tool
    for tool in sorted(T3_TOOL_NAMES, key=len, reverse=True):
        for separator in ("__", "_"):
            suffix = separator + tool
            if name.endswith(suffix):
                prefix = name[: -len(suffix)]
                if prefix.startswith(T3_SERVER_PREFIX) or prefix.startswith("mcp"):
                    return "mcp__t3-code__" + tool
    match = T3_PREFIX.match(name)
    if match and match.group(1) in T3_TOOL_NAMES:
        return "mcp__t3-code__" + match.group(1)
    return name


def patch_paths(text):
    if not isinstance(text, str):
        return []
    paths = []
    for match in PATCH_PATH.finditer(text):
        value = match.group(1).strip()
        if value and value not in paths:
            paths.append(value)
    return paths


def raw_tool_kind(raw):
    return str(raw or "").lower()


def first_value(mapping, keys):
    for key in keys:
        value = mapping.get(key)
        if isinstance(value, str) and value:
            return value
    return None


def claude_tool_input(raw, raw_input):
    tool = raw_tool_kind(raw)
    source = raw_input if isinstance(raw_input, dict) else {}
    result = dict(source)
    if tool in ("read", "write", "edit", "patch", "apply_patch") or canonical_tool_name(raw) in (
        "Read",
        "Write",
        "Edit",
        "NotebookEdit",
    ):
        path = first_value(source, FILE_PATH_KEYS)
        if path is not None:
            result["file_path"] = path
        if tool in ("edit", "apply_patch"):
            old = first_value(source, EDIT_OLD_KEYS)
            new = first_value(source, EDIT_NEW_KEYS)
            replace = source.get("replaceAll", source.get("replace_all"))
            if old is not None:
                result["old_string"] = old
            if new is not None:
                result["new_string"] = new
            if isinstance(replace, bool):
                result["replace_all"] = replace
        if tool == "patch":
            paths = patch_paths(source.get("patchText"))
            if paths:
                result["file_path"] = paths[0]
    return result


def opencode_tool_input(raw, claude_input, original_input):
    tool = raw_tool_kind(raw)
    original = original_input if isinstance(original_input, dict) else {}
    updated = claude_input if isinstance(claude_input, dict) else {}
    if tool in ("read", "write", "edit", "patch", "apply_patch"):
        path_keys = [key for key in FILE_PATH_KEYS if key in original]
        path_key = path_keys[0] if path_keys else "path"
        result = {}
        consumed = {"file_path", "filePath", "old_string", "new_string", "replace_all"}
        for key, value in updated.items():
            if key == "file_path":
                continue
            if key == "path" and "file_path" in updated:
                result[path_key] = updated["file_path"]
                continue
            if key in ("old_string", "new_string", "replace_all"):
                continue
            result[key] = value
        if not path_key in result and path_key in original:
            result[path_key] = updated.get("file_path", updated.get(path_key, original.get(path_key)))
        if tool in ("edit", "apply_patch"):
            if "old_string" in updated:
                result["oldString"] = updated["old_string"]
            if "new_string" in updated:
                result["newString"] = updated["new_string"]
            if "replace_all" in updated:
                result["replaceAll"] = updated["replace_all"]
        if tool == "patch":
            for key in consumed:
                result.pop(key, None)
            for key in original:
                if key not in result and key in updated:
                    result[key] = updated[key]
        return result
    return dict(updated)


def input_variants(raw, raw_input):
    tool = raw_tool_kind(raw)
    base = claude_tool_input(raw, raw_input)
    if tool == "patch":
        paths = patch_paths((raw_input or {}).get("patchText"))
        if paths:
            variants = []
            for path in paths:
                item = dict(base)
                item["file_path"] = path
                variants.append(item)
            return variants
    return [base]


def route_description(payload):
    settings = load_settings()
    tools = payload.get("tools")
    names = [name for name in tools if isinstance(name, str)] if isinstance(tools, list) else []
    routes = {}
    for raw in names:
        canonical = canonical_tool_name(raw)
        routes[raw] = {
            "before": any(True for _ in iter_command_hooks(settings, "PreToolUse", canonical)),
            "after": any(True for _ in iter_command_hooks(settings, "PostToolUse", canonical)),
        }
    events = {
        "prompt": (
            any(True for _ in iter_command_hooks(settings, "SessionStart", "startup"))
            or any(True for _ in iter_command_hooks(settings, "UserPromptSubmit"))
        ),
        "stop": any(True for _ in iter_command_hooks(settings, "Stop")),
    }
    best = {name: 0.0 for name in ("tool", "prompt", "stop")}
    for hook in iter_command_hooks(settings, "PreToolUse"):
        best["tool"] += hook_timeout(hook)
    for hook in iter_command_hooks(settings, "PostToolUse"):
        best["tool"] += hook_timeout(hook)
    for hook in iter_command_hooks(settings, "SessionStart", "startup"):
        best["prompt"] += hook_timeout(hook)
    for hook in iter_command_hooks(settings, "UserPromptSubmit"):
        best["prompt"] += hook_timeout(hook)
    for hook in iter_command_hooks(settings, "Stop"):
        best["stop"] += hook_timeout(hook)
    timeouts = {
        name: int(((value if value > 0 else DEFAULT_TIMEOUT) + 5.0) * 1000)
        for name, value in best.items()
    }
    timeouts["init"] = 15000
    return {"tools": routes, "events": events, "timeouts": timeouts}


def as_text(value):
    if isinstance(value, bytes):
        return value.decode("utf-8", "replace")
    return value or ""


def run_hook(hook, payload, event_name):
    command = hook["command"]
    timeout = hook_timeout(hook)
    env = dict(os.environ)
    env["CLAUDE_PROJECT_DIR"] = str(ROOT)
    started = time.monotonic()
    try:
        done = subprocess.run(
            command,
            shell=True,
            cwd=str(ROOT),
            env=env,
            input=json.dumps(payload, ensure_ascii=False),
            capture_output=True,
            text=True,
            timeout=timeout,
        )
        result = {
            "command": command,
            "exit": done.returncode,
            "stdout": done.stdout or "",
            "stderr": done.stderr or "",
            "timed_out": False,
        }
    except subprocess.TimeoutExpired as error:
        result = {
            "command": command,
            "exit": None,
            "stdout": as_text(error.stdout),
            "stderr": as_text(error.stderr),
            "timed_out": True,
        }
    except OSError as error:
        result = {
            "command": command,
            "exit": None,
            "stdout": "",
            "stderr": str(error),
            "timed_out": False,
            "error": str(error),
        }
    result["duration_ms"] = int((time.monotonic() - started) * 1000)
    result["event"] = event_name
    return result


def run_summary(run):
    return {
        "command": run.get("command"),
        "exit": run.get("exit"),
        "timed_out": run.get("timed_out"),
        "duration_ms": run.get("duration_ms"),
        "stdout": run.get("stdout", ""),
        "stderr": run.get("stderr", ""),
    }


def parse_json_output(stdout):
    text = (stdout or "").strip()
    if not text:
        return None
    try:
        data = json.loads(text)
    except ValueError:
        return None
    return data if isinstance(data, dict) else None


def hook_specific(data):
    if not isinstance(data, dict):
        return {}
    specific = data.get("hookSpecificOutput")
    return specific if isinstance(specific, dict) else {}


def clean_reason(value, fallback):
    text = value.strip() if isinstance(value, str) else ""
    return text or fallback


def interpret_pretooluse(run, tool_name):
    if run.get("timed_out") or run.get("error"):
        return {"failed": True}
    code = run.get("exit")
    if code == 2:
        return {"deny": clean_reason(run.get("stderr"), f"Hook refused {tool_name}")}
    if code != 0:
        return {"failed": True}
    data = parse_json_output(run.get("stdout"))
    if data is None:
        return {}
    specific = hook_specific(data)
    decision = specific.get("permissionDecision")
    reason = specific.get("permissionDecisionReason")
    if not isinstance(reason, str):
        reason = data.get("reason")
    if decision == "deny" or data.get("decision") in ("block", "deny"):
        return {"deny": clean_reason(reason, f"Hook refused {tool_name}")}
    outcome = {}
    context = specific.get("additionalContext")
    if not isinstance(context, str):
        context = data.get("additionalContext")
    if isinstance(context, str) and context:
        outcome["context"] = context
    updated = specific.get("updatedInput")
    if not isinstance(updated, dict):
        updated = data.get("updatedInput")
    if isinstance(updated, dict):
        outcome["updatedInput"] = updated
    return outcome


def handle_before(payload):
    raw_tool = payload.get("tool") if isinstance(payload.get("tool"), str) else ""
    raw_input = payload.get("input") if isinstance(payload.get("input"), dict) else {}
    canonical = canonical_tool_name(raw_tool)
    settings = load_settings()
    hooks = list(iter_command_hooks(settings, "PreToolUse", canonical))
    runs = []
    contexts = []
    deny = None
    updated_final = None
    if hooks:
        variants = input_variants(raw_tool, raw_input)
        patch_text_updated = None
        tool = raw_tool_kind(raw_tool)
        for variant in variants:
            current = dict(variant)
            for hook in hooks:
                hook_payload = {
                    "session_id": payload.get("sessionID") or "",
                    "cwd": str(ROOT),
                    "hook_event_name": "PreToolUse",
                    "tool_name": canonical,
                    "tool_input": current,
                }
                run = run_hook(hook, hook_payload, "PreToolUse")
                runs.append(run)
                outcome = interpret_pretooluse(run, canonical)
                if outcome.get("deny"):
                    deny = outcome["deny"]
                    break
                if outcome.get("context"):
                    contexts.append(outcome["context"])
                if outcome.get("updatedInput"):
                    updated = outcome["updatedInput"]
                    current = updated
                    if tool == "patch":
                        if isinstance(updated.get("patchText"), str):
                            patch_text_updated = updated["patchText"]
                    else:
                        updated_final = updated
            if deny is not None:
                break
        if deny is None:
            if tool == "patch" and patch_text_updated is not None:
                updated_final = {**raw_input, "patchText": patch_text_updated}
            elif tool != "patch" and updated_final is not None:
                updated_final = opencode_tool_input(raw_tool, updated_final, raw_input)
    reply = {}
    if deny is not None:
        reply["deny"] = deny
    else:
        if contexts:
            reply["context"] = "\n\n".join(contexts)
        if updated_final is not None and updated_final != raw_input:
            reply["input"] = updated_final
    write_trace({
        "event": "PreToolUse",
        "session_id": payload.get("sessionID") or "",
        "tool": raw_tool,
        "canonical_tool": canonical,
        "runs": [run_summary(run) for run in runs],
        "reply": reply,
    })
    return reply


def tool_response(payload):
    result = payload.get("result")
    status = payload.get("status")
    error = payload.get("error")
    response = {}
    if isinstance(result, dict):
        for key in ("content", "output", "metadata"):
            if key in result:
                response[key] = result[key]
    if isinstance(status, str):
        response["status"] = status
    if isinstance(error, dict):
        message = error.get("message")
        response["error"] = message if isinstance(message, str) else error
    elif error is not None:
        response["error"] = error
    if not response:
        return result if result is not None else ""
    return response


def interpret_posttooluse(run, tool_name):
    if run.get("timed_out") or run.get("error"):
        return {"failed": True}
    code = run.get("exit")
    if code == 2:
        return {"context": clean_reason(run.get("stderr"), f"Hook reported a problem after {tool_name}")}
    if code != 0:
        return {"failed": True}
    data = parse_json_output(run.get("stdout"))
    if data is None:
        return {}
    specific = hook_specific(data)
    outcome = {}
    context = specific.get("additionalContext")
    if not isinstance(context, str):
        context = data.get("additionalContext")
    if isinstance(context, str) and context:
        outcome["context"] = context
    if data.get("decision") in ("block", "deny"):
        reason = data.get("reason")
        if not isinstance(reason, str):
            reason = specific.get("reason")
        outcome["context"] = clean_reason(reason, outcome.get("context") or f"Hook reported a problem after {tool_name}")
    return outcome


def handle_after(payload):
    raw_tool = payload.get("tool") if isinstance(payload.get("tool"), str) else ""
    raw_input = payload.get("input") if isinstance(payload.get("input"), dict) else {}
    canonical = canonical_tool_name(raw_tool)
    settings = load_settings()
    hooks = list(iter_command_hooks(settings, "PostToolUse", canonical))
    runs = []
    contexts = []
    if hooks:
        response = tool_response(payload)
        for variant in input_variants(raw_tool, raw_input):
            for hook in hooks:
                hook_payload = {
                    "session_id": payload.get("sessionID") or "",
                    "cwd": str(ROOT),
                    "hook_event_name": "PostToolUse",
                    "tool_name": canonical,
                    "tool_input": variant,
                    "tool_response": response,
                }
                run = run_hook(hook, hook_payload, "PostToolUse")
                runs.append(run)
                outcome = interpret_posttooluse(run, canonical)
                if outcome.get("context"):
                    contexts.append(outcome["context"])
    reply = {"context": "\n\n".join(contexts)} if contexts else {}
    write_trace({
        "event": "PostToolUse",
        "session_id": payload.get("sessionID") or "",
        "tool": raw_tool,
        "canonical_tool": canonical,
        "runs": [run_summary(run) for run in runs],
        "reply": reply,
    })
    return reply


def stop_file(session_id):
    directory = state_directory()
    if directory is None or not session_id:
        return None
    digest = hashlib.sha256(str(session_id).encode("utf-8")).hexdigest()[:32]
    return directory / "stop" / (digest + ".json")


def stop_blocks(session_id):
    path = stop_file(session_id)
    if path is None:
        return 0
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return 0
    value = data.get("blocks") if isinstance(data, dict) else None
    if isinstance(value, int) and not isinstance(value, bool) and value >= 0:
        return value
    return 0


def save_stop_blocks(session_id, blocks):
    path = stop_file(session_id)
    if path is None:
        return False
    try:
        path.parent.mkdir(parents=True, exist_ok=True)
        descriptor, temporary = tempfile.mkstemp(prefix=".stop-", suffix=".tmp", dir=str(path.parent))
        try:
            with os.fdopen(descriptor, "w", encoding="utf-8") as handle:
                json.dump({"session": session_id, "blocks": blocks, "updated": time.time()}, handle)
            os.replace(temporary, path)
        except BaseException:
            try:
                os.unlink(temporary)
            except OSError:
                pass
            raise
        return True
    except OSError:
        return False


def reset_stop_blocks(session_id):
    path = stop_file(session_id)
    if path is None:
        return
    try:
        path.unlink()
    except OSError:
        pass


def content_text(content):
    if isinstance(content, str):
        return content
    if isinstance(content, list):
        pieces = []
        for part in content:
            if isinstance(part, dict) and part.get("type") == "text" and isinstance(part.get("text"), str):
                pieces.append(part["text"])
        return "\n".join(pieces)
    return ""


def iso_time(value, now_ms):
    number = now_ms
    if isinstance(value, (int, float)) and not isinstance(value, bool):
        number = float(value)
    return datetime.datetime.fromtimestamp(number / 1000.0, datetime.timezone.utc).isoformat()


def build_transcript(messages, cwd):
    now_ms = time.time() * 1000.0
    entries = []
    answer = ""
    where = {"cwd": cwd} if isinstance(cwd, str) and cwd else {}
    for message in messages if isinstance(messages, list) else []:
        if not isinstance(message, dict):
            continue
        kind = message.get("type") or message.get("role")
        timing = message.get("time") if isinstance(message.get("time"), dict) else {}
        created = timing.get("created")
        if kind in ("user", "synthetic"):
            text = message.get("text") if isinstance(message.get("text"), str) else content_text(message.get("content"))
            if not text:
                continue
            entries.append({
                "type": "user",
                "timestamp": iso_time(created, now_ms),
                "message": {"role": "user", "content": text},
                **where,
            })
        elif kind == "assistant":
            blocks = []
            texts = []
            has_tool = False
            content = message.get("content")
            if isinstance(content, list):
                for part in content:
                    if not isinstance(part, dict):
                        continue
                    part_type = part.get("type")
                    if part_type == "text" and isinstance(part.get("text"), str):
                        blocks.append({"type": "text", "text": part["text"]})
                        texts.append(part["text"])
                    elif part_type in ("tool", "tool_use"):
                        state = part.get("state") if isinstance(part.get("state"), dict) else {}
                        given = state.get("input") if isinstance(state.get("input"), dict) else part.get("input")
                        given = given if isinstance(given, dict) else {}
                        raw_name = part.get("name") if isinstance(part.get("name"), str) else part.get("tool")
                        raw_name = raw_name if isinstance(raw_name, str) else ""
                        blocks.append({
                            "type": "tool_use",
                            "id": str(part.get("id") or ""),
                            "name": canonical_tool_name(raw_name),
                            "input": claude_tool_input(raw_name, given),
                        })
                        has_tool = True
            if not blocks:
                continue
            if texts:
                answer = "\n".join(texts)
            when = timing.get("completed") or timing.get("created") or created
            entries.append({
                "type": "assistant",
                "timestamp": iso_time(when, now_ms),
                "message": {
                    "role": "assistant",
                    "stop_reason": "tool_use" if has_tool else "end_turn",
                    "content": blocks,
                },
                **where,
            })
    return entries, answer


def temporary_transcript(entries):
    directory = state_directory()
    try:
        if directory is None:
            raise OSError("no git directory")
        directory.mkdir(parents=True, exist_ok=True)
        handle, name = tempfile.mkstemp(prefix="transcript-", suffix=".jsonl", dir=directory)
    except OSError:
        handle, name = tempfile.mkstemp(prefix="transcript-", suffix=".jsonl")
    with os.fdopen(handle, "w", encoding="utf-8") as output:
        for entry in entries:
            output.write(json.dumps(entry, ensure_ascii=False) + "\n")
    return Path(name)


def interpret_stop(run):
    if run.get("timed_out") or run.get("error"):
        return {"failed": True}
    code = run.get("exit")
    if code == 2:
        return {"block": clean_reason(run.get("stderr"), "The stop hook asked the session to continue")}
    if code != 0:
        return {"failed": True}
    data = parse_json_output(run.get("stdout"))
    if data is None:
        return {}
    specific = hook_specific(data)
    if data.get("decision") == "block" or specific.get("decision") == "block":
        reason = data.get("reason")
        if not isinstance(reason, str):
            reason = specific.get("reason")
        return {"block": clean_reason(reason, "The stop hook asked the session to continue")}
    return {}


def handle_prompt(payload):
    session_id = payload.get("sessionID") or ""
    first = bool(payload.get("first"))
    prompt_text = payload.get("prompt") if isinstance(payload.get("prompt"), str) else ""
    settings = load_settings()
    runs = []
    contexts = []
    deny = None
    reset_stop_blocks(session_id)
    if first:
        for hook in iter_command_hooks(settings, "SessionStart", "startup"):
            hook_payload = {
                "session_id": session_id,
                "cwd": str(ROOT),
                "hook_event_name": "SessionStart",
                "source": "startup",
            }
            run = run_hook(hook, hook_payload, "SessionStart")
            runs.append(run)
            if run.get("timed_out") or run.get("error") or run.get("exit") not in (0, 2):
                continue
            if run.get("exit") == 2:
                continue
            data = parse_json_output(run.get("stdout"))
            if data is not None:
                specific = hook_specific(data)
                context = specific.get("additionalContext")
                if not isinstance(context, str):
                    context = data.get("additionalContext")
                if isinstance(context, str) and context:
                    contexts.append(context)
            else:
                plain = (run.get("stdout") or "").strip()
                if plain:
                    contexts.append(plain)
    for hook in iter_command_hooks(settings, "UserPromptSubmit"):
        hook_payload = {
            "session_id": session_id,
            "cwd": str(ROOT),
            "hook_event_name": "UserPromptSubmit",
            "prompt": prompt_text,
        }
        run = run_hook(hook, hook_payload, "UserPromptSubmit")
        runs.append(run)
        if run.get("timed_out") or run.get("error") or run.get("exit") not in (0, 2):
            if run.get("exit") == 2:
                deny = clean_reason(run.get("stderr"), "The prompt was refused by a hook")
                break
            continue
        if run.get("exit") == 2:
            deny = clean_reason(run.get("stderr"), "The prompt was refused by a hook")
            break
        data = parse_json_output(run.get("stdout"))
        if data is not None:
            specific = hook_specific(data)
            if data.get("decision") in ("block", "deny"):
                reason = data.get("reason")
                if not isinstance(reason, str):
                    reason = specific.get("reason")
                deny = clean_reason(reason, "The prompt was refused by a hook")
                break
            context = specific.get("additionalContext")
            if not isinstance(context, str):
                context = data.get("additionalContext")
            if isinstance(context, str) and context:
                contexts.append(context)
        else:
            plain = (run.get("stdout") or "").strip()
            if plain:
                contexts.append(plain)
    reply = {}
    if deny is not None:
        reply["deny"] = deny
    elif contexts:
        reply["context"] = "\n\n".join(contexts)
    write_trace({
        "event": "prompt",
        "session_id": session_id,
        "first": first,
        "runs": [run_summary(run) for run in runs],
        "reply": reply,
    })
    return reply


def handle_idle(payload):
    session_id = payload.get("sessionID") or ""
    messages = payload.get("messages") if isinstance(payload.get("messages"), list) else []
    cwd = payload.get("cwd") if isinstance(payload.get("cwd"), str) else str(ROOT)
    settings = load_settings()
    hooks = list(iter_command_hooks(settings, "Stop"))
    if not hooks:
        return {}
    entries, answer = build_transcript(messages, cwd)
    if not entries:
        return {}
    blocks = stop_blocks(session_id)
    stop_active = blocks > 0
    transcript = temporary_transcript(entries)
    runs = []
    hook_payload = {
        "session_id": session_id,
        "cwd": str(ROOT),
        "hook_event_name": "Stop",
        "transcript_path": str(transcript),
        "last_assistant_message": answer,
        "stop_hook_active": stop_active,
    }
    try:
        with ThreadPoolExecutor(max_workers=len(hooks)) as pool:
            runs = list(pool.map(lambda hook: run_hook(hook, hook_payload, "Stop"), hooks))
    finally:
        try:
            transcript.unlink()
        except OSError:
            pass
    reasons = [interpret_stop(run).get("block") for run in runs]
    block_reason = "\n\n".join(reason for reason in reasons if reason)
    reply = {}
    bounded = False
    saved_blocks = blocks
    if block_reason:
        if blocks < MAX_STOP_BLOCKS:
            if save_stop_blocks(session_id, blocks + 1):
                saved_blocks = blocks + 1
                reply["continue"] = block_reason
            else:
                bounded = True
        else:
            bounded = True
    write_trace({
        "event": "Stop",
        "session_id": session_id,
        "stop_hook_active": stop_active,
        "blocks_before": blocks,
        "blocks_after": saved_blocks,
        "bounded": bounded,
        "transcript_entries": len(entries),
        "last_assistant_message": answer,
        "runs": [run_summary(run) for run in runs],
        "reply": reply,
    })
    return reply


def dispatch(payload):
    kind = payload.get("hook")
    if kind == "init":
        return route_description(payload)
    if kind == "before":
        return handle_before(payload)
    if kind == "after":
        return handle_after(payload)
    if kind == "prompt":
        return handle_prompt(payload)
    if kind == "idle":
        return handle_idle(payload)
    return {}


def main(argv=None):
    arguments = list(sys.argv[1:] if argv is None else argv)
    if arguments:
        return 0
    try:
        payload = json.load(sys.stdin)
    except (ValueError, OSError, UnicodeDecodeError):
        return 0
    if not isinstance(payload, dict):
        return 0
    try:
        reply = dispatch(payload)
    except Exception as error:
        write_trace({"event": payload.get("hook") or "unknown", "error": str(error)})
        return 0
    if isinstance(reply, dict) and reply:
        print(json.dumps(reply, ensure_ascii=False))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
