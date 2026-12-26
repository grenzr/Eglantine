#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

import importlib.util
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

SCRIPT = Path(__file__).resolve().parent / "checkout-guard.py"
SPEC = importlib.util.spec_from_file_location("checkout_guard", SCRIPT)
MODULE = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(MODULE)

PAST_MISTAKE = (
    "W=/home/kraibse/clones/Eglantine-pr-merge; "
    "git worktree add --detach $W origin/nx2-experimental"
)
BLOCKED_BASH = (
    "! git worktree add x",
    "if git worktree add x; then :; fi",
    "until git worktree add x; do :; done",
    "cat > notes <<'E'\nit's text\nE\ngit worktree add x",
    "cat <<< word\ngit worktree add x",
    PAST_MISTAKE,
    "git worktree add ../x",
    "git worktree add --detach /tmp/x origin/nx2-experimental",
    "git -C /repo worktree add ../x",
    "git -c foo=bar worktree add ../x",
    "git --git-dir=/x/.git worktree add ../x",
    "/usr/bin/git worktree add ../x",
    "cd /tmp && git worktree add x",
    "echo x; git worktree add x",
    "cat x | git worktree add x",
    "(git worktree add x)",
    "`git worktree add x`",
    "{ git worktree add x; }",
    "if true; then git worktree add x; fi",
    "for x in a; do git worktree add x; done",
    "if false; then :; else git worktree add x; fi",
    "rtk git worktree add x",
    "rtk proxy git worktree add x",
    "sudo git worktree add x",
    "sudo -u root git worktree add x",
    "command git worktree add x",
    "env git worktree add x",
    "env FOO=1 git worktree add x",
    "nice -n 5 git worktree add x",
    "FOO=bar git worktree add x",
    "EGLANTINE_ALLOW_CHECKOUT=1 git worktree add x",
    "git clone Eglantine",
    "git clone eglantine.git",
    "git clone https://github.com/org/Eglantine.git",
    "git clone git@github.com:org/EGLANTINE.git",
    "git clone .",
    "git clone /home/kraibse/clones/Eglantine",
    "git clone --depth 1 https://github.com/x/Eglantine.git",
    "gh repo clone owner/Eglantine",
    "gh repo clone https://github.com/owner/eglantine.git",
    'bash -c "git worktree add ../x"',
    "bash -c 'git worktree add ../x'",
    '/usr/bin/bash -c "git worktree add ../x"',
    'bash -lc "git worktree add ../x"',
    'bash -ec "git worktree add ../x"',
    'bash -o pipefail -c "git worktree add ../x"',
    'zsh -c "git worktree add ../x"',
    'dash -c "git worktree add ../x"',
    'ksh -c "git worktree add ../x"',
    'eval "git worktree add ../x"',
    "eval git worktree add ../x",
    'echo "$(git worktree add ../x)"',
    'echo "`git worktree add ../x`"',
    "timeout 5 git worktree add ../x",
    "timeout -s KILL 5 git worktree add ../x",
    "timeout --signal=KILL 5 git worktree add ../x",
    "nohup git worktree add ../x",
    "time git worktree add ../x",
    "time -p git worktree add ../x",
    "exec git worktree add ../x",
    "setsid git worktree add ../x",
    "ionice -c 3 git worktree add ../x",
    "systemd-run --user --unit=x git worktree add ../x",
)
ALLOWED_BASH = (
    "cat > notes <<'E'\nit's a rule\n`git worktree add x`\ngit worktree add x\nE\necho done",
    "cat <<-EOF\n\tgit worktree add x\n\tEOF\ngit status",
    "git worktree list",
    "git worktree remove --force /tmp/x",
    "git worktree prune",
    "git -C /repo worktree list",
    "git clone https://github.com/other/repo.git",
    "git clone /tmp/other",
    "git clone --branch Eglantine https://github.com/other/repo",
    "git commit -m \"stop git worktree add\"",
    "grep \"git worktree add\" docs",
    "echo 'git worktree add'",
    "echo then git worktree add",
    "git status",
    'bash -c "git status"',
    "bash -c 'echo \"git worktree add\"'",
    "echo '$(git worktree add ../x)'",
    "echo '`git worktree add ../x`'",
    "timeout 5 git status",
    "nohup git status",
    "time git status",
    "eval echo git status",
)


