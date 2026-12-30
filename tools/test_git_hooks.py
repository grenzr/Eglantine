#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

import json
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
        python_user_base = os.environ.get(
            "PYTHONUSERBASE", os.path.join(os.path.expanduser("~"), ".local"))
        self.env.update(
            HOME=str(self.base), GIT_CONFIG_GLOBAL=os.devnull, GIT_CONFIG_NOSYSTEM="1",
            PYTHONUSERBASE=python_user_base)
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

    def stub_checks(self):
        for name in ("comment-lint.py", "stack-lint.py", "formal-coverage.py", "knowledge.py",
                     "ui_map.py"):
            (self.repo / "tools" / name).write_text("import sys\nsys.exit(0)\n")

    def test_pre_commit_blocks_staged_ui_map_drift(self):
        self.stub_checks()
        (self.repo / "tools/ui_map.py").write_text(
            "import sys\n"
            "print('args:', ' '.join(sys.argv[1:]))\n"
            "sys.exit(1)\n")
        result = self.run_command("sh", "hooks/pre-commit", env=self.env, check=False)
        self.assertEqual(result.returncode, 1)
        self.assertIn("args: check --staged", result.stdout)
        self.assertIn("staged desktop UI routing", result.stdout)

    def test_pre_commit_ui_map_uses_staged_not_unstaged_changes(self):
        self.stub_checks()
        for name in ("knowledge.py", "ui_map.py"):
            shutil.copy(ROOT / "tools" / name, self.repo / "tools" / name)
        shutil.copytree(ROOT / "tools/codegen", self.repo / "tools/codegen")
        emu_map = ".claude/skills/verify-eglantine-nvn/features/emulated-gpu.md"
        (self.repo / "tools/knowledge-allow.json").write_text(json.dumps({"exceptions": [{
            "check": "emu-map", "file": emu_map, "value": emu_map, "reason": "fixture"
        }]}))
        files = {
            "src/yuzu/qml/Example.qml": 'Button { text: "Staged" }',
            "src/yuzu/configuration/settings_pages.lisp":
                '(defcategory "General" :pages (general))\n',
            "src/yuzu/main_window.lisp": '(defaction "open" :text "Open")\n',
            "docs/developer/ui-map.mdx": '## Checked category routing\n'
                                         '| Global | General | General |\n',
            "docs/_sidebars.json": json.dumps({"docsSidebar": ["developer/ui-map", "developer/ui-file-index"]}),
        }
        for name, text in files.items():
            path = self.repo / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(text)
        self.run_command("python3", "-I", "tools/ui_map.py", "update")
        self.run_command("git", "add", ".")
        (self.repo / "src/yuzu/qml/Example.qml").write_text('Button { text: "Unstaged" }')
        worktree = self.run_command("python3", "-I", "tools/knowledge.py", "check", check=False)
        self.assertNotEqual(worktree.returncode, 0)
        self.assertIn('text: "Unstaged"', worktree.stderr)
        staged_manifest = self.run_command("git", "show", ":tools/ui-map.json").stdout
        staged_index = self.run_command("git", "show", ":docs/developer/ui-file-index.mdx").stdout
        self.run_command("python3", "-I", "tools/ui_map.py", "update", "--staged")
        self.assertEqual((self.repo / "tools/ui-map.json").read_text(), staged_manifest)
        self.assertEqual((self.repo / "docs/developer/ui-file-index.mdx").read_text(), staged_index)
        self.assertEqual(self.run_command("git", "show", ":tools/ui-map.json").stdout,
                         staged_manifest)
        result = self.run_command("sh", "hooks/pre-commit", env=self.env, check=False)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.run_command("git", "add", "src/yuzu/qml/Example.qml")
        result = self.run_command("sh", "hooks/pre-commit", env=self.env, check=False)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('text: "Unstaged"', result.stderr)

    def prepare_local_catalogue(self):
        tool = self.repo / "tools" / "nx2" / "catalog.py"
        tool.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy(ROOT / "tools" / "nx2" / "catalog.py", tool)
        env = {**self.env, "EDEN_NX2_CATALOG_DIR": str(self.base / "catalog-local")}
        self.run_command("python3", "-I", str(tool), "add", "--title", "0400F43008C44001",
                         "--game", "Test Game", "--key", "0123456789abcdef",
                         "--object", "test object", env=env)
        return env

    def test_pre_commit_checks_shader_catalogue(self):
        self.stub_checks()
        env = self.prepare_local_catalogue()
        refused = self.run_command("sh", "hooks/pre-commit", env=env, check=False)
        self.assertEqual(refused.returncode, 1, refused.stdout + refused.stderr)
        self.assertIn("catalog.py merge", refused.stdout + refused.stderr)
        self.assertIn("tools/nx2/catalog/*.json", refused.stdout + refused.stderr)
        self.assertIn("own commit", refused.stdout + refused.stderr)
        self.run_command("python3", "-I", str(self.repo / "tools/nx2/catalog.py"), "merge", env=env)
        self.run_command("git", "add", "tools/nx2/catalog", env=env)
        self.run_command("git", "config", "core.hooksPath", "hooks")
        commit = self.run_command(
            "git", "-c", "user.name=t", "-c", "user.email=t@example.com", "commit", "-qm",
            "tools/nx2: catalogue: test game: 1 program", env=env, check=False)
        self.assertEqual(commit.returncode, 0, commit.stdout + commit.stderr)
        after = self.run_command("sh", "hooks/pre-commit", env=env, check=False)
        self.assertEqual(after.returncode, 0, after.stdout + after.stderr)

    def test_pre_commit_catalogue_check_passes_in_ci(self):
        self.stub_checks()
        env = self.prepare_local_catalogue()
        result = self.run_command("sh", "hooks/pre-commit", env={**env, "CI": "true"}, check=False)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_pre_commit_catalogue_check_skips_absent_tool(self):
        self.stub_checks()
        result = self.run_command("sh", "hooks/pre-commit", env=self.env, check=False)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_pre_commit_reminds_todo_guard_non_blocking(self):
        self.stub_checks()
        guard = self.repo / "tools" / "todo-guard.py"
        guard.write_text("import sys\nprint('todo reminder')\nsys.exit(1)\n")
        result = self.run_command("sh", "hooks/pre-commit", env=self.env, check=False)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("todo reminder", result.stdout)

    def test_pre_commit_skips_absent_todo_guard(self):
        self.stub_checks()
        result = self.run_command("sh", "hooks/pre-commit", env=self.env, check=False)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertNotIn("todo reminder", result.stdout)

    def test_pre_commit_catalogue_check_warns_when_it_cannot_run(self):
        self.stub_checks()
        tool = self.repo / "tools" / "nx2" / "catalog.py"
        tool.parent.mkdir(parents=True, exist_ok=True)
        for body in ("import sys\nsys.exit(2)\n", "raise RuntimeError('boom')\n"):
            with self.subTest(body):
                tool.write_text(body)
                result = self.run_command("sh", "hooks/pre-commit", env=self.env, check=False)
                self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                self.assertIn("Warning: NOT checked", result.stderr)

    def test_commit_msg_hook_is_executable_and_never_blocks(self):
        self.assertTrue(os.access(ROOT / "hooks" / "commit-msg", os.X_OK))
        self.stub_checks()
        guard = self.repo / "tools" / "commit-guard.py"
        guard.write_text("import sys\nprint('guard says no', file=sys.stderr)\nsys.exit(7)\n")
        message = self.base / "message.txt"
        message.write_text("video_core: fix black screen\n")
        result = self.run_command("sh", "hooks/commit-msg", str(message), env=self.env, check=False)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("guard says no", result.stderr)

    def test_commit_msg_hook_without_python_passes(self):
        (self.repo / "tools" / "commit-guard.py").write_text("import sys\nsys.exit(0)\n")
        message = self.base / "message.txt"
        message.write_text("video_core: fix black screen\n")
        result = self.run_command("sh", "hooks/commit-msg", str(message),
                                  env=self.path_without_python(), check=False)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertIn("NOT checked, Python", result.stderr)

    def test_hook_scripts_keep_unix_line_endings(self):
        result = subprocess.run(["git", "check-attr", "eol", "hooks/pre-push",
                                 "hooks/find-python.sh", "hooks/commit-msg"],
                                cwd=ROOT, capture_output=True, text=True, check=True)
        self.assertEqual(result.stdout.count("eol: lf"), 3)


if __name__ == "__main__":
    unittest.main()
