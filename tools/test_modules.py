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

SCRIPT = Path(__file__).resolve().parent / "modules.py"
REPO_ROOT = Path(__file__).resolve().parent.parent
SPEC = importlib.util.spec_from_file_location("modules_tool", SCRIPT)
MODULE = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(MODULE)


class ModulesTestBase(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name).resolve()

    def make_dir(self, relative):
        path = self.root / relative
        path.mkdir(parents=True, exist_ok=True)
        return path

    def write(self, relative, text=""):
        path = self.root / relative
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding="utf-8")
        return path

    def write_modules(self, data):
        path = self.write("tools/modules.json", json.dumps(data, indent=2) + "\n")
        return path

    def cli(self, *arguments):
        return subprocess.run(
            [sys.executable, "-I", str(SCRIPT), *arguments],
            cwd=str(self.root), capture_output=True, text=True)


class LoadAndLookupTest(ModulesTestBase):
    def setUp(self):
        super().setUp()
        for directory in ("src/gpu", "src/gpu/nvn", "tools", "docs"):
            self.make_dir(directory)
        self.write("src/common/vtx_hle_settings.cpp")

    def config(self):
        return [
            {"name": "gpu", "title": "GPU", "home": "src/gpu",
             "paths": ["src/gpu", "src/tests/gpu"]},
            {"name": "nvn", "title": "NVN", "home": "src/gpu/nvn",
             "paths": ["src/gpu/nvn", "src/tests/nvn", "src/common/vtx*"]},
            {"name": "tools", "title": "Tools", "home": "tools",
             "paths": ["tools", "docs"]},
        ]

    def test_load_returns_none_without_config(self):
        self.assertIsNone(MODULE.load(self.root))

    def test_module_for_uses_longest_matching_prefix(self):
        self.write_modules(self.config())
        cases = {
            "src/gpu/x.cpp": "gpu",
            "src/gpu/texture_cache/x.cpp": "gpu",
            "src/tests/gpu/x.cpp": "gpu",
            "src/gpu/nvn/nvn.cpp": "nvn",
            "src/tests/nvn/nvn.cpp": "nvn",
            "src/common/vtx_hle_settings.cpp": "nvn",
            "tools/todo.py": "tools",
            "docs/developer/x.mdx": "tools",
        }
        for path, expected in cases.items():
            with self.subTest(path=path):
                module = MODULE.module_for(self.root, path)
                self.assertIsNotNone(module)
                self.assertEqual(module["name"], expected)
        self.assertEqual(MODULE.module_for(self.root, "src/common/x.cpp"), None)
        self.assertEqual(MODULE.module_for(self.root, "README.md"), None)

    def test_module_for_accepts_absolute_path_inside_root(self):
        self.write_modules(self.config())
        module = MODULE.module_for(self.root, str(self.root / "src/gpu/nvn/a.cpp"))
        self.assertEqual(module["name"], "nvn")

    def test_file_name_prefix_does_not_match_directory_with_same_prefix(self):
        self.write_modules(self.config())
        self.assertEqual(MODULE.module_for(self.root, "src/common/vtx_other/x.cpp"), None)
        self.assertEqual(
            MODULE.module_for(self.root, "src/common/vtx_hle_settings.cpp")["name"], "nvn")

    def test_cli_list_and_for(self):
        self.write_modules(self.config())
        listed = self.cli("list")
        self.assertEqual(listed.returncode, 0, listed.stderr)
        self.assertIn("gpu", listed.stdout)
        self.assertIn("src/gpu", listed.stdout)
        self.assertIn("GPU", listed.stdout)
        found = self.cli("for", "src/gpu/nvn/nvn.cpp")
        self.assertEqual(found.returncode, 0, found.stderr)
        self.assertEqual(found.stdout.strip(), "nvn")
        root = self.cli("for", "README.md")
        self.assertEqual(root.returncode, 0, root.stderr)
        self.assertEqual(root.stdout.strip(), "root")

    def test_cli_check_passes_on_valid_config(self):
        self.write_modules(self.config())
        for directory in ("src/tests/gpu", "src/tests/nvn"):
            self.make_dir(directory)
        checked = self.cli("check")
        self.assertEqual(checked.returncode, 0, checked.stdout + checked.stderr)


