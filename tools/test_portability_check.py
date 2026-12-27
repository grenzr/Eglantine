#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

import contextlib
import importlib.util
import io
import json
import os
import stat
import sys
import tempfile
import unittest
from pathlib import Path
from unittest import mock

SPEC = importlib.util.spec_from_file_location(
    "portability_check", Path(__file__).resolve().parent / "portability-check.py")
MODULE = importlib.util.module_from_spec(SPEC)
sys.modules[SPEC.name] = MODULE
SPEC.loader.exec_module(MODULE)

ROOT = MODULE.ROOT


def entry(command, file="src/a.cpp", directory="/build"):
    return {"command": command, "file": file, "directory": directory}


def make_splat(root):
    for part in ("crt/include", "sdk/include/ucrt", "sdk/include/shared", "sdk/include/um"):
        (Path(root) / part).mkdir(parents=True)


class CommandTest(unittest.TestCase):
    def test_default_base_prefers_upstream_branch(self):
        class Result:
            def __init__(self, returncode, stdout=""):
                self.returncode = returncode
                self.stdout = stdout

        probed = []

        def fake_git(*args, check=True):
            if args[:2] == ("rev-parse", "--abbrev-ref"):
                return Result(0, "origin/topic\n")
            if args[:3] == ("rev-parse", "--verify", "--quiet"):
                probed.append(args[3])
                return Result(0, "abc\n")
            return Result(1, "")

        with mock.patch.object(MODULE, "git", side_effect=fake_git):
            self.assertEqual(MODULE.default_base(), "origin/topic")
        self.assertEqual(probed, ["origin/topic^{commit}"])

    def test_strip_launchers(self):
        self.assertEqual(
            MODULE.strip_launchers(["ccache", "/usr/bin/clang++", "-c", "a.cpp"]),
            ["/usr/bin/clang++", "-c", "a.cpp"])
        self.assertEqual(
            MODULE.strip_launchers(["cmake", "-E", "env", "A=1", "B=2", "sccache", "clang++", "a.cpp"]),
            ["clang++", "a.cpp"])
        self.assertEqual(MODULE.strip_launchers(["env", "X=y", "clang++", "a.cpp"]),
                         ["clang++", "a.cpp"])

    def test_clean_command_replaces_source_and_drops_outputs(self):
        command = ("/usr/bin/ccache /usr/bin/clang++ -DVALUE=1 -o /tmp/a.o -MD -MF /tmp/a.d "
                   "-MT a.o -include-pch /tmp/a.pch -Xclang -include-pch -Xclang /tmp/b.pch "
                   "-c /repo/src/a.cpp")
        args = MODULE.clean_command(entry(command, file="/repo/src/a.cpp", directory="/repo"), "/tmp/standin.cpp")
        self.assertEqual(args[0], "/usr/bin/clang++")
        self.assertIn("/tmp/standin.cpp", args)
        self.assertNotIn("/repo/src/a.cpp", args)
        for dropped in ("-c", "-o", "/tmp/a.o", "-MD", "-MF", "-MT", "-include-pch", "/tmp/a.pch",
                        "-include-pch", "/tmp/b.pch"):
            self.assertNotIn(dropped, args)
        self.assertIn("-DVALUE=1", args)

    def test_host_command_strict_flags(self):
        args = MODULE.host_command(
            entry("/usr/bin/clang++ -Wno-shadow -Wno-error=unused-function -c /repo/src/a.cpp",
                  file="/repo/src/a.cpp", directory="/repo"),
            "/repo/src/a.cpp")
        self.assertIn("-fsyntax-only", args)
        self.assertIn("-fno-color-diagnostics", args)
        self.assertIn("-Wshadow", args)
        self.assertIn("-Werror=shadow", args)
        self.assertIn("-Werror=unused-function", args)
        self.assertNotIn("-Werror=unused", args)
        self.assertGreater(args.index("-Werror=shadow"), args.index("-Wno-shadow"))

    def test_cmake_settings_come_from_cmake_files(self):
        errors, relaxed, shadow = MODULE.cmake_warning_settings(ROOT)
        self.assertIn("shadow", errors)
        self.assertIn("unused", errors)
        self.assertIn("unused-function", relaxed)
        self.assertIn("-Wshadow", shadow)
        flags = MODULE.strict_flags(ROOT)
        self.assertIn("-Werror=shadow", flags)
        self.assertIn("-Werror=unused-function", flags)

    def test_cmake_settings_custom_tree(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            (root / "src").mkdir()
            (root / "CMakeModules").mkdir()
            (root / "src/CMakeLists.txt").write_text(
                "-Werror=shadow -Werror=sample -Wno-error=unused-function\n")
            (root / "CMakeModules/ClangCompiler.cmake").write_text(
                "-Wno-error=unused -Wshadow-uncaptured-local\n")
            errors, relaxed, shadow = MODULE.cmake_warning_settings(root)
            self.assertEqual(errors, ["shadow", "sample"])
            self.assertEqual(relaxed, ["unused-function", "unused"])
            self.assertIn("-Wshadow-uncaptured-local", shadow)
            flags = MODULE.strict_flags(root)
            self.assertNotIn("-Werror=shadow-uncaptured-local", flags)
            self.assertIn("-Werror=unused-function", flags)

    def test_windows_command_translates_defines_and_flags(self):
        with tempfile.TemporaryDirectory() as folder:
            sdk = Path(folder) / "splat"
            for part in ("crt/include", "sdk/include/ucrt", "sdk/include/shared", "sdk/include/um"):
                (sdk / part).mkdir(parents=True)
            source = Path(folder) / "a.cpp"
            command = (f"/usr/bin/clang++ -D_FILE_OFFSET_BITS=64 -DHAS_OPENGL -DFMT_SHARED "
                       f"-DARCHITECTURE_x86_64=1 -mtls-dialect=gnu2 -march=x86-64 -mcx16 "
                       f"-isystem /opt/host/include -I {ROOT}/src -c /repo/src/a.cpp")
            args = MODULE.windows_command(
                entry(command, file="/repo/src/a.cpp", directory="/repo"), source, ROOT, sdk)
            self.assertEqual(args[0], "/usr/bin/clang++")
            self.assertIn("--target=x86_64-pc-windows-msvc", args)
            self.assertIn("-D_WIN32_WINNT=0x0A00", args)
            self.assertIn("-DUNICODE", args)
            self.assertIn("-DNOMINMAX", args)
            self.assertIn("-DARCHITECTURE_x86_64=1", args)
            for gone in ("-D_FILE_OFFSET_BITS=64", "-DHAS_OPENGL", "-DFMT_SHARED",
                         "-mtls-dialect=gnu2", "-march=x86-64", "/opt/host/include"):
                self.assertNotIn(gone, args)
            self.assertIn(str(sdk / "crt/include"), args)
            self.assertIn(str(sdk / "sdk/include/ucrt"), args)
            self.assertIn("-fsyntax-only", args)
            self.assertIn("-Werror=shadow", args)
            self.assertIn(str(source), args)

    def test_android_command_translates_defines_and_flags(self):
        with tempfile.TemporaryDirectory() as folder:
            source = Path(folder) / "a.cpp"
            toolchain = {"clang": "/ndk/bin/clang++", "sysroot": "/ndk/sysroot"}
            command = (f"/usr/bin/clang++ -D_FILE_OFFSET_BITS=64 -DHAS_OPENGL -DARCHITECTURE_x86_64=1 "
                       f"-mtls-dialect=gnu2 -mcx16 -march=x86-64 -isystem /opt/host/include "
                       f"-I{ROOT}/src -c /repo/src/a.cpp")
            args = MODULE.android_command(
                entry(command, file="/repo/src/a.cpp", directory="/repo"), source, ROOT, toolchain)
            self.assertEqual(args[0], "/ndk/bin/clang++")
            self.assertIn("--target=aarch64-none-linux-android33", args)
            self.assertIn("--sysroot=/ndk/sysroot", args)
            self.assertIn("-DARCHITECTURE_arm64=1", args)
            self.assertIn("-DHAS_NCE=1", args)
            self.assertIn("-DANDROID", args)
            self.assertNotIn("-DARCHITECTURE_x86_64=1", args)
            self.assertNotIn("-DHAS_OPENGL", args)
            self.assertNotIn("-mcx16", args)
            self.assertNotIn("/opt/host/include", args)
            self.assertIn("-fsyntax-only", args)
            self.assertIn("-Werror=shadow", args)
            self.assertIn(str(source), args)

    def test_libcxx_command_adds_stdlib(self):
        args = MODULE.libcxx_command(
            entry("/usr/bin/clang++ -c /repo/src/a.cpp", file="/repo/src/a.cpp", directory="/repo"),
            "/repo/src/a.cpp")
        self.assertIn("-stdlib=libc++", args)
        self.assertLess(args.index("-stdlib=libc++"), args.index("-fsyntax-only"))


class ToolchainTest(unittest.TestCase):
    def test_winsdk_toolchain_requires_layout(self):
        sdk, issue = MODULE.winsdk_toolchain({})
        self.assertIsNone(sdk)
        self.assertIn("xwin", issue)
        with tempfile.TemporaryDirectory() as folder:
            sdk, issue = MODULE.winsdk_toolchain({"EGLANTINE_WINSDK_DIR": folder})
            self.assertIsNone(sdk)
            self.assertIn("not an xwin splat", issue)
            for part in ("crt/include", "sdk/include/ucrt", "sdk/include/shared", "sdk/include/um"):
                (Path(folder) / part).mkdir(parents=True)
            sdk, issue = MODULE.winsdk_toolchain({"EGLANTINE_WINSDK_DIR": folder})
            self.assertIsNone(issue)
            self.assertEqual(sdk, Path(folder))

    def test_winsdk_default_home_and_explicit_override(self):
        with tempfile.TemporaryDirectory() as folder:
            home = Path(folder)
            sdk_path = home / ".local/share/eglantine-winsdk"
            sdk, issue = MODULE.winsdk_toolchain({"HOME": folder})
            self.assertIsNone(sdk)
            self.assertIn("EGLANTINE_WINSDK_DIR", issue)
            self.assertIn("eglantine-winsdk", issue)
            make_splat(sdk_path)
            sdk, issue = MODULE.winsdk_toolchain({"HOME": folder})
            self.assertIsNone(issue)
            self.assertEqual(sdk, sdk_path)
            sdk, issue = MODULE.winsdk_toolchain(
                {"HOME": folder, "EGLANTINE_WINSDK_DIR": ""})
            self.assertIsNone(issue)
            self.assertEqual(sdk, sdk_path)
            explicit = home / "explicit"
            make_splat(explicit)
            sdk, issue = MODULE.winsdk_toolchain(
                {"HOME": folder, "EGLANTINE_WINSDK_DIR": str(explicit)})
            self.assertIsNone(issue)
            self.assertEqual(sdk, explicit)

    def test_winsdk_invalid_explicit_does_not_fall_back(self):
        with tempfile.TemporaryDirectory() as folder:
            home = Path(folder)
            make_splat(home / ".local/share/eglantine-winsdk")
            missing = str(home / "missing")
            sdk, issue = MODULE.winsdk_toolchain(
                {"HOME": folder, "EGLANTINE_WINSDK_DIR": missing})
            self.assertIsNone(sdk)
            self.assertIn("not an xwin splat", issue)
            self.assertIn(f"EGLANTINE_WINSDK_DIR={missing}", issue)
            existing = home / "invalid"
            existing.mkdir()
            sdk, issue = MODULE.winsdk_toolchain(
                {"HOME": folder, "EGLANTINE_WINSDK_DIR": str(existing)})
            self.assertIsNone(sdk)
            self.assertIn("not an xwin splat", issue)

    def test_winsdk_invalid_default_is_not_used(self):
        with tempfile.TemporaryDirectory() as folder:
            home = Path(folder)
            (home / ".local/share/eglantine-winsdk").mkdir(parents=True)
            sdk, issue = MODULE.winsdk_toolchain({"HOME": folder})
            self.assertIsNone(sdk)
            self.assertIn("not an xwin splat", issue)
            self.assertIn("EGLANTINE_WINSDK_DIR", issue)

    def test_ndk_toolchain_fake(self):
        toolchain, issue = MODULE.ndk_toolchain({})
        self.assertIsNone(toolchain)
        self.assertIn("Android NDK", issue)
        with tempfile.TemporaryDirectory() as folder:
            for version in ("27.0.1", "28.2.13676358"):
                base = Path(folder) / "ndk" / version / "toolchains/llvm/prebuilt/linux-x86_64"
                (base / "bin").mkdir(parents=True)
                (base / "bin/clang++").write_text("#!/bin/sh\nexit 0\n")
                (base / "sysroot").mkdir()
            toolchain, issue = MODULE.ndk_toolchain({"ANDROID_HOME": folder})
            self.assertIsNone(issue)
            self.assertIn("28.2.13676358", toolchain["clang"])
            self.assertIn("28.2.13676358", toolchain["sysroot"])
            toolchain, issue = MODULE.ndk_toolchain(
                {"ANDROID_NDK_HOME": str(Path(folder) / "ndk/27.0.1")})
            self.assertIsNone(issue)
            self.assertIn("27.0.1", toolchain["clang"])
            bad, issue = MODULE.ndk_toolchain({"ANDROID_NDK_HOME": folder + "/missing"})
            self.assertIsNone(bad)
            self.assertIn("clang++", issue)

    @unittest.skipUnless(os.name == "posix", "uses an executable shell script")
    def test_libcxx_probe_fake_compiler(self):
        with tempfile.TemporaryDirectory() as folder:
            good = Path(folder) / "clang-good"
            good.write_text("#!/bin/sh\nexit 0\n")
            good.chmod(good.stat().st_mode | stat.S_IEXEC)
            bad = Path(folder) / "clang-bad"
            bad.write_text("#!/bin/sh\nexit 1\n")
            bad.chmod(bad.stat().st_mode | stat.S_IEXEC)
            self.assertIsNone(MODULE.libcxx_toolchain_issue(str(good)))
            issue = MODULE.libcxx_toolchain_issue(str(bad))
            self.assertIn("libc++", issue)

    def test_missing_toolchain_not_reported_as_checked(self):
        issue = MODULE.toolchain_issue(
            "windows", ROOT,
            {Path("/repo/a.cpp"): entry("/usr/bin/clang++ -c /repo/a.cpp")}, {})
        self.assertIn("xwin", issue)
        with tempfile.TemporaryDirectory() as folder:
            good = Path(folder) / "clang++"
            good.write_text("#!/bin/sh\nexit 0\n")
            good.chmod(good.stat().st_mode | stat.S_IEXEC)
            entries = {Path("/repo/a.cpp"): entry(f"{good} -c /repo/a.cpp")}
            self.assertIsNone(MODULE.toolchain_issue("host", ROOT, entries, {}))
            self.assertIn("compile_commands.json", MODULE.toolchain_issue("host", ROOT, None, {}))


class TextualTest(unittest.TestCase):
    def test_atomic_ref_flagged_with_platform_and_fix(self):
        lines = ["int before;", "std::atomic_ref{u32_value}.store(1);"]
        findings = MODULE.textual_findings("src/a.cpp", [(2, lines[1])], lines)
        self.assertEqual(len(findings), 1)
        self.assertEqual(findings[0].platform, "android")
        self.assertIn("__cpp_lib_atomic_ref", findings[0].message)
        self.assertIn("NDK", findings[0].message)

    def test_atomic_ref_guard_is_respected(self):
        guarded = [
            "int before;",
            "#if defined(__cpp_lib_atomic_ref)",
            "std::atomic_ref{value}.store(1);",
            "#else",
            "__atomic_store_n(&value, 1, __ATOMIC_RELAXED);",
            "#endif",
        ]
        self.assertEqual(MODULE.textual_findings("src/a.cpp", [(3, guarded[2])], guarded), [])
        else_branch = [
            "#if defined(__cpp_lib_atomic_ref)",
            "value.store(1);",
            "#else",
            "std::atomic_ref{value}.store(1);",
            "#endif",
        ]
        findings = MODULE.textual_findings("src/a.cpp", [(4, else_branch[3])], else_branch)
        self.assertEqual(len(findings), 1)

    def test_jthread_with_bind_front(self):
        lines = ["void Start();",
                 "std::jthread worker(std::bind_front(Start, this));"]
        findings = MODULE.textual_findings("src/a.cpp", [(2, lines[1])], lines)
        self.assertEqual(len(findings), 1)
        self.assertEqual(findings[0].platform, "linux")
        self.assertIn("lambda", findings[0].message)

    def test_jthread_bind_front_multiline_flagged_once(self):
        lines = ["void Start();",
                 "std::jthread worker(",
                 "    std::bind_front(Start, this));"]
        added = [(2, lines[1]), (3, lines[2])]
        findings = MODULE.textual_findings("src/a.cpp", added, lines)
        self.assertEqual(len(findings), 1)

    def test_jthread_lambda_not_flagged(self):
        lines = ["std::jthread worker([this](std::stop_token st) { Start(st); });"]
        self.assertEqual(MODULE.textual_findings("src/a.cpp", [(1, lines[0])], lines), [])

    def test_only_added_lines_are_checked(self):
        lines = ["std::atomic_ref{value}.store(1);", "int unchanged;"]
        self.assertEqual(MODULE.textual_findings("src/a.cpp", [(2, lines[1])], lines), [])

    def test_parse_unified_added(self):
        diff = (
            "diff --git a/src/a.cpp b/src/a.cpp\n"
            "--- a/src/a.cpp\n"
            "+++ b/src/a.cpp\n"
            "@@ -11 +10,2 @@\n"
            "-old\n"
            "+new one\n"
            "+new two\n"
        )
        parsed = MODULE.parse_unified_added(diff)
        self.assertEqual([line for line, _ in parsed["src/a.cpp"]], [10, 11])
        self.assertEqual(parsed["src/a.cpp"][0][1], "new one")


class DiagnosticsTest(unittest.TestCase):
    def test_error_classes(self):
        stderr = (
            "/repo/src/a.cpp:12:5: error: declaration shadows a local variable [-Werror,-Wshadow]\n"
            "/usr/include/c++/16/vector:100:2: error: system thing\n"
            "/repo/.cache/cpm/boost/x.hpp:3:4: error: third party thing\n"
            "clang++: error: unknown argument: '-bad'\n"
        )
        diagnostics = MODULE.parse_diagnostics(stderr, "/repo", Path("/repo"), "/repo/src/a.cpp")
        by_line = {diag.line: diag for diag in diagnostics}
        self.assertFalse(by_line[12].toolchain)
        self.assertTrue(by_line[100].toolchain)
        self.assertTrue(by_line[3].toolchain)
        self.assertTrue(any(diag.toolchain and diag.line == 0 for diag in diagnostics))

    def test_standin_source_is_project(self):
        stderr = "/tmp/standin.cpp:353:21: error: declaration shadows a local variable [-Werror,-Wshadow]\n"
        diagnostics = MODULE.parse_diagnostics(
            stderr, "/build", ROOT, "/tmp/standin.cpp")
        self.assertFalse(diagnostics[0].toolchain)

    def test_ninja_deps_parse(self):
        deps = (
            "src/x.cpp.o: #deps 3, deps mtime 123 (VALID)\n"
            "    /repo/src/x.cpp\n"
            "    /repo/src/h.h\n"
            "    /usr/include/stdio.h\n"
            "\n"
        )
        outputs = {"/build/src/x.cpp.o": Path("/repo/src/x.cpp")}
        found = MODULE.parse_ninja_deps(deps, Path("/build"), outputs, {"/repo/src/h.h"})
        self.assertEqual(found["/repo/src/h.h"], {Path("/repo/src/x.cpp")})


class SelectionTest(unittest.TestCase):
    def test_platform_guards(self):
        self.assertEqual(MODULE.guarded_reason("src/android/app/native.cpp", "host"), "Android-only")
        self.assertIsNone(MODULE.guarded_reason("src/android/app/native.cpp", "android"))
        self.assertEqual(MODULE.guarded_reason("src/common/windows/cpu_layout.cpp", "android"), "Windows-only")
        self.assertIsNone(MODULE.guarded_reason("src/common/windows/cpu_layout.cpp", "windows"))
        self.assertIsNone(MODULE.guarded_reason("src/core/a.cpp", "host"))
        self.assertEqual(MODULE.guarded_reason("src/common/signal_chain.cpp", "windows"),
                         "not built on Windows")
        self.assertIsNone(MODULE.guarded_reason("src/common/signal_chain.cpp", "host"))

    def test_guarded_file_skipped_not_failed_in_jobs(self):
        windows_file = (ROOT / "src/common/windows/cpu_layout.cpp").resolve()
        jobs, skipped, notes = MODULE.collect_jobs([windows_file], ["host", "windows"], {}, {})
        self.assertEqual(jobs["host"], [])
        self.assertEqual([path for path, _ in skipped["host"]], [windows_file])
        self.assertIn("Windows-only", skipped["host"][0][1])
        self.assertTrue(any("not covered" in note for note in notes))

    def test_platform_only_file_uses_component_template_on_its_target(self):
        windows_file = (ROOT / "src/common/windows/cpu_layout.cpp").resolve()
        template_entry = entry("/usr/bin/clang++ -c /repo/src/common/settings.cpp",
                               file=str(ROOT / "src/common/settings.cpp"), directory="/build")
        by_path = {Path(os.path.realpath(ROOT / "src/common/settings.cpp")): template_entry}
        jobs, skipped, notes = MODULE.collect_jobs([windows_file], ["windows"], by_path, {})
        self.assertEqual(skipped["windows"], [])
        self.assertEqual(len(jobs["windows"]), 1)
        self.assertEqual(jobs["windows"][0].entry, template_entry)
        self.assertIn("template command", jobs["windows"][0].note)

    def test_android_only_file_checked_for_android_target_only(self):
        android_file = (ROOT / "src/common/fs/fs_android.cpp").resolve()
        template_entry = entry("/usr/bin/clang++ -c /repo/src/common/settings.cpp",
                               file=str(ROOT / "src/common/settings.cpp"), directory="/build")
        by_path = {Path(os.path.realpath(ROOT / "src/common/settings.cpp")): template_entry}
        jobs, skipped, notes = MODULE.collect_jobs(
            [android_file], ["host", "libcxx", "windows", "android"], by_path, {})
        for target in ("host", "libcxx", "windows"):
            self.assertEqual(jobs[target], [])
            self.assertIn("Android-only", skipped[target][0][1])
        self.assertEqual(len(jobs["android"]), 1)
        self.assertEqual(skipped["android"], [])

    def test_default_jobs_and_caps(self):
        self.assertEqual(MODULE.default_jobs(16), 4)
        self.assertEqual(MODULE.default_jobs(8), 4)
        self.assertEqual(MODULE.default_jobs(4), 2)
        self.assertEqual(MODULE.default_jobs(1), 1)
        self.assertEqual(MODULE.effective_jobs(None, 16), 4)
        self.assertEqual(MODULE.effective_jobs(10, 16), 4)
        self.assertEqual(MODULE.effective_jobs(2, 16), 2)

    def test_parse_args_targets_and_modes(self):
        args = MODULE.parse_args(["--target", "host,windows", "--base", "base", "a.cpp"])
        self.assertEqual(args.target, ["host", "windows"])
        self.assertEqual(args.files, ["a.cpp"])
        args = MODULE.parse_args(["--all-changed"])
        self.assertEqual(args.target, list(MODULE.TARGETS))
        with contextlib.redirect_stderr(io.StringIO()):
            with self.assertRaises(SystemExit):
                MODULE.parse_args(["--all-changed", "a.cpp"])
            with self.assertRaises(SystemExit):
                MODULE.parse_args(["--target", "bogus"])

    def test_parse_args_target_auto(self):
        with tempfile.TemporaryDirectory() as folder:
            env = {"HOME": folder}
            args = MODULE.parse_args(["--target", "auto"], env)
            self.assertEqual(args.target, ["host"])
            make_splat(Path(folder) / ".local/share/eglantine-winsdk")
            args = MODULE.parse_args(["--target", "auto"], env)
            self.assertEqual(args.target, ["host", "windows"])
            args = MODULE.parse_args(["--target", "windows"], env)
            self.assertEqual(args.target, ["windows"])
            with contextlib.redirect_stderr(io.StringIO()):
                with self.assertRaises(SystemExit):
                    MODULE.parse_args(["--target", "auto,host"], env)
                with self.assertRaises(SystemExit):
                    MODULE.parse_args(["--target", "auto", "--target", "windows"], env)
        self.assertEqual(MODULE.resolve_targets(["auto"], {"HOME": "/nonexistent"}), ["host"])

    def test_file_with_only_system_header_errors_is_not_reported_ok(self):
        with tempfile.TemporaryDirectory() as folder:
            source = Path(folder) / "a.cpp"
            source.write_text("int main() {}\n")
            command = f"{sys.executable} -c a.cpp"
            job = MODULE.Job("host", source, entry(command, str(source), folder))
            original = MODULE.run_command
            MODULE.run_command = lambda *args, **kwargs: (
                1, "", "/usr/include/x.h:1:1: fatal error: broken", 0.0, False)
            try:
                self.assertEqual(MODULE.run_job(job, ROOT, {}).status, "unverified")
            finally:
                MODULE.run_command = original

    def test_native_windows_is_skipped_not_failed(self):
        original = sys.platform
        sys.platform = "win32"
        try:
            self.assertIn("WSL", MODULE.toolchain_issue("host", ROOT, None, {}))
        finally:
            sys.platform = original


class PlatformReportTest(unittest.TestCase):
    def report(self, statuses, targets=("host",), skipped=None, env=None, platform="linux"):
        results = [MODULE.FileResult(target, Path("/repo/src/a.cpp"), "src/a.cpp", status, 0.0)
                   for target, status in statuses]
        return "\n".join(MODULE.platform_report(results, list(targets), skipped or {}, env or {}, platform))

    def test_missing_sdk_is_named(self):
        text = self.report([("host", "ok")])
        self.assertIn("Linux: checked, no errors (1 files)", text)
        self.assertIn("Windows: NOT checked, Windows SDK not found (optional)", text)
        self.assertIn("Android: NOT checked", text)
        self.assertIn(MODULE.SETUP_PAGE, text)
        self.assertTrue((ROOT / MODULE.SETUP_PAGE).is_file())

    def test_found_sdk_reports_result(self):
        text = self.report([("host", "ok"), ("windows", "failed")], ("host", "windows"))
        self.assertIn("Windows: 1 files with errors", text)
        text = self.report([("host", "ok"), ("windows", "unverified")], ("host", "windows"))
        self.assertIn("Windows: NOT checked", text)

    def test_missing_build_and_wrong_sdk_folder(self):
        text = self.report([], skipped={"host": "no build"}, env={"EGLANTINE_WINSDK_DIR": "/nonexistent"})
        self.assertIn("Linux: NOT checked, no build", text)
        self.assertIn("/nonexistent is not an xwin splat", text)

    def test_other_hosts(self):
        self.assertIn("macOS: checked", self.report([("host", "ok")], platform="darwin"))
        text = self.report([], platform="win32")
        self.assertIn("Linux: NOT checked", text)
        self.assertNotIn("SDK not found", text)


class WarningsTest(unittest.TestCase):
    def warning_result(self, stderr, source="/repo/src/a.cpp", target="host", status="ok"):
        diagnostics = MODULE.parse_diagnostics(stderr, "/repo", Path("/repo"), None)
        warnings = [diag for diag in diagnostics if diag.severity == "warning"]
        return MODULE.FileResult(target, Path(source), source.lstrip("/"), status, 0.0,
                                 warnings=warnings)

    def test_warning_on_changed_line_reported_and_unchanged_line_ignored(self):
        stderr = "/repo/src/a.cpp:11:5: warning: unused variable 'x' [-Wunused-variable]\n"
        result = self.warning_result(stderr)
        key = str(Path("/repo/src/a.cpp").resolve())
        added = {key: [(10, "int y = 0;")]}
        self.assertEqual(MODULE.select_warnings([result], added), [])
        added = {key: [(11, "int x = 0;")]}
        self.assertEqual(
            MODULE.select_warnings([result], added),
            [{"target": "host", "file": "src/a.cpp", "line": 11,
              "message": "unused variable 'x' [-Wunused-variable]"}])

    def test_warning_deduplicated_across_includers(self):
        stderr = "/repo/src/h.h:4:1: warning: shadowed thing [-Wshadow]\n"
        first = self.warning_result(stderr, source="/repo/src/a.cpp")
        second = self.warning_result(stderr, source="/repo/src/b.cpp")
        key = str(Path("/repo/src/h.h").resolve())
        added = {key: [(4, "int shadow;")]}
        warnings = MODULE.select_warnings([first, second], added)
        self.assertEqual(len(warnings), 1)
        self.assertEqual(warnings[0]["file"], "src/h.h")
        self.assertEqual(warnings[0]["line"], 4)

    def test_warning_outside_project_or_wrong_target_not_reported(self):
        stderr = ("/usr/include/x.h:4:1: warning: system thing [-Wsystem]\n"
                  "/repo/src/a.cpp:5:1: warning: project thing [-Wproject]\n")
        result = self.warning_result(stderr)
        other_target = self.warning_result(
            "/repo/src/a.cpp:5:1: warning: project thing [-Wproject]\n",
            source="/repo/src/b.cpp", target="windows")
        added = {
            str(Path("/usr/include/x.h").resolve()): [(4, "x")],
            str(Path("/repo/src/a.cpp").resolve()): [(5, "x")],
        }
        warnings = MODULE.select_warnings([result, other_target], added)
        self.assertEqual(len(warnings), 1)
        self.assertEqual(warnings[0]["message"], "project thing [-Wproject]")

    @unittest.skipUnless(os.name == "posix", "uses an executable shell script")
    def test_run_job_collects_warnings_on_success_and_with_errors(self):
        with tempfile.TemporaryDirectory() as folder:
            source = Path(folder) / "a.cpp"
            source.write_text("int main() {}\n")
            job = MODULE.Job("host", source,
                             entry(f"{sys.executable} -c a.cpp", str(source), folder))
            original = MODULE.run_command
            try:
                MODULE.run_command = lambda *args, **kwargs: (
                    0, "", f"{source}:1:1: warning: unused thing [-Wunused]\n", 0.0, False)
                result = MODULE.run_job(job, ROOT, {}, collect_warnings=True)
                self.assertEqual(result.status, "ok")
                self.assertEqual(len(result.warnings), 1)
                self.assertEqual(result.warnings[0].severity, "warning")
                result = MODULE.run_job(job, ROOT, {}, collect_warnings=False)
                self.assertEqual(result.status, "ok")
                self.assertEqual(result.warnings, [])
                MODULE.run_command = lambda *args, **kwargs: (
                    1, "",
                    f"{source}:1:1: error: bad thing\n"
                    f"{source}:1:2: warning: warn thing [-Wwarn]\n",
                    0.0, False)
                result = MODULE.run_job(job, ROOT, {}, collect_warnings=True)
                self.assertEqual(result.status, "failed")
                self.assertEqual([diag.severity for diag in result.diagnostics], ["error"])
                self.assertEqual([diag.severity for diag in result.warnings], ["warning"])
            finally:
                MODULE.run_command = original


class JsonTest(unittest.TestCase):
    def test_json_report_fields(self):
        findings = [MODULE.Finding("src/a.cpp", 3, "android", "textual thing")]
        project = MODULE.Diagnostic("/repo/src/a.cpp", 12, "full", False, "error",
                                    "project error", "src/a.cpp", "/repo/src/a.cpp")
        toolchain = MODULE.Diagnostic("/usr/include/x.h", 2, "full", True, "error",
                                      "system error", "", "/usr/include/x.h")
        results = [
            MODULE.FileResult("host", Path("/repo/src/a.cpp"), "src/a.cpp", "failed",
                              0.0, diagnostics=[project, toolchain]),
            MODULE.FileResult("windows", Path("/repo/src/b.cpp"), "src/b.cpp", "failed",
                              0.0, raw="timed out after 60s", timed_out=True),
            MODULE.FileResult("android", Path("/repo/src/c.cpp"), "src/c.cpp", "unverified",
                              0.0),
            MODULE.FileResult("libcxx", Path("/repo/src/d.cpp"), "src/d.cpp", "failed",
                              0.0, raw="compiler broke\nsecond line\n"),
        ]
        warnings = [{"target": "host", "file": "src/a.cpp", "line": 4, "message": "warn"}]
        report = MODULE.json_report(
            findings, results, ["host", "libcxx", "windows", "android"],
            {"windows": "no sdk"}, warnings, ["note one"])
        self.assertEqual(set(report),
                         {"errors", "warnings", "timeouts", "unverified", "skipped", "notes"})
        self.assertEqual(report["warnings"], warnings)
        self.assertEqual(report["skipped"], {"windows": "no sdk"})
        self.assertEqual(report["notes"], ["note one"])
        self.assertEqual(report["unverified"],
                         [{"target": "android", "file": "src/c.cpp"}])
        self.assertEqual(report["timeouts"], [{"target": "windows", "file": "src/b.cpp"}])
        self.assertEqual(len(report["errors"]), 3)
        self.assertEqual(report["errors"][0],
                         {"target": "android", "file": "src/a.cpp", "line": 3,
                          "message": "textual thing"})
        self.assertEqual(report["errors"][1],
                         {"target": "host", "file": "src/a.cpp", "line": 12,
                          "message": "project error"})
        self.assertEqual(report["errors"][2],
                         {"target": "libcxx", "file": "src/d.cpp", "line": 0,
                          "message": "compiler broke\nsecond line"})
        self.assertFalse(any("system error" in item["message"] for item in report["errors"]))

    def test_json_is_only_stdout(self):
        with tempfile.TemporaryDirectory() as folder:
            source = Path(folder) / "a.cpp"
            source.write_text("int main() {}\n")
            output = io.StringIO()
            with mock.patch.object(MODULE, "load_entries", return_value=({}, {})):
                with contextlib.redirect_stdout(output):
                    code = MODULE.main(
                        ["--base", "HEAD", "--target", "host", "--json", str(source)])
            text = output.getvalue()
            payload = json.loads(text)
            self.assertEqual(code, 0)
            self.assertIsInstance(payload, dict)
            self.assertEqual(payload["errors"], [])
            self.assertEqual(payload["warnings"], [])
            self.assertEqual(payload["timeouts"], [])
            self.assertEqual(payload["unverified"], [])
            self.assertIn("host", payload["skipped"])
            self.assertNotIn("Summary:", text)
            self.assertNotIn("SKIPPED", text)


class CrossTargetTest(unittest.TestCase):
    def test_warning_cmake_does_not_make_an_error_stays_a_warning(self):
        flags = MODULE.strict_flags(ROOT)
        self.assertIn("-Werror=shadow", flags)
        self.assertNotIn("-Werror=shadow-uncaptured-local", flags)

    def test_downloaded_dependencies_are_system_headers(self):
        args = MODULE.third_party_as_system(
            [f"-I{ROOT}/.cache/cpm/boost/include", f"-I{ROOT}/src/."], ROOT)
        self.assertEqual(args, [f"-isystem{ROOT}/.cache/cpm/boost/include", f"-I{ROOT}/src/."])

    def test_overlay_exposes_libraries_but_not_linux_headers(self):
        with tempfile.TemporaryDirectory() as host, tempfile.TemporaryDirectory() as overlay:
            for name in ("fmt", "sys", "bits"):
                (Path(host) / name).mkdir()
            (Path(host) / "unistd.h").touch()
            MODULE.portable_overlay(overlay, Path(host))
            self.assertEqual([path.name for path in Path(overlay).iterdir()], ["fmt"])

    def test_windows_command_keeps_qt_and_bundled_headers_without_usr_include(self):
        command = MODULE.windows_command(
            entry("clang++ -I/usr/include -I/usr/include/qt6/QtCore -c /r/src/a.cpp", "/r/src/a.cpp", "/r"),
            Path("/r/src/a.cpp"), ROOT, Path("/sdk"), "/overlay")
        self.assertNotIn("-I/usr/include", command)
        self.assertIn("-I/usr/include/qt6/QtCore", command)
        self.assertIn(str(ROOT / "externals/getopt"), command)
        self.assertIn("/overlay", command)


if __name__ == "__main__":
    unittest.main()
