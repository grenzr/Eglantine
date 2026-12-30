#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

"""Check changed C++ files with -fsyntax-only against other platforms.

    portability-check.py [--base REF] [--all-changed | FILES...]
                         [--target auto|host,libcxx,windows,android | TARGETS...]
                         [--warnings] [--json] [--jobs N]

Runs single-file syntax checks from build/compile_commands.json, forcing the
strict warnings the project's CMake files set, and adds a textual pass over
added diff lines for patterns a host compile cannot see. Missing toolchains
are reported as SKIPPED and never as passed. Exit 1 only on a real error.
"""

import argparse
import concurrent.futures
import json
import os
import re
import shlex
import shutil
import signal
import subprocess
import sys
import tempfile
import time
from dataclasses import dataclass, field
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BUILD = ROOT / "build"
COMPILE_COMMANDS = BUILD / "compile_commands.json"
TARGETS = ("host", "libcxx", "windows", "android")
SOURCE_SUFFIXES = {".c", ".cc", ".cpp", ".cxx"}
HEADER_SUFFIXES = {".h", ".hh", ".hpp", ".hxx", ".inl", ".inc"}
CPP_SUFFIXES = SOURCE_SUFFIXES | HEADER_SUFFIXES
MAX_DEPENDENTS = 3
FILE_TIMEOUT = 60
MAX_JOBS = 4

ANDROID_ONLY_PREFIXES = (
    "src/android/",
    "src/common/android/",
)
ANDROID_ONLY_FILES = {
    "src/common/fs/fs_android.cpp",
    "src/common/fs/fs_android.h",
    "src/input_common/drivers/android.cpp",
    "src/input_common/drivers/android.h",
}
WINDOWS_ONLY_PREFIXES = (
    "src/common/windows/",
    "src/updater/",
)
NON_WINDOWS_FILES = {
    "src/common/signal_chain.cpp",
    "src/common/signal_chain.h",
}

ATOMIC_REF = re.compile(r"\bstd\s*::\s*atomic_ref\b")
JTHREAD = re.compile(r"\bstd\s*::\s*jthread\b")
BIND_FRONT = re.compile(r"\bstd\s*::\s*bind_front\b")
CPP_LIB_ATOMIC_REF = "__cpp_lib_atomic_ref"
THIRD_PARTY = (".cache/cpm", "externals", "build/_deps")
WINDOWS_BUNDLED = ("externals/demangle", "externals/getopt")

HOST_INCLUDE = Path("/usr/include")
PORTABLE_HEADERS = (
    "SDL3", "boost", "catch2", "cubeb", "enet", "fmt", "glslang", "httplib.h", "libavcodec",
    "libavfilter", "libavformat", "libavutil", "libswresample", "libswscale", "lz4.h", "lz4hc.h",
    "nlohmann", "openssl", "opus", "renderdoc_app.h", "spirv", "spirv-tools", "vk_video", "vulkan", "xbyak",
    "zconf.h", "zlib.h", "zstd.h", "zstd_errors.h",
)


@dataclass
class Finding:
    path: str
    line: int
    platform: str
    message: str


@dataclass
class Diagnostic:
    path: str
    line: int
    message: str
    toolchain: bool
    severity: str = "error"
    summary: str = ""
    file: str = ""
    resolved_path: str = ""


@dataclass
class FileResult:
    target: str
    source: Path
    display: str
    status: str
    seconds: float
    diagnostics: list = field(default_factory=list)
    raw: str = ""
    note: str = ""
    warnings: list = field(default_factory=list)
    timed_out: bool = False


@dataclass
class Job:
    target: str
    source: Path
    entry: dict
    note: str = ""


def git(*args, check=True):
    return subprocess.run(["git", *args], cwd=ROOT, capture_output=True, text=True, check=check)


def git_bytes(*args):
    return subprocess.run(["git", *args], cwd=ROOT, capture_output=True, check=True).stdout


def default_base():
    candidates = []
    upstream = git("rev-parse", "--abbrev-ref", "--symbolic-full-name", "@{upstream}", check=False)
    if upstream.returncode == 0 and upstream.stdout.strip():
        candidates.append(upstream.stdout.strip())
    candidates += ["origin/nx2-experimental", "origin/HEAD"]
    for ref in candidates:
        probe = git("rev-parse", "--verify", "--quiet", f"{ref}^{{commit}}", check=False)
        if probe.returncode == 0:
            return ref
    return "HEAD"


def merge_base(base):
    result = git("merge-base", base, "HEAD", check=False)
    if result.returncode != 0:
        raise SystemExit(f"cannot find merge base with {base}: {result.stderr.strip()}")
    return result.stdout.strip()


def path_suffix(path):
    return Path(path).suffix.lower()


def changed_cpp_paths(base):
    commit = merge_base(base)
    listed = git_bytes("diff", "--name-only", "-z", commit)
    untracked = git_bytes("ls-files", "--others", "--exclude-standard", "-z")
    paths = []
    for raw in filter(None, listed.split(b"\0") + untracked.split(b"\0")):
        rel = raw.decode("utf-8", "surrogateescape")
        path = (ROOT / rel).resolve()
        if path_suffix(path) in CPP_SUFFIXES and path.is_file():
            paths.append(path)
    return sorted(set(paths))


def resolve_file_list(raw_files):
    paths = []
    for raw in raw_files:
        path = Path(raw)
        if not path.is_absolute():
            candidate = (Path.cwd() / path)
            if not candidate.is_file():
                candidate = ROOT / path
            path = candidate
        if not path.is_file():
            raise SystemExit(f"file not found: {raw}")
        paths.append(path.resolve())
    return sorted(set(paths))


def display_path(path):
    try:
        return str(Path(path).resolve().relative_to(ROOT))
    except ValueError:
        return str(path)


def repo_relative(path, root=ROOT):
    try:
        return str(Path(path).resolve().relative_to(root.resolve())).replace("\\", "/")
    except ValueError:
        return None


def guard_platform(relpath):
    normalized = relpath.replace("\\", "/")
    if normalized.startswith(ANDROID_ONLY_PREFIXES) or normalized in ANDROID_ONLY_FILES:
        return "android"
    if normalized.startswith(WINDOWS_ONLY_PREFIXES):
        return "windows"
    if normalized in NON_WINDOWS_FILES:
        return "not-windows"
    return None


