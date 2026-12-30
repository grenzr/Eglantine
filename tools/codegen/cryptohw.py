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
from decomphw import a64_files, x86_files
from output import write_if_changed

FACTS = """(in-package :core)
(defmodel host-facts :role :facts :build-model "dynamic" :cpu :dynamic :gpu :dynamic :window :dynamic)
"""
ARRAY = re.compile(
    r"\(setf \(symbol-value '\*([a-z0-9-]+)\*\)\s+\(make-array \d+[^']*'[^']*?"
    r":initial-contents '\(([^()]*)\)",
)
SCALAR = re.compile(r"\(setf \(symbol-value '\*([a-z0-9-]+)\*\) (\d+)\)")


def parse(plan):
    values = {name: int(value) for name, value in SCALAR.findall(plan)}
    for name, body in ARRAY.findall(plan):
        values[name] = [
            int(word[2:], 16) if word.startswith("#x") else int(word) for word in body.split()
        ]
    return values


def evaluate(ctil, files):
    return parse(
        subprocess.run(
            [ctil, "--eval", *files], check=True, stdout=subprocess.PIPE, encoding="utf-8"
        ).stdout
    )


def byte_array(name, data):
    lines = [
        "    " + " ".join(f"0x{byte:02x}," for byte in data[at : at + 16])
        for at in range(0, len(data), 16)
    ]
    return f"alignas(64) inline constexpr unsigned char {name}[] = {{\n" + "\n".join(lines) + "\n};\n"


def aes_tables(plan):
    tiers = plan.get("aes-ctr-hw-tiers", 0)
    if not tiers:
        raise SystemExit("cryptohw.py: xspe emitted no AES kernels")
    offsets = plan["aes-ctr-hw-tier-off"]
    lengths = plan["aes-ctr-hw-tier-len"]
    pool = b"".join(word.to_bytes(8, "little") for word in plan["aes-ctr-hw-pool64"])
    used = 0
    slots = []
    for tier in range(tiers):
        for mode in range(4):
            for rounds in range(3):
                slot = mode * 9 + tier * 3 + rounds
                if not lengths[slot]:
                    raise SystemExit(f"cryptohw.py: xspe emitted no AES kernel for slot {slot}")
                slots.append(offsets[slot])
                used = max(used, offsets[slot] + lengths[slot])
    requirements = ", ".join(str(value) for value in plan["aes-ctr-hw-tier-req"][:tiers])
    return (
        f"inline constexpr unsigned kAesTierCount = {tiers};\n"
        f"inline constexpr unsigned kAesTierFeatures[] = {{{requirements}}};\n"
        f"inline constexpr unsigned kAesEntry[] = {{{', '.join(str(off) for off in slots)}}};\n"
        + byte_array("kAesPool", pool[:used])
    )


def sha_tables(plan):
    out = []
    for algorithm, name in (("sha256", "Sha256"), ("sha1", "Sha1")):
        length = plan.get(f"{algorithm}-hw-len", 0)
        if not length:
            raise SystemExit(f"cryptohw.py: xspe emitted no {name} kernel")
        out.append(
            f"inline constexpr unsigned k{name}Features = {plan[f'{algorithm}-hw-req']};\n"
            + byte_array(f"k{name}Code", bytes(plan[f"{algorithm}-hw-code"][:length]))
        )
    return "".join(out)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--ctil", type=Path, required=True)
    parser.add_argument("--xspe", type=Path, required=True)
    parser.add_argument("--isa", choices=("x86", "a64"), required=True)
    parser.add_argument("--output", type=Path, required=True)
    args = parser.parse_args()

    source_root = args.xspe / "src"
    args.output.parent.mkdir(parents=True, exist_ok=True)
    facts = args.output.with_suffix(".facts.lisp")
    write_if_changed(facts, FACTS)
    files = [*core_files(source_root / "files.cmake", source_root), facts]
    if args.isa == "x86":
        directory = source_root / "isa/x86"
        files += x86_files(source_root) + [directory / "cost/znver4.lisp"]
    else:
        directory = source_root / "isa/arm/a64"
        files += a64_files(source_root)
    files = [
        name
        for name in files
        if name.parent != directory or name.name not in ("decomphw.lisp", "zstdhw.lisp")
    ]

    aes = evaluate(args.ctil, [
        *files,
        directory / "aesctr.lisp",
        args.xspe / "cmake/aesctr_dyn.lisp",
        args.xspe / "cmake/aesctr.lisp",
    ])
    sha = evaluate(args.ctil, [*files, directory / "shahw.lisp", args.xspe / "cmake/shahw.lisp"])

    write_if_changed(
        args.output,
        "#pragma once\n\nnamespace Core::Crypto::Xspe::Kernels {\n\n"
        + aes_tables(aes)
        + sha_tables(sha)
        + "\n}\n",
    )


if __name__ == "__main__":
    main()
