#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

"""Claude Code hook and CLI that block on new errors, warnings and drift."""

from pathlib import Path
import hashlib
import json
import os
import re
import signal
import subprocess
import sys
import tempfile
import time

ROOT = Path(__file__).resolve().parent.parent
STATE_DIRECTORY = "eglantine-agent-guard"
DELETED = "deleted"
MAX_CPP_FILES = 24
DEADLINE = 240.0
MAX_REASON_LINES = 40
MAX_NOTES_LINES = 5
MAX_LINE_CHARS = 300
MAX_SUMMARY_LINES = 20
MAX_BLOCKS = 3
CHILD_MAX_AGE = 3 * 60 * 60
FINDING_KINDS = ("errors", "warnings", "drift")
STATE_MAX_AGE = 14 * 24 * 60 * 60
CPP_SUFFIXES = {".c", ".cc", ".cpp", ".cxx", ".h", ".hh", ".hpp", ".hxx", ".inl", ".inc"}
DEFAULT_BASE = "origin/nx2-experimental"
DELEGATE_TOOLS = {"mcp__t3-code__delegate_task"}
STATUS_TOOLS = {"mcp__t3-code__task_status"}
CANCEL_TOOLS = {"mcp__t3-code__task_cancel"}
EDIT_TOOLS = {"Edit", "Write", "NotebookEdit"}
FINISHED_WORK_STATES = {
    "result_available", "finished", "complete", "completed", "done", "failed", "error",
    "cancelled", "canceled", "stopped", "exited", "terminated",
}
FINISHED_STATUSES = {
    "finished", "complete", "completed", "done", "failed", "error", "cancelled", "canceled",
    "stopped", "exited", "terminated",
}
FILE_TOKEN = re.compile(r"(?:[A-Za-z0-9_.+-]+/)+[A-Za-z0-9_.+-]+\.[A-Za-z0-9]+")
CHILD_DONE = re.compile(
    r'^Delegated task ".*?" \[([a-z_ -]+)\] in child thread thread:(\S+)', re.MULTILINE)
FINDING_PREFIX = re.compile(r"^(.+?):\d+:")
INSTRUCTIONS = [
    "Fix these now at the cause without asking the user. The check runs again by itself when you finish.",
    "Do not silence them with pragmas, casts, baselines or allowlists, and do not use --no-verify.",
    "Leave a finding alone if it lies in code that someone else is editing or was broken before, "
    "and say so in your final answer.",
    "If you cannot fix one, name it in your final answer. If build/ is stale, say that.",
]


def git_env():
    env = dict(os.environ)
    env["GIT_OPTIONAL_LOCKS"] = "0"
    return env


def git_run(arguments, binary=False):
    try:
        return subprocess.run(
            ["git", *arguments],
            cwd=str(ROOT),
            env=git_env(),
            capture_output=True,
            text=not binary,
            shell=False,
        )
    except OSError as error:
        raise RuntimeError(f"git failed: {error}") from error


def git_output(arguments):
    result = git_run(arguments)
    if result.returncode != 0:
        return None
    return result.stdout.strip()


def git_z_paths(arguments):
    result = git_run(arguments, binary=True)
    if result.returncode != 0:
        return []
    return [raw.decode("utf-8", "surrogateescape") for raw in result.stdout.split(b"\0") if raw]


def file_hash(path):
    target = ROOT / path
    if not target.exists() or target.is_dir():
        return DELETED
    try:
        return hashlib.sha256(target.read_bytes()).hexdigest()
    except OSError:
        return DELETED


def blob_hash(commit, path):
    result = git_run(["cat-file", "blob", f"{commit}:{path}"], binary=True)
    if result.returncode != 0:
        return DELETED
    return hashlib.sha256(result.stdout).hexdigest()


def head_commit():
    value = git_output(["rev-parse", "HEAD"])
    if not value:
        raise RuntimeError("cannot resolve HEAD")
    return value


def is_ancestor(old, new):
    result = git_run(["merge-base", "--is-ancestor", old, new])
    return result.returncode == 0


def dirty_and_untracked():
    paths = set(git_z_paths(["diff", "--name-only", "-z", "HEAD"]))
    paths.update(git_z_paths(["ls-files", "--others", "--exclude-standard", "-z"]))
    return paths


def state_directory():
    value = git_output(["rev-parse", "--git-path", STATE_DIRECTORY])
    if not value:
        raise RuntimeError("cannot resolve git path")
    directory = Path(value)
    if not directory.is_absolute():
        directory = ROOT / directory
    return directory


