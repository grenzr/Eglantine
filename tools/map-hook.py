#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

"""Show matching GPU map sections to agents when they touch GPU code."""

from contextlib import contextmanager
from dataclasses import dataclass, field
import glob
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import posixpath
import re
import subprocess
import sys
import tempfile
import time

try:
    import fcntl
except ImportError:
    fcntl = None

ROOT = Path(__file__).resolve().parent.parent
PRIMARY_MAP_REL = ".claude/skills/verify-eglantine-nvn/features/emulated-gpu.md"
FEATURES_DIR_REL = ".claude/skills/verify-eglantine-nvn/features"
STATE_DIRECTORY = "eglantine-map-hook"
STATE_MAX_AGE = 14 * 24 * 60 * 60
MAX_SECTIONS = 2
MAX_FOLDER_SECTIONS = 3
MAX_DELEGATE_SECTIONS = 3
MAX_PROMPT_SECTIONS = 2
MAX_CONTEXT_LINES = 40
MAX_TODOS = 3
MAX_TODO_LENGTH = 220
DELEGATE_TOOL = "mcp__t3-code__delegate_task"
BLOCK_MARKER = "Added by tools/map-hook.py"
GPU_PREFIXES = (
    "src/video_core/",
    "src/core/hle/nvn/",
    "src/shader_recompiler/",
    "src/tests/nvn/",
    "src/tests/video_core/",
    "src/tests/shader_recompiler/",
)
INLINE_CODE = re.compile(r"`([^`\n]+)`")
HEADING = re.compile(r"^(#{1,6})\s+(.*?)\s*#*\s*$")
SECTION_HEADING = re.compile(r"^##\s+(?!#)(.*?)\s*#*\s*$")
BULLET = re.compile(r"^\s*[-*]\s+([A-Za-z][A-Za-z ]*?)\s*:\s*(.*)$")
LEVEL_ONE = re.compile(r"^#\s+")
SRC_PATH = re.compile(r"(?<![A-Za-z0-9_.\-])src/[A-Za-z0-9_.\-/+*?]+")
REPO_PATH = re.compile(
    r"(?<![A-Za-z0-9_.\-])(?:src|tools|docs|hooks|\.claude|\.github|dist|CMakeModules|externals)/"
    r"[A-Za-z0-9_.\-/+*?]+")
TOKEN_CHARS = re.compile(r"[A-Za-z0-9_./*?+\-]+")
PATH_WORD = re.compile(r"[A-Za-z0-9_./*?+\-]")
SYMPTOM_FIELDS = ("emulated", "nvn", "tests")
STOPWORDS = set("""
a an and are as at be been but by can could did do does doing for from had has have
having he her here hers him his how i if in into is it its itself may might more most
must no nor not of off on once only or other our ours out over own same she should so
some such than that the their theirs them then there these they this those through to
too under until up very was we were what when where which while who whom why will with
without would you your yours also any after before all both each few per via see used
using use call calls called get gets got make makes made run runs running new old
""".split())
WEAK_WORDS = set("""
wrong missing black white slow build built failed error errors compiling draw data frame
update cpu gpu map image results write clear colour color low copy time game screen test bad broken memory shader texture
""".split())
HELPER_REPORT = re.compile(r'^\s*Delegated task "')
REPO_WORDS = (
    "eglantine", "nx2", "nvn", "vulkan", "shader", "gpu", "emulated", "emulator",
    "texture", "render", "cache", "frame", "sparse", "debug", "fix", "bug", "crash",
    "compile", "build", "test", "tests", "docs", "doc", "code", "repo", "repository",
    "codebase", "agent-guard", "checkout-guard", "map-hook", "review", "refactor",
    "implement", "edit", "file", "function", "parser", "warning", "error", "guard",
    "map", "branch", "commit", "worktree", "cmake", "ninja", "clang", "python",
    "script", "tool", "issue", "check", "change", "feature", "module", "class",
)


_TODO_CACHE = {}


@dataclass
class Pattern:
    text: str
    exact: bool
    directory: bool
    regex: object


@dataclass
class Section:
    title: str
    start_line: int
    lines: tuple
    patterns: tuple
    symptoms_text: str
    debug_line: str
    symptom_words: set = field(default_factory=set)
    symptom_phrases: set = field(default_factory=set)


