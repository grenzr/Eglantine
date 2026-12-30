#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

"""Check that paths, links, sidebar entries, test tags, NVN feature map entries and environment variables in docs match the code.

    knowledge.py check    exit 1 and print file:line: message for each problem
"""

import argparse
from dataclasses import dataclass
import functools
import json
from pathlib import Path
import posixpath
import re
import subprocess
import sys
from urllib.parse import unquote

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import ui_map

ALLOWLIST = ROOT / "tools/knowledge-allow.json"
ENV_DOC = "docs/EnvFlags.mdx"
SIDEBAR = "docs/_sidebars.json"
SIDEBAR_IGNORED_DOCS = frozenset({"index", "README"})
NUMBER_PREFIX = re.compile(r"^\d+\s*[-_.]+\s*([^-_.\s].*)$")
DATE_PREFIX = re.compile(r"^\d+[-_.]\d+")
NVN_DIR = ".claude/skills/verify-eglantine-nvn"
NVN_FEATURES = f"{NVN_DIR}/features"
NVN_SKILL = f"{NVN_DIR}/SKILL.md"
EMU_MAP = f"{NVN_FEATURES}/emulated-gpu.md"
EMU_FIELDS = ("Symptoms", "Emulated", "NVN", "Contract", "References", "Debug", "Tests")
EMU_FIELD_LINE = re.compile(r"^- (" + "|".join(EMU_FIELDS) + r"):\s*(.*)$")
EMU_SECTION_LINE = re.compile(r"^##\s+(\S.*?)\s*$")
EMU_SOURCE_DIRS = (
    "src/video_core/texture_cache/",
    "src/video_core/buffer_cache/",
    "src/video_core/engines/",
)
EMU_SOURCE_GLOB = "src/video_core/nx2*.cpp"
EMU_SOURCE_EXACT = "src/video_core/memory_manager.cpp"
EMU_RENDERER_NVN = "src/video_core/renderer_vulkan/nvn/"
SYMBOL = re.compile(r"[A-Za-z_][A-Za-z0-9_]{3,}")
FILE_SUFFIXES = (".cpp", ".h", ".hpp", ".inc", ".md", ".mdx", ".py", ".comp", ".frag", ".vert",
                 ".glsl", ".json", ".txt")
TOP_LEVEL_DOCS = {"AGENTS.md", "CONTRIBUTING.md", "README.md", "ROADMAP.md"}
PATH_PREFIXES = (
    "src/",
    "tools/",
    "docs/",
    "hooks/",
    ".claude/",
    ".github/",
    "vtx-hle/",
    "externals/",
    "CMakeModules/",
    "dist/",
)
NVN_SOURCE_DIRS = (
    "src/core/hle/nvn/",
    "src/video_core/nvn/",
    "src/video_core/renderer_vulkan/nvn/",
)
ENV_READ_PREFIX = "EDEN_NX2_"
EXCLUDED_ENV_FILES = {
    "tools/knowledge.py",
    "tools/test_knowledge.py",
    "tools/knowledge-allow.json",
}
DOCUMENT_SUFFIXES = {".md", ".mdx"}
INLINE_CODE = re.compile(r"(?<!`)`([^`\n]+)`(?!`)")
LINK = re.compile(r"!?\[[^\]]*\]\(\s*(<[^>]*>|[^)\s]+)(?:\s+[\"'][^)]*)?\)")
FENCE = re.compile(r"^\s*(`{3,}|~{3,})")
ENV_NAME = re.compile(r"(?:EDEN|EGLANTINE)_[A-Z0-9_]+")
QUOTED_ENV_NAME = re.compile(r"([\"'])((?:EDEN|EGLANTINE)_[A-Z0-9_]+)\1")
TRY_SWITCH_CALL = re.compile(r"TrySwitchEnabled\s*\(\s*\"(TRY_[A-Z0-9_]+)\"")
TAG_BODY = r"\[!?(?:\.[A-Za-z0-9_][A-Za-z0-9_.\-]*|[A-Za-z][A-Za-z0-9_.\-]*)\]"
TAG_EXPRESSION = re.compile(
    rf"^\s*(?:~?\s*{TAG_BODY})(?:\s*(?:,|~~|\|)?\s*~?{TAG_BODY})*\s*$")
