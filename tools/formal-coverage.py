#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

"""Tell when code changed that a formal model in src/tests/formal describes.

    formal-coverage.py check           exit 1 and name the model and code that no longer match
    formal-coverage.py sync <model>    record that the model describes the code as it is now
"""

import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parent.parent
MODELS = ROOT / "src/tests/formal"


def region(text, anchor):
    begin = text.find(anchor["from"])
    if begin < 0 or text.find(anchor["from"], begin + 1) >= 0:
        return None
    end = text.find(anchor["to"], begin + len(anchor["from"]))
    return None if end < 0 else " ".join(text[begin:end].split())


def digest(text, anchor):
    body = region(text, anchor)
    return None if body is None else hashlib.sha256(body.encode()).hexdigest()[:16]


def current(anchor, root=ROOT):
    path = root / anchor["file"]
    return digest(path.read_text(encoding="utf-8"), anchor) if path.is_file() else None


def stale(coverage, root=ROOT):
    return [(anchor, "changed" if now else "moved or renamed")
            for anchor in coverage["covered"] if (now := current(anchor, root)) != anchor["hash"]]


def tables():
    return {path.name.removesuffix(".coverage.json"): path for path in sorted(MODELS.glob("*.coverage.json"))}


def check():
    bad = False
    uncovered = {path.stem for path in MODELS.glob("*.cpp")} - tables().keys()
    for name in sorted(uncovered):
        print(f"src/tests/formal/{name}.cpp has no {name}.coverage.json: name the code it describes",
              file=sys.stderr)
        bad = True
    for name, path in tables().items():
        coverage = json.loads(path.read_text(encoding="utf-8"))
        found = stale(coverage)
        for anchor, reason in found:
            print(f"{anchor['file']}: {anchor['what']} ({reason})", file=sys.stderr)
        if found:
            files = " ".join(sorted({anchor["file"] for anchor, _ in found}))
            print(f"src/tests/formal/{name}.cpp describes the code at {coverage['synced_commit'][:12]}.\n"
                  f"Read: git diff {coverage['synced_commit'][:12]} -- {files}\n"
                  "Then follow .claude/skills/maintain-formal-verification-skill.", file=sys.stderr)
            bad = True
    if not bad:
        print("formal models match the code they describe")
    return int(bad)


def sync(name):
    path = tables().get(name)
    if path is None:
        sys.exit(f"unknown model {name}; known: {', '.join(tables())}")
    coverage = json.loads(path.read_text(encoding="utf-8"))
    for anchor in coverage["covered"]:
        now = current(anchor)
        if now is None:
            sys.exit(f"{anchor['file']}: cannot find {anchor['what']} exactly once; correct its from and to")
        anchor["hash"] = now
    coverage["synced_commit"] = subprocess.run(
        ["git", "rev-parse", "HEAD"], cwd=ROOT, capture_output=True, text=True, check=True).stdout.strip()
    path.write_text(json.dumps(coverage, indent=2, ensure_ascii=False) + "\n", encoding="utf-8")
    print(f"{name} synced with the working tree on {coverage['synced_commit'][:12]}")
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    commands = parser.add_subparsers(dest="command", required=True)
    commands.add_parser("check")
    commands.add_parser("sync").add_argument("model")
    args = parser.parse_args()
    return check() if args.command == "check" else sync(args.model)


if __name__ == "__main__":
    sys.exit(main())