def guarded_reason(relpath, target):
    guard = guard_platform(relpath)
    if guard is None:
        return None
    if guard == "android" and target == "android":
        return None
    if guard == "windows" and target == "windows":
        return None
    if guard == "not-windows" and target in ("host", "libcxx"):
        return None
    if guard == "not-windows":
        return "not built on Windows"
    if guard == "android":
        return "Android-only"
    return "Windows-only"


def parse_unified_added(text):
    added = {}
    current = None
    lineno = 0
    for line in text.splitlines():
        if line.startswith("diff --git "):
            current = None
        elif line.startswith("+++ "):
            if line.startswith("+++ b/"):
                current = line[6:]
            else:
                current = None
        elif line.startswith("@@") and current:
            match = re.search(r"\+(\d+)", line)
            lineno = int(match.group(1)) if match else 0
        elif current and line.startswith("+"):
            if not line.startswith("+++"):
                added.setdefault(current, []).append((lineno, line[1:]))
                lineno += 1
        elif current and line.startswith("-"):
            continue
        elif current and line and not line.startswith("\\"):
            lineno += 1
    return added


def added_lines_for(paths, base):
    commit = merge_base(base)
    rel_map = {repo_relative(path): path for path in paths if repo_relative(path) is not None}
    tracked = set()
    if rel_map:
        listed = git_bytes("ls-files", "-z", "--", *rel_map.keys())
        tracked = {raw.decode("utf-8", "surrogateescape") for raw in filter(None, listed.split(b"\0"))}
    added = {}
    if rel_map:
        diff = git("diff", "--no-color", "--no-ext-diff", "-U0", commit, "--", *rel_map.keys(), check=False)
        if diff.returncode == 0:
            parsed = parse_unified_added(diff.stdout)
            for rel, lines in parsed.items():
                if rel in rel_map:
                    added[str(rel_map[rel].resolve())] = lines
        for rel, path in rel_map.items():
            if rel not in tracked and str(path.resolve()) not in added:
                lines = path.read_text(encoding="utf-8", errors="replace").splitlines()
                added[str(path.resolve())] = [(index + 1, text) for index, text in enumerate(lines)]
    return added


def in_atomic_ref_guard(lines, lineno):
    stack = []
    for index in range(min(lineno, len(lines))):
        stripped = lines[index].strip()
        if re.match(r"#\s*(if|ifdef|ifndef)\b", stripped):
            mentions = CPP_LIB_ATOMIC_REF in stripped
            positive = mentions and not re.search(r"#\s*ifndef\b", stripped) and not re.search(
                r"!\s*defined\s*\(\s*" + CPP_LIB_ATOMIC_REF, stripped)
            stack.append([positive, mentions])
        elif re.match(r"#\s*elif\b", stripped) and stack:
            mentions = CPP_LIB_ATOMIC_REF in stripped
            stack[-1][1] = stack[-1][1] or mentions
            stack[-1][0] = mentions and not re.search(r"!\s*defined\s*\(\s*" + CPP_LIB_ATOMIC_REF, stripped)
        elif re.match(r"#\s*else\b", stripped) and stack:
            if stack[-1][1]:
                stack[-1][0] = not stack[-1][0]
        elif re.match(r"#\s*endif\b", stripped) and stack:
            stack.pop()
    return any(entry[0] for entry in stack)


def statement_bounds(lines, lineno):
    start = lineno
    while start > 1 and lineno - start < 15 and not re.search(r"[;{}]\s*$", lines[start - 2]):
        start -= 1
    end = lineno - 1
    while end < len(lines) - 1 and end - start < 15 and ";" not in lines[end]:
        end += 1
    return start, end


def textual_findings(path, added, lines):
    findings = []
    seen_statements = set()
    for lineno, text in sorted(added):
        if ATOMIC_REF.search(text) and not in_atomic_ref_guard(lines, lineno):
            findings.append(Finding(
                path, lineno, "android",
                "std::atomic_ref is missing in NDK 28 libc++; guard it with "
                "#if defined(__cpp_lib_atomic_ref) and use __atomic_* in the fallback"))
        if JTHREAD.search(text) or BIND_FRONT.search(text):
            start, end = statement_bounds(lines, lineno)
            statement = " ".join(lines[start - 1:end + 1])
            if start in seen_statements:
                continue
            if JTHREAD.search(statement) and BIND_FRONT.search(statement):
                seen_statements.add(start)
                findings.append(Finding(
                    path, lineno, "linux",
                    "std::jthread with std::bind_front fails libstdc++ 14's static assertion; "
                    "pass a lambda taking std::stop_token instead"))
    return findings


def textual_pass(paths, base):
    added_by_path = added_lines_for(paths, base)
    findings = []
    for path in paths:
        key = str(path.resolve())
        if repo_relative(path) is None or key not in added_by_path:
            continue
        lines = path.read_text(encoding="utf-8", errors="replace").splitlines()
        findings.extend(textual_findings(display_path(path), added_by_path[key], lines))
    return findings


def read_cmake_texts(root):
    texts = []
    for rel in ("src/CMakeLists.txt", "CMakeModules/ClangCompiler.cmake"):
        path = root / rel
        if path.is_file():
            texts.append(path.read_text(encoding="utf-8", errors="replace"))
    return "\n".join(texts)


def cmake_warning_settings(root):
    text = read_cmake_texts(root)
    errors = []
    for name in re.findall(r"-Werror=([A-Za-z0-9_-]+)", text):
        if name not in errors:
            errors.append(name)
    relaxed = []
    for name in re.findall(r"-Wno-error=([A-Za-z0-9_-]+)", text):
        if name not in relaxed:
            relaxed.append(name)
    shadow = []
    for name in re.findall(r"-Wshadow(?:-[a-z-]+)?", text):
        if name not in shadow:
            shadow.append(name)
    return errors, relaxed, shadow


