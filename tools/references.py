#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

"""Locate, inspect and cite local reference checkouts and notes."""

import argparse
from dataclasses import asdict, dataclass, field
from datetime import datetime, timezone
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
from urllib.parse import quote

ROOT = Path(__file__).resolve().parent.parent
REFERENCES_PATH = ROOT / "tools" / "references.json"
CONFIG_KEY = "eglantine.referenceDir"
ENV_DIRS = "EGLANTINE_REFERENCE_DIRS"
ENV_OLD_DIR = "EGLANTINE_DRIVER_REFERENCE_DIR"
MAX_GREP_LINES = 200
STATUS_TIMEOUT = 5
REMOVABLE_PREFIXES = ("/run/media/", "/media/", "/mnt/", "/Volumes/")
REQUIRED_FIELDS = ("name", "dirs", "upstream", "kind", "answers", "key_paths", "spdx", "copy",
                   "checked")
SCHEME_REMOTE = re.compile(r"^[A-Za-z][A-Za-z0-9+.-]*://(?:[^@/]+@)?([^/:]+)(?::\d+)?/(.+)$")
SCP_REMOTE = re.compile(r"^(?:[^@/]+@)?([^:/]+):(.+)$")


class ReferencesError(Exception):
    pass


@dataclass
class Reference:
    name: str
    dirs: tuple
    upstream: str | None
    kind: str
    answers: str
    key_paths: dict
    spdx: str
    copy: str
    checked: dict | None


@dataclass
class Hit:
    reference: Reference
    path: Path
    kind: str
    is_git: bool
    commit: str | None = None
    commit_timestamp: int | None = None
    remote_urls: tuple = ()
    remote_match: bool | None = None
    dirty: bool | None = None


@dataclass
class Resolved:
    reference: Reference
    selected: Hit | None
    duplicates: list = field(default_factory=list)
    states: list = field(default_factory=list)
    warnings: list = field(default_factory=list)


def load_references(path):
    try:
        raw = path.read_text(encoding="utf-8")
    except OSError as exc:
        raise ReferencesError(f"cannot read {path}: {exc.strerror or exc}") from exc
    try:
        data = json.loads(raw)
    except json.JSONDecodeError as exc:
        raise ReferencesError(
            f"{path}: invalid JSON at line {exc.lineno} column {exc.colno}: {exc.msg}") from exc
    if not isinstance(data, list):
        raise ReferencesError(f"{path}: top level must be a list of reference entries")
    references = []
    seen = set()
    for index, entry in enumerate(data):
        where = f"{path}: entry {index + 1}"
        if not isinstance(entry, dict):
            raise ReferencesError(f"{where} must be an object")
        for name in REQUIRED_FIELDS:
            if name not in entry:
                raise ReferencesError(f"{where} is missing {name}")
        name = entry["name"]
        if not isinstance(name, str) or not name:
            raise ReferencesError(f"{where} needs a non-empty name")
        if name in seen:
            raise ReferencesError(f"{where}: duplicate reference name {name}")
        seen.add(name)
        dirs = entry["dirs"]
        if not isinstance(dirs, list) or not dirs or not all(
                isinstance(item, str) and item for item in dirs):
            raise ReferencesError(f"{where} needs a non-empty list of directory names")
        if entry["kind"] not in ("git", "notes"):
            raise ReferencesError(f"{where} kind must be git or notes")
        if entry["upstream"] is not None and not isinstance(entry["upstream"], str):
            raise ReferencesError(f"{where} upstream must be a string or null")
        for field_name in ("answers", "spdx", "copy"):
            if not isinstance(entry[field_name], str) or not entry[field_name]:
                raise ReferencesError(f"{where} needs a non-empty {field_name}")
        if not isinstance(entry["key_paths"], dict) or not all(
                isinstance(key, str) and isinstance(value, str)
                for key, value in entry["key_paths"].items()):
            raise ReferencesError(f"{where} key_paths must map paths to descriptions")
        checked = entry["checked"]
        if checked is not None:
            if not isinstance(checked, dict) or not isinstance(checked.get("commit"), str) \
                    or not isinstance(checked.get("date"), str):
                raise ReferencesError(f"{where} checked must hold commit and date strings or null")
        references.append(Reference(
            name=name, dirs=tuple(dirs), upstream=entry["upstream"], kind=entry["kind"],
            answers=entry["answers"], key_paths=entry["key_paths"], spdx=entry["spdx"],
            copy=entry["copy"], checked=checked))
    return references


