#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

import importlib.util
import io
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

SCRIPT = Path(__file__).resolve().parent / "references.py"
SPEC = importlib.util.spec_from_file_location("references_tool", SCRIPT)
MODULE = importlib.util.module_from_spec(SPEC)
sys.modules[SPEC.name] = MODULE
SPEC.loader.exec_module(MODULE)


def ref_entry(name="mesa", dirs=None, upstream="https://gitlab.freedesktop.org/mesa/mesa",
              kind="git", checked=None, key_paths=None):
    return {
        "name": name,
        "dirs": dirs or [name],
        "upstream": None if kind == "notes" else upstream,
        "kind": kind,
        "answers": "answers",
        "key_paths": key_paths or {"file.txt": "description"},
        "spdx": "not checked",
        "copy": "reference only",
        "checked": checked,
    }


class ReferenceTestCase(unittest.TestCase):
    def setUp(self):
        directory = tempfile.TemporaryDirectory()
        self.addCleanup(directory.cleanup)
        self.base = Path(directory.name).resolve()
        self.home = self.base / "home"
        self.home.mkdir()
        self.env = self.make_env()

    def make_env(self, **extra):
        env = {key: value for key, value in os.environ.items()
               if not key.startswith(("EGLANTINE_", "GIT_"))}
        env.update({
            "HOME": str(self.home),
            "GIT_CONFIG_NOSYSTEM": "1",
            "GIT_CONFIG_GLOBAL": str(self.base / "global.gitconfig"),
            "GIT_AUTHOR_NAME": "Test",
            "GIT_AUTHOR_EMAIL": "test@example.invalid",
            "GIT_COMMITTER_NAME": "Test",
            "GIT_COMMITTER_EMAIL": "test@example.invalid",
            "TZ": "UTC",
        })
        env.update(extra)
        return env

    def git(self, *args, cwd=None, env=None):
        result = subprocess.run(
            ["git", *args], cwd=str(cwd or self.base), env=env or self.env,
            capture_output=True, text=True, check=False)
        if result.returncode != 0:
            self.fail(f"git {' '.join(args)} failed: {result.stderr}")
        return result.stdout.strip()

    def make_repo(self, path, files=None, upstream=None, message="initial"):
        path.mkdir(parents=True)
        self.git("-c", "init.defaultBranch=main", "init", "-q", cwd=path)
        contents = {"file.txt": "line one\nline two\n"} if files is None else files
        for name, text in contents.items():
            target = path / name
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_text(text, encoding="utf-8")
        self.git("add", "-A", cwd=path)
        self.git("commit", "-q", "-m", message, cwd=path)
        if upstream:
            self.git("remote", "add", "origin", upstream, cwd=path)
        return self.git("rev-parse", "HEAD", cwd=path)

    def write_refs(self, path, entries):
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(json.dumps(entries, indent=2) + "\n", encoding="utf-8")
        return path

    def project(self):
        project = self.base / "project"
        refs_path = project / "tools" / "references.json"
        refs_path.parent.mkdir(parents=True, exist_ok=True)
        return project, refs_path

    def invoke(self, function, *args, **kwargs):
        out = io.StringIO()
        err = io.StringIO()
        code = function(*args, out=out, err=err, **kwargs)
        return code, out.getvalue(), err.getvalue()

    def cli_project(self, entries=None, git_repo=False):
        project = self.base / "cli"
        tools = project / "tools"
        tools.mkdir(parents=True)
        script = tools / "references.py"
        shutil.copy(SCRIPT, script)
        refs_path = tools / "references.json"
        if entries is not None:
            self.write_refs(refs_path, entries)
        if git_repo:
            self.git("-c", "init.defaultBranch=main", "init", "-q", cwd=project)
        return project, script, refs_path

    def run_cli(self, script, *args, env=None, cwd=None):
        return subprocess.run(
            [sys.executable, "-I", str(script), *args], cwd=str(cwd or script.parent.parent),
            env=env or self.env, capture_output=True, text=True, check=False)


class RemoteTest(unittest.TestCase):
    def test_ssh_and_https_match(self):
        self.assertTrue(MODULE.remotes_match(
            "git@github.com:scarletnx/xspe.git", "https://github.com/scarletnx/xspe"))
        self.assertTrue(MODULE.remotes_match(
            "https://github.com/ScarletNX/xspe/", "git@github.com:scarletnx/XSPE.git"))
        self.assertTrue(MODULE.remotes_match(
            "ssh://git@gitlab.freedesktop.org/mesa/mesa.git",
            "https://gitlab.freedesktop.org/mesa/mesa"))
        self.assertTrue(MODULE.remotes_match(
            "https://gitlab.freedesktop.org/mesa/mesa.git",
            "https://gitlab.freedesktop.org/mesa/mesa/"))
        self.assertFalse(MODULE.remotes_match(
            "https://github.com/other/mesa", "https://gitlab.freedesktop.org/mesa/mesa"))
        self.assertFalse(MODULE.remotes_match(
            "git@github.com:other/mesa.git", "https://github.com/scarletnx/mesa"))

    def test_split_remote_parts(self):
        self.assertEqual(MODULE.split_remote("git@github.com:scarletnx/ucas.git"),
                         ("github.com", "scarletnx/ucas"))
        self.assertEqual(MODULE.split_remote("ssh://git@gitlab.freedesktop.org:2222/mesa/mesa.git"),
                         ("gitlab.freedesktop.org", "mesa/mesa"))
        self.assertEqual(MODULE.split_remote("https://user@example.com:443/group/sub/repo.git/"),
                         ("example.com", "group/sub/repo"))


