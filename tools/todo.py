#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

"""Module-local todo.txt files mirrored into the root todo.txt overview."""

import argparse
from contextlib import contextmanager
import datetime
import importlib.util
import json
import os
from pathlib import Path
import posixpath
import re
import stat
import subprocess
import sys
import tempfile
import time

try:
    import fcntl
except ImportError:
    fcntl = None

try:
    import msvcrt
except ImportError:
    msvcrt = None

ALLOWED_ROOTS = ("src", "tools", "docs", "dist", "hooks", ".github", ".claude",
                 "CMakeModules")
EXCLUDED_DIRS = {"externals", ".cache", "node_modules", ".git"}
STATE_SUBDIR = "eglantine-todo"
BACKUP_SUBDIR = "backup"
MAX_BACKUPS = 30
RETRY_LIMIT = 5
DATE_RE = re.compile(r"^\d{4}-\d{2}-\d{2}$")
ID_RE = re.compile(r"^id:(\S+)$")
PRI_RE = re.compile(r"^pri:([A-Z])$")
OPEN_PRI_RE = re.compile(r"^\(([A-Z])\)[ \t]+")
DONE_RE = re.compile(r"^x[ \t]+")
PRIORITY_RANK = {"A": 0, "B": 1, "C": 2, None: 3}
PROJECT_RE = re.compile(r"(?:^|\s)\+(\S+)")
CONTEXT_RE = re.compile(r"(?:^|\s)@(\S+)")
MOD_RE = re.compile(r"(?:^|[ \t])mod:(?=\S)")
AT_RE = re.compile(r"(?:^|[ \t])at:(?=\S)")
AT_TOKEN_RE = re.compile(r"(?<!\S)at:(\S+)")
TRAILING_TAG_RE = re.compile(r"[ \t]+(?=\w+:\S|[+@]\S)")
MODULES_REL = "tools/modules.json"
_clock = datetime.date.today
_MODULES_HELPER = None


class TodoError(Exception):
    """User-facing todo tool error."""


class RetryTransaction(Exception):
    """A file changed while a transaction was being planned."""


def set_clock(function):
    """Set the callable that returns today's date as YYYY-MM-DD."""
    global _clock
    _clock = function


def today():
    """Return today's date as YYYY-MM-DD, honoring the injected clock."""
    override = os.environ.get("EGLANTINE_TODO_TODAY")
    if override:
        return override
    value = _clock()
    return value if isinstance(value, str) else value.isoformat()


class Line:
    """One line of a todo.txt file with its exact line ending."""

    __slots__ = ("text", "ending")

    def __init__(self, text, ending=""):
        self.text = text
        self.ending = ending


class TextFile:
    """A UTF-8 text file preserving every line's bytes and ending."""

    def __init__(self, path, lines, original, exists, mode, newline):
        self.path = path
        self.lines = lines
        self.original = original
        self.exists = exists
        self.mode = mode
        self.newline = newline

    def serialize(self):
        return "".join(line.text + line.ending for line in self.lines).encode("utf-8")

    def changed(self):
        if not self.exists:
            return bool(self.lines)
        return self.serialize() != self.original


def decode_lines(data):
    text = data.decode("utf-8")
    lines = []
    index = 0
    length = len(text)
    while index < length:
        newline_at = text.find("\n", index)
        if newline_at == -1:
            lines.append(Line(text[index:], ""))
            break
        segment = text[index:newline_at]
        if segment.endswith("\r"):
            lines.append(Line(segment[:-1], "\r\n"))
        else:
            lines.append(Line(segment, "\n"))
        index = newline_at + 1
    return lines


def default_newline(lines):
    counts = {}
    for line in lines:
        if line.ending:
            counts[line.ending] = counts.get(line.ending, 0) + 1
    if not counts:
        return "\n"
    return max(counts.items(), key=lambda item: (item[1], item[0] == "\r\n"))[0]


def read_text_file(path):
    path = Path(path)
    if path.exists():
        try:
            data = path.read_bytes()
        except OSError as error:
            raise TodoError(f"cannot read {path}: {error}") from error
        try:
            lines = decode_lines(data)
        except UnicodeDecodeError as error:
            raise TodoError(f"{path}: invalid UTF-8; refusing to write") from error
        mode = stat.S_IMODE(path.stat().st_mode)
        return TextFile(path, lines, data, True, mode, default_newline(lines))
    return TextFile(path, [], None, False, None, "\n")


def file_mode(path):
    if path.exists():
        return stat.S_IMODE(path.stat().st_mode)
    mask = os.umask(0)
    os.umask(mask)
    return 0o666 & ~mask


def run_git(root, arguments):
    result = subprocess.run(["git", *arguments], cwd=str(root), capture_output=True,
                            text=True, shell=False)
    return result


def repo_root_from(path):
    result = run_git(path, ["rev-parse", "--show-toplevel"])
    if result.returncode == 0 and result.stdout.strip():
        return Path(result.stdout.strip()).resolve()
    return Path(path).resolve()


def state_layout(root):
    root = Path(root).resolve()
    result = run_git(root, ["rev-parse", "--git-path", f"{STATE_SUBDIR}/state.json"])
    if result.returncode == 0 and result.stdout.strip():
        state_path = Path(result.stdout.strip())
        if not state_path.is_absolute():
            state_path = root / state_path
        state_path = state_path.resolve()
    else:
        state_path = root / ".git" / STATE_SUBDIR / "state.json"
    directory = state_path.parent
    return directory, state_path, directory / "lock", directory / BACKUP_SUBDIR


def load_state(state_path):
    if not state_path.exists():
        return {"version": 1, "items": {}}, None
    data = state_path.read_bytes()
    try:
        parsed = json.loads(data.decode("utf-8"))
    except (UnicodeDecodeError, json.JSONDecodeError) as error:
        raise TodoError(f"{state_path}: unreadable todo state: {error}") from error
    if not isinstance(parsed, dict) or not isinstance(parsed.get("items", {}), dict):
        raise TodoError(f"{state_path}: unreadable todo state")
    parsed.setdefault("version", 1)
    parsed.setdefault("items", {})
    return parsed, data


def state_bytes(state):
    return (json.dumps(state, sort_keys=True, indent=1, ensure_ascii=False) + "\n").encode("utf-8")


def is_excluded_dir(name):
    return name in EXCLUDED_DIRS or name.startswith("build")


def discover_module_dirs(root, base=None):
    root = Path(root).resolve()
    result = []
    if base is None:
        starts = [root / name for name in ALLOWED_ROOTS if (root / name).is_dir()]
        relative_base = None
    else:
        starts = [Path(base)]
        try:
            relative_base = Path(base).resolve().relative_to(root)
        except ValueError:
            relative_base = None
    seen = set()
    for start in starts:
        if not start.is_dir():
            continue
        for current, directories, files in os.walk(start, topdown=True, followlinks=False):
            directories[:] = sorted(d for d in directories if not is_excluded_dir(d))
            current_path = Path(current).resolve()
            if current_path in seen:
                continue
            try:
                relative = current_path.relative_to(root)
            except ValueError:
                continue
            if relative == Path("."):
                continue
            if "todo.txt" in files:
                seen.add(current_path)
                result.append(current_path)
    result.sort(key=lambda p: p.relative_to(root).as_posix())
    return result


def discover_module_files(root):
    root = Path(root).resolve()
    return [(path.relative_to(root).as_posix(), path / "todo.txt")
            for path in discover_module_dirs(root)]


def discover_all_todo_dirs(root):
    root = Path(root).resolve()
    result = []
    for current, directories, files in os.walk(root, topdown=True, followlinks=False):
        directories[:] = sorted(d for d in directories if not is_excluded_dir(d))
        if "todo.txt" not in files:
            continue
        path = Path(current).resolve()
        if path == root:
            continue
        try:
            path.relative_to(root)
        except ValueError:
            continue
        result.append(path)
    result.sort(key=lambda path: path.relative_to(root).as_posix())
    return result


def normalize_module(root, value, base=None):
    root = Path(root).resolve()
    candidate = Path(value)
    if not candidate.is_absolute():
        candidate = (Path(base) if base is not None else root) / candidate
    candidate = candidate.resolve()
    try:
        relative = candidate.relative_to(root)
    except ValueError as error:
        raise TodoError(f"module path outside repository: {value}") from error
    if relative == Path("."):
        return None
    return relative.as_posix()