def reference_as_dict(reference):
    data = asdict(reference)
    data["dirs"] = list(reference.dirs)
    return data


def git_env(env=None):
    result = dict(os.environ if env is None else env)
    result.update({
        "GIT_OPTIONAL_LOCKS": "0",
        "GIT_TERMINAL_PROMPT": "0",
        "GIT_PAGER": "cat",
        "PAGER": "cat",
        "GIT_EDITOR": "true",
    })
    return result


def git_run(root, *args, env=None, timeout=STATUS_TIMEOUT):
    return subprocess.run(
        ["git", "-C", str(root), *args], capture_output=True, text=True,
        env=git_env(env), timeout=timeout)


def env_roots(env=None):
    values = os.environ if env is None else env
    result = []
    for variable in (ENV_DIRS, ENV_OLD_DIR):
        raw = values.get(variable)
        if not raw:
            continue
        for part in raw.split(os.pathsep):
            if part.strip():
                result.append(part)
    return result


def config_roots(repo, env=None):
    try:
        result = git_run(repo, "config", "--get-all", "-z", CONFIG_KEY, env=env)
    except (OSError, subprocess.TimeoutExpired):
        return []
    if result.returncode != 0:
        return []
    return [item for item in result.stdout.split("\0") if item]


def normalize_root(item, repo):
    path = Path(item).expanduser()
    if not path.is_absolute():
        path = repo / path
    return Path(os.path.normpath(str(path)))


def candidate_roots(repo, env=None):
    raw = env_roots(env) + config_roots(repo, env) + [
        str(repo.parent / "driver-reference"), str(repo.parent)]
    result = []
    seen = set()
    for item in raw:
        path = normalize_root(item, repo)
        key = str(path)
        if key not in seen:
            seen.add(key)
            result.append(path)
    return result


def looks_removable(path):
    text = str(path)
    return any(text.startswith(prefix) for prefix in REMOVABLE_PREFIXES)


def split_remote(url):
    if not url:
        return None
    text = url.strip()
    match = SCHEME_REMOTE.match(text) or SCP_REMOTE.match(text)
    if not match:
        return None
    host = match.group(1)
    path = match.group(2).strip("/")
    if path.endswith(".git"):
        path = path[:-4]
    path = path.strip("/")
    if not path:
        return None
    return host, path


def remotes_match(left, right):
    first = split_remote(left)
    second = split_remote(right)
    if first and second:
        return (first[0].lower(), first[1].lower()) == (second[0].lower(), second[1].lower())
    if first or second:
        return False
    return str(left).strip().rstrip("/").removesuffix(".git") == \
        str(right).strip().rstrip("/").removesuffix(".git")


def git_checkout_root(path, env=None):
    try:
        result = git_run(path, "rev-parse", "--show-toplevel", env=env)
    except (OSError, subprocess.TimeoutExpired):
        return False
    if result.returncode != 0:
        return False
    return Path(result.stdout.strip()).resolve() == path.resolve()


def git_commit(path, env=None):
    try:
        result = git_run(path, "rev-parse", "--verify", "HEAD", env=env)
    except (OSError, subprocess.TimeoutExpired):
        return None
    if result.returncode != 0:
        return None
    return result.stdout.strip() or None


def git_commit_timestamp(path, env=None):
    try:
        result = git_run(path, "log", "-1", "--format=%ct", "HEAD", env=env)
    except (OSError, subprocess.TimeoutExpired):
        return None
    if result.returncode != 0:
        return None
    try:
        return int(result.stdout.strip())
    except ValueError:
        return None


def git_remote_urls(path, env=None):
    try:
        result = git_run(path, "remote", "-v", env=env)
    except (OSError, subprocess.TimeoutExpired):
        return ()
    if result.returncode != 0:
        return ()
    urls = []
    for line in result.stdout.splitlines():
        parts = line.split()
        if len(parts) >= 3 and parts[2] != "(push)" and parts[1] not in urls:
            urls.append(parts[1])
    return tuple(urls)