def strict_flags(root=ROOT):
    errors, relaxed, shadow = cmake_warning_settings(root)
    flags = []
    if "shadow" in errors or "unused" in errors:
        for flag in shadow:
            flags.append(flag)
            if flag[2:] in errors:
                flags.append(f"-Werror={flag[2:]}")
        if "-Wshadow" not in shadow and "shadow" in errors:
            flags.extend(["-Wshadow", "-Werror=shadow"])
    if "unused-function" in relaxed or "unused" in errors or "unused" in relaxed:
        flags.extend(["-Wunused-function", "-Werror=unused-function"])
    return flags


def parse_command(entry):
    if entry.get("arguments"):
        return list(entry["arguments"])
    return shlex.split(entry["command"])


def strip_launchers(args):
    index = 0
    while index < len(args):
        token = args[index]
        name = os.path.basename(token)
        if name in {"ccache", "sccache", "distcc", "icecc"}:
            index += 1
            continue
        if name == "cmake" and index + 2 < len(args) and args[index + 1] == "-E" and args[index + 2] == "env":
            index += 3
            while index < len(args) and "=" in args[index] and not args[index].startswith("-"):
                index += 1
            continue
        if name == "env":
            index += 1
            while index < len(args) and "=" in args[index] and not args[index].startswith("-"):
                index += 1
            continue
        if "=" in token and not token.startswith("-") and "/" not in token:
            index += 1
            continue
        break
    return args[index:]


def clean_command(entry, source_path):
    args = strip_launchers(parse_command(entry))
    if not args:
        raise ValueError("empty compile command")
    compiler = args[0]
    rest = args[1:]
    entry_file = Path(entry["file"])
    if not entry_file.is_absolute():
        entry_file = Path(entry["directory"]) / entry_file
    original = os.path.normpath(str(entry_file))
    source = str(Path(source_path).resolve())
    out = [compiler]
    index = 0
    replaced = False
    while index < len(rest):
        token = rest[index]
        if token in ("-c", "/c"):
            index += 1
            continue
        if token in ("-o", "-MF", "-MT", "-MQ", "-MJ", "-include-pch", "-serialize-diagnostics"):
            index += 2
            continue
        if token == "-Xclang" and index + 1 < len(rest) and rest[index + 1] == "-include-pch":
            index += 4 if index + 3 < len(rest) and rest[index + 2] == "-Xclang" else 2
            continue
        if token in ("-MD", "-MMD", "-Winvalid-pch", "-fpch-preprocess"):
            index += 1
            continue
        if token.startswith(("/Fo", "/Fp", "/Yu", "/Yc", "/Yo")):
            index += 1
            continue
        if token.startswith(("-fprofile-use", "-fprofile-instr-use", "-fprofile-sample-use",
                             "-Wno-profile-instr", "-Wno-backend-plugin", "-o")):
            index += 1
            continue
        if not token.startswith("-") and os.path.normpath(
                os.path.join(entry["directory"], token)) == original:
            out.append(source)
            replaced = True
            index += 1
            continue
        out.append(token)
        index += 1
    if not replaced:
        out.append(source)
    return out


def is_under_root(value, root=ROOT):
    try:
        Path(value).resolve().relative_to(root.resolve())
        return True
    except ValueError:
        return False


def translate_defines(args, drop, add):
    out = []
    for token in args:
        if token.startswith("-D"):
            name = token[2:].split("=", 1)[0]
            if name in drop:
                continue
        out.append(token)
    return out + [f"-D{define}" for define in add]


def portable_overlay(folder, host=HOST_INCLUDE):
    for name in PORTABLE_HEADERS:
        if (host / name).exists():
            (Path(folder) / name).symlink_to(host / name)
    return str(folder)


def is_portable_include(value, root):
    path = Path(value)
    if "mkspecs" in path.parts:
        return False
    return is_under_root(value, root) or any(
        part.startswith("qt6") or part == "libusb-1.0" for part in path.parts)


def qt_mkspec(value):
    path = Path(value)
    replacement = path.parent / "win32-clang-msvc"
    return str(replacement) if path.parent.name == "mkspecs" and replacement.is_dir() else None


def drop_include_outside_repo(args, root=ROOT):
    out = []
    index = 0
    while index < len(args):
        token = args[index]
        if token in ("-I", "-isystem"):
            if index + 1 < len(args):
                path = args[index + 1]
                if is_portable_include(path, root):
                    out.extend([token, path])
                index += 2
                continue
        if token.startswith("-I") and len(token) > 2:
            path = token[2:]
            if is_portable_include(path, root):
                out.append(token)
            index += 1
            continue
        if token.startswith("-isystem") and len(token) > len("-isystem"):
            path = token[len("-isystem"):]
            if is_portable_include(path, root):
                out.append(token)
            index += 1
            continue
        out.append(token)
        index += 1
    return out


def third_party_as_system(args, root=ROOT):
    prefixes = tuple(f"{root / name}/" for name in THIRD_PARTY)
    return [f"-isystem{token[2:]}" if token.startswith("-I") and f"{token[2:]}/".startswith(prefixes)
            else token for token in args]


def host_command(entry, source, root=ROOT):
    args = third_party_as_system(clean_command(entry, source), root)
    return args + ["-fsyntax-only", "-fno-color-diagnostics", *strict_flags(root)]


def libcxx_command(entry, source, root=ROOT):
    args = host_command(entry, source, root)
    return [args[0], "-stdlib=libc++", *args[1:]]