def state_file(session_id):
    name = hashlib.sha256(str(session_id).encode("utf-8")).hexdigest() + ".json"
    return state_directory() / name


def records_file(session_id):
    name = hashlib.sha256(str(session_id).encode("utf-8")).hexdigest() + ".records.json"
    return state_directory() / name


def prune_state(directory):
    cutoff = time.time() - STATE_MAX_AGE
    try:
        entries = list(directory.glob("*.json"))
    except OSError:
        return
    for entry in entries:
        try:
            if entry.stat().st_mtime < cutoff:
                entry.unlink()
        except OSError:
            pass


def save_state(session_id, state):
    directory = state_directory()
    directory.mkdir(parents=True, exist_ok=True)
    prune_state(directory)
    target = state_file(session_id)
    temporary = target.with_name(f".{target.name}.{os.getpid()}.tmp")
    temporary.write_text(json.dumps(state, ensure_ascii=False), encoding="utf-8")
    os.replace(temporary, target)


def load_state(session_id):
    target = state_file(session_id)
    try:
        data = json.loads(target.read_text(encoding="utf-8"))
    except (OSError, ValueError, UnicodeDecodeError):
        return None
    if not isinstance(data, dict):
        return None
    head = data.get("baseline_head")
    accepted = data.get("accepted")
    if not isinstance(head, str) or not head or not isinstance(accepted, dict):
        return None
    if not all(isinstance(key, str) and isinstance(value, str) for key, value in accepted.items()):
        return None
    attempts = data.get("attempts", 0)
    if not isinstance(attempts, int) or isinstance(attempts, bool) or attempts < 0:
        return None
    known = data.get("known", [])
    if not isinstance(known, list):
        return None
    last_deferred = data.get("last_deferred")
    if not isinstance(last_deferred, str):
        last_deferred = None
    return {
        "baseline_head": head,
        "known": known,
        "accepted": dict(accepted),
        "attempts": attempts,
        "last_findings": data.get("last_findings"),
        "last_fingerprint": data.get("last_fingerprint"),
        "last_blocked": bool(data.get("last_blocked", False)),
        "last_deferred": last_deferred,
    }


def empty_records():
    return {"children": {}, "edited": {}}


def load_records(session_id):
    target = records_file(session_id)
    try:
        data = json.loads(target.read_text(encoding="utf-8"))
    except (OSError, ValueError, UnicodeDecodeError):
        return empty_records()
    if not isinstance(data, dict):
        return empty_records()
    now = time.time()
    children = {}
    raw_children = data.get("children")
    if isinstance(raw_children, dict):
        for key, stamp in raw_children.items():
            if not isinstance(key, str) or not key:
                continue
            if isinstance(stamp, bool) or not isinstance(stamp, (int, float)):
                continue
            if now - stamp <= CHILD_MAX_AGE:
                children[key] = float(stamp)
    edited = {}
    raw_edited = data.get("edited")
    if isinstance(raw_edited, dict):
        for key, stamp in raw_edited.items():
            if isinstance(key, str) and key:
                edited[key] = stamp if isinstance(stamp, (int, float)) and not isinstance(
                    stamp, bool) else now
    elif isinstance(raw_edited, list):
        for key in raw_edited:
            if isinstance(key, str) and key:
                edited[key] = now
    return {"children": children, "edited": edited}


def save_records(session_id, records):
    directory = state_directory()
    directory.mkdir(parents=True, exist_ok=True)
    prune_state(directory)
    target = records_file(session_id)
    temporary = target.with_name(f".{target.name}.{os.getpid()}.tmp")
    temporary.write_text(json.dumps(records, ensure_ascii=False), encoding="utf-8")
    os.replace(temporary, target)


def update_records(session_id, updater):
    directory = state_directory()
    directory.mkdir(parents=True, exist_ok=True)
    lock_path = records_file(session_id).with_name(
        state_file(session_id).name + ".lock")
    handle = None
    try:
        handle = open(lock_path, "a+", encoding="utf-8")
        try:
            import fcntl
            fcntl.flock(handle.fileno(), fcntl.LOCK_EX)
        except (ImportError, OSError):
            pass
    except OSError:
        handle = None
    try:
        records = load_records(session_id)
        if updater(records):
            save_records(session_id, records)
        return records
    finally:
        if handle is not None:
            try:
                import fcntl
                fcntl.flock(handle.fileno(), fcntl.LOCK_UN)
            except (ImportError, OSError):
                pass
            try:
                handle.close()
            except OSError:
                pass


