#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

"""Ordered code modules, defined in tools/modules.json with longest-prefix matching."""

import argparse
import json
from pathlib import Path
import posixpath
import sys

MODULES_REL = "tools/modules.json"
_CACHE = {}


def clean_path(value):
    text = str(value).replace("\\", "/").strip()
    while text.startswith("./"):
        text = text[2:]
    text = posixpath.normpath(text)
    if text == ".":
        return ""
    return text


def _parse(path):
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, UnicodeDecodeError, json.JSONDecodeError) as error:
        raise ValueError(f"cannot read {MODULES_REL}: {error}") from error
    if not isinstance(data, list):
        raise ValueError(f"{MODULES_REL}: expected a JSON list of modules")
    modules = []
    for index, entry in enumerate(data):
        if not isinstance(entry, dict):
            raise ValueError(f"{MODULES_REL}: module {index} is not an object")
        name = entry.get("name")
        title = entry.get("title")
        home = entry.get("home")
        paths = entry.get("paths")
        if not isinstance(name, str) or not name.strip():
            raise ValueError(f"{MODULES_REL}: module {index} has no name")
        if not isinstance(title, str) or not title.strip():
            raise ValueError(f"{MODULES_REL}: module {name} has no title")
        if not isinstance(home, str) or not clean_path(home):
            raise ValueError(f"{MODULES_REL}: module {name} has no home")
        if not isinstance(paths, list) or not paths:
            raise ValueError(f"{MODULES_REL}: module {name} has no paths")
        cleaned = []
        for value in paths:
            if not isinstance(value, str) or not clean_path(value):
                raise ValueError(f"{MODULES_REL}: module {name} has an invalid path")
            cleaned.append(clean_path(value))
        modules.append({
            "name": name.strip(),
            "title": title.strip(),
            "home": clean_path(home),
            "paths": cleaned,
        })
    return modules


def load(root):
    """Return the ordered modules from tools/modules.json, or None when absent."""
    root = Path(root).resolve()
    path = root / MODULES_REL
    try:
        stat = path.stat()
    except OSError:
        return None
    key = (str(path), stat.st_mtime_ns, stat.st_ctime_ns, stat.st_size)
    cached = _CACHE.get(key)
    if cached is not None:
        return cached
    modules = _parse(path)
    _CACHE.clear()
    _CACHE[key] = modules
    return modules


def normalize_query(root, value):
    root = Path(root).resolve()
    text = str(value).replace("\\", "/").strip()
    if not text:
        return None
    candidate = Path(text)
    if candidate.is_absolute():
        try:
            relative = candidate.resolve().relative_to(root)
        except (ValueError, OSError):
            return None
        text = relative.as_posix()
    else:
        while text.startswith("./"):
            text = text[2:]
        text = text.rstrip("/")
        text = posixpath.normpath(text)
        if text == ".":
            return None
        if text == ".." or text.startswith("../") or text.startswith("/"):
            return None
    return text


def _prefix_score(prefix, rel):
    if prefix.endswith("*"):
        base = prefix[:-1]
        if not base or not rel.startswith(base):
            return None
        remainder = rel[len(base):]
        if not remainder or "/" in remainder:
            return None
        return len(base)
    if rel == prefix or rel.startswith(prefix + "/"):
        return len(prefix)
    return None


def module_for(root, path, modules=None):
    """Return the module dict that owns path, or None when path belongs to root."""
    if modules is None:
        try:
            modules = load(root)
        except ValueError:
            return None
    if not modules:
        return None
    rel = normalize_query(root, path)
    if rel is None:
        return None
    best = None
    best_length = -1
    for module in modules:
        for prefix in module["paths"]:
            score = _prefix_score(prefix, rel)
            if score is None or score <= best_length:
                continue
            best_length = score
            best = module
    return best


def prefix_exists(root, prefix):
    root = Path(root).resolve()
    if prefix.endswith("*"):
        base = prefix[:-1]
        if not base:
            return False
        path = root / base
        parent = path.parent
        leaf = path.name
        if not parent.is_dir():
            return False
        try:
            return any(child.name.startswith(leaf) for child in parent.iterdir())
        except OSError:
            return False
    return (root / prefix).exists()


def check(root):
    """Return a list of configuration problems; empty means valid."""
    root = Path(root).resolve()
    if not (root / MODULES_REL).is_file():
        return [f"{MODULES_REL}: file does not exist"]
    try:
        modules = load(root)
    except ValueError as error:
        return [str(error)]
    problems = []
    names = {}
    homes = {}
    prefixes = {}
    for module in modules:
        name = module["name"]
        home = module["home"]
        if name in names:
            problems.append(f"{name}: duplicate name: {name}")
        else:
            names[name] = module
        if home in homes:
            problems.append(f"{name}: duplicate home: {home} (also {homes[home]})")
        else:
            homes[home] = name
        if not (root / home).exists():
            problems.append(f"{name}: missing home: {home}")
        for prefix in module["paths"]:
            if prefix in prefixes:
                problems.append(
                    f"{name}: duplicate path: {prefix} (also {prefixes[prefix]})")
            else:
                prefixes[prefix] = name
            if not prefix_exists(root, prefix):
                problems.append(f"{name}: missing path: {prefix}")
        owner = module_for(root, home, modules=modules)
        if owner is None or owner["name"] != name:
            owner_name = owner["name"] if owner is not None else "root"
            problems.append(
                f"{name}: home {home} belongs to {owner_name}, not {name}")
    return problems


def command_list(root):
    modules = load(root)
    if modules is None:
        raise ValueError(f"{MODULES_REL}: file does not exist")
    for module in modules:
        print(f"{module['name']}\t{module['home']}\t{module['title']}\t"
              + ",".join(module["paths"]))


def command_for(root, path):
    modules = load(root)
    if modules is None:
        raise ValueError(f"{MODULES_REL}: file does not exist")
    module = module_for(root, path, modules=modules)
    print(module["name"] if module is not None else "root")


def build_parser():
    parser = argparse.ArgumentParser(prog="modules.py")
    sub = parser.add_subparsers(dest="command", required=True)
    sub.add_parser("list")
    query = sub.add_parser("for")
    query.add_argument("path")
    sub.add_parser("check")
    return parser


def main(argv=None):
    arguments = build_parser().parse_args(argv)
    root = Path.cwd().resolve()
    try:
        if arguments.command == "list":
            command_list(root)
            return 0
        if arguments.command == "for":
            command_for(root, arguments.path)
            return 0
        if arguments.command == "check":
            problems = check(root)
            for problem in problems:
                print(problem)
            return 1 if problems else 0
    except ValueError as error:
        print(f"modules: {error}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