class CheckTest(ModulesTestBase):
    def base_config(self):
        for directory in ("src/a", "src/b/c", "tools"):
            self.make_dir(directory)
        self.write("src/b/c/file.cpp")
        return [
            {"name": "a", "title": "A", "home": "src/a", "paths": ["src/a", "src/b*"]},
            {"name": "bc", "title": "BC", "home": "src/b/c", "paths": ["src/b/c"]},
            {"name": "tools", "title": "Tools", "home": "tools", "paths": ["tools"]},
        ]

    def check_problems(self, data):
        self.write_modules(data)
        return MODULE.check(self.root)

    def test_valid_config_with_file_name_prefix_passes(self):
        self.assertEqual(self.check_problems(self.base_config()), [])

    def test_missing_home_and_missing_prefix_and_bad_glob(self):
        config = self.base_config()
        config[0]["home"] = "src/missing"
        config[0]["paths"].append("src/nope")
        config[0]["paths"].append("src/b/nope*")
        problems = "\n".join(self.check_problems(config))
        self.assertIn("src/missing", problems)
        self.assertIn("src/nope", problems)
        self.assertIn("src/b/nope*", problems)

    def test_duplicate_name_home_and_prefix(self):
        config = self.base_config()
        config.append({"name": "a", "title": "Dup", "home": "tools",
                       "paths": ["src/a"]})
        problems = "\n".join(self.check_problems(config))
        self.assertIn("duplicate name: a", problems)
        self.assertIn("duplicate home: tools", problems)
        self.assertIn("duplicate path: src/a", problems)

    def test_home_must_belong_to_its_own_module(self):
        config = self.base_config()
        config[1]["home"] = "src/a"
        problems = "\n".join(self.check_problems(config))
        self.assertIn("home src/a belongs to a", problems)

    def test_malformed_config_reports_problem(self):
        self.write("tools/modules.json", "{broken\n")
        self.assertTrue(MODULE.check(self.root))
        result = self.cli("check")
        self.assertEqual(result.returncode, 1)

    def test_cli_check_exits_one_on_problem(self):
        config = self.base_config()
        config[0]["home"] = "src/missing"
        self.write_modules(config)
        result = self.cli("check")
        self.assertEqual(result.returncode, 1)
        self.assertIn("src/missing", result.stdout + result.stderr)


class RealConfigTest(unittest.TestCase):
    def test_real_modules_config_is_valid_and_covers_expected_paths(self):
        problems = MODULE.check(REPO_ROOT)
        self.assertEqual(problems, [])
        self.assertEqual(MODULE.module_for(REPO_ROOT, "src/video_core/gpu.cpp")["name"],
                         "emulated-gpu")
        self.assertEqual(
            MODULE.module_for(REPO_ROOT, "src/video_core/renderer_vulkan/vk_swapchain.cpp")["name"],
            "vulkan")
        self.assertEqual(
            MODULE.module_for(REPO_ROOT, "src/video_core/host_shaders/nvn_counter.comp")["name"],
            "nvn")
        self.assertEqual(
            MODULE.module_for(REPO_ROOT, "src/video_core/host_shaders/bc_encoder.comp")["name"],
            "shaders")
        self.assertEqual(MODULE.module_for(REPO_ROOT, "src/core/file_sys/bis_factory.cpp")["name"],
                         "loader-files")
        self.assertEqual(MODULE.module_for(REPO_ROOT, "src/core/hle/service/audio/audio.cpp")["name"],
                         "audio-input")
        self.assertEqual(MODULE.module_for(REPO_ROOT, "src/common/settings.cpp")["name"],
                         "frontend")
        self.assertEqual(MODULE.module_for(REPO_ROOT, "src/common/other.cpp"), None)
        self.assertEqual(MODULE.module_for(REPO_ROOT, "src/mcp/tools/x.cpp")["name"], "tooling")


if __name__ == "__main__":
    unittest.main()