@dataclass
class NvnEntry:
    map_rel: str
    heading: str
    line_number: int
    patterns: tuple


@dataclass
class MapData:
    sections: tuple
    nvn_entries: tuple


def expand_braces(token):
    match = re.search(r"\{([^{}]*)\}", token)
    if match is None:
        return [token]
    result = []
    for alternative in match.group(1).split(","):
        result.extend(expand_braces(token[:match.start()] + alternative + token[match.end():]))
    return result


def glob_regex(pattern):
    out = []
    index = 0
    while index < len(pattern):
        if pattern.startswith("**/", index):
            out.append("(?:.*/)?")
            index += 3
        elif pattern.startswith("**", index):
            out.append(".*")
            index += 2
        elif pattern[index] == "*":
            out.append("[^/]*")
            index += 1
        elif pattern[index] == "?":
            out.append("[^/]")
            index += 1
        else:
            out.append(re.escape(pattern[index]))
            index += 1
    return re.compile("".join(out) + "$")


def normalize_token(token):
    token = token.strip("`;:()[]\"',")
    if not token:
        return None
    if token.endswith("/..."):
        token = token[:-4] + "/"
    if token.startswith("./"):
        token = token[2:]
    if token in (".", "..", "..."):
        return None
    return token


def is_path_token(token):
    if not token or token in (".", "..", "..."):
        return False
    if not TOKEN_CHARS.fullmatch(token):
        return False
    if "/" in token or "*" in token or "?" in token:
        return True
    return re.search(r"\.[A-Za-z0-9_*]+$", token) is not None


def field_tokens(text):
    tokens = []
    seen = set()
    for span in INLINE_CODE.findall(text):
        for raw in re.split(r"[\s,;]+", span):
            token = normalize_token(raw)
            if token and is_path_token(token) and token not in seen:
                seen.add(token)
                tokens.append(token)
    for match in SRC_PATH.finditer(text):
        token = normalize_token(match.group(0))
        if token and token not in seen:
            seen.add(token)
            tokens.append(token)
    return tokens


def build_patterns(tokens):
    patterns = []
    for token in tokens:
        for expanded in expand_braces(token):
            directory = expanded.endswith("/")
            exact = not directory and not any(ch in expanded for ch in "*?[")
            patterns.append(Pattern(
                text=expanded,
                exact=exact,
                directory=directory,
                regex=glob_regex(expanded),
            ))
    return tuple(patterns)


def pattern_matches(pattern, rel, is_dir):
    text = pattern.text
    if pattern.directory:
        base = text.rstrip("/")
        if "/" in text:
            if is_dir:
                return (rel == base or rel.startswith(text)
                        or text.startswith(rel.rstrip("/") + "/"))
            return rel.startswith(text)
        if is_dir:
            return rel == base or rel.startswith(text) or posixpath.basename(rel) == base
        return posixpath.basename(rel).startswith(text)
    if "/" in text:
        if pattern.regex.match(rel):
            return True
        if is_dir:
            if pattern.regex.match(rel.rstrip("/") + "/x"):
                return True
            literal = re.split(r"[*?]", text)[0]
            return literal.startswith(rel.rstrip("/") + "/")
        return False
    if pattern.regex.match(posixpath.basename(rel)):
        return True
    if is_dir:
        literal = re.split(r"[*?]", text)[0]
        return literal.startswith(rel.rstrip("/") + "/")
    return False


def pattern_match_count(pattern, cache):
    key = pattern.text
    if key in cache:
        return cache[key]
    if pattern.exact:
        cache[key] = 1
        return 1
    try:
        if pattern.directory:
            query = pattern.text.rstrip("/") + "/**"
        elif "/" in pattern.text:
            query = pattern.text
        else:
            query = "**/" + pattern.text
        matches = glob.glob(query, root_dir=str(ROOT), recursive=True)
        count = max(1, len(matches))
    except (OSError, re.error):
        count = 10 ** 6
    cache[key] = count
    return count


def section_score(section, rel, is_dir, counts):
    best = None
    for pattern in section.patterns:
        if not pattern_matches(pattern, rel, is_dir):
            continue
        if pattern.exact:
            score = (0, 0, 0)
        else:
            score = (1, pattern_match_count(pattern, counts), len(pattern.text))
        if best is None or score < best:
            best = score
    return best