class MissingAndDriveTest(ReferenceTestCase):
    def test_missing_reference_and_strict(self):
        project, refs_path = self.project()
        self.write_refs(refs_path, [ref_entry()])
        empty = self.base / "empty"
        empty.mkdir()
        env = self.make_env(EGLANTINE_REFERENCE_DIRS=str(empty))
        code, out, _ = self.invoke(
            MODULE.cmd_status, project, refs_path, env=env, strict=True)
        self.assertEqual(code, 1)
        self.assertIn("missing", out)
        code, out, _ = self.invoke(MODULE.cmd_status, project, refs_path, env=env)
        self.assertEqual(code, 0)
        code, out, err = self.invoke(MODULE.cmd_path, project, refs_path, "mesa", env=env)
        self.assertEqual(code, 1)
        self.assertEqual(out, "")
        self.assertEqual(len(err.strip().splitlines()), 1)
        self.assertIn("not found", err)

    def test_missing_drive_state(self):
        project, refs_path = self.project()
        self.write_refs(refs_path, [ref_entry()])
        drive_root = "/run/media/eglantine-test-missing/drive"
        self.assertFalse(Path(drive_root).exists())
        env = self.make_env(EGLANTINE_REFERENCE_DIRS=drive_root)
        code, out, _ = self.invoke(
            MODULE.cmd_status, project, refs_path, env=env, strict=True)
        self.assertEqual(code, 1)
        self.assertIn("drive not mounted", out)
        code, out, err = self.invoke(MODULE.cmd_path, project, refs_path, "mesa", env=env)
        self.assertEqual(code, 1)
        self.assertIn("drive not mounted", err)
        code, out, err = self.invoke(
            MODULE.cmd_status, project, refs_path, env=env, as_json=True)
        payload = json.loads(out)
        self.assertEqual(payload["references"][0]["state"], "drive not mounted")


