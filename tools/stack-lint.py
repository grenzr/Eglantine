#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

"""Keep new code inside the project's languages: C and C++, with Python for tools."""

import re
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
USE_INSTEAD = {
    "model": "write the model in C++ with src/tests/formal/explorer.h",
    "language": "write it in C++ (src/), or in Python for a tool (tools/)",
}
LANGUAGES = {
    ".java": ("language", ("src/android/",)),
    ".kt": ("language", ("src/android/",)),
    ".kts": ("language", ("src/android/",)),
    ".gradle": ("language", ("src/android/",)),
    ".jar": ("language", ("src/android/",)),
    ".class": ("language", ()),
    ".scala": ("language", ()),
    ".ts": ("language", ("dist/languages/", "dist/english_plurals/")),
    ".rs": ("language", ("src/tests/core/",)),
    ".pl": ("language", ("tools/dtrace-tool.pl", "tools/lanczos-gen.pl")),
    **{suffix: ("language", ()) for suffix in (".js", ".mjs", ".cjs", ".jsx", ".tsx", ".go", ".rb",
                                               ".lua", ".cs", ".swift", ".hs", ".ml")},
    **{suffix: ("model", ()) for suffix in (".tla", ".pml", ".als", ".dfy", ".qnt")},
}
SCRIPTS = ("tools/", ".claude/", "hooks/", ".github/", ".ci/")
SCRIPT_SUFFIXES = {".sh", ".py", ".yml", ".yaml", ".md", ".mdx", ".cmake", ".ps1", ""}
RUNTIME = re.compile(
    r"""(?:^\s*|[;&|`$(\[]\s*|["'])(java|javac|npx|npm|yarn|pnpm|cargo|rustc|dotnet|ruby)"""
    r"""(?:["']\s*,|\s+-|(?<=npx)\s+[\w@]|\s+(?:run|install|exec|build|test|i)\b)"""
    r"""|\b(\w[\w-]*\.jar)\b""", re.MULTILINE)
EXCLUDED = {"tools/stack-lint.py", "tools/test_stack_lint.py"}
IN_USE = {
    (".github/workflows/build-linux.yml", "cargo"),
    (".github/workflows/build-macos.yml", "cargo"),
    ("tools/mcp/README.md", "npx"),
}


def check_path(path):
    rule = LANGUAGES.get(Path(path).suffix.lower())
    if path.startswith("externals/") or rule is None or path.startswith(rule[1] or ("\0",)):
        return None
    return f"{path}: {Path(path).suffix} is outside the project's stack; {USE_INSTEAD[rule[0]]}"


def check_text(path, text):
    if path in EXCLUDED or not path.startswith(SCRIPTS) or Path(path).suffix.lower() not in SCRIPT_SUFFIXES \
            or "android" in path.lower():
        return []
    return [f"{path}:{text.count(chr(10), 0, match.start(match.lastindex)) + 1}: needs "
            f"{match[match.lastindex]}, which is outside the project's stack; {USE_INSTEAD['language']}"
            for match in RUNTIME.finditer(text) if (path, match[match.lastindex]) not in IN_USE]


def main():
    listed = subprocess.run(["git", "ls-files", "-z", "--cached", "--others", "--exclude-standard"],
                            cwd=ROOT, capture_output=True, check=True).stdout
    problems = []
    for raw in filter(None, listed.split(b"\0")):
        path = raw.decode("utf-8", "surrogateescape")
        if not (ROOT / path).is_file():
            continue
        if problem := check_path(path):
            problems.append(problem)
        if path.startswith(SCRIPTS):
            problems += check_text(path, (ROOT / path).read_text(encoding="utf-8", errors="replace"))
    if problems:
        print("\n".join(problems), file=sys.stderr)
        return 1
    print("stack lint passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