TAG_TOKEN = re.compile(
    r"\[!?(?:\.[A-Za-z0-9_][A-Za-z0-9_.\-]*|[A-Za-z][A-Za-z0-9_.\-]*)\]")
TEST_CASE = re.compile(r"\bTEST_CASE(?:_METHOD|_TEMPLATE)?\s*\(")
FILE_TOKEN = re.compile(r"(?<![\w./-])([A-Za-z0-9_./*-]+\.(?:cpp|h|hpp|inc))")


@dataclass(frozen=True)
class Problem:
    check: str
    file: str
    line: int
    value: str
    message: str

    def render(self):
        return f"{self.file}:{self.line}: {self.message}"


def strip_fences(text):
    result = []
    fence = None
    for line in text.splitlines(keepends=True):
        match = FENCE.match(line)
        if match:
            token = match.group(1)
            if fence is None:
                fence = token[0]
            elif token[0] == fence:
                fence = None
            result.append("\n" if line.endswith("\n") else "")
        else:
            result.append(line if fence is None else ("\n" if line.endswith("\n") else ""))
    return "".join(result)


def scanned_files(files):
    return sorted(
        path for path in files
        if path in TOP_LEVEL_DOCS
        or (path.startswith("docs/") and path.endswith((".md", ".mdx")))
        or (path.startswith(".claude/") and path.endswith(".md")))


def directories_of(files):
    result = set()
    for path in files:
        parts = path.split("/")
        for index in range(1, len(parts)):
            result.add("/".join(parts[:index]))
    return result


def expand_braces(token):
    match = re.search(r"\{([^{}]*)\}", token)
    if match is None:
        return [token]
    result = []
    for alternative in match.group(1).split(","):
        result.extend(expand_braces(token[:match.start()] + alternative + token[match.end():]))
    return result


@functools.lru_cache(maxsize=None)
def glob_regex(pattern):
    out = []
    index = 0
    while index < len(pattern):
        if pattern.startswith("**", index):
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


def path_token(token):
    token = token.rstrip(".,;")
    token = token.split("#", 1)[0]
    token = re.sub(r":\d+(?:-\d+)?$", "", token)
    return token


def missing_path_parts(token, files, directories):
    want_directory = token.endswith("/")
    raw = token[:-1] if want_directory else token
    missing = []
    for alternative in expand_braces(raw):
        if any(character in alternative for character in "*?"):
            expression = glob_regex(alternative)
            pool = directories if want_directory else (files | directories)
            if not any(expression.match(path) for path in pool):
                missing.append(alternative)
        elif want_directory:
            if alternative not in directories:
                missing.append(alternative)
        elif alternative not in files and alternative not in directories:
            missing.append(alternative)
    return missing


def check_paths(path, text, files):
    directories = directories_of(files)
    problems = []
    lines = strip_fences(text).splitlines()
    for number, line in enumerate(lines, 1):
        for match in INLINE_CODE.finditer(line):
            span = match.group(1)
            if any(character in span for character in "<>$") or "..." in span:
                continue
            words = span.strip().split()
            if not words or not words[0].startswith(PATH_PREFIXES):
                continue
            token = path_token(words[0])
            if not token or not token.startswith(PATH_PREFIXES):
                continue
            missing = missing_path_parts(token, files, directories)
            if missing:
                expected = missing[0] if len(missing) == 1 else ", ".join(missing)
                problems.append(Problem(
                    "paths", path, number, token,
                    f"`{span.strip()}` names a path that is not a tracked file or directory "
                    f"(missing {expected}); fix the path or remove it from the docs"))
    return problems