def matching_sections(map_data, rel, is_dir, counts):
    found = []
    for index, section in enumerate(map_data.sections):
        score = section_score(section, rel, is_dir, counts)
        if score is not None:
            found.append((score, index, section))
    found.sort(key=lambda item: (item[0], item[1]))
    return [(score, index, section) for score, index, section in found]


def too_broad(map_data, rel, is_dir):
    return is_dir and len(matching_sections(map_data, rel, is_dir, {})) > MAX_FOLDER_SECTIONS


def matching_nvn(map_data, rel, is_dir, counts):
    best_per_map = {}
    for entry in map_data.nvn_entries:
        best = None
        for pattern in entry.patterns:
            if not pattern_matches(pattern, rel, is_dir):
                continue
            if pattern.exact:
                score = (0, 0, 0)
            else:
                score = (1, pattern_match_count(pattern, counts), len(pattern.text))
            if best is None or score < best:
                best = score
        if best is None:
            continue
        current = best_per_map.get(entry.map_rel)
        if current is None or (best, entry.line_number) < (current[0], current[1].line_number):
            best_per_map[entry.map_rel] = (best, entry)
    return [entry for _, entry in sorted(best_per_map.values(), key=lambda item: item[0])]


def parse_section_fields(section_lines):
    fields = {}
    debug_line = ""
    for line in section_lines:
        match = BULLET.match(line)
        if not match:
            continue
        key = match.group(1).strip().lower()
        value = match.group(2).strip()
        if key not in fields:
            fields[key] = value
        if key == "debug" and not debug_line:
            debug_line = line.strip()
    return fields, debug_line


def parse_primary_map(text):
    lines = text.splitlines()
    raw_sections = []
    current = None

    def finish():
        nonlocal current
        if current is None:
            return
        section_lines = list(current["lines"])
        while section_lines and not section_lines[-1].strip():
            section_lines.pop()
        raw_sections.append((current["title"], current["start_line"], section_lines))
        current = None

    for number, line in enumerate(lines, 1):
        match = SECTION_HEADING.match(line)
        if match:
            finish()
            current = {"title": match.group(1).strip(), "start_line": number, "lines": [line]}
            continue
        if current is not None and LEVEL_ONE.match(line):
            finish()
            continue
        if current is not None:
            current["lines"].append(line)
    finish()
    sections = []
    for title, start_line, section_lines in raw_sections:
        if not title:
            continue
        fields, debug_line = parse_section_fields(section_lines)
        tokens = []
        for field_name in SYMPTOM_FIELDS:
            value = fields.get(field_name, "")
            if value:
                tokens.extend(field_tokens(value))
        symptoms = fields.get("symptoms", "")
        symptom_words, symptom_phrases = extract_symptoms(symptoms)
        sections.append(Section(
            title=title,
            start_line=start_line,
            lines=tuple(section_lines),
            patterns=build_patterns(tokens),
            symptoms_text=symptoms,
            debug_line=debug_line,
            symptom_words=symptom_words,
            symptom_phrases=symptom_phrases,
        ))
    return tuple(sections)


def parse_nvn_entries(path, map_rel):
    try:
        text = path.read_text(encoding="utf-8", errors="replace")
    except OSError:
        return []
    entries = []
    heading = ""
    for number, line in enumerate(text.splitlines(), 1):
        heading_match = HEADING.match(line)
        if heading_match:
            heading = heading_match.group(2).strip()
            continue
        tokens = field_tokens(line)
        if not tokens:
            continue
        entries.append(NvnEntry(
            map_rel=map_rel,
            heading=heading,
            line_number=number,
            patterns=build_patterns(tokens),
        ))
    return entries


def load_map():
    primary = ROOT / PRIMARY_MAP_REL
    if not primary.is_file():
        return None
    try:
        text = primary.read_text(encoding="utf-8", errors="replace")
    except OSError:
        return None
    features = ROOT / FEATURES_DIR_REL
    entries = []
    if features.is_dir():
        try:
            paths = sorted(features.glob("*.md"))
        except OSError:
            paths = []
        for path in paths:
            if path.name.lower() == "readme.md":
                continue
            try:
                map_rel = path.relative_to(ROOT).as_posix()
            except ValueError:
                map_rel = path.as_posix()
            if map_rel == PRIMARY_MAP_REL:
                continue
            entries.extend(parse_nvn_entries(path, map_rel))
    return MapData(sections=parse_primary_map(text), nvn_entries=tuple(entries))


