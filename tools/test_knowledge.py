#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

import importlib.util
import unittest
from pathlib import Path

SPEC = importlib.util.spec_from_file_location(
    "knowledge", Path(__file__).resolve().parent / "knowledge.py")
MODULE = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(MODULE)

FEATURE_MAP = ".claude/skills/verify-eglantine-nvn/features/README.md"


class PathsTest(unittest.TestCase):
    def test_reports_known_stale_debug_mcp_path(self):
        files = {"AGENTS.md", "docs/nx2/debug-mcp.mdx"}
        problems = MODULE.check_paths(
            "AGENTS.md", "See `docs/nx2/debug-mcp.md`.\n", files)
        self.assertEqual(len(problems), 1)
        self.assertEqual(problems[0].value, "docs/nx2/debug-mcp.md")
        self.assertEqual(problems[0].line, 1)

    def test_accepts_globs_braces_lines_arguments_and_directories(self):
        files = {
            "docs/nx2/debug-mcp.mdx",
            "src/foo.cpp",
            "src/tests/nvn/hle_core.cpp",
            "src/shader_recompiler/backend/glsl/a.cpp",
            "src/shader_recompiler/backend/glasm/a.cpp",
            "tools/foo.py",
        }
        text = "\n".join([
            "`docs/nx2/debug-mcp.mdx`",
            "`src/foo.cpp:12`",
            "`src/tests/nvn/`",
            "`src/tests/nvn/*.cpp`",
            "`src/shader_recompiler/backend/{glsl,glasm}`",
            "`tools/foo.py --flag`",
            "`src/<area>.cpp` and `tools/$VAR` and `src/...`",
        ])
        self.assertEqual(MODULE.check_paths("AGENTS.md", text, files), [])


class LinksTest(unittest.TestCase):
    def test_reports_known_missing_codeowners_link(self):
        files = {"CONTRIBUTING.md", "docs/policies/AI.mdx"}
        problems = MODULE.check_links(
            "CONTRIBUTING.md",
            "- [code owners](docs/CODEOWNERS)\n",
            files)
        self.assertEqual(len(problems), 1)
        self.assertEqual(problems[0].value, "docs/CODEOWNERS")
        self.assertEqual(problems[0].line, 1)

    def test_accepts_docusaurus_links_and_ignores_fences(self):
        files = {
            "docs/guide.mdx",
            "docs/user/Performance.mdx",
            "docs/adr/README.mdx",
            "docs/nx2/index.mdx",
            "docs/img/shot.png",
        }
        text = "\n".join([
            "[perf](./user/Performance#scarletnx-cpu-backend)",
            "[adr](./adr)",
            "[nx2](/nx2)",
            "[shot](./img/shot.png)",
            "[web](https://example.com/missing)",
            "```md",
            "[ignored](./missing.mdx)",
            "```",
        ])
        self.assertEqual(MODULE.check_links("docs/guide.mdx", text, files), [])


class TagsTest(unittest.TestCase):
    def test_reports_tag_missing_from_tests(self):
        docs = {
            ".claude/skills/verify-eglantine-nvn/features/a.md":
                "Run `[nvn][missing-tag]`.\n",
        }
        tests = {
            "src/tests/nvn/a.cpp": 'TEST_CASE("a", "[nvn][compute]") {}\n',
        }
        problems = MODULE.check_tags(docs, tests)
        self.assertEqual(len(problems), 1)
        self.assertEqual(problems[0].value, "[missing-tag]")
        self.assertEqual(problems[0].line, 1)

    def test_accepts_tags_defined_by_multiline_and_method_cases(self):
        docs = {
            ".claude/skills/verify-eglantine-nvn/features/a.md":
                "`[nvn][compute]`, `[.coverage]`, `[nvn][hle][hle-device]`, "
                "\"[bridge]\", and `devices[0]`\n",
        }
        tests = {
            "src/tests/nvn/a.cpp": """
TEST_CASE("compute", "[nvn][compute]") {}
TEST_CASE_METHOD(Fixture, "device",
                 "[nvn][hle][hle-device]") {}
TEST_CASE("hidden", "[.coverage]") {}
TEST_CASE("bridge", "[bridge]") {}
""",
        }
        self.assertEqual(MODULE.check_tags(docs, tests), [])

    def test_checks_negated_catch2_tags_like_other_tags(self):
        docs = {
            ".claude/skills/verify-eglantine-nvn/features/a.md":
                "No `[!shouldfail]` tests are recorded.\n",
        }
        tests = {
            "src/tests/nvn/a.cpp": 'TEST_CASE("a", "[nvn]") {}\n',
        }
        problems = MODULE.check_tags(docs, tests)
        self.assertEqual([problem.value for problem in problems], ["[!shouldfail]"])
        tests["src/tests/nvn/a.cpp"] = 'TEST_CASE("a", "[!shouldfail]") {}\n'
        self.assertEqual(MODULE.check_tags(docs, tests), [])



