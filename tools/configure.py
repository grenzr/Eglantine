#!/usr/bin/env python3

# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

"""Interactive CMake configuration helper.

The option defaults mirror the CI configuration for the host platform, so a
local build starts from the same flags the release workflows pass. Toggle the
ones you care about, then let the script run CMake to generate the build files.

  python3 tools/configure.py            # interactive
  python3 tools/configure.py --list     # show the options and defaults
  python3 tools/configure.py --dry-run  # print the CMake command only
"""

from __future__ import annotations

import argparse
import os
import platform
import re
import shlex
import shutil
import subprocess
import sys
from dataclasses import dataclass, field
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent

BUILD_TYPES = ("Release", "RelWithDebInfo", "Debug", "MinSizeRel")
CACHE_KINDS = ("ccache", "sccache", "none")

ARCH_ALIASES = {"amd64": "x86_64", "x64": "x86_64", "arm64": "arm64", "aarch64": "aarch64"}

QT_MIN_VERSION = (6, 8)
QT_MIN_VERSION_TEXT = "6.8"
QT_CI_VERSION = "6.8.3"


def version_tuple(text: str) -> tuple[int, ...]:
    match = re.search(r"\d+(?:\.\d+)+", text)
    if match is None:
        raise ValueError(text)
    return tuple(int(part) for part in match.group(0).split("."))


def format_version(version: tuple[int, ...]) -> str:
    return ".".join(str(part) for part in version)


def qt_config_dir(prefix: Path) -> Path | None:
    if prefix.name == "Qt6" and (prefix / "Qt6ConfigVersionImpl.cmake").is_file():
        return prefix
    config_dir = prefix / "lib" / "cmake" / "Qt6"
    if (config_dir / "Qt6ConfigVersionImpl.cmake").is_file():
        return config_dir
    return None


def qt_version_at(prefix: Path) -> tuple[int, ...]:
    config_dir = qt_config_dir(prefix)
    if config_dir is None:
        return ()
    try:
        text = (config_dir / "Qt6ConfigVersionImpl.cmake").read_text(errors="replace")
    except OSError:
        return ()
    match = re.search(r'set\(PACKAGE_VERSION\s+"([^"]+)"\)', text)
    if match is None:
        return ()
    try:
        return version_tuple(match.group(1))
    except ValueError:
        return ()


def qt_prefix_from_path(path: Path) -> Path | None:
    path = path.expanduser()
    try:
        path = path.resolve()
    except OSError:
        return None
    if qt_version_at(path):
        return path
    if not path.is_dir():
        return None
    found = []
    try:
        children = sorted(path.iterdir())
    except OSError:
        return None
    for child in children:
        if not child.is_dir():
            continue
        if qt_version_at(child):
            found.append(child)
            continue
        try:
            grandchildren = sorted(child.iterdir())
        except OSError:
            continue
        for grandchild in grandchildren:
            if grandchild.is_dir() and qt_version_at(grandchild):
                found.append(grandchild)
    if not found:
        return None
    return max(found, key=qt_version_at)


def local_qt_prefixes(home: Path) -> list[Path]:
    prefixes = []
    for root in (home / "Qt", Path("/opt/Qt")):
        if not root.is_dir():
            continue
        try:
            versions = sorted(root.iterdir())
        except OSError:
            continue
        for version_dir in versions:
            if not version_dir.is_dir():
                continue
            try:
                installs = sorted(version_dir.iterdir())
            except OSError:
                continue
            for install_dir in installs:
                if install_dir.is_dir() and qt_version_at(install_dir):
                    prefixes.append(install_dir.resolve())
    return prefixes


def detect_system_qt_version() -> tuple[int, ...] | None:
    for name in ("qmake6", "qmake"):
        executable = shutil.which(name)
        if executable is None:
            continue
        try:
            result = subprocess.run([executable, "-query", "QT_VERSION"],
                                    capture_output=True, text=True, timeout=5)
        except (OSError, subprocess.TimeoutExpired):
            continue
        if result.returncode != 0:
            continue
        try:
            return version_tuple(result.stdout.strip())
        except ValueError:
            continue
    pkg_config = shutil.which("pkg-config")
    if pkg_config is not None:
        try:
            result = subprocess.run([pkg_config, "--modversion", "Qt6Core"],
                                    capture_output=True, text=True, timeout=5)
        except (OSError, subprocess.TimeoutExpired):
            return None
        if result.returncode == 0:
            try:
                return version_tuple(result.stdout.strip())
            except ValueError:
                return None
    return None