def normalize_words(text):
    return re.findall(r"[a-z0-9_]+", text.lower())


def extract_symptoms(text):
    words = set()
    phrases = set()
    if not text:
        return words, phrases
    for span in INLINE_CODE.findall(text):
        tokens = tuple(normalize_words(span))
        if len(tokens) >= 2:
            phrases.add(tokens)
        for token in tokens:
            if token not in STOPWORDS and len(token) >= 2:
                words.add(token)
    for fragment in re.split(r"[,;|\n]+", text):
        tokens = normalize_words(fragment)
        for token in tokens:
            if token not in STOPWORDS and len(token) >= 2:
                words.add(token)
        if 2 <= len(tokens) <= 6 and any(token not in STOPWORDS for token in tokens):
            phrases.add(tuple(tokens))
        for size in (2, 3):
            for start in range(0, max(0, len(tokens) - size + 1)):
                sequence = tuple(tokens[start:start + size])
                if sequence[0] in STOPWORDS or sequence[-1] in STOPWORDS:
                    continue
                if all(token in STOPWORDS for token in sequence):
                    continue
                if any(len(token) < 2 and not token.isdigit() for token in sequence):
                    continue
                phrases.add(sequence)
    return words, phrases


def contains_sequence(tokens, sequence):
    size = len(sequence)
    if size == 0 or size > len(tokens):
        return False
    first = sequence[0]
    for index in range(0, len(tokens) - size + 1):
        if tokens[index] == first and tuple(tokens[index:index + size]) == sequence:
            return True
    return False


def symptom_matches(map_data, text):
    prompt_tokens = normalize_words(text)
    prompt_set = set(prompt_tokens)
    found = []
    for index, section in enumerate(map_data.sections):
        matched_words = section.symptom_words & prompt_set
        matched_phrases = [
            phrase for phrase in section.symptom_phrases
            if contains_sequence(prompt_tokens, phrase)
        ]
        qualifies = bool(matched_phrases) or (
            len(matched_words) >= 2 and bool(matched_words - WEAK_WORDS))
        if not qualifies:
            continue
        found.append((len(matched_phrases), len(matched_words), index, section))
    found.sort(key=lambda item: (-item[0], -item[1], item[2]))
    return found


def normalize_rel(raw):
    if not isinstance(raw, str):
        return None
    value = raw.strip().strip("'\"")
    if not value:
        return None
    trailing_dir = value.endswith("/") or value.endswith("\\")
    value = value.replace("\\", "/")
    root = str(ROOT).replace("\\", "/").rstrip("/")
    if value == root:
        return None
    if value.startswith(root + "/"):
        value = value[len(root) + 1:]
    elif value.startswith("/"):
        if "/src/" in value:
            value = value[value.index("/src/") + 1:]
        else:
            return None
    elif value.startswith("./"):
        value = value[2:]
    value = value.rstrip("/")
    if not value:
        return None
    value = posixpath.normpath(value)
    if value in ("", ".") or value.startswith("../") or value.startswith("/"):
        return None
    is_dir = trailing_dir
    if not is_dir:
        try:
            is_dir = (ROOT / value).is_dir()
        except OSError:
            is_dir = False
    return value, is_dir


def gpu_relevant(rel):
    return any(rel == prefix.rstrip("/") or rel.startswith(prefix) for prefix in GPU_PREFIXES)


def event_paths(tool_name, tool_input):
    if not isinstance(tool_input, dict):
        return []
    raw_paths = []
    if tool_name in ("Read", "Edit", "Write"):
        raw = tool_input.get("file_path")
        if isinstance(raw, str):
            raw_paths.append(raw)
    elif tool_name == "Bash":
        command = tool_input.get("command")
        if isinstance(command, str):
            raw_paths.extend(match.group(0) for match in REPO_PATH.finditer(command.replace("\\", "/")))
    elif tool_name in ("Grep", "Glob"):
        raw = tool_input.get("path")
        if isinstance(raw, str):
            raw_paths.append(raw)
    paths = []
    seen = set()
    for raw in raw_paths:
        normalized = normalize_rel(raw.rstrip(".,;:"))
        if normalized is None:
            continue
        rel, is_dir = normalized
        key = (rel, is_dir)
        if key in seen:
            continue
        seen.add(key)
        paths.append((rel, is_dir))
    return paths