def parse_json_value(value):
    if not isinstance(value, str):
        return None
    text = value.strip()
    if not text:
        return None
    try:
        return json.loads(text)
    except ValueError:
        pass
    for opener, closer in (("{", "}"), ("[", "]")):
        start = text.find(opener)
        end = text.rfind(closer)
        if start != -1 and end > start:
            try:
                return json.loads(text[start:end + 1])
            except ValueError:
                continue
    return None


def response_payload(value):
    if isinstance(value, dict):
        return value
    if isinstance(value, list):
        texts = []
        for item in value:
            if isinstance(item, dict):
                text = item.get("text")
                if isinstance(text, str) and item.get("type", "text") == "text":
                    texts.append(text)
            elif isinstance(item, str):
                texts.append(item)
        if not texts:
            return None
        combined = "\n".join(texts)
        parsed = parse_json_value(combined)
        if isinstance(parsed, (dict, list)):
            return parsed
        for text in texts:
            parsed = parse_json_value(text)
            if isinstance(parsed, (dict, list)):
                return parsed
        return None
    if isinstance(value, str):
        parsed = parse_json_value(value)
        return parsed
    return None


def find_field(value, names, depth=0):
    if depth > 6:
        return None
    if isinstance(value, dict):
        for name in names:
            if name in value and not isinstance(value[name], (dict, list)):
                return value[name]
        for key in ("result", "response", "content", "text", "output", "data", "task",
                    "taskStatus", "payload"):
            if key in value and isinstance(value[key], (dict, list, str)):
                found = find_field(value[key], names, depth + 1)
                if found is not None:
                    return found
        for item in value.values():
            if isinstance(item, (dict, list)):
                found = find_field(item, names, depth + 1)
                if found is not None:
                    return found
        return None
    if isinstance(value, list):
        for item in value:
            found = find_field(item, names, depth + 1)
            if found is not None:
                return found
        return None
    if isinstance(value, str):
        parsed = parse_json_value(value)
        if parsed is not None and not isinstance(parsed, str):
            return find_field(parsed, names, depth + 1)
        return None
    return None


def extract_field(value, names):
    if isinstance(value, str):
        parsed = parse_json_value(value)
        if parsed is None:
            return None
        value = parsed
    elif isinstance(value, list):
        parsed = response_payload(value)
        if parsed is None:
            return None
        value = parsed
    return find_field(value, names)


def input_field(tool_input, names):
    payload = tool_input
    if isinstance(tool_input, str):
        parsed = parse_json_value(tool_input)
        if parsed is not None:
            payload = parsed
    return find_field(payload, names)


def task_is_finished(work_state, status):
    if isinstance(work_state, str) and work_state.strip():
        state = work_state.strip().lower()
        if state in FINISHED_WORK_STATES:
            return True
    if isinstance(status, str) and status.strip():
        label = status.strip().lower()
        if label in FINISHED_STATUSES:
            return True
    return False


def normalize_tool_path(raw, event):
    if not isinstance(raw, str) or not raw:
        return None
    cwd = event.get("cwd")
    base = Path(cwd) if isinstance(cwd, str) and cwd else ROOT
    path = Path(raw)
    if not path.is_absolute():
        path = base / path
    try:
        resolved = path.resolve()
    except OSError:
        resolved = path
    try:
        return resolved.relative_to(ROOT.resolve()).as_posix()
    except ValueError:
        return None