def resolve_module_argument(root, value):
    root = Path(root).resolve()
    if value in ("root", "."):
        return None
    candidate = Path(value)
    if not candidate.is_absolute():
        candidate = root / candidate
    if candidate.exists() and candidate.is_file():
        candidate = candidate.parent
    elif not candidate.exists():
        if candidate.suffix and candidate.is_file() is False and not candidate.name.endswith("/"):
            candidate = candidate.parent
    candidate = candidate.resolve()
    try:
        relative = candidate.relative_to(root)
    except ValueError as error:
        raise TodoError(f"module path outside repository: {value}") from error
    if relative == Path("."):
        return None
    if not candidate.is_dir():
        raise TodoError(f"module directory does not exist: {value}")
    return relative.as_posix()


def modules_defined(root):
    return (Path(root) / MODULES_REL).is_file()


def modules_helper():
    global _MODULES_HELPER
    if _MODULES_HELPER is None:
        path = Path(__file__).resolve().parent / "modules.py"
        if not path.is_file():
            return None
        spec = importlib.util.spec_from_file_location("eglantine_modules", path)
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
        _MODULES_HELPER = module
    return _MODULES_HELPER


def load_modules_config(root):
    if not modules_defined(root):
        return None
    helper = modules_helper()
    if helper is None:
        raise TodoError("tools/modules.py is missing")
    try:
        return helper.load(root)
    except ValueError as error:
        raise TodoError(str(error)) from error


def find_module_by_name(modules, name):
    for module in modules or []:
        if module.get("name") == name:
            return module
    return None


def module_for_path(root, rel, modules=None):
    if modules is None:
        if not modules_defined(root):
            return None
        modules = load_modules_config(root)
    helper = modules_helper()
    if helper is None:
        return None
    return helper.module_for(root, rel, modules=modules)


def repo_relative_path(root, value, label="path"):
    root = Path(root).resolve()
    raw = str(value).strip()
    if not raw:
        raise TodoError(f"{label} is empty")
    candidate = Path(raw)
    if candidate.is_absolute():
        try:
            relative = candidate.resolve().relative_to(root)
        except (ValueError, OSError) as error:
            raise TodoError(f"{label} outside repository: {value}") from error
        return relative.as_posix()
    text = raw.replace("\\", "/")
    while text.startswith("./"):
        text = text[2:]
    text = text.rstrip("/")
    if not text or text == ".":
        return ""
    cleaned = posixpath.normpath(text)
    if cleaned == ".." or cleaned.startswith("../") or cleaned.startswith("/"):
        raise TodoError(f"{label} outside repository: {value}")
    if cleaned == ".":
        return ""
    return cleaned


def resolve_add_target(root, value, modules):
    if value in ("root", "."):
        return None, None, None
    module = find_module_by_name(modules, value)
    if module is not None:
        return module["home"], module, None
    rel = repo_relative_path(root, value, "module path")
    if not rel:
        return None, None, None
    owner = module_for_path(root, rel, modules=modules)
    if owner is None:
        return None, None, rel
    at_path = rel if rel != owner["home"] else None
    return owner["home"], owner, at_path


def resolve_target_module(root, value, modules):
    if value in ("root", "."):
        return None
    module = find_module_by_name(modules, value)
    if module is not None:
        return module["home"]
    rel = repo_relative_path(root, value, "module path")
    if not rel:
        return None
    owner = module_for_path(root, rel, modules=modules)
    if owner is None:
        return None
    return owner["home"]


def at_tag_paths(text):
    return [match.group(1) for match in AT_TOKEN_RE.finditer(text)]


def strip_at_tags(body):
    tokens = [token for token in body.split() if not token.startswith("at:")]
    return " ".join(tokens)


def add_at_tags(body, paths):
    body = body.strip()
    existing = set(at_tag_paths(body))
    tags = []
    for path in paths:
        if path and path not in existing:
            existing.add(path)
            tags.append(f"at:{path}")
    if not tags:
        return body
    return (body + " " + " ".join(tags)).strip()


def replace_at_tags(body, paths):
    return add_at_tags(strip_at_tags(body), paths)


def text_mentions_path(text, rel):
    if not text or not rel or rel == ".":
        return False
    pattern = re.compile(
        r"(?<![A-Za-z0-9_.\-])" + re.escape(rel)
        + r"(?::\d+)?(?![A-Za-z0-9_/\-]|\.[A-Za-z0-9_])")
    return pattern.search(text) is not None


def path_covered_by_tag(tag, rel):
    tag = tag.replace("\\", "/").rstrip("/")
    if not tag:
        return False
    return rel == tag or rel.startswith(tag + "/")


def at_path_exists(root, tag):
    try:
        rel = repo_relative_path(root, tag, "at path")
    except TodoError:
        return False
    return bool(rel) and (Path(root) / rel).exists()


def split_mod(line):
    match = MOD_RE.search(line)
    if match is None:
        return line, None
    value = line[match.end():]
    trailing = ""
    extra = TRAILING_TAG_RE.search(value)
    if extra is not None:
        trailing = value[extra.start():].rstrip()
        value = value[:extra.start()]
    return line[:match.start()] + trailing, value.strip()


def remove_token(line, prefix):
    pattern = re.compile(r"(?<!\S)" + re.escape(prefix) + r"\S+")
    match = pattern.search(line)
    if match is None:
        return line, None
    value = match.group(0)[len(prefix):]
    before = line[:match.start()]
    after = line[match.end():]
    if after[:1] in (" ", "\t"):
        after = after[1:]
    elif before[-1:] in (" ", "\t"):
        before = before[:-1]
    return before + after, value


def append_token(line, token):
    if not line:
        return token
    return f"{line} {token}"


def parse_item_line(line):
    done = bool(DONE_RE.match(line))
    rest = line
    priority = None
    if done:
        rest = DONE_RE.sub("", rest, count=1)
    else:
        match = OPEN_PRI_RE.match(rest)
        if match:
            priority = match.group(1)
            rest = rest[match.end():]
    tokens = rest.split()
    done_date = None
    created_date = None
    if done:
        if tokens and DATE_RE.match(tokens[0]):
            done_date = tokens.pop(0)
        if tokens and DATE_RE.match(tokens[0]):
            created_date = tokens.pop(0)
    else:
        if tokens and DATE_RE.match(tokens[0]):
            created_date = tokens.pop(0)
    body = []
    identifier = None
    pri = None
    for token in tokens:
        id_match = ID_RE.match(token)
        if id_match:
            identifier = id_match.group(1)
            continue
        pri_match = PRI_RE.match(token)
        if pri_match and done:
            pri = pri_match.group(1)
            continue
        body.append(token)
    if done:
        priority = pri
    return {
        "done": done,
        "done_date": done_date,
        "created_date": created_date,
        "priority": priority,
        "pri": pri,
        "body": " ".join(body),
        "id": identifier,
        "tokens": tokens,
    }


def project_list(body):
    return PROJECT_RE.findall(body)


def context_list(body):
    return CONTEXT_RE.findall(body)


def compose_open(priority, created_date, body, identifier):
    parts = []
    if priority:
        parts.append(f"({priority})")
    if created_date:
        parts.append(created_date)
    if body:
        parts.append(body)
    if identifier:
        parts.append(f"id:{identifier}")
    return " ".join(parts)


def compose_done(done_date, created_date, body, pri, identifier):
    parts = ["x", done_date]
    if created_date:
        parts.append(created_date)
    if body:
        parts.append(body)
    if identifier:
        parts.append(f"id:{identifier}")
    if pri:
        parts.append(f"pri:{pri}")
    return " ".join(parts)


def sanitize_base(module):
    name = module.rstrip("/").split("/")[-1]
    cleaned = re.sub(r"[^A-Za-z0-9_.-]+", "-", name).strip("-")
    return cleaned or "module"


def collect_all_ids(root, state, extra_files=()):
    root = Path(root).resolve()
    identifiers = set(state.get("items", {}).keys())
    paths = []
    root_file = root / "todo.txt"
    if root_file.exists():
        paths.append(root_file)
    paths.extend(path for _, path in discover_module_files(root))
    paths.extend(extra_files)
    seen = set()
    token = re.compile(r"(?:^|\s)id:(\S+)")
    for path in paths:
        path = Path(path).resolve()
        if path in seen:
            continue
        seen.add(path)
        try:
            text = path.read_text(encoding="utf-8", errors="ignore")
        except OSError:
            continue
        for line in text.splitlines():
            for match in token.finditer(split_mod(line)[0]):
                identifiers.add(match.group(1))
    return identifiers


def allocate_id(module, used):
    base = sanitize_base(module)
    number = 1
    while f"{base}-{number}" in used:
        number += 1
    identifier = f"{base}-{number}"
    used.add(identifier)
    return identifier


