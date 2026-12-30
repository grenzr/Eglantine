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

STRING_ARRAY = re.compile(
    r'(const unsigned char \w+\[\d+\] =)((?:\n\t"(?:\\x[0-9a-f]{2})*")+);'
)


def numeric_arrays(text):
    def rewrite(match):
        lines = (
            "".join(f"0x{byte}," for byte in re.findall(r"\\x([0-9a-f]{2})", line))
            for line in match.group(2).split("\n")[1:]
        )
        return match.group(1) + " {\n" + "\n".join(lines) + "\n};"

    return STRING_ARRAY.sub(rewrite, text)


def string_array(name, data):
    lines = "".join(
        '\n\t"' + "".join(f"\\x{byte:02x}" for byte in data[at : at + 32]) + '"'
        for at in range(0, len(data), 32)
    )
    return (
        f"\nconst unsigned char {name}[{len(data) + 1}] ={lines};\n"
        f"const uint32_t {name}_size = {len(data)};\n"
    )


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--plfont", required=True)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--numeric", action="store_true")
    parser.add_argument("--fallback", required=True, type=Path)
    parser.add_argument("fonts", nargs=5)
    args = parser.parse_args()

    args.output.parent.mkdir(parents=True, exist_ok=True)
    scratch = args.output.with_suffix(".tmp")
    subprocess.run([args.plfont, str(scratch), *args.fonts], check=True)
    text = scratch.read_text(encoding="utf-8")
    scratch.unlink()
    text += string_array("eglantine_fallback_font", args.fallback.read_bytes())
    write_if_changed(args.output, numeric_arrays(text) if args.numeric else text)


if __name__ == "__main__":
    main()