class LocationTest(ReferenceTestCase):
    def test_spaces_in_path_and_old_env_name(self):
        roots = self.base / "roots with spaces"
        repo = roots / "mesa"
        commit = self.make_repo(
            repo, upstream="git@gitlab.freedesktop.org:mesa/mesa.git",
            files={"file.txt": "spaced needle\n"})
        project, refs_path = self.project()
        self.write_refs(refs_path, [ref_entry()])
        env = self.make_env(EGLANTINE_REFERENCE_DIRS=str(roots))
        code, out, _ = self.invoke(MODULE.cmd_status, project, refs_path, env=env)
        self.assertEqual(code, 0)
        self.assertIn(str(repo), out)
        self.assertIn(commit[:12], out)
        code, out, _ = self.invoke(MODULE.cmd_path, project, refs_path, "mesa", env=env)
        self.assertEqual(code, 0)
        self.assertEqual(out.strip(), str(repo))
        code, out, _ = self.invoke(
            MODULE.cmd_grep, project, refs_path, "mesa", "needle", env=env)
        self.assertEqual(code, 0)
        self.assertIn(f"mesa@{commit[:12]}:file.txt:1:spaced needle", out)
        old_env = self.make_env(EGLANTINE_DRIVER_REFERENCE_DIR=str(roots))
        code, out, _ = self.invoke(MODULE.cmd_path, project, refs_path, "mesa", env=old_env)
        self.assertEqual(code, 0)
        self.assertEqual(out.strip(), str(repo))

    def test_candidate_root_order_and_env_precedence(self):
        first = self.base / "first"
        second = self.base / "second"
        first.mkdir()
        second.mkdir()
        project = self.base / "proj"
        project.mkdir()
        self.git("-c", "init.defaultBranch=main", "init", "-q", cwd=project)
        self.git("config", "--local", "--add", MODULE.CONFIG_KEY, str(second), cwd=project)
        env = self.make_env(EGLANTINE_DRIVER_REFERENCE_DIR=str(first / "old"),
                            EGLANTINE_REFERENCE_DIRS=str(first))
        roots = MODULE.candidate_roots(project, env)
        self.assertEqual(roots[0], first)
        self.assertEqual(roots[1], first / "old")
        self.assertEqual(roots[2], second)
        self.assertEqual(roots[3], self.base / "driver-reference")
        self.assertEqual(roots[4], self.base)

    def test_two_copies_first_wins_and_names_other(self):
        root_one = self.base / "one"
        root_two = self.base / "two"
        first_commit = self.make_repo(
            root_one / "mesa", upstream="https://gitlab.freedesktop.org/mesa/mesa",
            files={"file.txt": "first copy\n"})
        second_commit = self.make_repo(
            root_two / "mesa", upstream="https://gitlab.freedesktop.org/mesa/mesa",
            files={"file.txt": "second copy\n"})
        project, refs_path = self.project()
        self.write_refs(refs_path, [ref_entry()])
        env = self.make_env(
            EGLANTINE_REFERENCE_DIRS=os.pathsep.join([str(root_one), str(root_two)]))
        code, out, err = self.invoke(MODULE.cmd_path, project, refs_path, "mesa", env=env)
        self.assertEqual(code, 0)
        self.assertEqual(out.strip(), str(root_one / "mesa"))
        self.assertIn(str(root_two / "mesa"), err)
        self.assertIn(second_commit[:12], err)
        code, out, _ = self.invoke(
            MODULE.cmd_status, project, refs_path, env=env, as_json=True)
        row = json.loads(out)["references"][0]
        self.assertEqual(row["path"], str(root_one / "mesa"))
        self.assertEqual(row["short_commit"], first_commit[:12])
        self.assertEqual(len(row["duplicates"]), 1)
        self.assertEqual(row["duplicates"][0]["path"], str(root_two / "mesa"))
        self.assertEqual(row["duplicates"][0]["short_commit"], second_commit[:12])

    def test_matching_remote_preferred_over_foreign_copy(self):
        foreign_commit = self.make_repo(
            self.base / "one" / "mesa", upstream="https://github.com/other/mesa",
            files={"file.txt": "foreign\n"})
        matching_commit = self.make_repo(
            self.base / "two" / "mesa",
            upstream="https://gitlab.freedesktop.org/mesa/mesa",
            files={"file.txt": "matching\n"})
        project, refs_path = self.project()
        self.write_refs(refs_path, [ref_entry()])
        env = self.make_env(EGLANTINE_REFERENCE_DIRS=os.pathsep.join([
            str(self.base / "one"), str(self.base / "two")]))
        code, out, err = self.invoke(MODULE.cmd_path, project, refs_path, "mesa", env=env)
        self.assertEqual(code, 0)
        self.assertEqual(out.strip(), str(self.base / "two" / "mesa"))
        self.assertIn(str(self.base / "one" / "mesa"), err)
        self.assertIn(foreign_commit[:12], err)
        code, out, _ = self.invoke(
            MODULE.cmd_status, project, refs_path, env=env, as_json=True)
        row = json.loads(out)["references"][0]
        self.assertEqual(row["short_commit"], matching_commit[:12])
        self.assertNotIn("foreign remote", row["state"])

    def test_foreign_remote_warns(self):
        repo = self.base / "refs" / "mesa"
        self.make_repo(repo, upstream="https://github.com/other/mesa")
        project, refs_path = self.project()
        self.write_refs(refs_path, [ref_entry()])
        env = self.make_env(EGLANTINE_REFERENCE_DIRS=str(self.base / "refs"))
        code, out, _ = self.invoke(MODULE.cmd_status, project, refs_path, env=env)
        self.assertEqual(code, 0)
        self.assertIn("foreign remote", out)
        code, out, err = self.invoke(MODULE.cmd_path, project, refs_path, "mesa", env=env)
        self.assertEqual(code, 0)
        self.assertEqual(out.strip(), str(repo))
        self.assertIn("warning:", err)
        self.assertIn("expected https://gitlab.freedesktop.org/mesa/mesa", err)
        code, out, _ = self.invoke(
            MODULE.cmd_status, project, refs_path, env=env, as_json=True)
        row = json.loads(out)["references"][0]
        self.assertEqual(row["state"], "foreign remote")
        self.assertEqual(len(row["warnings"]), 1)

    def test_dirty_status_and_timeout(self):
        root = self.base / "refs"
        repo = root / "mesa"
        self.make_repo(repo, upstream="https://gitlab.freedesktop.org/mesa/mesa")
        project, refs_path = self.project()
        self.write_refs(refs_path, [ref_entry()])
        env = self.make_env(EGLANTINE_REFERENCE_DIRS=str(root))
        code, out, _ = self.invoke(MODULE.cmd_status, project, refs_path, env=env)
        self.assertEqual(code, 0)
        self.assertIn("ok", out)
        (repo / "untracked.txt").write_text("ignored by untracked-files=no\n", encoding="utf-8")
        code, out, _ = self.invoke(MODULE.cmd_status, project, refs_path, env=env)
        self.assertNotIn("dirty", out)
        (repo / "file.txt").write_text("changed\n", encoding="utf-8")
        code, out, _ = self.invoke(MODULE.cmd_status, project, refs_path, env=env)
        self.assertIn("dirty", out)
        with mock.patch.object(MODULE, "checkout_dirty", return_value=None):
            code, out, _ = self.invoke(MODULE.cmd_status, project, refs_path, env=env)
        self.assertIn("dirty not checked", out)

    def test_checked_commit_states(self):
        repo = self.base / "refs" / "mesa"
        commit_a = self.make_repo(
            repo, upstream="https://gitlab.freedesktop.org/mesa/mesa",
            files={"file.txt": "a\n"})
        (repo / "file.txt").write_text("b\n", encoding="utf-8")
        self.git("commit", "-q", "-am", "second", cwd=repo)
        commit_b = self.git("rev-parse", "HEAD", cwd=repo)
        self.git("checkout", "-q", "-b", "old", commit_a, cwd=repo)
        project, refs_path = self.project()
        env = self.make_env(EGLANTINE_REFERENCE_DIRS=str(self.base / "refs"))
        self.write_refs(refs_path, [ref_entry(checked={"commit": commit_b, "date": "2026-01-01"})])
        code, out, _ = self.invoke(
            MODULE.cmd_status, project, refs_path, env=env, as_json=True)
        row = json.loads(out)["references"][0]
        self.assertIn("older than the checked commit", row["state"])
        self.write_refs(refs_path, [ref_entry(checked={"commit": commit_a, "date": "2026-01-01"})])
        code, out, _ = self.invoke(
            MODULE.cmd_status, project, refs_path, env=env, as_json=True)
        row = json.loads(out)["references"][0]
        self.assertEqual(row["state"], "ok")
        self.assertIsInstance(row["days_old"], int)
        unknown = "0" * 40
        self.write_refs(refs_path, [ref_entry(checked={"commit": unknown, "date": "2026-01-01"})])
        code, out, _ = self.invoke(
            MODULE.cmd_status, project, refs_path, env=env, as_json=True)
        row = json.loads(out)["references"][0]
        self.assertIn("checked commit unknown here", row["state"])

    def test_moved_past_checked_commit_is_reported(self):
        root = self.base / "refs"
        first = self.make_repo(root / "mesa", upstream="https://gitlab.freedesktop.org/mesa/mesa")
        self.git("commit", "-q", "--allow-empty", "-m", "later", cwd=root / "mesa")
        project, refs_path = self.project()
        self.write_refs(refs_path, [
            ref_entry(checked={"commit": first, "date": "2026-01-01"})])
        env = self.make_env(EGLANTINE_REFERENCE_DIRS=str(root))
        rows, _ = MODULE.status_rows(project, MODULE.load_references(refs_path), env)
        self.assertEqual(rows[0]["state"], "newer than the checked commit")

    def test_unregistered_checkout_of_a_known_owner_is_named(self):
        root = self.base / "refs"
        self.make_repo(root / "xspe", upstream="git@github.com:scarletnx/xspe.git")
        self.make_repo(root / "manual", upstream="https://github.com/scarletnx/manual")
        self.make_repo(root / "other", upstream="https://github.com/someone/other")
        project, refs_path = self.project()
        self.write_refs(refs_path, [
            ref_entry("xspe", upstream="https://github.com/scarletnx/xspe")])
        env = self.make_env(EGLANTINE_REFERENCE_DIRS=str(root))
        code, _, err = self.invoke(MODULE.cmd_status, project, refs_path, env=env)
        self.assertEqual(code, 0)
        self.assertIn("manual", err)
        self.assertIn("not in tools/references.json", err)
        self.assertNotIn("other", err)
        self.assertNotIn("xspe", err)

    def test_grep_says_when_nothing_matches(self):
        root = self.base / "refs"
        self.make_repo(root / "mesa", upstream="https://gitlab.freedesktop.org/mesa/mesa")
        (root / "notes").mkdir()
        (root / "notes" / "a.md").write_text("text\n", encoding="utf-8")
        project, refs_path = self.project()
        self.write_refs(refs_path, [ref_entry(), ref_entry("notes", kind="notes")])
        env = self.make_env(EGLANTINE_REFERENCE_DIRS=str(root))
        for name in ("mesa", "notes"):
            code, out, err = self.invoke(
                MODULE.cmd_grep, project, refs_path, name, "absent-word", env=env)
            self.assertEqual((code, out), (1, ""))
            self.assertIn("no match", err)

    def test_notes_reference(self):
        notes = self.base / "refs" / "nx2-cleanup"
        (notes / "appendix").mkdir(parents=True)
        (notes / "README.md").write_text("# notes\n", encoding="utf-8")
        (notes / "appendix").joinpath("A.md").write_text("appendix text\n", encoding="utf-8")
        project, refs_path = self.project()
        self.write_refs(refs_path, [ref_entry(
            name="nx2-cleanup", kind="notes", upstream=None,
            key_paths={"README.md": "index"})])
        env = self.make_env(EGLANTINE_REFERENCE_DIRS=str(self.base / "refs"))
        code, out, _ = self.invoke(
            MODULE.cmd_status, project, refs_path, env=env, as_json=True)
        row = json.loads(out)["references"][0]
        self.assertEqual(row["state"], "ok")
        self.assertIsNone(row["commit"])
        code, out, _ = self.invoke(MODULE.cmd_path, project, refs_path, "nx2-cleanup", env=env)
        self.assertEqual(code, 0)
        self.assertEqual(out.strip(), str(notes))
        code, out, err = self.invoke(
            MODULE.cmd_cite, project, refs_path, "nx2-cleanup", "README.md", env=env)
        self.assertEqual(code, 1)
        self.assertIn("notes", err)
        code, out, _ = self.invoke(
            MODULE.cmd_grep, project, refs_path, "nx2-cleanup", "appendix", env=env)
        self.assertEqual(code, 0)
        self.assertIn("nx2-cleanup@notes:appendix/A.md:1:appendix text", out)