def link_resolves(source, target, files):
    target = unquote(target)
    target = target.split("#", 1)[0].split("?", 1)[0]
    if not target:
        return True
    if target.startswith("/"):
        candidate = posixpath.normpath(posixpath.join("docs", target.lstrip("/")))
    else:
        candidate = posixpath.normpath(posixpath.join(posixpath.dirname(source), target))
    if candidate in files:
        return True
    stripped = candidate.rstrip("/")
    for extra in (".mdx", ".md"):
        if candidate + extra in files:
            return True
    for extra in ("/README.mdx", "/index.mdx", "/README.md", "/index.md"):
        if stripped + extra in files:
            return True
    return False


def check_links(path, text, files):
    problems = []
    lines = strip_fences(text).splitlines()
    for number, line in enumerate(lines, 1):
        for match in LINK.finditer(line):
            target = match.group(1).strip("<>")
            if not target or target.startswith(("#", "//")):
                continue
            if re.match(r"^[A-Za-z][A-Za-z0-9+.-]*:", target):
                continue
            if link_resolves(path, target, files):
                continue
            problems.append(Problem(
                "links", path, number, target,
                f"link target `{target}` does not resolve; fix the link or the target file"))
    return problems


def strip_number_prefix(part):
    if DATE_PREFIX.match(part):
        return part
    match = NUMBER_PREFIX.match(part)
    return match.group(1) if match else part


def sidebar_doc_id(path):
    relative = path[len("docs/"):]
    stem = relative.rsplit(".", 1)[0]
    return "/".join(strip_number_prefix(part) for part in stem.split("/"))


def sidebar_entries(node, ids, directories):
    if isinstance(node, list):
        for item in node:
            sidebar_entries(item, ids, directories)
    elif isinstance(node, str):
        ids.append(node)
    elif isinstance(node, dict):
        kind = node.get("type")
        if kind == "autogenerated":
            directory = node.get("dirName")
            if isinstance(directory, str):
                directories.append(directory)
            return
        if isinstance(node.get("id"), str):
            ids.append(node["id"])
        if "items" in node:
            sidebar_entries(node["items"], ids, directories)
        if "link" in node:
            sidebar_entries(node["link"], ids, directories)
        if kind is None:
            for value in node.values():
                if isinstance(value, list):
                    sidebar_entries(value, ids, directories)


def in_autogenerated(doc_id, directory):
    if directory == ".":
        return True
    return doc_id == directory or doc_id.startswith(directory + "/")


def check_sidebar(text, paths):
    if text is None:
        return [Problem(
            "sidebar", SIDEBAR, 1, SIDEBAR,
            f"{SIDEBAR} is missing; add it so the documentation site has a sidebar")]
    try:
        config = json.loads(text)
    except ValueError as error:
        return [Problem(
            "sidebar", SIDEBAR, 1, SIDEBAR, f"{SIDEBAR} is not valid JSON: {error}")]
    ids = []
    directories = []
    sidebar_entries(config, ids, directories)
    docs = {}
    for path in sorted(paths):
        if path.startswith("docs/") and path.endswith((".md", ".mdx")):
            doc_id = sidebar_doc_id(path)
            if doc_id not in SIDEBAR_IGNORED_DOCS:
                docs[doc_id] = path
    problems = []
    seen = set()
    for doc_id in ids:
        if doc_id in seen:
            problems.append(Problem(
                "sidebar", SIDEBAR, 1, doc_id,
                f"{SIDEBAR} lists `{doc_id}` more than once; keep it in one place"))
            continue
        seen.add(doc_id)
        if doc_id not in docs:
            problems.append(Problem(
                "sidebar", SIDEBAR, 1, doc_id,
                f"{SIDEBAR} lists `{doc_id}` but no document has that id; use the file path "
                "without extension and numeric prefixes, or remove the entry"))
    covered = set(seen)
    for directory in directories:
        matched = {doc_id for doc_id in docs if in_autogenerated(doc_id, directory)}
        if not matched:
            problems.append(Problem(
                "sidebar", SIDEBAR, 1, directory,
                f"{SIDEBAR} autogenerates `{directory}` but no document is under it"))
        covered |= matched
    for doc_id, path in sorted(docs.items()):
        if doc_id not in covered:
            problems.append(Problem(
                "sidebar", SIDEBAR, 1, doc_id,
                f"`{path}` is not in {SIDEBAR}; add `{doc_id}` under a category"))
    return problems