def windows_command(entry, source, root, sdk, overlay=None):
    args = third_party_as_system(clean_command(entry, source), root)
    compiler = args[0]
    rest = args[1:]
    rest = translate_defines(
        rest,
        drop={"_FILE_OFFSET_BITS", "HAS_OPENGL", "FMT_SHARED", "_LARGEFILE64_SOURCE"},
        add=(
            "_CRT_SECURE_NO_WARNINGS",
            "_CRT_NONSTDC_NO_DEPRECATE",
            "_SCL_SECURE_NO_WARNINGS",
            "WIN32_LEAN_AND_MEAN",
            "UNICODE",
            "_UNICODE",
            "NOMINMAX",
            "WIN32",
            "WIN64",
            "_WIN32_WINNT=0x0A00",
            "WINVER=0x0A00",
        ),
    )
    mkspecs = [spec for token in rest if (spec := qt_mkspec(token.removeprefix("-I").removeprefix("-isystem")))]
    rest = drop_include_outside_repo(rest, root)
    filtered = []
    index = 0
    while index < len(rest):
        token = rest[index]
        if token in ("-mtls-dialect", "-march", "-mtune"):
            index += 2
            continue
        if token.startswith(("-mtls-dialect=", "-march=", "-mtune=", "-fexperimental-library",
                             "-fprofile-use", "-fprofile-instr-use", "-fprofile-sample-use",
                             "-Wno-profile-instr", "-Wno-backend-plugin")):
            index += 1
            continue
        if token == "-pthread":
            index += 1
            continue
        filtered.append(token)
        index += 1
    sdk_includes = []
    for part in ("crt/include", "sdk/include/ucrt", "sdk/include/shared", "sdk/include/um"):
        sdk_includes.extend(["-isystem", str(Path(sdk) / part)])
    for bundled in WINDOWS_BUNDLED:
        filtered.extend(["-isystem", str(root / bundled)])
    if overlay:
        filtered.extend(["-isystem", overlay])
    for spec in mkspecs[:1]:
        filtered.extend(["-isystem", spec])
    command = [compiler, "--target=x86_64-pc-windows-msvc", *sdk_includes, *filtered]
    return command + ["-fsyntax-only", "-fno-color-diagnostics", *strict_flags(root)]


def android_command(entry, source, root, toolchain, overlay=None):
    args = third_party_as_system(clean_command(entry, source), root)
    rest = args[1:]
    rest = translate_defines(
        rest,
        drop={"ARCHITECTURE_x86_64", "ARCHITECTURE_arm64", "HAS_OPENGL", "HAS_NCE",
              "_FILE_OFFSET_BITS", "_LARGEFILE64_SOURCE"},
        add=("ARCHITECTURE_arm64=1", "HAS_NCE=1", "ANDROID", "_LARGEFILE64_SOURCE=1",
             "YUZU_BUNDLED_OPENSSL"),
    )
    rest = drop_include_outside_repo(rest, root)
    filtered = []
    index = 0
    while index < len(rest):
        token = rest[index]
        if token in ("-march", "-mtune"):
            index += 2
            continue
        if token.startswith(("-mtls-dialect=", "-march=", "-mtune=", "-mcx16",
                             "-fprofile-use", "-fprofile-instr-use", "-fprofile-sample-use",
                             "-Wno-profile-instr", "-Wno-backend-plugin")):
            index += 1
            continue
        filtered.append(token)
        index += 1
    command = [
        toolchain["clang"],
        "--target=aarch64-none-linux-android33",
        f"--sysroot={toolchain['sysroot']}",
        *filtered,
        *(["-isystem", overlay] if overlay else []),
    ]
    return command + ["-fsyntax-only", "-fno-color-diagnostics", *strict_flags(root)]


def entry_source(entry):
    path = Path(entry["file"])
    if not path.is_absolute():
        path = Path(entry["directory"]) / path
    return Path(os.path.normpath(str(path)))


def entry_output(entry):
    if entry.get("output"):
        return Path(entry["output"])
    args = parse_command(entry)
    for index, token in enumerate(args):
        if token == "-o" and index + 1 < len(args):
            return Path(args[index + 1])
    return None


def load_entries(path=COMPILE_COMMANDS):
    if not path.is_file():
        return None, None
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError):
        return None, None
    by_path = {}
    by_name = {}
    for entry in data:
        source = Path(os.path.realpath(entry_source(entry)))
        by_path.setdefault(source, entry)
        by_name.setdefault(source.name, []).append(entry)
    return by_path, by_name


def find_entry(path, by_path, by_name):
    resolved = Path(os.path.realpath(path))
    if resolved in by_path:
        return by_path[resolved], ""
    if repo_relative(path) is not None:
        return None, "not in build/compile_commands.json"
    matches = by_name.get(Path(path).name, [])
    if len(matches) == 1:
        entry = matches[0]
        return entry, f"using the command for {display_path(entry_source(entry))}"
    if len(matches) > 1:
        return None, f"{len(matches)} files with that name are in compile_commands.json"
    return None, "not in build/compile_commands.json"


def component_template(relpath, by_path):
    parts = Path(relpath).parts
    if len(parts) < 3 or parts[0] != "src":
        return None
    prefix = f"src/{parts[1]}/"
    candidates = []
    for entry in by_path.values():
        source_rel = repo_relative(entry_source(entry))
        if source_rel and source_rel.startswith(prefix):
            candidates.append((source_rel, entry))
    return min(candidates, key=lambda item: item[0])[1] if candidates else None


def output_map(by_path):
    mapping = {}
    for entry in by_path.values():
        output = entry_output(entry)
        if output is None:
            continue
        if not output.is_absolute():
            output = Path(entry["directory"]) / output
        mapping[os.path.normpath(str(output))] = entry_source(entry)
    return mapping


def parse_ninja_deps(text, build_dir, outputs, wanted):
    found = {path: set() for path in wanted}
    current = None
    for line in text.splitlines():
        if not line:
            current = None
            continue
        if line[0].isspace():
            if current is None:
                continue
            dep = os.path.normpath(line.strip())
            if dep in found:
                source = outputs.get(current)
                if source is not None:
                    found[dep].add(source)
        elif ": #deps" in line:
            target = line.split(":", 1)[0]
            current = os.path.normpath(str(Path(build_dir) / target))
        else:
            current = None
    return found


def direct_includers(header, root=ROOT):
    pattern = re.compile(
        r'#\s*include\s*[<"](?:[^>"]*/)?' + re.escape(header.name) + r'[>"]')
    matches = []
    src = root / "src"
    if not src.is_dir():
        return matches
    for path in sorted(src.rglob("*.cpp")):
        try:
            text = path.read_text(encoding="utf-8", errors="replace")
        except OSError:
            continue
        if pattern.search(text):
            matches.append(path.resolve())
    return matches