def text_paths(text):
    paths = []
    seen = set()
    for match in SRC_PATH.finditer(text.replace("\\", "/")):
        normalized = normalize_rel(match.group(0).rstrip(".,;:"))
        if normalized is None:
            continue
        rel, is_dir = normalized
        key = (rel, is_dir)
        if key in seen:
            continue
        seen.add(key)
        paths.append((rel, is_dir))
    return paths


def section_block(section):
    return [f"GPU map section {PRIMARY_MAP_REL}:{section.start_line}:", *section.lines]


def nvn_block(entry):
    heading = entry.heading or "(no heading)"
    return [f"GPU map {entry.map_rel}: {heading}"]


def default_state():
    return {"shown": [], "prompted": [], "unmapped": []}


def state_name(session_id):
    return hashlib.sha256(str(session_id).encode("utf-8")).hexdigest() + ".json"


def state_directory():
    try:
        result = subprocess.run(
            ["git", "rev-parse", "--git-path", STATE_DIRECTORY],
            cwd=str(ROOT),
            capture_output=True,
            text=True,
            env={**os.environ, "GIT_OPTIONAL_LOCKS": "0"},
            shell=False,
        )
    except OSError:
        return None
    if result.returncode != 0:
        return None
    value = result.stdout.strip()
    if not value:
        return None
    path = Path(value)
    if not path.is_absolute():
        path = ROOT / path
    return path


def state_file(session_id):
    directory = state_directory()
    if directory is None:
        return None
    return directory / state_name(session_id)


def prune_states(directory):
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


def load_state_file(path):
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, ValueError, UnicodeDecodeError):
        return default_state()
    if not isinstance(data, dict):
        return default_state()
    state = default_state()
    for key in state:
        value = data.get(key)
        if isinstance(value, list) and all(isinstance(item, str) for item in value):
            state[key] = list(dict.fromkeys(value))
    return state


def save_state_file(path, state):
    directory = path.parent
    directory.mkdir(parents=True, exist_ok=True)
    descriptor, temporary = tempfile.mkstemp(
        prefix=f".{path.name}.", suffix=".tmp", dir=str(directory))
    try:
        with os.fdopen(descriptor, "w", encoding="utf-8") as handle:
            json.dump(state, handle, ensure_ascii=False)
        os.replace(temporary, path)
    except BaseException:
        try:
            os.unlink(temporary)
        except OSError:
            pass
        raise


@contextmanager
def directory_lock(directory):
    handle = None
    try:
        directory.mkdir(parents=True, exist_ok=True)
        if fcntl is not None:
            handle = open(directory / ".lock", "a+")
            fcntl.flock(handle.fileno(), fcntl.LOCK_EX)
    except OSError:
        if handle is not None:
            handle.close()
            handle = None
    try:
        yield
    finally:
        if handle is not None:
            try:
                fcntl.flock(handle.fileno(), fcntl.LOCK_UN)
            except OSError:
                pass
            handle.close()


def state_update(session_id, action):
    directory = state_directory()
    if directory is None:
        return action(default_state())
    with directory_lock(directory):
        prune_states(directory)
        path = directory / state_name(session_id)
        state = load_state_file(path)
        before = json.dumps(state, sort_keys=True, ensure_ascii=False)
        result = action(state)
        after = json.dumps(state, sort_keys=True, ensure_ascii=False)
        if after != before:
            save_state_file(path, state)
        return result


def add_unique(collection, value):
    if value not in collection:
        collection.append(value)