def _explicit_qt_prefix(label: str, value: str) -> Path:
    prefix = qt_prefix_from_path(Path(value))
    if prefix is None:
        raise SystemExit(f"error: {label} does not point to a Qt 6 installation: {value}")
    version = qt_version_at(prefix)
    if version < QT_MIN_VERSION:
        raise SystemExit(
            f"error: {label} is Qt {format_version(version)} at {prefix}; "
            f"Eglantine requires Qt {QT_MIN_VERSION_TEXT} or newer "
            f"(CI uses {QT_CI_VERSION}).")
    return prefix


def resolve_qt_prefix(qt_prefix: str | None, defines: dict[str, str],
                      environ: dict[str, str] | None = None,
                      home: Path | None = None) -> Path | None:
    environ = os.environ if environ is None else environ
    home = Path.home() if home is None else home

    if qt_prefix:
        return _explicit_qt_prefix("--qt-prefix", qt_prefix)

    for key in ("Qt6_DIR", "QT_ROOT_DIR", "QTDIR"):
        value = defines.get(key) or environ.get(key)
        if value:
            return _explicit_qt_prefix(key, value)

    for value in (defines.get("CMAKE_PREFIX_PATH", ""),
                  environ.get("CMAKE_PREFIX_PATH", "")):
        for entry in value.split(os.pathsep):
            if not entry:
                continue
            prefix = qt_prefix_from_path(Path(entry))
            if prefix is not None:
                if qt_version_at(prefix) < QT_MIN_VERSION:
                    return _explicit_qt_prefix("CMAKE_PREFIX_PATH", entry)
                return prefix

    candidates: list[tuple[tuple[int, ...], Path | None]] = [
        (qt_version_at(prefix), prefix) for prefix in local_qt_prefixes(home)
    ]
    system_version = detect_system_qt_version()
    if system_version:
        candidates.append((system_version, None))

    usable = [(version, prefix) for version, prefix in candidates
              if version >= QT_MIN_VERSION]
    if usable:
        preferred = [item for item in usable if format_version(item[0]) == QT_CI_VERSION]
        if preferred:
            return preferred[0][1]
        return max(usable, key=lambda item: item[0])[1]

    found = []
    if system_version:
        found.append(f"system Qt {format_version(system_version)}")
    for version, prefix in candidates:
        if prefix is not None:
            found.append(f"Qt {format_version(version)} at {prefix}")
    detail = f" Found {', '.join(found)}." if found else ""
    raise SystemExit(
        f"error: Eglantine requires Qt {QT_MIN_VERSION_TEXT} or newer "
        f"(CI uses {QT_CI_VERSION}).{detail} Install Qt {QT_CI_VERSION} "
        f"(for example with aqtinstall) or pass "
        f"--qt-prefix /path/to/Qt/{QT_CI_VERSION}/gcc_64.")


@dataclass(frozen=True)
class Option:
    key: str
    label: str
    help: str
    group: str
    default: bool
    requires: tuple[str, ...] = ()
    linked: tuple[str, ...] = field(default_factory=tuple)


def detect_preset() -> str:
    system = platform.system()
    if system == "Linux":
        return "linux"
    if system == "Darwin":
        return "macos"
    if system == "Windows":
        return "windows"
    return "linux"


def host_arch() -> str:
    machine = platform.machine().lower()
    return ARCH_ALIASES.get(machine, machine)


def platform_slug(preset: str) -> str:
    if preset == "linux":
        return f"linux-{host_arch()}"
    if preset == "macos":
        return "macos-arm64" if host_arch() in ("arm64", "aarch64") else "macos-x86_64"
    return f"windows-{host_arch()}"


def detect_generator() -> str | None:
    return "Ninja" if shutil.which("ninja") else None


def detect_cache() -> str:
    preferred = ("sccache", "ccache") if platform.system() == "Windows" else ("ccache", "sccache")
    for candidate in preferred:
        if shutil.which(candidate):
            return candidate
    return "none"