def clean_env(extra=None):
    env = {key: value for key, value in os.environ.items() if key != "EGLANTINE_ALLOW_CHECKOUT"}
    if extra:
        env.update(extra)
    return env


def run_hook(payload, extra_env=None):
    text = payload if isinstance(payload, str) else json.dumps(payload)
    return subprocess.run(
        [sys.executable, "-I", str(SCRIPT), "hook"],
        input=text,
        capture_output=True,
        text=True,
        env=clean_env(extra_env),
    )


class CheckoutGuardTest(unittest.TestCase):
    def test_the_past_mistake(self):
        self.assertTrue(MODULE.command_creates_checkout(PAST_MISTAKE))
        result = run_hook({"tool_name": "Bash", "tool_input": {"command": PAST_MISTAKE}})
        self.assertEqual(result.returncode, 2)
        self.assertIn("git switch -c <branch>", result.stderr)
        self.assertIn("build/bin/eden-cli", result.stderr)
        self.assertIn("EGLANTINE_ALLOW_CHECKOUT=1", result.stderr)
        self.assertIn("only the user", result.stderr.lower())

    def test_blocked_bash_commands(self):
        for command in BLOCKED_BASH:
            with self.subTest(command):
                self.assertTrue(MODULE.command_creates_checkout(command))

    def test_allowed_bash_commands(self):
        for command in ALLOWED_BASH:
            with self.subTest(command):
                self.assertFalse(MODULE.command_creates_checkout(command))

    def test_worktree_tools_blocked(self):
        blocked = (
            {"tool_name": "EnterWorktree", "tool_input": {}},
            {"tool_name": "EnterWorktree", "tool_input": {"path": ""}},
            {"tool_name": "EnterWorktree", "tool_input": {"path": "  "}},
            {"tool_name": "Agent", "tool_input": {"isolation": "worktree", "prompt": "x"}},
            {"tool_name": "mcp__t3-code__delegate_task",
             "tool_input": {"isolation": "worktree", "prompt": "x"}},
            {"tool_name": "mcp__t3-code__t3_thread_launch",
             "tool_input": {"workspaceStrategy": "worktree"}},
            {"tool_name": "mcp__t3-code__t3_thread_launch",
             "tool_input": {"nested": {"workspaceStrategy": "New_Worktree"}}},
            {"tool_name": "mcp__t3-code__create_threads",
             "tool_input": {"threads": [{"workspaceStrategy": {"kind": "WORKTREE"}}]}},
        )
        for payload in blocked:
            with self.subTest(payload):
                result = run_hook(payload)
                self.assertEqual(result.returncode, 2)
                self.assertIn("git switch -c <branch>", result.stderr)

    def test_worktree_tools_allowed(self):
        allowed = (
            {"tool_name": "EnterWorktree", "tool_input": {"path": "/existing/worktree"}},
            {"tool_name": "Agent", "tool_input": {"isolation": "container", "prompt": "x"}},
            {"tool_name": "mcp__t3-code__delegate_task", "tool_input": {"prompt": "x"}},
            {"tool_name": "mcp__t3-code__t3_thread_launch",
             "tool_input": {"workspaceStrategy": "branch", "prompt": "x"}},
            {"tool_name": "mcp__t3-code__create_threads",
             "tool_input": {"threads": [{"workspaceStrategy": "remote/branch"}]}},
            {"tool_name": "Bash", "tool_input": {"command": "git status"}},
        )
        for payload in allowed:
            with self.subTest(payload):
                result = run_hook(payload)
                self.assertEqual(result.returncode, 0)
                self.assertEqual(result.stderr, "")

    def test_malformed_events_exit_zero(self):
        for payload in ("not json", "[]", "null", "42", '"text"',
                        {"tool_input": {}},
                        {"tool_name": 1, "tool_input": {}},
                        {"tool_name": "Bash"},
                        {"tool_name": "Bash", "tool_input": []},
                        {"tool_name": "Bash", "tool_input": {"command": 4}},
                        {"tool_name": "EnterWorktree", "tool_input": {"path": 4}}):
            with self.subTest(payload):
                result = run_hook(payload)
                self.assertEqual(result.returncode, 0)
                self.assertEqual(result.stderr, "")

    def test_allow_variable_only_from_environment(self):
        event = {"tool_name": "Bash", "tool_input": {"command": PAST_MISTAKE}}
        allowed = run_hook(event, {"EGLANTINE_ALLOW_CHECKOUT": "1"})
        self.assertEqual(allowed.returncode, 0)
        inline = {"tool_name": "Bash",
                  "tool_input": {"command": "EGLANTINE_ALLOW_CHECKOUT=1 git worktree add ../x"}}
        blocked = run_hook(inline)
        self.assertEqual(blocked.returncode, 2)
        self.assertIn("only the user", blocked.stderr.lower())

    def test_post_checkout_end_to_end(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            repo = root / "repo"
            repo.mkdir()
            env = clean_env({"GIT_CONFIG_GLOBAL": os.devnull})
            self.assertEqual(subprocess.run(["git", "init", str(repo)],
                                            capture_output=True, env=env).returncode, 0)
            hooks = repo / "hooks"
            hooks.mkdir()
            hook = hooks / "post-checkout"
            hook.write_text(f'#!/bin/sh\npython3 -I "{SCRIPT}" post-checkout "$@"\n')
            hook.chmod(0o755)
            self.assertEqual(subprocess.run(["git", "config", "core.hooksPath", "hooks"],
                                            cwd=repo, capture_output=True,
                                            env=env).returncode, 0)
            commit = subprocess.run(
                ["git", "-c", "user.name=Test", "-c", "user.email=test@example.com",
                 "commit", "--allow-empty", "-m", "init"],
                cwd=repo, capture_output=True, text=True, env=env)
            self.assertEqual(commit.returncode, 0, commit.stderr)
            worktree = root / "second"
            added = subprocess.run(["git", "worktree", "add", str(worktree)],
                                   cwd=repo, capture_output=True, text=True, env=env)
            self.assertNotEqual(added.returncode, 0)
            self.assertIn("git switch -c <branch>", added.stderr)
            self.assertIn("git worktree remove --force", added.stderr)
            switched = subprocess.run(["git", "switch", "-c", "x"],
                                      cwd=repo, capture_output=True, text=True, env=env)
            self.assertEqual(switched.returncode, 0, switched.stderr)


    def test_nested_recursion_is_bounded(self):
        command = "git worktree add ../x"
        for _ in range(10):
            command = f"eval {command}"
        self.assertFalse(MODULE.command_creates_checkout(command))

    def make_repo(self, path, env):
        path.mkdir(parents=True, exist_ok=True)
        initialized = subprocess.run(["git", "init", str(path)],
                                     capture_output=True, text=True, env=env)
        self.assertEqual(initialized.returncode, 0, initialized.stderr)
        commit = subprocess.run(
            ["git", "-c", "user.name=Test", "-c", "user.email=test@example.com",
             "commit", "--allow-empty", "-m", "init"],
            cwd=path, capture_output=True, text=True, env=env)
        self.assertEqual(commit.returncode, 0, commit.stderr)

    def make_env(self, root):
        home = root / "home"
        xdg = root / "xdg"
        home.mkdir()
        xdg.mkdir()
        return clean_env({
            "HOME": str(home),
            "XDG_DATA_HOME": str(xdg),
            "GIT_CONFIG_GLOBAL": str(root / "gitconfig"),
        })

    def test_install_uninstall_end_to_end(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            env = self.make_env(root)
            eglantine = root / "Eglantine"
            (eglantine / "tools").mkdir(parents=True)
            guard = eglantine / "tools" / "checkout-guard.py"
            guard.write_text(SCRIPT.read_text())
            guard.chmod(0o755)
            self.make_repo(eglantine, env)
            other = root / "Other"
            self.make_repo(other, env)
            installed = subprocess.run([sys.executable, "-I", str(guard), "install"],
                                       capture_output=True, text=True, env=env)
            self.assertEqual(installed.returncode, 0, installed.stderr)
            template = root / "xdg" / "eglantine-checkout-guard" / "template"
            self.assertEqual(
                subprocess.run(["git", "config", "--global", "--get", "init.templateDir"],
                               capture_output=True, text=True, env=env).stdout.strip(),
                str(template))
            hook = template / "hooks" / "post-checkout"
            self.assertTrue(hook.is_file())
            self.assertTrue(os.access(hook, os.X_OK))
            repeated = subprocess.run([sys.executable, "-I", str(guard), "install"],
                                      capture_output=True, text=True, env=env)
            self.assertEqual(repeated.returncode, 0, repeated.stderr)
            new_clone = root / "Eglantine-new"
            cloned = subprocess.run(["git", "clone", str(eglantine), str(new_clone)],
                                    capture_output=True, text=True, env=env)
            self.assertNotEqual(cloned.returncode, 0)
            self.assertIn("git switch -c <branch>", cloned.stderr)
            self.assertIn(str(eglantine), cloned.stderr)
            self.assertIn(str(new_clone), cloned.stderr)
            other_clone = root / "Other-clone"
            cloned_other = subprocess.run(["git", "clone", str(other), str(other_clone)],
                                          capture_output=True, text=True, env=env)
            self.assertEqual(cloned_other.returncode, 0, cloned_other.stderr)
            self.assertNotIn("git switch -c <branch>", cloned_other.stderr)
            allowed_clone = root / "Allowed"
            allow_env = dict(env)
            allow_env["EGLANTINE_ALLOW_CHECKOUT"] = "1"
            cloned_allowed = subprocess.run(
                ["git", "clone", str(eglantine), str(allowed_clone)],
                capture_output=True, text=True, env=allow_env)
            self.assertEqual(cloned_allowed.returncode, 0, cloned_allowed.stderr)
            uninstalled = subprocess.run([sys.executable, "-I", str(guard), "uninstall"],
                                         capture_output=True, text=True, env=env)
            self.assertEqual(uninstalled.returncode, 0, uninstalled.stderr)
            after = subprocess.run(["git", "config", "--global", "--get", "init.templateDir"],
                                   capture_output=True, text=True, env=env)
            self.assertNotEqual(after.returncode, 0)
            self.assertEqual(after.stdout.strip(), "")
            self.assertFalse((root / "xdg" / "eglantine-checkout-guard").exists())

    def test_install_refuses_foreign_template(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            env = self.make_env(root)
            foreign = root / "foreign-template"
            configured = subprocess.run(
                ["git", "config", "--global", "init.templateDir", str(foreign)],
                capture_output=True, text=True, env=env)
            self.assertEqual(configured.returncode, 0, configured.stderr)
            refused = subprocess.run([sys.executable, "-I", str(SCRIPT), "install"],
                                     capture_output=True, text=True, env=env)
            self.assertEqual(refused.returncode, 1)
            self.assertIn(str(foreign), refused.stderr)
            unchanged = subprocess.run(
                ["git", "config", "--global", "--get", "init.templateDir"],
                capture_output=True, text=True, env=env)
            self.assertEqual(unchanged.stdout.strip(), str(foreign))
            self.assertFalse((root / "xdg" / "eglantine-checkout-guard").exists())
            uninstalled = subprocess.run([sys.executable, "-I", str(SCRIPT), "uninstall"],
                                         capture_output=True, text=True, env=env)
            self.assertEqual(uninstalled.returncode, 0, uninstalled.stderr)
            still = subprocess.run(
                ["git", "config", "--global", "--get", "init.templateDir"],
                capture_output=True, text=True, env=env)
            self.assertEqual(still.stdout.strip(), str(foreign))


if __name__ == "__main__":
    unittest.main()
