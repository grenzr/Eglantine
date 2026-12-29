#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

import contextlib
import importlib.util
import io
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time
import unittest

SCRIPT = Path(__file__).resolve().parent / "map-hook.py"
SPEC = importlib.util.spec_from_file_location("map_hook", SCRIPT)
MODULE = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(MODULE)

PRIMARY_MAP = ".claude/skills/verify-eglantine-nvn/features/emulated-gpu.md"
NVN_MAP = ".claude/skills/verify-eglantine-nvn/features/vulkan-replay-draws.md"

SECTION_NAMES = (
    "Texture Cache",
    "Texture Cache Exact",
    "Sparse Images",
    "Shader Lowering",
    "HLE IPC",
    "Section 6",
    "Section 7",
    "Section 8",
    "Section 9",
    "Section 10",
    "Section 11",
    "Section 12",
    "Section 13",
    "Section 14",
    "Section 15",
)

MAP_TEXT = """# Emulated GPU map

## Texture Cache
- Symptoms: black textures, flickering textures, wrong mipmaps
- Emulated: `src/video_core/texture_cache/*`
- NVN: `src/video_core/renderer_vulkan/nvn/nvn_resources.*`
- Contract: texture cache owns image views
- References: docs
- Debug: inspect texture cache draw
- Tests: `[texture]`, `src/tests/video_core/texture_cache.cpp`

## Texture Cache Exact
- Symptoms: exact texture failure
- Emulated: `src/video_core/texture_cache/texture_cache.cpp`
- NVN: `src/video_core/renderer_vulkan/nvn/nvn_resources.*`
- Contract: exact cache contract
- References: docs
- Debug: inspect exact texture cache
- Tests: `[texture]`, `src/tests/video_core/texture_cache.cpp`

## Sparse Images
- Symptoms: sparse image corruption, black screen, sparse page holes
- Emulated: `src/video_core/texture_cache/sparse_*`
- NVN: `src/video_core/renderer_vulkan/nvn/nvn_sparse.*`
- Contract: sparse pages own backing
- References: docs
- Debug: check sparse image backing
- Tests: `[sparse]`, `src/tests/nvn/sparse_layout.cpp`

## Shader Lowering
- Symptoms: shader compile failure, rejected shader
- Emulated: `src/shader_recompiler/*`
- NVN: `src/video_core/renderer_vulkan/nvn/nvn_program_map.*`
- Contract: lowering keeps semantics
- References: docs
- Debug: inspect lowered shader
- Tests: `[shader]`, `src/tests/nvn/shaders.cpp`

## HLE IPC
- Symptoms: ipc timeout, service crash
- Emulated: `src/core/hle/nvn/*`
- NVN: `src/core/hle/nvn/nvn_device.cpp`
- Contract: nvn service replies
- References: docs
- Debug: log nvn ipc
- Tests: `[hle]`, `src/tests/nvn/hle_core.cpp`

## Common Match
- Symptoms: common failure, shared fault
- Emulated: `src/video_core/common/*`
- NVN: `src/video_core/renderer_vulkan/nvn/nvn_resources.*`
- Contract: common contract
- References: docs
- Debug: inspect common
- Tests: `[common]`, `src/tests/video_core/common.cpp`

## Section 6
- Symptoms: symptom six
- Emulated: `src/video_core/feature6.*`
- NVN: `src/video_core/renderer_vulkan/nvn/nvn_resources.*`
- Contract: contract six
- References: docs
- Debug: debug six
- Tests: `[six]`, `src/tests/video_core/six.cpp`

## Section 7
- Symptoms: symptom seven
- Emulated: `src/video_core/feature7.*`
- NVN: `src/video_core/renderer_vulkan/nvn/nvn_resources.*`
- Contract: contract seven
- References: docs
- Debug: debug seven
- Tests: `[seven]`, `src/tests/video_core/seven.cpp`

## Section 8
- Symptoms: symptom eight
- Emulated: `src/video_core/feature8.*`
- NVN: `src/video_core/renderer_vulkan/nvn/nvn_resources.*`
- Contract: contract eight
- References: docs
- Debug: debug eight
- Tests: `[eight]`, `src/tests/video_core/eight.cpp`

## Section 9
- Symptoms: symptom nine
- Emulated: `src/video_core/feature9.*`
- NVN: `src/video_core/renderer_vulkan/nvn/nvn_resources.*`
- Contract: contract nine
- References: docs
- Debug: debug nine
- Tests: `[nine]`, `src/tests/video_core/nine.cpp`

## Section 10
- Symptoms: symptom ten
- Emulated: `src/video_core/feature10.*`
- NVN: `src/video_core/renderer_vulkan/nvn/nvn_resources.*`
- Contract: contract ten
- References: docs
- Debug: debug ten
- Tests: `[ten]`, `src/tests/video_core/ten.cpp`

## Section 11
- Symptoms: symptom eleven
- Emulated: `src/video_core/feature11.*`
- NVN: `src/video_core/renderer_vulkan/nvn/nvn_resources.*`
- Contract: contract eleven
- References: docs
- Debug: debug eleven
- Tests: `[eleven]`, `src/tests/video_core/eleven.cpp`

## Section 12
- Symptoms: symptom twelve
- Emulated: `src/video_core/feature12.*`
- NVN: `src/video_core/renderer_vulkan/nvn/nvn_resources.*`
- Contract: contract twelve
- References: docs
- Debug: debug twelve
- Tests: `[twelve]`, `src/tests/video_core/twelve.cpp`

## Section 13
- Symptoms: symptom thirteen
- Emulated: `src/video_core/feature13.*`
- NVN: `src/video_core/renderer_vulkan/nvn/nvn_resources.*`
- Contract: contract thirteen
- References: docs
- Debug: debug thirteen
- Tests: `[thirteen]`, `src/tests/video_core/thirteen.cpp`

## Section 14
- Symptoms: symptom fourteen
- Emulated: `src/video_core/feature14.*`
- NVN: `src/video_core/renderer_vulkan/nvn/nvn_resources.*`
- Contract: contract fourteen
- References: docs
- Debug: debug fourteen
- Tests: `[fourteen]`, `src/tests/video_core/fourteen.cpp`

## Section 15
- Symptoms: symptom fifteen
- Emulated: `src/video_core/feature15.*`
- NVN: `src/video_core/renderer_vulkan/nvn/nvn_resources.*`
- Contract: contract fifteen
- References: docs
- Debug: debug fifteen
- Tests: `[fifteen]`, `src/tests/video_core/fifteen.cpp`
"""