class CiteTest(ReferenceTestCase):
    def test_github_link_and_validation(self):
        repo = self.base / "refs" / "xspe"
        commit = self.make_repo(
            repo, upstream="git@github.com:scarletnx/xspe.git",
            files={"src/hook.lisp": "one\ntwo\nthree\n"})
        project, refs_path = self.project()
        self.write_refs(refs_path, [ref_entry(
            name="xspe", upstream="https://github.com/scarletnx/xspe")])
        env = self.make_env(EGLANTINE_REFERENCE_DIRS=str(self.base / "refs"))
        code, out, _ = self.invoke(
            MODULE.cmd_cite, project, refs_path, "xspe", "src/hook.lisp:2", env=env)
        self.assertEqual(code, 0)
        self.assertEqual(
            out.strip(),
            f"https://github.com/scarletnx/xspe/blob/{commit}/src/hook.lisp#L2")
        code, out, _ = self.invoke(
            MODULE.cmd_cite, project, refs_path, "xspe", "src/hook.lisp", env=env)
        self.assertEqual(code, 0)
        self.assertEqual(
            out.strip(), f"https://github.com/scarletnx/xspe/blob/{commit}/src/hook.lisp")
        code, out, err = self.invoke(
            MODULE.cmd_cite, project, refs_path, "xspe", "src/missing.lisp", env=env)
        self.assertEqual(code, 1)
        self.assertIn("does not exist", err)
        code, out, err = self.invoke(
            MODULE.cmd_cite, project, refs_path, "xspe", "src/hook.lisp:9", env=env)
        self.assertEqual(code, 1)
        self.assertIn("line 9 does not exist", err)
        code, out, err = self.invoke(
            MODULE.cmd_cite, project, refs_path, "xspe", "../escape:1", env=env)
        self.assertEqual(code, 1)
        self.assertIn("invalid path", err)

    def test_gitlab_link(self):
        repo = self.base / "refs" / "mesa"
        commit = self.make_repo(
            repo, upstream="git@gitlab.freedesktop.org:mesa/mesa.git",
            files={"src/amd/vulkan/radv_shader.c": "a\nb\nc\nd\n"})
        project, refs_path = self.project()
        self.write_refs(refs_path, [ref_entry(name="mesa")])
        env = self.make_env(EGLANTINE_REFERENCE_DIRS=str(self.base / "refs"))
        code, out, _ = self.invoke(
            MODULE.cmd_cite, project, refs_path, "mesa",
            "src/amd/vulkan/radv_shader.c:4", env=env)
        self.assertEqual(code, 0)
        self.assertEqual(
            out.strip(),
            "https://gitlab.freedesktop.org/mesa/mesa/-/blob/"
            f"{commit}/src/amd/vulkan/radv_shader.c#L4")


