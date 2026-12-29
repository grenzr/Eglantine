#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

"""Claude Code hook and CLI that keep agent-reported gaps and finished work in the todo list."""

import hashlib
import importlib.util
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import time

try:
    import fcntl
except ImportError:
    fcntl = None

ROOT = Path(__file__).resolve().parent.parent
STATE_DIRECTORY = "eglantine-todo-guard"
STATE_MAX_AGE = 14 * 24 * 60 * 60
EDIT_TOOLS = {"Edit", "Write", "NotebookEdit"}
ALLOWED_ROOTS = ("src", "tools", "docs", "dist", "hooks", ".github", ".claude",
                 "CMakeModules")
EXCLUDED_DIRS = {"externals", ".cache", "node_modules", ".git"}
MAX_ITEMS = 12
MAX_LINE_CHARS = 240
ID_TOKEN = re.compile(r"(?:^|\s)id:(\S+)")
ITEM_ID = re.compile(r"(?<![\w.-])(?:id:)?([A-Za-z][A-Za-z0-9_.-]*-\d+)(?![\w.-])")
TODO_FILE_NAME = re.compile(r"todo\.txt", re.IGNORECASE)
GAP = re.compile(
    r"^\W*left out:|\bskipped\b[^.|]{0,60}\bfor now\b|"
    r"\bdeferred\b|\buntested\b|\bsimplified\b|\bonly decorat\w+|"
    r"\b(?:not|never|[A-Za-z]+n't)\b[^.|]{0,60}\byet\b|"
    r"\bstill (?:open|to do|to check|lacks?|needs?|pending)\b|"
    r"\b(?:is|are|was|were|do|does|did|can|could|has|have|had)(?:n't| not)\s+"
    r"(?:\w+\s+){0,2}(?:implemented|ported|tested|supported|covered|verified|wired|"
    r"handled|finished|complete|done)\b|"
    r"\bnot\s+(?:implemented|ported|tested|supported|covered|verified|wired|handled|"
    r"finished|complete|done)\b|"
    r"\b(?:haven't|hasn't|hadn't|didn't|isn't|aren't|wasn't|weren't|doesn't|don't|"
    r"couldn't|can't|cannot)\s+(?:\w+\s+){0,2}(?:tested|verified|done|finished|implemented|"
    r"ported|covered|committed|merged|pushed|tried|checked)\b|"
    r"\bno\s+(?:\w+\s+){0,2}(?:tests?|coverage|documentation)\b|"
    r"\bno\s+entr(?:y|ies)\s+for\b|"
    r"\bwithout\s+(?:\w+\s+){0,2}tests?\b|"
    r"\bleft\s+(?:for|to)\s+later\b|\bfollow[- ]?up\s+(?:needed|required|pending)\b|"
    r"\bneeds?\s+(?:a\s+)?follow[- ]?up\b|\bstill\s+pending\b|"
    r"\bremaining\s+work\b|\bremains?\s+to\s+(?:be|do)\b|\bstill\s+to\s+be\b|"
    r"\byet to be\s+(?:done|implemented|tested|added|fixed|checked|verified)\b|"
    r"\bnot\s+(?:done|fixed|verified)\s+yet\b|"
    r"\b(?:real|main|major|key)\s+gap\b|\bfound\s+(?:one|a|the|\d+)\s+gaps?\b|"
    r"\bwhat(?:'s| is)\s+missing\b|\bstill\s+missing\b|"
    r"\b(?:samples?|entries?|items?|tests?|cases?|checks?|fields?|lines?|code|"
    r"paths?|branch|commit|docs?|documentation|config|setting|handlers?|functions?|"
    r"methods?)\s+(?:is|are)\s+missing\b|"
    r"\bmissing\s+(?:tests?|test\s+coverage|coverage|entries?|documentation|docs?|"
    r"implementation|support|checks?|handlers?|items?|fields?|code)\b|"
    r"\bmissing\s+from\s+(?:the\s+)?(?:repo|repository|map|list|docs?|documentation|"
    r"tests?|table|file|files|code|source|branch|main)\b", re.IGNORECASE)