def header_dependents(headers, by_path, root=ROOT, build_dir=BUILD):
    result = {header: [] for header in headers}
    if not headers:
        return result
    wanted = {os.path.normpath(str(header.resolve())): header for header in headers}
    if (build_dir / "build.ninja").is_file():
        deps = subprocess.run(["ninja", "-C", str(build_dir), "-t", "deps"],
                              capture_output=True, text=True, check=False)
        if deps.returncode == 0:
            found = parse_ninja_deps(deps.stdout, build_dir, output_map(by_path), set(wanted))
            for norm, header in wanted.items():
                result[header] = sorted(found.get(norm, set()))
    for header in headers:
        if not result[header]:
            result[header] = direct_includers(header, root)
    return result


DEFAULT_WINSDK_RELATIVE = ".local/share/eglantine-winsdk"
SETUP_PAGE = "docs/developer/local-checks.mdx"


def is_winsdk_splat(sdk):
    required = [sdk / "crt/include", sdk / "sdk/include/ucrt",
                sdk / "sdk/include/um", sdk / "sdk/include/shared"]
    return all(path.is_dir() for path in required)


def winsdk_toolchain(env):
    raw = env.get("EGLANTINE_WINSDK_DIR")
    if raw:
        sdk = Path(raw)
        if is_winsdk_splat(sdk):
            return sdk, None
        return None, (f"EGLANTINE_WINSDK_DIR={raw} is not an xwin splat directory "
                      "(expected crt/include and sdk/include/{ucrt,shared,um})")
    home = env.get("HOME")
    default = Path(home) / DEFAULT_WINSDK_RELATIVE if home else None
    if default is not None and is_winsdk_splat(default):
        return default, None
    if default is not None and default.exists():
        return None, (f"{default} is not an xwin splat directory "
                      "(expected crt/include and sdk/include/{ucrt,shared,um}); "
                      "set EGLANTINE_WINSDK_DIR to another xwin splat directory")
    hint = "~/.local/share/eglantine-winsdk"
    if default is not None and str(default) != hint:
        hint = f"{hint} ({default})"
    return None, (f"set EGLANTINE_WINSDK_DIR to an xwin splat directory or put one at "
                  f"{hint} (install llvm/clang and run: xwin splat --accept-license --output <dir>)")


def ndk_toolchain(env):
    home = env.get("ANDROID_NDK_HOME")
    if not home:
        android_home = env.get("ANDROID_HOME") or env.get("ANDROID_SDK_ROOT")
        if android_home:
            ndks = sorted((Path(android_home) / "ndk").glob("*")) if (Path(android_home) / "ndk").is_dir() else []
            if ndks:
                home = str(ndks[-1])
    if not home:
        return None, "install the Android NDK and set ANDROID_NDK_HOME or ANDROID_HOME/ndk/<version>"
    prebuilt = Path(home) / "toolchains/llvm/prebuilt"
    host_dirs = [path for path in sorted(prebuilt.glob("*"))
                 if (path / "bin/clang++").is_file()] if prebuilt.is_dir() else []
    if not host_dirs:
        return None, f"ANDROID_NDK_HOME={home} has no toolchains/llvm/prebuilt/*/bin/clang++"
    toolchain = host_dirs[0]
    sysroot = toolchain / "sysroot"
    if not sysroot.is_dir():
        return None, f"ANDROID_NDK_HOME={home} has no toolchains/llvm/prebuilt/*/sysroot"
    return {"clang": str(toolchain / "bin/clang++"), "sysroot": str(sysroot)}, None


def libcxx_toolchain_issue(compiler):
    probe = subprocess.run(
        [compiler, "-stdlib=libc++", "-fsyntax-only", "-x", "c++", "-"],
        input="#include <vector>\n", capture_output=True, text=True, check=False)
    if probe.returncode == 0:
        return None
    return ("no libc++ headers for this compiler (install the libc++ development headers, "
            "for example libc++-dev and libc++abi-dev on Debian/Ubuntu)")


def compiler_exists(compiler):
    return Path(compiler).is_file() or shutil.which(os.path.basename(compiler)) is not None


def toolchain_issue(target, root, by_path, env):
    if sys.platform == "win32":
        return "this check does not run on native Windows yet; your own build covers Windows, WSL can cover Linux"
    if by_path is None:
        return "build/compile_commands.json not found (configure with cmake --preset release)"
    if not by_path:
        return "build/compile_commands.json has no entries (configure with cmake --preset release)"
    sample = next(iter(by_path.values()))
    compiler = strip_launchers(parse_command(sample))[0]
    if target == "host":
        return None if compiler_exists(compiler) else f"compiler {compiler} not found (install clang)"
    if target == "libcxx":
        if not compiler_exists(compiler):
            return f"compiler {compiler} not found (install clang)"
        return libcxx_toolchain_issue(compiler)
    if target == "windows":
        if not compiler_exists(compiler):
            return f"compiler {compiler} not found (install clang with clang++/clang-cl)"
        sdk, issue = winsdk_toolchain(env)
        return issue
    if target == "android":
        toolchain, issue = ndk_toolchain(env)
        return issue
    return f"unknown target {target}"


def build_command(target, entry, source, root, env, overlay=None):
    if target == "host":
        return host_command(entry, source, root)
    if target == "libcxx":
        return libcxx_command(entry, source, root)
    if target == "windows":
        sdk, _ = winsdk_toolchain(env)
        return windows_command(entry, source, root, sdk, overlay)
    toolchain, _ = ndk_toolchain(env)
    return android_command(entry, source, root, toolchain, overlay)


DIAGNOSTIC = re.compile(r"^(.*?):(\d+):(?:\d+:)?\s*(fatal error|error|warning):\s*(.*)$")
CLANG_CL_DIAGNOSTIC = re.compile(r"^(.*?)\((\d+)(?:,\d+)?\):\s*(fatal error|error|warning):\s*(.*)$")
DRIVER_DIAGNOSTIC = re.compile(
    r"^.*(?:clang(?:\+\+)?|clang-cl)(?:\.exe)?:\s*(fatal error|error|warning):\s*(.*)$")


def resolve_diagnostic_path(path_text, directory):
    path = Path(path_text)
    if not path.is_absolute():
        path = Path(directory) / path
    return Path(os.path.normpath(str(path)))


def is_project_error(path_text, directory, root=ROOT, source=None):
    resolved = resolve_diagnostic_path(path_text, directory)
    if source is not None and resolved.resolve() == Path(source).resolve():
        return True
    try:
        rel = resolved.resolve().relative_to(root.resolve())
    except ValueError:
        return False
    normalized = str(rel).replace("\\", "/")
    return normalized.startswith("src/")


