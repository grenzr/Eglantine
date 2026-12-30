#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

import argparse
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from output import write_if_changed
from sexp import read_file


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--declarations", type=Path, required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()

    declared = []
    data = ['#include "core/constants_data.h"\n']
    for form in read_file(args.declarations):
        kind, name, *values = form
        if kind != "defbytes" or not all(isinstance(v, int) and 0 <= v <= 255 for v in values):
            raise SystemExit(f"constants.py: {name} is not a defbytes of bytes")
        symbol = f"core_{name.lower()}"
        declared.append(f"#define {name}_SIZE {len(values)}\nextern const uint8_t {symbol}[{name}_SIZE];\n")
        rows = ",\n".join(
            "    " + ", ".join(f"0x{v:02x}" for v in values[i : i + 16]) for i in range(0, len(values), 16)
        )
        data.append(f"\nconst uint8_t {symbol}[{name}_SIZE] = {{\n{rows}}};\n")

    header = (
        "#pragma once\n\n#include <stdint.h>\n\n#ifdef __cplusplus\nextern \"C\" {\n#endif\n\n"
        + "".join(declared)
        + "\n#ifdef __cplusplus\n}\n#endif\n"
    )
    args.output.parent.mkdir(parents=True, exist_ok=True)
    write_if_changed(args.output.with_suffix(".h"), header)
    write_if_changed(args.output, "".join(data))


if __name__ == "__main__":
    main()