def build_hit(reference, path, env=None):
    if reference.kind == "notes":
        return Hit(reference=reference, path=path, kind="notes", is_git=False)
    is_git = git_checkout_root(path, env)
    if not is_git:
        return Hit(reference=reference, path=path, kind="git", is_git=False)
    urls = git_remote_urls(path, env)
    remote_match = None
    if reference.upstream:
        remote_match = any(remotes_match(url, reference.upstream) for url in urls)
    return Hit(
        reference=reference, path=path, kind="git", is_git=True,
        commit=git_commit(path, env), commit_timestamp=git_commit_timestamp(path, env),
        remote_urls=urls, remote_match=remote_match)


def discover(repo, references, env=None):
    roots = candidate_roots(repo, env)
    hits = {}
    for reference in references:
        found = []
        for root in roots:
            if not root.is_dir():
                continue
            for name in reference.dirs:
                candidate = root / name
                if candidate.is_dir():
                    found.append(build_hit(reference, candidate, env))
                    break
        hits[reference.name] = found
    return roots, hits


def owner_of(url):
    parts = split_remote(url)
    if parts is None or "/" not in parts[1]:
        return None
    return parts[0].lower(), parts[1].split("/")[0].lower()


def unregistered_checkouts(repo, references, env=None):
    upstreams = [reference.upstream for reference in references if reference.upstream]
    owners = {owner_of(url) for url in upstreams} - {None}
    found = []
    for root in candidate_roots(repo, env):
        if not root.is_dir():
            continue
        for path in sorted(root.iterdir()):
            if path in found or not (path / ".git").exists():
                continue
            urls = git_remote_urls(path, env)
            if any(owner_of(url) in owners for url in urls) and not any(
                    remotes_match(url, upstream) for url in urls for upstream in upstreams):
                found.append(path)
    return found


def checkout_dirty(path, env=None):
    try:
        result = git_run(path, "status", "--porcelain", "--untracked-files=no", env=env,
                         timeout=STATUS_TIMEOUT)
    except (OSError, subprocess.TimeoutExpired):
        return None
    if result.returncode != 0:
        return None
    return bool(result.stdout.strip())


def checked_states(hit, checked, env=None):
    if not checked:
        return []
    commit = checked.get("commit")
    if not commit or not hit.commit:
        return ["checked commit unknown here"]
    if commit == hit.commit:
        return []
    try:
        exists = git_run(hit.path, "cat-file", "-e", f"{commit}^{{commit}}", env=env)
    except (OSError, subprocess.TimeoutExpired):
        return ["checked commit not checked"]
    if exists.returncode != 0:
        return ["checked commit unknown here"]
    try:
        ancestor = git_run(hit.path, "merge-base", "--is-ancestor", hit.commit, commit, env=env)
    except (OSError, subprocess.TimeoutExpired):
        return ["checked commit not checked"]
    if ancestor.returncode == 0:
        return ["older than the checked commit"]
    return ["newer than the checked commit"]


def resolve_reference(reference, hits, roots, env=None, check_dirty=False):
    selected = None
    duplicates = []
    states = []
    warnings = []
    if reference.kind == "git":
        matching = [hit for hit in hits if hit.is_git and hit.remote_match]
        if matching:
            selected = matching[0]
        elif hits:
            selected = hits[0]
    elif hits:
        selected = hits[0]
    duplicates = [hit for hit in hits if hit is not selected]
    if selected is None:
        if any(not root.is_dir() and looks_removable(root) for root in roots):
            states.append("drive not mounted")
        else:
            states.append("missing")
    else:
        if reference.kind == "git":
            if not selected.is_git:
                states.append("not a git checkout")
            else:
                if selected.remote_match is False:
                    states.append("foreign remote")
                    remotes = ", ".join(selected.remote_urls) or "(no remote)"
                    warnings.append(
                        f"{reference.name}: {selected.path} has remote {remotes}, "
                        f"expected {reference.upstream}")
                if check_dirty:
                    selected.dirty = checkout_dirty(selected.path, env)
                    if selected.dirty is None:
                        states.append("dirty not checked")
                    elif selected.dirty:
                        states.append("dirty")
                states.extend(checked_states(selected, reference.checked, env))
        if not states:
            states.append("ok")
    return Resolved(reference=reference, selected=selected, duplicates=duplicates,
                    states=states, warnings=warnings)