def default_options(preset: str) -> list[Option]:
    linux = preset == "linux"
    macos = preset == "macos"
    windows = preset == "windows"
    scarletnx_supported = (
        (linux and host_arch() in ("x86_64", "arm64", "aarch64"))
        or (windows and host_arch() == "x86_64")
        or (macos and host_arch() in ("arm64", "aarch64"))
    )

    options = [
        Option("ENABLE_QT", "Qt frontend (eglantine)", "Build the main Qt application.",
               "Frontends", True),
        Option("YUZU_CMD", "SDL frontend (eden-cli)", "Build the eden-cli executable.",
               "Frontends", True),
        Option("YUZU_ROOM", "Multiplayer rooms", "Enable dedicated-room functionality.",
               "Frontends", False),
        Option("YUZU_ROOM_STANDALONE", "Standalone room executable",
               "Build the separate room executable.", "Frontends", False, ("YUZU_ROOM",)),
        Option("YUZU_TESTS", "Tests", "Build the Catch2 test suite.", "Frontends", False,
               linked=("BUILD_TESTING",)),

        Option("ENABLE_WERROR", "Warnings as errors", "Fail the build on compiler warnings.",
               "Build", True),
        Option("ENABLE_LTO", "Link-time optimization", "Enable IPO/LTO for release builds.",
               "Build", False),
        Option("YUZU_CRASH_DUMPS", "Crash dumps", "Compile Minidump crash-dump support.",
               "Build", False),
        Option("ENABLE_UPDATE_CHECKER", "Update checker", "Enable the in-app update checker.",
               "Build", True),
        Option("NIGHTLY_BUILD", "Nightly build", "Add Nightly qualifiers to update metadata.",
               "Build", False),
        Option("ENABLE_QT_TRANSLATION", "Qt translations", "Build the Qt frontend translations.",
               "Build", True),

        Option("USE_DISCORD_PRESENCE", "Discord Rich Presence",
               "Show the current game in Discord.", "Features", True, ("ENABLE_QT",)),
        Option("ENABLE_WEB_SERVICE", "Web services", "Enable telemetry and web services.",
               "Features", True),
        Option("ENABLE_MCP_SERVER", "MCP server", "Build the built-in MCP server for AI agents.",
               "Features", True),
        Option("ENABLE_LSFG", "Frame generation", "Enable LSFG and FSR 3 Fluid Motion.",
               "Features", True),
        Option("ENABLE_RESHADE", "ReShade FX", "Enable ReShade post-processing effects.",
               "Features", True),
        Option("ENABLE_RENHDRUM", "RenHDrum vibration",
               "Use renhdrum.dll for controller vibration when present.", "Features", True),
        Option("ENABLE_WIFI_SCAN", "Wi-Fi scanning", "Enable Wi-Fi scanning support.",
               "Features", False),
        Option("YUZU_LEGACY", "Legacy GPU patches",
               "Compatibility patches for older GPUs, at a performance cost.", "Features", False),
        *([Option("ENABLE_SCARLETNX", "ScarletNX CPU backend",
                  "Build the experimental ScarletNX AArch64 CPU backend.",
                  "Features", False)] if scarletnx_supported else []),

        Option("ENABLE_CUBEB", "cubeb audio", "Enable the cubeb audio backend.",
               "Graphics & audio", True),
        Option("ENABLE_LIBUSB", "libusb input", "Enable the libusb input backend.",
               "Graphics & audio", True),

        Option("YUZU_USE_BUNDLED_QT", "Bundled Qt", "Download Qt instead of using the system one.",
               "Dependencies", False, ("ENABLE_QT",)),
        Option("YUZU_USE_BUNDLED_SDL3", "Bundled SDL3", "Download SDL3.", "Dependencies",
               not macos),
        Option("YUZU_USE_BUNDLED_OPENSSL", "Bundled OpenSSL", "Download OpenSSL.",
               "Dependencies", linux),
        Option("YUZU_USE_BUNDLED_FFMPEG", "Bundled FFmpeg", "Download FFmpeg.",
               "Dependencies", not macos),
        Option("VulkanHeaders_FORCE_BUNDLED", "Bundled Vulkan headers",
               "Download Vulkan-Headers instead of using the system copy.",
               "Dependencies", not windows),
        Option("VulkanUtilityLibraries_FORCE_BUNDLED", "Bundled Vulkan utilities",
               "Download Vulkan-Utility-Libraries instead of using the system copy.",
               "Dependencies", not windows),
    ]

    if linux:
        udev = Option("YUZU_INSTALL_UDEV_RULES", "Install udev rules",
                      "Install Linux udev rules for gyro access.", "Build", False)
        index = next(i for i, option in enumerate(options) if option.group == "Features")
        options.insert(index, udev)

    return options