def fit_lines(candidates, unmapped_candidates, limit=MAX_CONTEXT_LINES):
    lines = []
    included = []
    included_unmapped = []
    for kind, key, block in candidates:
        if len(lines) + len(block) <= limit:
            lines.extend(block)
            included.append((kind, key))
        elif not lines:
            trimmed = block[:max(0, limit - 1)]
            lines.extend(trimmed)
            lines.append("... section truncated; open the map file for the rest")
            included.append((kind, key))
        if len(lines) >= limit:
            break
    for rel, line in unmapped_candidates:
        if len(lines) >= limit:
            break
        lines.append(line)
        included_unmapped.append(rel)
    return lines[:limit], included, included_unmapped


def load_todo_module():
    script = ROOT / "tools" / "todo.py"
    try:
        if not script.is_file():
            return None
        stat = script.stat()
    except OSError:
        return None
    key = (str(script), str(ROOT), stat.st_mtime_ns, stat.st_size)
    cached = _TODO_CACHE.get(key)
    if cached is not None:
        return cached
    try:
        spec = importlib.util.spec_from_file_location("eglantine_todo", script)
        if spec is None or spec.loader is None:
            return None
        module = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(module)
    except Exception:
        return None
    _TODO_CACHE.clear()
    _TODO_CACHE[key] = module
    return module


def todo_records(todo, rel):
    try:
        records = todo.open_items_for(ROOT, rel, include_json=True)
    except Exception:
        return []
    return records if isinstance(records, list) else []


def shorten_todo(line):
    if len(line) <= MAX_TODO_LENGTH:
        return line
    identifier = re.search(r"(?:^|\s)(id:\S+)", line)
    shortened = line[:MAX_TODO_LENGTH].rstrip() + "..."
    if identifier and identifier.group(1) not in shortened:
        shortened += f" {identifier.group(1)}"
    return shortened


def todo_lines(paths, shown):
    todo = load_todo_module()
    if todo is None:
        return []
    fresh = []
    fresh_keys = set()
    totals = {}
    for rel, is_dir in paths:
        if is_dir:
            continue
        records = todo_records(todo, rel)
        if not records:
            continue
        for record in records:
            line = record.get("line")
            if not isinstance(line, str) or not line:
                continue
            module_key = record.get("module_name") or record.get("module") or "root"
            totals[module_key] = max(totals.get(module_key, 0), len(records))
            key = "todo:" + hashlib.sha256(line.encode("utf-8")).hexdigest()[:16]
            if key in shown or key in fresh_keys:
                continue
            fresh_keys.add(key)
            fresh.append((key, rel, line, module_key))
    if not fresh:
        return []
    lines = ["Open to-dos for this module (python3 -I tools/todo.py for "
             f"{fresh[0][1]}; finish one with done <id>):"]
    displayed = fresh[:MAX_TODOS]
    for _, _, line, _ in displayed:
        lines.append(f"- {shorten_todo(line)}")
    first_module = fresh[0][3]
    displayed_first = sum(1 for item in displayed if item[3] == first_module)
    total_first = totals.get(first_module, len(fresh))
    more = max(0, total_first - displayed_first)
    if more == 0 and len(fresh) > MAX_TODOS:
        more = len(fresh) - MAX_TODOS
    if more > 0:
        lines.append(
            f"- and {more} more open in {first_module} "
            f"(python3 -I tools/todo.py list --module {first_module})")
    shown.extend(item[0] for item in fresh)
    return lines