def short_commit(commit):
    return commit[:12] if commit else "-"


def format_date(timestamp):
    if timestamp is None:
        return "-"
    return datetime.fromtimestamp(timestamp, timezone.utc).strftime("%Y-%m-%d")


def days_old(timestamp, today):
    if timestamp is None:
        return None
    committed = datetime.fromtimestamp(timestamp, timezone.utc).date()
    return (today - committed).days


def hit_symbol(hit):
    if hit.commit:
        return short_commit(hit.commit)
    return hit.kind


def missing_reason(resolved, roots):
    reference = resolved.reference
    if "drive not mounted" in resolved.states:
        missing = [str(root) for root in roots if not root.is_dir() and looks_removable(root)]
        return (f"{reference.name}: drive not mounted; not found in "
                f"{', '.join(missing) or 'removable media'}")
    return f"{reference.name}: not found; looked in {', '.join(str(root) for root in roots)}"


def resolve_by_name(references, repo, name, env=None, check_dirty=False):
    reference = next((item for item in references if item.name == name), None)
    if reference is None:
        known = ", ".join(item.name for item in references)
        raise ReferencesError(f"unknown reference {name}; known: {known}")
    roots, hits = discover(repo, [reference], env)
    return roots, resolve_reference(reference, hits[name], roots, env, check_dirty=check_dirty)


def status_rows(repo, references, env=None, today=None):
    if today is None:
        today = datetime.now(timezone.utc).date()
    roots, hits = discover(repo, references, env)
    rows = []
    warnings = []
    for reference in references:
        resolved = resolve_reference(
            reference, hits[reference.name], roots, env, check_dirty=True)
        warnings.extend(resolved.warnings)
        hit = resolved.selected
        if hit is None:
            rows.append({
                "name": reference.name,
                "found": False,
                "path": None,
                "kind": reference.kind,
                "commit": None,
                "short_commit": None,
                "commit_date": None,
                "days_old": None,
                "state": ", ".join(resolved.states),
                "states": list(resolved.states),
                "checked": reference.checked,
                "duplicates": [
                    {"path": str(dup.path), "commit": dup.commit,
                     "short_commit": short_commit(dup.commit), "kind": dup.kind}
                    for dup in resolved.duplicates],
                "warnings": list(resolved.warnings),
            })
            continue
        rows.append({
            "name": reference.name,
            "found": True,
            "path": str(hit.path),
            "kind": hit.kind,
            "commit": hit.commit,
            "short_commit": short_commit(hit.commit) if hit.commit else None,
            "commit_date": format_date(hit.commit_timestamp),
            "days_old": days_old(hit.commit_timestamp, today),
            "state": ", ".join(resolved.states),
            "states": list(resolved.states),
            "checked": reference.checked,
            "duplicates": [
                {"path": str(dup.path), "commit": dup.commit,
                 "short_commit": short_commit(dup.commit), "kind": dup.kind}
                for dup in resolved.duplicates],
            "warnings": list(resolved.warnings),
        })
    return rows, warnings


def render_status(rows):
    headers = ("NAME", "PATH", "COMMIT", "DATE", "DAYS", "STATE")
    table = []
    for row in rows:
        table.append((
            row["name"],
            row["path"] or "-",
            row["short_commit"] or ("notes" if row["kind"] == "notes" else "-"),
            row["commit_date"] or "-",
            "-" if row["days_old"] is None else str(row["days_old"]),
            row["state"],
        ))
    widths = [
        max(len(headers[index]), *(len(entry[index]) for entry in table))
        for index in range(len(headers))
    ]
    lines = ["  ".join(headers[index].ljust(widths[index]) for index in range(len(headers))).rstrip()]
    for row, entry in zip(rows, table):
        lines.append(
            "  ".join(entry[index].ljust(widths[index]) for index in range(len(entry))).rstrip())
        for duplicate in row["duplicates"]:
            symbol = duplicate["short_commit"] if duplicate["kind"] == "git" \
                else duplicate["kind"]
            lines.append(f"  also: {duplicate['path']} @ {symbol}")
    return "\n".join(lines)


