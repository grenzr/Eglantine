#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

"""Check the benchmark's screen readers against a local library of saved game screenshots."""

import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
import os
import re
import subprocess
import sys
import time
from pathlib import Path

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[1]
sys.path.insert(0, str(HERE))
import benchmark
import benchmark_mkw as mkw
READERS = ("menu", "not_menu", "row", "select", "timer", "map", "course")
TOOL_FILES = (HERE / "benchmark.py", HERE / "benchmark_mkw.py", HERE / "benchmark_screens.py")
READ = {"row": lambda p: mkw.highlighted_row(p), "select": lambda p: mkw.selection_screen(p),
        "timer": lambda p: bool(benchmark.race_timer_running(p)),
        "map": lambda p: mkw.ocean_margin(p) >= 0.85, "course": lambda p: _course(p)}


def library_dir():
    if os.environ.get("EGLANTINE_BENCH_SCREENS"):
        return Path(os.environ["EGLANTINE_BENCH_SCREENS"]).expanduser()
    return Path(os.environ.get("XDG_DATA_HOME") or Path.home() / ".local/share") / "eglantine/benchmark-screens"


def sha256_file(path):
    digest = hashlib.sha256()
    with Path(path).open("rb") as stream:
        while block := stream.read(1 << 20):
            digest.update(block)
    return digest.hexdigest()


def _slug(text):
    value = re.sub(r"[^a-z0-9]+", "-", text.casefold()).strip("-")
    return value[:32].rstrip("-") or "screen"


def _inside_repo(path):
    resolved = Path(path).expanduser().resolve(strict=False)
    return resolved == REPO or REPO in resolved.parents


def _menu_labels():
    labels = set()
    def visit(node):
        if isinstance(node, dict):
            for key, value in node.items():
                if key in ("wait_menu", "wait_menu_optional") and isinstance(value, str) and value.strip():
                    labels.add(value)
                else:
                    visit(value)
        elif isinstance(node, list):
            for item in node:
                visit(item)
    for path in sorted((HERE / "benchmarks").glob("*.json")):
        visit(json.loads(path.read_text()))
    return sorted(labels)


def parse_expect(items):
    expect, menus = {}, {mkw.normalize_label(n): n for n in _menu_labels()}
    courses = {mkw.normalize_label(n): n for n in mkw.course_names()}
    for item in items:
        reader, sep, value = item.partition("=")
        if not sep:
            raise ValueError(f"expectation must be READER=VALUE: {item!r}")
        if reader not in READERS:
            raise ValueError(f"unknown reader: {reader!r}")
        if reader in ("menu", "not_menu"):
            label = menus.get(mkw.normalize_label(value))
            if reader == "menu" and label is None and mkw.normalize_label(value):
                label = value
            if label is None:
                raise ValueError(f"unknown menu label: {value!r}")
            current = expect.setdefault(reader, [])
            label not in current and current.append(label)
        elif reader in ("row", "select"):
            valid = (tuple(mkw.MENU_ROWS) if reader == "row" else ("character", "kart")) + ("none",)
            if value not in valid:
                raise ValueError(f"invalid {reader} expectation: {value!r}")
            expect[reader] = None if value == "none" else value
        elif reader in ("timer", "map"):
            if value not in ("true", "false"):
                raise ValueError(f"{reader} expects true or false: {value!r}")
            expect[reader] = value == "true"
        else:
            label = None if value == "none" else courses.get(mkw.normalize_label(value))
            if value != "none" and label is None:
                raise ValueError(f"unknown course: {value!r}")
            expect[reader] = label
    return expect


def load_index(library):
    path = Path(library) / "index.json"
    if not path.is_file():
        return {"screens": []}
    data = json.loads(path.read_text())
    if isinstance(data, dict) and isinstance(data.get("screens"), list):
        return data
    raise ValueError(f"invalid screenshot index: {path}")


def _merge(existing, incoming):
    merged = {key: list(value) if isinstance(value, list) else value for key, value in existing.items()}
    for reader, value in incoming.items():
        if reader in ("menu", "not_menu"):
            current = merged.setdefault(reader, [])
            current.extend(label for label in value if label not in current)
        else:
            merged[reader] = value
    return merged