def documented_tags(text):
    result = []
    seen = set()
    for number, line in enumerate(strip_fences(text).splitlines(), 1):
        spans = [match.group(1) for match in INLINE_CODE.finditer(line)]
        spans.extend(match.group(1) for match in re.finditer(r"\"([^\"\n]+)\"", line))
        for span in spans:
            content = span.strip()
            if len(content) >= 2 and content[0] == '"' and content[-1] == '"':
                content = content[1:-1].strip()
            if not TAG_EXPRESSION.match(content):
                continue
            for match in TAG_TOKEN.finditer(content):
                tag = match.group(0)
                if tag not in seen:
                    seen.add(tag)
                    result.append((number, tag))
    return result


def test_case_tags(text):
    result = set()
    for match in TEST_CASE.finditer(text):
        index = match.end()
        depth = 1
        in_string = False
        escaped = False
        start = None
        literals = []
        while index < len(text) and depth > 0:
            character = text[index]
            if in_string:
                if escaped:
                    escaped = False
                elif character == "\\":
                    escaped = True
                elif character == '"':
                    literals.append(text[start:index])
                    in_string = False
            elif character == '"':
                in_string = True
                start = index + 1
            elif character == "(":
                depth += 1
            elif character == ")":
                depth -= 1
            elif character == "/" and index + 1 < len(text) and text[index + 1] == "/":
                newline = text.find("\n", index)
                index = len(text) if newline < 0 else newline
            elif character == "/" and index + 1 < len(text) and text[index + 1] == "*":
                end = text.find("*/", index + 2)
                index = len(text) if end < 0 else end + 1
            index += 1
        for literal in literals[1:]:
            for tag in re.finditer(r"\[([^\[\]]+)\]", literal):
                result.add(f"[{tag.group(1)}]")
    return result


def check_tags(docs, test_texts):
    defined = set()
    for text in test_texts.values():
        defined |= test_case_tags(text)
    problems = []
    for path in sorted(docs):
        for number, tag in documented_tags(docs[path]):
            if tag not in defined:
                problems.append(Problem(
                    "tags", path, number, tag,
                    f"tag `{tag}` is not used by any TEST_CASE in src/tests; fix the tag or the test"))
    return problems


def map_entries(texts):
    exact = set()
    patterns = set()
    for text in texts:
        candidates = []
        for match in INLINE_CODE.finditer(text):
            for token in re.split(r"[\s,;]+", match.group(1)):
                token = token.strip("`;:()[]\"'")
                if token:
                    candidates.append(token)
        candidates.extend(match.group(1) for match in FILE_TOKEN.finditer(text))
        for token in candidates:
            token = token.strip(".,;:()[]")
            if not token or not re.fullmatch(r"[A-Za-z0-9_./*-]+", token):
                continue
            if token in {"*", ".*", "..."}:
                continue
            if re.fullmatch(r"[A-Za-z0-9_./-]+\.(?:cpp|h|hpp|inc)", token):
                exact.add(posixpath.basename(token))
                patterns.add(token)
            elif "*" in token and any(character.isalnum() for character in token):
                patterns.add(token)
    return exact, patterns