NVN_MAP_TEXT = """# Vulkan replay

## Draw replay
Draws use `src/video_core/renderer_vulkan/nvn/nvn_draw.cpp` and `nvn_draw*`.

## Present
Presents use `nvn_screenshot.*`.
"""


def load_script_text():
    return (
        "import importlib.util, json, sys\n"
        "from pathlib import Path\n"
        "spec = importlib.util.spec_from_file_location('map_hook', sys.argv[1])\n"
        "module = importlib.util.module_from_spec(spec)\n"
        "spec.loader.exec_module(module)\n"
        "module.ROOT = Path(sys.argv[2])\n"
        "event = json.loads(sys.argv[3])\n"
        "module.hook_event(event)\n"
        "sys.stdout.flush()\n"
    )


class MapHookTest(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.repo = Path(self.temporary.name) / "repo"
        self.repo.mkdir()
        self.old_root = MODULE.ROOT
        MODULE.ROOT = self.repo
        self.git("init", "-q", "-b", "main")
        self.git("config", "user.email", "test@example.com")
        self.git("config", "user.name", "Test")
        features = self.repo / ".claude/skills/verify-eglantine-nvn/features"
        features.mkdir(parents=True)
        (features / "emulated-gpu.md").write_text(MAP_TEXT, encoding="utf-8")
        (features / "vulkan-replay-draws.md").write_text(NVN_MAP_TEXT, encoding="utf-8")
        for relative in (
            "src/video_core/texture_cache/texture_cache.cpp",
            "src/video_core/texture_cache/sparse_image.cpp",
            "src/video_core/texture_cache/sparse_image.h",
            "src/video_core/texture_cache/other1.cpp",
            "src/video_core/texture_cache/other2.cpp",
            "src/video_core/common/x.cpp",
            "src/video_core/renderer_vulkan/nvn/nvn_draw.cpp",
            "src/video_core/renderer_vulkan/nvn/nvn_resources.cpp",
            "src/core/hle/nvn/nvn_device.cpp",
            "src/shader_recompiler/ir.cpp",
            "src/tests/video_core/texture_cache.cpp",
            "src/tests/nvn/sparse_layout.cpp",
        ):
            target = self.repo / relative
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_text("\n", encoding="utf-8")
        self.git("add", "-A")
        self.git("commit", "-q", "-m", "initial")

    def tearDown(self):
        MODULE.ROOT = self.old_root
        self.temporary.cleanup()

    def git(self, *arguments):
        result = subprocess.run(
            ["git", *arguments],
            cwd=str(self.repo),
            capture_output=True,
            text=True,
            env={**os.environ, "GIT_OPTIONAL_LOCKS": "0"},
        )
        self.assertEqual(result.returncode, 0, result.stderr)
        return result.stdout.strip()

    def run_event(self, event):
        stdout = io.StringIO()
        stderr = io.StringIO()
        with contextlib.redirect_stdout(stdout), contextlib.redirect_stderr(stderr):
            code = MODULE.hook_event(event)
        return code, stdout.getvalue(), stderr.getvalue()

    def read_event(self, path, session="s1", tool="Read"):
        return self.run_event({
            "session_id": session,
            "hook_event_name": "PreToolUse",
            "tool_name": tool,
            "tool_input": {"file_path": str(self.repo / path)},
        })

    def context_of(self, stdout):
        payload = json.loads(stdout)
        return payload["hookSpecificOutput"]["additionalContext"]

    def test_exact_file_preferred_over_glob(self):
        code, stdout, _ = self.read_event("src/video_core/texture_cache/texture_cache.cpp")
        self.assertEqual(code, 0)
        context = self.context_of(stdout)
        self.assertIn("Texture Cache Exact", context)
        self.assertLess(context.index("Texture Cache Exact"), context.index("## Texture Cache\n"))

    def test_shorter_glob_preferred_over_longer(self):
        code, stdout, _ = self.read_event("src/video_core/texture_cache/sparse_image.cpp")
        self.assertEqual(code, 0)
        context = self.context_of(stdout)
        self.assertIn("Sparse Images", context)
        self.assertLess(context.index("## Sparse Images"), context.index("## Texture Cache\n"))

    def test_section_shown_once_per_session(self):
        code, first, _ = self.read_event("src/video_core/texture_cache/sparse_image.cpp", session="s1")
        self.assertEqual(code, 0)
        self.assertIn("Sparse Images", self.context_of(first))
        code, second, _ = self.read_event("src/video_core/texture_cache/sparse_image.cpp", session="s1")
        self.assertEqual((code, second), (0, ""))
        code, other, _ = self.read_event("src/video_core/texture_cache/sparse_image.cpp", session="s2")
        self.assertEqual(code, 0)
        self.assertIn("Sparse Images", self.context_of(other))

    def test_maximum_two_sections_and_forty_lines(self):
        code, stdout, _ = self.read_event("src/video_core/common/x.cpp")
        self.assertEqual(code, 0)
        context = self.context_of(stdout)
        self.assertIn("Common Match", context)
        headings = [name for name in SECTION_NAMES if f"## {name}\n" in context]
        self.assertLessEqual(len(headings), 2)
        self.assertLessEqual(len(context.splitlines()), 40)

    def test_at_most_two_sections_per_call(self):
        text = "# map\n\n"
        for name in ("First Match", "Second Match", "Third Match"):
            text += (
                f"## {name}\n"
                f"- Symptoms: {name.lower()}\n"
                "- Emulated: `src/video_core/common/*`\n"
                f"- Debug: debug {name.lower()}\n\n"
            )
        (self.repo / PRIMARY_MAP).write_text(text, encoding="utf-8")
        code, stdout, _ = self.read_event("src/video_core/common/x.cpp", session="cap")
        self.assertEqual(code, 0)
        context = self.context_of(stdout)
        headings = [name for name in ("First Match", "Second Match", "Third Match")
                    if f"## {name}\n" in context]
        self.assertEqual(len(headings), 2)

    def test_long_section_truncated_to_forty_lines(self):
        text = "# map\n\n## Huge\n- Symptoms: huge failure\n- Emulated: `src/video_core/common/*`\n"
        text += "".join(f"- Note: filler line {index}\n" for index in range(60))
        (self.repo / PRIMARY_MAP).write_text(text, encoding="utf-8")
        code, stdout, _ = self.read_event("src/video_core/common/x.cpp", session="huge")
        self.assertEqual(code, 0)
        context = self.context_of(stdout)
        self.assertIn("Huge", context)
        self.assertLessEqual(len(context.splitlines()), 40)

    def test_bash_finds_src_paths(self):
        event = {
            "session_id": "s1",
            "hook_event_name": "PreToolUse",
            "tool_name": "Bash",
            "tool_input": {"command": "rg sparse src/video_core/texture_cache/sparse_image.cpp"},
        }
        code, stdout, _ = self.run_event(event)
        self.assertEqual(code, 0)
        self.assertIn("Sparse Images", self.context_of(stdout))
        event["session_id"] = "s2"
        event["tool_input"]["command"] = "git status"
        code, stdout, _ = self.run_event(event)
        self.assertEqual((code, stdout), (0, ""))

    def test_bash_finds_absolute_src_paths(self):
        absolute = str(self.repo / "src/video_core/texture_cache/sparse_image.h")
        event = {
            "session_id": "s1",
            "hook_event_name": "PreToolUse",
            "tool_name": "Bash",
            "tool_input": {"command": f"sed -n 1,40p {absolute}"},
        }
        code, stdout, _ = self.run_event(event)
        self.assertEqual(code, 0)
        self.assertIn("Sparse Images", self.context_of(stdout))

    def test_grep_and_glob_path_fields(self):
        for tool in ("Grep", "Glob"):
            event = {
                "session_id": f"g-{tool}",
                "hook_event_name": "PreToolUse",
                "tool_name": tool,
                "tool_input": {"path": str(self.repo / "src/video_core/texture_cache/sparse_image.cpp")},
            }
            code, stdout, _ = self.run_event(event)
            self.assertEqual(code, 0)
            self.assertIn("Sparse Images", self.context_of(stdout))

    def test_edit_and_write_file_paths(self):
        for tool in ("Edit", "Write"):
            event = {
                "session_id": f"e-{tool}",
                "hook_event_name": "PreToolUse",
                "tool_name": tool,
                "tool_input": {
                    "file_path": str(self.repo / "src/video_core/texture_cache/sparse_image.cpp"),
                    "old_string": "a",
                    "new_string": "b",
                },
            }
            code, stdout, _ = self.run_event(event)
            self.assertEqual(code, 0)
            self.assertIn("Sparse Images", self.context_of(stdout))

    def test_unmapped_gpu_file_warned_once_per_session(self):
        code, stdout, _ = self.read_event("src/video_core/unmapped/thing.cpp", session="s1")
        self.assertEqual(code, 0)
        context = self.context_of(stdout)
        self.assertIn("unmapped", context)
        self.assertIn("add it to the map", context)
        code, second, _ = self.read_event("src/video_core/unmapped/thing.cpp", session="s1")
        self.assertEqual((code, second), (0, ""))
        code, other, _ = self.read_event("src/video_core/unmapped/other.cpp", session="s1")
        self.assertEqual(code, 0)
        self.assertIn("unmapped", self.context_of(other))

    def test_non_gpu_path_is_ignored(self):
        code, stdout, _ = self.read_event("src/common/thing.cpp")
        self.assertEqual((code, stdout), (0, ""))

    def test_open_todos_of_the_module_are_shown_once(self):
        module = self.repo / "src" / "yuzu"
        module.mkdir(parents=True, exist_ok=True)
        (module / "window.cpp").write_text("", encoding="utf-8")
        (self.repo / "tools").mkdir(exist_ok=True)
        (self.repo / "tools" / "todo.py").write_bytes((SCRIPT.parent / "todo.py").read_bytes())
        items = [f"(B) 2026-12-27 Item {number} id:yuzu-{number}" for number in range(1, 5)]
        items[0] = "(A) 2026-12-27 " + "long " * 80 + "id:yuzu-1"
        items.append("x 2026-12-27 Finished id:yuzu-5")
        (module / "todo.txt").write_text("\n".join(items) + "\n", encoding="utf-8")
        context = self.context_of(self.read_event("src/yuzu/window.cpp")[1])
        self.assertIn("Open to-dos for this module", context)
        self.assertIn("... id:yuzu-1", context)
        self.assertIn("Item 3", context)
        self.assertIn("and 1 more", context)
        self.assertNotIn("Finished", context)
        self.assertEqual(self.read_event("src/yuzu/window.cpp")[1], "")

    def test_nvn_map_fallback_shows_path_and_nearest_heading(self):
        code, stdout, _ = self.read_event(
            "src/video_core/renderer_vulkan/nvn/nvn_draw.cpp", session="nvn")
        self.assertEqual(code, 0)
        context = self.context_of(stdout)
        self.assertIn("vulkan-replay-draws.md", context)
        self.assertIn("Draw replay", context)
        self.assertNotIn("unmapped", context)
        code, second, _ = self.read_event(
            "src/video_core/renderer_vulkan/nvn/nvn_draw.cpp", session="nvn")
        self.assertEqual((code, second), (0, ""))

    def test_session_start_reset_sources(self):
        for source in ("compact", "resume", "clear"):
            session = f"reset-{source}"
            _, first, _ = self.read_event(
                "src/video_core/texture_cache/sparse_image.cpp", session=session)
            self.assertTrue(first)
            _, second, _ = self.read_event(
                "src/video_core/texture_cache/sparse_image.cpp", session=session)
            self.assertEqual(second, "")
            code, stdout, _ = self.run_event({
                "session_id": session,
                "hook_event_name": "SessionStart",
                "source": source,
            })
            self.assertEqual((code, stdout), (0, ""))
            _, third, _ = self.read_event(
                "src/video_core/texture_cache/sparse_image.cpp", session=session)
            self.assertTrue(third)
            self.assertIn("Sparse Images", self.context_of(third))

    def test_session_start_startup_keeps_shown_state(self):
        self.read_event("src/video_core/texture_cache/sparse_image.cpp", session="s1")
        self.run_event({"session_id": "s1", "hook_event_name": "SessionStart", "source": "startup"})
        _, second, _ = self.read_event("src/video_core/texture_cache/sparse_image.cpp", session="s1")
        self.assertEqual(second, "")

    def test_state_lives_in_git_dir_and_prunes_old_files(self):
        directory = MODULE.state_directory()
        self.assertIsNotNone(directory)
        self.assertEqual(directory.name, "eglantine-map-hook")
        self.assertIn(".git", directory.parts)
        directory.mkdir(parents=True, exist_ok=True)
        stale = directory / "stale.json"
        stale.write_text("{}", encoding="utf-8")
        old = time.time() - 15 * 24 * 60 * 60
        os.utime(stale, (old, old))
        self.read_event("src/video_core/texture_cache/sparse_image.cpp", session="s1")
        self.assertFalse(stale.exists())
        state_path = MODULE.state_file("s1")
        self.assertTrue(state_path.is_file())
        payload = json.loads(state_path.read_text(encoding="utf-8"))
        self.assertIsInstance(payload, dict)
        self.assertIn("Sparse Images", payload.get("shown", []))
        self.assertEqual(list(directory.glob("*.tmp")), [])

    def test_corrupt_state_is_treated_as_empty(self):
        directory = MODULE.state_directory()
        directory.mkdir(parents=True, exist_ok=True)
        MODULE.state_file("s1").write_text("{broken", encoding="utf-8")
        code, stdout, _ = self.read_event(
            "src/video_core/texture_cache/sparse_image.cpp", session="s1")
        self.assertEqual(code, 0)
        self.assertIn("Sparse Images", self.context_of(stdout))

    def test_malformed_input_exits_zero_without_stdout(self):
        for payload in ("", "{", "null", "[]", json.dumps({"hook_event_name": "PreToolUse"}),
                        json.dumps({"hook_event_name": "PreToolUse", "tool_name": "Read",
                                    "tool_input": {"file_path": 12}})):
            result = subprocess.run(
                [sys.executable, "-I", str(SCRIPT), "hook"],
                input=payload,
                capture_output=True,
                text=True,
            )
            self.assertEqual(result.returncode, 0)
            self.assertEqual(result.stdout, "")

    def test_missing_map_is_silent(self):
        (self.repo / PRIMARY_MAP).unlink()
        code, stdout, _ = self.read_event("src/video_core/texture_cache/sparse_image.cpp")
        self.assertEqual((code, stdout), (0, ""))
        code, stdout, _ = self.run_event({
            "session_id": "s1",
            "hook_event_name": "UserPromptSubmit",
            "prompt": "black textures wrong mipmaps",
        })
        self.assertEqual((code, stdout), (0, ""))

    def test_delegate_adds_fixed_lines_and_sections_without_touching_other_fields(self):
        original = {
            "task": "Fix sparse image corruption in src/video_core/texture_cache/sparse_image.cpp",
            "agent": "general",
            "model": "deepseek-v4.1-flash",
            "metadata": {"nested": [1, 2, 3]},
        }
        event = {
            "session_id": "s1",
            "hook_event_name": "PreToolUse",
            "tool_name": "mcp__t3-code__delegate_task",
            "tool_input": original,
        }
        code, stdout, _ = self.run_event(event)
        self.assertEqual(code, 0)
        payload = json.loads(stdout)
        self.assertNotIn("permissionDecision", json.dumps(payload))
        output = payload["hookSpecificOutput"]
        self.assertEqual(output["hookEventName"], "PreToolUse")
        updated = output["updatedInput"]
        self.assertEqual(set(updated), set(original))
        for key in original:
            if key != "task":
                self.assertEqual(updated[key], original[key])
        task = updated["task"]
        self.assertTrue(task.startswith(original["task"]))
        self.assertIn("Added by tools/map-hook.py", task)
        self.assertIn("map before searching", task.lower())
        self.assertIn("NVN is the reference when it is right and the emulated GPU is wrong", task)
        self.assertIn("python3 -I tools/agent-guard.py check", task)
        self.assertIn("Do not commit, push, or create worktrees.", task)
        self.assertIn("Sparse Images", task)
        code, second, _ = self.run_event({
            "session_id": "s1",
            "hook_event_name": "PreToolUse",
            "tool_name": "mcp__t3-code__delegate_task",
            "tool_input": updated,
        })
        self.assertEqual((code, second), (0, ""))

    def test_delegate_fixed_lines_without_section_matches(self):
        event = {
            "session_id": "s1",
            "hook_event_name": "PreToolUse",
            "tool_name": "mcp__t3-code__delegate_task",
            "tool_input": {"task": "Check Eglantine docs for typos", "agent": "docs"},
        }
        code, stdout, _ = self.run_event(event)
        self.assertEqual(code, 0)
        updated = json.loads(stdout)["hookSpecificOutput"]["updatedInput"]
        self.assertEqual(updated["agent"], "docs")
        self.assertIn("Added by tools/map-hook.py", updated["task"])
        self.assertIn("python3 -I tools/agent-guard.py check", updated["task"])
        self.assertNotIn("## Sparse Images", updated["task"])
        code, stdout, _ = self.run_event({
            "session_id": "s1",
            "hook_event_name": "PreToolUse",
            "tool_name": "mcp__t3-code__delegate_task",
            "tool_input": {"task": "Write a haiku about rain"},
        })
        self.assertEqual((code, stdout), (0, ""))

    def test_delegate_limits_to_three_sections(self):
        task = (
            "Touch src/video_core/texture_cache/texture_cache.cpp, "
            "src/video_core/texture_cache/sparse_image.cpp, "
            "src/video_core/feature6.cpp, src/video_core/feature7.cpp and "
            "src/shader_recompiler/ir.cpp."
        )
        event = {
            "session_id": "s1",
            "hook_event_name": "PreToolUse",
            "tool_name": "mcp__t3-code__delegate_task",
            "tool_input": {"task": task},
        }
        code, stdout, _ = self.run_event(event)
        self.assertEqual(code, 0)
        updated = json.loads(stdout)["hookSpecificOutput"]["updatedInput"]
        present = [name for name in SECTION_NAMES if f"## {name}\n" in updated["task"]]
        self.assertGreaterEqual(len(present), 1)
        self.assertLessEqual(len(present), 3)

    def test_user_prompt_needs_two_word_hits_or_one_phrase(self):
        event = {
            "session_id": "p1",
            "hook_event_name": "UserPromptSubmit",
            "prompt": "textures",
        }
        code, stdout, _ = self.run_event(event)
        self.assertEqual((code, stdout), (0, ""))
        event["prompt"] = "I see black textures and wrong mipmaps"
        code, stdout, _ = self.run_event(event)
        self.assertEqual(code, 0)
        context = self.context_of(stdout)
        self.assertIn("Texture Cache", context)
        self.assertIn("emulated-gpu.md", context)
        self.assertIn("inspect texture cache draw", context)
        self.assertNotIn("Contract:", context)
        self.assertNotIn("Symptoms:", context)
        code, second, _ = self.run_event(event)
        self.assertEqual((code, second), (0, ""))
        event["session_id"] = "p2"
        event["prompt"] = "black screen"
        code, stdout, _ = self.run_event(event)
        self.assertEqual(code, 0)
        context = self.context_of(stdout)
        self.assertIn("Sparse Images", context)
        self.assertIn("check sparse image backing", context)

    def test_broad_folder_shows_nothing(self):
        self.assertIsNone(self.output({
            "session_id": "broad", "hook_event_name": "PreToolUse", "tool_name": "Bash",
            "tool_input": {"command": "grep -rn needle src/video_core/"}}))

    def test_generic_words_and_helper_reports_do_not_match(self):
        def matches(text):
            return self.output({
                "session_id": text, "hook_event_name": "UserPromptSubmit", "prompt": text})

        self.assertFalse(matches("the wrong button is black"))
        self.assertFalse(matches('Delegated task "A" [completed]: sparse image corruption'))
        self.assertTrue(matches("sparse image corruption"))
        updated = self.output({
            "session_id": "d", "hook_event_name": "PreToolUse",
            "tool_name": "mcp__t3-code__delegate_task",
            "tool_input": {"task": "Improve the texture docs in this repo"},
        })["hookSpecificOutput"]["updatedInput"]["task"]
        self.assertNotIn("GPU map section", updated)

    def output(self, event):
        code, stdout, _ = self.run_event(event)
        self.assertEqual(code, 0)
        return json.loads(stdout) if stdout.strip() else None

    def test_user_prompt_limits_to_two_sections(self):
        event = {
            "session_id": "p3",
            "hook_event_name": "UserPromptSubmit",
            "prompt": "black textures wrong mipmaps and sparse image corruption",
        }
        code, stdout, _ = self.run_event(event)
        self.assertEqual(code, 0)
        context = self.context_of(stdout)
        titles = [name for name in SECTION_NAMES if name in context]
        self.assertLessEqual(len(titles), 2)
        self.assertGreaterEqual(len(titles), 2)

    def test_cli_show_path_and_words(self):
        stdout = io.StringIO()
        with contextlib.redirect_stdout(stdout):
            code = MODULE.main(["show", "src/video_core/texture_cache/sparse_image.cpp"])
        self.assertEqual(code, 0)
        self.assertIn("Sparse Images", stdout.getvalue())
        self.assertIn("Contract: sparse pages own backing", stdout.getvalue())
        stdout = io.StringIO()
        with contextlib.redirect_stdout(stdout):
            code = MODULE.main(["show", "black", "screen"])
        self.assertEqual(code, 0)
        self.assertIn("Sparse Images", stdout.getvalue())

    def test_hook_returns_no_permission_decision(self):
        code, stdout, _ = self.read_event("src/video_core/texture_cache/sparse_image.cpp")
        self.assertEqual(code, 0)
        payload = json.loads(stdout)
        self.assertNotIn("permissionDecision", json.dumps(payload))
        self.assertNotIn("decision", payload)

    def test_concurrent_hooks_show_section_only_once(self):
        if os.name != "posix":
            self.skipTest("uses flock")
        text = load_script_text()
        event = {
            "session_id": "race",
            "hook_event_name": "PreToolUse",
            "tool_name": "Read",
            "tool_input": {"file_path": str(self.repo / "src/video_core/texture_cache/sparse_image.cpp")},
        }
        processes = []
        for _ in range(6):
            processes.append(subprocess.Popen(
                [sys.executable, "-I", "-c", text, str(SCRIPT), str(self.repo), json.dumps(event)],
                stdout=subprocess.PIPE,
                stderr=subprocess.PIPE,
                text=True,
            ))
        outputs = []
        for process in processes:
            out, err = process.communicate(timeout=20)
            self.assertEqual(process.returncode, 0, err)
            outputs.append(out)
        nonempty = [output for output in outputs if output.strip()]
        self.assertEqual(len(nonempty), 1, outputs)
        self.assertIn("Sparse Images", self.context_of(nonempty[0]))
        payload = json.loads(MODULE.state_file("race").read_text(encoding="utf-8"))
        self.assertIn("Sparse Images", payload["shown"])

    def test_timing_under_200ms_with_15_sections(self):
        text = load_script_text()
        event = {
            "session_id": "fast",
            "hook_event_name": "PreToolUse",
            "tool_name": "Read",
            "tool_input": {"file_path": str(self.repo / "src/video_core/texture_cache/sparse_image.cpp")},
        }
        best = None
        for index in range(3):
            event["session_id"] = f"fast-{index}"
            began = time.monotonic()
            result = subprocess.run(
                [sys.executable, "-I", "-c", text, str(SCRIPT), str(self.repo), json.dumps(event)],
                capture_output=True,
                text=True,
            )
            elapsed = time.monotonic() - began
            self.assertEqual(result.returncode, 0, result.stderr)
            self.assertIn("Sparse Images", result.stdout)
            best = elapsed if best is None else min(best, elapsed)
        self.assertLess(best, 0.2)



class MapHookModulesTest(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.repo = Path(self.temporary.name) / "repo"
        self.repo.mkdir()
        self.old_root = MODULE.ROOT
        MODULE.ROOT = self.repo
        self.git("init", "-q", "-b", "main")
        features = self.repo / ".claude/skills/verify-eglantine-nvn/features"
        features.mkdir(parents=True)
        (features / "emulated-gpu.md").write_text(
            "# map\n\n## Texture Cache\n- Symptoms: texture cache\n"
            "- Emulated: `src/video_core/texture_cache/*`\n", encoding="utf-8")
        tools = self.repo / "tools"
        tools.mkdir()
        for name in ("todo.py", "modules.py"):
            (tools / name).write_bytes((SCRIPT.parent / name).read_bytes())
        (tools / "modules.json").write_text(json.dumps([
            {"name": "gpu", "title": "GPU", "home": "src/gpu", "paths": ["src/gpu"]},
            {"name": "tooling", "title": "Tools", "home": "tools", "paths": ["tools"]},
        ], indent=2) + "\n", encoding="utf-8")
        for relative in ("src/gpu/file.cpp", "src/gpu/other.cpp", "src/common/thing.cpp",
                         "tools/helper.py"):
            target = self.repo / relative
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_text("\n", encoding="utf-8")

    def tearDown(self):
        MODULE.ROOT = self.old_root
        self.temporary.cleanup()

    def git(self, *arguments):
        result = subprocess.run(
            ["git", *arguments], cwd=str(self.repo), capture_output=True, text=True,
            env={**os.environ, "GIT_OPTIONAL_LOCKS": "0"})
        self.assertEqual(result.returncode, 0, result.stderr)
        return result.stdout.strip()

    def run_event(self, event):
        stdout = io.StringIO()
        stderr = io.StringIO()
        with contextlib.redirect_stdout(stdout), contextlib.redirect_stderr(stderr):
            code = MODULE.hook_event(event)
        return code, stdout.getvalue(), stderr.getvalue()

    def read_event(self, path, session="s1", tool="Read"):
        return self.run_event({
            "session_id": session,
            "hook_event_name": "PreToolUse",
            "tool_name": tool,
            "tool_input": {"file_path": str(self.repo / path)},
        })

    def context_of(self, stdout):
        return json.loads(stdout)["hookSpecificOutput"]["additionalContext"]

    def test_todos_use_module_ranking_and_show_more_count_command(self):
        (self.repo / "src/gpu/todo.txt").write_text("\n".join([
            "(C) 2026-12-27 Exact path at:src/gpu/file.cpp id:gpu-1",
            "(B) 2026-12-27 Folder path at:src/gpu id:gpu-2",
            "(A) 2026-12-27 Mentions src/gpu/file.cpp:17 id:gpu-3",
            "(B) 2026-12-27 Generic b id:gpu-4",
            "(A) 2026-12-27 Generic a id:gpu-5",
            "x 2026-12-27 Done id:gpu-6",
        ]) + "\n", encoding="utf-8")
        code, stdout, _ = self.read_event("src/gpu/file.cpp")
        self.assertEqual(code, 0)
        context = self.context_of(stdout)
        self.assertIn("Open to-dos for this module", context)
        self.assertLess(context.index("Exact path"), context.index("Folder path"))
        self.assertLess(context.index("Folder path"), context.index("Mentions src/gpu"))
        self.assertIn("id:gpu-1", context)
        self.assertIn("id:gpu-2", context)
        self.assertIn("id:gpu-3", context)
        self.assertNotIn("Generic", context)
        self.assertNotIn("Done", context)
        self.assertIn("and 2 more", context)
        self.assertIn("todo.py list --module gpu", context)
        code, second, _ = self.read_event("src/gpu/file.cpp")
        self.assertEqual((code, second), (0, ""))

    def test_todos_shown_for_non_src_module_path_and_bash(self):
        (self.repo / "tools/todo.txt").write_text(
            "(A) 2026-12-27 Tool item id:tools-1\n", encoding="utf-8")
        code, stdout, _ = self.read_event("tools/helper.py", session="tools")
        self.assertEqual(code, 0)
        context = self.context_of(stdout)
        self.assertIn("Tool item", context)
        self.assertIn("id:tools-1", context)
        event = {
            "session_id": "bash-tools",
            "hook_event_name": "PreToolUse",
            "tool_name": "Bash",
            "tool_input": {"command": "python3 -I tools/todo.py list"},
        }
        code, stdout, _ = self.run_event(event)
        self.assertEqual(code, 0)
        self.assertIn("Tool item", self.context_of(stdout))

    def test_root_only_items_shown_for_root_path(self):
        (self.repo / "todo.txt").write_text("\n".join([
            "(A) 2026-12-27 Root issue at:src/common/thing.cpp id:root-1",
            "(B) 2026-12-27 Root two id:root-2",
            "(B) 2026-12-27 Root three id:root-3",
            "(C) 2026-12-27 Root four id:root-4",
        ]) + "\n", encoding="utf-8")
        (self.repo / "src/gpu/todo.txt").write_text(
            "(A) 2026-12-27 Module issue id:gpu-1\n", encoding="utf-8")
        code, stdout, _ = self.read_event("src/common/thing.cpp", session="root")
        self.assertEqual(code, 0)
        context = self.context_of(stdout)
        self.assertIn("Root issue", context)
        self.assertIn("id:root-1", context)
        self.assertNotIn("Module issue", context)
        self.assertIn("and 1 more", context)
        self.assertIn("todo.py list --module root", context)

if __name__ == "__main__":
    unittest.main()