SOLVED = re.compile(
    r"\bno longer missing\b|\bnothing\s+(?:is\s+|was\s+)?missing\b|"
    r"\bno\s+(?:known\s+)?gaps?\b|\bnone\s+(?:is|are|was|were)\s+missing\b|\bnot missing\b|"
    r"\bnot\s+a\s+(?:coverage\s+)?gap\b|"
    r"\b(?:which|that)\s+(?:was|were)\s+still\s+(?:open|to do|missing)\b|"
    r"\bno\s+(?:longer|more)\s+(?:missing|deferred|untested|open|pending|needed)\b|"
    r"\bnothing\s+(?:is\s+)?(?:left|missing|open|deferred|untested)\b|"
    r"\b(?:was|were|had been|has been|previously|originally|used to be)\s+(?:still\s+)?"
    r"(?:missing|broken|untested|deferred|unsupported|unimplemented|not implemented|"
    r"not tested|not supported|open)\b[^.]{0,120}\b"
    r"(?:now|fixed|added|implemented|tested|supported|works?|resolved|done|patched|restored)\b|"
    r"\b(?:was|were)\s+(?:missing|broken|untested|deferred|unsupported)\b[^.]{0,80}\bnow\b|"
    r"\b(?:missing|untested|deferred|broken)\b[^.]{0,80}\b"
    r"(?:was|were|is|are|has been|have been)\s+"
    r"(?:fixed|added|implemented|tested|supported|resolved|restored)\b|"
    r"\bnow\s+(?:includes?|added|fixed|implemented|tested|supported|covered|working)\b|"
    r"\bfixed\s+(?:by|in|with|it|that|the)\b|\bresolved\s+(?:by|in|with)\b",
    re.IGNORECASE)
OTHER = re.compile(
    r"\?\W*$|\bstill needs? (?:your|you to)\b|\bfalse alarms?\b|"
    r"\bwaiting (?:for|on) (?:your|you|the user)\b|\bneed(?:s)? (?:your|you to)\b|"
    r"\byour (?:answer|call|decision|approval|go-ahead)\b|"
    r"\bstill need (?:to know|to ask|your|you)\b|"
    r"\bonce you (?:say|confirm|tell|decide|answer|approve)\b|"
    r"\blet me know (?:if|whether|what|how)\b|"
    r"\b(?:click|press)\s+(?:Deny|Allow|Accept|OK|Cancel)\b|"
    r"\b(?:issue|issues|pr|pull request)\s+#?\d+\b|"
    r"\bstill open\b[^.]{0,40}\b(?:no game running|window|dialog)\b|"
    r"\b(?:window|dialog|app)\b[^.]{0,40}\bstill open\b|"
    r"\bnot yet a problem\b|\bruled out\b|\b(?:are|is|were|was)\s+listed\b|"
    r"^list of\b|\bstill to (?:do|check)\s+(?:after that|later)\b|"
    r"\bif\s+[^.]{0,40}\bstill\s+(?:missing|open)\b|"
    r"\byou\s+(?:haven't|have not|didn't|did not|don't|do not)\b[^.]{0,50}\byet\b|"
    r"\bstill being (?:written|built|worked on|implemented|prepared|tested)\b|"
    r"\b(?:isn't|is not|aren't|are not|wasn't|was not|weren't|were not)\s+"
    r"(?:built|ready|loaded|written|mapped)\s+yet\b|"
    r"\b(?:written|flushed|executed|loaded|built|mapped|replayed)\b[^.]{0,30}\byet\b|"
    r"\bnot yet (?:executed|loaded|built|written|flushed|mapped|ready)\b|"
    r"\b(?:running|current) (?:emulator|build|binary)\b[^.]{0,40}\byet\b|"
    r"\b(?:hasn't|has not) shown\b|\bhaven't started any(?:thing)? yet\b|"
    r"\b(?:isn't|is not|aren't|are not)\s+(?:a\s+)?fair comparison yet\b|"
    r"\b(?:helper|child|delegate|delegated task|subagent|background (?:task|job|agent))\b"
    r"[^.]{0,50}\b(?:is |are |still )?(?:running|working|in progress)\b|"
    r"\bstill running in (?:a |the )?(?:helper|background|child|delegate|lane)\b|"
    r"\bin the background\b|\bwhile (?:that|it) (?:runs|is running)\b|"
    r"\bno (?:tests?|changes?|follow[- ]?up) needed\b", re.IGNORECASE)