def print_warnings(resolved, stream):
    for warning in resolved.warnings:
        print(f"warning: {warning}", file=stream)
    reference = resolved.reference
    for duplicate in resolved.duplicates:
        print(f"warning: {reference.name} also at {duplicate.path} ({hit_symbol(duplicate)})",
              file=stream)


def cmd_status(repo, references_path, env=None, as_json=False, strict=False,
               out=sys.stdout, err=sys.stderr):
    references = load_references(references_path)
    rows, warnings = status_rows(repo, references, env)
    warnings.extend(
        f"{path} is not in tools/references.json; add an entry to track it"
        for path in unregistered_checkouts(repo, references, env))
    if as_json:
        print(json.dumps({"references": rows}, indent=2), file=out)
    else:
        print(render_status(rows), file=out)
    for warning in warnings:
        print(f"warning: {warning}", file=err)
    if strict and any(not row["found"] for row in rows):
        return 1
    return 0


def cmd_path(repo, references_path, name, env=None, out=sys.stdout, err=sys.stderr):
    references = load_references(references_path)
    roots, resolved = resolve_by_name(references, repo, name, env)
    print_warnings(resolved, err)
    if resolved.selected is None:
        print(missing_reason(resolved, roots), file=err)
        return 1
    print(str(resolved.selected.path), file=out)
    return 0


def grep_git(hit, name, pattern, subpath, env, out, err):
    args = ["grep", "-n", "--no-color", "-e", pattern, "--"]
    if subpath is not None:
        args.append(subpath)
    try:
        result = subprocess.run(
            ["git", "-C", str(hit.path), *args], capture_output=True, text=True,
            env=git_env(env), timeout=120)
    except subprocess.TimeoutExpired:
        print(f"{name}: git grep timed out", file=err)
        return 1
    if result.returncode not in (0, 1):
        print(f"{name}: {result.stderr.strip() or 'git grep failed'}", file=err)
        return 1
    lines = result.stdout.splitlines()
    if not lines:
        print(f"{name}: no match for {pattern}", file=err)
        return 1
    prefix = f"{name}@{short_commit(hit.commit) if hit.commit else 'unknown'}:"
    for line in lines[:MAX_GREP_LINES]:
        print(prefix + line, file=out)
    if len(lines) > MAX_GREP_LINES:
        print(f"... {len(lines) - MAX_GREP_LINES} more lines cut", file=out)
    return 0


def grep_notes(hit, name, pattern, subpath, out, err):
    root = hit.path.resolve()
    target = root
    if subpath is not None:
        candidate = Path(subpath)
        if candidate.is_absolute():
            print(f"{name}: subpath must be inside {hit.path}", file=err)
            return 1
        target = (root / candidate).resolve()
        if target != root and root not in target.parents:
            print(f"{name}: subpath escapes {hit.path}", file=err)
            return 1
        if not target.exists():
            print(f"{name}: no such path {subpath} in {hit.path}", file=err)
            return 1
    files = [target] if target.is_file() else sorted(
        path for path in target.rglob("*") if path.is_file())
    matches = []
    for path in files:
        try:
            data = path.read_bytes()
        except OSError:
            continue
        if b"\0" in data[:4096]:
            continue
        text = data.decode("utf-8", "replace")
        relative = path.relative_to(root).as_posix()
        for number, line in enumerate(text.splitlines(), 1):
            if pattern in line:
                matches.append(f"{name}@notes:{relative}:{number}:{line}")
    if not matches:
        print(f"{name}: no match for {pattern}", file=err)
        return 1
    for line in matches[:MAX_GREP_LINES]:
        print(line, file=out)
    if len(matches) > MAX_GREP_LINES:
        print(f"... {len(matches) - MAX_GREP_LINES} more lines cut", file=out)
    return 0