def handle_path_pretooluse(event, map_data):
    tool_name = event.get("tool_name")
    tool_input = event.get("tool_input")
    paths = event_paths(tool_name, tool_input)
    if not paths:
        return 0
    relevant = [(rel, is_dir) for rel, is_dir in paths
                if gpu_relevant(rel) and not too_broad(map_data, rel, is_dir)]
    session_id = event.get("session_id", "")
    if not isinstance(session_id, str):
        session_id = str(session_id)

    def action(state):
        shown = set(state["shown"])
        todos = todo_lines(paths, state["shown"])
        unmapped = set(state["unmapped"])
        counts = {}
        candidates = []
        unmapped_candidates = []
        for rel, is_dir in relevant:
            if len(candidates) >= MAX_SECTIONS:
                break
            sections = matching_sections(map_data, rel, is_dir, counts)
            if sections:
                for _, _, section in sections:
                    if len(candidates) >= MAX_SECTIONS:
                        break
                    if section.title in shown:
                        continue
                    if any(key == section.title for kind, key, _ in candidates if kind == "section"):
                        continue
                    candidates.append(("section", section.title, section_block(section)))
                continue
            nvn_hits = matching_nvn(map_data, rel, is_dir, counts)
            if nvn_hits:
                for entry in nvn_hits:
                    if len(candidates) >= MAX_SECTIONS:
                        break
                    key = f"nvn:{entry.map_rel}:{entry.heading}"
                    if key in shown:
                        continue
                    if any(existing == key for _, existing, _ in candidates):
                        continue
                    candidates.append(("nvn", key, nvn_block(entry)))
                continue
            if rel not in unmapped:
                unmapped_candidates.append((
                    rel,
                    f"GPU file {rel} is unmapped; add it to the map when its behavior is learned.",
                ))
        lines, included, included_unmapped = fit_lines(candidates, unmapped_candidates)
        lines = lines + todos
        if not lines:
            return None
        for kind, key in included:
            if kind == "section":
                add_unique(state["shown"], key)
            else:
                add_unique(state["shown"], key)
        for rel in included_unmapped:
            add_unique(state["unmapped"], rel)
        return "\n".join(lines)

    context = state_update(session_id, action)
    if context:
        emit({
            "hookSpecificOutput": {
                "hookEventName": "PreToolUse",
                "additionalContext": context,
            }
        })
    return 0


def task_concerns_repo(task, has_match):
    if has_match:
        return True
    lowered = task.lower()
    if any(fragment in lowered for fragment in ("src/", "tools/", "docs/", ".claude/")):
        return True
    return any(re.search(rf"\b{re.escape(word)}", lowered) for word in REPO_WORDS)


def handle_delegate(event, map_data):
    tool_input = event.get("tool_input")
    if not isinstance(tool_input, dict):
        return 0
    task = tool_input.get("task")
    if not isinstance(task, str) or not task.strip():
        return 0
    if BLOCK_MARKER in task:
        return 0
    counts = {}
    candidates = []
    matched_keys = set()
    paths = text_paths(task)
    for rel, is_dir in paths:
        if not gpu_relevant(rel) or too_broad(map_data, rel, is_dir):
            continue
        sections = matching_sections(map_data, rel, is_dir, counts)
        if sections:
            for score, index, section in sections:
                if section.title in matched_keys:
                    continue
                matched_keys.add(section.title)
                candidates.append((score, index, "section", section.title, section_block(section)))
            continue
        for entry in matching_nvn(map_data, rel, is_dir, counts):
            key = f"nvn:{entry.map_rel}:{entry.heading}"
            if key in matched_keys:
                continue
            matched_keys.add(key)
            candidates.append(((1, 0, len(entry.map_rel)), len(map_data.sections), "nvn", key,
                               nvn_block(entry)))
    candidates.sort(key=lambda item: (item[0], item[1]))
    for phrase_count, word_count, index, section in symptom_matches(map_data, task):
        if section.title in matched_keys:
            continue
        matched_keys.add(section.title)
        candidates.append(((-phrase_count, -word_count, index), len(map_data.sections) + index,
                           "section", section.title, section_block(section)))
    chosen = candidates[:MAX_DELEGATE_SECTIONS]
    lines = [
        BLOCK_MARKER,
        f"Open the map before searching: {PRIMARY_MAP_REL}",
    ]
    if chosen:
        lines.append("Relevant map sections:")
        for _, _, _, _, block in chosen:
            lines.extend(block)
    lines.extend([
        "",
        "- NVN is the reference when it is right and the emulated GPU is wrong.",
        "- Before finishing run `python3 -I tools/agent-guard.py check` and report its result.",
        "- Do not commit, push, or create worktrees.",
    ])
    if not task_concerns_repo(task, bool(chosen)):
        return 0
    extended = task.rstrip() + "\n\n" + "\n".join(lines) + "\n"
    updated = dict(tool_input)
    updated["task"] = extended
    emit({
        "hookSpecificOutput": {
            "hookEventName": "PreToolUse",
            "updatedInput": updated,
        }
    })
    return 0