def parse_diagnostics(stderr, directory, root=ROOT, source=None):
    diagnostics = []
    for line in stderr.splitlines():
        text = line.strip()
        if not text:
            continue
        match = DIAGNOSTIC.match(text) or CLANG_CL_DIAGNOSTIC.match(text)
        if match:
            path_text, line_text, severity, message = match.groups()
            resolved = resolve_diagnostic_path(path_text, directory)
            diagnostics.append(Diagnostic(
                path_text, int(line_text), text,
                not is_project_error(path_text, directory, root, source),
                "warning" if severity == "warning" else "error",
                message.strip(),
                repo_relative(resolved, root) or "",
                str(resolved)))
            continue
        driver = DRIVER_DIAGNOSTIC.match(text)
        if driver:
            severity, message = driver.groups()
            diagnostics.append(Diagnostic(
                text, 0, text, True,
                "warning" if severity == "warning" else "error",
                message.strip()))
    return diagnostics


def run_command(command, cwd, timeout=FILE_TIMEOUT):
    env = dict(os.environ)
    env.setdefault("LC_ALL", "C")
    process = subprocess.Popen(
        command, cwd=cwd, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
        text=True, errors="replace", start_new_session=True, env=env)
    started = time.monotonic()
    try:
        stdout, stderr = process.communicate(timeout=timeout)
        return process.returncode, stdout, stderr, time.monotonic() - started, False
    except subprocess.TimeoutExpired:
        try:
            os.killpg(process.pid, signal.SIGKILL)
        except OSError:
            process.kill()
        process.communicate()
        return 1, "", "", time.monotonic() - started, True


def run_job(job, root, env, overlay=None, collect_warnings=False):
    source = job.source
    display = display_path(source)
    try:
        command = build_command(job.target, job.entry, source, root, env, overlay)
    except Exception as exc:
        return FileResult(job.target, source, display, "failed", 0.0, raw=str(exc), note=job.note)
    code, _, stderr, seconds, timed_out = run_command(command, job.entry["directory"])
    if timed_out:
        return FileResult(job.target, source, display, "failed", seconds,
                          raw=f"timed out after {FILE_TIMEOUT}s", note=job.note, timed_out=True)
    if code == 0:
        warnings = []
        if collect_warnings:
            warnings = [diag for diag in
                        parse_diagnostics(stderr, job.entry["directory"], root, source)
                        if diag.severity == "warning"]
        return FileResult(job.target, source, display, "ok", seconds,
                          note=job.note, warnings=warnings)
    diagnostics = parse_diagnostics(stderr, job.entry["directory"], root, source)
    warnings = [diag for diag in diagnostics
                if collect_warnings and diag.severity == "warning"]
    errors = [diag for diag in diagnostics if diag.severity != "warning"]
    if not errors:
        return FileResult(job.target, source, display, "failed", seconds,
                          raw=stderr.strip() or f"compiler exited {code}",
                          note=job.note, warnings=warnings)
    real = [diag for diag in errors if not diag.toolchain]
    toolchain = [diag for diag in errors if diag.toolchain]
    if real:
        return FileResult(job.target, source, display, "failed", seconds,
                          diagnostics=errors, note=job.note, warnings=warnings)
    return FileResult(job.target, source, display, "unverified", seconds,
                      diagnostics=toolchain, note=job.note, warnings=warnings)


def select_warnings(results, added_by_path):
    selected = []
    seen = set()
    for result in results:
        if result.target != "host":
            continue
        for diag in result.warnings:
            if diag.severity != "warning" or diag.toolchain:
                continue
            if not diag.resolved_path:
                continue
            resolved = Path(diag.resolved_path).resolve()
            added = added_by_path.get(str(resolved))
            if not added or diag.line not in {lineno for lineno, _ in added}:
                continue
            rel = diag.file or repo_relative(resolved)
            if rel is None:
                continue
            message = diag.summary or diag.message
            key = (rel, diag.line, message)
            if key in seen:
                continue
            seen.add(key)
            selected.append({"target": result.target, "file": rel,
                             "line": diag.line, "message": message})
    selected.sort(key=lambda item: (item["file"], item["line"], item["message"]))
    return selected


def collect_warnings(results, paths, base):
    warning_paths = set()
    for result in results:
        if result.target != "host":
            continue
        for diag in result.warnings:
            if diag.severity != "warning" or diag.toolchain or not diag.resolved_path:
                continue
            resolved = Path(diag.resolved_path)
            if repo_relative(resolved) is not None:
                warning_paths.add(resolved)
    if not warning_paths:
        return []
    added_by_path = added_lines_for([*paths, *sorted(warning_paths)], base)
    return select_warnings(results, added_by_path)