LINE_HELPER = re.compile(
    r"\b(?:once|when|after|until)\s+(?:[A-Z][A-Za-z0-9_-]*|the helper|the child|"
    r"the delegate|the subagent|the task)\s+(?:finishes|completes|is done)\b", re.IGNORECASE)
USER_DECISION = re.compile(
    r"\b(?:not|never|nothing|[A-Za-z]+n't)\b[^.|,;]{0,60}\b(?:committed|pushed|merged)\b(?:[^.|,;]{0,20}\byet\b)?|"
    r"\bwouldn't\b[^.|,;]{0,60}\byet\b", re.IGNORECASE)
GAP_INTRO = (
    "Your final answer names gaps, and no todo item was added or edited since the snapshot. "
    "Add each real gap with: python3 -I tools/todo.py add --module <path> --priority <A|B|C> \"...\""
)
GAP_COMMANDS = (
    "Update an existing item with python3 -I tools/todo.py edit <id> \"...\"; "
    "close finished work with python3 -I tools/todo.py done <id>."
)
GAP_NOTE = (
    "If an item already covers a gap, name its id instead. Do not invent items just to satisfy "
    "this check. If the task forbids editing files, name the gap in your report rather than write it."
)
FINISHED_INTRO = (
    "Open todo items touch files you changed: close with python3 -I tools/todo.py done <id>, "
    "edit <id> \"...\" to say what is left, or leave it if the change was unrelated."
)
NO_REPEAT_NOTE = (
    "Do not repeat your answer: the user already has it. After the to-do change, reply with one or "
    "two short sentences that say only what you recorded or corrected."
)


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
            timeout=5,
        )
    except (OSError, subprocess.SubprocessError) as error:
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
    for pattern in ("*.json", "*.lock"):
        try:
            entries = list(directory.glob(pattern))
        except OSError:
            continue
        for entry in entries:
            try:
                if entry.stat().st_mtime < cutoff:
                    entry.unlink()
            except OSError:
                pass


def default_state():
    return {
        "snapshot": None,
        "snapshot_from_stop": False,
        "edited": {},
        "seen": [],
        "told": [],
    }


def load_state(session_id):
    target = state_file(session_id)
    try:
        data = json.loads(target.read_text(encoding="utf-8"))
    except (OSError, ValueError, UnicodeDecodeError):
        return default_state()
    if not isinstance(data, dict):
        return default_state()
    snapshot = None
    raw_snapshot = data.get("snapshot")
    if isinstance(raw_snapshot, dict):
        items = raw_snapshot.get("items")
        head = raw_snapshot.get("head")
        if isinstance(items, dict) and all(
                isinstance(key, str) and isinstance(value, str) for key, value in items.items()):
            if isinstance(head, str) or head is None:
                snapshot = {"items": dict(items), "head": head}
    edited = {}
    raw_edited = data.get("edited")
    if isinstance(raw_edited, dict):
        for key, stamp in raw_edited.items():
            if isinstance(key, str) and key and isinstance(stamp, (int, float)) \
                    and not isinstance(stamp, bool):
                edited[key] = float(stamp)
    elif isinstance(raw_edited, list):
        for key in raw_edited:
            if isinstance(key, str) and key:
                edited[key] = time.time()
    seen = []
    raw_seen = data.get("seen")
    if isinstance(raw_seen, list):
        seen = [item for item in raw_seen if isinstance(item, str)]
    told = []
    raw_told = data.get("told")
    if isinstance(raw_told, list):
        told = [item for item in raw_told if isinstance(item, str)]
    return {
        "snapshot": snapshot,
        "snapshot_from_stop": bool(data.get("snapshot_from_stop", False)),
        "edited": edited,
        "seen": seen,
        "told": told,
    }