def _cached(name, png, cache, reader):
    if name not in cache:
        cache[name] = reader(png)
    return cache[name]


def _course(png):
    spot = mkw.snapped_spot(png)
    return None if spot is None else mkw.card_name(png, spot, mkw.course_names())


def _fmt(value):
    return json.dumps(value, sort_keys=True)


def _failure(item):
    name, reader, expected, got = item
    return f"{name}: {reader}: expected {_fmt(expected)}, got {_fmt(got)}"


def _check_one(reader, expected, png, cache):
    if reader in ("menu", "not_menu"):
        lines = _cached("menu_lines", png, cache, benchmark.menu_lines)
        matches = [benchmark.menu_matches(lines, label) for label in expected]
        return (all(matches) if reader == "menu" else not any(matches)), lines
    got = _cached(reader, png, cache, READ[reader])
    if reader == "row" and expected is not None:
        return got is not None and abs(got - mkw.MENU_ROWS[expected]) <= 40, got
    return got == expected, got


def add_screen(image, expect, library=None):
    lib = Path(library) if library is not None else library_dir()
    if _inside_repo(lib):
        raise ValueError(f"screenshot library must not be inside the repository: {lib}")
    image = Path(image).expanduser()
    if not image.is_file():
        raise FileNotFoundError(f"missing image: {image}")
    data = image.read_bytes()
    digest = hashlib.sha256(data).hexdigest()
    index = load_index(lib)
    entries = index["screens"]
    entry = next((item for item in entries if item.get("sha256") == digest), None)
    if entry is None:
        stem, suffix = f"{digest[:12]}-{_slug(image.stem)}", 2
        name, taken = f"{stem}.png", {item.get("file") for item in entries}
        while name in taken or (lib / name).exists():
            name, suffix = f"{stem}-{suffix}.png", suffix + 1
        entry = {"file": name, "sha256": digest, "expect": {}}
        entries.append(entry)
    lib.mkdir(parents=True, exist_ok=True)
    (lib / entry["file"]).write_bytes(data)
    entry["expect"] = _merge(entry.get("expect", {}), expect)
    (lib / "index.json").write_text(json.dumps(index, indent=2) + "\n")
    cache = {}
    for reader, expected in expect.items():
        try:
            passed, got = _check_one(reader, expected, data, cache)
        except (OSError, subprocess.SubprocessError) as error:
            passed, got = False, f"error: {error}"
        if not passed:
            print(f"mismatch: {entry['file']}: {reader}: expected {_fmt(expected)}, got {_fmt(got)}")
    return entry


def show_image(image):
    png = Path(image).expanduser().read_bytes()
    cache = {}
    readers = (("menu lines", "menu_lines", benchmark.menu_lines),) + tuple((n, n, fn) for n, fn in READ.items())
    for label, key, fn in readers:
        try:
            value = _fmt(_cached(key, png, cache, fn))
        except (OSError, subprocess.SubprocessError) as error:
            value = f"error: {error}"
        print(f"{label}: {value}")


def _check_entry(library, entry):
    name = entry.get("file", "")
    path = Path(library) / name
    if not path.is_file():
        return [(name, "file", "present", "missing")]
    data = path.read_bytes()
    digest = hashlib.sha256(data).hexdigest()
    if digest != entry.get("sha256"):
        return [(name, "sha256", entry.get("sha256"), digest)]
    failures, cache = [], {}
    for reader, expected in entry.get("expect", {}).items():
        try:
            passed, got = _check_one(reader, expected, data, cache)
        except (OSError, subprocess.SubprocessError) as error:
            passed, got = False, f"error: {error}"
        if not passed:
            failures.append((name, reader, expected, got))
    return failures


def run_check(library=None, substring=None):
    os.environ["OMP_THREAD_LIMIT"] = "1"
    lib = Path(library) if library is not None else library_dir()
    entries = load_index(lib)["screens"]
    if substring is not None:
        entries = [entry for entry in entries if substring in entry.get("file", "")]
    total = sum(len(entry.get("expect", {})) for entry in entries)
    started, failures = time.monotonic(), []
    if entries:
        with ThreadPoolExecutor(max_workers=min(8, os.cpu_count() or 1)) as pool:
            for result in pool.map(lambda entry: _check_entry(lib, entry), entries):
                failures.extend(result)
    return failures, total, len(entries), time.monotonic() - started