def collect_jobs(paths, targets, by_path, by_name, root=ROOT):
    changes = []
    notes = []
    for path in paths:
        rel = repo_relative(path)
        if rel and path_suffix(path) in HEADER_SUFFIXES:
            changes.append(("header", path, rel))
        elif path_suffix(path) in SOURCE_SUFFIXES:
            changes.append(("source", path, rel))
    headers = [path for kind, path, _ in changes if kind == "header" and repo_relative(path)]
    dependents = header_dependents(headers, by_path, root) if headers else {}
    for header in headers:
        if not dependents.get(header):
            notes.append(f"{display_path(header)} not covered: no .cpp includes it")
    for other_header, sources in dependents.items():
        if len(sources) > MAX_DEPENDENTS:
            remaining = [display_path(path) for path in sources[MAX_DEPENDENTS:]]
            shown = ", ".join(remaining[:12])
            suffix = f" and {len(remaining) - 12} more" if len(remaining) > 12 else ""
            notes.append(f"{display_path(other_header)}: checked {MAX_DEPENDENTS} of {len(sources)} "
                         f"including files; not covered: {shown}{suffix}")

    jobs_by_target = {target: [] for target in targets}
    skipped_files = {target: [] for target in targets}
    for target in targets:
        seen = set()

        def enqueue(source, note=""):
            key = str(source.resolve())
            if key in seen:
                return
            entry, entry_note = find_entry(source, by_path, by_name)
            source_rel = repo_relative(source)
            if entry is None and source_rel:
                guard = guard_platform(source_rel)
                if (guard == "android" and target == "android") or (
                        guard == "windows" and target == "windows"):
                    template = component_template(source_rel, by_path)
                    if template is not None:
                        entry = template
                        entry_note = f"using template command from {display_path(entry_source(template))}"
            if entry is None:
                notes.append(f"{target}: {display_path(source)} not covered: {entry_note}")
                return
            seen.add(key)
            jobs_by_target[target].append(Job(target, source, entry, entry_note or note))

        for kind, path, rel in changes:
            if kind == "source":
                if rel and (reason := guarded_reason(rel, target)):
                    skipped_files[target].append((path, reason))
                    continue
                enqueue(path)
                continue
            if rel and (reason := guarded_reason(rel, target)):
                skipped_files[target].append((path, reason))
                continue
            if not rel:
                notes.append(f"{target}: {display_path(path)} not covered: header outside the checkout")
                continue
            for source in dependents.get(path, [])[:MAX_DEPENDENTS]:
                source_rel = repo_relative(source)
                if source_rel and (reason := guarded_reason(source_rel, target)):
                    skipped_files[target].append((source, reason))
                    continue
                enqueue(source, f"checks changed header {display_path(path)}")
    return jobs_by_target, skipped_files, notes


