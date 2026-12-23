#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

import importlib.util
import tempfile
import unittest
from pathlib import Path

SPEC = importlib.util.spec_from_file_location(
    "formal_coverage", Path(__file__).resolve().parent / "formal-coverage.py")
MODULE = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(MODULE)

CODE = "int before;\nbool Wait() {\n    return fence >= value;\n}\nvoid Next();\n"


class CoverageTest(unittest.TestCase):
    def reasons(self, text):
        anchor = {"file": "a.cpp", "what": "Wait", "from": "bool Wait()", "to": "void Next()"}
        anchor["hash"] = MODULE.digest(CODE, anchor)
        with tempfile.TemporaryDirectory() as folder:
            (Path(folder) / "a.cpp").write_text(text)
            return [reason for _, reason in MODULE.stale({"covered": [anchor]}, Path(folder))]

    def test_same_code(self):
        self.assertEqual(self.reasons(CODE), [])

    def test_formatting_and_other_code_do_not_matter(self):
        self.assertEqual(self.reasons(CODE.replace("    return", "        return") + "int after;\n"), [])

    def test_covered_code_changed(self):
        self.assertEqual(self.reasons(CODE.replace(">=", ">")), ["changed"])

    def test_covered_code_moved_or_became_ambiguous(self):
        self.assertEqual(self.reasons("void Next();\n"), ["moved or renamed"])
        self.assertEqual(self.reasons(CODE + CODE), ["moved or renamed"])


if __name__ == "__main__":
    unittest.main()
