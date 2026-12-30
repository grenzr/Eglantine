#!/usr/bin/env python3

# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

import argparse
import contextlib
import io
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent))
import lab_ctl


def write_proc(root, pid, name, state="S", cmdline=None):
    folder = root / str(pid)
    folder.mkdir()
    (folder / "stat").write_text(f"{pid} ({name}) {state} 1 1 1 0 -1 0\n")
    (folder / "comm").write_text(name + "\n")
    raw = b""
    if cmdline:
        raw = b"\0".join(part.encode() for part in cmdline) + b"\0"
    (folder / "cmdline").write_bytes(raw)


def launch_args(diag, **extra):
    values = {
        "diag_dir": str(diag),
        "game": "game.nup",
        "dump_dir": None,
        "tensor": False,
        "hidden": False,
        "keys": None,
        "env": None,
        "set": None,
        "max_seconds": 900,
        "binary": "/bin/true",
        "config": None,
        "allow_second": None,
    }
    values.update(extra)
    return argparse.Namespace(**values)


class ProcessListTest(unittest.TestCase):
    @unittest.skipUnless(hasattr(os, "symlink"), "needs symbolic links")
    def test_renamed_main_thread_is_still_an_emulator(self):
        with tempfile.TemporaryDirectory() as tmp:
            proc = Path(tmp)
            write_proc(proc, 100, "MainThread", cmdline=["/opt/bin/eglantine"])
            os.symlink("/opt/bin/eglantine", proc / "100" / "exe")
            write_proc(proc, 101, "python3", cmdline=["python3", "/opt/bin/eglantine"])
            os.symlink("/usr/bin/python3", proc / "101" / "exe")
            self.assertEqual([pid for pid, _ in lab_ctl.linux_emulators(tmp)], [100])

    def test_linux_process_list_matches_only_real_emulator_executables(self):
        with tempfile.TemporaryDirectory() as tmp:
            proc = Path(tmp)
            write_proc(proc, 100, "eden-cli", cmdline=["/opt/build/bin/eden-cli", "-g", "game.nup"])
            write_proc(proc, 101, "eden-cli", state="Z", cmdline=[])
            write_proc(proc, 102, "eglantine", cmdline=["/usr/bin/eglantine"])
            write_proc(proc, 103, "eden", cmdline=["eden"])
            write_proc(proc, 104, "vim", cmdline=["vim", "/home/me/eden-cli"])
            write_proc(proc, 105, "grep", cmdline=["grep", "eglantine"])
            write_proc(proc, 106, "ninja", cmdline=["ninja", "-C", "build", "eden-cli"])
            write_proc(proc, 107, "eden-cli-helper", cmdline=["/usr/bin/eden-cli-helper"])
            write_proc(proc, 108, "python3", cmdline=["python3", "tools/nx2/lab_ctl.py", "launch"])
            write_proc(proc, 109, "eden.exe", cmdline=["eden.exe"])
            write_proc(proc, 110, "eden", cmdline=[])
            (proc / "self").write_text("1\n")
            found = dict(lab_ctl.linux_emulators(str(proc)))
        self.assertEqual(set(found), {100, 102, 103, 110})
        self.assertIn("-g game.nup", found[100])
        self.assertEqual(found[102], "/usr/bin/eglantine")
        self.assertEqual(found[103], "eden")
        self.assertEqual(found[110], "eden")

    def test_windows_names_include_the_exe_suffix(self):
        windows = lab_ctl.emulator_names(windows=True)
        linux = lab_ctl.emulator_names(windows=False)
        for name in ("eglantine", "eden-cli", "eden"):
            self.assertIn(name, windows)
            self.assertIn(name + ".exe", windows)
            self.assertIn(name, linux)
            self.assertNotIn(name + ".exe", linux)

    def test_tasklist_parser(self):
        text = (
            '"eden-cli.exe","4321","Console","1","200,000 K"\n'
            '"Eglantine.EXE","4322","Console","1","100,000 K"\n'
            '"eden.exe","4323","Console","1","100,000 K"\n'
            '"noteden.exe","4324","Console","1","1,000 K"\n'
            '"vim.exe","4325","Console","1","1,000 K"\n'
            'INFO: No tasks are running which match the specified criteria.\n'
        )
        found = lab_ctl.parse_tasklist(text, lab_ctl.emulator_names(windows=True))
        self.assertEqual([pid for pid, _ in found], [4321, 4322, 4323])

    def test_ps_parser_skips_zombies_and_non_executables(self):
        text = (
            "  4321 S    /opt/eglantine/eden-cli\n"
            "  4322 Z    eden-cli\n"
            "  4323 R    /usr/bin/eden\n"
            "  4324 S    vim\n"
            "  4325 S    grep\n"
            "  4326 S    eden-cli-helper\n"
        )
        found = lab_ctl.parse_ps(text, lab_ctl.emulator_names(windows=False))
        self.assertEqual(found, [(4321, "/opt/eglantine/eden-cli"), (4323, "/usr/bin/eden")])

    def test_listing_failure_is_reported(self):
        result = mock.Mock(returncode=2, stderr="ps failed", stdout="")
        with mock.patch.object(lab_ctl.subprocess, "run", return_value=result):
            with self.assertRaises(OSError):
                lab_ctl.posix_emulators()