def default_jobs(cores=None):
    cores = cores or os.cpu_count() or 1
    return min(MAX_JOBS, max(1, cores // 2))


def effective_jobs(requested, cores=None):
    if requested is None:
        return default_jobs(cores)
    return max(1, min(requested, MAX_JOBS))


def parse_args(argv, env=None):
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--base", default=None, help="ref to compare against (default: origin/nx2-experimental)")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--all-changed", action="store_true", help="check every changed C++ file (default)")
    parser.add_argument("files", nargs="*", help="check these files instead of the changed files")
    parser.add_argument("--target", action="append", default=None,
                        help="targets to check, repeat or comma-separate (default: all); "
                             "auto selects host plus windows when the Windows SDK is found")
    parser.add_argument("--progress", action="store_true",
                        help="report check progress on stderr")
    parser.add_argument("--warnings", action="store_true",
                        help="report compiler warnings on changed lines of the host target")
    parser.add_argument("--json", action="store_true",
                        help="print one JSON object with errors, warnings and notes instead of text")
    parser.add_argument("--jobs", type=int, default=None, help="parallel checks (capped at 4)")
    args = parser.parse_args(argv)
    if args.all_changed and args.files:
        parser.error("--all-changed cannot be combined with FILES")
    selected = []
    if args.target:
        for value in args.target:
            for name in value.split(","):
                if name not in TARGETS and name != "auto":
                    parser.error(f"invalid target {name!r}; choose from auto, {', '.join(TARGETS)}")
                if name not in selected:
                    selected.append(name)
        if "auto" in selected and len(selected) > 1:
            parser.error("--target auto cannot be combined with other targets")
    args.auto = selected == ["auto"]
    if args.auto:
        args.target = resolve_targets(["auto"], os.environ if env is None else env)
    else:
        args.target = selected or list(TARGETS)
    return args


def resolve_targets(names, env=None):
    names = list(names)
    if "auto" in names:
        if names != ["auto"]:
            raise ValueError("auto cannot be combined with other targets")
        environment = os.environ if env is None else env
        targets = ["host"]
        if winsdk_toolchain(environment)[0] is not None:
            targets.append("windows")
        return targets
    return [target for target in TARGETS if target in names]


def json_report(findings, results, targets, skipped_reasons, warnings, notes):
    errors = []
    timeouts = []
    unverified = []
    for finding in findings:
        errors.append({"target": finding.platform, "file": finding.path,
                       "line": finding.line, "message": finding.message})
    for result in results:
        rel = repo_relative(result.source) or result.display
        if result.status == "unverified":
            unverified.append({"target": result.target, "file": rel})
            continue
        if result.status != "failed":
            continue
        if result.timed_out or result.raw.startswith("timed out after "):
            timeouts.append({"target": result.target, "file": rel})
            continue
        if result.diagnostics:
            for diag in result.diagnostics:
                if diag.toolchain:
                    continue
                errors.append({
                    "target": result.target,
                    "file": diag.file or rel,
                    "line": diag.line,
                    "message": diag.summary or diag.message,
                })
            continue
        raw = result.raw.strip()
        message = "\n".join(raw.splitlines()[:20]) if raw else ""
        errors.append({"target": result.target, "file": rel,
                       "line": 0, "message": message})
    return {
        "errors": errors,
        "warnings": [dict(item) for item in warnings],
        "timeouts": timeouts,
        "unverified": unverified,
        "skipped": {target: skipped_reasons[target] for target in targets
                    if target in skipped_reasons},
        "notes": list(notes),
    }


def print_text_result(result):
    if result.status == "ok":
        print(f"OK {result.target} {result.display} ({result.seconds:.1f}s)")
    elif result.status == "unverified":
        print(f"UNVERIFIED {result.target} {result.display}: only system or third-party headers failed")
        for diag in result.diagnostics:
            print(f"  toolchain: {diag.message}")
    else:
        if result.status == "failed" and result.diagnostics:
            print(f"FAIL {result.target} {result.display} ({result.seconds:.1f}s)")
            for diag in result.diagnostics:
                prefix = "toolchain: " if diag.toolchain else ""
                print(f"  {prefix}{diag.message}")
        else:
            lines = result.raw.splitlines()
            head = lines[0] if lines else ""
            print(f"FAIL {result.target} {result.display}: {head}")
            for line in lines[1:20]:
                print(f"  {line}")


def host_name(platform):
    return {"darwin": "macOS", "win32": "Windows"}.get(platform, "Linux")


def platform_state(target, results, skipped_reasons):
    if target in skipped_reasons:
        return f"NOT checked, {skipped_reasons[target]}"
    counts = {status: sum(1 for result in results if result.status == status)
              for status in ("ok", "failed", "unverified")}
    if counts["failed"]:
        return f"{counts['failed']} files with errors"
    if not counts["ok"]:
        return "NOT checked, no changed file could be verified"
    text = f"checked, no errors ({counts['ok']} files)"
    if counts["unverified"]:
        text += f", {counts['unverified']} files could not be verified"
    return text


def platform_report(results, targets, skipped_reasons, env, platform=None):
    platform = platform or sys.platform
    by_target = {target: [result for result in results if result.target == target]
                 for target in TARGETS}
    if platform == "win32":
        return ["Platforms:",
                "  Windows: NOT checked here, your own build covers it",
                "  Linux: NOT checked, this check does not run on native Windows yet",
                "  Android: NOT checked by the push hook",
                f"  Setup: {SETUP_PAGE}"]
    lines = ["Platforms:",
             f"  {host_name(platform)}: {platform_state('host', by_target['host'], skipped_reasons)}"]
    if "windows" in targets:
        lines.append(f"  Windows: {platform_state('windows', by_target['windows'], skipped_reasons)}")
    elif env.get("EGLANTINE_WINSDK_DIR"):
        lines.append(f"  Windows: NOT checked, {winsdk_toolchain(env)[1]}")
    else:
        lines.append("  Windows: NOT checked, Windows SDK not found (optional)")
    lines.append("  Android: NOT checked by the push hook")
    lines.append(f"  Setup: {SETUP_PAGE}")
    return lines


def main(argv=None):
    env = dict(os.environ)
    args = parse_args(argv, env)
    base = args.base or default_base()
    if args.files:
        paths = resolve_file_list(args.files)
    else:
        paths = changed_cpp_paths(base)
    targets = resolve_targets(args.target, env)
    jobs_count = effective_jobs(args.jobs)
    by_path, by_name = load_entries() if paths else (None, None)

    findings = textual_pass(paths, base)

    if by_path is None:
        jobs_by_target, skipped_files, notes = {}, {}, []
    else:
        jobs_by_target, skipped_files, notes = collect_jobs(paths, targets, by_path or {}, by_name or {})

    skipped_file_notes = []
    for target in targets:
        for path, reason in skipped_files.get(target, []):
            skipped_file_notes.append(f"{target}: {display_path(path)} is {reason}; skipped")

    skipped_reasons = {}
    for target in targets:
        issue = toolchain_issue(target, ROOT, by_path, env)
        if issue:
            skipped_reasons[target] = issue

    jobs = []
    job_notes = []
    for target in targets:
        if target in skipped_reasons:
            continue
        jobs.extend(jobs_by_target[target])
        for job in jobs_by_target[target]:
            if job.note:
                job_notes.append(f"{target}: {display_path(job.source)} {job.note}")

    results = []
    if args.progress:
        print(f"Portability check: {len(paths)} changed C++ files, {len(jobs)} compiler checks",
              file=sys.stderr, flush=True)
    if jobs:
        with tempfile.TemporaryDirectory() as folder, \
                concurrent.futures.ThreadPoolExecutor(max_workers=jobs_count) as pool:
            overlay = portable_overlay(folder)
            futures = [pool.submit(run_job, job, ROOT, env, overlay,
                                   args.warnings and job.target == "host") for job in jobs]
            if args.progress:
                pending = set(futures)
                started = time.monotonic()
                while pending:
                    _, pending = concurrent.futures.wait(pending, timeout=10)
                    elapsed = int(time.monotonic() - started)
                    print(f"Portability check: {len(futures) - len(pending)}/{len(futures)} "
                          f"complete ({elapsed}s)", file=sys.stderr, flush=True)
            results = [future.result() for future in futures]

    warnings = collect_warnings(results, paths, base) if args.warnings else []

    results_by_target = {target: [] for target in targets}
    for result in results:
        results_by_target[result.target].append(result)

    checked = []
    failed = []
    skipped = []
    for target in targets:
        if target in skipped_reasons:
            skipped.append(target)
            continue
        target_results = results_by_target[target]
        real_failures = [result for result in target_results if result.status == "failed"]
        if real_failures:
            failed.append(target)
        else:
            checked.append(target)
    real_error = bool(failed) or bool(findings) or any(
        result.status == "failed" and target not in skipped_reasons
        for target in targets for result in results_by_target[target])
    all_notes = [*notes, *skipped_file_notes, *job_notes]

    if args.json:
        print(json.dumps(json_report(
            findings, results, targets, skipped_reasons, warnings, all_notes)))
        return 1 if real_error else 0

    for finding in findings:
        print(f"{finding.path}:{finding.line}: [{finding.platform}] {finding.message}")
    for note in notes:
        print(f"NOTE {note}")
    for note in skipped_file_notes:
        print(f"NOTE {note}")
    for target in targets:
        if target in skipped_reasons:
            print(f"SKIPPED {target}: {skipped_reasons[target]}")
    for note in job_notes:
        print(f"NOTE {note}")
    for result in results:
        print_text_result(result)
    for warning in warnings:
        print(f"WARN {warning['target']} {warning['file']}:{warning['line']}: {warning['message']}")

    if args.auto:
        if paths:
            print("\n".join(platform_report(results, targets, skipped_reasons, env)))
        else:
            print("portability check: no changed C++ files")
        return 1 if real_error else 0

    print("Summary:")
    if checked:
        details = ", ".join(
            f"{target} ({sum(1 for r in results_by_target[target] if r.status == 'ok')} files)"
            for target in checked)
        print(f"  checked: {details}")
    else:
        print("  checked: none")
    if failed:
        details = ", ".join(
            f"{target} ({sum(1 for r in results_by_target[target] if r.status == 'failed')} failed)"
            for target in failed)
        print(f"  failed: {details}")
    else:
        print("  failed: none")
    if skipped:
        print(f"  skipped: {', '.join(skipped)}")
    else:
        print("  skipped: none")
    unverified = sum(1 for result in results if result.status == "unverified")
    if unverified:
        print(f"  unverified: {unverified} files")
    if findings:
        print(f"  textual findings: {len(findings)}")
    if not real_error:
        print("portability check found no errors in the files it could check" if skipped or unverified or notes
              else "portability check passed")
    return 1 if real_error else 0


if __name__ == "__main__":
    sys.exit(main())