def handle_post_tool_use(session_id, event):
    tool = event.get("tool_name")
    if not isinstance(tool, str):
        tool = event.get("toolName")
    if not isinstance(tool, str):
        return 0
    tool_input = event.get("tool_input")
    response = event.get("tool_response")
    edit_path = None
    if tool in EDIT_TOOLS:
        raw_path = input_field(
            tool_input, ("file_path", "filePath", "path", "notebook_path", "notebookPath"))
        edit_path = normalize_tool_path(raw_path, event)
        if edit_path is None:
            return 0
    task_id = None
    if tool in DELEGATE_TOOLS or tool in STATUS_TOOLS or tool in CANCEL_TOOLS:
        if tool in DELEGATE_TOOLS:
            raw_id = extract_field(response, ("taskId", "task_id"))
        else:
            raw_id = input_field(tool_input, ("taskId", "task_id"))
        if isinstance(raw_id, (str, int)) and not isinstance(raw_id, bool):
            text = str(raw_id).strip()
            if text:
                task_id = text
    finished = False
    if tool in STATUS_TOOLS:
        work_state = extract_field(response, ("workState", "work_state"))
        status = extract_field(response, ("status",))
        finished = task_is_finished(work_state, status)

    def apply(records):
        changed = False
        if edit_path is not None:
            records["edited"][edit_path] = time.time()
            changed = True
        elif tool in DELEGATE_TOOLS:
            if task_id is not None:
                records["children"][task_id] = time.time()
                changed = True
        elif tool in STATUS_TOOLS:
            if task_id is not None and finished and task_id in records["children"]:
                del records["children"][task_id]
                changed = True
        elif tool in CANCEL_TOOLS:
            if task_id is not None and task_id in records["children"]:
                del records["children"][task_id]
                changed = True
        return changed

    if edit_path is None and task_id is None:
        return 0
    update_records(session_id, apply)
    return 0


def clear_finished_children(session_id, prompt):
    if not isinstance(prompt, str):
        return
    finished = {f"node:{name}" for status, name in CHILD_DONE.findall(prompt)
                if task_is_finished(status, status)}

    def apply(records):
        known = finished & set(records["children"])
        for task_id in known:
            del records["children"][task_id]
        return bool(known)

    if finished:
        update_records(session_id, apply)


def make_baseline():
    head = head_commit()
    accepted = {}
    for path in sorted(dirty_and_untracked()):
        accepted[path] = file_hash(path)
    return {
        "baseline_head": head,
        "accepted": accepted,
        "known": [],
        "attempts": 0,
        "last_findings": None,
        "last_fingerprint": None,
        "last_blocked": False,
        "last_deferred": None,
    }


def committed_paths(head):
    if not is_ancestor(head, "HEAD"):
        return set()
    return set(git_z_paths(["log", "--format=", "--name-only", "-z", f"{head}..HEAD",
                            "--not", "--remotes"]))


def changed_files(state):
    head = state["baseline_head"]
    accepted = state["accepted"]
    dirty = dirty_and_untracked()
    changed = []
    for path in sorted(dirty | committed_paths(head)):
        current = file_hash(path)
        if path in accepted:
            if current != accepted[path]:
                changed.append((path, current))
        elif path in dirty or current != blob_hash(head, path):
            changed.append((path, current))
    return changed


def command_for_tool(name, arguments):
    target = ROOT / "tools" / name
    if not target.is_file():
        return None
    return [sys.executable, "-I", str(target), *arguments]


def lower_priority():
    if hasattr(os, "nice"):
        try:
            os.nice(10)
        except OSError:
            pass


def kill_group(process):
    try:
        os.killpg(process.pid, signal.SIGKILL)
    except OSError:
        try:
            process.kill()
        except OSError:
            pass


def run_processes(commands):
    started = []
    streams = {}
    for kind, argv in commands:
        out = tempfile.TemporaryFile()
        err = tempfile.TemporaryFile()
        streams[kind] = (out, err)
        try:
            process = subprocess.Popen(
                argv,
                cwd=str(ROOT),
                env=git_env(),
                stdout=out,
                stderr=err,
                stdin=subprocess.DEVNULL,
                start_new_session=True,
                preexec_fn=lower_priority,
                shell=False,
            )
        except OSError:
            out.close()
            err.close()
            started.append((kind, None, True))
            streams.pop(kind, None)
            continue
        started.append((kind, process, False))
    deadline = time.monotonic() + DEADLINE
    timed_out = set()
    pending = [process for _, process, spawn_failed in started
               if process is not None and not spawn_failed]
    while True:
        running = [process for process in pending if process.poll() is None]
        if not running:
            break
        remaining = deadline - time.monotonic()
        if remaining <= 0:
            for process in running:
                timed_out.add(process.pid)
                kill_group(process)
            break
        time.sleep(min(0.02, remaining))
    results = {}
    for kind, process, spawn_failed in started:
        if spawn_failed or process is None:
            results[kind] = (None, "", "", True)
            continue
        was_timed_out = process.pid in timed_out
        try:
            process.wait(timeout=5)
        except subprocess.TimeoutExpired:
            kill_group(process)
            process.wait()
            was_timed_out = True
        out, err = streams[kind]
        out.seek(0)
        err.seek(0)
        text_out = out.read().decode("utf-8", "replace")
        text_err = err.read().decode("utf-8", "replace")
        out.close()
        err.close()
        results[kind] = (process.returncode, text_out, text_err, was_timed_out)
    return results