class GrepTest(ReferenceTestCase):
    def test_git_grep_limit_and_prefix(self):
        body = "".join(f"needle {index}\n" for index in range(250))
        repo = self.base / "refs" / "mesa"
        commit = self.make_repo(
            repo, upstream="https://gitlab.freedesktop.org/mesa/mesa",
            files={"many.txt": body})
        project, refs_path = self.project()
        self.write_refs(refs_path, [ref_entry()])
        env = self.make_env(EGLANTINE_REFERENCE_DIRS=str(self.base / "refs"))
        code, out, _ = self.invoke(
            MODULE.cmd_grep, project, refs_path, "mesa", "needle", env=env)
        self.assertEqual(code, 0)
        lines = out.splitlines()
        self.assertEqual(lines[-1], "... 50 more lines cut")
        self.assertEqual(len(lines), 201)
        self.assertTrue(all(line.startswith(f"mesa@{commit[:12]}:many.txt:") for line in lines[:200]))
        code, out, _ = self.invoke(
            MODULE.cmd_grep, project, refs_path, "mesa", "needle", "missing-dir", env=env)
        self.assertEqual(code, 1)
        self.assertEqual(out, "")

    def test_git_grep_handles_dash_pattern_and_subpath(self):
        repo = self.base / "refs" / "mesa"
        self.make_repo(
            repo, upstream="https://gitlab.freedesktop.org/mesa/mesa",
            files={"-weird/notes.txt": "-needle here\nplain\n"})
        project, refs_path = self.project()
        self.write_refs(refs_path, [ref_entry()])
        env = self.make_env(EGLANTINE_REFERENCE_DIRS=str(self.base / "refs"))
        code, out, _ = self.invoke(
            MODULE.cmd_grep, project, refs_path, "mesa", "-needle", "-weird", env=env)
        self.assertEqual(code, 0)
        self.assertIn("-weird/notes.txt:1:-needle here", out)
        code, _, err = self.invoke(
            MODULE.cmd_grep, project, refs_path, "mesa", "-e", env=env)
        self.assertEqual(code, 1)
        self.assertIn("no match for -e", err)

    def test_notes_grep_recursive_limit_and_safety(self):
        notes = self.base / "refs" / "nx2-cleanup"
        notes.mkdir(parents=True)
        (notes / "README.md").write_text(
            "".join(f"match {index}\n" for index in range(210)), encoding="utf-8")
        (notes / "binary.bin").write_bytes(b"match\x00binary\n")
        project, refs_path = self.project()
        self.write_refs(refs_path, [ref_entry(
            name="nx2-cleanup", kind="notes", upstream=None)])
        env = self.make_env(EGLANTINE_REFERENCE_DIRS=str(self.base / "refs"))
        code, out, _ = self.invoke(
            MODULE.cmd_grep, project, refs_path, "nx2-cleanup", "match", env=env)
        self.assertEqual(code, 0)
        lines = out.splitlines()
        self.assertEqual(lines[-1], "... 10 more lines cut")
        self.assertEqual(len(lines), 201)
        self.assertTrue(lines[0].startswith("nx2-cleanup@notes:README.md:1:match 0"))
        code, out, err = self.invoke(
            MODULE.cmd_grep, project, refs_path, "nx2-cleanup", "match", "../outside", env=env)
        self.assertEqual(code, 1)
        self.assertIn("escapes", err)
        code, out, err = self.invoke(
            MODULE.cmd_grep, project, refs_path, "nx2-cleanup", "match", "-bin", env=env)
        self.assertEqual(code, 1)