def pattern_matches(pattern, path):
    target = path if "/" in pattern else posixpath.basename(path)
    return glob_regex(pattern).match(target) is not None


def check_nvn_map(feature_texts, files):
    exact, patterns = map_entries(feature_texts.values())
    problems = []
    tests = sorted(
        path for path in files
        if path.startswith("src/tests/nvn/") and path.endswith(".cpp"))
    for path in tests:
        if posixpath.basename(path) not in exact:
            problems.append(Problem(
                "nvn-map", path, 1, path,
                f"{path} is not named in the NVN feature map; add it and its tags to the owning "
                "feature file"))
    for directory in NVN_SOURCE_DIRS:
        sources = sorted(
            path for path in files
            if path.startswith(directory) and path.endswith(".cpp"))
        for path in sources:
            if not any(pattern_matches(pattern, path) for pattern in patterns):
                problems.append(Problem(
                    "nvn-map", path, 1, path,
                    f"{path} is not covered by a name or glob in the NVN feature map; name it or "
                    "add a matching glob in the owning feature file"))
    return problems


def looks_like_emu_path(token):
    if not token or token == "none" or any(character.isspace() for character in token):
        return False
    if "/" in token or any(character in token for character in "*?{"):
        return True
    return token.endswith(FILE_SUFFIXES)


def emu_path_tokens(value):
    return [
        match.group(1).strip() for match in INLINE_CODE.finditer(value)
        if looks_like_emu_path(match.group(1).strip())]


def emu_test_tags(value):
    tags = []
    for match in INLINE_CODE.finditer(value):
        content = match.group(1).strip()
        if TAG_EXPRESSION.match(content):
            tags.extend(tag.group(0) for tag in TAG_TOKEN.finditer(content))
    return tags


def emu_token_exists(token, files, directories):
    for alternative in expand_braces(token):
        if alternative.endswith("/"):
            if alternative[:-1] not in directories:
                return False
            continue
        if any(character in alternative for character in "*?"):
            if not any(pattern_matches(alternative, path) for path in files):
                return False
        elif alternative in files or alternative in directories:
            continue
        elif "/" not in alternative and any(
                posixpath.basename(path) == alternative for path in files):
            continue
        else:
            return False
    return True


def parse_emu_sections(text):
    sections = []
    current = None
    for number, raw in enumerate(text.splitlines(), 1):
        line = raw.rstrip()
        if not line.strip():
            continue
        section = EMU_SECTION_LINE.match(line)
        if section:
            current = {
                "name": section.group(1),
                "line": number,
                "fields": {},
                "field_lines": {},
                "counts": {},
                "malformed": [],
            }
            sections.append(current)
            continue
        if current is None:
            continue
        field = EMU_FIELD_LINE.match(line)
        if field is None:
            current["malformed"].append((number, line.strip()))
            continue
        name, value = field.group(1), field.group(2).strip()
        current["counts"][name] = current["counts"].get(name, 0) + 1
        current["field_lines"].setdefault(name, []).append(number)
        current["fields"].setdefault(name, value)
    return sections