def format_entry(entry, label):
    if not isinstance(entry, dict):
        return f"{label}: {entry}"
    target = entry.get("target", "")
    path = entry.get("file", "?")
    line = entry.get("line", "?")
    message = entry.get("message", "")
    suffix = f" [{target}]" if target else ""
    return f"{path}:{line}: {label}: {message}{suffix}"


def parse_portability(result, findings):
    returncode, stdout, stderr, timed_out = result
    if timed_out:
        findings["could_not_check"].append("portability-check.py timed out or was killed")
        return
    if returncode is None or returncode not in (0, 1):
        findings["could_not_check"].append(
            f"portability-check.py crashed (exit {returncode})")
        return
    try:
        data = json.loads(stdout)
    except ValueError:
        findings["could_not_check"].append("portability-check.py returned invalid JSON")
        return
    if not isinstance(data, dict):
        findings["could_not_check"].append("portability-check.py returned invalid JSON")
        return
    for entry in data.get("errors", []) or []:
        findings["errors"].append(format_entry(entry, "error"))
    for entry in data.get("warnings", []) or []:
        findings["warnings"].append(format_entry(entry, "warning"))
    for entry in data.get("timeouts", []) or []:
        if isinstance(entry, dict):
            findings["could_not_check"].append(
                f"{entry.get('target', '')}: {entry.get('file', '?')} timed out")
        else:
            findings["could_not_check"].append(f"timeout: {entry}")
    skipped = data.get("skipped", {}) or {}
    if isinstance(skipped, dict):
        for target, reason in skipped.items():
            findings["could_not_check"].append(f"{target} skipped: {reason}")
    elif skipped:
        findings["could_not_check"].append(f"skipped: {skipped}")
    for entry in data.get("unverified", []) or []:
        findings["could_not_check"].append(f"unverified: {entry}")
    for note in data.get("notes", []) or []:
        findings["could_not_check"].append(str(note))


def parse_lint(kind, name, result, findings):
    returncode, stdout, stderr, timed_out = result
    if timed_out:
        findings["could_not_check"].append(f"{name} timed out or was killed")
        return
    if returncode is None:
        findings["could_not_check"].append(f"{name} could not start")
        return
    if returncode == 0:
        return
    if returncode != 1:
        findings["could_not_check"].append(f"{name} crashed (exit {returncode})")
        return
    lines = []
    for stream in (stdout, stderr):
        for line in stream.splitlines():
            if line.strip():
                lines.append(line)
    if not lines:
        lines.append(f"{name} reported findings")
    findings["drift"].extend(lines)


def collect_checks(changed_paths, base_ref):
    findings = {
        "errors": [],
        "warnings": [],
        "drift": [],
        "unchecked": [],
        "could_not_check": [],
    }
    cpp_files = []
    for path in changed_paths:
        if path.startswith("src/") and Path(path).suffix.lower() in CPP_SUFFIXES:
            if (ROOT / path).is_file():
                cpp_files.append(path)
    cpp_files.sort()
    portability_files = cpp_files[:MAX_CPP_FILES]
    extra_cpp = cpp_files[MAX_CPP_FILES:]
    if extra_cpp:
        findings["unchecked"].append(
            "unchecked C++ files (over 24, left to the pre-push hook): " + ", ".join(extra_cpp))
    commands = []
    names = {}
    if portability_files:
        argv = command_for_tool(
            "portability-check.py",
            ["--base", base_ref, "--target", "auto", "--warnings", "--json", *portability_files],
        )
        if argv is None:
            findings["could_not_check"].append("portability-check.py not found")
        else:
            commands.append(("portability", argv))
            names["portability"] = "portability-check.py"
    if changed_paths:
        for kind, tool, args in (
            ("knowledge", "knowledge.py", ["check"]),
            ("comment_lint", "comment-lint.py", ["--check"]),
            ("stack_lint", "stack-lint.py", []),
        ):
            argv = command_for_tool(tool, args)
            if argv is None:
                findings["could_not_check"].append(f"{tool} not found")
            else:
                commands.append((kind, argv))
                names[kind] = tool
    if not commands:
        return findings
    results = run_processes(commands)
    for kind, result in results.items():
        if kind == "portability":
            parse_portability(result, findings)
        else:
            parse_lint(kind, names.get(kind, kind), result, findings)
    return findings