def append_line(file, text, newline=None):
    ending = newline if newline is not None else file.newline
    if not file.lines:
        file.lines.append(Line(text, "\n" if not file.exists else ending))
        return file.lines[-1]
    last = file.lines[-1]
    if last.ending == "":
        last.ending = ending
        line = Line(text, "")
    else:
        line = Line(text, ending or "\n")
    file.lines.append(line)
    return line


def root_parse(text):
    logical, moddir = split_mod(text)
    parsed = parse_item_line(logical)
    return logical, moddir, parsed


def root_open_positions(file):
    entries = []
    for index, line in enumerate(file.lines):
        if not line.text.strip():
            continue
        _, moddir, parsed = root_parse(line.text)
        if parsed["done"]:
            continue
        entries.append((index, parsed["priority"]))
    return entries


def root_insertion_index(file, priority, done=False):
    entries = root_open_positions(file)
    if done:
        return len(file.lines)
    target = priority if priority in ("A", "B", "C") else None
    same = [index for index, pri in entries if pri == target]
    if same:
        return same[-1] + 1
    target_rank = PRIORITY_RANK[target]
    for index, pri in entries:
        if PRIORITY_RANK[pri] > target_rank:
            return index
    if entries:
        return entries[-1][0] + 1
    return len(file.lines)


def insert_root_line(file, text, priority, done=False):
    index = root_insertion_index(file, priority, done=done)
    ending = file.newline or "\n"
    if index >= len(file.lines):
        if file.lines:
            last = file.lines[-1]
            if last.ending == "":
                last.ending = ending
                file.lines.append(Line(text, ""))
                return file.lines[-1]
            file.lines.append(Line(text, ending))
            return file.lines[-1]
        file.lines.append(Line(text, ending if file.exists else "\n"))
        return file.lines[-1]
    file.lines.insert(index, Line(text, ending))
    return file.lines[index]


def backup_key(path, root):
    try:
        relative = Path(path).resolve().relative_to(Path(root).resolve()).as_posix()
    except ValueError:
        relative = Path(path).name
    if relative == "todo.txt":
        return "todo.txt"
    return relative.replace("/", "__")


def create_backup(path, root, backup_dir):
    if not path.exists():
        return
    backup_dir.mkdir(parents=True, exist_ok=True)
    key = backup_key(path, root)
    stamp = f"{time.time_ns():020d}"
    existing = sorted(backup_dir.glob(f"{key}.*.bak"))
    counter = 0
    candidate = backup_dir / f"{key}.{stamp}.{os.getpid()}.{counter}.bak"
    while candidate.exists():
        counter += 1
        candidate = backup_dir / f"{key}.{stamp}.{os.getpid()}.{counter}.bak"
    candidate.write_bytes(path.read_bytes())
    backups = sorted(backup_dir.glob(f"{key}.*.bak"), key=lambda p: p.name)
    while len(backups) > MAX_BACKUPS:
        try:
            backups.pop(0).unlink()
        except OSError:
            break


def prepare_temp(path, data, mode):
    path = Path(path)
    path.parent.mkdir(parents=True, exist_ok=True)
    descriptor, temporary = tempfile.mkstemp(dir=str(path.parent), prefix=f".{path.name}.",
                                               suffix=".tmp")
    try:
        with os.fdopen(descriptor, "wb") as handle:
            handle.write(data)
            handle.flush()
            os.fsync(handle.fileno())
        os.chmod(temporary, mode)
        return temporary
    except BaseException:
        try:
            os.unlink(temporary)
        except OSError:
            pass
        raise


def atomic_write(path, data, mode):
    path = Path(path)
    temporary = prepare_temp(path, data, mode)
    try:
        os.replace(temporary, path)
    except BaseException:
        try:
            os.unlink(temporary)
        except OSError:
            pass
        raise


@contextmanager
def repo_lock(lock_path):
    lock_path.parent.mkdir(parents=True, exist_ok=True)
    handle = open(lock_path, "a+")
    try:
        if fcntl is not None:
            fcntl.flock(handle.fileno(), fcntl.LOCK_EX)
        elif msvcrt is not None:
            handle.seek(0)
            msvcrt.locking(handle.fileno(), msvcrt.LK_LOCK, 1)
        yield
    finally:
        try:
            if fcntl is not None:
                fcntl.flock(handle.fileno(), fcntl.LOCK_UN)
            elif msvcrt is not None:
                handle.seek(0)
                msvcrt.locking(handle.fileno(), msvcrt.LK_UNLCK, 1)
        finally:
            handle.close()


def snapshot_bytes(path):
    path = Path(path)
    if not path.exists():
        return None
    try:
        return path.read_bytes()
    except OSError:
        return None


class View:
    """Loaded root file, module files and state for one transaction."""

    def __init__(self, root, state_path):
        self.root = Path(root).resolve()
        self.root_file = read_text_file(self.root / "todo.txt")
        self.state_path = Path(state_path)
        self.state, self.state_original = load_state(self.state_path)
        self.module_files = {}
        self.module_order = []

    def ensure_module(self, module):
        if module not in self.module_files:
            path = self.root / module / "todo.txt"
            self.module_files[module] = read_text_file(path)
            self.module_order.append(module)
        return self.module_files[module]

    def snapshots(self):
        result = {self.root_file.path: self.root_file.original}
        for path in self.module_files.values():
            result[path.path] = path.original
        result[self.state_path] = self.state_original
        return result


class SyncReport:
    """Result of one in-memory sync pass."""

    def __init__(self):
        self.conflicts = {}
        self.missing = []
        self.touched = set()
        self.problems = []
        self.new_ids = set()

    def has_issue(self):
        return bool(self.conflicts or self.missing or self.problems)


def validate_module_dir(root, module):
    if not module or not module.strip():
        raise TodoError("mod: names a missing directory")
    path = (Path(root) / module).resolve()
    try:
        path.relative_to(Path(root).resolve())
    except ValueError as error:
        raise TodoError(f"module path outside repository: {module}") from error
    if not path.is_dir():
        raise TodoError(f"mod:{module} names a missing directory")
    return path


def collect_occurrences(view, affected):
    root_lines = view.root_file.lines
    root_mirrors = {}
    root_only_ids = {}
    pending_root = []
    for line in root_lines:
        if not line.text.strip():
            continue
        logical, moddir = split_mod(line.text)
        if moddir is None:
            parsed = parse_item_line(line.text)
            if parsed["id"]:
                root_only_ids.setdefault(parsed["id"], []).append(line)
            continue
        if affected is not None and moddir not in affected:
            continue
        parsed = parse_item_line(logical)
        if parsed["id"]:
            root_mirrors.setdefault(parsed["id"], []).append((line, logical, moddir, parsed))
        else:
            pending_root.append((line, logical, moddir, parsed))
    module_lines = {}
    pending_module = []
    for module in view.module_order:
        if affected is not None and module not in affected:
            continue
        for line in view.module_files[module].lines:
            if not line.text.strip():
                continue
            parsed = parse_item_line(line.text)
            if parsed["id"]:
                module_lines.setdefault(parsed["id"], []).append((module, line, line.text, parsed))
            else:
                pending_module.append((module, line, parsed))
    return root_mirrors, root_only_ids, pending_root, module_lines, pending_module


def validate_unique_ids(root_mirrors, root_only_ids, module_lines):
    duplicates = []
    for identifier, entries in root_mirrors.items():
        if len(entries) > 1:
            duplicates.append(identifier)
        if identifier in root_only_ids:
            duplicates.append(identifier)
    for identifier, entries in root_only_ids.items():
        if len(entries) > 1:
            duplicates.append(identifier)
    for identifier, entries in module_lines.items():
        if len(entries) > 1 or len({item[0] for item in entries}) > 1:
            duplicates.append(identifier)
        if identifier in root_only_ids:
            duplicates.append(identifier)
    unique = sorted(set(duplicates))
    if unique:
        raise TodoError("duplicate ids: " + ", ".join(unique))