def save_state(session_id, state):
    directory = state_directory()
    directory.mkdir(parents=True, exist_ok=True)
    prune_state(directory)
    target = state_file(session_id)
    temporary = target.with_name(f".{target.name}.{os.getpid()}.tmp")
    try:
        temporary.write_text(json.dumps(state, ensure_ascii=False), encoding="utf-8")
        os.replace(temporary, target)
    finally:
        if temporary.exists():
            try:
                temporary.unlink()
            except OSError:
                pass


def update_state(session_id, updater):
    directory = state_directory()
    directory.mkdir(parents=True, exist_ok=True)
    lock_path = state_file(session_id).with_suffix(".lock")
    handle = None
    try:
        handle = open(lock_path, "a+", encoding="utf-8")
        if fcntl is not None:
            try:
                fcntl.flock(handle.fileno(), fcntl.LOCK_EX)
            except OSError:
                pass
    except OSError:
        handle = None
    try:
        state = load_state(session_id)
        result = updater(state)
        if result is not False:
            save_state(session_id, state)
        return result
    finally:
        if handle is not None:
            if fcntl is not None:
                try:
                    fcntl.flock(handle.fileno(), fcntl.LOCK_UN)
                except OSError:
                    pass
            try:
                handle.close()
            except OSError:
                pass


def is_excluded_dir(name):
    return name in EXCLUDED_DIRS or name.startswith("build")


def todo_files(root):
    root = Path(root).resolve()
    files = []
    root_file = root / "todo.txt"
    if root_file.is_file():
        files.append(root_file)
    for name in ALLOWED_ROOTS:
        start = root / name
        if not start.is_dir():
            continue
        for current, directories, names in os.walk(start, topdown=True, followlinks=False):
            directories[:] = sorted(d for d in directories if not is_excluded_dir(d))
            if "todo.txt" in names:
                path = Path(current) / "todo.txt"
                if path.is_file():
                    files.append(path)
    return files


def snapshot_items(root):
    root = Path(root).resolve()
    grouped = {}
    for path in todo_files(root):
        try:
            text = path.read_text(encoding="utf-8", errors="ignore")
        except OSError:
            continue
        try:
            relative = path.relative_to(root).as_posix()
        except ValueError:
            relative = path.name
        for raw in text.splitlines():
            line = raw.strip()
            if not line:
                continue
            match = ID_TOKEN.search(line)
            if match:
                key = "id:" + match.group(1)
            else:
                digest = hashlib.sha1(f"{relative}\0{line}".encode("utf-8", "replace"))
                key = "line:" + digest.hexdigest()[:16]
            grouped.setdefault(key, []).append(f"{relative}:{line}")
    items = {}
    for key, occurrences in grouped.items():
        payload = "\n".join(sorted(occurrences)).encode("utf-8", "replace")
        items[key] = hashlib.sha1(payload).hexdigest()
    return items


def make_snapshot():
    head = git_output(["rev-parse", "HEAD"])
    return {"items": snapshot_items(ROOT), "head": head}


def item_ids(items):
    return {key[3:] for key in items if key.startswith("id:")}


def committed_paths(old_head):
    try:
        new_head = git_output(["rev-parse", "HEAD"])
        if not old_head or not new_head or old_head == new_head:
            return set()
        if git_run(["merge-base", "--is-ancestor", old_head, new_head]).returncode != 0:
            return set()
        return {
            path for path in git_z_paths(
                ["log", "--format=", "--name-only", "-z", f"{old_head}..{new_head}",
                 "--not", "--remotes"])
            if path
        }
    except RuntimeError:
        return set()


def load_todo_module():
    path = Path(ROOT) / "tools" / "todo.py"
    if not path.is_file():
        return None
    try:
        spec = importlib.util.spec_from_file_location("_eglantine_todo_guard_todo", path)
        if spec is None or spec.loader is None:
            return None
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        return module
    except Exception:
        return None