def has_findings(findings):
    return bool(findings["errors"] or findings["warnings"] or findings["drift"])


def drop_known(findings, known):
    for kind in FINDING_KINDS:
        findings[kind] = [item for item in findings[kind] if item not in known]


def findings_signature(findings):
    payload = [findings["errors"], findings["warnings"], findings["drift"]]
    return hashlib.sha256(
        json.dumps(payload, ensure_ascii=False).encode("utf-8")).hexdigest()


def changed_fingerprint(changed):
    payload = sorted([path, value] for path, value in changed)
    return hashlib.sha256(
        json.dumps(payload, ensure_ascii=False).encode("utf-8")).hexdigest()


def clamp_line(text):
    value = str(text)
    value = value.replace("\r\n", " ").replace("\n", " ").replace("\r", " ")
    if len(value) > MAX_LINE_CHARS:
        value = value[:MAX_LINE_CHARS - 3] + "..."
    return value


def omitted_findings_line(counts):
    total = sum(counts.get(kind, 0) for kind in FINDING_KINDS)
    details = ", ".join(f"{counts.get(kind, 0)} {kind}" for kind in FINDING_KINDS)
    return f"... and {total} more lines omitted ({details})"


def format_findings_budget(findings, budget):
    if budget < 1:
        return []
    clamped = {kind: [clamp_line(item) for item in findings.get(kind, [])]
               for kind in FINDING_KINDS}
    total = sum(len(clamped[kind]) for kind in FINDING_KINDS)
    if total <= budget:
        lines = []
        for kind in FINDING_KINDS:
            lines.extend(clamped[kind])
        return lines
    remaining = budget - 1
    selected = []
    omitted = {}
    for kind in FINDING_KINDS:
        items = clamped[kind]
        take = min(len(items), remaining)
        selected.extend(items[:take])
        omitted[kind] = len(items) - take
        remaining -= take
    selected.append(omitted_findings_line(omitted))
    return selected


def build_reason(findings):
    root_budget = max(1, MAX_REASON_LINES - len(INSTRUCTIONS))
    notes = []
    for item in findings.get("unchecked", []):
        notes.append(f"Not checked: {item}")
    for item in findings.get("could_not_check", []):
        notes.append(f"Could not check: {item}")
    notes = [clamp_line(item) for item in notes]
    total_findings = sum(len(findings.get(kind, [])) for kind in FINDING_KINDS)
    if notes:
        if total_findings <= root_budget - 1:
            leftover = root_budget - total_findings
            notes_budget = max(1, min(MAX_NOTES_LINES, leftover))
        else:
            notes_budget = 1
        findings_budget = root_budget - notes_budget
    else:
        notes_budget = 0
        findings_budget = root_budget
    finding_lines = format_findings_budget(findings, findings_budget)
    note_lines = []
    if notes_budget > 0 and notes:
        if len(notes) <= notes_budget:
            note_lines = notes
        elif notes_budget > 1:
            shown = notes[:notes_budget - 1]
            note_lines = shown + [
                f"... and {len(notes) - len(shown)} more not-checked lines omitted"]
        else:
            note_lines = [f"... and {len(notes)} not-checked lines omitted"]
    lines = finding_lines + note_lines + INSTRUCTIONS
    return "\n".join(lines[:MAX_REASON_LINES])


def summary_message(findings, attempts):
    shown = format_findings_budget(findings, MAX_SUMMARY_LINES)
    text = [f"Agent guard stopped blocking after {attempts} block(s); still broken:"]
    text.extend(shown)
    return "\n".join(text)


def normalize_path(raw):
    if not isinstance(raw, str):
        return None
    text = raw.strip().replace("\\", "/")
    if not text:
        return None
    root_text = str(ROOT.resolve()).replace("\\", "/").rstrip("/") + "/"
    if text.startswith(root_text):
        text = text[len(root_text):]
    elif Path(raw).is_absolute():
        try:
            text = Path(raw).resolve().relative_to(ROOT.resolve()).as_posix()
        except (OSError, ValueError):
            pass
    while text.startswith("./"):
        text = text[2:]
    return text