class Configurator:
    def __init__(self, args: argparse.Namespace) -> None:
        self.args = args
        self.preset = args.preset if args.preset != "auto" else detect_preset()
        self.build_dir = args.build_dir
        self.generator = args.generator or detect_generator()
        self.build_type = args.build_type
        self.cache = args.cache if args.cache != "auto" else detect_cache()
        self.options = default_options(self.preset)
        self.values = {option.key: option.default for option in self.options}
        self.defines = parse_defines(args.define)
        self.release_platform = (args.release_platform
                                 if args.release_platform is not None
                                 else platform_slug(self.preset))
        self.cursor = 0
        self.top = 0
        self.action: str | None = None
        self.status = ""
        self.rows = self._build_rows()

    def _build_rows(self) -> list[tuple[str, object | None]]:
        rows: list[tuple[str, object | None]] = []
        group = None
        for option in self.options:
            if option.group != group:
                group = option.group
                rows.append(("group", option.group))
            rows.append(("option", option))
        return rows

    def option_enabled(self, option: Option) -> bool:
        return all(self.values.get(required, False) for required in option.requires)

    def toggle(self) -> None:
        option = self.rows[self.cursor][1]
        if not isinstance(option, Option):
            return
        if not self.option_enabled(option):
            missing = ", ".join(self._label_for(key) for key in option.requires)
            self.status = f"{option.label} needs {missing}"
            return
        self.values[option.key] = not self.values[option.key]
        self.status = ""

    def _label_for(self, key: str) -> str:
        for option in self.options:
            if option.key == key:
                return option.label
        return key

    def cycle_build_type(self) -> None:
        index = BUILD_TYPES.index(self.build_type)
        self.build_type = BUILD_TYPES[(index + 1) % len(BUILD_TYPES)]

    def cycle_cache(self) -> None:
        index = CACHE_KINDS.index(self.cache)
        self.cache = CACHE_KINDS[(index + 1) % len(CACHE_KINDS)]

    def reset(self) -> None:
        self.values = {option.key: option.default for option in self.options}
        self.build_type = self.args.build_type
        self.cache = self.args.cache if self.args.cache != "auto" else detect_cache()
        self.status = "Reset to CI defaults"

    def qt_enabled(self) -> bool:
        override = self.defines.get("ENABLE_QT")
        if override is not None:
            return override.strip().upper() in ("ON", "TRUE", "YES", "1", "Y")
        return bool(self.values.get("ENABLE_QT", False))

    def cached_qt_dir(self) -> str | None:
        cache_dir = Path(self.build_dir)
        if not cache_dir.is_absolute():
            cache_dir = REPO_ROOT / cache_dir
        try:
            lines = (cache_dir / "CMakeCache.txt").read_text(errors="replace").splitlines()
        except OSError:
            return None
        for line in lines:
            if line.startswith("Qt6_DIR:"):
                return line.split("=", 1)[1].strip()
        return None

    def qt_cache_reset_args(self, qt_dir: str | None) -> list[str]:
        cached = self.cached_qt_dir()
        if not cached:
            return []
        reset = ["-U", "Qt6*", "-U", "QT_DIR", "-U", "QT_FEATURE_*"]
        if qt_dir is not None:
            try:
                return [] if Path(cached).resolve() == Path(qt_dir).resolve() else reset
            except OSError:
                return reset
        try:
            text = (Path(cached) / "Qt6ConfigVersionImpl.cmake").read_text(errors="replace")
            match = re.search(r'set\(PACKAGE_VERSION\s+"([^"]+)"\)', text)
            if match and version_tuple(match.group(1)) < QT_MIN_VERSION:
                return reset
        except (OSError, ValueError):
            pass
        return []

    def cmake_command(self) -> list[str]:
        command = [
            "cmake",
            "-S", str(REPO_ROOT),
            "-B", self.build_dir,
        ]
        if self.generator:
            command += ["-G", self.generator]
        command.append(f"-DCMAKE_BUILD_TYPE={self.build_type}")
        if self.preset == "windows":
            command += ["-DCMAKE_C_COMPILER=clang-cl", "-DCMAKE_CXX_COMPILER=clang-cl"]
        else:
            command += ["-DCMAKE_C_COMPILER=clang", "-DCMAKE_CXX_COMPILER=clang++"]

        qt_dir = None
        if self.qt_enabled():
            qt_prefix = resolve_qt_prefix(getattr(self.args, "qt_prefix", None), self.defines)
            if qt_prefix is not None:
                config_dir = qt_config_dir(qt_prefix)
                if config_dir is not None:
                    qt_dir = str(config_dir)
        command.extend(self.qt_cache_reset_args(qt_dir))

        for option in self.options:
            value = "ON" if self.values[option.key] and self.option_enabled(option) else "OFF"
            command.append(f"-D{option.key}={value}")
            for linked in option.linked:
                command.append(f"-D{linked}={value}")

        if self.cache == "ccache":
            command.append("-DUSE_CCACHE=ON")
        elif self.cache == "sccache":
            command += [
                "-DCMAKE_C_COMPILER_LAUNCHER=sccache",
                "-DCMAKE_CXX_COMPILER_LAUNCHER=sccache",
            ]

        if self.release_platform:
            command.append(f"-DEGLANTINE_RELEASE_PLATFORM={self.release_platform}")
        if self.args.update_repo:
            command.append(f"-DEGLANTINE_UPDATE_REPO={self.args.update_repo}")
        if self.args.follow_branch:
            command.append(f"-DEGLANTINE_FOLLOW_BRANCH={self.args.follow_branch}")

        for key, value in self.defines.items():
            command.append(f"-D{key}={value}")
        if qt_dir is not None and "Qt6_DIR" not in self.defines:
            command.append(f"-DQt6_DIR={qt_dir}")

        return command

    def build_command(self) -> list[str]:
        command = ["cmake", "--build", self.build_dir, "--parallel"]
        if self.args.jobs > 0:
            command.append(str(self.args.jobs))
        return command


    def draw(self, screen) -> None:
        screen.erase()
        height, width = screen.getmaxyx()

        title = f" Eglantine configure - {self.preset} (CI defaults) "
        screen.addnstr(0, 0, title.ljust(width), width, self._attr(bold=True))

        cache_note = "" if shutil.which(self.cache) or self.cache == "none" else " (missing)"
        generator = self.generator or "CMake default"
        info = (f" build dir: {self.build_dir}   generator: {generator}   "
                f"type: {self.build_type} (t)   cache: {self.cache}{cache_note} (c) ")
        screen.addnstr(1, 0, info.ljust(width), width, self._attr(dim=True))

        header_rows = 3
        footer_rows = 3
        visible = max(1, height - header_rows - footer_rows)

        cursor_row = self.cursor
        if cursor_row < self.top:
            self.top = cursor_row
        elif cursor_row >= self.top + visible:
            self.top = cursor_row - visible + 1

        for line, index in enumerate(range(self.top, min(len(self.rows), self.top + visible))):
            kind, value = self.rows[index]
            y = header_rows + line
            if kind == "group":
                screen.addnstr(y, 0, f" {value}", width, self._attr(bold=True))
                continue

            option = value
            assert isinstance(option, Option)
            enabled = self.values[option.key]
            available = self.option_enabled(option)
            marker = "[x]" if enabled else "[ ]"
            suffix = "" if available else "  (needs " + ", ".join(option.requires) + ")"
            text = f"   {marker} {option.label}  ({option.key}){suffix}"
            attr = self._attr(
                reverse=index == self.cursor,
                dim=not available and index != self.cursor,
            )
            screen.addnstr(y, 0, text.ljust(width), width, attr)

        help_y = height - footer_rows
        current = self.rows[self.cursor][1]
        if isinstance(current, Option):
            help_text = f" {current.help}"
        else:
            help_text = ""
        screen.addnstr(help_y, 0, help_text.ljust(width), width, self._attr(dim=True))

        if self.status:
            screen.addnstr(help_y + 1, 0, f" {self.status}".ljust(width), width, 0)
        else:
            keys = (" up/down move   space toggle   t type   c cache   r reset   "
                    "enter configure   b configure + build   q quit ")
            screen.addnstr(help_y + 1, 0, keys.ljust(width), width, self._attr(dim=True))

        screen.refresh()

    @staticmethod
    def _attr(bold=False, dim=False, reverse=False):
        import curses

        attribute = 0
        if bold:
            attribute |= curses.A_BOLD
        if dim:
            attribute |= curses.A_DIM
        if reverse:
            attribute |= curses.A_REVERSE
        return attribute

    def move(self, delta: int) -> None:
        if not self.rows:
            return
        index = self.cursor
        for _ in range(len(self.rows)):
            index = (index + delta) % len(self.rows)
            if self.rows[index][0] == "option":
                self.cursor = index
                self.status = ""
                return

    def jump(self, direction: int) -> None:
        if not self.rows:
            return
        index = self.cursor
        while 0 <= index < len(self.rows) and self.rows[index][0] != "option":
            index += direction
        if 0 <= index < len(self.rows):
            self.cursor = index
            self.status = ""

    def run_tui(self) -> None:
        try:
            import curses
        except ImportError:
            self.run_line_ui()
            return

        def main(screen):
            try:
                curses.curs_set(0)
            except curses.error:
                pass
            screen.keypad(True)
            while True:
                self.draw(screen)
                key = screen.getch()
                if key in (curses.KEY_UP, ord("k")):
                    self.move(-1)
                elif key in (curses.KEY_DOWN, ord("j")):
                    self.move(1)
                elif key in (curses.KEY_PPAGE, ord("u")):
                    self.move(-8)
                elif key in (curses.KEY_NPAGE, ord("d")):
                    self.move(8)
                elif key in (curses.KEY_HOME, ord("g")):
                    self.cursor = 0
                    self.jump(1)
                elif key in (curses.KEY_END, ord("G")):
                    self.cursor = len(self.rows) - 1
                    self.jump(-1)
                elif key == ord(" "):
                    self.toggle()
                elif key in (10, 13, curses.KEY_ENTER):
                    self.action = "configure"
                    return
                elif key == ord("b"):
                    self.action = "build"
                    return
                elif key == ord("t"):
                    self.cycle_build_type()
                elif key == ord("c"):
                    self.cycle_cache()
                elif key == ord("r"):
                    self.reset()
                elif key in (ord("q"), 27):
                    self.action = None
                    return

        curses.wrapper(main)

    def run_line_ui(self) -> None:
        while True:
            print()
            print(f"Eglantine configure - {self.preset} (CI defaults)")
            print(f"build dir: {self.build_dir}   generator: {self.generator or 'default'}   "
                  f"type: {self.build_type}   cache: {self.cache}")
            for index, (kind, value) in enumerate(self.rows, 1):
                if kind == "group":
                    print(f"\n{value}")
                else:
                    option = value
                    assert isinstance(option, Option)
                    marker = "x" if self.values[option.key] else " "
                    print(f"  {index:2} [{marker}] {option.label} ({option.key})")

            try:
                answer = input(
                    "\nnumbers to toggle, 't' build type, 'c' cache, "
                    "'enter' configure, 'b' configure+build, 'q' quit: ").strip()
            except EOFError:
                return
            if answer == "":
                self.action = "configure"
                return
            if answer in ("q", "quit"):
                return
            if answer == "b":
                self.action = "build"
                return
            if answer == "t":
                self.cycle_build_type()
                continue
            if answer == "c":
                self.cycle_cache()
                continue
            for token in answer.split():
                if not token.isdigit():
                    continue
                index = int(token) - 1
                if 0 <= index < len(self.rows):
                    self.cursor = index
                    self.toggle()