def check_emu_map(text, files, test_texts):
    if text is None:
        return [Problem(
            "emu-map", EMU_MAP, 1, EMU_MAP,
            f"{EMU_MAP} is missing; add the emulated GPU feature map")]
    file_set = set(files)
    directories = directories_of(file_set)
    sections = parse_emu_sections(text)
    problems = []
    if not sections:
        problems.append(Problem(
            "emu-map", EMU_MAP, 1, EMU_MAP, f"{EMU_MAP} has no ## feature sections"))
    defined = set()
    for test_text in test_texts.values():
        defined |= test_case_tags(test_text)
    emu_patterns = []
    for section in sections:
        name = section["name"]
        for number, line in section["malformed"]:
            problems.append(Problem(
                "emu-map", EMU_MAP, number, line,
                f'section "{name}" has a line that is not one of the seven single-line '
                '"- Field: value" bullets'))
        for field in EMU_FIELDS:
            count = section["counts"].get(field, 0)
            if count == 0:
                problems.append(Problem(
                    "emu-map", EMU_MAP, section["line"], field,
                    f'section "{name}" is missing the {field} field'))
            elif count > 1:
                problems.append(Problem(
                    "emu-map", EMU_MAP, section["field_lines"][field][1], field,
                    f'section "{name}" repeats the {field} field; keep it once'))
            elif not section["fields"].get(field, ""):
                problems.append(Problem(
                    "emu-map", EMU_MAP, section["field_lines"][field][0], field,
                    f'section "{name}" has an empty {field} field'))
        emulated = section["fields"].get("Emulated", "")
        if section["counts"].get("Emulated") == 1 and emulated:
            number = section["field_lines"]["Emulated"][0]
            paths = emu_path_tokens(emulated)
            if not paths:
                problems.append(Problem(
                    "emu-map", EMU_MAP, number, name,
                    f'section "{name}" Emulated names no source path or glob'))
            outside = False
            for token in paths:
                if not emu_token_exists(token, file_set, directories):
                    problems.append(Problem(
                        "emu-map", EMU_MAP, number, token,
                        f'section "{name}" Emulated names `{token}` but no file matches it'))
                for alternative in expand_braces(token):
                    emu_patterns.append(alternative)
                    if any(not path.startswith(EMU_RENDERER_NVN)
                           and pattern_matches(alternative, path) for path in file_set):
                        outside = True
            if paths and not outside:
                problems.append(Problem(
                    "emu-map", EMU_MAP, number, name,
                    f'section "{name}" Emulated names no file outside {EMU_RENDERER_NVN}'))
        nvn = section["fields"].get("NVN", "")
        if section["counts"].get("NVN") == 1 and nvn and not nvn.startswith("none"):
            number = section["field_lines"]["NVN"][0]
            paths = emu_path_tokens(nvn)
            if not paths:
                problems.append(Problem(
                    "emu-map", EMU_MAP, number, name,
                    f'section "{name}" NVN names no source path or glob'))
            for token in paths:
                if not emu_token_exists(token, file_set, directories):
                    problems.append(Problem(
                        "emu-map", EMU_MAP, number, token,
                        f'section "{name}" NVN names `{token}` but no file matches it'))
        tests = section["fields"].get("Tests", "")
        if section["counts"].get("Tests") == 1 and tests and not tests.startswith("none"):
            number = section["field_lines"]["Tests"][0]
            for token in emu_path_tokens(tests):
                if not emu_token_exists(token, file_set, directories):
                    problems.append(Problem(
                        "emu-map", EMU_MAP, number, token,
                        f'section "{name}" Tests names `{token}` but no file matches it'))
            for tag in emu_test_tags(tests):
                if tag not in defined:
                    problems.append(Problem(
                        "emu-map", EMU_MAP, number, tag,
                        f'tag `{tag}` in section "{name}" is not used by any TEST_CASE in '
                        "src/tests; fix the tag or the test"))
    required = sorted(
        path for path in file_set
        if path.endswith(".cpp") and (
            path.startswith(EMU_SOURCE_DIRS)
            or path == EMU_SOURCE_EXACT
            or pattern_matches(EMU_SOURCE_GLOB, path)))
    for path in required:
        if not any(pattern_matches(pattern, path) for pattern in emu_patterns):
            problems.append(Problem(
                "emu-map", path, 1, path,
                f"{path} is not covered by an Emulated path or glob in {EMU_MAP}; name it or "
                "add a matching glob"))
    return problems


