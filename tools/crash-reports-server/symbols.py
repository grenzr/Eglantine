# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

import json
import re
import shutil
import subprocess
import threading
from collections import OrderedDict
from pathlib import Path

from schema import OFFSET_RE

COMMIT_RE = re.compile(r"^[0-9a-f]{40}$")
TAG_RE = re.compile(r"^[A-Za-z0-9._-]{1,32}$")
SAFE_FILE_RE = re.compile(r"^[A-Za-z0-9._-]{1,120}$")
CACHE_LIMIT = 4096
SYMBOLIZER_TIMEOUT = 3


def clean_function(value):
    text = value.strip()
    if not text or text == "??":
        return ""
    text = "".join(char for char in text if char.isprintable())
    return text[:240]


def clean_location(value):
    text = re.sub(r"\s*\(discriminator \d+\)$", "", value.strip())
    if not text or text in ("??", "??:0"):
        return "", 0
    parts = text.rsplit(":", 2)
    if len(parts) == 3 and parts[1].isdigit() and parts[2].isdigit():
        file_part, line_text = parts[0], parts[1]
    else:
        file_part, separator, line_text = text.rpartition(":")
        if not separator or not line_text.isdigit():
            return "", 0
    file_name = file_part.replace("\\", "/").rsplit("/", 1)[-1]
    if not SAFE_FILE_RE.fullmatch(file_name):
        file_name = ""
    line = int(line_text)
    if line < 0 or line > 10_000_000:
        line = 0
    return file_name, line


class SymbolStore:
    def __init__(self, directory, symbolizer=""):
        self.directory = Path(directory)
        self.symbolizer = symbolizer.strip() if isinstance(symbolizer, str) else ""
        self.lock = threading.Lock()
        self.cache = OrderedDict()

    def manifest_matches(self, base, report):
        path = base / "manifest.json"
        if not path.is_file():
            return True
        try:
            manifest = json.loads(path.read_text(encoding="utf-8"))
        except (OSError, ValueError):
            return False
        if not isinstance(manifest, dict):
            return False
        build = report.get("build") if isinstance(report.get("build"), dict) else {}
        platform = report.get("platform") if isinstance(report.get("platform"), dict) else {}
        checks = (
            ("commit", build.get("commit")),
            ("tag", build.get("tag")),
            ("os", platform.get("os")),
            ("arch", platform.get("arch")),
        )
        for key, expected in checks:
            value = manifest.get(key)
            if isinstance(value, str) and value and value != expected:
                return False
        return True

    def symbol_files(self, report, module):
        if module != "eglantine":
            return None
        build = report.get("build") if isinstance(report.get("build"), dict) else {}
        platform = report.get("platform") if isinstance(report.get("platform"), dict) else {}
        directories = []
        commit = build.get("commit")
        tag = build.get("tag")
        if isinstance(commit, str) and COMMIT_RE.fullmatch(commit):
            directories.append(commit)
        elif isinstance(tag, str) and TAG_RE.fullmatch(tag):
            directories.append(tag)
        os_name = platform.get("os")
        for directory in directories:
            base = self.directory / directory
            if not self.manifest_matches(base, report):
                continue
            if os_name == "windows":
                for object_name in ("eglantine.exe", "eglantine"):
                    for pdb_name in ("eglantine.pdb", "eglantine.exe.pdb"):
                        object_path = base / object_name
                        pdb_path = base / pdb_name
                        if object_path.is_file() and pdb_path.is_file():
                            return object_path, pdb_path
            elif os_name in ("linux", "macos"):
                for name in ("eglantine.debug", "eglantine"):
                    candidate = base / name
                    if candidate.is_file():
                        return candidate, None
        return None

    def tool_path(self, object_file, pdb_file):
        choices = []
        if self.symbolizer:
            choices.append(self.symbolizer)
        if pdb_file is not None:
            choices.extend(("llvm-symbolizer", "llvm-addr2line"))
        else:
            choices.extend(("llvm-symbolizer", "addr2line", "llvm-addr2line"))
        for choice in choices:
            found = shutil.which(choice)
            if found:
                return found
            candidate = Path(choice)
            if candidate.is_file() and candidate.stat().st_mode & 0o111:
                return str(candidate)
        return None

    def query(self, object_file, pdb_file, offset):
        tool = self.tool_path(object_file, pdb_file)
        if tool is None:
            return None
        name = Path(tool).name.lower()
        if "addr2line" in name and pdb_file is None:
            arguments = [tool, "-f", "-C", "-e", str(object_file), offset]
        else:
            arguments = [
                tool,
                f"--obj={object_file}",
                "--relative-address",
                "--functions=short",
                "--demangle",
            ]
            if pdb_file is not None:
                arguments.append(f"--pdb={pdb_file}")
            arguments.append(offset)
        try:
            result = subprocess.run(
                arguments,
                capture_output=True,
                text=True,
                timeout=SYMBOLIZER_TIMEOUT,
                check=False,
            )
        except (OSError, subprocess.SubprocessError):
            return None
        lines = [line.strip() for line in result.stdout.splitlines() if line.strip()]
        if len(lines) < 2:
            return None
        function = clean_function(lines[0])
        file_name, line = clean_location(lines[1])
        if not function and not file_name and not line:
            return None
        return {"function": function, "file": file_name, "line": line}

    def symbolize_frame(self, report, frame):
        if not isinstance(frame, dict):
            return None
        module = frame.get("module")
        offset = frame.get("offset")
        if not isinstance(module, str) or not isinstance(offset, str):
            return None
        if not OFFSET_RE.fullmatch(offset):
            return None
        symbol_files = self.symbol_files(report, module)
        if symbol_files is None:
            return None
        object_file, pdb_file = symbol_files
        offset = offset.lower()
        key = (str(object_file), str(pdb_file), offset)
        with self.lock:
            if key in self.cache:
                cached = self.cache.pop(key)
                self.cache[key] = cached
                return dict(cached) if cached is not None else None
        symbol = self.query(object_file, pdb_file, offset)
        with self.lock:
            self.cache[key] = symbol
            while len(self.cache) > CACHE_LIMIT:
                self.cache.popitem(last=False)
        return dict(symbol) if symbol is not None else None

    def symbolize_report(self, report):
        if not isinstance(report, dict):
            return report
        failure = report.get("failure")
        if not isinstance(failure, dict):
            return report

        def symbolize_frames(frames):
            if not isinstance(frames, list):
                return
            for frame in frames:
                if isinstance(frame, dict) and "symbol" not in frame:
                    symbol = self.symbolize_frame(report, frame)
                    if symbol is not None:
                        frame["symbol"] = symbol

        symbolize_frames(failure.get("frames"))
        threads = failure.get("threads")
        if isinstance(threads, list):
            for group in threads:
                if isinstance(group, dict):
                    symbolize_frames(group.get("frames"))
        return report