class LaunchTest(unittest.TestCase):
    def run_launch(self, args, running=None, raise_error=None, popen=None):
        stderr = io.StringIO()
        stdout = io.StringIO()
        lister = mock.patch.object(lab_ctl, "running_emulators", side_effect=raise_error,
                                   return_value=running or [])
        engine = mock.patch.object(lab_ctl.subprocess, "Popen", side_effect=popen)
        with self.setup_env():
            with lister, engine:
                with contextlib.redirect_stderr(stderr), contextlib.redirect_stdout(stdout):
                    code = None
                    try:
                        lab_ctl.command_launch(args)
                    except SystemExit as error:
                        code = error.code
        return code, stdout.getvalue(), stderr.getvalue()

    @contextlib.contextmanager
    def setup_env(self):
        with tempfile.TemporaryDirectory() as tmp:
            with mock.patch.dict(os.environ, {"XDG_RUNTIME_DIR": tmp}):
                yield

    def test_refuses_when_another_emulator_runs(self):
        with tempfile.TemporaryDirectory() as tmp:
            diag = Path(tmp) / "diag"
            args = launch_args(diag)
            code, _, err = self.run_launch(
                args, running=[(4242, "eden-cli -g game.nup")],
                popen=lambda *a, **k: (_ for _ in ()).throw(AssertionError("started")))
        self.assertEqual(code, 1)
        self.assertIn("4242", err)
        self.assertIn("eden-cli -g game.nup", err)
        self.assertIn("--allow-second", err)
        self.assertFalse((diag / "emulator.pid").exists())

    def test_zero_and_negative_max_seconds_refused(self):
        for value in (0, -1, -900):
            with self.subTest(value), tempfile.TemporaryDirectory() as tmp:
                diag = Path(tmp) / "diag"
                args = launch_args(diag, max_seconds=value)
                code, _, err = self.run_launch(
                    args, popen=lambda *a, **k: (_ for _ in ()).throw(AssertionError("started")))
                self.assertNotEqual(code, 0)
                self.assertIn("--max-seconds", err)
                self.assertFalse((diag / "emulator.pid").exists())

    def test_allow_second_overrides_only_the_running_check(self):
        launched = []

        def fake_popen(command, **kwargs):
            launched.append(command)
            return mock.Mock(pid=5000 + len(launched))

        with tempfile.TemporaryDirectory() as tmp:
            diag = Path(tmp) / "diag"
            args = launch_args(diag, allow_second="two clients for the same comparison")
            code, out, err = self.run_launch(
                args, running=[(4242, "eden-cli")],
                raise_error=None, popen=fake_popen)
            pid_file = (diag / "emulator.pid").read_text().strip()
        self.assertIsNone(code)
        information = json.loads(out)
        self.assertEqual(information["pid"], 5001)
        self.assertEqual(pid_file, "5001")
        self.assertEqual(len(launched), 2)
        self.assertEqual(launched[0][0], "/bin/true")
        self.assertEqual(err, "")

    def test_allow_second_cannot_override_a_bad_limit(self):
        with tempfile.TemporaryDirectory() as tmp:
            args = launch_args(Path(tmp) / "diag", allow_second="because", max_seconds=0)
            code, _, err = self.run_launch(
                args, raise_error=AssertionError("must not list"),
                popen=lambda *a, **k: (_ for _ in ()).throw(AssertionError("started")))
        self.assertNotEqual(code, 0)
        self.assertIn("--max-seconds", err)

    def test_listing_failure_warns_and_continues(self):
        launched = []

        def fake_popen(command, **kwargs):
            launched.append(command)
            return mock.Mock(pid=6000 + len(launched))

        with tempfile.TemporaryDirectory() as tmp:
            diag = Path(tmp) / "diag"
            args = launch_args(diag)
            code, out, err = self.run_launch(
                args, raise_error=OSError("proc unreadable"), popen=fake_popen)
            pid_file = (diag / "emulator.pid").read_text().strip()
        self.assertIsNone(code)
        self.assertIn("warning", err.lower())
        self.assertIn("proc unreadable", err)
        self.assertEqual(json.loads(out)["pid"], 6001)
        self.assertEqual(pid_file, "6001")
        self.assertEqual(len(launched), 2)

    @unittest.skipIf(lab_ctl.fcntl is None, "needs fcntl")
    def test_launch_lock_is_exclusive(self):
        with tempfile.TemporaryDirectory() as tmp:
            with mock.patch.dict(os.environ, {"XDG_RUNTIME_DIR": tmp}):
                with lab_ctl.launch_lock() as path:
                    self.assertTrue(path.startswith(tmp))
                    with open(path, "a", encoding="utf-8") as second:
                        with self.assertRaises(BlockingIOError):
                            lab_ctl.fcntl.flock(second.fileno(),
                                                lab_ctl.fcntl.LOCK_EX | lab_ctl.fcntl.LOCK_NB)
                with open(path, "a", encoding="utf-8") as third:
                    lab_ctl.fcntl.flock(third.fileno(),
                                        lab_ctl.fcntl.LOCK_EX | lab_ctl.fcntl.LOCK_NB)
                    lab_ctl.fcntl.flock(third.fileno(), lab_ctl.fcntl.LOCK_UN)

    def test_help_text_describes_limit_and_allow_second(self):
        script = Path(__file__).resolve().parent / "lab_ctl.py"
        with tempfile.TemporaryDirectory() as tmp:
            result = subprocess.run(
                [sys.executable, "-I", str(script), "-d", tmp, "launch", "--help"],
                capture_output=True, text=True, check=False)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("--max-seconds", result.stdout)
        self.assertIn("--allow-second", result.stdout)
        self.assertNotIn("never", result.stdout)
        self.assertRegex(result.stdout.lower(), r"positive|greater than 0")


if __name__ == "__main__":
    unittest.main()