def check_emu_symbols(text, source_texts):
    wanted = []
    for number, line in enumerate(text.splitlines(), 1):
        for match in INLINE_CODE.finditer(line):
            token = match.group(1).strip()
            if looks_like_emu_path(token) or TAG_EXPRESSION.match(token):
                continue
            wanted.extend((number, name) for name in SYMBOL.findall(token))
    missing = {name for _, name in wanted}
    for source in source_texts:
        if not missing:
            break
        missing -= {name for name in missing
                    if name in source and re.search(rf"\b{name}\b", source)}
    return [
        Problem("emu-map", EMU_MAP, number, name,
                f"`{name}` does not appear in src/ or tools/; correct the name")
        for number, name in wanted if name in missing]


def documented_env(text):
    result = {}
    for number, line in enumerate(text.splitlines(), 1):
        for match in ENV_NAME.finditer(line):
            name = match.group(0)
            if name.endswith("_"):
                continue
            result.setdefault(name, number)
    return result


def literal_env_names(text):
    result = []
    for match in QUOTED_ENV_NAME.finditer(text):
        name = match.group(2)
        if name.endswith("_"):
            continue
        result.append((text.count("\n", 0, match.start()) + 1, name))
    return result


def source_env_names(texts):
    found = {}
    for path, text in texts.items():
        for number, name in literal_env_names(text):
            found.setdefault(name, (path, number))
    if any(f'"{ENV_READ_PREFIX}"' in text or f"'{ENV_READ_PREFIX}'" in text
           for text in texts.values()):
        for path, text in texts.items():
            for match in TRY_SWITCH_CALL.finditer(text):
                name = ENV_READ_PREFIX + match.group(1)
                number = text.count("\n", 0, match.start()) + 1
                found.setdefault(name, (path, number))
    return found


def check_env(doc_path, doc_text, source_texts, used_texts=None):
    documented = documented_env(doc_text)
    source_names = source_env_names(source_texts)
    used_texts = source_texts if used_texts is None else used_texts
    used = set(source_env_names(used_texts))
    for path, text in used_texts.items():
        if not path.startswith("src/"):
            used.update(ENV_NAME.findall(text))
    problems = []
    for name, number in sorted(documented.items(), key=lambda item: item[1]):
        if name not in used:
            problems.append(Problem(
                "env", doc_path, number, name,
                f"`{name}` is documented but no tracked non-documentation file uses it; remove "
                f"it from {doc_path} or restore the code that reads it"))
    for name, (path, number) in source_names.items():
        if name not in documented:
            problems.append(Problem(
                "env", path, number, name,
                f"`{name}` is read in src/ but not documented in {doc_path}; add it to the "
                "matching table"))
    return problems


def apply_allowlist(problems, entries):
    remaining = []
    matched = [False] * len(entries)
    for problem in problems:
        hit = None
        for index, entry in enumerate(entries):
            if matched[index]:
                continue
            if (entry.get("check") == problem.check
                    and entry.get("file") == problem.file
                    and entry.get("value") == problem.value):
                hit = index
                break
        if hit is None:
            remaining.append(problem)
        else:
            matched[hit] = True
    stale = [index for index, used in enumerate(matched) if not used]
    return remaining, stale


def load_allowlist(path):
    if not path.is_file():
        return [], []
    raw = path.read_text(encoding="utf-8")
    data = json.loads(raw)
    entries = data.get("exceptions", []) if isinstance(data, dict) else data
    if not isinstance(entries, list):
        raise ValueError("the allowlist must hold a JSON list or an object with an exceptions list")
    lines = raw.splitlines()
    line_numbers = []
    search_from = 0
    for entry in entries:
        needle = json.dumps(entry.get("reason", ""), ensure_ascii=False)
        line = 1
        for index in range(search_from, len(lines)):
            if needle in lines[index]:
                line = index + 1
                search_from = index + 1
                break
        line_numbers.append(line)
    return entries, line_numbers


def is_documentation(path):
    return path.startswith("docs/") or Path(path).suffix.lower() in DOCUMENT_SUFFIXES


def load_text(path):
    try:
        data = (ROOT / path).read_bytes()
    except OSError:
        return None
    if b"\0" in data[:4096]:
        return None
    return data.decode("utf-8", "replace")


