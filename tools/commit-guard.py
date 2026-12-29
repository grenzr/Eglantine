#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

import os
import re
import subprocess
import sys

WATCHED_DIRS = ("src/video_core/", "src/core/hle/nvn/", "src/shader_recompiler/")
FIX_CLAIM = re.compile(r"(?i)\b(?:fix|fixes|fixed|resolve|resolves|resolved)\b")
IGNORED_SUBJECT = re.compile(r"^(?:Merge\b|Revert\b|fixup!|squash!)")
VERDICT = re.compile(r"(?i)\b(?:proven|refuted|not reproduced|inconclusive)\b")
PROOF_FILE = re.compile(
    r"(?i)(?:^|[\s(\[`'\"])(?:tools/nx2/)?proofs/[A-Za-z0-9][A-Za-z0-9._-]*(?:\.json)?")
EXEMPT_WORDS = re.compile(
    r"(?i)\b(?:untested|could\s+not\s+reproduce|not\s+a\s+game\s+bug)\b")


def readable_message(text):
    lines = [line for line in text.splitlines() if not line.startswith("#")]
    return "\n".join(lines)


def subject_of(message):
    for line in message.splitlines():
        if line.strip():
            return line.strip()
    return ""


def is_merge_commit():
    try:
        result = subprocess.run(["git", "rev-parse", "--git-path", "MERGE_HEAD"],
                                capture_output=True, text=True, check=False)
        if result.returncode != 0:
            return False
        return os.path.exists(result.stdout.strip())
    except OSError:
        return False


def staged_paths():
    try:
        result = subprocess.run(["git", "diff", "--cached", "--name-only", "-z"],
                                capture_output=True, check=False)
    except OSError:
        return []
    if result.returncode != 0:
        return []
    return [raw.decode("utf-8", "surrogateescape")
            for raw in result.stdout.split(b"\0") if raw]


def touches_watched(paths):
    return any(path.startswith(WATCHED_DIRS) for path in paths)


def has_proof_or_exemption(message):
    return bool(VERDICT.search(message) or PROOF_FILE.search(message)
                or EXEMPT_WORDS.search(message))


def should_warn(message, paths, merge=False):
    cleaned = readable_message(message)
    subject = subject_of(cleaned)
    if not subject:
        return False
    if IGNORED_SUBJECT.match(subject) or merge or is_merge_commit():
        return False
    if not touches_watched(paths):
        return False
    if not FIX_CLAIM.search(cleaned):
        return False
    return not has_proof_or_exemption(cleaned)


def warning():
    return ("Reminder: this commit touches graphics code and its message says a game bug is fixed.\n"
            "A \"fixed\" claim needs a tools/nx2/prove_fix.py verdict (see "
            ".claude/skills/prove-fix/SKILL.md and docs/nx2/fix-proofs.mdx) or the word \"untested\".\n"
            "Name the verdict or proof file in the message, or say \"untested\", "
            "\"could not reproduce\" or \"not a game bug\".\n"
            "This is a reminder only; the commit is not blocked.\n")


def message_command(path):
    try:
        with open(path, encoding="utf-8", errors="replace") as file:
            message = file.read()
    except OSError:
        return 0
    try:
        if should_warn(message, staged_paths()):
            sys.stderr.write(warning())
    except Exception:
        return 0
    return 0


def main(argv=None):
    arguments = sys.argv[1:] if argv is None else argv
    if len(arguments) >= 2 and arguments[0] == "message":
        message_command(arguments[1])
    return 0


if __name__ == "__main__":
    try:
        main()
    finally:
        sys.exit(0)
