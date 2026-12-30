#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

import argparse
import re
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from ctil import core_files
from output import write_if_changed

X86_FILES = """
package hostcpu hostall state flags fp fpmode aes pcmpstr-ops defx86 gen/gp gen/sse gen/avx
gen/avx512 avx512mask avx512zmm gfni sse4a pcmpstr gen/unread x87 x87stack x87forms x87x64 misc
encfit enc tables cost/xclass costk cost/skl cost decomphw zstdhw
"""


def x86_files(source_root):
    return [source_root / "isa/x86" / f"{name}.lisp" for name in X86_FILES.split()]


def a64_files(source_root):
    arm = source_root / "isa/arm"
    listed = re.search(
        r"set\(XSPE_A64\s(.*?)\)\s*$", (arm / "files.cmake").read_text(encoding="utf-8"), re.M | re.S
    )
    if not listed:
        raise SystemExit("decomphw.py: xspe's src/isa/arm/files.cmake no longer lists XSPE_A64")
    names = re.findall(r"\$\{CMAKE_CURRENT_LIST_DIR\}/(\S+\.lisp)", listed.group(1))
    files = [arm / name.replace("${XSPE_A64_MODEL}", "a78c") for name in names]
    return files + [arm / "a64/decomphw.lisp", arm / "a64/zstdhw.lisp"]


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--ctil", type=Path, required=True)
    parser.add_argument("--xspe", type=Path, required=True)
    parser.add_argument("--isa", choices=("x86", "a64"), required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()

    source_root = args.xspe / "src"
    files = core_files(source_root / "files.cmake", source_root)
    files += x86_files(source_root) if args.isa == "x86" else a64_files(source_root)
    files.append(args.xspe / "cmake/decomphw.lisp")
    plan = subprocess.run(
        [args.ctil, "--eval", *files], check=True, stdout=subprocess.PIPE, encoding="utf-8"
    ).stdout
    if not re.search(r"\*decomp-zst-seq-hw-len\*\) [1-9]", plan):
        raise SystemExit(f"decomphw.py: xspe emitted no {args.isa} Zstandard kernels")
    args.output.parent.mkdir(parents=True, exist_ok=True)
    write_if_changed(args.output, plan)


if __name__ == "__main__":
    main()
