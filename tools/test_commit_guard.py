#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parent.parent
SCRIPT = ROOT / "tools" / "commit-guard.py"
GRAPHICS_PATHS = (
    "src/video_core/renderer_vulkan/vk_rasterizer.cpp",
    "src/core/hle/nvn/nvn_device.cpp",
    "src/shader_recompiler/backend/spirv/emit_spirv.cpp",
)


class CommitGuardTest(unittest.TestCase):
    def setUp(self):
        holder = tempfile.TemporaryDirectory()
        self.addCleanup(holder.cleanup)
        self.base = Path(holder.name).resolve()
        self.env = {key: value for key, value in os.environ.items()
                    if key != "CI" and not key.startswith("GIT_")}
        self.env.update(HOME=str(self.base), GIT_CONFIG_GLOBAL=os.devnull,
                        GIT_CONFIG_NOSYSTEM="1")

    def git(self, repo, *arguments):
        result = subprocess.run(["git", *arguments], cwd=repo, env=self.env,
                                capture_output=True, text=True, check=False)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        return result

    def run_guard(self, message, paths=(), merge_head=False):
        with tempfile.TemporaryDirectory(dir=self.base) as tmp:
            root = Path(tmp)
            repo = root / "repo"
            repo.mkdir()
            self.git(repo, "init", "-q", "--template=")
            for relative in paths:
                target = repo / relative
                target.parent.mkdir(parents=True, exist_ok=True)
                target.write_text("int value;\n")
                self.git(repo, "add", relative)
            if merge_head:
                (repo / ".git" / "MERGE_HEAD").write_text("0" * 40 + "\n")
            message_file = root / "message.txt"
            message_file.write_text(message)
            return subprocess.run(
                [sys.executable, "-I", str(SCRIPT), "message", str(message_file)],
                cwd=repo, env=self.env, capture_output=True, text=True, check=False)

    def test_graphics_fix_claims_warn(self):
        for path in GRAPHICS_PATHS:
            with self.subTest(path):
                result = self.run_guard("video_core: fix black screen\n", [path])
                self.assertEqual(result.returncode, 0)
                self.assertIn("prove_fix.py", result.stderr)
                self.assertIn(".claude/skills/prove-fix/SKILL.md", result.stderr)
                self.assertIn("docs/nx2/fix-proofs.mdx", result.stderr)
                self.assertIn('"untested"', result.stderr)
                lines = [line for line in result.stderr.splitlines() if line.strip()]
                self.assertGreaterEqual(len(lines), 3)
                self.assertLessEqual(len(lines), 4)

    def test_fix_words_in_subject_and_body(self):
        messages = (
            "nvn: fixes black screen\n",
            "nvn: fixed black screen\n",
            "nvn: resolve black screen\n",
            "nvn: resolves black screen\n",
            "nvn: resolved black screen\n",
            "nvn: Fix black screen\n",
            "nvn: update pipeline\n\nThis fixes the black screen and resolves blur.\n",
        )
        for message in messages:
            with self.subTest(message):
                result = self.run_guard(message, [GRAPHICS_PATHS[0]])
                self.assertEqual(result.returncode, 0)
                self.assertNotEqual(result.stderr, "")

    def test_whole_words_only(self):
        for message in ("nvn: prefix change\n", "nvn: fixture update\n",
                        "nvn: prefixed names\n", "nvn: hotfix\n", "nvn: fixup\n"):
            with self.subTest(message):
                result = self.run_guard(message, [GRAPHICS_PATHS[0]])
                self.assertEqual(result.returncode, 0)
                self.assertEqual(result.stderr, "")

    def test_other_areas_do_not_warn(self):
        for paths in ((), ("src/common/logging.cpp",), ("tools/nx2/lab_ctl.py",)):
            with self.subTest(paths):
                result = self.run_guard("common: fix crash\n", paths)
                self.assertEqual(result.returncode, 0)
                self.assertEqual(result.stderr, "")

    def test_exempt_verdicts_proof_files_and_words(self):
        messages = (
            "nvn: fix black screen\n\nPROVEN on RX 7800 XT, 3 runs each side.\n",
            "nvn: fix black screen\n\nProof: tools/nx2/proofs/legends-za-black-world.json\n",
            "nvn: fix black screen\n\nSee proofs/legends-za-pin-flash.json.\n",
            "nvn: fix black screen\n\nVerdict: REFUTED\n",
            "nvn: fix black screen\n\nINCONCLUSIVE, only two runs.\n",
            "nvn: fix black screen\n\nNOT REPRODUCED\n",
            "nvn: fix black screen\n\nThis is untested.\n",
            "nvn: fix black screen\n\nI could not reproduce it.\n",
            "nvn: fix black screen\n\nThis is not a game bug.\n",
        )
        for message in messages:
            with self.subTest(message):
                result = self.run_guard(message, [GRAPHICS_PATHS[0]])
                self.assertEqual(result.returncode, 0)
                self.assertEqual(result.stderr, "")

    def test_merges_reverts_and_fixups_are_ignored(self):
        messages = (
            "Merge branch 'nx2-experimental' into fix\n\nvideo_core: fix black screen\n",
            'Revert "video_core: fix black screen"\n',
            "fixup! video_core: fix black screen\n",
            "squash! video_core: fix black screen\n",
        )
        for message in messages:
            with self.subTest(message):
                result = self.run_guard(message, [GRAPHICS_PATHS[0]])
                self.assertEqual(result.returncode, 0)
                self.assertEqual(result.stderr, "")
        result = self.run_guard("video_core: fix black screen\n", [GRAPHICS_PATHS[0]],
                                merge_head=True)
        self.assertEqual(result.returncode, 0)
        self.assertEqual(result.stderr, "")

    def test_comment_lines_are_ignored(self):
        quiet = self.run_guard("video_core: update pipeline\n\n"
                               "# This fixes the black screen and is untested\n",
                               [GRAPHICS_PATHS[0]])
        self.assertEqual(quiet.returncode, 0)
        self.assertEqual(quiet.stderr, "")
        loud = self.run_guard("video_core: fix black screen\n\n# untested\n",
                              [GRAPHICS_PATHS[0]])
        self.assertEqual(loud.returncode, 0)
        self.assertNotEqual(loud.stderr, "")

    def test_never_blocks_bad_input(self):
        missing = subprocess.run(
            [sys.executable, "-I", str(SCRIPT), "message", str(self.base / "absent.txt")],
            env=self.env, capture_output=True, text=True, check=False)
        self.assertEqual(missing.returncode, 0)
        self.assertEqual(missing.stderr, "")
        unknown = subprocess.run(
            [sys.executable, "-I", str(SCRIPT), "other"],
            env=self.env, capture_output=True, text=True, check=False)
        self.assertEqual(unknown.returncode, 0)
        self.assertEqual(unknown.stderr, "")
        message = self.base / "outside.txt"
        message.write_text("video_core: fix black screen\n")
        outside = subprocess.run(
            [sys.executable, "-I", str(SCRIPT), "message", str(message)],
            cwd=self.base, env=self.env, capture_output=True, text=True, check=False)
        self.assertEqual(outside.returncode, 0)
        self.assertEqual(outside.stderr, "")


if __name__ == "__main__":
    unittest.main()