def handle_prompt(event, map_data):
    prompt = event.get("prompt")
    if not isinstance(prompt, str) or not prompt.strip() or HELPER_REPORT.match(prompt):
        return 0
    matches = symptom_matches(map_data, prompt)
    if not matches:
        return 0
    session_id = event.get("session_id", "")
    if not isinstance(session_id, str):
        session_id = str(session_id)

    def action(state):
        shown = set(state["prompted"])
        chosen = []
        for _, _, index, section in matches:
            if section.title in shown:
                continue
            shown.add(section.title)
            chosen.append(section)
            if len(chosen) >= MAX_PROMPT_SECTIONS:
                break
        if not chosen:
            return None
        lines = []
        for section in chosen:
            lines.append(f"## {section.title}")
            lines.append(f"{PRIMARY_MAP_REL}:{section.start_line}")
            if section.debug_line:
                lines.append(section.debug_line)
            add_unique(state["prompted"], section.title)
        return "\n".join(lines)

    context = state_update(session_id, action)
    if context:
        emit({
            "hookSpecificOutput": {
                "hookEventName": "UserPromptSubmit",
                "additionalContext": context,
            }
        })
    return 0


def handle_session_start(event):
    session_id = event.get("session_id", "")
    if not isinstance(session_id, str):
        session_id = str(session_id)
    source = event.get("source")

    def action(state):
        if source in ("compact", "resume", "clear"):
            state["shown"] = []
            state["prompted"] = []
            state["unmapped"] = []
        return None

    state_update(session_id, action)
    return 0


def emit(payload):
    print(json.dumps(payload, ensure_ascii=False))


def hook_event(event):
    if not isinstance(event, dict):
        return 0
    name = event.get("hook_event_name")
    if name == "SessionStart":
        return handle_session_start(event)
    if name == "UserPromptSubmit":
        map_data = load_map()
        if map_data is None:
            return 0
        return handle_prompt(event, map_data)
    if name == "PreToolUse":
        map_data = load_map()
        if map_data is None:
            return 0
        if event.get("tool_name") == DELEGATE_TOOL:
            return handle_delegate(event, map_data)
        return handle_path_pretooluse(event, map_data)
    return 0


def read_event():
    try:
        data = json.load(sys.stdin)
    except (ValueError, OSError, UnicodeDecodeError):
        return None
    return data if isinstance(data, dict) else None


def cli_path_argument(argument):
    if "/" in argument or "*" in argument or "?" in argument:
        return True
    if Path(argument).suffix.lower() in (".c", ".cpp", ".h", ".hpp", ".inc", ".md", ".mdx", ".py"):
        return True
    try:
        return (ROOT / argument).exists()
    except OSError:
        return False


def show_command(arguments):
    map_data = load_map()
    if map_data is None:
        return 0
    counts = {}
    path_arguments = []
    word_arguments = []
    for argument in arguments:
        if cli_path_argument(argument):
            path_arguments.append(argument)
        else:
            word_arguments.append(argument)
    blocks = []
    seen_sections = set()
    for raw in path_arguments:
        normalized = normalize_rel(raw)
        if normalized is None:
            continue
        rel, is_dir = normalized
        sections = matching_sections(map_data, rel, is_dir, counts)
        if sections:
            for _, _, section in sections:
                if section.title in seen_sections:
                    continue
                seen_sections.add(section.title)
                blocks.append(list(section.lines))
        else:
            for entry in matching_nvn(map_data, rel, is_dir, counts):
                blocks.append(nvn_block(entry))
    query = " ".join(word_arguments)
    if query and query.split():
        for _, _, _, section in symptom_matches(map_data, query):
            if section.title in seen_sections:
                continue
            seen_sections.add(section.title)
            blocks.append(list(section.lines))
        query_words = {word for word in normalize_words(query) if word not in STOPWORDS}
        if query_words:
            for section in map_data.sections:
                if section.title in seen_sections:
                    continue
                title_words = set(normalize_words(section.title)) - STOPWORDS
                if title_words & query_words:
                    seen_sections.add(section.title)
                    blocks.append(list(section.lines))
    if blocks:
        print("\n\n".join("\n".join(block) for block in blocks))
    return 0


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
            print(f"map-hook: {error}", file=sys.stderr)
            return 0
    if subcommand == "show":
        try:
            return show_command(arguments[1:])
        except Exception as error:
            print(f"map-hook: {error}", file=sys.stderr)
            return 0
    return 0


if __name__ == "__main__":
    sys.exit(main())