def leading_path(line):
    text = str(line).replace("\r\n", " ").replace("\n", " ").replace("\r", " ")
    match = FINDING_PREFIX.match(text)
    if not match:
        return None
    raw = match.group(1).strip()
    normalized = normalize_path(raw)
    if normalized is None:
        return None
    return os.path.normpath(normalized).replace("\\", "/")


def candidate_paths(line, changed_paths):
    raw = str(line)
    normalized_raw = raw.replace("\\", "/")
    found = []
    for path in changed_paths:
        if path and path in normalized_raw and path not in found:
            found.append(path)
    root_text = str(ROOT.resolve()).replace("\\", "/").rstrip("/") + "/"
    for match in FILE_TOKEN.finditer(normalized_raw):
        token = match.group(0).strip(".,;:()[]{}\"'`")
        if token.startswith(root_text):
            token = token[len(root_text):]
        token = normalize_path(token)
        if not token:
            continue
        token = os.path.normpath(token).replace("\\", "/")
        if token and token not in found:
            found.append(token)
    return found


def line_changed_refs(line, kind, changed_paths):
    refs = set()
    lead = leading_path(line)
    if kind in ("errors", "warnings") and lead in changed_paths:
        refs.add(lead)
    for path in candidate_paths(line, changed_paths):
        if path in changed_paths:
            refs.add(path)
    return refs


def line_is_deferred(line, kind, changed_paths, own_paths, active_child, changing):
    lead = leading_path(line)
    candidates = candidate_paths(line, changed_paths)
    if kind in ("errors", "warnings"):
        target = lead if lead is not None else (candidates[0] if len(candidates) == 1 else None)
        if target in changing:
            return True
        if not active_child:
            return False
        if target is None:
            return True
        return target not in own_paths or target not in changed_paths
    if any(path in changing for path in candidates):
        return True
    if not active_child:
        return False
    if not candidates:
        return True
    return not all(path in own_paths and path in changed_paths for path in candidates)


def partition_findings(findings, changed_paths, own_paths, active_child, changing):
    deferred = []
    for kind in FINDING_KINDS:
        kept = []
        for line in findings[kind]:
            if line_is_deferred(line, kind, changed_paths, own_paths, active_child, changing):
                deferred.append((kind, line))
            else:
                kept.append(line)
        findings[kind] = kept
    return deferred


def deferred_signature(deferred):
    payload = sorted([kind, line] for kind, line in deferred)
    return hashlib.sha256(
        json.dumps(payload, ensure_ascii=False).encode("utf-8")).hexdigest()


def accept_current(state, changed, excluded=None):
    excluded = excluded or set()
    for path, value in changed:
        if path not in excluded:
            state["accepted"][path] = value
    state["attempts"] = 0
    state["last_findings"] = None
    state["last_fingerprint"] = None
    state["last_blocked"] = False


def handle_stop(session_id):
    state = load_state(session_id)
    if state is None:
        save_state(session_id, make_baseline())
        return 0
    changed = changed_files(state)
    if not changed:
        dirty = False
        if state["attempts"] or state["last_findings"] or state["last_blocked"]:
            state["attempts"] = 0
            state["last_findings"] = None
            state["last_fingerprint"] = None
            state["last_blocked"] = False
            dirty = True
        if state.get("last_deferred") is not None:
            state["last_deferred"] = None
            dirty = True
        if dirty:
            save_state(session_id, state)
        return 0
    records = load_records(session_id)
    active_child = bool(records["children"])
    own_paths = set(records["edited"].keys())
    paths = [path for path, _ in changed]
    changed_paths = set(paths)
    pre_hashes = dict(changed)
    findings = collect_checks(paths, state["baseline_head"])
    changing = {path for path in paths if file_hash(path) != pre_hashes[path]}
    drop_known(findings, state["known"])
    deferred = partition_findings(findings, changed_paths, own_paths, active_child, changing)
    has_deferred = bool(deferred)
    deferred_sig = deferred_signature(deferred) if has_deferred else None
    previous_deferred = state.get("last_deferred")
    notify_deferred = has_deferred and previous_deferred != deferred_sig
    if previous_deferred != deferred_sig:
        state["last_deferred"] = deferred_sig
    notice = None
    if notify_deferred:
        notice = (
            f"Agent guard deferred {len(deferred)} finding(s) from files another agent is "
            "writing or that changed during the check; it will check them again later.")
    excluded = set(changing)
    if has_deferred:
        found_paths = set()
        unattributed = False
        for kind, line in deferred:
            refs = line_changed_refs(line, kind, changed_paths)
            if refs:
                found_paths.update(refs)
            else:
                unattributed = True
        excluded.update(found_paths)
        if unattributed:
            excluded.update(changed_paths)
    if not has_findings(findings):
        accept_current(state, changed, excluded)
        save_state(session_id, state)
        if notice:
            print(json.dumps({"systemMessage": notice}, ensure_ascii=False))
        return 0
    signature = findings_signature(findings)
    fingerprint = changed_fingerprint(changed)
    identical = (
        state["last_blocked"]
        and state["last_findings"] == signature
        and state["last_fingerprint"] == fingerprint
    )
    if state["attempts"] >= MAX_BLOCKS or identical:
        attempts = max(state["attempts"], 1)
        message = summary_message(findings, attempts)
        accept_current(state, changed, excluded)
        for kind in FINDING_KINDS:
            state["known"].extend(findings[kind])
        save_state(session_id, state)
        if notice:
            message = message + "\n" + notice
        print(json.dumps({"systemMessage": message}, ensure_ascii=False))
        return 0
    reason = build_reason(findings)
    state["attempts"] += 1
    state["last_findings"] = signature
    state["last_fingerprint"] = fingerprint
    state["last_blocked"] = True
    save_state(session_id, state)
    payload = {"decision": "block", "reason": reason}
    if notice:
        payload["systemMessage"] = notice
    print(json.dumps(payload, ensure_ascii=False))
    return 0