def sync_view(view, affected=None):
    report = SyncReport()
    if affected is not None:
        affected = set(affected)

    root_lines = view.root_file.lines
    for line in root_lines:
        if not line.text.strip():
            continue
        _, moddir = split_mod(line.text)
        if moddir is not None and (affected is None or moddir in affected):
            validate_module_dir(view.root, moddir)
    for module in set(affected or ()):
        validate_module_dir(view.root, module)
    if affected is not None:
        for module in list(affected):
            if module not in view.module_files and (view.root / module / "todo.txt").exists():
                view.ensure_module(module)

    if affected is None:
        for module_path in discover_module_dirs(view.root):
            view.ensure_module(module_path.relative_to(view.root).as_posix())
    else:
        for module in list(affected):
            if module not in view.module_files and (view.root / module / "todo.txt").exists():
                view.ensure_module(module)

    root_mirrors, root_only_ids, pending_root, module_lines, pending_module = collect_occurrences(
        view, affected)
    validate_unique_ids(root_mirrors, root_only_ids, module_lines)

    used_ids = collect_all_ids(view.root, view.state,
                               [file.path for file in view.module_files.values()])

    for module, line, parsed in pending_module:
        module_file = view.ensure_module(module)
        identifier = allocate_id(module, used_ids)
        new_text = append_token(line.text, f"id:{identifier}")
        line.text = new_text
        report.new_ids.add(identifier)
        report.touched.add(identifier)
        module_lines.setdefault(identifier, []).append(
            (module, line, new_text, parse_item_line(new_text)))

    for line, logical, moddir, parsed in pending_root:
        validate_module_dir(view.root, moddir)
        module_file = view.ensure_module(moddir)
        identifier = allocate_id(moddir, used_ids)
        new_logical = append_token(logical, f"id:{identifier}")
        line.text = new_logical + " mod:" + moddir
        module_line = append_line(module_file, new_logical)
        report.new_ids.add(identifier)
        report.touched.add(identifier)
        module_lines.setdefault(identifier, []).append(
            (moddir, module_line, new_logical, parse_item_line(new_logical)))
        root_mirrors.setdefault(identifier, []).append(
            (line, new_logical, moddir, parse_item_line(new_logical)))

    validate_unique_ids(root_mirrors, root_only_ids, module_lines)

    state_items = view.state.setdefault("items", {})
    all_ids = set(root_mirrors) | set(root_only_ids) | set(module_lines) | set(state_items)

    for identifier in sorted(all_ids):
        state_entry = state_items.get(identifier)
        prev = None
        if state_entry is not None and not state_entry.get("removed"):
            prev = state_entry
        mirrors = root_mirrors.get(identifier, [])
        root_only = root_only_ids.get(identifier, [])
        modules = module_lines.get(identifier, [])

        if root_only and not mirrors and not modules:
            line = root_only[0]
            if prev is not None and prev.get("module") is None:
                if prev.get("text") != line.text:
                    state_items[identifier] = {"text": line.text, "module": None}
                    report.touched.add(identifier)
            elif prev is not None and prev.get("module") is not None:
                report.missing.append(
                    f"removed from root, still in module; use remove {identifier}")
                report.touched.add(identifier)
            else:
                state_items[identifier] = {"text": line.text, "module": None}
                report.touched.add(identifier)
            continue

        if mirrors and modules:
            root_line, root_logical, root_mod, _ = mirrors[0]
            module, module_line, module_text, _ = modules[0]
            if root_mod != module:
                report.conflicts[identifier] = (module_text, root_logical)
                continue
            moddir = module
        elif mirrors:
            root_line, root_logical, root_mod, _ = mirrors[0]
            moddir = root_mod
            module = moddir
            module_text = None
            module_line = None
        elif modules:
            module, module_line, module_text, _ = modules[0]
            moddir = module
            root_line = None
            root_logical = None
        else:
            if prev is not None:
                report.missing.append(
                    f"missing from both files; use remove {identifier}")
                report.touched.add(identifier)
            continue

        if prev is None:
            if module_text is not None and root_logical is not None:
                if module_text == root_logical:
                    state_items[identifier] = {"text": module_text, "module": moddir}
                    report.touched.add(identifier)
                    if root_line.text != module_text + " mod:" + moddir:
                        root_line.text = module_text + " mod:" + moddir
                else:
                    report.conflicts[identifier] = (module_text, root_logical)
                    report.touched.add(identifier)
            elif module_text is not None and root_logical is None:
                parsed = parse_item_line(module_text)
                new_line = insert_root_line(
                    view.root_file, module_text + " mod:" + moddir,
                    parsed["priority"], done=parsed["done"])
                root_mirrors[identifier] = [
                    (new_line, module_text, moddir, parsed)]
                state_items[identifier] = {"text": module_text, "module": moddir}
                report.touched.add(identifier)
            elif root_logical is not None and module_text is None:
                validate_module_dir(view.root, moddir)
                module_file = view.ensure_module(moddir)
                new_line = append_line(module_file, root_logical)
                module_lines[identifier] = [
                    (moddir, new_line, root_logical, parse_item_line(root_logical))]
                if root_line.text != root_logical + " mod:" + moddir:
                    root_line.text = root_logical + " mod:" + moddir
                state_items[identifier] = {"text": root_logical, "module": moddir}
                report.touched.add(identifier)
            continue

        previous_text = prev.get("text")
        previous_module = prev.get("module")
        if previous_module is None and module_text is not None:
            report.conflicts[identifier] = (module_text, root_logical or module_text)
            continue
        if module_text is None and root_logical is None:
            report.missing.append(
                f"missing from both files; use remove {identifier}")
            report.touched.add(identifier)
            continue
        if module_text is None:
            report.missing.append(
                f"removed from module, still in root; use remove {identifier}")
            report.touched.add(identifier)
            continue
        if root_logical is None:
            report.missing.append(
                f"removed from root, still in module; use remove {identifier}")
            report.touched.add(identifier)
            continue

        module_changed = module_text != previous_text
        root_changed = root_logical != previous_text
        if module_text == root_logical:
            if module_text != previous_text or previous_module != moddir:
                state_items[identifier] = {"text": module_text, "module": moddir}
                report.touched.add(identifier)
            if root_line.text != module_text + " mod:" + moddir:
                root_line.text = module_text + " mod:" + moddir
            continue
        if module_changed and root_changed:
            report.conflicts[identifier] = (module_text, root_logical)
            report.touched.add(identifier)
            continue
        if module_changed:
            root_line.text = module_text + " mod:" + moddir
            state_items[identifier] = {"text": module_text, "module": moddir}
            report.touched.add(identifier)
            continue
        if root_changed:
            module_line.text = root_logical
            state_items[identifier] = {"text": root_logical, "module": moddir}
            report.touched.add(identifier)
            continue
        if previous_module != moddir:
            state_items[identifier] = {"text": previous_text, "module": moddir}
            report.touched.add(identifier)

    if view.state.get("items"):
        for identifier in list(state_items):
            entry = state_items[identifier]
            if entry.get("removed"):
                continue
            if identifier not in all_ids and identifier not in report.new_ids:
                if not any(statement_id == identifier for statement_id in report.missing):
                    pass
    return report


def verify_snapshots(snapshots):
    for path, original in snapshots.items():
        current = snapshot_bytes(path)
        if current != original:
            raise RetryTransaction(path)


def commit_changes(view, snapshots, extra_changes=None):
    root = view.root
    directory, state_path, _, backup_dir = state_layout(root)
    changes = {}
    if view.root_file.changed():
        changes[view.root_file.path] = (view.root_file.serialize(),
                                        view.root_file.mode or file_mode(view.root_file.path))
    for file in view.module_files.values():
        if file.changed():
            changes[file.path] = (file.serialize(), file.mode or file_mode(file.path))
    state_data = state_bytes(view.state)
    if state_data != view.state_original and (view.state.get("items") or view.state_original is not None):
        changes[state_path] = (state_data, file_mode(state_path))
    if extra_changes:
        changes.update(extra_changes)
    if not changes:
        return
    verify_snapshots(snapshots)
    for path in changes:
        create_backup(Path(path), root, backup_dir)
    verify_snapshots(snapshots)
    prepared = []
    try:
        for path, (data, mode) in changes.items():
            prepared.append((Path(path), prepare_temp(Path(path), data, mode)))
        verify_snapshots(snapshots)
        for path, temporary in prepared:
            os.replace(temporary, path)
        prepared = []
    finally:
        for _, temporary in prepared:
            try:
                os.unlink(temporary)
            except OSError:
                pass


def snapshot_view(view):
    snapshots = view.snapshots()
    return snapshots


def transact(root, affected, action):
    root = Path(root).resolve()
    directory, state_path, lock_path, _ = state_layout(root)
    with repo_lock(lock_path):
        last_error = None
        for _ in range(RETRY_LIMIT):
            view = View(root, state_path)
            snapshots = snapshot_view(view)
            try:
                report = sync_view(view, affected)
                try:
                    outcome = action(view, report)
                except TodoError:
                    commit_changes(view, snapshots)
                    raise
                commit_changes(view, snapshots)
                return report, outcome
            except RetryTransaction as error:
                last_error = error
                continue
        raise TodoError(f"file changed while writing: {last_error}; stopped")


