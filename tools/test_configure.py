#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

import importlib.util
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

SPEC = importlib.util.spec_from_file_location(
    "configure", Path(__file__).resolve().parent / "configure.py")
MODULE = importlib.util.module_from_spec(SPEC)
sys.modules[SPEC.name] = MODULE
SPEC.loader.exec_module(MODULE)


def make_qt(prefix: Path, version: str) -> Path:
    config = prefix / "lib" / "cmake" / "Qt6"
    config.mkdir(parents=True, exist_ok=True)
    (config / "Qt6ConfigVersionImpl.cmake").write_text(
        f'set(PACKAGE_VERSION "{version}")\n')
    return prefix


class QtSelectionTest(unittest.TestCase):
    def test_explicit_old_qt_is_rejected(self):
        with tempfile.TemporaryDirectory() as tmp:
            prefix = make_qt(Path(tmp) / "Qt" / "6.4.2" / "gcc_64", "6.4.2")
            with self.assertRaises(SystemExit) as error:
                MODULE.resolve_qt_prefix(str(prefix), {}, environ={}, home=Path(tmp))
            self.assertIn("6.8", str(error.exception))
            self.assertIn("6.4.2", str(error.exception))

    def test_auto_detects_preferred_ci_qt(self):
        with tempfile.TemporaryDirectory() as tmp:
            home = Path(tmp)
            make_qt(home / "Qt" / "6.4.2" / "gcc_64", "6.4.2")
            preferred = make_qt(home / "Qt" / "6.8.3" / "gcc_64", "6.8.3")
            make_qt(home / "Qt" / "6.9.3" / "gcc_64", "6.9.3")
            with mock.patch.object(MODULE, "detect_system_qt_version", return_value=(6, 4, 2)):
                selected = MODULE.resolve_qt_prefix(None, {}, environ={}, home=home)
            self.assertEqual(selected, preferred.resolve())

    def test_auto_picks_newest_supported_qt(self):
        with tempfile.TemporaryDirectory() as tmp:
            home = Path(tmp)
            make_qt(home / "Qt" / "6.8.0" / "gcc_64", "6.8.0")
            newest = make_qt(home / "Qt" / "6.9.3" / "gcc_64", "6.9.3")
            with mock.patch.object(MODULE, "detect_system_qt_version", return_value=(6, 4, 2)):
                selected = MODULE.resolve_qt_prefix(None, {}, environ={}, home=home)
            self.assertEqual(selected, newest.resolve())

    def test_supported_system_qt_needs_no_override(self):
        with tempfile.TemporaryDirectory() as tmp:
            with mock.patch.object(MODULE, "detect_system_qt_version", return_value=(6, 8, 3)):
                selected = MODULE.resolve_qt_prefix(None, {}, environ={}, home=Path(tmp))
            self.assertIsNone(selected)

    def test_missing_supported_qt_is_an_error(self):
        with tempfile.TemporaryDirectory() as tmp:
            with mock.patch.object(MODULE, "detect_system_qt_version", return_value=(6, 4, 2)):
                with self.assertRaises(SystemExit) as error:
                    MODULE.resolve_qt_prefix(None, {}, environ={}, home=Path(tmp))
            self.assertIn("Qt 6.8", str(error.exception))
            self.assertIn("--qt-prefix", str(error.exception))
            self.assertIn("system Qt 6.4.2", str(error.exception))

    def test_qt6_dir_config_path_is_accepted(self):
        with tempfile.TemporaryDirectory() as tmp:
            prefix = make_qt(Path(tmp) / "Qt" / "6.8.3" / "gcc_64", "6.8.3")
            config = prefix / "lib" / "cmake" / "Qt6"
            selected = MODULE.resolve_qt_prefix(
                None, {"Qt6_DIR": str(config)}, environ={}, home=Path(tmp))
            self.assertEqual(selected, config.resolve())


class QtCmakeCommandTest(unittest.TestCase):
    def test_command_passes_selected_qt_prefix(self):
        with tempfile.TemporaryDirectory() as tmp:
            prefix = make_qt(Path(tmp) / "Qt" / "6.8.3" / "gcc_64", "6.8.3")
            args = MODULE.parse_args(["--no-tui", "--qt-prefix", str(prefix),
                                      "-B", str(Path(tmp) / "build")])
            command = MODULE.Configurator(args).cmake_command()
            config = prefix.resolve() / "lib" / "cmake" / "Qt6"
            self.assertIn(f"-DQt6_DIR={config}", command)

    def test_switching_qt_clears_stale_cmake_qt_cache(self):
        with tempfile.TemporaryDirectory() as tmp:
            build = Path(tmp) / "build"
            build.mkdir()
            (build / "CMakeCache.txt").write_text(
                "Qt6_DIR:PATH=/usr/lib/x86_64-linux-gnu/cmake/Qt6\n")
            prefix = make_qt(Path(tmp) / "Qt" / "6.8.3" / "gcc_64", "6.8.3")
            args = MODULE.parse_args(["--no-tui", "--qt-prefix", str(prefix),
                                      "-B", str(build)])
            command = MODULE.Configurator(args).cmake_command()
            self.assertIn("-U", command)
            self.assertIn("Qt6*", command)
            self.assertIn(f"-DQt6_DIR={prefix.resolve() / 'lib' / 'cmake' / 'Qt6'}",
                          command)

    def test_disabled_qt_frontend_does_not_resolve_qt(self):
        with tempfile.TemporaryDirectory() as tmp:
            args = MODULE.parse_args(["--no-tui", "--define", "ENABLE_QT=OFF",
                                      "-B", str(Path(tmp) / "build")])
            with mock.patch.object(MODULE, "resolve_qt_prefix",
                                   side_effect=AssertionError("resolved Qt")):
                command = MODULE.Configurator(args).cmake_command()
            self.assertNotIn("Qt6_DIR", " ".join(command))


if __name__ == "__main__":
    unittest.main()
