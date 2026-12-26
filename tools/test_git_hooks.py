#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

import os
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
FAKE_CHECK = "import sys\nprint('ran')\nsys.exit({code})\n"


class GitHooksTest(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.base = Path(folder.name).resolve()
        self.repo = self.base / "repo"
        self.env = {key: value for key, value in os.environ.items()
                    if key != "CI" and not key.startswith("GIT_")}
        self.env.update(HOME=str(self.base), GIT_CONFIG_GLOBAL=os.devnull, GIT_CONFIG_NOSYSTEM="1")
        self.run_command("git", "init", "-q", "--template=", str(self.repo), cwd=self.base)
        shutil.copytree(ROOT / "hooks", self.repo / "hooks")
        (self.repo / "tools").mkdir()
        self.script = self.base / "run.cmake"
        self.script.write_text(f'include("{ROOT.as_posix()}/CMakeModules/GitHooks.cmake")\n'
                               f'enable_git_hooks("{self.repo.as_posix()}")\n')

    def run_command(self, *command, cwd=None, env=None, check=True):
        result = subprocess.run(command, cwd=cwd or self.repo, env=env or self.env,
                                capture_output=True, text=True, check=False)
        if check:
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        return result

    def configure(self, **extra):
        return self.run_command("cmake", "-P", str(self.script), env={**self.env, **extra}).stdout

    def setting(self, key):
        return self.run_command("git", "config", "--get", key, check=False).stdout.strip()

    def own_hook(self, name, text):
        folder = self.repo / ".git/hooks"
        folder.mkdir(exist_ok=True)
        (folder / name).write_text(text)

    def path_without_python(self, **scripts):
        folder = self.base / "bin"
        folder.mkdir()
        for tool in ("git", "sh", "cat"):
            (folder / tool).symlink_to(shutil.which(tool))
        for name, text in scripts.items():
            (folder / name).write_text(text)
            (folder / name).chmod(0o755)
        return {**self.env, "PATH": str(folder)}

    def push(self, code, env=None):
        (self.repo / "tools/portability-check.py").write_text(FAKE_CHECK.format(code=code))
        return self.run_command("sh", "hooks/pre-push", env=env, check=False)

    def test_configure_turns_hooks_on_once(self):
        self.assertIn("turned on", self.configure())
        self.assertEqual(self.setting("core.hooksPath"), "hooks")
        self.assertEqual(self.setting("eglantine.allowWorktrees"), "true")
        self.assertEqual(self.configure(), "")

    def test_configure_keeps_existing_choice(self):
        self.run_command("git", "config", "core.hooksPath", "mine")
        self.assertIn("keeping your core.hooksPath (mine)", self.configure())
        self.assertEqual(self.setting("core.hooksPath"), "mine")

    def test_configure_does_not_touch_enabled_clone(self):
        self.run_command("git", "config", "core.hooksPath", "hooks")
        self.assertEqual(self.configure(), "")
        self.assertEqual(self.setting("eglantine.allowWorktrees"), "")

    def test_configure_keeps_own_hook(self):
        self.own_hook("pre-push", "git lfs pre-push\n")
        self.assertIn("keeping your own hook", self.configure())
        self.assertEqual(self.setting("core.hooksPath"), "")

    def test_configure_replaces_old_copied_hook(self):
        self.own_hook("pre-commit", (ROOT / "hooks/pre-commit").read_text())
        self.own_hook("pre-push.sample", "sample\n")
        self.assertIn("turned on", self.configure())

    def test_configure_does_nothing_in_ci(self):
        self.assertEqual(self.configure(CI="true"), "")
        self.assertEqual(self.setting("core.hooksPath"), "")

    def test_push_follows_the_check(self):
        self.assertEqual(self.push(0).returncode, 0)
        blocked = self.push(1)
        self.assertEqual(blocked.returncode, 1)
        self.assertIn("a changed file fails", blocked.stdout)

    def test_push_without_python_warns_and_passes(self):
        result = self.push(1, self.path_without_python(python3="#!/bin/sh\nexit 49\n"))
        self.assertEqual(result.returncode, 0)
        self.assertIn("NOT checked, Python", result.stderr)

    def test_push_uses_python_when_python3_is_missing(self):
        real = shutil.which("python3")
        env = self.path_without_python(python=f'#!/bin/sh\nexec "{real}" "$@"\n')
        self.assertEqual(self.push(1, env).returncode, 1)

    def test_commit_without_python_warns_but_checks_whitespace(self):
        env = self.path_without_python(egrep="#!/bin/sh\nexit 1\n")
        result = self.run_command("sh", "hooks/pre-commit", env=env, check=False)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("NOT checked, Python", result.stderr)
        (self.repo / "src").mkdir()
        (self.repo / "src/a.cpp").write_text("int a; \n")
        (self.repo / "CMakeLists.txt").write_text("\n")
        self.run_command("git", "add", "src", "CMakeLists.txt")
        result = self.run_command("sh", "hooks/pre-commit", env=env, check=False)
        self.assertEqual(result.returncode, 1)

    def test_worktrees_only_refused_without_the_setting(self):
        shutil.copy(ROOT / "tools/checkout-guard.py", self.repo / "tools")
        self.run_command("git", "add", ".")
        self.run_command("git", "-c", "user.name=t", "-c", "user.email=t@example.com",
                         "commit", "-qm", "start")
        self.configure()
        self.run_command("git", "worktree", "add", "-q", str(self.base / "one"))
        self.run_command("git", "config", "--unset", "eglantine.allowWorktrees")
        env = {key: value for key, value in self.env.items() if key != "EGLANTINE_ALLOW_CHECKOUT"}
        refused = self.run_command("git", "worktree", "add", "-q", str(self.base / "two"),
                                   env=env, check=False)
        self.assertNotEqual(refused.returncode, 0)

    def test_hook_scripts_keep_unix_line_endings(self):
        result = subprocess.run(["git", "check-attr", "eol", "hooks/pre-push", "hooks/find-python.sh"],
                                cwd=ROOT, capture_output=True, text=True, check=True)
        self.assertEqual(result.stdout.count("eol: lf"), 2)


if __name__ == "__main__":
    unittest.main()
