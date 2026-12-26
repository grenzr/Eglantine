#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

"""Claude Code hook and CLI that block on new errors, warnings and drift."""

from pathlib import Path
import hashlib
import json
import os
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
MAX_BLOCKS = 3
FINDING_KINDS = ("errors", "warnings", "drift")
STATE_MAX_AGE = 14 * 24 * 60 * 60
CPP_SUFFIXES = {".c", ".cc", ".cpp", ".cxx", ".h", ".hh", ".hpp", ".hxx", ".inl", ".inc"}
DEFAULT_BASE = "origin/nx2-experimental"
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
    return {
        "baseline_head": head,
        "known": known,
        "accepted": dict(accepted),
        "attempts": attempts,
        "last_findings": data.get("last_findings"),
        "last_fingerprint": data.get("last_fingerprint"),
        "last_blocked": bool(data.get("last_blocked", False)),
    }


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


def build_reason(findings):
    body = []
    body.extend(findings["errors"])
    body.extend(findings["warnings"])
    body.extend(findings["drift"])
    notes = []
    for item in findings["unchecked"]:
        notes.append(f"Not checked: {item}")
    for item in findings["could_not_check"]:
        notes.append(f"Could not check: {item}")
    notes_limit = max(0, MAX_REASON_LINES - len(INSTRUCTIONS) - 1)
    if len(notes) > notes_limit:
        if notes_limit > 1:
            omitted_notes = len(notes) - (notes_limit - 1)
            notes = notes[:notes_limit - 1] + [
                f"... and {omitted_notes} more not-checked lines omitted"]
        else:
            notes = [f"... and {len(notes)} not-checked lines omitted"]
    tail = notes + INSTRUCTIONS
    budget = MAX_REASON_LINES - len(tail)
    if budget < 1:
        omitted = len(findings["errors"]) + len(findings["warnings"]) + len(findings["drift"])
        body = [f"{omitted} findings omitted"] if omitted else []
    elif len(body) > budget:
        if budget > 1:
            omitted = len(body) - (budget - 1)
            body = body[:budget - 1] + [f"... and {omitted} more lines omitted"]
        else:
            omitted = len(body)
            body = [f"... and {omitted} more lines omitted"]
    lines = body + tail
    return "\n".join(lines[:MAX_REASON_LINES])


def summary_message(findings, attempts):
    lines = []
    lines.extend(findings["errors"])
    lines.extend(findings["warnings"])
    lines.extend(findings["drift"])
    shown = lines[:20]
    omitted = len(lines) - len(shown)
    text = [f"Agent guard stopped blocking after {attempts} block(s); still broken:"]
    text.extend(shown)
    if omitted > 0:
        text.append(f"... and {omitted} more lines omitted")
    return "\n".join(text)


def accept_current(state, changed):
    for path, value in changed:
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
        if state["attempts"] or state["last_findings"] or state["last_blocked"]:
            state["attempts"] = 0
            state["last_findings"] = None
            state["last_fingerprint"] = None
            state["last_blocked"] = False
            save_state(session_id, state)
        return 0
    paths = [path for path, _ in changed]
    findings = collect_checks(paths, state["baseline_head"])
    drop_known(findings, state["known"])
    if not has_findings(findings):
        accept_current(state, changed)
        save_state(session_id, state)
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
        accept_current(state, changed)
        for kind in FINDING_KINDS:
            state["known"].extend(findings[kind])
        save_state(session_id, state)
        print(json.dumps({"systemMessage": message}, ensure_ascii=False))
        return 0
    reason = build_reason(findings)
    state["attempts"] += 1
    state["last_findings"] = signature
    state["last_fingerprint"] = fingerprint
    state["last_blocked"] = True
    save_state(session_id, state)
    print(json.dumps({"decision": "block", "reason": reason}, ensure_ascii=False))
    return 0


def hook_event(event):
    session_id = event.get("session_id", "")
    name = event.get("hook_event_name")
    if name == "SessionStart":
        if load_state(session_id) is None:
            save_state(session_id, make_baseline())
        return 0
    if name == "UserPromptSubmit":
        state = load_state(session_id)
        if state is None:
            save_state(session_id, make_baseline())
        else:
            state["attempts"] = 0
            save_state(session_id, state)
        return 0
    if name == "Stop":
        return handle_stop(session_id)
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