def items_touching(paths):
    if not paths:
        return []
    module = load_todo_module()
    if module is None:
        return []
    function = getattr(module, "items_touching", None)
    if not callable(function):
        return []
    try:
        result = function(Path(ROOT).resolve(), sorted(set(paths)))
    except Exception:
        return []
    if not isinstance(result, list):
        return []
    return [item for item in result if isinstance(item, dict)]


def plain(text):
    if not isinstance(text, str):
        return ""
    text = text.replace("\u2019", "'").replace("\u2018", "'")
    lines = []
    fence = None
    for line in text.splitlines():
        stripped = line.lstrip()
        match = re.match(r"(`{3,}|~{3,})", stripped)
        if match:
            token = match.group(1)[0]
            if fence is None:
                fence = token
            elif token == fence:
                fence = None
            continue
        if fence is not None:
            continue
        if stripped.startswith(">") or re.match(r"^#{1,6}\s", stripped):
            continue
        lines.append(line)
    text = "\n".join(lines)
    text = re.sub(r'"[^"\n]{0,160}"', " ", text)
    text = re.sub(r"\[([^\]]*)\]\([^)]*\)", r"\1", text)
    return re.sub(r"[*`]", "", text)


def sentence_key(sentence):
    normalized = re.sub(r"\W+", " ", sentence.lower()).strip()
    return hashlib.sha1(normalized.encode("utf-8")).hexdigest()[:16]


def names_item_or_list(sentence, existing_ids):
    if TODO_FILE_NAME.search(sentence):
        return True
    for match in ITEM_ID.finditer(sentence):
        if match.group(1) in existing_ids:
            return True
    return False


def split_sentences(line):
    parts = []
    for part in re.split(r"(?<=[.!?:])\s+", line):
        if parts and parts[-1].endswith(":") and len(parts[-1].split()) <= 6 \
                and GAP.search(parts[-1]):
            parts[-1] += " " + part
        else:
            parts.append(part)
    return parts


def detect_gaps(text, existing_ids=()):
    existing = set(existing_ids)
    found = []
    seen = set()
    lines = plain(text).splitlines()
    gap_table = False
    for index, line in enumerate(lines):
        row = line.lstrip().startswith("|")
        if not row:
            gap_table = False
        elif re.fullmatch(r"[\s|:-]+", line):
            continue
        elif index + 1 < len(lines) and re.fullmatch(r"\s*\|[\s|:-]+", lines[index + 1]):
            gap_table = bool(GAP.search(line))
            continue
        if LINE_HELPER.search(line):
            continue
        parts = [line] if row else split_sentences(line)
        for part in parts:
            part = part.strip(" -|").strip()
            if not part:
                continue
            key = sentence_key(part)
            if key in seen:
                continue
            if OTHER.search(part) or part.endswith(":"):
                continue
            if names_item_or_list(part, existing):
                continue
            cleaned = USER_DECISION.sub(" ", SOLVED.sub(" ", part))
            if not (gap_table or GAP.search(cleaned)):
                continue
            words = re.findall(r"[A-Za-z0-9']+", part)
            minimum = 3 if row else 5
            if len(words) < minimum:
                continue
            seen.add(key)
            found.append(part)
    return found


def clamp_line(text):
    value = str(text).replace("\r\n", " ").replace("\n", " ").replace("\r", " ")
    if len(value) > MAX_LINE_CHARS:
        value = value[:MAX_LINE_CHARS - 3] + "..."
    return value


def format_item(item):
    identifier = str(item.get("id") or "")
    text = str(item.get("text") or "")
    matched = item.get("matched")
    if isinstance(matched, (list, tuple)):
        matched_text = ", ".join(str(value) for value in matched)
    elif matched:
        matched_text = str(matched)
    else:
        matched_text = ""
    suffix = f" [{matched_text}]" if matched_text else ""
    return f"- id:{identifier}: {text}{suffix}"