def parse_defines(pairs: list[str]) -> dict[str, str]:
    defines: dict[str, str] = {}
    for pair in pairs:
        if "=" not in pair:
            raise SystemExit(f"--define expects KEY=VALUE, got {pair!r}")
        key, value = pair.split("=", 1)
        defines[key] = value
    return defines


def print_options(config: Configurator) -> None:
    print(f"platform preset: {config.preset} ({platform_slug(config.preset)})")
    print(f"build dir:       {config.build_dir}")
    print(f"generator:       {config.generator or 'CMake default'}")
    print(f"build type:      {config.build_type}")
    print(f"compiler cache:  {config.cache}")
    group = None
    for option in config.options:
        if option.group != group:
            group = option.group
            print(f"\n{group}")
        marker = "x" if option.default else " "
        requires = f"  (requires {', '.join(option.requires)})" if option.requires else ""
        print(f"  [{marker}] {option.key:<40} {option.label}{requires}")


def run_commands(config: Configurator, configure: bool, build: bool) -> int:
    commands = []
    if configure:
        commands.append(config.cmake_command())
    if build:
        commands.append(config.build_command())

    for command in commands:
        printable = " ".join(shlex.quote(part) for part in command)
        if config.args.dry_run:
            print(printable)
            continue

        print(f"\n$ {printable}\n", flush=True)
        try:
            result = subprocess.run(command, cwd=REPO_ROOT)
        except KeyboardInterrupt:
            return 130
        if result.returncode != 0:
            print(f"\ncommand failed with exit code {result.returncode}", file=sys.stderr)
            return result.returncode

    if configure and not build and not config.args.dry_run:
        print(f"\nBuild files generated. Build with: cmake --build {config.build_dir} --parallel")
    return 0