class ConfigureTest(ReferenceTestCase):
    def test_configure_local_multi_valued_and_spaces(self):
        project = self.base / "proj"
        project.mkdir()
        self.git("-c", "init.defaultBranch=main", "init", "-q", cwd=project)
        one = self.base / "ref dir one"
        two = self.base / "ref dir two"
        one.mkdir()
        two.mkdir()
        out = io.StringIO()
        code = MODULE.cmd_configure(project, [str(one), str(two)], env=self.env, out=out)
        self.assertEqual(code, 0)
        stored = self.git("config", "--local", "--get-all", MODULE.CONFIG_KEY, cwd=project)
        self.assertEqual(stored.splitlines(), [str(one.resolve()), str(two.resolve())])
        self.assertEqual(MODULE.config_roots(project, self.env),
                         [str(one.resolve()), str(two.resolve())])
        MODULE.cmd_configure(project, [str(two)], env=self.env, out=io.StringIO())
        self.assertEqual(MODULE.config_roots(project, self.env), [str(two.resolve())])
        with self.assertRaises(MODULE.ReferencesError):
            MODULE.cmd_configure(project, [str(self.base / "missing")], env=self.env,
                                 out=io.StringIO())
        plain = self.base / "not-a-repo"
        plain.mkdir()
        with self.assertRaises(MODULE.ReferencesError):
            MODULE.cmd_configure(plain, [str(one)], env=self.env, out=io.StringIO())

    def test_configure_cli_in_temporary_repo(self):
        project, script, _ = self.cli_project(git_repo=True)
        one = self.base / "ref one"
        two = self.base / "ref two"
        one.mkdir()
        two.mkdir()
        result = self.run_cli(script, "configure", str(one), str(two), env=self.env)
        self.assertEqual(result.returncode, 0, result.stderr)
        stored = self.git("config", "--local", "--get-all", MODULE.CONFIG_KEY, cwd=project)
        self.assertEqual(stored.splitlines(), [str(one.resolve()), str(two.resolve())])
        result = self.run_cli(script, "configure", str(one), env=self.env)
        self.assertEqual(result.returncode, 0, result.stderr)
        stored = self.git("config", "--local", "--get-all", MODULE.CONFIG_KEY, cwd=project)
        self.assertEqual(stored.splitlines(), [str(one.resolve())])