def build_reason(gap_lines, finished_items, omitted=0):
    lines = []
    if gap_lines:
        lines.append(GAP_INTRO)
        lines.append(GAP_COMMANDS)
        lines.append(GAP_NOTE)
        lines.append("Gaps:")
        for sentence in gap_lines:
            lines.append(f"- {sentence}")
    if finished_items:
        lines.append(FINISHED_INTRO)
        lines.append("Items:")
        for item in finished_items:
            lines.append(format_item(item))
    if omitted > 0:
        lines.append(f"... and {omitted} more not shown.")
    lines.append(NO_REPEAT_NOTE)
    return "\n".join(clamp_line(line) for line in lines)


def input_field(tool_input, names):
    payload = tool_input
    if isinstance(tool_input, str):
        try:
            payload = json.loads(tool_input)
        except ValueError:
            return None
    if not isinstance(payload, dict):
        return None
    for name in names:
        value = payload.get(name)
        if isinstance(value, str) and value:
            return value
    return None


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
        return resolved.relative_to(Path(ROOT).resolve()).as_posix()
    except ValueError:
        return None


def handle_post_tool_use(session_id, event):
    tool = event.get("tool_name")
    if not isinstance(tool, str):
        tool = event.get("toolName")
    if tool not in EDIT_TOOLS:
        return 0
    raw_path = input_field(
        event.get("tool_input"),
        ("file_path", "filePath", "path", "notebook_path", "notebookPath"))
    path = normalize_tool_path(raw_path, event)
    if path is None:
        return 0

    def apply(state):
        state["edited"][path] = time.time()
        return True

    update_state(session_id, apply)
    return 0


def handle_user_prompt(session_id):
    def apply(state):
        if state.get("snapshot") is not None and state.get("snapshot_from_stop"):
            state["snapshot_from_stop"] = False
            return True
        state["snapshot"] = make_snapshot()
        state["snapshot_from_stop"] = False
        return True

    update_state(session_id, apply)
    return 0


def transcript_answer(path):
    if not isinstance(path, str) or not path:
        return ""
    try:
        target = Path(path)
        if not target.is_file():
            return ""
        size = target.stat().st_size
        with target.open("rb") as handle:
            if size > 2_000_000:
                handle.seek(size - 2_000_000)
            data = handle.read().decode("utf-8", "ignore")
    except OSError:
        return ""
    lines = data.splitlines()
    if size > 2_000_000 and lines:
        lines = lines[1:]
    for line in reversed(lines):
        try:
            entry = json.loads(line)
        except ValueError:
            continue
        if not isinstance(entry, dict) or entry.get("type") != "assistant":
            continue
        message = entry.get("message")
        if not isinstance(message, dict):
            continue
        content = message.get("content")
        texts = []
        if isinstance(content, str):
            texts = [content]
        elif isinstance(content, list):
            for block in content:
                if isinstance(block, dict) and block.get("type") == "text" \
                        and isinstance(block.get("text"), str):
                    texts.append(block["text"])
        if texts:
            return "\n".join(texts)
    return ""