def cmd_grep(repo, references_path, name, pattern, subpath=None, env=None,
             out=sys.stdout, err=sys.stderr):
    references = load_references(references_path)
    roots, resolved = resolve_by_name(references, repo, name, env)
    print_warnings(resolved, err)
    if resolved.selected is None:
        print(missing_reason(resolved, roots), file=err)
        return 1
    hit = resolved.selected
    if resolved.reference.kind == "notes":
        return grep_notes(hit, name, pattern, subpath, out, err)
    if not hit.is_git:
        print(f"{name}: {hit.path} is not a git checkout", file=err)
        return 1
    return grep_git(hit, name, pattern, subpath, env, out, err)


def parse_target(target):
    if ":" in target:
        head, tail = target.rsplit(":", 1)
        if tail.isdigit():
            return head, int(tail)
    return target, None


def cite_url(upstream, commit, path, line):
    parts = split_remote(upstream)
    if parts is None:
        raise ReferencesError(f"cannot parse upstream URL {upstream}")
    host, repo_path = parts
    quoted = quote(path, safe="/")
    if host.lower() == "github.com":
        url = f"https://github.com/{repo_path}/blob/{commit}/{quoted}"
    elif "gitlab" in host.lower():
        url = f"https://{host}/{repo_path}/-/blob/{commit}/{quoted}"
    else:
        raise ReferencesError(f"no cite URL form for upstream host {host}")
    if line is not None:
        url += f"#L{line}"
    return url


def cmd_cite(repo, references_path, name, target, env=None, out=sys.stdout, err=sys.stderr):
    references = load_references(references_path)
    roots, resolved = resolve_by_name(references, repo, name, env)
    if resolved.selected is None:
        print(missing_reason(resolved, roots), file=err)
        return 1
    reference = resolved.reference
    if reference.kind != "git":
        print(f"{reference.name}: notes have no upstream commit link", file=err)
        return 1
    hit = resolved.selected
    if not hit.is_git or not hit.commit:
        print(f"{reference.name}: {hit.path} is not a git checkout with a commit", file=err)
        return 1
    if not reference.upstream:
        print(f"{reference.name}: no upstream URL is recorded", file=err)
        return 1
    path, line = parse_target(target)
    parts = path.split("/")
    if not path or path.startswith("/") or any(part in ("", ".", "..") for part in parts):
        print(f"{reference.name}: invalid path {target}", file=err)
        return 1
    if line is not None and line < 1:
        print(f"{reference.name}: line number must be positive", file=err)
        return 1
    try:
        kind = git_run(hit.path, "cat-file", "-t", f"{hit.commit}:{path}", env=env)
    except (OSError, subprocess.TimeoutExpired):
        print(f"{reference.name}: could not inspect {path} at {short_commit(hit.commit)}",
              file=err)
        return 1
    if kind.returncode != 0 or kind.stdout.strip() != "blob":
        print(f"{path} does not exist in {reference.name} at {short_commit(hit.commit)}",
              file=err)
        return 1
    if line is not None:
        blob = git_run(hit.path, "cat-file", "-p", f"{hit.commit}:{path}", env=env)
        count = len(blob.stdout.splitlines())
        if blob.returncode != 0 or line > count:
            print(f"line {line} does not exist in {path} in {reference.name} "
                  f"at {short_commit(hit.commit)} (file has {count} lines)", file=err)
            return 1
    try:
        url = cite_url(reference.upstream, hit.commit, path, line)
    except ReferencesError as exc:
        print(f"{reference.name}: {exc}", file=err)
        return 1
    print(url, file=out)
    return 0


def cmd_configure(repo, directories, env=None, out=sys.stdout, err=sys.stderr):
    check = git_run(repo, "rev-parse", "--git-dir", env=env)
    if check.returncode != 0:
        raise ReferencesError(f"{repo} is not a git repository")
    prepared = []
    for directory in directories:
        path = Path(directory).expanduser()
        if not path.is_absolute():
            path = Path.cwd() / path
        path = path.resolve()
        if not path.is_dir():
            raise ReferencesError(f"not a directory: {directory}")
        prepared.append(str(path))
    git_run(repo, "config", "--local", "--unset-all", CONFIG_KEY, env=env)
    for path in prepared:
        result = git_run(repo, "config", "--local", "--add", CONFIG_KEY, path, env=env)
        if result.returncode != 0:
            raise ReferencesError(
                f"could not store {path} in {repo}: {result.stderr.strip()}")
        print(f"stored {path}", file=out)
    return 0