class UpdateAndOutdatedTest(ReferenceTestCase):
    def upstream_fixture(self):
        bare = self.base / "upstream.git"
        self.git("-c", "init.defaultBranch=main", "init", "-q", "--bare", str(bare),
                 cwd=self.base)
        seed = self.base / "seed"
        self.make_repo(seed, files={"file.txt": "one\n"})
        self.git("remote", "add", "origin", str(bare), cwd=seed)
        self.git("push", "-q", "-u", "origin", "main", cwd=seed)
        self.git("symbolic-ref", "HEAD", "refs/heads/main", cwd=bare)
        return bare, seed

    def clone_fixture(self):
        bare, seed = self.upstream_fixture()
        root = self.base / "refs"
        root.mkdir()
        clone = root / "mesa"
        self.git("clone", "-q", str(bare), str(clone), cwd=self.base)
        project, refs_path = self.project()
        self.write_refs(refs_path, [ref_entry(upstream=str(bare))])
        env = self.make_env(EGLANTINE_REFERENCE_DIRS=str(root))
        return bare, seed, clone, project, refs_path, env

    def advance_upstream(self, seed):
        current = (seed / "file.txt").read_text(encoding="utf-8")
        (seed / "file.txt").write_text(current + "more\n", encoding="utf-8")
        self.git("commit", "-q", "-am", "second", cwd=seed)
        self.git("push", "-q", "origin", "main", cwd=seed)
        return self.git("rev-parse", "HEAD", cwd=seed)

    def test_update_refusals(self):
        bare, seed, clone, project, refs_path, env = self.clone_fixture()
        original = self.git("rev-parse", "HEAD", cwd=clone)
        (clone / "file.txt").write_text("dirty\n", encoding="utf-8")
        code, out, err = self.invoke(
            MODULE.cmd_update, project, refs_path, "mesa", env=env)
        self.assertEqual(code, 1)
        self.assertIn("not clean", err)
        self.git("checkout", "--", "file.txt", cwd=clone)
        self.git("checkout", "-q", "-b", "feature", cwd=clone)
        code, out, err = self.invoke(
            MODULE.cmd_update, project, refs_path, "mesa", env=env)
        self.assertEqual(code, 1)
        self.assertIn("default branch", err)
        self.git("checkout", "-q", "main", cwd=clone)
        self.git("checkout", "-q", "--detach", cwd=clone)
        code, out, err = self.invoke(
            MODULE.cmd_update, project, refs_path, "mesa", env=env)
        self.assertEqual(code, 1)
        self.assertIn("detached", err)
        self.git("checkout", "-q", "main", cwd=clone)
        self.git("remote", "set-head", "origin", "-d", cwd=clone)
        code, out, err = self.invoke(
            MODULE.cmd_update, project, refs_path, "mesa", env=env)
        self.assertEqual(code, 1)
        self.assertIn("default branch is unknown", err)
        self.assertEqual(self.git("rev-parse", "HEAD", cwd=clone), original)
        Path(env["EGLANTINE_REFERENCE_DIRS"]).joinpath("nx2-cleanup").mkdir()
        self.write_refs(refs_path, [ref_entry(name="nx2-cleanup", kind="notes", upstream=None)])
        code, out, err = self.invoke(
            MODULE.cmd_update, project, refs_path, "nx2-cleanup", env=env)
        self.assertEqual(code, 1)
        self.assertIn("refusing", err)

    def test_update_fast_forward_and_diverged_refusal(self):
        bare, seed, clone, project, refs_path, env = self.clone_fixture()
        new_commit = self.advance_upstream(seed)
        code, out, err = self.invoke(
            MODULE.cmd_update, project, refs_path, "mesa", env=env)
        self.assertEqual(code, 0, err)
        self.assertEqual(self.git("rev-parse", "HEAD", cwd=clone), new_commit)
        self.assertIn("updated at", out)
        (clone / "file.txt").write_text("local\n", encoding="utf-8")
        self.git("commit", "-q", "-am", "local", cwd=clone)
        local_commit = self.git("rev-parse", "HEAD", cwd=clone)
        self.advance_upstream(seed)
        code, out, err = self.invoke(
            MODULE.cmd_update, project, refs_path, "mesa", env=env)
        self.assertEqual(code, 1)
        self.assertEqual(self.git("rev-parse", "HEAD", cwd=clone), local_commit)

    def test_outdated_uses_ls_remote_without_fetching(self):
        bare, seed, clone, project, refs_path, env = self.clone_fixture()
        local_commit = self.git("rev-parse", "HEAD", cwd=clone)
        code, out, err = self.invoke(
            MODULE.cmd_outdated, project, refs_path, env=env)
        self.assertEqual(code, 0, err)
        self.assertIn("up to date", out)
        new_commit = self.advance_upstream(seed)
        code, out, err = self.invoke(
            MODULE.cmd_outdated, project, refs_path, env=env)
        self.assertEqual(code, 0)
        self.assertIn(local_commit[:12], out)
        self.assertIn(new_commit[:12], out)
        self.assertEqual(self.git("rev-parse", "HEAD", cwd=clone), local_commit)
        self.git("pull", "-q", "--ff-only", cwd=clone)
        code, out, err = self.invoke(
            MODULE.cmd_outdated, project, refs_path, env=env)
        self.assertEqual(code, 0)
        self.assertIn("up to date", out)

    def test_outdated_reports_missing_reference(self):
        project, refs_path = self.project()
        empty = self.base / "empty"
        empty.mkdir()
        self.write_refs(refs_path, [ref_entry()])
        env = self.make_env(EGLANTINE_REFERENCE_DIRS=str(empty))
        code, out, err = self.invoke(
            MODULE.cmd_outdated, project, refs_path, env=env)
        self.assertEqual(code, 1)
        self.assertIn("not found", err)