class NvnMapTest(unittest.TestCase):
    def test_reports_known_unmapped_test_file(self):
        features = {
            FEATURE_MAP: "Tests: `hle_core.cpp`.\n",
        }
        files = {
            FEATURE_MAP,
            "src/tests/nvn/hle_core.cpp",
            "src/tests/nvn/barrier_track.cpp",
            "src/tests/nvn/gpu_contents.cpp",
            "src/tests/nvn/present_chain.cpp",
            "src/tests/nvn/submit_hashes.cpp",
        }
        problems = MODULE.check_nvn_map(features, files)
        missing = {problem.value for problem in problems}
        self.assertEqual(missing, {
            "src/tests/nvn/barrier_track.cpp",
            "src/tests/nvn/gpu_contents.cpp",
            "src/tests/nvn/present_chain.cpp",
            "src/tests/nvn/submit_hashes.cpp",
        })

    def test_reports_uncovered_source_file(self):
        features = {
            FEATURE_MAP: "Sources: `nvn_context.*`.\n",
        }
        files = {
            FEATURE_MAP,
            "src/video_core/nvn/gpu_contents.cpp",
            "src/video_core/renderer_vulkan/nvn/nvn_context.cpp",
        }
        problems = MODULE.check_nvn_map(features, files)
        self.assertEqual([problem.value for problem in problems],
                         ["src/video_core/nvn/gpu_contents.cpp"])

    def test_accepts_named_tests_and_source_globs(self):
        features = {
            FEATURE_MAP:
                "`barrier_track.cpp`, `gpu_contents.cpp`, `present_chain.cpp`, "
                "`submit_hashes.cpp`, `nvn_draw*`, `nvn_context.*`, `functions_*.cpp`\n",
        }
        files = {
            FEATURE_MAP,
            "src/tests/nvn/barrier_track.cpp",
            "src/tests/nvn/gpu_contents.cpp",
            "src/tests/nvn/present_chain.cpp",
            "src/tests/nvn/submit_hashes.cpp",
            "src/core/hle/nvn/functions_state.cpp",
            "src/video_core/nvn/gpu_contents.cpp",
            "src/video_core/nvn/submit_hashes.cpp",
            "src/video_core/renderer_vulkan/nvn/nvn_draw_mesh.cpp",
            "src/video_core/renderer_vulkan/nvn/nvn_context.cpp",
        }
        self.assertEqual(MODULE.check_nvn_map(features, files), [])


class EmuMapTest(unittest.TestCase):
    def section(self, name="Feature", **overrides):
        fields = {
            "Symptoms": "wrong colour, black frame",
            "Emulated": "`src/video_core/memory_manager.cpp`",
            "NVN": "`src/video_core/renderer_vulkan/nvn/nvn_context.cpp`",
            "Contract": "Both sides follow the same rule.",
            "References": "`docs/adr/0002-guest-memory-write-paths.mdx`",
            "Debug": "debug server `status`",
            "Tests": "none",
        }
        fields.update(overrides)
        body = "\n".join(
            f"- {field}: {fields[field]}" for field in MODULE.EMU_FIELDS if field in fields)
        return f"## {name}\n{body}\n"

    def base_files(self):
        return {
            MODULE.EMU_MAP,
            "src/video_core/memory_manager.cpp",
            "src/video_core/renderer_vulkan/nvn/nvn_context.cpp",
            "src/tests/nvn/a.cpp",
        }

    def test_reports_missing_map_file(self):
        problems = MODULE.check_emu_map(None, self.base_files(), {})
        self.assertEqual(len(problems), 1)
        self.assertEqual(problems[0].value, MODULE.EMU_MAP)

    def test_reports_missing_field(self):
        text = self.section()
        text = "\n".join(
            line for line in text.splitlines() if not line.startswith("- Contract:")) + "\n"
        problems = MODULE.check_emu_map(text, self.base_files(), {})
        self.assertEqual([problem.value for problem in problems], ["Contract"])

    def test_reports_uncovered_source_file(self):
        files = self.base_files() | {"src/video_core/texture_cache/sparse_image.cpp"}
        problems = MODULE.check_emu_map(self.section(), files, {})
        self.assertEqual(
            [problem.value for problem in problems],
            ["src/video_core/texture_cache/sparse_image.cpp"])

    def test_reports_unknown_test_tag(self):
        tests = {"src/tests/nvn/a.cpp": 'TEST_CASE("a", "[nvn]") {}\n'}
        problems = MODULE.check_emu_map(
            self.section(Tests="`[nvn]`, `[missing-tag]`, `src/tests/nvn/a.cpp`"),
            self.base_files(), tests)
        self.assertEqual([problem.value for problem in problems], ["[missing-tag]"])

    def test_accepts_complete_section(self):
        tests = {"src/tests/nvn/a.cpp": 'TEST_CASE("a", "[nvn]") {}\n'}
        text = self.section(Tests="`[nvn]`, `src/tests/nvn/a.cpp`")
        self.assertEqual(MODULE.check_emu_map(text, self.base_files(), tests), [])

    def test_emu_symbols_must_exist_in_source(self):
        text = "- Contract: `Real::Thing` and `GoneThing` near `src/a.cpp` and `[tag]` `x=1`\n"
        problems = MODULE.check_emu_symbols(text, ["namespace Real { class Thing; }"])
        self.assertEqual([problem.value for problem in problems], ["GoneThing"])