def sync_command(root):
    root = Path(root).resolve()
    directory, state_path, lock_path, _ = state_layout(root)
    with repo_lock(lock_path):
        last_error = None
        for _ in range(RETRY_LIMIT):
            view = View(root, state_path)
            snapshots = snapshot_view(view)
            try:
                report = sync_view(view, None)
                commit_changes(view, snapshots)
                return report
            except RetryTransaction as error:
                last_error = error
                continue
        raise TodoError(f"file changed while writing: {last_error}; stopped")


def locate_id_files(view, identifier):
    modules = set()
    root_lines = []
    for line in view.root_file.lines:
        logical, moddir = split_mod(line.text)
        if moddir is None:
            if parse_item_line(line.text)["id"] == identifier:
                root_lines.append((line, logical, moddir, parse_item_line(logical)))
        elif parse_item_line(logical)["id"] == identifier:
            root_lines.append((line, logical, moddir, parse_item_line(logical)))
            modules.add(moddir)
    module_lines = []
    for module, file in view.module_files.items():
        for line in file.lines:
            if not line.text.strip():
                continue
            parsed = parse_item_line(line.text)
            if parsed["id"] == identifier:
                module_lines.append((module, line, line.text, parsed))
                modules.add(module)
    state_entry = view.state.get("items", {}).get(identifier)
    if state_entry and not state_entry.get("removed") and state_entry.get("module"):
        modules.add(state_entry["module"])
    return modules, root_lines, module_lines


def affected_for_id(root, identifier):
    root = Path(root).resolve()
    modules = set()
    try:
        root_file = read_text_file(root / "todo.txt")
        for line in root_file.lines:
            logical, moddir = split_mod(line.text)
            if moddir is not None and parse_item_line(logical)["id"] == identifier:
                modules.add(moddir)
    except TodoError:
        pass
    directory, state_path, _, _ = state_layout(root)
    try:
        state, _ = load_state(state_path)
    except TodoError:
        state = {"items": {}}
    entry = state.get("items", {}).get(identifier)
    if entry and not entry.get("removed") and entry.get("module"):
        modules.add(entry["module"])
    if not modules:
        for module, path in discover_module_files(root):
            try:
                file = read_text_file(path)
            except TodoError:
                continue
            for line in file.lines:
                if parse_item_line(line.text)["id"] == identifier:
                    modules.add(module)
                    break
            if modules:
                break
    return modules


def render_item_for_write(view, identifier, new_logical):
    modules, root_lines, module_lines = locate_id_files(view, identifier)
    if not root_lines and not module_lines:
        raise TodoError(f"unknown todo id: {identifier}")
    moddir = None
    if module_lines:
        moddir = module_lines[0][0]
    elif root_lines:
        moddir = root_lines[0][2]
    for module, line, old_text, parsed in module_lines:
        line.text = new_logical
    for line, logical, root_mod, parsed in root_lines:
        if root_mod is None:
            line.text = new_logical
        else:
            target_mod = moddir or root_mod
            line.text = new_logical + " mod:" + target_mod
    state_item = view.state.setdefault("items", {}).setdefault(identifier, {})
    state_item.pop("removed", None)
    state_item["text"] = new_logical
    state_item["module"] = moddir
    return moddir


def command_add(root, module_arg, text, priority=None, projects=(), contexts=(),
                at_paths=(), at=()):
    root = Path(root).resolve()
    modules = load_modules_config(root) if modules_defined(root) else None
    auto_at = None
    if modules is not None:
        module, _, auto_at = resolve_add_target(root, module_arg, modules)
    else:
        module = resolve_module_argument(root, module_arg)
    requested_at = []
    if auto_at:
        requested_at.append(auto_at)
    for value in tuple(at_paths) + tuple(at):
        rel = repo_relative_path(root, value, "at path")
        if rel:
            requested_at.append(rel)
    body_parts = [text]
    for project in projects:
        body_parts.append(project if project.startswith("+") else "+" + project)
    for context in contexts:
        body_parts.append(context if context.startswith("@") else "@" + context)
    body = " ".join(body_parts).strip()
    if "\n" in body or "\r" in body:
        raise TodoError("todo text must be a single line")
    body = add_at_tags(body, requested_at)
    created = today()
    if module is None:
        if modules is None:
            def action(view, report):
                logical = compose_open(priority, created, body, None)
                parsed = parse_item_line(logical)
                insert_root_line(view.root_file, logical, parsed["priority"])
                return logical
            _, result = transact(root, set(), action)
            return result

        def action(view, report):
            used = collect_all_ids(root, view.state,
                                   [file.path for file in view.module_files.values()])
            identifier = allocate_id("root", used)
            logical = compose_open(priority, created, body, identifier)
            parsed = parse_item_line(logical)
            insert_root_line(view.root_file, logical, parsed["priority"])
            view.state.setdefault("items", {})[identifier] = {
                "text": logical, "module": None}
            return identifier
        _, result = transact(root, set(), action)
        return result

    def action(view, report):
        module_file = view.ensure_module(module)
        used = collect_all_ids(root, view.state,
                               [file.path for file in view.module_files.values()])
        identifier = allocate_id(module, used)
        logical = compose_open(priority, created, body, identifier)
        parsed = parse_item_line(logical)
        append_line(module_file, logical)
        insert_root_line(view.root_file, logical + " mod:" + module, parsed["priority"])
        view.state.setdefault("items", {})[identifier] = {
            "text": logical, "module": module}
        return identifier
    _, result = transact(root, {module}, action)
    return result


def require_known(report, identifier):
    if identifier in report.conflicts:
        module_text, root_text = report.conflicts[identifier]
        raise TodoError(
            f"conflict for {identifier}; refusing: module version: {module_text!r}; "
            f"root version: {root_text!r}")


def command_done(root, identifier):
    root = Path(root).resolve()
    affected = affected_for_id(root, identifier)
    if not affected:
        affected = set()
    def action(view, report):
        require_known(report, identifier)
        modules, root_lines, module_lines = locate_id_files(view, identifier)
        if not root_lines and not module_lines:
            raise TodoError(f"unknown todo id: {identifier}")
        source = module_lines[0][2] if module_lines else root_lines[0][1]
        parsed = parse_item_line(source)
        if parsed["done"]:
            raise TodoError(f"{identifier} is already done")
        logical = compose_done(today(), parsed["created_date"], parsed["body"],
                               parsed["priority"], identifier)
        render_item_for_write(view, identifier, logical)
        return logical
    _, result = transact(root, affected, action)
    return result


def command_reopen(root, identifier):
    root = Path(root).resolve()
    affected = affected_for_id(root, identifier)
    def action(view, report):
        require_known(report, identifier)
        modules, root_lines, module_lines = locate_id_files(view, identifier)
        if not root_lines and not module_lines:
            raise TodoError(f"unknown todo id: {identifier}")
        source = module_lines[0][2] if module_lines else root_lines[0][1]
        parsed = parse_item_line(source)
        if not parsed["done"]:
            raise TodoError(f"{identifier} is not done")
        logical = compose_open(parsed["pri"], parsed["created_date"], parsed["body"], identifier)
        render_item_for_write(view, identifier, logical)
        return logical
    _, result = transact(root, affected, action)
    return result


def command_edit(root, identifier, text):
    root = Path(root).resolve()
    if "\n" in text or "\r" in text:
        raise TodoError("todo text must be a single line")
    body = text.strip()
    affected = affected_for_id(root, identifier)
    def action(view, report):
        require_known(report, identifier)
        modules, root_lines, module_lines = locate_id_files(view, identifier)
        if not root_lines and not module_lines:
            raise TodoError(f"unknown todo id: {identifier}")
        source = module_lines[0][2] if module_lines else root_lines[0][1]
        parsed = parse_item_line(source)
        old_tags = at_tag_paths(parsed["body"])
        new_body = body
        if old_tags and not at_tag_paths(body):
            new_body = add_at_tags(body, old_tags)
        if parsed["done"]:
            logical = compose_done(parsed["done_date"], parsed["created_date"], new_body,
                                   parsed["pri"], identifier)
        else:
            logical = compose_open(parsed["priority"], parsed["created_date"], new_body,
                                   identifier)
        render_item_for_write(view, identifier, logical)
        return logical
    _, result = transact(root, affected, action)
    return result


