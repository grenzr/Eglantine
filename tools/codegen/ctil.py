#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

import argparse
import re
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from output import write_if_changed
from sexp import TOKEN


def core_files(cmake, source_root):
    pattern = (
        r"(?:set\(|list\(APPEND )XSPE_LISP\b(.*?)\)\s*$"
        r"|include\(\$\{CMAKE_CURRENT_LIST_DIR\}/(core/[\w/]+)\.cmake\)"
    )
    files = []
    for match in re.finditer(pattern, cmake.read_text(encoding="utf-8"), re.M | re.S):
        if match.group(2):
            nested = source_root / f"{match.group(2)}.cmake"
            files += core_files(nested, source_root)
        else:
            files += [
                cmake.parent / name
                for name in re.findall(
                    r"\$\{CMAKE_CURRENT_LIST_DIR\}/([\w/.]+\.lisp)", match.group(1)
                )
            ]
    return files


def top_level_forms(text):
    depth = 0
    start = 0
    for match in TOKEN.finditer(text):
        if match.lastgroup == "open":
            if depth == 0:
                start = match.start()
            depth += 1
        elif match.lastgroup == "close":
            depth -= 1
            if depth == 0:
                yield text[start : match.end()]


def extract(path, package, names):
    found = []
    for form in top_level_forms(path.read_text(encoding="utf-8")):
        head = re.match(
            r"\((?:eval-when\s+\([^()]*\)\s*\()?(?:def[a-z]+\s+)?([^\s()]+)", form
        )
        if head and head.group(1) in names:
            found.append((head.group(1), form))
    missing = sorted(set(names) - {name for name, _ in found})
    if missing:
        raise SystemExit(f"ctil.py: {path} no longer defines {', '.join(missing)}")
    return f"(in-package :{package})\n" + "\n".join(form for _, form in found) + "\n"


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--ctil", type=Path, required=True)
    parser.add_argument("--xspe", type=Path, required=True)
    parser.add_argument("--entries", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--engine", required=True)
    parser.add_argument("--prefix", required=True)
    parser.add_argument("--source", action="append", default=[])
    parser.add_argument("--extract", nargs="+")
    parser.add_argument("--package", default="core")
    parser.add_argument("--include")
    args = parser.parse_args()

    source_root = args.xspe / "src"
    files = core_files(source_root / "files.cmake", source_root)
    if not files:
        raise SystemExit("ctil.py: no XSPE_LISP files in xspe's src/files.cmake")
    files += [source_root / name for name in args.source]

    args.output.parent.mkdir(parents=True, exist_ok=True)
    extracted = args.output.with_suffix(".extract.lisp")
    if args.extract:
        source, *names = args.extract
        write_if_changed(extracted, extract(source_root / source, args.package, names))
        files.append(extracted)

    emitted = args.output.with_suffix(".emit")
    subprocess.run(
        [args.ctil, "--emit", emitted, "--engine", args.engine, "--prefix", args.prefix,
         *(path.as_posix() for path in [*files, args.entries])],
        check=True,
    )
    code = emitted.read_text(encoding="utf-8")
    if args.include:
        anchor = '#include "engine.h"\n'
        if code.count(anchor) != 1:
            raise SystemExit(f"ctil.py: {args.output} no longer includes engine.h once")
        code = code.replace(anchor, f'{anchor}#include "{args.include}"\n')
    write_if_changed(args.output, code)
    emitted.unlink()


if __name__ == "__main__":
    main()