class MarkCheckedAndCliTest(ReferenceTestCase):
    def test_mark_checked_writes_commit_and_date(self):
        repo = self.base / "refs" / "mesa"
        commit = self.make_repo(repo, upstream="https://gitlab.freedesktop.org/mesa/mesa")
        project, refs_path = self.project()
        self.write_refs(refs_path, [ref_entry(checked=None)])
        env = self.make_env(EGLANTINE_REFERENCE_DIRS=str(self.base / "refs"))
        code, out, err = self.invoke(
            MODULE.cmd_mark_checked, project, refs_path, "mesa", env=env,
            today=MODULE.datetime(2026, 12, 28, tzinfo=MODULE.timezone.utc).date())
        self.assertEqual(code, 0, err)
        data = json.loads(refs_path.read_text(encoding="utf-8"))
        self.assertEqual(data[0]["checked"], {"commit": commit, "date": "2026-12-28"})
        loaded = MODULE.load_references(refs_path)
        self.assertEqual(loaded[0].checked["commit"], commit)
        notes = self.base / "refs" / "nx2-cleanup"
        notes.mkdir()
        self.write_refs(refs_path, [ref_entry(name="nx2-cleanup", kind="notes",
                                              upstream=None)])
        code, out, err = self.invoke(
            MODULE.cmd_mark_checked, project, refs_path, "nx2-cleanup", env=env)
        self.assertEqual(code, 1)
        self.assertIn("notes", err)

    def test_malformed_json_errors_cleanly(self):
        project, script, refs_path = self.cli_project()
        refs_path.write_text("{not json", encoding="utf-8")
        result = self.run_cli(script, "status", env=self.env)
        self.assertEqual(result.returncode, 1)
        self.assertEqual(result.stdout, "")
        self.assertTrue(result.stderr.startswith("error:"))
        self.assertIn("invalid JSON", result.stderr)
        self.assertNotIn("Traceback", result.stderr)
        refs_path.write_text("{}", encoding="utf-8")
        result = self.run_cli(script, "status", env=self.env)
        self.assertEqual(result.returncode, 1)
        self.assertIn("top level must be a list", result.stderr)
        refs_path.write_text(json.dumps([{"name": "mesa"}]), encoding="utf-8")
        result = self.run_cli(script, "status", env=self.env)
        self.assertEqual(result.returncode, 1)
        self.assertIn("missing", result.stderr)
        with self.assertRaises(MODULE.ReferencesError):
            MODULE.load_references(self.base / "absent.json")

    def test_cli_status_path_grep_and_json(self):
        roots = self.base / "cli roots"
        repo = roots / "mesa"
        commit = self.make_repo(
            repo, upstream="https://gitlab.freedesktop.org/mesa/mesa",
            files={"file.txt": "alpha\nbeta\n"})
        project, script, refs_path = self.cli_project([ref_entry()])
        env = self.make_env(EGLANTINE_REFERENCE_DIRS=str(roots))
        result = self.run_cli(script, "status", "--json", env=env)
        self.assertEqual(result.returncode, 0, result.stderr)
        payload = json.loads(result.stdout)
        self.assertEqual(payload["references"][0]["short_commit"], commit[:12])
        result = self.run_cli(script, "path", "mesa", env=env)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout.strip(), str(repo))
        result = self.run_cli(script, "grep", "mesa", "beta", env=env)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(result.stdout.strip(), f"mesa@{commit[:12]}:file.txt:2:beta")
        result = self.run_cli(script, "cite", "mesa", "file.txt:2", env=env)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual(
            result.stdout.strip(),
            "https://gitlab.freedesktop.org/mesa/mesa/-/blob/"
            f"{commit}/file.txt#L2")

    def test_table_columns_and_strict(self):
        project, refs_path = self.project()
        empty = self.base / "empty"
        empty.mkdir()
        self.write_refs(refs_path, [
            ref_entry(),
            ref_entry(name="nx2-cleanup", kind="notes", upstream=None),
        ])
        env = self.make_env(EGLANTINE_REFERENCE_DIRS=str(empty))
        code, out, _ = self.invoke(MODULE.cmd_status, project, refs_path, env=env)
        self.assertEqual(code, 0)
        header = out.splitlines()[0]
        for column in ("NAME", "PATH", "COMMIT", "DATE", "DAYS", "STATE"):
            self.assertIn(column, header)
        self.assertIn("missing", out)
        code, out, _ = self.invoke(
            MODULE.cmd_status, project, refs_path, env=env, strict=True)
        self.assertEqual(code, 1)


if __name__ == "__main__":
    unittest.main()