def command_at(root, identifier, paths):
    root = Path(root).resolve()
    normalized = []
    for value in paths:
        rel = repo_relative_path(root, value, "at path")
        if not rel:
            raise TodoError(f"at path does not exist: {value}")
        if not (root / rel).exists():
            raise TodoError(f"at path does not exist: {value}")
        if rel not in normalized:
            normalized.append(rel)
    if not normalized:
        raise TodoError("at needs at least one path")
    affected = affected_for_id(root, identifier)
    def action(view, report):
        require_known(report, identifier)
        modules, root_lines, module_lines = locate_id_files(view, identifier)
        if not root_lines and not module_lines:
            raise TodoError(f"unknown todo id: {identifier}")
        source = module_lines[0][2] if module_lines else root_lines[0][1]
        parsed = parse_item_line(source)
        new_body = replace_at_tags(parsed["body"], normalized)
        if parsed["done"]:
            logical = compose_done(parsed["done_date"], parsed["created_date"], new_body,
                                   parsed["pri"], identifier)
        else:
            logical = compose_open(parsed["priority"], parsed["created_date"], new_body,
                                   identifier)
        render_item_for_write(view, identifier, logical)
        return logical
    _, result = transact(root, affected, action)
    return result


def command_move(root, identifier, module_arg):
    root = Path(root).resolve()
    modules = load_modules_config(root) if modules_defined(root) else None
    if modules is not None:
        target = resolve_target_module(root, module_arg, modules)
    else:
        target = resolve_module_argument(root, module_arg)
    source_modules = affected_for_id(root, identifier)
    affected = set(source_modules)
    if target is not None:
        affected.add(target)
    def action(view, report):
        require_known(report, identifier)
        modules, root_lines, module_lines = locate_id_files(view, identifier)
        if not root_lines and not module_lines:
            raise TodoError(f"unknown todo id: {identifier}")
        logical = module_lines[0][2] if module_lines else root_lines[0][1]
        parsed = parse_item_line(logical)
        old_modules = {item[0] for item in module_lines}
        if target is not None:
            target_file = view.ensure_module(target)
            if target not in old_modules:
                existing = any(parse_item_line(line.text)["id"] == identifier
                               for line in target_file.lines)
                if existing:
                    raise TodoError(f"{identifier} already exists in {target}")
                append_line(target_file, logical)
        if target is None:
            new_root_text = logical
        else:
            new_root_text = logical + " mod:" + target
        for line, root_logical, root_mod, _ in root_lines:
            line.text = new_root_text if target is not None else logical
        if not root_lines:
            if target is None:
                insert_root_line(view.root_file, logical, parsed["priority"], done=parsed["done"])
            else:
                insert_root_line(view.root_file, new_root_text, parsed["priority"], done=parsed["done"])
        for module, line, old_text, _ in module_lines:
            if target is None or module != target:
                if line in view.module_files[module].lines:
                    view.module_files[module].lines.remove(line)
        state_item = view.state.setdefault("items", {}).setdefault(identifier, {})
        state_item.pop("removed", None)
        state_item["text"] = logical
        state_item["module"] = target
        return logical
    _, result = transact(root, affected, action)
    return result


def command_assign(root, line_text, module_arg):
    root = Path(root).resolve()
    modules = load_modules_config(root) if modules_defined(root) else None
    if modules is not None:
        module = resolve_target_module(root, module_arg, modules)
    else:
        module = resolve_module_argument(root, module_arg)
    if module is None:
        raise TodoError("assign needs a module directory")
    affected = {module}
    def action(view, report):
        matches = []
        for line in view.root_file.lines:
            logical, moddir = split_mod(line.text)
            if moddir is None and line.text == line_text:
                matches.append(line)
        if not matches:
            raise TodoError("root line not found")
        if len(matches) > 1:
            raise TodoError("root line appears more than once")
        line = matches[0]
        parsed = parse_item_line(line.text)
        if parsed["id"]:
            raise TodoError("root line already has an id")
        used = collect_all_ids(root, view.state,
                               [file.path for file in view.module_files.values()])
        identifier = allocate_id(module, used)
        module_file = view.ensure_module(module)
        module_line = append_token(line.text, f"id:{identifier}")
        append_line(module_file, module_line)
        line.text = module_line + " mod:" + module
        view.state.setdefault("items", {})[identifier] = {
            "text": module_line, "module": module}
        return identifier
    _, result = transact(root, affected, action)
    return result


def command_remove(root, identifier):
    root = Path(root).resolve()
    affected = affected_for_id(root, identifier)
    def action(view, report):
        require_known(report, identifier)
        modules, root_lines, module_lines = locate_id_files(view, identifier)
        entry = view.state.get("items", {}).get(identifier)
        if not root_lines and not module_lines:
            if entry is not None and not entry.get("removed"):
                logical = entry.get("text", "")
                moddir = entry.get("module")
                view.state["items"][identifier] = {
                    "removed": True, "text": logical, "module": moddir}
                return logical
            raise TodoError(f"unknown todo id: {identifier}")
        logical = module_lines[0][2] if module_lines else root_lines[0][1]
        moddir = module_lines[0][0] if module_lines else (root_lines[0][2] if root_lines else None)
        for module, line, old_text, _ in module_lines:
            file = view.module_files[module]
            if line in file.lines:
                file.lines.remove(line)
        for line, root_logical, root_mod, _ in root_lines:
            if line in view.root_file.lines:
                view.root_file.lines.remove(line)
        view.state.setdefault("items", {})[identifier] = {
            "removed": True, "text": logical, "module": moddir}
        return logical
    _, result = transact(root, affected, action)
    return result


def item_record(identifier, module, line_text, parsed, index):
    return {
        "id": identifier,
        "module": module,
        "line": line_text,
        "text": parsed["body"],
        "done": parsed["done"],
        "priority": parsed["priority"],
        "created": parsed["created_date"],
        "done_date": parsed["done_date"],
        "projects": project_list(parsed["body"]),
        "contexts": context_list(parsed["body"]),
        "index": index,
    }


def list_items(root, module_filter=None, priority_filter=None, include_all=False):
    root = Path(root).resolve()
    records = []
    seen_ids = set()
    root_only_filter = module_filter == "root"
    if module_filter in (None, "root"):
        normalized_filter = None
    else:
        if modules_defined(root):
            modules_config = load_modules_config(root)
            named = find_module_by_name(modules_config, module_filter)
            if named is not None:
                module_filter = named["home"]
        normalized_filter = normalize_module(root, module_filter)
    if not root_only_filter:
        modules = discover_module_dirs(root)
        for dirpath in modules:
            module = dirpath.relative_to(root).as_posix()
            if normalized_filter is not None and module != normalized_filter:
                continue
            path = dirpath / "todo.txt"
            try:
                file = read_text_file(path)
            except TodoError:
                continue
            for index, line in enumerate(file.lines):
                if not line.text.strip():
                    continue
                parsed = parse_item_line(line.text)
                identifier = parsed["id"]
                if identifier:
                    seen_ids.add(identifier)
                if not include_all and parsed["done"]:
                    continue
                if priority_filter and parsed["priority"] != priority_filter:
                    continue
                records.append(item_record(identifier, module, line.text, parsed, index))
    try:
        root_file = read_text_file(root / "todo.txt")
    except TodoError:
        root_file = TextFile(root / "todo.txt", [], None, False, None, "\n")
    for index, line in enumerate(root_file.lines):
        if not line.text.strip():
            continue
        logical, moddir = split_mod(line.text)
        if moddir is not None:
            continue
        if not root_only_filter and normalized_filter is not None:
            continue
        parsed = parse_item_line(line.text)
        if not include_all and parsed["done"]:
            continue
        if priority_filter and parsed["priority"] != priority_filter:
            continue
        identifier = parsed["id"]
        if identifier and identifier in seen_ids:
            continue
        records.append(item_record(identifier, None, line.text, parsed, index))
    records.sort(key=lambda record: (
        PRIORITY_RANK.get(record["priority"], 3), record["done"],
        record["module"] or "", record["index"], record["line"]))
    return records


def module_item_sort_key(record, target_rel):
    tags = at_tag_paths(record["text"])
    best_at = None
    for tag in tags:
        tag_clean = tag.replace("\\", "/").rstrip("/")
        if not tag_clean:
            continue
        if tag_clean == target_rel:
            key = (0, -len(tag_clean))
        elif tag_clean.startswith(target_rel + "/"):
            key = (1, -len(tag_clean))
        elif target_rel.startswith(tag_clean + "/"):
            key = (2, -len(tag_clean))
        else:
            continue
        if best_at is None or key < best_at:
            best_at = key
    mention = bool(target_rel and target_rel != "." and
                   text_mentions_path(record["text"], target_rel))
    if best_at is not None:
        group = 0
        extra = best_at
    elif mention:
        group = 1
        extra = (0, 0)
    else:
        group = 2
        extra = (0, 0)
    return (group, extra, PRIORITY_RANK.get(record["priority"], 3),
            record["index"], record["line"])