def tracked_files():
    listed = subprocess.run(
        ["git", "ls-files", "-z", "--cached", "--others", "--exclude-standard"],
        cwd=ROOT, capture_output=True, check=True).stdout
    return sorted(raw.decode("utf-8", "surrogateescape") for raw in listed.split(b"\0") if raw)


def check(*, check_ui_map=True):
    files = tracked_files()
    file_set = set(files)
    texts = {}
    for path in files:
        text = load_text(path)
        if text is not None:
            texts[path] = text
    problems = []
    for path in scanned_files(file_set):
        if path in texts:
            problems.extend(check_paths(path, texts[path], file_set))
            problems.extend(check_links(path, texts[path], file_set))
    problems.extend(check_sidebar(texts.get(SIDEBAR), file_set))
    if check_ui_map:
        problems.extend(Problem("ui-map", ui_map.MAP_DOC.as_posix(), 1, message, message)
                        for message in ui_map.check(ROOT))
    feature_paths = sorted(
        path for path in file_set
        if path.startswith(NVN_FEATURES + "/") and path.endswith(".md"))
    tag_paths = feature_paths + ([NVN_SKILL] if NVN_SKILL in file_set else [])
    test_paths = sorted(
        path for path in file_set
        if path.startswith("src/tests/") and path.endswith((".cpp", ".h", ".hpp", ".inc")))
    problems.extend(check_tags(
        {path: texts[path] for path in tag_paths if path in texts},
        {path: texts[path] for path in test_paths if path in texts}))
    problems.extend(check_nvn_map(
        {path: texts[path] for path in feature_paths if path in texts}, file_set))
    problems.extend(check_emu_map(
        texts.get(EMU_MAP), file_set,
        {path: texts[path] for path in test_paths if path in texts}))
    problems.extend(check_emu_symbols(texts.get(EMU_MAP, ""), (
        text for path, text in sorted(
            texts.items(), key=lambda item: not item[0].startswith("src/video_core/"))
        if path.startswith(("src/", "tools/")) and not is_documentation(path)
        and path not in EXCLUDED_ENV_FILES)))
    if ENV_DOC in texts:
        source_texts = {
            path: text for path, text in texts.items()
            if path.startswith("src/") and not is_documentation(path)}
        used_texts = {
            path: text for path, text in texts.items()
            if not is_documentation(path) and path not in EXCLUDED_ENV_FILES}
        problems.extend(check_env(ENV_DOC, texts[ENV_DOC], source_texts, used_texts))
    entries, lines = load_allowlist(ALLOWLIST)
    invalid = [
        index for index, entry in enumerate(entries)
        if not isinstance(entry, dict)
        or any(not isinstance(entry.get(field), str) or not entry.get(field)
               for field in ("check", "file", "value", "reason"))]
    if invalid:
        for index in invalid:
            line = lines[index] if index < len(lines) else 1
            print(
                f"tools/knowledge-allow.json:{line}: exception needs check, file, value and "
                "reason strings",
                file=sys.stderr)
        return 1
    remaining, stale = apply_allowlist(problems, entries)
    for problem in remaining:
        print(problem.render(), file=sys.stderr)
    for index in stale:
        entry = entries[index]
        line = lines[index] if index < len(lines) else 1
        print(
            f"tools/knowledge-allow.json:{line}: stale exception for "
            f"{entry.get('check')} {entry.get('file')} {entry.get('value')}; remove it",
            file=sys.stderr)
    if remaining or stale:
        return 1
    print("knowledge check passed")
    return 0


def main():
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    check_command = commands.add_parser("check")
    check_command.add_argument("--skip-ui-map", action="store_true")
    args = parser.parse_args()
    return check(check_ui_map=not args.skip_ui_map)


if __name__ == "__main__":
    sys.exit(main())
