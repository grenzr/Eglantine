# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

"""Download the public GitHub benchmark save bank into a local cache."""

import hashlib
import json
import os
from pathlib import Path, PurePosixPath
import re
import shutil
import signal
import stat
import sys
import tempfile
import urllib.request
import zipfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
from benchmark import load_suite


ARCHIVE_URL = "https://codeload.github.com/Eglantine-Community/docs/zip/refs/heads/master"
MAX_BYTES = 128 * 1024 * 1024
PROGRAM_ID = re.compile(r"[0-9A-F]{16}")


def cache_dir():
    return Path(os.environ.get("XDG_CACHE_HOME") or Path.home() / ".cache") / "eglantine" / "benchmark-save-bank"


def cached_suites():
    root = cache_dir()
    try:
        revision = (root / "current").read_text().strip()
    except OSError:
        return []
    if not re.fullmatch(r"[a-f0-9]{64}", revision):
        return []
    return sorted(path for path in (root / revision).glob("*/suite.json")
                  if PROGRAM_ID.fullmatch(path.parent.name))


def relative_path(value):
    if not isinstance(value, str) or not value or any(char in value for char in "\\:$~"):
        raise ValueError(f"expected a relative bank path: {value!r}")
    path = PurePosixPath(value)
    if path.is_absolute() or ".." in path.parts or not path.parts:
        raise ValueError(f"expected a relative bank path: {value!r}")
    return path


def extract_bank(archive, target):
    """Extract only published program-ID directories, as regular files."""
    extracted = 0
    with zipfile.ZipFile(archive) as source:
        for member in source.infolist():
            path = PurePosixPath(member.filename)
            if (len(path.parts) < 3 or path.parts[1] != "benchmark-saves"
                    or not PROGRAM_ID.fullmatch(path.parts[2])):
                continue
            relative_path(member.filename)
            kind = stat.S_IFMT(member.external_attr >> 16)
            if kind not in (0, stat.S_IFDIR, stat.S_IFREG):
                raise ValueError(f"unsupported archive entry: {member.filename}")
            output = target.joinpath(*path.parts[2:])
            if member.is_dir():
                output.mkdir(parents=True, exist_ok=True)
                continue
            extracted += member.file_size
            if extracted > MAX_BYTES:
                raise ValueError("the extracted GitHub save bank exceeds 128 MiB")
            output.parent.mkdir(parents=True, exist_ok=True)
            with source.open(member) as data, output.open("xb") as file:
                shutil.copyfileobj(data, file)


def validate_bank(bank):
    suites = sorted(bank.glob("*/suite.json"))
    if not suites:
        raise ValueError("no published benchmark suites on GitHub yet")
    for path in suites:
        raw = json.loads(path.read_text(encoding="utf-8"))
        if not isinstance(raw, dict) or raw.keys() - {"cases", "baseline", "repeats"}:
            raise ValueError(f"{path.parent.name}: unexpected online suite settings")
        if not isinstance(raw.get("cases"), list):
            raise ValueError(f"{path.parent.name}: online suite requires cases")
        for case in raw["cases"]:
            if not isinstance(case, dict) or case.get("program_id") != path.parent.name:
                raise ValueError(f"{path.parent.name}: case does not match the program ID")
            relative_path(case["game"])
            save = case["save"]
            if not isinstance(save, dict) or save.get("target") != "auto":
                raise ValueError(f"{path.parent.name}: online saves must use target 'auto'")
            snapshot = path.parent / relative_path(save["source"])
            if not snapshot.is_dir() or not any(snapshot.iterdir()):
                raise ValueError(f"{path.parent.name}: missing save export {save['source']}")
            if "input_file" in case:
                relative_path(case["input_file"])
        load_suite(path, None, None, include_disabled=True)


def refresh():
    root = cache_dir().resolve()
    root.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=".download-", dir=root) as temporary:
        work = Path(temporary)
        archive = work / "docs.zip"
        request = urllib.request.Request(ARCHIVE_URL, headers={"User-Agent": "Eglantine-NX2-Benchmarks"})
        digest = hashlib.sha256()
        with urllib.request.urlopen(request, timeout=15) as response, archive.open("wb") as file:
            downloaded = 0
            while chunk := response.read(256 * 1024):
                downloaded += len(chunk)
                if downloaded > MAX_BYTES:
                    raise ValueError("the GitHub archive exceeds 128 MiB")
                digest.update(chunk)
                file.write(chunk)
        revision = digest.hexdigest()
        destination = root / revision
        if not destination.is_dir():
            bank = work / "bank"
            extract_bank(archive, bank)
            validate_bank(bank)
            try:
                bank.rename(destination)
            except OSError:
                if not destination.is_dir():
                    raise
        pointer = work / "current"
        pointer.write_text(revision + "\n")
        pointer.replace(root / "current")


def interrupted(_signum, _frame):
    raise SystemExit(130)


if __name__ == "__main__":
    signal.signal(signal.SIGTERM, interrupted)
    try:
        refresh()
    except (OSError, ValueError, TypeError, KeyError, zipfile.BadZipFile) as error:
        print(str(error), file=sys.stderr)
        sys.exit(1)