def cmd_outdated(repo, references_path, env=None, out=sys.stdout, err=sys.stderr):
    references = load_references(references_path)
    roots, hits = discover(repo, references, env)
    failed = False
    for reference in references:
        if reference.kind != "git":
            print(f"{reference.name}: notes, no upstream", file=out)
            continue
        resolved = resolve_reference(reference, hits[reference.name], roots, env)
        if resolved.selected is None:
            print(missing_reason(resolved, roots), file=err)
            failed = True
            continue
        if not reference.upstream:
            print(f"{reference.name}: no upstream URL is recorded", file=err)
            failed = True
            continue
        hit = resolved.selected
        if not hit.is_git or not hit.commit:
            print(f"{reference.name}: {hit.path} is not a git checkout", file=err)
            failed = True
            continue
        try:
            result = subprocess.run(
                ["git", "-C", str(hit.path), "ls-remote", reference.upstream, "HEAD"],
                capture_output=True, text=True, env=git_env(env), timeout=30)
        except (OSError, subprocess.TimeoutExpired) as exc:
            print(f"{reference.name}: ls-remote failed: {exc}", file=err)
            failed = True
            continue
        if result.returncode != 0:
            print(f"{reference.name}: ls-remote failed: {result.stderr.strip()}", file=err)
            failed = True
            continue
        remote_commit = None
        for line in result.stdout.splitlines():
            parts = line.split()
            if len(parts) >= 2 and parts[1] == "HEAD":
                remote_commit = parts[0]
                break
        if not remote_commit:
            print(f"{reference.name}: upstream HEAD not found", file=err)
            failed = True
            continue
        if remote_commit == hit.commit:
            print(f"{reference.name}: up to date at {short_commit(hit.commit)}", file=out)
        else:
            print(f"{reference.name}: local {short_commit(hit.commit)}, "
                  f"upstream {short_commit(remote_commit)}", file=out)
    return 1 if failed else 0


def cmd_update(repo, references_path, name, env=None, out=sys.stdout, err=sys.stderr):
    references = load_references(references_path)
    roots, resolved = resolve_by_name(references, repo, name, env)
    if resolved.selected is None:
        print(missing_reason(resolved, roots), file=err)
        return 1
    reference = resolved.reference
    if reference.kind != "git":
        print(f"refusing to update {name}: notes are not a git checkout", file=err)
        return 1
    hit = resolved.selected
    if not hit.is_git:
        print(f"refusing to update {name}: {hit.path} is not a git checkout", file=err)
        return 1
    try:
        status = git_run(hit.path, "status", "--porcelain", "--untracked-files=normal",
                         env=env, timeout=10)
    except (OSError, subprocess.TimeoutExpired):
        print(f"refusing to update {name}: checkout status timed out or failed", file=err)
        return 1
    if status.returncode != 0:
        print(f"refusing to update {name}: git status failed: {status.stderr.strip()}", file=err)
        return 1
    if status.stdout.strip():
        print(f"refusing to update {name}: checkout is not clean", file=err)
        return 1
    try:
        branch_result = git_run(hit.path, "symbolic-ref", "--quiet", "--short", "HEAD", env=env)
        head_result = git_run(
            hit.path, "symbolic-ref", "--quiet", "--short", "refs/remotes/origin/HEAD", env=env)
    except (OSError, subprocess.TimeoutExpired):
        print(f"refusing to update {name}: could not read branches", file=err)
        return 1
    branch = branch_result.stdout.strip()
    if branch_result.returncode != 0 or not branch:
        print(f"refusing to update {name}: detached HEAD is not a default branch", file=err)
        return 1
    origin_head = head_result.stdout.strip()
    if head_result.returncode != 0 or not origin_head or "/" not in origin_head:
        print(f"refusing to update {name}: default branch is unknown (origin/HEAD is not set)",
              file=err)
        return 1
    default_branch = origin_head.split("/", 1)[1]
    if branch != default_branch:
        print(f"refusing to update {name}: on branch {branch}, not the default branch "
              f"{default_branch}", file=err)
        return 1
    try:
        result = subprocess.run(
            ["git", "-C", str(hit.path), "pull", "--ff-only"], capture_output=True, text=True,
            env=git_env(env), timeout=120)
    except (OSError, subprocess.TimeoutExpired):
        print(f"update of {name} timed out or could not start", file=err)
        return 1
    if result.stdout.strip():
        print(result.stdout.rstrip(), file=out)
    if result.returncode != 0:
        print(f"update of {name} failed: {result.stderr.strip() or result.stdout.strip()}",
              file=err)
        return 1
    if result.stderr.strip():
        print(result.stderr.rstrip(), file=err)
    updated = git_commit(hit.path, env)
    print(f"{name}: updated at {short_commit(updated)}", file=out)
    return 0