class EnvTest(unittest.TestCase):
    def test_reports_known_dead_documented_switch(self):
        doc = "| `EDEN_NX2_HOT_PAGES` | [Performance plan](./nx2/perf-optimization-plan.md) |\n"
        sources = {"src/common/buffer_cache.h": "bool HotPages() { return false; }\n"}
        problems = MODULE.check_env(
            MODULE.ENV_DOC, doc, sources, sources)
        self.assertEqual(len(problems), 1)
        self.assertEqual(problems[0].value, "EDEN_NX2_HOT_PAGES")
        self.assertEqual(problems[0].file, MODULE.ENV_DOC)
        self.assertEqual(problems[0].line, 1)

    def test_reports_source_read_missing_from_env_flags(self):
        doc = "| `EDEN_NX2_REQUESTS` | On; `0` disables | Reads requests. |\n"
        sources = {
            "src/core/hle/kernel/k_process.cpp":
                'const char* a = std::getenv("EDEN_NX2_JIT_AHEAD");\n'
                'const char* b = std::getenv("EDEN_NX2_JIT_JOURNAL_DIR");\n',
            "src/common/diag_request.cpp":
                'const char* value = std::getenv("EDEN_NX2_REQUESTS");\n',
        }
        problems = MODULE.check_env(
            MODULE.ENV_DOC, doc, sources, sources)
        self.assertEqual(
            sorted((problem.file, problem.value) for problem in problems),
            [
                ("src/core/hle/kernel/k_process.cpp", "EDEN_NX2_JIT_AHEAD"),
                ("src/core/hle/kernel/k_process.cpp", "EDEN_NX2_JIT_JOURNAL_DIR"),
            ])

    def test_accepts_prefix_built_try_switch(self):
        doc = "| `EDEN_NX2_TRY_ATOMIC_RESERVE` | On; `0` disables | Reserve atomics. |\n"
        sources = {
            "src/common/diag_request.cpp":
                'std::string env_name{"EDEN_NX2_"};\n'
                "const char* value = std::getenv(env_name.c_str());\n",
            "src/video_core/renderer_vulkan/nvn/nvn_pipeline_state.cpp":
                'switches.atomic_reserve = Common::DiagRequest::TrySwitchEnabled('
                '"TRY_ATOMIC_RESERVE");\n',
        }
        self.assertNotIn("EDEN_NX2_TRY_ATOMIC_RESERVE", "".join(sources.values()))
        self.assertEqual(MODULE.check_env(MODULE.ENV_DOC, doc, sources, sources), [])

    def test_used_documented_variable_in_tool_passes(self):
        doc = "| `EGLANTINE_UI_EVIDENCE_DIR` | [qt-ui-verification](./developer/qt-ui-verification.mdx) |\n"
        sources = {}
        used = {
            "tools/verify_ui.py": 'OUT = os.environ.get("EGLANTINE_UI_EVIDENCE_DIR")\n',
        }
        self.assertEqual(MODULE.check_env(MODULE.ENV_DOC, doc, sources, used), [])


class AllowlistTest(unittest.TestCase):
    def test_stale_exception_is_reported(self):
        entries = [{
            "check": "paths",
            "file": "AGENTS.md",
            "value": "docs/gone.md",
            "reason": "once legitimate",
        }]
        remaining, stale = MODULE.apply_allowlist([], entries)
        self.assertEqual(remaining, [])
        self.assertEqual(stale, [0])

    def test_matching_exception_hides_problem(self):
        problem = MODULE.Problem("paths", "AGENTS.md", 3, "docs/gone.md", "missing")
        entries = [{
            "check": "paths",
            "file": "AGENTS.md",
            "value": "docs/gone.md",
            "reason": "once legitimate",
        }]
        remaining, stale = MODULE.apply_allowlist([problem], entries)
        self.assertEqual(remaining, [])
        self.assertEqual(stale, [])


class ShellSwitchTest(unittest.TestCase):
    def problems(self, script):
        return MODULE.check_env("docs/EnvFlags.mdx", "| `EDEN_SHELL_ONLY` |", {}, {"tools/run.sh": script})

    def test_switch_read_unquoted_by_a_script_is_in_use(self):
        self.assertEqual(self.problems('if [ -n "${EDEN_SHELL_ONLY:-}" ]; then'), [])

    def test_switch_no_script_reads_is_reported(self):
        self.assertEqual(len(self.problems("true")), 1)


if __name__ == "__main__":
    unittest.main()
