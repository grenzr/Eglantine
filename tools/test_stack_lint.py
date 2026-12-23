#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

import importlib.util
import unittest
from pathlib import Path

SPEC = importlib.util.spec_from_file_location("stack_lint", Path(__file__).resolve().parent / "stack-lint.py")
MODULE = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(MODULE)

PAST_MISTAKE = '''        done = subprocess.run(
            ["java", "-XX:+UseParallelGC", "-Xmx2g", "-cp", str(tla_jar()), "tlc2.TLC",
'''


class StackLintTest(unittest.TestCase):
    def test_the_tla_model_checker_that_was_thrown_away(self):
        path = ".claude/skills/verify-frame-handoff/scripts/frame-handoff.py"
        self.assertIn("explorer.h", MODULE.check_path(".claude/skills/x/model/FrameHandoff.tla"))
        found = MODULE.check_text(path, PAST_MISTAKE)
        self.assertEqual(len(found), 1)
        self.assertIn(f"{path}:2: needs java", found[0])

    def test_other_runtimes(self):
        for line in ("npx prettier --check .", "  cargo build --release", 'path = "tla2tools.jar"',
                     "curl -O x && java -jar y"):
            with self.subTest(line):
                self.assertTrue(MODULE.check_text("tools/x.sh", line))

    def test_words_are_not_commands(self):
        for line in ("the node has two children", "# a java heap is unrelated", "cargo ship"):
            with self.subTest(line):
                self.assertEqual(MODULE.check_text("tools/x.sh", line), [])

    def test_android_and_translations_stay_allowed(self):
        for path in ("src/android/app/src/main/java/A.kt", "src/android/gradle/wrapper/gradle-wrapper.jar",
                     "dist/languages/de.ts", "externals/x/y.js", "src/core/core.cpp", "tools/x.py"):
            with self.subTest(path):
                self.assertIsNone(MODULE.check_path(path))
        self.assertEqual(MODULE.check_text(".ci/android/build.sh", "java -version"), [])

    def test_the_same_languages_elsewhere_are_not(self):
        for path in ("src/core/A.kt", "tools/x.ts", "tools/x.js", "src/video_core/a.rs"):
            with self.subTest(path):
                self.assertIsNotNone(MODULE.check_path(path))


if __name__ == "__main__":
    unittest.main()