def write_references(path, references):
    data = [reference_as_dict(reference) for reference in references]
    handle = tempfile.NamedTemporaryFile(
        "w", encoding="utf-8", dir=str(path.parent), delete=False, suffix=".tmp")
    try:
        with handle:
            json.dump(data, handle, indent=2, ensure_ascii=False)
            handle.write("\n")
        os.replace(handle.name, path)
    except BaseException:
        try:
            os.unlink(handle.name)
        except OSError:
            pass
        raise


def cmd_mark_checked(repo, references_path, name, env=None, today=None,
                     out=sys.stdout, err=sys.stderr):
    references = load_references(references_path)
    roots, resolved = resolve_by_name(references, repo, name, env)
    if resolved.selected is None:
        print(missing_reason(resolved, roots), file=err)
        return 1
    reference = resolved.reference
    if reference.kind != "git":
        print(f"{name}: notes have no commit to mark", file=err)
        return 1
    hit = resolved.selected
    if not hit.is_git or not hit.commit:
        print(f"{name}: {hit.path} is not a git checkout with a commit", file=err)
        return 1
    if today is None:
        today = datetime.now(timezone.utc).date()
    reference.checked = {"commit": hit.commit, "date": today.isoformat()}
    write_references(references_path, references)
    print(f"{name}: checked at {short_commit(hit.commit)} on {today.isoformat()}", file=out)
    return 0


def build_parser():
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    status = commands.add_parser("status", help="list reference locations and states")
    status.add_argument("--json", action="store_true")
    status.add_argument("--strict", action="store_true")
    path = commands.add_parser("path", help="print the directory of one reference")
    path.add_argument("name")
    grep = commands.add_parser("grep", help="search one reference with its commit prefix")
    grep.add_argument("name")
    grep.add_argument("pattern")
    grep.add_argument("subpath", nargs="?")
    cite = commands.add_parser("cite", help="print a permanent upstream URL")
    cite.add_argument("name")
    cite.add_argument("target")
    configure = commands.add_parser("configure", help="store reference directories locally")
    configure.add_argument("dirs", nargs="+")
    commands.add_parser("outdated", help="check upstream HEAD with git ls-remote")
    update = commands.add_parser("update", help="fast-forward one clean default-branch checkout")
    update.add_argument("name")
    mark = commands.add_parser("mark-checked", help="record the current commit in references.json")
    mark.add_argument("name")
    return parser


def main(argv=None):
    parser = build_parser()
    args = parser.parse_args(argv)
    try:
        if args.command == "status":
            return cmd_status(ROOT, REFERENCES_PATH, as_json=args.json, strict=args.strict)
        if args.command == "path":
            return cmd_path(ROOT, REFERENCES_PATH, args.name)
        if args.command == "grep":
            return cmd_grep(ROOT, REFERENCES_PATH, args.name, args.pattern, args.subpath)
        if args.command == "cite":
            return cmd_cite(ROOT, REFERENCES_PATH, args.name, args.target)
        if args.command == "configure":
            return cmd_configure(ROOT, args.dirs)
        if args.command == "outdated":
            return cmd_outdated(ROOT, REFERENCES_PATH)
        if args.command == "update":
            return cmd_update(ROOT, REFERENCES_PATH, args.name)
        if args.command == "mark-checked":
            return cmd_mark_checked(ROOT, REFERENCES_PATH, args.name)
    except ReferencesError as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 1
    return 2


if __name__ == "__main__":
    sys.exit(main())