def handle_stop(session_id, event):
    if event.get("stop_hook_active"):
        def apply_active(state):
            state["snapshot"] = make_snapshot()
            state["snapshot_from_stop"] = True
            return True

        update_state(session_id, apply_active)
        return 0
    answer = event.get("last_assistant_message")
    if not isinstance(answer, str) or not answer.strip():
        answer = transcript_answer(event.get("transcript_path"))
    outcome = {}

    def apply(state):
        current_snapshot = make_snapshot()
        old_snapshot = state.get("snapshot")
        has_baseline = isinstance(old_snapshot, dict) \
            and isinstance(old_snapshot.get("items"), dict)
        old_items = old_snapshot["items"] if has_baseline else {}
        new_items = current_snapshot["items"]
        if has_baseline:
            changed_keys = {
                key for key in set(old_items) | set(new_items)
                if old_items.get(key) != new_items.get(key)
            }
            todo_changed = any(
                key not in old_items or old_items.get(key) != fingerprint
                for key, fingerprint in new_items.items())
        else:
            changed_keys = set()
            todo_changed = False
        edited_ids = {key[3:] for key in changed_keys if key.startswith("id:")}
        seen = {value for value in state.get("seen", []) if isinstance(value, str)}
        existing_ids = item_ids(old_items) | item_ids(new_items)
        detected = detect_gaps(answer, existing_ids) if answer else []
        new_gaps = []
        for sentence in detected:
            key = sentence_key(sentence)
            if key in seen:
                continue
            seen.add(key)
            new_gaps.append(sentence)
        state["seen"] = sorted(seen)
        paths = set()
        if isinstance(state.get("edited"), dict):
            paths.update(key for key in state["edited"] if isinstance(key, str) and key)
        if isinstance(old_snapshot, dict) and isinstance(old_snapshot.get("head"), str):
            paths.update(committed_paths(old_snapshot["head"]))
        touched = items_touching(sorted(paths)) if paths else []
        told = {value for value in state.get("told", []) if isinstance(value, str)}
        finished = []
        listed = set()
        for item in touched:
            identifier = item.get("id")
            if not isinstance(identifier, str) or not identifier or identifier in listed:
                continue
            if identifier in told or identifier in edited_ids:
                continue
            finished.append(item)
            listed.add(identifier)
        gap_lines = new_gaps if not todo_changed else []
        payload = None
        if gap_lines or finished:
            chosen_gaps = gap_lines[:MAX_ITEMS]
            remaining = max(0, MAX_ITEMS - len(chosen_gaps))
            chosen_finished = finished[:remaining]
            for item in chosen_finished:
                told.add(item["id"])
            state["told"] = sorted(told)
            omitted = len(gap_lines) + len(finished) - len(chosen_gaps) - len(chosen_finished)
            reason = build_reason(chosen_gaps, chosen_finished, omitted)
            payload = {"decision": "block", "reason": reason}
        state["snapshot"] = current_snapshot
        state["snapshot_from_stop"] = True
        outcome["payload"] = payload
        return True

    update_state(session_id, apply)
    payload = outcome.get("payload")
    if payload:
        print(json.dumps(payload, ensure_ascii=False))
    return 0


def hook_event(event):
    session_id = event.get("session_id", "")
    if not isinstance(session_id, str):
        session_id = "" if session_id is None else str(session_id)
    name = event.get("hook_event_name")
    if not isinstance(name, str):
        name = event.get("hookEventName")
    if name == "UserPromptSubmit":
        return handle_user_prompt(session_id)
    if name == "PostToolUse":
        return handle_post_tool_use(session_id, event)
    if name == "Stop":
        return handle_stop(session_id, event)
    return 0


def staged_command():
    try:
        paths = git_z_paths(["diff", "--cached", "--name-only", "-z", "--diff-filter=ACMR"])
        if not paths:
            return 0
        items = items_touching(paths)
        if not items:
            return 0
        print("todo-guard: open todo items touch the staged files (not blocking). "
              "Close finished ones with `python3 -I tools/todo.py done <id>` "
              "or update with `edit`:")
        for item in items[:MAX_ITEMS]:
            print(clamp_line(format_item(item)))
        if len(items) > MAX_ITEMS:
            print(f"... and {len(items) - MAX_ITEMS} more")
    except Exception:
        return 0
    return 0


def text_command(source):
    try:
        if source == "-":
            text = sys.stdin.read()
        else:
            text = Path(source).read_text(encoding="utf-8", errors="replace")
    except OSError as error:
        print(f"todo-guard: {error}", file=sys.stderr)
        return 1
    ids = item_ids(snapshot_items(ROOT))
    for sentence in detect_gaps(text, ids):
        print(sentence)
    return 0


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
    command = arguments[0]
    if command == "hook":
        try:
            event = read_event()
            if event is None:
                return 0
            return hook_event(event)
        except Exception as error:
            print(f"todo-guard: {error}", file=sys.stderr)
            return 0
    if command == "staged":
        try:
            return staged_command()
        except Exception:
            return 0
    if command == "text":
        if len(arguments) < 2:
            print("todo-guard: text needs a file or -", file=sys.stderr)
            return 2
        try:
            return text_command(arguments[1])
        except Exception as error:
            print(f"todo-guard: {error}", file=sys.stderr)
            return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