def parse_args(argv: list[str]) -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description="Interactive CMake configuration helper with Eglantine's CI defaults.")
    parser.add_argument("-B", "--build-dir", default="build",
                        help="build directory (default: build)")
    parser.add_argument("-G", "--generator", default=None,
                        help="CMake generator (default: Ninja when available)")
    parser.add_argument("--preset", default="auto",
                        choices=("auto", "linux", "macos", "windows"),
                        help="platform preset for the defaults (default: auto)")
    parser.add_argument("--build-type", default="Release", choices=BUILD_TYPES,
                        help="CMAKE_BUILD_TYPE (default: Release)")
    parser.add_argument("--cache", default="auto", choices=("auto",) + CACHE_KINDS,
                        help="compiler cache to configure (default: auto)")
    parser.add_argument("--qt-prefix", default=None,
                        help="Qt 6.8+ installation prefix, for example ~/Qt/6.8.3/gcc_64")
    parser.add_argument("--release-platform", default=None,
                        help="EGLANTINE_RELEASE_PLATFORM (default: detected; empty to omit)")
    parser.add_argument("--update-repo", default=None,
                        help="EGLANTINE_UPDATE_REPO, for example owner/Eglantine")
    parser.add_argument("--follow-branch", default=None,
                        help="EGLANTINE_FOLLOW_BRANCH for tester builds")
    parser.add_argument("--define", action="append", default=[], metavar="KEY=VALUE",
                        help="extra or overriding CMake define (repeatable)")
    parser.add_argument("-j", "--jobs", type=int, default=0,
                        help="parallel build jobs (default: all cores)")
    parser.add_argument("--no-tui", action="store_true",
                        help="use the defaults without the interactive menu")
    parser.add_argument("--build", action="store_true",
                        help="with --no-tui, build after configuring")
    parser.add_argument("--list", action="store_true",
                        help="print the options and defaults, then exit")
    parser.add_argument("--dry-run", action="store_true",
                        help="print the commands instead of running them")
    return parser.parse_args(argv)


def main(argv: list[str]) -> int:
    args = parse_args(argv)
    config = Configurator(args)

    if args.list:
        print_options(config)
        return 0

    if args.no_tui:
        config.action = "build" if args.build else "configure"
    else:
        config.run_tui()

    if config.action is None:
        return 0

    return run_commands(config, configure=True, build=config.action == "build")


if __name__ == "__main__":
    try:
        sys.exit(main(sys.argv[1:]))
    except KeyboardInterrupt:
        sys.exit(130)