def module_open_items_for(root, target_rel, include_json=False, modules=None):
    root = Path(root).resolve()
    if modules is None:
        modules = load_modules_config(root)
    module = None
    if target_rel and target_rel != ".":
        module = module_for_path(root, target_rel, modules=modules)
    if module is not None:
        module_home = module["home"]
        module_name = module["name"]
        path = root / module_home / "todo.txt"
    else:
        module_home = None
        module_name = "root"
        path = root / "todo.txt"
    try:
        file = read_text_file(path)
    except TodoError:
        return []
    records = []
    for index, line in enumerate(file.lines):
        if not line.text.strip():
            continue
        if module_home is None:
            logical, moddir = split_mod(line.text)
            if moddir is not None:
                continue
            line_text = line.text
            parsed = parse_item_line(line_text)
        else:
            line_text = line.text
            parsed = parse_item_line(line_text)
        if parsed["done"]:
            continue
        record = item_record(parsed["id"], module_home, line_text, parsed, index)
        record["module_name"] = module_name
        records.append(record)
    records.sort(key=lambda record: module_item_sort_key(record, target_rel))
    if include_json:
        return records
    return [record["line"] for record in records]


def open_items_for(root, path, include_json=False):
    root = Path(root).resolve()
    target = Path(path)
    if not target.is_absolute():
        target = root / target
    target = target.resolve()
    try:
        relative = target.relative_to(root).as_posix()
    except ValueError:
        return []
    if modules_defined(root):
        return module_open_items_for(
            root, relative if relative != "." else ".", include_json=include_json)
    is_dir = target.is_dir()
    base = target if is_dir else target.parent
    def nearest_todo(start):
        current = start
        while True:
            if current != root and (current / "todo.txt").is_file():
                return current
            if current == root or current.parent == current:
                return None
            current = current.parent
    nearest = nearest_todo(base)
    dirs = []
    if nearest is not None:
        dirs.append(nearest)
    if is_dir:
        if target == root:
            below = discover_module_dirs(root)
        else:
            below = discover_module_dirs(root, base=target)
        for item in below:
            if item not in dirs:
                dirs.append(item)
    records = []
    for dirpath in dirs:
        try:
            file = read_text_file(dirpath / "todo.txt")
        except TodoError:
            continue
        module = dirpath.relative_to(root).as_posix()
        for index, line in enumerate(file.lines):
            if not line.text.strip():
                continue
            parsed = parse_item_line(line.text)
            if parsed["done"]:
                continue
            records.append(item_record(parsed["id"], module, line.text, parsed, index))
    records.sort(key=lambda record: (
        PRIORITY_RANK.get(record["priority"], 3), record["module"], record["index"],
        record["line"]))
    if include_json:
        return records
    return [record["line"] for record in records]


def find_for(root, path):
    """Return open todo lines for a file or directory, fastest path for hooks."""
    try:
        return open_items_for(root, path, include_json=False)
    except Exception:
        return []


def items_touching(root, paths):
    """Return open items whose at: tags or text cover any changed file path."""
    try:
        root = Path(root).resolve()
        if not root.is_dir():
            return []
        if isinstance(paths, str):
            paths = [paths]
        requested = []
        for value in paths:
            try:
                rel = repo_relative_path(root, value, "path")
            except TodoError:
                continue
            if rel and rel not in requested:
                requested.append(rel)
        if not requested:
            return []
        modules = None
        if modules_defined(root):
            try:
                modules = load_modules_config(root)
            except TodoError:
                modules = None
        sources = []
        homes = set()
        if modules is not None:
            for module in modules:
                home = module["home"]
                homes.add(home)
                sources.append((module["name"], root / home / "todo.txt", home))
            sources.append((None, root / "todo.txt", None))
        else:
            for dirpath in discover_module_dirs(root):
                relative = dirpath.relative_to(root).as_posix()
                homes.add(relative)
                sources.append((relative, dirpath / "todo.txt", relative))
            sources.append((None, root / "todo.txt", None))
        results = []
        seen = set()
        for module_name, todo_path, home in sources:
            try:
                file = read_text_file(todo_path)
            except (TodoError, OSError, UnicodeDecodeError):
                continue
            for index, line in enumerate(file.lines):
                if not line.text.strip():
                    continue
                if home is None:
                    _, moddir = split_mod(line.text)
                    if moddir is not None:
                        continue
                    line_text = line.text
                else:
                    line_text = line.text
                parsed = parse_item_line(line_text)
                if parsed["done"]:
                    continue
                body = parsed["body"]
                tags = at_tag_paths(body)
                matched = []
                for rel in requested:
                    hit = False
                    for tag in tags:
                        tag_rel = tag.replace("\\", "/").rstrip("/")
                        if not tag_rel or tag_rel in homes:
                            continue
                        if path_covered_by_tag(tag_rel, rel):
                            hit = True
                            break
                    if not hit and text_mentions_path(body, rel):
                        hit = True
                    if hit:
                        matched.append(rel)
                if not matched:
                    continue
                key = (module_name, home, line_text, index)
                if key in seen:
                    continue
                seen.add(key)
                results.append({
                    "id": parsed["id"],
                    "text": body,
                    "module": module_name,
                    "matched": matched,
                })
        return results
    except Exception:
        return []


def find_all_todo_ids(root):
    root = Path(root).resolve()
    occurrences = {}
    def add(identifier, kind, detail):
        occurrences.setdefault(identifier, []).append((kind, detail))
    root_path = root / "todo.txt"
    root_problems = []
    try:
        root_file = read_text_file(root_path)
    except TodoError as error:
        root_problems.append(str(error))
        root_file = TextFile(root_path, [], None, False, None, "\n")
    for line_no, line in enumerate(root_file.lines, 1):
        if not line.text.strip():
            continue
        logical, moddir = split_mod(line.text)
        parsed = parse_item_line(logical if moddir is not None else line.text)
        if moddir is not None:
            module_dir = (root / moddir).resolve()
            inside = False
            try:
                module_dir.relative_to(root)
                inside = True
            except ValueError:
                inside = False
            if not moddir.strip() or not inside or not module_dir.is_dir():
                root_problems.append(
                    f"todo.txt:{line_no}: mod:{moddir} names a missing directory")
            if not parsed["id"]:
                root_problems.append(
                    f"todo.txt:{line_no}: unsynced root line has mod: without id:")
        for tag in at_tag_paths(parsed["body"]):
            if not at_path_exists(root, tag):
                root_problems.append(
                    f"todo.txt:{line_no}: at:{tag} names a missing path")
        if parsed["id"]:
            add(parsed["id"], "root", (line_no, logical, moddir))
    module_problems = []
    module_occurrences = {}
    for module, path in discover_module_files(root):
        try:
            file = read_text_file(path)
        except TodoError as error:
            module_problems.append(str(error))
            continue
        for line_no, line in enumerate(file.lines, 1):
            if not line.text.strip():
                continue
            parsed = parse_item_line(line.text)
            for tag in at_tag_paths(parsed["body"]):
                if not at_path_exists(root, tag):
                    module_problems.append(
                        f"{module}/todo.txt:{line_no}: at:{tag} names a missing path")
            if parsed["id"]:
                module_occurrences.setdefault(parsed["id"], []).append(
                    (module, line_no, line.text, path))
                add(parsed["id"], "module", (module, line.text, path))
            else:
                module_problems.append(
                    f"{module}/todo.txt:{line_no}: unsynced line without id")
    if modules_defined(root):
        try:
            configured = load_modules_config(root)
        except TodoError as error:
            module_problems.append(str(error))
        else:
            homes = {module["home"] for module in configured}
            for dirpath in discover_all_todo_dirs(root):
                relative = dirpath.relative_to(root).as_posix()
                if relative not in homes:
                    module_problems.append(
                        f"{relative}/todo.txt: todo file outside a module home")
    directory, state_path, _, _ = state_layout(root)
    try:
        state, _ = read_state_or_empty(state_path)
    except TodoError as error:
        return root_problems + module_problems + [str(error)], occurrences, module_occurrences
    for identifier, entries in occurrences.items():
        root_entries = [detail for kind, detail in entries if kind == "root"]
        module_entries = [detail for kind, detail in entries if kind == "module"]
        if len(root_entries) > 1 or len(module_entries) > 1:
            module_problems.append(f"duplicate id: {identifier}")
        elif root_entries and module_entries:
            root_detail = root_entries[0]
            module_detail = module_entries[0]
            if root_detail[2] is None:
                module_problems.append(f"duplicate id: {identifier}")
            elif root_detail[2] != module_detail[0]:
                module_problems.append(
                    f"conflict: {identifier}: root mod:{root_detail[2]} vs module {module_detail[0]}")
        elif module_entries:
            module_problems.append(f"unsynced: {identifier}: missing mirror")
        elif root_entries and any(detail[2] is not None for detail in root_entries):
            module_problems.append(f"unsynced: {identifier}: missing mirror")
    items = state.get("items", {})
    for identifier, entry in items.items():
        if entry.get("removed"):
            continue
        prev_text = entry.get("text")
        prev_module = entry.get("module")
        root_entries = [detail for kind, detail in occurrences.get(identifier, [])
                        if kind == "root"]
        module_entries = module_occurrences.get(identifier, [])
        root_text = None
        root_mod = None
        for line_no, logical, moddir in root_entries:
            if moddir is not None:
                root_text = logical
                root_mod = moddir
                break
        if root_text is None and root_entries:
            root_text = root_entries[0][1]
        module_text = module_entries[0][2] if module_entries else None
        if prev_module is None:
            if module_entries:
                module_problems.append(f"unsynced: {identifier}: unexpected module item")
            elif root_text != prev_text:
                module_problems.append(f"unsynced: {identifier}: root changed")
            continue
        if root_text is None and module_text is None:
            module_problems.append(f"unsynced: {identifier}: missing from both files")
            continue
        if root_text is None:
            module_problems.append(
                f"unsynced: {identifier}: removed from root, still in module")
            continue
        if module_text is None:
            module_problems.append(
                f"unsynced: {identifier}: removed from module, still in root")
            continue
        module_changed = module_text != prev_text
        root_changed = root_text != prev_text
        if module_text != root_text:
            if module_changed and root_changed:
                module_problems.append(f"conflict: {identifier}: module changed")
            else:
                module_problems.append(f"unsynced: {identifier}: sides differ")
        elif module_changed or root_changed:
            module_problems.append(f"unsynced: {identifier}: both changed from state")
        elif root_mod is not None and prev_module and root_mod != prev_module:
            module_problems.append(f"conflict: {identifier}: module path changed")
    for identifier, entries in occurrences.items():
        if identifier in items:
            continue
        kinds = [kind for kind, _ in entries]
        root_entries = [detail for kind, detail in entries if kind == "root"]
        if kinds.count("module") == 0 and root_entries and all(
                detail[2] is None for detail in root_entries):
            continue
        if kinds.count("root") == 1 and kinds.count("module") == 1:
            root_detail = next(detail for kind, detail in entries if kind == "root")
            module_detail = next(detail for kind, detail in entries if kind == "module")
            if root_detail[2] == module_detail[0]:
                if root_detail[1] != module_detail[1]:
                    module_problems.append(
                        f"conflict: {identifier}: module and root differ")
                else:
                    module_problems.append(f"unsynced: {identifier}: not in sync state")
        elif kinds:
            module_problems.append(f"unsynced: {identifier}: not in sync state")
    problems = root_problems + module_problems
    unique = []
    seen = set()
    for problem in problems:
        if problem not in seen:
            seen.add(problem)
            unique.append(problem)
    return unique, occurrences, module_occurrences