def hook_event(event):
    session_id = event.get("session_id", "")
    name = event.get("hook_event_name")
    if name == "SessionStart":
        if load_state(session_id) is None:
            save_state(session_id, make_baseline())
        return 0
    if name == "UserPromptSubmit":
        clear_finished_children(session_id, event.get("prompt"))
        state = load_state(session_id)
        if state is None:
            save_state(session_id, make_baseline())
        else:
            state["attempts"] = 0
            save_state(session_id, state)
        return 0
    if name == "Stop":
        return handle_stop(session_id)
    if name == "PostToolUse":
        return handle_post_tool_use(session_id, event)
    return 0


def check_changed_paths(base_ref):
    merge_base = git_output(["merge-base", base_ref, "HEAD"])
    if not merge_base:
        return None, None
    paths = set(git_z_paths(["diff", "--name-only", "-z", merge_base]))
    paths.update(git_z_paths(["ls-files", "--others", "--exclude-standard", "-z"]))
    return sorted(paths), merge_base


def check_command(base_ref=None):
    base_ref = base_ref or DEFAULT_BASE
    paths, merge_base = check_changed_paths(base_ref)
    if paths is None:
        print(f"agent-guard: cannot find merge-base with {base_ref}", file=sys.stderr)
        return 2
    findings = collect_checks(paths, merge_base)
    for item in findings["errors"]:
        print(item)
    for item in findings["warnings"]:
        print(item)
    for item in findings["drift"]:
        print(item)
    not_checked = findings["unchecked"] + findings["could_not_check"]
    if not_checked:
        for item in not_checked:
            print(f"not checked: {item}")
    else:
        print("not checked: nothing")
    return 1 if has_findings(findings) else 0


def read_event():
    try:
        data = json.load(sys.stdin)
    except (ValueError, OSError, UnicodeDecodeError):
        return None
    return data if isinstance(data, dict) else None


def main(argv=None):
    arguments = list(sys.argv[1:] if argv is None else argv)
    if not arguments:
        return 0
    subcommand = arguments[0]
    if subcommand == "hook":
        try:
            event = read_event()
            if event is None:
                return 0
            return hook_event(event)
        except Exception as error:
            print(f"agent-guard: {error}", file=sys.stderr)
            return 0
    if subcommand == "check":
        base_ref = None
        rest = arguments[1:]
        index = 0
        while index < len(rest):
            if rest[index] == "--base":
                if index + 1 < len(rest):
                    base_ref = rest[index + 1]
                    index += 2
                    continue
                print("agent-guard: --base needs a ref", file=sys.stderr)
                return 2
            if rest[index].startswith("--base="):
                base_ref = rest[index].split("=", 1)[1]
                index += 1
                continue
            print(f"agent-guard: unknown argument {rest[index]}", file=sys.stderr)
            return 2
        try:
            return check_command(base_ref)
        except Exception as error:
            print(f"agent-guard: {error}", file=sys.stderr)
            return 2
    return 0


if __name__ == "__main__":
    sys.exit(main())