def _cache_key(library, entries):
    digest = hashlib.sha256()
    for path in TOOL_FILES:
        digest.update(sha256_file(path).encode())
    digest.update((Path(library) / "index.json").read_bytes())
    for entry in entries:
        try:
            stat = (Path(library) / entry.get("file", "")).stat()
            state = f"{stat.st_size}:{stat.st_mtime_ns}"
        except OSError:
            state = "missing"
        digest.update(f"{entry.get('file', '')}:{state}".encode())
    return digest.hexdigest()


def require_passing():
    library = library_dir()
    entries = load_index(library)["screens"]
    if not entries:
        print("benchmark screens: no saved screenshots in library; skipping")
        return
    key = _cache_key(library, entries)
    try:
        if json.loads((library / "passed.json").read_text()).get("key") == key:
            return
    except (OSError, ValueError, AttributeError):
        pass
    failures, total, _, _ = run_check(library)
    if failures:
        details = "\n".join(_failure(item) for item in failures)
        raise RuntimeError(f"saved screenshot check failed ({len(failures)} of {total}):\n{details}\n"
                           f"repeat with: python3 -I {HERE / 'benchmark_screens.py'} check")
    (library / "passed.json").write_text(json.dumps({"key": key}) + "\n")


def _import_mappings():
    menus, courses = {}, {}
    for table, names in ((menus, _menu_labels()), (courses, mkw.course_names())):
        for name in names:
            table[_slug(name)] = table[mkw.normalize_label(name)] = name
    return menus, courses


def import_run(run_dir, yes, library=None):
    print("note: labels come from the readers themselves, so look at the pictures first")
    root = Path(run_dir).expanduser()
    paths = set(root.glob("**/screens/*.png"))
    if root.name == "screens":
        paths.update(root.glob("*.png"))
    menus, courses = _import_mappings()
    planned = []
    for path in sorted(paths):
        match = re.fullmatch(r"(\d+)-(menu|select|timer|course)-(.+)\.png", path.name)
        if match is None:
            print(f"skip {path}: name is not NN-<reader>-<value>.png")
            continue
        _, reader, value = match.groups()
        label = menus.get(value) or menus.get(mkw.normalize_label(value))
        name = courses.get(value) or courses.get(mkw.normalize_label(value))
        if reader == "menu" and label is not None:
            expect = {"menu": [label]}
        elif reader == "course" and name is not None:
            expect = {"course": name}
        elif reader == "select" and value in ("character", "kart"):
            expect = {"select": value}
        elif reader == "timer" and value == "running":
            expect = {"timer": True}
        else:
            print(f"skip {path}: cannot map {reader} value {value!r}")
            continue
        print(f"{path}: {_fmt(expect)}")
        planned.append((path, expect))
    if not yes:
        print(f"{len(planned)} screenshots would be added; pass --yes to add them")
        return
    for path, expect in planned:
        add_screen(path, expect, library)


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)
    add, show, importer, check = (sub.add_parser(n) for n in ("add", "show", "import", "check"))
    add.add_argument("image", type=Path)
    add.add_argument("--expect", action="append", required=True)
    show.add_argument("image", type=Path)
    importer.add_argument("run_dir", type=Path)
    importer.add_argument("--yes", action="store_true")
    check.add_argument("--file", dest="substring")
    args = parser.parse_args(argv)
    try:
        if args.command == "add":
            entry = add_screen(args.image, parse_expect(args.expect))
            print(f"added {entry['file']}")
            return 0
        if args.command == "show":
            show_image(args.image)
            return 0
        if args.command == "import":
            import_run(args.run_dir, args.yes)
            return 0
        failures, total, count, elapsed = run_check(substring=args.substring)
        for item in failures:
            print(_failure(item))
        print(f"{len(failures)} failed of {total} expectations on {count} screenshots in {elapsed:.2f}s")
        return 1 if failures else 0
    except (OSError, ValueError, RuntimeError, KeyError, json.JSONDecodeError) as error:
        print(f"benchmark_screens: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