def read_state_or_empty(state_path):
    if not state_path.exists():
        return {"version": 1, "items": {}}, None
    return load_state(state_path)


def check_repo(root):
    problems, _, _ = find_all_todo_ids(root)
    return problems


def priority_counts_for_file(path, root_only=False):
    counts = {"A": 0, "B": 0, "C": 0}
    try:
        file = read_text_file(path)
    except TodoError:
        return counts
    for line in file.lines:
        if not line.text.strip():
            continue
        if root_only:
            _, moddir = split_mod(line.text)
            if moddir is not None:
                continue
            parsed = parse_item_line(line.text)
        else:
            parsed = parse_item_line(line.text)
        if parsed["done"]:
            continue
        priority = parsed["priority"]
        if priority in counts:
            counts[priority] += 1
    return counts


def overview(root):
    root = Path(root).resolve()
    lines = []
    modules = load_modules_config(root) if modules_defined(root) else None
    if modules is not None:
        for module in modules:
            home = module["home"]
            counts = priority_counts_for_file(root / home / "todo.txt")
            lines.append(
                f"{module['name']}\t{module['title']}\t{home}/todo.txt\t"
                f"A:{counts['A']} B:{counts['B']} C:{counts['C']}")
    else:
        for dirpath in discover_module_dirs(root):
            relative = dirpath.relative_to(root).as_posix()
            counts = priority_counts_for_file(dirpath / "todo.txt")
            lines.append(
                f"{relative}\t{relative}\t{relative}/todo.txt\t"
                f"A:{counts['A']} B:{counts['B']} C:{counts['C']}")
    counts = priority_counts_for_file(root / "todo.txt", root_only=True)
    lines.append(f"root\tRoot\ttodo.txt\tA:{counts['A']} B:{counts['B']} C:{counts['C']}")
    return lines


def build_parser():
    parser = argparse.ArgumentParser(prog="todo.py")
    sub = parser.add_subparsers(dest="command", required=True)
    add = sub.add_parser("add")
    add.add_argument("--module", required=True)
    add.add_argument("--priority", choices=["A", "B", "C"])
    add.add_argument("--project", action="append", default=[])
    add.add_argument("--context", action="append", default=[])
    add.add_argument("--at", action="append", default=[])
    add.add_argument("text", nargs="+")
    for name in ("done", "reopen", "remove"):
        command = sub.add_parser(name)
        command.add_argument("id")
    edit = sub.add_parser("edit")
    edit.add_argument("id")
    edit.add_argument("text", nargs="+")
    at = sub.add_parser("at")
    at.add_argument("id")
    at.add_argument("paths", nargs="+")
    move = sub.add_parser("move")
    move.add_argument("id")
    move.add_argument("--module", required=True)
    assign = sub.add_parser("assign")
    assign.add_argument("--line", required=True)
    assign.add_argument("--module", required=True)
    listing = sub.add_parser("list")
    listing.add_argument("--module")
    listing.add_argument("--priority", choices=["A", "B", "C"])
    listing.add_argument("--all", action="store_true")
    listing.add_argument("--json", action="store_true")
    for_command = sub.add_parser("for")
    for_command.add_argument("path")
    for_command.add_argument("--json", action="store_true")
    sub.add_parser("overview")
    sub.add_parser("sync")
    sub.add_parser("check")
    return parser


def main(argv=None):
    parser = build_parser()
    arguments = parser.parse_args(argv)
    root = repo_root_from(Path.cwd())
    try:
        if arguments.command == "add":
            result = command_add(root, arguments.module, " ".join(arguments.text),
                                 arguments.priority, arguments.project, arguments.context,
                                 at_paths=arguments.at)
            if result:
                print(result)
            return 0
        if arguments.command == "done":
            result = command_done(root, arguments.id)
            print(result)
            return 0
        if arguments.command == "reopen":
            result = command_reopen(root, arguments.id)
            print(result)
            return 0
        if arguments.command == "edit":
            result = command_edit(root, arguments.id, " ".join(arguments.text))
            print(result)
            return 0
        if arguments.command == "at":
            result = command_at(root, arguments.id, arguments.paths)
            print(result)
            return 0
        if arguments.command == "move":
            result = command_move(root, arguments.id, arguments.module)
            print(result)
            return 0
        if arguments.command == "assign":
            result = command_assign(root, arguments.line, arguments.module)
            print(result)
            return 0
        if arguments.command == "remove":
            command_remove(root, arguments.id)
            return 0
        if arguments.command == "list":
            records = list_items(root, arguments.module, arguments.priority, arguments.all)
            if arguments.json:
                print(json.dumps(records, ensure_ascii=False, indent=1))
            else:
                for record in records:
                    print(record["line"])
            return 0
        if arguments.command == "for":
            target = Path(arguments.path)
            if not target.is_absolute():
                target = Path.cwd() / target
            records = open_items_for(root, target, include_json=arguments.json)
            if arguments.json:
                print(json.dumps(records, ensure_ascii=False, indent=1))
            else:
                for line in records:
                    print(line)
            return 0
        if arguments.command == "overview":
            for line in overview(root):
                print(line)
            return 0
        if arguments.command == "sync":
            report = sync_command(root)
            code = 0
            for conflict_id, (module_text, root_text) in sorted(report.conflicts.items()):
                print(f"conflict {conflict_id}:")
                print(f"  module: {module_text}")
                print(f"  root:   {root_text}")
                code = 1
            for message in report.missing:
                print(message)
            return code
        if arguments.command == "check":
            problems = check_repo(root)
            for problem in problems:
                print(problem)
            return 1 if problems else 0
    except TodoError as error:
        print(f"todo: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
