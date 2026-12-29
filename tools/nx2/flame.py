#!/usr/bin/env python3

# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later
"""Record a running emulator with perf and attribute CPU time to project modules.

Linux only. Records user-space cycles with frame-pointer callchains, symbolises the binary's
addresses once through llvm-symbolizer, maps source files to tools/modules.json, and writes a
report table, summary.json and a self-contained flame.html.
"""

import argparse
from collections import Counter, defaultdict, namedtuple
import datetime
import functools
import importlib.util
import json
import math
import os
from pathlib import Path
import posixpath
import re
import resource
import shutil
import signal
import socket
import struct
import subprocess
import sys
import threading
import time
import zlib

HERE = Path(__file__).resolve().parent
ROOT = HERE.parents[1]
MODULES_SCRIPT = ROOT / "tools" / "modules.py"
LAB_CTL_SCRIPT = HERE / "lab_ctl.py"
DEBUG_MCP_SCRIPT = HERE / "debug_mcp.py"

SPECIAL_GUEST = "guest code"
SPECIAL_WAITING = "waiting (spin)"
SPECIAL_KERNEL = "kernel"
SPECIAL_GPU = "gpu driver"
SPECIAL_VIDEO = "video decode"
SPECIAL_SYSTEM = "system"
SPECIAL_THIRD = "third-party"
SPECIAL_UNKNOWN = "unknown"
BUCKET_ROOT = "root"
SPECIAL_ORDER = (
    SPECIAL_GUEST, SPECIAL_WAITING, SPECIAL_KERNEL, SPECIAL_GPU, SPECIAL_VIDEO,
    SPECIAL_SYSTEM, SPECIAL_THIRD, BUCKET_ROOT, SPECIAL_UNKNOWN,
)
SPECIAL_BUCKETS = tuple(name for name in SPECIAL_ORDER if name != BUCKET_ROOT)
ALL_BUCKETS = SPECIAL_ORDER
LIMITING_BUSY = 85.0
DEFAULT_RATE = 199
DEFAULT_SECONDS = 30.0
DEFAULT_MAX_SIZE = "256M"
DEFAULT_MCP_SECONDS = 10.0
DEFAULT_KEEP_SECONDS = 30
MAX_KEEP_SECONDS = 120
DEFAULT_MAX_MINUTES = 30.0
ROLLING_POLL_SECONDS = 1.0
ROLLING_MAX_BYTES = 512 * 1024 * 1024
FEW_SAMPLES_WARNING = 100
WINDOW_MATCH_TOLERANCE_S = 0.5
WINDOW_MATCH_FRACTION = 0.05
RESULT_MODULE_LIMIT = 8
RESULT_THREAD_LIMIT = 8
RESULT_FUNCTION_LIMIT = 15
MERGE_THRESHOLD = 0.001
MAX_TREE_NODES = 60000
THREAD_COMM_LIMIT = 15
GPU_DRIVER_PREFIXES = (
    "libnvidia", "libcuda", "libvulkan", "libglx", "libegl", "libgles", "libgl.so",
    "libgldispatch", "libdrm", "libgallium", "libamdgpu", "libopencl", "libnvoptix",
    "libnvcuvid", "libvdpau", "libva.so", "libva-",
)
VIDEO_DECODE_PREFIXES = (
    "libdav1d", "libavcodec", "libavutil", "libavformat", "libswscale", "libswresample",
)
WAIT_FUNCTIONS = (
    ("src/core/hle/kernel/physical_core.cpp", "PhysicalCore::Idle"),
    ("src/core/cpu_manager.cpp", "CpuManager::MultiCoreRunIdleThread"),
    ("src/core/hle/kernel/k_spin_lock.cpp", "KSpinLock::Lock"),
    ("src/common/helper_team.cpp", "SpinPause"),
    ("src/common/progress_counter.h", "CpuRelax"),
    ("src/common/progress_counter.h", "WaitFor"),
    ("src/common/thread.cpp", "WaitForFlag"),
    ("src/common/thread.cpp", "Event::SpinFor"),
    ("src/video_core/gpu_split.cpp", "Pause"),
    ("src/video_core/gpu_split.cpp", "GpuSplit::Backoff"),
    ("src/video_core/renderer_vulkan/nvn/nvn_context.cpp", "Context::SetGuestMemory"),
    ("src/common/spin_recursive_mutex.h", "LockContended"),
    ("src/dynarmic/src/dynarmic/common/spin_lock_x64.cpp", "SpinLock::Lock"),
    ("src/dynarmic/src/dynarmic/common/spin_lock_arm64.cpp", "SpinLock::Lock"),
    ("src/dynarmic/src/dynarmic/common/spin_lock_riscv64.cpp", "SpinLock::Lock"),
    ("src/dynarmic/src/dynarmic/common/spin_lock_loongarch64.cpp", "SpinLock::Lock"),
)
PERF_MAP_RE = re.compile(r"(^|/)perf-\d+\.map$")
THREAD_NUMBER_RE = re.compile(r"^(.*?)[\s_.:-]+\d+$")
BLOCK_COUNT = 10
FUNCTION_CAP = 2000
FUNCTION_RELATIONS = 5
FUNCTION_THREAD_LIMIT = 5
FUNCTION_COMPARE_MIN_PCT = 0.05
UNCERTAIN_REL_ERROR = 0.20
UNCERTAIN_MIN_SAMPLES = 25
USELESS_NAMES = {
    "operator()", "operator", "__invoke", "__invoke_impl", "_M_invoke", "_M_run",
    "Unlock", "Lock", "lock", "unlock", "finish", "Call64", "~Scope", "Scope",
    "trampoline", "wait", "invoke",
}
PLUMBING_FRAGMENTS = (
    "std::__invoke", "std::thread", "std::_Function_handler", "std::_Bind",
    "std::_Mem_fn", "std::_Mu", "__invoke_impl", "std::__invoke_impl",
    "std::__detail::__variant", "__do_visit", "std::__variant", "_M_invoke", "_M_run",
    "std::function", "std::_Any_data", "",
)
PLUMBING_FRAGMENTS = tuple(item for item in PLUMBING_FRAGMENTS if item)
PLUMBING_FILES = {
    "std_thread.h", "invoke.h", "variant", "std_function.h", "functional",
    "__functional_base", "std_mutex.h", "unique_lock.h", "mutex", "condition_variable",
    "shared_mutex", "atomic_base.h",
}

_MODULES_HELPER = None
_LAB_CTL_HELPER = None

PerfFrame = namedtuple("PerfFrame", "ip sym symoff dso dsoff")
RawSample = namedtuple("RawSample", "comm tid time period frames")
ParsedScript = namedtuple("ParsedScript", "samples lost guest_ranges")
Frame = namedtuple(
    "Frame", "function module file line dso start_line start_file key_line",
    defaults=(None, None, None, None, None, None))
Sample = namedtuple("Sample", "comm tid weight frames time", defaults=(None,))
Analysis = namedtuple("Analysis", "summary samples meta warnings")


class FlameError(Exception):
    pass


def load_local_module(name, path):
    spec = importlib.util.spec_from_file_location(name, path)
    if spec is None or spec.loader is None:
        raise FlameError(f"cannot load {path}")
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def modules_helper():
    global _MODULES_HELPER
    if _MODULES_HELPER is None:
        _MODULES_HELPER = load_local_module("eglantine_modules", MODULES_SCRIPT)
    return _MODULES_HELPER


def load_modules_config(root):
    helper = modules_helper()
    return helper.load(root)


def lab_ctl_helper():
    global _LAB_CTL_HELPER
    if _LAB_CTL_HELPER is None:
        _LAB_CTL_HELPER = load_local_module("eglantine_lab_ctl", LAB_CTL_SCRIPT)
    return _LAB_CTL_HELPER


def normalize_dso(path):
    text = str(path or "").strip()
    if text.endswith(" (deleted)"):
        text = text[:-10]
    return text


def basename_dso(path):
    text = normalize_dso(path)
    return text.replace("\\", "/").rsplit("/", 1)[-1].lower()


class ElfInfo:
    __slots__ = ("path", "segments", "build_id", "has_debug_line")

    def __init__(self, path, segments, build_id, has_debug_line):
        self.path = path
        self.segments = segments
        self.build_id = build_id
        self.has_debug_line = has_debug_line

    def offset_to_vaddr(self, offset):
        for p_offset, p_vaddr, p_filesz in self.segments:
            if p_offset <= offset < p_offset + p_filesz:
                return p_vaddr + (offset - p_offset)
        return None


def parse_elf(path):
    path = Path(path)
    try:
        with path.open("rb") as handle:
            ident = handle.read(64)
            if len(ident) < 64 or ident[:4] != b"\x7fELF":
                raise FlameError(f"{path}: not an ELF file")
            elf_class = ident[4]
            data_encoding = ident[5]
            if elf_class != 2 or data_encoding != 1:
                raise FlameError(f"{path}: only little-endian ELF64 is supported")
            e_phoff = int.from_bytes(ident[32:40], "little")
            e_shoff = int.from_bytes(ident[40:48], "little")
            e_phentsize = int.from_bytes(ident[54:56], "little")
            e_phnum = int.from_bytes(ident[56:58], "little")
            e_shentsize = int.from_bytes(ident[58:60], "little")
            e_shnum = int.from_bytes(ident[60:62], "little")
            e_shstrndx = int.from_bytes(ident[62:64], "little")
            segments = []
            note_regions = []
            handle.seek(e_phoff)
            for _ in range(e_phnum):
                header = handle.read(e_phentsize)
                if len(header) < 56:
                    raise FlameError(f"{path}: truncated ELF program headers")
                p_type = int.from_bytes(header[0:4], "little")
                p_offset = int.from_bytes(header[8:16], "little")
                p_vaddr = int.from_bytes(header[16:24], "little")
                p_filesz = int.from_bytes(header[32:40], "little")
                if p_type == 1:
                    segments.append((p_offset, p_vaddr, p_filesz))
                elif p_type == 4:
                    note_regions.append((p_offset, p_filesz))
            sections = {}
            has_debug_line = False
            build_id = None
            if e_shoff and e_shnum and e_shentsize >= 64:
                handle.seek(e_shoff)
                headers = []
                for _ in range(e_shnum):
                    header = handle.read(e_shentsize)
                    if len(header) < 64:
                        break
                    name_offset = int.from_bytes(header[0:4], "little")
                    offset = int.from_bytes(header[24:32], "little")
                    size = int.from_bytes(header[32:40], "little")
                    headers.append((name_offset, offset, size))
                name_bytes = b""
                if 0 <= e_shstrndx < len(headers):
                    _, str_offset, str_size = headers[e_shstrndx]
                    handle.seek(str_offset)
                    name_bytes = handle.read(str_size)
                for index, (name_offset, offset, size) in enumerate(headers):
                    end = name_bytes.find(b"\0", name_offset)
                    name = name_bytes[name_offset:end if end >= 0 else None].decode(
                        "utf-8", "replace")
                    sections[name] = (offset, size)
                    if name == ".debug_line":
                        has_debug_line = True
                    if name == ".note.gnu.build-id":
                        handle.seek(offset)
                        build_id = build_id or parse_build_id(handle.read(size))
            if build_id is None:
                for offset, size in note_regions:
                    handle.seek(offset)
                    build_id = parse_build_id(handle.read(size))
                    if build_id:
                        break
            return ElfInfo(str(path), segments, build_id, has_debug_line)
    except OSError as error:
        raise FlameError(f"cannot read {path}: {error}") from error


def parse_build_id(data):
    position = 0
    while position + 12 <= len(data):
        namesz = int.from_bytes(data[position:position + 4], "little")
        descsz = int.from_bytes(data[position + 4:position + 8], "little")
        note_type = int.from_bytes(data[position + 8:position + 12], "little")
        position += 12
        name_end = position + namesz
        name = data[position:name_end].rstrip(b"\0")
        position = (name_end + 3) & ~3
        desc_end = position + descsz
        desc = data[position:desc_end]
        position = (desc_end + 3) & ~3
        if note_type == 3 and name == b"GNU" and desc:
            return desc.hex()
    return None


def parse_proc_stat(text):
    end = text.rfind(")")
    if end < 0:
        raise ValueError("missing comm terminator")
    start = text.find("(")
    if start < 0 or start > end:
        raise ValueError("missing comm opener")
    comm = text[start + 1:end]
    rest = text[end + 1:].split()
    if len(rest) < 13:
        raise ValueError("short stat line")
    utime = int(rest[11])
    stime = int(rest[12])
    return comm, utime, stime


def clock_ticks():
    try:
        return os.sysconf("SC_CLK_TCK")
    except (AttributeError, ValueError, OSError):
        return 100


def stat_cpu_seconds(utime, stime):
    return (utime + stime) / float(clock_ticks())


def read_proc_stat_file(path):
    try:
        text = Path(path).read_text(encoding="utf-8", errors="replace")
    except OSError:
        return None
    try:
        comm, utime, stime = parse_proc_stat(text)
    except ValueError:
        return None
    return {
        "comm": comm,
        "utime": utime,
        "stime": stime,
        "cpu_seconds": stat_cpu_seconds(utime, stime),
    }


def read_process_stat(pid):
    return read_proc_stat_file(f"/proc/{pid}/stat")


def read_threads(pid):
    base = Path(f"/proc/{pid}/task")
    try:
        entries = sorted(base.iterdir(), key=lambda item: int(item.name))
    except (OSError, ValueError):
        return {}
    result = {}
    for entry in entries:
        if not entry.name.isdigit():
            continue
        stat = read_proc_stat_file(entry / "stat")
        if stat is not None:
            result[int(entry.name)] = stat
    return result


def snapshot_target(pid):
    stamp = time.monotonic()
    return {"monotonic": stamp, "process": read_process_stat(pid), "threads": read_threads(pid)}


def thread_comm(entry, fallback=""):
    name = entry.get("comm") if entry else None
    if not name:
        name = fallback
    return str(name)[:THREAD_COMM_LIMIT]


def merge_thread_stats(before, after, wall_seconds):
    before_threads = before.get("threads") or {}
    after_threads = after.get("threads") or {}
    result = []
    for tid in sorted(set(before_threads) | set(after_threads)):
        old = before_threads.get(tid)
        new = after_threads.get(tid)
        comm = thread_comm(new or old or {}, "")
        entry = {
            "tid": tid,
            "comm": comm,
            "utime_before": None if old is None else old["utime"],
            "stime_before": None if old is None else old["stime"],
            "utime_after": None if new is None else new["utime"],
            "stime_after": None if new is None else new["stime"],
            "cpu_before": None if old is None else old["cpu_seconds"],
            "cpu_after": None if new is None else new["cpu_seconds"],
            "cpu_seconds": None,
            "busy_pct": None,
            "born": old is None and new is not None,
            "ended": old is not None and new is None,
        }
        if new is not None:
            base = old["cpu_seconds"] if old is not None else 0.0
            delta = max(0.0, new["cpu_seconds"] - base)
            entry["cpu_seconds"] = delta
            if wall_seconds > 0:
                entry["busy_pct"] = min(100.0, 100.0 * delta / wall_seconds)
        result.append(entry)
    return result


def process_cpu_delta(before, after, wall_seconds):
    old = before.get("process") or {}
    new = after.get("process") or {}
    before_cpu = old.get("cpu_seconds")
    after_cpu = new.get("cpu_seconds")
    result = {
        "cpu_before": before_cpu,
        "cpu_after": after_cpu,
        "cpu_seconds": None,
        "utime_before": old.get("utime"),
        "stime_before": old.get("stime"),
        "utime_after": new.get("utime"),
        "stime_after": new.get("stime"),
    }
    if after_cpu is not None:
        base = before_cpu if before_cpu is not None else 0.0
        result["cpu_seconds"] = max(0.0, after_cpu - base)
    return result


def thread_base_name(comm):
    name = str(comm or "").strip()[:THREAD_COMM_LIMIT]
    match = THREAD_NUMBER_RE.match(name)
    if match and match.group(1):
        return match.group(1)
    return name


def ensure_linux():
    if not sys.platform.startswith("linux") or not Path("/proc").is_dir():
        raise FlameError("flame recording requires Linux with /proc and perf")


def require_perf():
    path = shutil.which("perf")
    if not path:
        raise FlameError(
            "perf not found on PATH; install perf (for example the linux-tools or perf "
            "package) to record")
    return path


def parse_debug_address(address):
    text = str(address or "").strip()
    if not text:
        return None
    if text.startswith("["):
        end = text.find("]")
        if end < 0 or end + 1 >= len(text) or text[end + 1] != ":":
            return None
        host = text[1:end]
        port_text = text[end + 2:]
    elif ":" in text:
        host, _separator, port_text = text.rpartition(":")
    else:
        host = "127.0.0.1"
        port_text = text
    try:
        port = int(port_text)
    except ValueError:
        return None
    if port <= 0 or port > 65535:
        return None
    return host or "127.0.0.1", port


def _decode_proc_ip(hex_address, family):
    raw = bytes.fromhex(hex_address)
    if family == 4:
        return socket.inet_ntop(socket.AF_INET, raw[::-1])
    chunks = b"".join(raw[index:index + 4][::-1] for index in range(0, 16, 4))
    return socket.inet_ntop(socket.AF_INET6, chunks)


def find_pid_for_debug_address(address, proc_root="/proc"):
    parsed = parse_debug_address(address)
    if parsed is None:
        return None
    host, port = parsed
    hosts = {host}
    if host in ("localhost", ""):
        hosts.update(("127.0.0.1", "::1"))
    try:
        for info in socket.getaddrinfo(host, None, type=socket.SOCK_STREAM):
            address_text = str(info[4][0]).split("%", 1)[0]
            hosts.add(address_text)
    except OSError:
        pass
    inodes = set()
    root = Path(proc_root)
    for name, family in (("tcp", 4), ("tcp6", 6)):
        path = root / "net" / name
        try:
            lines = path.read_text(encoding="utf-8", errors="replace").splitlines()
        except OSError:
            continue
        for line in lines[1:]:
            parts = line.split()
            if len(parts) < 10 or parts[3] != "0A":
                continue
            local, separator, port_hex = parts[1].partition(":")
            if not separator:
                continue
            try:
                if int(port_hex, 16) != port:
                    continue
                local_ip = _decode_proc_ip(local, family)
            except (ValueError, OSError):
                continue
            if local_ip not in hosts and local_ip not in ("0.0.0.0", "::"):
                continue
            inode = parts[9]
            if inode.isdigit() and int(inode) > 0:
                inodes.add(inode)
    if not inodes:
        return None
    try:
        entries = sorted(root.iterdir(), key=lambda item: item.name)
    except OSError:
        return None
    for entry in entries:
        if not entry.name.isdigit():
            continue
        try:
            fds = list((entry / "fd").iterdir())
        except OSError:
            continue
        for fd in fds:
            try:
                target = os.readlink(fd)
            except OSError:
                continue
            if target.startswith("socket:[") and target.endswith("]") and \
                    target[8:-1] in inodes:
                return int(entry.name)
    return None


def pid_exists(pid):
    return Path(f"/proc/{pid}").is_dir()


def query_debug_status(timeout=1.5, script=None, runner=None, address=None):
    script = Path(script) if script else ROOT / "tools" / "nx2" / "debug_mcp.py"
    result = {
        "available": False,
        "presents": None,
        "graphics_path": None,
        "note": "debug server unavailable",
        "monotonic": None,
    }
    if not script.is_file():
        result["note"] = "debug_mcp.py not found"
        return result
    command = [sys.executable, "-I", str(script)]
    if address:
        command.extend(["--server", str(address)])
    command.extend([
        "--call", '{"method":"status","params":{"fps_window_ms":0}}',
    ])
    run = runner or (lambda cmd: subprocess.run(
        cmd, capture_output=True, text=True, timeout=timeout, cwd=str(ROOT), check=False))
    try:
        completed = run(command)
    except (OSError, subprocess.SubprocessError) as error:
        result["note"] = f"debug server did not answer: {error}"
        return result
    answered_at = time.monotonic()
    stdout = getattr(completed, "stdout", "") or ""
    try:
        payload = json.loads(stdout)
    except ValueError:
        text = (getattr(completed, "stderr", "") or stdout).strip()
        result["note"] = f"debug server did not answer: {text[:160]}"
        return result
    if not isinstance(payload, dict) or payload.get("error"):
        message = payload.get("error") if isinstance(payload, dict) else stdout.strip()
        result["note"] = f"debug server did not answer: {str(message)[:160]}"
        return result
    presents = payload.get("presents")
    graphics_path = payload.get("graphics_path")
    result["available"] = True
    result["presents"] = presents if isinstance(presents, int) and not isinstance(presents, bool) else None
    result["graphics_path"] = graphics_path if isinstance(graphics_path, str) else None
    result["note"] = "debug server answered"
    result["monotonic"] = answered_at
    return result


def conda_prefixes(path_value=None):
    value = os.environ.get("PATH", "") if path_value is None else path_value
    prefixes = []
    for entry in value.split(os.pathsep):
        if not entry:
            continue
        lowered = entry.lower()
        if "conda" not in lowered and "mamba" not in lowered:
            continue
        path = Path(entry)
        prefix = path.parent if path.name in ("bin", "condabin", "Scripts") else path
        text = str(prefix)
        if text not in prefixes:
            prefixes.append(text)
    return prefixes


def build_instructions(path_value=None):
    prefixes = conda_prefixes(path_value)
    ignore = ""
    if prefixes:
        ignore = f" \\\n    -DCMAKE_IGNORE_PREFIX_PATH=\"{';'.join(prefixes)}\""
    return (
        "Build a profiling binary with frame pointers and line tables in a second folder:\n"
        "\n"
        "  cmake -S . -B build-profile -G Ninja -DCMAKE_BUILD_TYPE=Release \\\n"
        "    -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ \\\n"
        "    -DCMAKE_C_FLAGS=\"-fno-omit-frame-pointer -gline-tables-only\" \\\n"
        "    -DCMAKE_CXX_FLAGS=\"-fno-omit-frame-pointer -gline-tables-only\" \\\n"
        "    -DYUZU_TESTS=OFF" + ignore + "\n"
        "  ninja -C build-profile -j$(nproc) yuzu eden-cli\n"
        "\n"
        "Then run build-profile/bin/eglantine or build-profile/bin/eden-cli and record that process.\n"
        "The normal build/bin binaries have no frame pointers, so their stacks are mostly one frame.\n"
        "Pass --any-build to record another build anyway; module attribution needs the line tables.\n"
        "If Miniconda or another toolchain is on PATH, add -DCMAKE_IGNORE_PREFIX_PATH=<its prefix>:\n"
        "CMake otherwise takes its fmt library and the link fails with undefined pcre2 symbols."
        + (
            "\nDetected conda on PATH: " + ", ".join(prefixes)
            if prefixes else ""
        )
    )


def command_build_help(args=None):
    print(build_instructions())
    return 0


def default_output_dir(prefix=""):
    base = os.environ.get("XDG_STATE_HOME")
    if not base:
        base = str(Path.home() / ".local" / "state")
    directory = Path(base) / "eglantine" / "flame"
    stamp = datetime.datetime.now().strftime("%Y%m%d-%H%M%S")
    name = f"{prefix}-{stamp}" if prefix else stamp
    candidate = directory / name
    counter = 1
    while candidate.exists():
        candidate = directory / f"{name}-{counter}"
        counter += 1
    return candidate


def resolve_target(pid, debug_address=None):
    if pid is not None:
        if not Path(f"/proc/{pid}").is_dir():
            raise FlameError(f"no process with pid {pid}")
    else:
        if debug_address:
            found = find_pid_for_debug_address(debug_address)
            if found is not None and Path(f"/proc/{found}").is_dir():
                pid = found
        if pid is None:
            running = lab_ctl_helper().running_emulators()
            if not running:
                raise FlameError(
                    "no running eglantine or eden-cli process found; start one or pass --pid")
            if len(running) > 1:
                listing = ", ".join(f"{item[0]} ({item[1]})" for item in running)
                raise FlameError(
                    f"several emulator processes are running: {listing}; pass --pid")
            pid = running[0][0]
    try:
        binary = os.readlink(f"/proc/{pid}/exe")
    except OSError as error:
        raise FlameError(f"cannot read executable of pid {pid}: {error}") from error
    if binary.endswith(" (deleted)"):
        binary = binary[:-10]
    if not Path(binary).is_file():
        raise FlameError(f"executable {binary} is missing; rebuild and restart the process")
    return int(pid), binary


def git_commit():
    try:
        result = subprocess.run(
            ["git", "rev-parse", "HEAD"], cwd=str(ROOT), capture_output=True,
            text=True, timeout=5, check=False)
    except (OSError, subprocess.SubprocessError):
        return None
    if result.returncode != 0:
        return None
    commit = result.stdout.strip()
    return commit or None


def read_perf_cpu(pid):
    stat = read_proc_stat_file(f"/proc/{pid}/stat")
    return None if stat is None else stat["cpu_seconds"]


def stop_perf_process(proc, last_cpu):
    if proc.poll() is None:
        try:
            proc.send_signal(signal.SIGINT)
        except (OSError, ProcessLookupError):
            pass
        stop_deadline = time.monotonic() + 8.0
        while proc.poll() is None and time.monotonic() < stop_deadline:
            cpu = read_perf_cpu(proc.pid)
            if cpu is not None:
                last_cpu = cpu
            time.sleep(0.01)
        if proc.poll() is None:
            proc.kill()
    try:
        stderr = proc.stderr.read() if proc.stderr is not None else ""
        returncode = proc.wait(timeout=5)
    except (OSError, subprocess.SubprocessError):
        stderr = ""
        returncode = proc.wait()
    return last_cpu, stderr or "", returncode


def wait_perf_record(proc, seconds, on_stop=None):
    start = time.monotonic()
    deadline = start + seconds
    last_cpu = 0.0
    timed_out = False
    interrupted = False
    stopped_at = None
    try:
        while True:
            returncode = proc.poll()
            cpu = read_perf_cpu(proc.pid)
            if cpu is not None:
                last_cpu = cpu
            if returncode is not None:
                stopped_at = time.monotonic()
                break
            now = time.monotonic()
            if now >= deadline:
                timed_out = True
                stopped_at = now
                break
            time.sleep(0.02)
    except KeyboardInterrupt:
        interrupted = True
        stopped_at = time.monotonic()
    after_capture = on_stop() if on_stop is not None else None
    last_cpu, stderr, returncode = stop_perf_process(proc, last_cpu)
    ended = stopped_at if stopped_at is not None else time.monotonic()
    return {
        "wall_seconds": max(0.0, ended - start),
        "perf_cpu_seconds": last_cpu,
        "stderr": stderr,
        "returncode": returncode,
        "timed_out": timed_out,
        "interrupted": interrupted,
        "after_capture": after_capture,
    }


def count_lost_samples(perf_data, runner=None):
    command = [
        "perf", "script", "-i", str(perf_data), "--show-lost-events",
        "-F", "comm,tid,time,period", "-G",
    ]
    run = runner or (lambda cmd: subprocess.run(
        cmd, capture_output=True, text=True, check=False))
    try:
        completed = run(command)
    except (OSError, subprocess.SubprocessError):
        return None
    if getattr(completed, "returncode", 1) != 0:
        return None
    total = 0
    for line in (getattr(completed, "stdout", "") or "").splitlines():
        if "PERF_RECORD_LOST" not in line:
            continue
        fields = line.rsplit(None, 1)
        if fields and fields[-1].isdigit():
            total += int(fields[-1])
    return total


def status_snapshot(debug_address=None, status_provider=None):
    if status_provider is not None:
        return status_provider()
    return query_debug_status(address=debug_address)


def debug_server_summary(status_before, status_after):
    presents_before = status_before.get("presents")
    presents_after = status_after.get("presents")
    presents = None
    if isinstance(presents_before, int) and isinstance(presents_after, int) \
            and presents_after >= presents_before:
        presents = presents_after - presents_before
    available = bool(status_before.get("available") or status_after.get("available"))
    note = status_after.get("note") if not status_after.get("available") \
        else status_before.get("note")
    if not available:
        note = status_after.get("note") or status_before.get("note")
    return {
        "available": available,
        "presents_before": presents_before,
        "presents_after": presents_after,
        "presents": presents,
        "graphics_path_before": status_before.get("graphics_path"),
        "graphics_path_after": status_after.get("graphics_path"),
        "note": note,
    }


def record_flame(seconds, pid=None, rate=DEFAULT_RATE, out=None, any_build=False,
                 max_size=DEFAULT_MAX_SIZE, debug_address=None, status_provider=None,
                 popen=None, warn=None, runner=None):
    ensure_linux()
    require_perf()
    if debug_address:
        pid, binary = resolve_target(pid, debug_address=debug_address)
    else:
        pid, binary = resolve_target(pid)
    elf = parse_elf(binary)
    if not elf.has_debug_line and not any_build:
        raise FlameError(
            f"{binary} has no line tables (.debug_line), so it is not the "
            "frame-pointer profiling build.\n\n" + build_instructions()
            + "\n\n(flame.py build-help prints these commands.)")
    try:
        seconds = float(seconds)
    except (TypeError, ValueError) as error:
        raise FlameError("--seconds must be positive") from error
    if seconds <= 0:
        raise FlameError("--seconds must be positive")
    try:
        rate = int(rate)
    except (TypeError, ValueError) as error:
        raise FlameError("--rate must be positive") from error
    if rate <= 0:
        raise FlameError("--rate must be positive")
    out = Path(out).expanduser() if out else default_output_dir()
    out.mkdir(parents=True, exist_ok=True)
    perf_data = out / "perf.data"
    warnings = []
    if any_build and not elf.has_debug_line:
        warnings.append(
            "recorded with --any-build on a binary without .debug_line: module attribution is poor")
        if warn is not None:
            warn("flame: warning: binary has no line tables; recording anyway because of --any-build")
    if elf.build_id is None:
        warnings.append("binary has no build id")
    status_before = status_snapshot(debug_address=debug_address,
                                    status_provider=status_provider)
    before = snapshot_target(pid)
    command = [
        "perf", "record", "-p", str(pid), "-e", "cycles:u", "-F", str(rate),
        "--user-callchains", "-g", "-o", str(perf_data), f"--max-size={max_size}",
    ]
    children_before = resource.getrusage(resource.RUSAGE_CHILDREN)
    launcher = popen or subprocess.Popen
    try:
        proc = launcher(
            command, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True)
    except OSError as error:
        raise FlameError(f"cannot start perf: {error}") from error
    result = wait_perf_record(
        proc, seconds, on_stop=lambda: snapshot_target(pid))
    children_after = resource.getrusage(resource.RUSAGE_CHILDREN)
    perf_cpu = max(
        float(result.get("perf_cpu_seconds") or 0.0),
        (children_after.ru_utime + children_after.ru_stime)
        - (children_before.ru_utime + children_before.ru_stime))
    result["perf_cpu_seconds"] = perf_cpu
    interrupted = bool(result.get("interrupted"))
    after = result.get("after_capture") or snapshot_target(pid)
    if after.get("process") is None:
        warnings.append(
            "target exited before the end snapshot; thread busy percentages are incomplete")
    status_after = status_snapshot(
        debug_address=debug_address, status_provider=status_provider)
    stderr = result["stderr"]
    size_limit_hit = "size limit reached" in stderr.lower()
    if result["returncode"] not in (0, None) and not perf_data.exists():
        raise FlameError(f"perf record failed: {stderr.strip()}")
    if not perf_data.exists() or perf_data.stat().st_size == 0:
        raise FlameError(f"perf did not write {perf_data}: {stderr.strip()}")
    if size_limit_hit:
        warnings.append(f"perf.data reached the size limit {max_size}; recording ended early")
    if interrupted:
        warnings.append("recording ended early by Ctrl+C")
    wall_seconds = result["wall_seconds"]
    snapshot_before_mono = before.get("monotonic")
    snapshot_after_mono = after.get("monotonic")
    snapshot_seconds = None
    if snapshot_before_mono is not None and snapshot_after_mono is not None:
        snapshot_seconds = max(0.0, snapshot_after_mono - snapshot_before_mono)
    if not snapshot_seconds:
        snapshot_seconds = wall_seconds
    status_before_mono = status_before.get("monotonic")
    status_after_mono = status_after.get("monotonic")
    status_seconds = None
    if status_before_mono is not None and status_after_mono is not None:
        status_seconds = max(0.0, status_after_mono - status_before_mono)
    threads = merge_thread_stats(before, after, snapshot_seconds)
    process = process_cpu_delta(before, after, snapshot_seconds)
    lost = count_lost_samples(perf_data, runner=runner)
    if lost is None:
        warnings.append("could not read lost sample count from perf.data")
    debug_server = debug_server_summary(status_before, status_after)
    meta = {
        "version": 1,
        "recorded_at": datetime.datetime.now().isoformat(timespec="seconds"),
        "wall_seconds": wall_seconds,
        "rate": rate,
        "pid": pid,
        "binary": binary,
        "build_id": elf.build_id,
        "has_line_tables": elf.has_debug_line,
        "any_build": bool(any_build),
        "repo_root": str(ROOT),
        "git_commit": git_commit(),
        "perf_cpu_seconds": result["perf_cpu_seconds"],
        "lost_samples": lost,
        "max_size": max_size,
        "size_limit_hit": size_limit_hit,
        "interrupted": bool(interrupted),
        "timing": {
            "snapshot_before_monotonic": snapshot_before_mono,
            "snapshot_after_monotonic": snapshot_after_mono,
            "snapshot_seconds": snapshot_seconds,
            "status_before_monotonic": status_before_mono,
            "status_after_monotonic": status_after_mono,
            "status_seconds": status_seconds,
        },
        "process": process,
        "threads": threads,
        "debug_server": debug_server,
        "warnings": warnings,
    }
    (out / "meta.json").write_text(json.dumps(meta, indent=2) + "\n", encoding="utf-8")
    return {
        "directory": out,
        "binary": binary,
        "wall_seconds": wall_seconds,
        "rate": rate,
        "lost": lost,
        "process": process,
        "perf_cpu_seconds": result["perf_cpu_seconds"],
        "debug_server": debug_server,
        "size_limit_hit": size_limit_hit,
        "max_size": max_size,
        "warnings": warnings,
        "meta": meta,
    }


def run_record(args):
    try:
        recorded = record_flame(
            args.seconds, pid=args.pid, rate=args.rate, out=args.out,
            any_build=args.any_build, max_size=args.max_size,
            debug_address=os.environ.get("EDEN_NX2_DEBUG_SERVER") or None,
            warn=lambda message: print(message, file=sys.stderr))
    except FlameError as error:
        print(f"flame: {error}", file=sys.stderr)
        return 1
    out = recorded["directory"]
    process = recorded["process"]
    debug_server = recorded["debug_server"]
    print(f"wrote {out}")
    print(f"binary: {recorded['binary']}")
    print(f"wall: {recorded['wall_seconds']:.2f} s, rate: {recorded['rate']} Hz, "
          f"lost samples: {recorded['lost']}")
    cpu_text = (
        f"{process['cpu_seconds']:.2f} s" if process["cpu_seconds"] is not None else "unavailable")
    print(f"process CPU: {cpu_text}, perf CPU: {recorded['perf_cpu_seconds']:.2f} s")
    if debug_server["available"]:
        presents_text = debug_server["presents"]
        if presents_text is None:
            presents_text = "unavailable"
        print(f"presents: {presents_text}")
    else:
        print(f"presents: unavailable ({debug_server['note']})")
    if recorded["size_limit_hit"]:
        print(f"warning: perf.data hit the size limit {recorded['max_size']}")
    print(f"next: python3 -I tools/nx2/flame.py report {out}")
    return 0


def perf_script_error(perf_data, stderr):
    detail = (stderr or "").strip()
    return (
        f"cannot read {perf_data}: perf.data is missing, empty, truncated or not a valid "
        f"perf.data file ({detail or 'no detail'})")


def read_perf_script(perf_data, runner=None):
    path = Path(perf_data)
    if not path.exists():
        raise FlameError(f"cannot read {path}: perf.data is missing or truncated")
    if path.stat().st_size == 0:
        raise FlameError(f"cannot read {path}: perf.data is empty or truncated")
    command = [
        "perf", "script", "-i", str(path), "--no-inline", "--show-lost-events",
        "-F", "comm,tid,time,period,ip,sym,symoff,dso,dsoff",
    ]
    run = runner or (lambda cmd: subprocess.run(
        cmd, capture_output=True, text=True, check=False))
    try:
        completed = run(command)
    except (OSError, subprocess.SubprocessError) as error:
        raise FlameError(f"cannot run perf script: {error}") from error
    returncode = getattr(completed, "returncode", 0)
    stdout = getattr(completed, "stdout", "") or ""
    stderr = getattr(completed, "stderr", "") or ""
    if returncode != 0:
        raise FlameError(perf_script_error(path, stderr or stdout))
    lowered = stderr.lower()
    if "truncated" in lowered or "incomplete" in lowered:
        raise FlameError(perf_script_error(path, stderr))
    return stdout


def parse_perf_script(text):
    samples = []
    lost = 0
    guest_ranges = []
    current = None
    for raw_line in text.splitlines():
        line = raw_line.rstrip("\r\n")
        if not line.strip():
            if current is not None:
                samples.append(RawSample(current["comm"], current["tid"], current["time"],
                                         current["period"], tuple(current["frames"])))
                current = None
            continue
        if line[0].isspace():
            if current is None:
                continue
            frame = parse_perf_frame(line)
            if frame is not None:
                current["frames"].append(frame)
            continue
        if current is not None:
            samples.append(RawSample(current["comm"], current["tid"], current["time"],
                                     current["period"], tuple(current["frames"])))
            current = None
        match = re.match(r"^(.*?)\s+(\d+)\s+(\d+\.\d+):\s*(.*)$", line)
        if not match:
            continue
        comm = match.group(1).strip()
        tid = int(match.group(2))
        timestamp = float(match.group(3))
        rest = match.group(4).strip()
        if rest.startswith("PERF_RECORD_LOST"):
            numbers = re.search(r"lost\s+(\d+)", rest)
            if numbers:
                lost += int(numbers.group(1))
            continue
        if rest.startswith("PERF_RECORD_MMAP2"):
            entry = parse_mmap_event(rest)
            if entry is not None:
                guest_ranges.append(entry)
            continue
        if rest.startswith("PERF_RECORD_"):
            continue
        period = 1
        if rest:
            token = rest.split()[0]
            if token.isdigit():
                period = int(token)
        current = {"comm": comm, "tid": tid, "time": timestamp, "period": period, "frames": []}
    if current is not None:
        samples.append(RawSample(current["comm"], current["tid"], current["time"],
                                 current["period"], tuple(current["frames"])))
    return ParsedScript(samples, lost, guest_ranges)


def parse_perf_frame(line):
    text = line.strip()
    match = re.match(r"^([0-9a-fA-F]+)\s+(.*)$", text)
    if not match:
        return None
    ip = int(match.group(1), 16)
    rest = match.group(2)
    open_paren = rest.rfind(" (")
    if open_paren < 0:
        return None
    sym_part = rest[:open_paren].strip()
    dso_part = rest[open_paren + 2:].strip()
    if dso_part.endswith(")"):
        dso_part = dso_part[:-1]
    if dso_part == "inlined":
        return None
    dsoff = None
    dso_match = re.match(r"^(.*)\+0x([0-9a-fA-F]+)$", dso_part)
    if dso_match:
        dso_part = dso_match.group(1)
        dsoff = int(dso_match.group(2), 16)
    symoff = 0
    sym = sym_part
    sym_match = re.match(r"^(.*)\+0x([0-9a-fA-F]+)$", sym_part)
    if sym_match:
        sym = sym_match.group(1)
        symoff = int(sym_match.group(2), 16)
    return PerfFrame(ip, sym.strip(), symoff, dso_part.strip(), dsoff)


def parse_mmap_event(rest):
    match = re.match(
        r"PERF_RECORD_MMAP2\s+\d+/\d+:\s+\[(0x[0-9a-fA-F]+)\((0x[0-9a-fA-F]+)\)[^\]]*\]:\s*(\S+)\s*(.*)$",
        rest)
    if not match:
        return None
    start = int(match.group(1), 16)
    size = int(match.group(2), 16)
    perms = match.group(3)
    name = match.group(4).strip()
    if "x" not in perms:
        return None
    if name == "//anon" or name.startswith("/memfd:") or name == "[anon]":
        return (start, start + size, name)
    return None


def find_symbolizer():
    path = shutil.which("llvm-symbolizer")
    if path:
        return path
    for candidate in ("/usr/bin/llvm-symbolizer", "/usr/local/bin/llvm-symbolizer"):
        if Path(candidate).is_file():
            return candidate
    raise FlameError("llvm-symbolizer not found; install LLVM or add llvm-symbolizer to PATH")


def same_source_file(first, second):
    def normalize(value):
        return posixpath.normpath(str(value or "").replace("\\", "/").strip())
    left = normalize(first)
    right = normalize(second)
    if not left or not right:
        return False
    if left == right:
        return True
    if not left.startswith("/") and right.endswith("/" + left):
        return True
    if not right.startswith("/") and left.endswith("/" + right):
        return True
    return False


def positive_line(value):
    try:
        number = int(value)
    except (TypeError, ValueError):
        return None
    return number if number > 0 else None


def run_symbolizer_query(tool, binary, addresses, inlines):
    command = [tool, f"--obj={binary}", "--demangle", "--output-style=JSON"]
    if inlines:
        command.append("--inlines")
    text = "\n".join(hex(address) for address in addresses) + "\n"
    try:
        completed = subprocess.run(
            command, input=text, capture_output=True, text=True, check=False, timeout=600)
    except (OSError, subprocess.SubprocessError) as error:
        raise FlameError(f"llvm-symbolizer failed: {error}") from error
    if completed.returncode != 0 and not completed.stdout.strip():
        raise FlameError(
            f"llvm-symbolizer failed on {binary}: {completed.stderr.strip()}")
    parsed = []
    for line in completed.stdout.splitlines():
        if not line.strip():
            continue
        try:
            parsed.append(json.loads(line))
        except ValueError:
            continue
    return parsed


def symbolize_addresses(binary, addresses, symbolizer=None):
    if not addresses:
        return {}
    tool = symbolizer or find_symbolizer()
    parsed = run_symbolizer_query(tool, binary, addresses, True)
    raw_by_address = {}
    for index, address in enumerate(addresses):
        payload = parsed[index] if index < len(parsed) else None
        if payload is None:
            for candidate in parsed:
                try:
                    if int(candidate.get("Address", "0"), 16) == address:
                        payload = candidate
                        break
                except (TypeError, ValueError):
                    continue
        items = []
        if payload is not None:
            for item in payload.get("Symbol") or []:
                function = str(item.get("FunctionName") or "").strip()
                filename = str(item.get("FileName") or "").strip()
                line = positive_line(item.get("Line"))
                start_line = positive_line(item.get("StartLine"))
                start_file = str(item.get("StartFileName") or "").strip()
                if function in ("?", "??"):
                    function = ""
                if filename in ("?", "??"):
                    filename = ""
                if start_file in ("?", "??"):
                    start_file = ""
                start_address_text = str(item.get("StartAddress") or "").strip()
                start_address = None
                if start_address_text:
                    try:
                        start_address = int(start_address_text, 16)
                    except ValueError:
                        start_address = None
                if not function and not filename:
                    continue
                items.append({
                    "function": function,
                    "file": filename,
                    "line": line,
                    "start_line": start_line,
                    "start_file": start_file,
                    "start_address": start_address,
                })
        raw_by_address[address] = items
    start_addresses = set()
    for items in raw_by_address.values():
        for item in items:
            if item["start_line"] is None and item["start_address"] is not None:
                start_addresses.add(item["start_address"])
    start_lines = {}
    if start_addresses:
        for payload in run_symbolizer_query(tool, binary, sorted(start_addresses), False):
            try:
                address = int(payload.get("Address", "0"), 16)
            except (TypeError, ValueError):
                continue
            for item in payload.get("Symbol") or []:
                line = positive_line(item.get("Line"))
                if line:
                    start_lines[address] = line
                    break
    result = {}
    lambda_pattern = re.compile(r"lambda at (.*):(\d+):(\d+)")
    for address, items in raw_by_address.items():
        tokens = []
        for item in items:
            for match in lambda_pattern.finditer(item["function"]):
                tokens.append((match.group(1), int(match.group(2))))
        frames = []
        for item in items:
            start_line = item["start_line"]
            start_file = item["start_file"]
            if start_line is None and item["start_address"] is not None:
                resolved = start_lines.get(item["start_address"])
                if resolved is not None:
                    start_line = resolved
                    start_file = start_file or item["file"]
            if start_line is None and is_ambiguous_function_name(item["function"]):
                candidates = [
                    (path, line) for path, line in tokens
                    if same_source_file(path, item["file"])
                    and (item["line"] is None or line <= item["line"])
                ]
                if candidates:
                    path, line = max(candidates, key=lambda pair: (pair[1], pair[0]))
                    start_line = line
                    start_file = start_file or path
            frames.append((item["function"], item["file"], item["line"], start_line,
                           start_file or None))
        result[address] = frames
    return result


def is_binary_dso(dso, binary):
    if not binary:
        return False
    clean = normalize_dso(dso)
    wanted = normalize_dso(binary)
    if clean == wanted:
        return True
    try:
        return os.path.realpath(clean) == os.path.realpath(wanted)
    except OSError:
        return False


def is_gpu_driver_dso(dso):
    base = basename_dso(dso)
    return any(base.startswith(prefix) for prefix in GPU_DRIVER_PREFIXES)


def is_video_decode_dso(dso):
    base = basename_dso(dso)
    return any(base.startswith(prefix) for prefix in VIDEO_DECODE_PREFIXES)


def is_guest_dso(dso):
    clean = normalize_dso(dso)
    if clean in ("//anon", "[anon]", "[JIT]"):
        return True
    if clean.startswith("/memfd:") or "/memfd:" in clean:
        return True
    if PERF_MAP_RE.search(clean):
        return True
    return False


def in_guest_range(ip, guest_ranges):
    for start, end, _name in guest_ranges:
        if start <= ip < end:
            return True
    return False


def dso_bucket(dso, ip=None, guest_ranges=()):
    clean = normalize_dso(dso)
    if is_guest_dso(clean) or (ip is not None and in_guest_range(ip, guest_ranges or ())):
        return SPECIAL_GUEST
    if clean in ("", "[unknown]") or clean.endswith("[unknown]"):
        return SPECIAL_UNKNOWN
    if is_gpu_driver_dso(clean):
        return SPECIAL_GPU
    if is_video_decode_dso(clean):
        return SPECIAL_VIDEO
    if clean in ("[vdso]", "[vsyscall]"):
        return SPECIAL_SYSTEM
    if clean.startswith("[") and clean.endswith("]"):
        return SPECIAL_UNKNOWN
    if "/" in clean or ".so" in clean.lower() or "\\" in clean:
        return SPECIAL_SYSTEM
    return SPECIAL_UNKNOWN


@functools.lru_cache(maxsize=8192)
def classified_source_path(root, file_name):
    if not file_name:
        return None
    path = str(file_name).replace("\\", "/").strip()
    if not path or path in ("?", "??"):
        return None
    root_posix = Path(root).resolve().as_posix().rstrip("/")
    if path.startswith("/"):
        normalized = posixpath.normpath(path)
        if normalized.startswith(root_posix + "/"):
            return normalized[len(root_posix) + 1:]
        if normalized == root_posix:
            return ""
        return None
    normalized = posixpath.normpath(path)
    if normalized == ".." or normalized.startswith("../"):
        return None
    return normalized


def classify_source(root, modules, file_name):
    if not file_name:
        return SPECIAL_UNKNOWN
    helper = modules_helper()
    path = str(file_name).replace("\\", "/").strip()
    if not path or path in ("?", "??"):
        return SPECIAL_UNKNOWN
    normalized = posixpath.normpath(path) if path.startswith("/") else path
    if normalized == "/usr" or normalized.startswith("/usr/"):
        return SPECIAL_SYSTEM
    module = helper.module_for(root, path, modules=modules)
    if module is not None:
        return module["name"]
    relative = classified_source_path(root, path)
    if relative is None:
        return SPECIAL_THIRD
    if relative == "src" or relative.startswith("src/"):
        return BUCKET_ROOT
    return SPECIAL_THIRD


def classify_main_symbol(function, file_name, root, modules):
    base = frame_function_base(function)
    if not file_name and base in ("_init", "_fini"):
        return SPECIAL_SYSTEM
    return classify_source(root, modules, file_name)


def default_function_for_bucket(bucket):
    if bucket == SPECIAL_GUEST:
        return "[guest code]"
    return "[unknown]"


def frame_function_base(function):
    text = str(function or "").strip().replace("(anonymous namespace)::", "")
    if not text:
        return ""
    for index, char in enumerate(text):
        if char == "(" and index > 0:
            previous = text[index - 1]
            if previous.isalnum() or previous in (">", "_", "~"):
                depth = 0
                prefix = text[:index]
                if prefix.endswith("operator"):
                    continue
                return prefix
    return text


@functools.lru_cache(maxsize=8192)
def frame_is_wait_function(frame, root):
    relative = classified_source_path(root, frame.start_file or frame.file)
    if relative is None:
        return False
    base = frame_function_base(frame.function)
    for path, name in WAIT_FUNCTIONS:
        if relative != path:
            continue
        leaf = name.split("::")[-1]
        if base == name or base.endswith("::" + name) or base == leaf \
                or base.endswith("::" + leaf):
            return True
    return False


def symbol_query_address(vaddr, is_return):
    if is_return:
        return max(0, vaddr - 1)
    return vaddr


def charged_module_basic(frames, real_modules):
    if not frames:
        return SPECIAL_UNKNOWN
    innermost = frames[0].module
    has_video = False
    for frame in frames:
        bucket = frame.module
        if bucket == SPECIAL_VIDEO:
            has_video = True
        if bucket in real_modules:
            return bucket
        if bucket == SPECIAL_GUEST:
            return bucket
    if has_video:
        return SPECIAL_VIDEO
    return innermost


def classify_charged_detail(frames, real_modules, root=None):
    would_be = charged_module_basic(frames, real_modules)
    if not frames:
        return SPECIAL_UNKNOWN, would_be, None
    root = Path(root or ROOT)
    for frame in frames:
        if frame_is_wait_function(frame, root):
            return SPECIAL_WAITING, would_be, frame
        bucket = frame.module
        if bucket in real_modules:
            return bucket, None, None
        if bucket == SPECIAL_GUEST:
            return bucket, None, None
    return would_be, None, None


def classify_charged(frames, real_modules, root=None):
    charged, would_be, _wait_frame = classify_charged_detail(frames, real_modules, root)
    return charged, would_be


def charged_module(frames, real_modules, root=None):
    return classify_charged(frames, real_modules, root)[0]


def library_name(dso):
    text = normalize_dso(dso).replace("\\", "/")
    return text.rsplit("/", 1)[-1]


@functools.lru_cache(maxsize=8192)
def normalized_source_path(root, file_name):
    if not file_name:
        return ""
    path = str(file_name).replace("\\", "/").strip()
    if not path or path in ("?", "??"):
        return ""
    relative = classified_source_path(root, path)
    if relative is not None:
        return relative
    return posixpath.normpath(path)


def source_display_text(file_name):
    if not file_name:
        return ""
    if file_name.startswith("/"):
        return posixpath.basename(file_name)
    return file_name


def source_label(file_name, line, line_known=True):
    text = source_display_text(file_name)
    if not text:
        return ""
    if line:
        prefix = "" if line_known else "~"
        return f"{text}:{prefix}{line}"
    return text


def shorten_templates(name):
    text = str(name or "")
    out = []
    index = 0
    while index < len(text):
        if text[index] != "<":
            out.append(text[index])
            index += 1
            continue
        prefix = "".join(out)
        if prefix.endswith("operator") or prefix.endswith("operator<"):
            out.append(text[index])
            index += 1
            continue
        depth = 1
        cursor = index + 1
        while cursor < len(text) and depth > 0:
            if text[cursor] == "<":
                depth += 1
            elif text[cursor] == ">":
                depth -= 1
            cursor += 1
        out.append("<...>")
        index = cursor
    return "".join(out)


def function_base_name(raw):
    name = shorten_templates(str(raw or "").strip().replace("(anonymous namespace)::", ""))
    index = 0
    while index < len(name):
        if name[index] != "(":
            index += 1
            continue
        prefix = name[:index]
        if prefix.endswith("operator"):
            depth = 1
            cursor = index + 1
            while cursor < len(name) and depth > 0:
                if name[cursor] == "(":
                    depth += 1
                elif name[cursor] == ")":
                    depth -= 1
                cursor += 1
            index = cursor
            continue
        return prefix.rstrip()
    return name


def is_lambda_raw(raw):
    text = str(raw or "").strip()
    if "::$_" in text or "'lambda" in text:
        return True
    if text.startswith("std::"):
        return False
    base = function_base_name(text)
    leaf = base.split("::")[-1]
    simple = leaf.split("<")[0]
    return simple == "operator()"


def is_plumbing_function(raw):
    text = str(raw or "")
    if text.startswith("libstdc++.so") and text.endswith(" (no symbols)"):
        return True
    if any(fragment in text for fragment in PLUMBING_FRAGMENTS):
        return True
    return False


def is_plumbing_key(key):
    module, raw, file_name, _line = key if len(key) > 3 else (key[0], key[1], key[2], 0)
    if module == SPECIAL_GUEST:
        return False
    if is_plumbing_function(raw):
        return True
    normalized_file = str(file_name or "").replace("\\", "/")
    if "/include/c++/" in normalized_file:
        return True
    base_name = posixpath.basename(normalized_file)
    if base_name in PLUMBING_FILES:
        return True
    if base_name == "fiber.cpp" and (
            "Common::Fiber::Fiber" in raw or raw == "operator()"):
        return True
    if raw == "trampoline" and base_name == "make_x86_64_sysv_elf_gas.S":
        return True
    return False


def is_plumbing_frame(frame):
    if frame is None:
        return False
    if frame.module == SPECIAL_GUEST:
        return False
    raw = frame.function or ""
    if is_plumbing_function(raw):
        return True
    normalized_file = str(frame.start_file or frame.file or "").replace("\\", "/")
    if "/include/c++/" in normalized_file:
        return True
    base_name = posixpath.basename(normalized_file)
    if base_name in PLUMBING_FILES:
        return True
    if base_name == "fiber.cpp" and (
            "Common::Fiber::Fiber" in raw or raw == "operator()"):
        return True
    if raw == "trampoline" and base_name == "make_x86_64_sysv_elf_gas.S":
        return True
    return False


def is_ambiguous_function_name(raw):
    if not raw:
        return False
    if is_lambda_raw(raw) or is_useless_raw(raw):
        return True
    base = function_base_name(raw)
    return "::" not in base


def is_useless_raw(raw):
    if is_lambda_raw(raw):
        return True
    base = function_base_name(raw)
    if base in USELESS_NAMES:
        return True
    leaf = base.split("::")[-1]
    if leaf in USELESS_NAMES:
        return True
    simple = leaf.split("<")[0]
    return simple in USELESS_NAMES


def frame_key_line(frame):
    if frame.key_line is not None:
        return frame.key_line
    if frame.start_line is not None:
        return frame.start_line
    return 0


@functools.lru_cache(maxsize=16384)
def function_identity(frame, root):
    if not frame:
        return (SPECIAL_UNKNOWN, "unknown", "", 0)
    if frame.module == SPECIAL_GUEST:
        return (SPECIAL_GUEST, "guest code", "", 0)
    if frame_is_wait_function(frame, root):
        file_norm = normalized_source_path(root, frame.start_file or frame.file)
        return (SPECIAL_WAITING, frame.function or "wait", file_norm, frame_key_line(frame))
    if frame.module in (SPECIAL_VIDEO, SPECIAL_GPU):
        lib = library_name(frame.dso) or frame.module
        return (frame.module, f"{lib} (no symbols)", "", 0)
    raw = frame.function or ""
    if raw in ("", "[unknown]", "[guest code]"):
        lib = library_name(frame.dso)
        if lib and not lib.startswith("[") and frame.module in (
                SPECIAL_SYSTEM, SPECIAL_THIRD, SPECIAL_UNKNOWN):
            return (frame.module, f"{lib} (no symbols)", "", 0)
        if frame.module == SPECIAL_UNKNOWN:
            return (SPECIAL_UNKNOWN, "unknown", "", 0)
        if frame.module in (SPECIAL_SYSTEM, SPECIAL_THIRD):
            name = f"{lib} (no symbols)" if lib and not lib.startswith("[") else "unknown"
            return (frame.module, name, "", 0)
        return (frame.module, "unknown", "", 0)
    file_norm = normalized_source_path(root, frame.start_file or frame.file)
    return (frame.module, raw, file_norm, frame_key_line(frame))


def function_id(key):
    return "\x1f".join(str(part) for part in key)


def default_function_display(key):
    module = key[0]
    raw = key[1]
    if module == SPECIAL_GUEST:
        return "guest code"
    if raw == "unknown" or raw.endswith(" (no symbols)"):
        return raw
    return function_base_name(raw) or raw


def attribute_script(meta, parsed, root=None, modules=None, symbolizer=None, runner=None):
    root = Path(root or meta.get("repo_root") or ROOT)
    if modules is None:
        modules = load_modules_config(root)
    binary = meta.get("binary")
    if not binary or not Path(binary).is_file():
        raise FlameError(
            f"recorded binary not found: {binary}; keep the same build to symbolize and report")
    try:
        elf = parse_elf(binary)
    except FlameError:
        elf = None
    main_offsets = set()
    binary_cache = {}
    def frame_is_binary(dso):
        cached = binary_cache.get(dso)
        if cached is None:
            cached = is_binary_dso(dso, binary)
            binary_cache[dso] = cached
        return cached
    if elf is not None:
        for sample in parsed.samples:
            for index, frame in enumerate(sample.frames):
                if frame.dsoff is None or not frame_is_binary(frame.dso):
                    continue
                vaddr = elf.offset_to_vaddr(frame.dsoff)
                if vaddr is not None:
                    main_offsets.add(symbol_query_address(vaddr, index > 0))
    symbols = {}
    if main_offsets:
        if symbolizer is not None:
            symbols = symbolizer(binary, sorted(main_offsets))
        else:
            symbols = symbolize_addresses(binary, sorted(main_offsets))
    source_cache = {}
    class_cache = {}
    def source_bucket(function, filename):
        key = (function, filename)
        if key not in class_cache:
            class_cache[key] = classify_main_symbol(function, filename, root, modules)
        return class_cache[key]
    lookup_cache = {}
    lambda_pattern = re.compile(r"lambda at (.*):(\d+):(\d+)")
    attributed = []
    for sample in parsed.samples:
        frames = []
        for index, perd in enumerate(sample.frames):
            if elf is not None and perd.dsoff is not None and frame_is_binary(perd.dso):
                vaddr = elf.offset_to_vaddr(perd.dsoff)
                is_return = index > 0
                if vaddr is None:
                    frames.append(Frame(perd.sym or "[unknown]", SPECIAL_UNKNOWN))
                    continue
                key = (vaddr, is_return)
                if key not in lookup_cache:
                    query = symbol_query_address(vaddr, is_return)
                    lookup_cache[key] = symbols.get(query)
                entries = lookup_cache[key]
                if entries:
                    normalized = []
                    for entry in entries:
                        function = entry[0] if len(entry) > 0 else ""
                        filename = entry[1] if len(entry) > 1 else ""
                        line = positive_line(entry[2]) if len(entry) > 2 else None
                        start_line = positive_line(entry[3]) if len(entry) > 3 else None
                        start_file = str(entry[4]).strip() if len(entry) > 4 and entry[4] else None
                        if not function and not filename:
                            continue
                        normalized.append((function, filename, line, start_line, start_file))
                    tokens = []
                    for function, _filename, _line, _start_line, _start_file in normalized:
                        for match in lambda_pattern.finditer(function or ""):
                            tokens.append((match.group(1), int(match.group(2))))
                    for function, filename, line, start_line, start_file in normalized:
                        if start_line is None and is_ambiguous_function_name(function):
                            candidates = [
                                (path, token_line) for path, token_line in tokens
                                if same_source_file(path, filename)
                                and (line is None or token_line <= line)
                            ]
                            if candidates:
                                path, token_line = max(
                                    candidates, key=lambda pair: (pair[1], pair[0]))
                                start_line = token_line
                                start_file = start_file or path
                        name = function or perd.sym or "[unknown]"
                        frames.append(Frame(name, source_bucket(function, filename),
                                            filename, line, normalize_dso(perd.dso),
                                            start_line, start_file))
                    continue
                frames.append(Frame(perd.sym or "[unknown]", SPECIAL_UNKNOWN, None, None,
                                    normalize_dso(perd.dso)))
                continue
            bucket = dso_bucket(perd.dso, perd.ip, parsed.guest_ranges)
            name = perd.sym if perd.sym and perd.sym != "[unknown]" else \
                default_function_for_bucket(bucket)
            frames.append(Frame(name, bucket, None, None, normalize_dso(perd.dso)))
        for frame_index, frame in enumerate(frames):
            if frame.module in SPECIAL_BUCKETS:
                continue
            if frame.start_line is not None or frame.key_line is not None:
                continue
            if not is_ambiguous_function_name(frame.function):
                continue
            caller_line = None
            for candidate in frames[frame_index + 1:]:
                if candidate.module in SPECIAL_BUCKETS or not candidate.file:
                    continue
                raw = candidate.function or ""
                if not raw or raw in ("[unknown]", "unknown"):
                    continue
                if is_plumbing_frame(candidate) or is_useless_raw(raw):
                    continue
                caller_line = candidate.line or candidate.start_line
                if caller_line:
                    break
            frames[frame_index] = frame._replace(
                key_line=(-int(caller_line)) if caller_line else -1)
        weight = sample.period if sample.period and sample.period > 0 else 1
        attributed.append(Sample(sample.comm, sample.tid, weight, tuple(frames), sample.time))
    return attributed, modules


def meta_sources(meta):
    debug = meta.get("debug_server") or {}
    threads = meta.get("threads") or []
    return {
        "binary": meta.get("binary"),
        "build_id": meta.get("build_id"),
        "git_commit": meta.get("git_commit"),
        "rate": meta.get("rate"),
        "has_line_tables": meta.get("has_line_tables"),
        "any_build": meta.get("any_build"),
        "frames": debug.get("presents"),
        "graphics_path": debug.get("graphics_path_after") or debug.get("graphics_path_before"),
        "lost_samples": meta.get("lost_samples"),
        "size_limit_hit": meta.get("size_limit_hit"),
        "wall_seconds": meta.get("wall_seconds"),
        "threads": threads,
    }


def thread_group_for(comm):
    display = str(comm or "").strip()[:THREAD_COMM_LIMIT]
    return display, thread_base_name(display)


def thread_group_map(meta, samples):
    meta_comms = {}
    for entry in meta.get("threads") or []:
        tid = entry.get("tid")
        if tid is not None and entry.get("comm"):
            meta_comms[int(tid)] = str(entry["comm"])[:THREAD_COMM_LIMIT]
    sample_comms = {}
    for sample in samples:
        if sample.comm:
            sample_comms.setdefault(sample.tid, str(sample.comm)[:THREAD_COMM_LIMIT])
    group_by_tid = {}
    for tid in set(meta_comms) | set(sample_comms):
        comm = meta_comms.get(tid) or sample_comms.get(tid) or "thread"
        group_by_tid[tid] = thread_group_for(comm)[1]
    return group_by_tid


def meta_cpu_seconds(meta, threads):
    process = meta.get("process") or {}
    if process.get("cpu_seconds") is not None:
        return float(process["cpu_seconds"])
    values = [entry.get("cpu_seconds") for entry in threads if entry.get("cpu_seconds") is not None]
    if values:
        return float(sum(values))
    return 0.0


def meta_timing(meta):
    wall = float(meta.get("wall_seconds") or 0.0)
    timing = meta.get("timing") or {}
    snapshot = timing.get("snapshot_seconds")
    status = timing.get("status_seconds")
    if not isinstance(snapshot, (int, float)) or isinstance(snapshot, bool) or snapshot <= 0:
        snapshot = wall
    if not isinstance(status, (int, float)) or isinstance(status, bool) or status <= 0:
        status = wall
    return {"wall_seconds": wall, "snapshot_seconds": float(snapshot),
            "status_seconds": float(status)}


def thread_utime_stime(entry):
    cpu = entry.get("cpu_seconds")
    if cpu is None:
        return None, None
    ticks = float(clock_ticks())
    ub, ua = entry.get("utime_before"), entry.get("utime_after")
    sb, sa = entry.get("stime_before"), entry.get("stime_after")
    if ua is not None or ub is not None:
        utime = max(0.0, ((ua or 0) - (ub or 0)) / ticks)
        stime = max(0.0, ((sa or 0) - (sb or 0)) / ticks)
        if utime + stime > 0 or cpu <= 0:
            return utime, stime
    return max(0.0, float(cpu)), 0.0


def block_stdev(values):
    if not values or len(values) < 2:
        return None
    mean = sum(values) / len(values)
    variance = sum((value - mean) ** 2 for value in values) / (len(values) - 1)
    return math.sqrt(max(0.0, variance))


def allocate_thread_records(meta, samples):
    total_weight = 0.0
    total_samples = 0
    sample_comm_by_tid = {}
    samples_by_tid = defaultdict(list)
    for index, sample in enumerate(samples):
        weight = float(sample.weight) if sample.weight and sample.weight > 0 else 1.0
        total_weight += weight
        total_samples += 1
        if sample.comm:
            sample_comm_by_tid.setdefault(sample.tid, str(sample.comm)[:THREAD_COMM_LIMIT])
        samples_by_tid[sample.tid].append((index, sample, weight))
    meta_comm_by_tid = {}
    for entry in meta.get("threads") or []:
        tid_raw = entry.get("tid")
        if tid_raw is not None and entry.get("comm"):
            meta_comm_by_tid[int(tid_raw)] = str(entry["comm"])[:THREAD_COMM_LIMIT]
    records = {}
    for entry in meta.get("threads") or []:
        tid_raw = entry.get("tid")
        if tid_raw is None or entry.get("cpu_seconds") is None:
            continue
        tid = int(tid_raw)
        utime, stime = thread_utime_stime(entry)
        if utime is None:
            continue
        comm = thread_comm(entry, sample_comm_by_tid.get(tid, "thread"))
        sample_list = samples_by_tid.get(tid, [])
        records[tid] = {
            "tid": tid,
            "comm": comm,
            "utime": utime,
            "stime": stime,
            "total": utime + stime,
            "ghost": False,
            "samples": sample_list,
            "weight": sum(weight for _, _, weight in sample_list),
            "sample_count": len(sample_list),
            "group": thread_group_for(comm)[1],
        }
    process = meta.get("process") or {}
    process_cpu_raw = process.get("cpu_seconds")
    known_sum = sum(record["total"] for record in records.values())
    process_total = float(process_cpu_raw) if process_cpu_raw is not None else known_sum
    if known_sum > process_total and known_sum > 0:
        scale = max(0.0, process_total) / known_sum
        for record in records.values():
            record["utime"] *= scale
            record["stime"] *= scale
            record["total"] *= scale
        known_sum = sum(record["total"] for record in records.values())
    remainder = max(0.0, process_total - known_sum)
    ghost_tids = [tid for tid in samples_by_tid if tid not in records]
    ghost_weight_by_tid = {
        tid: sum(weight for _, _, weight in samples_by_tid[tid]) for tid in ghost_tids
    }
    ghost_weight = sum(ghost_weight_by_tid.values())
    remainder_unattributed = remainder
    if ghost_tids:
        if ghost_weight > 0 and remainder > 0:
            remainder_unattributed = 0.0
        for tid in ghost_tids:
            alloc = remainder * ghost_weight_by_tid[tid] / ghost_weight \
                if ghost_weight > 0 and remainder > 0 else 0.0
            comm = meta_comm_by_tid.get(tid) or sample_comm_by_tid.get(tid, "thread")
            sample_list = samples_by_tid[tid]
            records[tid] = {
                "tid": tid,
                "comm": comm,
                "utime": alloc,
                "stime": 0.0,
                "total": alloc,
                "ghost": True,
                "samples": sample_list,
                "weight": ghost_weight_by_tid[tid],
                "sample_count": len(sample_list),
                "group": thread_group_for(comm)[1],
            }
    if remainder_unattributed > 0:
        records["remainder"] = {
            "tid": "remainder",
            "comm": "(remainder)",
            "utime": remainder_unattributed,
            "stime": 0.0,
            "total": remainder_unattributed,
            "ghost": True,
            "samples": [],
            "weight": 0.0,
            "sample_count": 0,
            "group": "(remainder)",
        }
    return records, total_weight, total_samples, known_sum, process_total


def function_base_display(key):
    module = key[0]
    raw = key[1]
    if module == SPECIAL_GUEST:
        return "guest code"
    if raw == "unknown" or raw.endswith(" (no symbols)"):
        return raw
    return function_base_name(raw) or raw


def function_short_name(key):
    base = function_base_display(key)
    return base.split("::")[-1] or base


def build_functions_section(function_stats, caller_stats, callee_stats, enclosing_stats,
                            total_cpu, base_metric, root):
    enclosing_best = {}
    for (subject, caller), seconds in enclosing_stats.items():
        current = enclosing_best.get(subject)
        if current is None or seconds > current[1] or (
                seconds == current[1] and caller < current[0]):
            enclosing_best[subject] = (caller, seconds)
    line_info = {}
    key_source = {}
    for key, stat in function_stats.items():
        start_line = stat.get("start_line")
        if start_line is not None:
            line = start_line
            line_known = True
        else:
            line = stat.get("sample_line") or 0
            line_known = False
        line_info[key] = (line, line_known)
        key_source[key] = source_label(key[2], line, line_known)
    display_by_key = {}
    for key, stat in function_stats.items():
        module = key[0]
        raw = key[1]
        file_name = key[2]
        line, line_known = line_info.get(key, (0, False))
        base = function_base_display(key)
        if module == SPECIAL_GUEST or raw == "unknown" or raw.endswith(" (no symbols)"):
            display = base
        else:
            lambda_name = is_lambda_raw(raw)
            useless = is_useless_raw(raw)
            caller = enclosing_best.get(key)
            if lambda_name or useless:
                core = "lambda" if lambda_name else base
                if caller is not None:
                    core += " in " + function_short_name(caller[0])
                loc_base = posixpath.basename(file_name) if file_name else ""
                if loc_base:
                    prefix = "" if line_known else "~"
                    loc = f"{loc_base}:{prefix}{line}" if line else loc_base
                    display = f"{core} ({loc})"
                else:
                    display = core
            else:
                display = base
        display_by_key[key] = display

    def relation_rows(edges, key, denominator):
        rows = []
        for (subject, other), seconds in edges.items():
            if subject != key or seconds <= 0:
                continue
            line, line_known = line_info.get(other, (0, False))
            share = seconds / denominator if denominator > 0 else 0.0
            rows.append({
                "id": function_id(other),
                "module": other[0],
                "function": other[1],
                "display": display_by_key.get(other, default_function_display(other)),
                "file": other[2],
                "line": line,
                "line_known": line_known,
                "source": key_source.get(other, source_label(other[2], line, line_known)),
                "seconds": seconds,
                "ms": base_metric * seconds / total_cpu if total_cpu > 0 else 0.0,
                "pct": 100.0 * share,
            })
        rows.sort(key=lambda item: (-item["seconds"], item["display"], item["module"]))
        return rows[:FUNCTION_RELATIONS]

    def make_entry(key, stat, waiting=False):
        own_seconds = stat["own_seconds"]
        total_seconds = stat["total_seconds"]
        own_samples = stat["own_samples"]
        total_samples = stat["total_samples"]
        denom = total_seconds if total_seconds > 0 else own_seconds
        if own_seconds > 0:
            thread_source = stat["own_threads"]
            thread_denom = own_seconds
        else:
            thread_source = stat["total_threads"]
            thread_denom = total_seconds
        threads = []
        for name, seconds in sorted(thread_source.items(),
                                    key=lambda item: (-item[1], item[0])):
            if seconds <= 0:
                continue
            threads.append({
                "name": name,
                "seconds": seconds,
                "ms": base_metric * seconds / total_cpu if total_cpu > 0 else 0.0,
                "pct": 100.0 * seconds / thread_denom if thread_denom > 0 else 0.0,
            })
            if len(threads) >= FUNCTION_THREAD_LIMIT:
                break
        own_share = own_seconds / total_cpu if total_cpu > 0 else 0.0
        total_share = total_seconds / total_cpu if total_cpu > 0 else 0.0
        relative_error = 1.0 / math.sqrt(own_samples) if own_samples > 0 else None
        own_uncertain = bool(own_samples == 0 or (
            relative_error is not None and relative_error > UNCERTAIN_REL_ERROR))
        total_relative_error = 1.0 / math.sqrt(total_samples) if total_samples > 0 else None
        total_uncertain = bool(total_samples == 0 or (
            total_relative_error is not None
            and total_relative_error > UNCERTAIN_REL_ERROR))
        file_name = key[2]
        line, line_known = line_info.get(key, (0, False))
        return {
            "id": function_id(key),
            "module": key[0],
            "function": key[1],
            "display": display_by_key.get(key, default_function_display(key)),
            "file": file_name,
            "line": line,
            "line_known": line_known,
            "start_line": stat.get("start_line"),
            "sampled_line": stat.get("sample_line"),
            "source": key_source.get(key, source_label(file_name, line, line_known)),
            "waiting": waiting,
            "plumbing": is_plumbing_key(key),
            "own_seconds": own_seconds,
            "own_ms": base_metric * own_share,
            "own_pct": 100.0 * own_share,
            "total_seconds": total_seconds,
            "total_ms": base_metric * total_share,
            "total_pct": 100.0 * total_share,
            "samples": own_samples,
            "total_samples": total_samples,
            "relative_error": relative_error,
            "uncertain": own_uncertain,
            "own_uncertain": own_uncertain,
            "total_relative_error": total_relative_error,
            "total_uncertain": total_uncertain,
            "threads": threads,
            "callers": relation_rows(caller_stats, key, denom),
            "callees": relation_rows(callee_stats, key, denom),
        }

    module_own_seconds = defaultdict(float)
    for key, stat in function_stats.items():
        if stat["own_seconds"] > 0:
            module_own_seconds[key[0]] += stat["own_seconds"]
    waiting_keys = [key for key, stat in function_stats.items()
                    if key[0] == SPECIAL_WAITING and stat["own_seconds"] > 0]
    waiting_keys.sort(key=lambda key: (-function_stats[key]["own_seconds"],
                                       -function_stats[key]["total_seconds"],
                                       key[1], key[2], key[3] if len(key) > 3 else 0))
    waiting_entries = [make_entry(key, function_stats[key], waiting=True)
                       for key in waiting_keys]
    main_keys = [key for key, stat in function_stats.items()
                 if key[0] != SPECIAL_WAITING
                 and (stat["own_seconds"] > 0 or stat["total_seconds"] > 0)]
    main_keys.sort(key=lambda key: (-function_stats[key]["own_seconds"],
                                    -function_stats[key]["total_seconds"],
                                    key[0], key[1], key[2], key[3] if len(key) > 3 else 0))
    listed_keys = main_keys[:FUNCTION_CAP]
    omitted_keys = main_keys[FUNCTION_CAP:]
    omitted_by_module = defaultdict(float)
    for key in omitted_keys:
        omitted_by_module[key[0]] += function_stats[key]["own_seconds"]
    entries = [make_entry(key, function_stats[key]) for key in listed_keys]
    omitted_own = sum(function_stats[key]["own_seconds"] for key in omitted_keys)
    omitted_total = sum(function_stats[key]["total_seconds"] for key in omitted_keys)
    section = {
        "cap": FUNCTION_CAP,
        "observed_functions": len(main_keys),
        "listed_functions": len(entries),
        "omitted_functions": len(omitted_keys),
        "omitted_own_seconds": omitted_own,
        "omitted_own_pct": 100.0 * omitted_own / total_cpu if total_cpu > 0 else 0.0,
        "omitted_total_seconds": omitted_total,
        "omitted_total_pct": 100.0 * omitted_total / total_cpu if total_cpu > 0 else 0.0,
        "omitted_by_module": {name: seconds
                              for name, seconds in sorted(omitted_by_module.items())
                              if seconds > 0},
        "module_own_seconds": {name: seconds
                               for name, seconds in sorted(module_own_seconds.items())},
        "list": entries,
        "waiting": waiting_entries,
    }
    return section


def sample_time_bounds(samples):
    timestamps = [float(sample.time) for sample in samples
                  if isinstance(sample.time, (int, float))
                  and not isinstance(sample.time, bool)]
    if not timestamps:
        return None, None
    return min(timestamps), max(timestamps)


def window_mismatch(first_start, first_end, second_start, second_end):
    if any(value is None for value in (first_start, first_end, second_start, second_end)):
        return False
    first_span = max(0.0, float(first_end) - float(first_start))
    second_span = max(0.0, float(second_end) - float(second_start))
    tolerance = max(WINDOW_MATCH_TOLERANCE_S,
                    WINDOW_MATCH_FRACTION * max(first_span, second_span))
    return (abs(first_span - second_span) > tolerance
            or float(first_start) < float(second_start) - tolerance
            or float(first_end) > float(second_end) + tolerance)


def build_summary(meta, samples, lost=0, warnings=None, root=None, modules=None):
    root = Path(root or meta.get("repo_root") or ROOT)
    if modules is None:
        modules = load_modules_config(root)
    real_modules = {module["name"] for module in (modules or [])}
    warning_list = list(warnings or []) + list(meta.get("warnings") or [])
    if meta.get("any_build") and not meta.get("has_line_tables"):
        warning_list.append(
            "recorded with --any-build on a binary without .debug_line: module attribution is poor")
    if meta.get("size_limit_hit"):
        warning_list.append(
            f"perf.data reached the size limit {meta.get('max_size', DEFAULT_MAX_SIZE)}; "
            "recording ended early")
    if lost and lost > 0:
        warning_list.append(f"{lost} samples lost in perf.data; results are approximate")
    if meta.get("interrupted"):
        warning_list.append("recording ended early by Ctrl+C")
    if meta.get("lost_samples") is None and lost is None:
        warning_list.append("lost sample count is unavailable")
    timing = meta_timing(meta)
    wall = timing["wall_seconds"]
    snapshot_seconds = timing["snapshot_seconds"]
    status_seconds = timing["status_seconds"]
    raw_timing = meta.get("timing") or {}
    snapshot_before = raw_timing.get("snapshot_before_monotonic")
    snapshot_after = raw_timing.get("snapshot_after_monotonic")
    status_before = raw_timing.get("status_before_monotonic")
    status_after = raw_timing.get("status_after_monotonic")
    debug = meta.get("debug_server") or {}
    frames = debug.get("presents")
    if not isinstance(frames, int) or isinstance(frames, bool):
        frames = None
    sample_start = None
    sample_end = None
    timestamps = [sample.time for sample in samples
                  if isinstance(sample.time, (int, float))
                  and not isinstance(sample.time, bool)]
    if timestamps:
        sample_start = min(timestamps)
        sample_end = max(timestamps)
    if timestamps and window_mismatch(
            sample_start, sample_end, snapshot_before, snapshot_after):
        warning_list.append(
            "sample timestamps do not match the thread CPU window; thread CPU times cover a "
            "different interval")
    frame_reference_start = sample_start if timestamps else snapshot_before
    frame_reference_end = sample_end if timestamps else snapshot_after
    frame_window_mismatch = bool(
        frames is not None and window_mismatch(
            frame_reference_start, frame_reference_end, status_before, status_after))
    if frame_window_mismatch:
        warning_list.append(
            "frame timing window does not match the sample window; FPS and ms per frame omitted")
    seen = set()
    deduped = []
    for item in warning_list:
        if item not in seen:
            seen.add(item)
            deduped.append(item)
    warning_list = deduped
    process = meta.get("process") or {}
    records, total_weight, total_samples, known_sum, process_total = \
        allocate_thread_records(meta, samples)
    total_cpu = sum(record["total"] for record in records.values())
    if total_cpu <= 0 and process_total > 0:
        total_cpu = process_total
    use_blocks = bool(timestamps) and max(timestamps) > min(timestamps)
    time_min = min(timestamps) if timestamps else 0.0
    time_span = (max(timestamps) - time_min) if timestamps else 0.0
    block_totals = [0.0] * BLOCK_COUNT
    block_modules = defaultdict(lambda: {
        "charged": [0.0] * BLOCK_COUNT, "self": [0.0] * BLOCK_COUNT,
    })
    block_threads = defaultdict(lambda: [0.0] * BLOCK_COUNT)

    def block_index(timestamp):
        if not use_blocks or timestamp is None or time_span <= 0:
            return 0
        index = int((float(timestamp) - time_min) / time_span * BLOCK_COUNT)
        return max(0, min(BLOCK_COUNT - 1, index))

    def add_module_time(bucket, kind, seconds, sample_count=0):
        stats = module_stats[bucket]
        stats[kind + "_seconds"] += seconds
        stats[kind + "_samples"] += sample_count

    def add_block_time(bucket, kind, seconds, block):
        if use_blocks:
            block_modules[bucket][kind][block] += seconds

    module_stats = defaultdict(lambda: {
        "charged_seconds": 0.0, "self_seconds": 0.0,
        "charged_samples": 0, "self_samples": 0,
    })
    waiting_seconds = 0.0
    waiting_by_bucket = defaultdict(lambda: {"seconds": 0.0, "samples": 0})
    thread_stats = defaultdict(lambda: {
        "charged": defaultdict(float),
        "self": defaultdict(float),
        "charged_samples": Counter(),
        "self_samples": Counter(),
        "samples": 0,
        "weight": 0.0,
    })
    record_infos = []
    function_stats = {}
    caller_stats = defaultdict(float)
    callee_stats = defaultdict(float)
    enclosing_stats = defaultdict(float)
    block_functions = defaultdict(lambda: [0.0] * BLOCK_COUNT)

    def ensure_function_key(key, frame=None):
        stat = function_stats.get(key)
        if stat is None:
            stat = {
                "own_seconds": 0.0,
                "total_seconds": 0.0,
                "own_samples": 0,
                "total_samples": 0,
                "own_threads": defaultdict(float),
                "total_threads": defaultdict(float),
                "start_line": None,
                "start_file": None,
                "sample_line": None,
                "dso": None,
            }
            function_stats[key] = stat
        if frame is not None:
            if frame.start_line is not None:
                if stat["start_line"] is None or frame.start_line < stat["start_line"]:
                    stat["start_line"] = frame.start_line
                    stat["start_file"] = frame.start_file or frame.file
            line = frame.line if isinstance(frame.line, int) and frame.line > 0 else None
            if line and (stat["sample_line"] is None or line < stat["sample_line"]):
                stat["sample_line"] = line
            if stat["dso"] is None and frame.dso:
                stat["dso"] = frame.dso
        return stat

    def enclosing_candidate(key):
        module = key[0]
        raw = key[1]
        if module == SPECIAL_GUEST or raw == "unknown" or raw.endswith(" (no symbols)"):
            return False
        if is_plumbing_key(key) or is_useless_raw(raw):
            return False
        return True

    for record in records.values():
        group = record["group"]
        sample_list = record["samples"]
        utime = record["utime"]
        stime = record["stime"]
        record_waiting = 0.0
        group_stats = thread_stats[group]
        if sample_list and record["weight"] > 0:
            weight_sum = record["weight"]
            for sample_index, sample, weight in sample_list:
                user_seconds = utime * weight / weight_sum
                kernel_seconds = stime * weight / weight_sum
                self_bucket = sample.frames[0].module if sample.frames else SPECIAL_UNKNOWN
                charged_bucket, would_be, wait_frame = classify_charged_detail(
                    sample.frames, real_modules, root)
                frame_keys = []
                for frame in sample.frames:
                    key = function_identity(frame, root)
                    frame_keys.append(key)
                    ensure_function_key(key, frame)
                if not sample.frames:
                    own_key = (SPECIAL_UNKNOWN, "unknown", "", 0)
                    own_frame = None
                elif charged_bucket == SPECIAL_WAITING:
                    own_frame = wait_frame or sample.frames[0]
                    own_key = function_identity(own_frame, root)
                elif charged_bucket in real_modules:
                    own_frame = next((frame for frame in sample.frames
                                      if frame.module == charged_bucket), sample.frames[0])
                    own_key = function_identity(own_frame, root)
                elif charged_bucket in (SPECIAL_GUEST, SPECIAL_VIDEO):
                    own_frame = next((frame for frame in sample.frames
                                      if frame.module == charged_bucket), sample.frames[0])
                    own_key = function_identity(own_frame, root)
                else:
                    own_frame = next((frame for frame in sample.frames
                                      if frame.module == charged_bucket), sample.frames[0])
                    own_key = function_identity(own_frame, root)
                own_stat = ensure_function_key(own_key, own_frame)
                own_stat["own_seconds"] += user_seconds
                own_stat["own_samples"] += 1
                own_stat["own_threads"][group] += user_seconds
                unique_keys = []
                seen_keys = set()
                for key in frame_keys:
                    if key not in seen_keys:
                        seen_keys.add(key)
                        unique_keys.append(key)
                for key in unique_keys:
                    stat = function_stats[key]
                    stat["total_seconds"] += user_seconds
                    stat["total_samples"] += 1
                    stat["total_threads"][group] += user_seconds
                caller_edges = set()
                callee_edges = set()
                for index, key_i in enumerate(frame_keys):
                    j = index + 1
                    while j < len(frame_keys) and (
                            frame_keys[j] == key_i
                            or is_plumbing_key(frame_keys[j])):
                        j += 1
                    if j < len(frame_keys):
                        caller_edges.add((key_i, frame_keys[j]))
                    k = index - 1
                    while k >= 0 and (
                            frame_keys[k] == key_i
                            or is_plumbing_key(frame_keys[k])):
                        k -= 1
                    if k >= 0:
                        callee_edges.add((key_i, frame_keys[k]))
                for edge in caller_edges:
                    caller_stats[edge] += user_seconds
                for edge in callee_edges:
                    callee_stats[edge] += user_seconds
                seen_enclosing = set()
                for index, key_i in enumerate(frame_keys):
                    if not (is_lambda_raw(key_i[1]) or is_useless_raw(key_i[1])
                            or "::" not in function_base_display(key_i)):
                        continue
                    for j in range(index + 1, len(frame_keys)):
                        candidate = frame_keys[j]
                        if candidate == key_i or not enclosing_candidate(candidate):
                            continue
                        pair = (key_i, candidate)
                        if pair not in seen_enclosing:
                            seen_enclosing.add(pair)
                            enclosing_stats[pair] += user_seconds
                        break
                add_module_time(charged_bucket, "charged", user_seconds, 1)
                add_module_time(self_bucket, "self", user_seconds, 1)
                add_module_time(SPECIAL_KERNEL, "charged", kernel_seconds, 0)
                add_module_time(SPECIAL_KERNEL, "self", kernel_seconds, 0)
                group_stats["charged"][charged_bucket] += user_seconds
                group_stats["self"][self_bucket] += user_seconds
                group_stats["charged"][SPECIAL_KERNEL] += kernel_seconds
                group_stats["self"][SPECIAL_KERNEL] += kernel_seconds
                group_stats["charged_samples"][charged_bucket] += 1
                group_stats["self_samples"][self_bucket] += 1
                group_stats["samples"] += 1
                group_stats["weight"] += weight
                if charged_bucket == SPECIAL_WAITING:
                    waiting_seconds += user_seconds
                    record_waiting += user_seconds
                    would = would_be or SPECIAL_UNKNOWN
                    waiting_by_bucket[would]["seconds"] += user_seconds
                    waiting_by_bucket[would]["samples"] += 1
                block = block_index(sample.time)
                if use_blocks:
                    block_totals[block] += user_seconds + kernel_seconds
                    block_modules[charged_bucket]["charged"][block] += user_seconds
                    block_modules[self_bucket]["self"][block] += user_seconds
                    block_modules[SPECIAL_KERNEL]["charged"][block] += kernel_seconds
                    block_modules[SPECIAL_KERNEL]["self"][block] += kernel_seconds
                    block_threads[group][block] += user_seconds + kernel_seconds
                    block_functions[own_key][block] += user_seconds
        else:
            if utime > 0:
                add_module_time(SPECIAL_UNKNOWN, "charged", utime, 0)
                add_module_time(SPECIAL_UNKNOWN, "self", utime, 0)
                group_stats["charged"][SPECIAL_UNKNOWN] += utime
                group_stats["self"][SPECIAL_UNKNOWN] += utime
                no_sample_key = (SPECIAL_UNKNOWN, "(no samples)", "", 0)
                no_sample_stat = ensure_function_key(no_sample_key)
                no_sample_stat["own_seconds"] += utime
                no_sample_stat["total_seconds"] += utime
                no_sample_stat["own_threads"][group] += utime
                no_sample_stat["total_threads"][group] += utime
                if use_blocks:
                    for block in range(BLOCK_COUNT):
                        block_functions[no_sample_key][block] += utime / BLOCK_COUNT
            if stime > 0:
                add_module_time(SPECIAL_KERNEL, "charged", stime, 0)
                add_module_time(SPECIAL_KERNEL, "self", stime, 0)
                group_stats["charged"][SPECIAL_KERNEL] += stime
                group_stats["self"][SPECIAL_KERNEL] += stime
            if use_blocks:
                for block in range(BLOCK_COUNT):
                    share_u = utime / BLOCK_COUNT
                    share_s = stime / BLOCK_COUNT
                    block_totals[block] += share_u + share_s
                    if share_u > 0:
                        block_modules[SPECIAL_UNKNOWN]["charged"][block] += share_u
                        block_modules[SPECIAL_UNKNOWN]["self"][block] += share_u
                    if share_s > 0:
                        block_modules[SPECIAL_KERNEL]["charged"][block] += share_s
                        block_modules[SPECIAL_KERNEL]["self"][block] += share_s
                    block_threads[group][block] += share_u + share_s
        busy_pct = 100.0 * record["total"] / snapshot_seconds if snapshot_seconds > 0 else 0.0
        waiting_pct = 100.0 * record_waiting / snapshot_seconds if snapshot_seconds > 0 else 0.0
        record_infos.append({
            "record": record,
            "waiting_seconds": record_waiting,
            "busy_pct": busy_pct,
            "waiting_pct": waiting_pct,
        })
    if use_blocks and sum(block_totals) <= 0:
        use_blocks = False
    blocks = None
    if use_blocks:
        blocks = {"count": BLOCK_COUNT, "totals": block_totals, "modules": {}, "threads": {}}
        for name, data in block_modules.items():
            blocks["modules"][name] = {
                kind: [
                    (data[kind][block] / block_totals[block]) if block_totals[block] > 0 else 0.0
                    for block in range(BLOCK_COUNT)
                ]
                for kind in ("charged", "self")
            }
        for group, values in block_threads.items():
            blocks["threads"][group] = [
                (values[block] / block_totals[block]) if block_totals[block] > 0 else 0.0
                for block in range(BLOCK_COUNT)
            ]
        blocks["functions"] = {
            function_id(key): [
                (values[block] / block_totals[block]) if block_totals[block] > 0 else 0.0
                for block in range(BLOCK_COUNT)
            ]
            for key, values in block_functions.items()
        }
    cpu_rate = total_cpu / snapshot_seconds if snapshot_seconds > 0 else 0.0
    cpu_ms_per_s = cpu_rate * 1000.0
    reported_frames = None if frame_window_mismatch else frames
    frame_rate = None
    if isinstance(reported_frames, int) and reported_frames > 0 and status_seconds > 0:
        frame_rate = reported_frames / status_seconds
    ms_per_frame = None
    if frame_rate is not None and frame_rate > 0:
        ms_per_frame = cpu_rate / frame_rate * 1000.0
    if ms_per_frame is not None:
        metric_unit = "ms per frame"
        base_metric = ms_per_frame
    else:
        metric_unit = "CPU ms per second"
        base_metric = cpu_ms_per_s
    modules_list = []
    for name, stats in module_stats.items():
        charged_seconds = stats["charged_seconds"]
        self_seconds = stats["self_seconds"]
        if charged_seconds <= 0 and self_seconds <= 0 and total_cpu > 0:
            continue
        charged_share = charged_seconds / total_cpu if total_cpu > 0 else 0.0
        self_share = self_seconds / total_cpu if total_cpu > 0 else 0.0
        modules_list.append({
            "name": name,
            "special": name in SPECIAL_ORDER,
            "charged_seconds": charged_seconds,
            "self_seconds": self_seconds,
            "charged_pct": 100.0 * charged_share,
            "self_pct": 100.0 * self_share,
            "charged_ms": base_metric * charged_share,
            "self_ms": base_metric * self_share,
            "charged_samples": stats["charged_samples"],
            "self_samples": stats["self_samples"],
        })
    project_modules = [item for item in modules_list if not item["special"]]
    project_modules.sort(key=lambda item: (
        -item["charged_seconds"], -item["self_seconds"], item["name"]))
    special_modules = [item for item in modules_list if item["special"]]
    order = {name: index for index, name in enumerate(SPECIAL_ORDER)}
    special_modules.sort(key=lambda item: (order.get(item["name"], len(SPECIAL_ORDER)),
                                          item["name"]))
    modules_list = project_modules + special_modules
    waiting_by_module = []
    for name, stats in waiting_by_bucket.items():
        seconds = stats["seconds"]
        share = seconds / total_cpu if total_cpu > 0 else 0.0
        waiting_by_module.append({
            "name": name,
            "seconds": seconds,
            "pct": 100.0 * share,
            "ms": base_metric * share,
            "samples": stats["samples"],
        })
    waiting_by_module.sort(key=lambda item: (-item["seconds"], item["name"]))
    waiting_share = waiting_seconds / total_cpu if total_cpu > 0 else 0.0
    group_records = defaultdict(list)
    for info in record_infos:
        group_records[info["record"]["group"]].append(info)
    thread_groups = []
    for group_name, infos in group_records.items():
        records_in_group = [info["record"] for info in infos]
        cpu_seconds = sum(record["total"] for record in records_in_group)
        sample_count = sum(record["sample_count"] for record in records_in_group)
        if cpu_seconds <= 0 and sample_count == 0:
            continue
        busy_sum = sum(info["busy_pct"] for info in infos)
        waiting_sum = sum(info["waiting_pct"] for info in infos)
        max_busy = max((info["busy_pct"] for info in infos), default=0.0)
        max_useful = max((info["busy_pct"] - info["waiting_pct"] for info in infos), default=0.0)
        stats = thread_stats[group_name]
        top = []
        for name, seconds in sorted(stats["charged"].items(),
                                    key=lambda item: (-item[1], item[0]))[:3]:
            local_share = seconds / cpu_seconds if cpu_seconds > 0 else 0.0
            global_share = seconds / total_cpu if total_cpu > 0 else 0.0
            top.append({
                "name": name,
                "charged_pct": 100.0 * local_share,
                "charged_ms": base_metric * global_share,
                "charged_seconds": seconds,
                "charged_samples": int(stats["charged_samples"].get(name, 0)),
            })
        waiting_group_seconds = sum(info["waiting_seconds"] for info in infos)
        thread_groups.append({
            "name": group_name,
            "count": len(records_in_group),
            "busy_pct": busy_sum,
            "waiting_pct": waiting_sum,
            "max_busy_pct": max_busy,
            "max_useful_pct": max_useful,
            "limiting": bool(max_useful >= LIMITING_BUSY),
            "cpu_seconds": cpu_seconds,
            "user_seconds": sum(record["utime"] for record in records_in_group),
            "kernel_seconds": sum(record["stime"] for record in records_in_group),
            "waiting_seconds": waiting_group_seconds,
            "samples": sample_count,
            "weight": sum(record["weight"] for record in records_in_group),
            "top": top,
        })
    thread_groups.sort(key=lambda item: (-item["busy_pct"], -item["weight"], item["name"]))
    functions_section = build_functions_section(
        function_stats, caller_stats, callee_stats, enclosing_stats,
        total_cpu, base_metric, root)
    summary = {
        "version": 1,
        "directory": str(meta.get("directory")) if meta.get("directory") else None,
        "meta": meta,
        "warnings": warning_list,
        "timing": {
            "wall_seconds": wall,
            "snapshot_seconds": snapshot_seconds,
            "status_seconds": status_seconds,
            "sample_start": sample_start,
            "sample_end": sample_end,
            "sample_seconds": (
                max(0.0, sample_end - sample_start)
                if sample_start is not None and sample_end is not None else None),
        },
        "samples": {
            "total": total_samples,
            "weight": total_weight,
            "lost": lost,
        },
        "cpu": {
            "total_seconds": total_cpu,
            "total_ms": total_cpu * 1000.0,
            "wall_seconds": wall,
            "snapshot_seconds": snapshot_seconds,
            "status_seconds": status_seconds,
            "cpu_rate": cpu_rate,
            "cpu_ms_per_s": cpu_ms_per_s,
            "frames": reported_frames,
            "frame_rate": frame_rate,
            "ms_per_frame": ms_per_frame,
            "perf_cpu_seconds": meta.get("perf_cpu_seconds"),
            "process": process,
            "known_thread_seconds": known_sum,
            "remainder_seconds": max(0.0, process_total - known_sum),
        },
        "metric": metric_unit,
        "base_metric": base_metric,
        "modules": modules_list,
        "threads": thread_groups,
        "waiting": {
            "seconds": waiting_seconds,
            "pct": 100.0 * waiting_share,
            "ms": base_metric * waiting_share,
            "by_module": waiting_by_module,
        },
        "functions": functions_section,
        "blocks": blocks,
        "debug_server": debug,
    }
    return summary


def parse_perf_files(perf_files, runner=None):
    samples = []
    lost = 0
    guest_ranges = []
    for perf_file in perf_files:
        text = read_perf_script(perf_file, runner=runner)
        parsed = parse_perf_script(text)
        samples.extend(parsed.samples)
        lost += parsed.lost
        guest_ranges.extend(parsed.guest_ranges)
    return ParsedScript(samples, lost, guest_ranges)


def analyze_recording(directory, runner=None, symbolizer=None, perf_files=None,
                      sample_window=None):
    directory = Path(directory)
    meta_path = directory / "meta.json"
    if not meta_path.is_file():
        raise FlameError(f"no meta.json in {directory}; run record first")
    try:
        meta = json.loads(meta_path.read_text(encoding="utf-8"))
    except (OSError, ValueError) as error:
        raise FlameError(f"cannot read {meta_path}: {error}") from error
    meta = dict(meta)
    meta["directory"] = str(directory)
    if perf_files is None:
        perf_files = [directory / "perf.data"]
    perf_files = [Path(path) for path in perf_files]
    parsed = parse_perf_files(perf_files, runner=runner)
    extra_warnings = []
    if sample_window is not None:
        window_start, window_end = sample_window
        filtered_samples = [
            sample for sample in parsed.samples
            if sample.time is not None and window_start <= sample.time <= window_end]
        if parsed.samples and not filtered_samples:
            extra_warnings.append(
                "no samples fall inside the recording window; sample timestamps may use a "
                "different clock and cannot be matched to the CPU and frame windows")
        parsed = ParsedScript(
            filtered_samples, parsed.lost, parsed.guest_ranges)
    attributed, modules = attribute_script(
        meta, parsed, root=meta.get("repo_root") or ROOT, symbolizer=symbolizer)
    warnings = list(meta.get("warnings") or []) + extra_warnings
    summary = build_summary(
        meta, attributed, lost=parsed.lost, warnings=warnings,
        root=meta.get("repo_root") or ROOT, modules=modules)
    summary["directory"] = str(directory)
    return Analysis(summary, attributed, meta, summary["warnings"])


def analyze_directory(directory, runner=None, symbolizer=None):
    return analyze_recording(directory, runner=runner, symbolizer=symbolizer)


def format_seconds(value):
    if value is None:
        return "-"
    return f"{value:.2f} s"


def format_ms(value, digits=2):
    if value is None:
        return "-"
    if abs(value) >= 1000.0:
        return f"{value:.0f} ms"
    return f"{value:.{digits}f} ms"


def format_pct(value, digits=1):
    if value is None:
        return "-"
    return f"{value:.{digits}f}%"


def table_text(rows, headers, right_align=None):
    right_align = set(right_align or ())
    widths = [len(header) for header in headers]
    for row in rows:
        for index, cell in enumerate(row):
            widths[index] = max(widths[index], len(str(cell)))
    lines = []
    header_line = "  ".join(
        str(cell).rjust(widths[index]) if headers[index] in right_align
        else str(cell).ljust(widths[index])
        for index, cell in enumerate(headers))
    lines.append(header_line)
    lines.append("  ".join("-" * width for width in widths))
    for row in rows:
        lines.append("  ".join(
            str(cell).rjust(widths[index]) if headers[index] in right_align
            else str(cell).ljust(widths[index])
            for index, cell in enumerate(row)))
    return "\n".join(lines)


def function_table_rows(entries, unit, basis="own"):
    rows = []
    for entry in entries:
        own_uncertain = bool(entry.get("uncertain", entry.get("own_uncertain")))
        total_uncertain = bool(entry.get("total_uncertain", own_uncertain))
        active_uncertain = total_uncertain if basis == "total" else own_uncertain
        name = entry["display"] + (" ?" if active_uncertain else "")
        threads = ", ".join(
            f"{item['name']} {item['pct']:.0f}%"
            for item in entry.get("threads", [])[:2])
        rows.append([
            name,
            entry["module"],
            entry.get("source") or "-",
            format_ms(entry["own_ms"]) + (" ?" if own_uncertain else ""),
            format_ms(entry["total_ms"]) + (" ?" if total_uncertain else ""),
            f"{entry['own_pct']:.2f}%",
            f"{entry['samples']}/{entry.get('total_samples', entry['samples'])}",
            threads,
        ])
    return rows


def function_table_headers(unit):
    return ["function", "module", "source", f"own {unit}", f"total {unit}", "own %",
            "samples own/total", "threads"]


def select_functions(summary, module=None, thread=None, sort="own", limit=20,
                     show_plumbing=False, hide_plumbing=None):
    functions = summary.get("functions") or {}
    regular = functions.get("list") or []
    waiting = functions.get("waiting") or []
    selected = regular
    if module:
        wanted = module.strip().lower()
        if wanted in ("waiting", "waiting (spin)", "waiting(spin)"):
            selected = waiting
        else:
            selected = [entry for entry in regular
                        if str(entry.get("module", "")).lower() == wanted]
    if thread:
        wanted_thread = thread.strip().lower()
        selected = [
            entry for entry in selected
            if any(str(item.get("name", "")).lower() == wanted_thread
                   for item in entry.get("threads", []))
        ]
    if hide_plumbing is None:
        hide_plumbing = sort == "total" and not show_plumbing
    if hide_plumbing:
        selected = [entry for entry in selected if not entry.get("plumbing")]
    sort_key = "total_seconds" if sort == "total" else "own_seconds"
    selected = sorted(
        selected,
        key=lambda entry: (-entry.get(sort_key, 0.0), -entry.get("total_seconds", 0.0),
                           entry.get("display", ""), entry.get("module", "")))
    if limit is not None and limit > 0:
        selected = selected[:limit]
    return selected


def format_function_section(entries, unit, limit_note=None, basis="own"):
    headers = function_table_headers(unit)
    rows = function_table_rows(entries, unit, basis=basis)
    lines = [table_text(rows, headers, right_align=[3, 4, 5, 6])]
    if any(entry.get("uncertain") or entry.get("total_uncertain") for entry in entries):
        lines.append(
            "? marks a value with fewer than 25 samples: relative error 1/sqrt(n) above "
            "20%. Own and total samples are judged separately.")
    if limit_note:
        lines.append(limit_note)
    return "\n".join(lines)


def report_text(summary, show_all=False):
    meta = summary.get("meta") or {}
    unit = summary["metric"]
    debug = meta.get("debug_server") or {}
    lines = []
    lines.append(f"flame report: {summary.get('directory') or meta.get('directory') or ''}".rstrip())
    binary = meta.get("binary") or "unknown binary"
    build_id = meta.get("build_id") or "no build id"
    commit = meta.get("git_commit") or "unknown commit"
    lines.append(f"binary: {binary} (build id {build_id}, commit {commit})")
    lines.append(
        f"wall: {format_seconds(meta.get('wall_seconds'))}, rate: {meta.get('rate')} Hz, "
        f"samples: {summary['samples']['total']}, lost: {summary['samples']['lost']}")
    lines.append(
        f"CPU: {format_seconds(summary['cpu']['total_seconds'])}, "
        f"perf: {format_seconds(meta.get('perf_cpu_seconds'))}")
    frames = summary["cpu"].get("frames")
    if isinstance(frames, int) and frames > 0:
        lines.append(
            f"presents: {frames} frames, {summary['cpu']['ms_per_frame']:.2f} CPU ms per frame")
    else:
        if debug.get("available"):
            lines.append("presents: no usable frame count from the debug server; using CPU ms/s")
        else:
            lines.append(
                f"presents: unavailable ({debug.get('note') or 'debug server did not answer'}); "
                "using CPU ms/s")
    if summary["base_metric"]:
        lines.append(f"metric: {summary['metric']} ({summary['base_metric']:.2f})")
    if summary.get("warnings"):
        lines.append("warnings:")
        for warning in summary["warnings"]:
            lines.append(f"  - {warning}")
    modules = summary.get("modules") or []
    if not modules:
        lines.append("no samples recorded")
    else:
        unit = summary["metric"]
        headers = ["module", "charged %", "self %", f"charged {unit}", f"self {unit}",
                   "charged samples"]
        project_rows = []
        special_rows = []
        hidden = 0
        for item in modules:
            if not show_all and max(item["charged_pct"], item["self_pct"]) < 0.05:
                hidden += 1
                continue
            row = [
                item["name"],
                f"{item['charged_pct']:.1f}%",
                f"{item['self_pct']:.1f}%",
                format_ms(item["charged_ms"]),
                format_ms(item["self_ms"]),
                str(item["charged_samples"]),
            ]
            if item.get("special"):
                special_rows.append(row)
            else:
                project_rows.append(row)
        lines.append("")
        lines.append("project modules:")
        if project_rows:
            lines.append(table_text(project_rows, headers, right_align=headers[1:]))
        else:
            lines.append("none shown")
        lines.append("")
        lines.append("special buckets:")
        if special_rows:
            lines.append(table_text(special_rows, headers, right_align=headers[1:]))
        else:
            lines.append("none shown")
        if hidden:
            lines.append(f"{hidden} more, --all shows them")
        waiting = summary.get("waiting") or {}
        by_module = waiting.get("by_module") or []
        if by_module:
            charged_to = ", ".join(f"{item['name']} {item['pct']:.1f}%" for item in by_module)
        else:
            charged_to = "none"
        lines.append(
            f"waiting (spin): {waiting.get('pct', 0.0):.1f}% of CPU "
            f"({format_ms(waiting.get('ms', 0.0))}) — would have been charged to: {charged_to}")
    function_section = summary.get("functions") or {}
    function_entries = sorted(
        function_section.get("list") or [],
        key=lambda entry: (-entry.get("own_seconds", 0.0),
                           -entry.get("total_seconds", 0.0), entry.get("display", "")))
    if function_entries:
        lines.append("")
        lines.append("functions (top 10 by own):")
        lines.append(format_function_section(
            function_entries[:10], unit,
            f"top 10 of {len(function_entries)} listed functions; "
            f"cap {function_section.get('cap', FUNCTION_CAP)}"))
    threads = summary.get("threads") or []
    if threads:
        lines.append("")
        thread_rows = []
        hidden_threads = 0
        limiting_shown = False
        for item in threads:
            busy = item.get("busy_pct")
            if not show_all and (busy is None or busy < 1.0):
                hidden_threads += 1
                continue
            if item["limiting"]:
                limiting_shown = True
            name = item["name"]
            if item["count"] > 1:
                name = f"{name} x{item['count']}"
            if item["limiting"]:
                name = f"{name} *"
            top = ", ".join(
                f"{entry['name']} {entry['charged_pct']:.0f}%" for entry in item["top"])
            thread_rows.append([
                name,
                format_pct(busy),
                format_pct(item.get("waiting_pct", 0.0)),
                format_pct(item["max_busy_pct"]) if item["count"] > 1 else "",
                top,
            ])
        headers = ["thread", "busy %", "waiting %", "max busy %", "top modules (charged)"]
        lines.append(table_text(thread_rows, headers, right_align=headers[1:4]))
        if hidden_threads:
            lines.append(f"{hidden_threads} more, --all shows them")
        if limiting_shown:
            lines.append("")
            lines.append(
                "* busy minus waiting above about 85%: this thread looks busy enough to limit "
                "the frame. The busiest module does not automatically limit FPS; a frame waits "
                "for its slowest thread or the GPU, and waiting is not in this CPU recording.")
    else:
        lines.append("")
        lines.append("no thread CPU samples")
    return "\n".join(lines) + "\n"


def module_color(name):
    fixed = {
        SPECIAL_GUEST: "hsl(279, 62%, 47%)",
        SPECIAL_WAITING: "hsl(38, 85%, 42%)",
        SPECIAL_KERNEL: "hsl(355, 62%, 43%)",
        SPECIAL_GPU: "hsl(24, 78%, 46%)",
        SPECIAL_VIDEO: "hsl(202, 72%, 42%)",
        SPECIAL_SYSTEM: "hsl(210, 12%, 45%)",
        SPECIAL_THIRD: "hsl(172, 65%, 35%)",
        SPECIAL_UNKNOWN: "hsl(0, 0%, 50%)",
        BUCKET_ROOT: "hsl(48, 70%, 40%)",
        "other": "hsl(220, 12%, 35%)",
        "thread": "hsl(215, 40%, 42%)",
    }
    if name in fixed:
        return fixed[name]
    hue = zlib.crc32(str(name).encode("utf-8")) % 360
    return f"hsl({hue}, 62%, 45%)"


def escape_html(value):
    text = str(value)
    return (text.replace("&", "&amp;").replace("<", "&lt;").replace(">", "&gt;")
            .replace('"', "&quot;").replace("'", "&#39;"))


def json_for_script(value):
    text = json.dumps(value, separators=(",", ":"), ensure_ascii=False)
    return (text.replace("&", "\\u0026").replace("<", "\\u003c").replace(">", "\\u003e")
            .replace("\u2028", "\\u2028").replace("\u2029", "\\u2029"))


class TreeNode:
    __slots__ = ("name", "module", "weight", "children", "key")

    def __init__(self, name, module, key=None):
        self.name = name
        self.module = module
        self.weight = 0.0
        self.children = {}
        self.key = key


def build_tree(meta, samples, display_map=None):
    display_map = display_map or {}
    root_path = Path(meta.get("repo_root") or ROOT)
    records, _cycle_weight, _sample_count, _known, _process = \
        allocate_thread_records(meta, samples)
    roots = {}
    for record in records.values():
        if record["total"] <= 0 and record["sample_count"] == 0:
            continue
        group_name = record["group"]
        node = roots.get(group_name)
        if node is None:
            node = TreeNode(group_name, "thread")
            roots[group_name] = node
        node.weight += record["total"]
        sample_list = record["samples"]
        weight_sum = record["weight"]
        if sample_list and weight_sum > 0:
            for _index, sample, weight in sample_list:
                user_seconds = record["utime"] * weight / weight_sum
                if user_seconds <= 0:
                    continue
                frames = list(reversed(sample.frames)) if sample.frames else [
                    Frame("(no call stack)", SPECIAL_UNKNOWN)]
                current = node
                for frame in frames:
                    identity = function_identity(frame, root_path)
                    key_id = function_id(identity)
                    child = current.children.get(key_id)
                    if child is None:
                        name = display_map.get(key_id) or default_function_display(identity)
                        child = TreeNode(name, identity[0], key_id)
                        current.children[key_id] = child
                    child.weight += user_seconds
                    current = child
        elif record["utime"] > 0:
            identity = (SPECIAL_UNKNOWN, "(no samples)", "", 0)
            key_id = function_id(identity)
            child = node.children.get(key_id)
            if child is None:
                child = TreeNode(display_map.get(key_id, "(no samples)"),
                                 SPECIAL_UNKNOWN, key_id)
                node.children[key_id] = child
            child.weight += record["utime"]
        if record["stime"] > 0:
            key_id = "__kernel__"
            child = node.children.get(key_id)
            if child is None:
                child = TreeNode("(kernel)", SPECIAL_KERNEL, key_id)
                node.children[key_id] = child
            child.weight += record["stime"]
    total_time = sum(node.weight for node in roots.values())
    return roots, total_time


def prune_into(node, total_weight, threshold):
    if not node.children:
        return 1
    kept = []
    other_weight = 0.0
    for child in node.children.values():
        if child.weight / total_weight < threshold:
            other_weight += child.weight
        else:
            kept.append(child)
    new_children = {}
    count = 1
    for child in sorted(kept, key=lambda item: (-item.weight, item.name)):
        count += prune_into(child, total_weight, threshold)
        new_children[(child.name, child.module, child.key)] = child
    if other_weight > 0:
        other = TreeNode("(other)", "other")
        other.weight = other_weight
        new_children[(other.name, other.module, other.key)] = other
        count += 1
    node.children = new_children
    return count


def clone_tree(node):
    copy = TreeNode(node.name, node.module, node.key)
    copy.weight = node.weight
    for child in node.children.values():
        clone = clone_tree(child)
        copy.children[(clone.name, clone.module, clone.key)] = clone
    return copy


def prune_roots(roots, total_weight, threshold=MERGE_THRESHOLD, max_nodes=MAX_TREE_NODES):
    current_threshold = threshold
    best = None
    for _ in range(16):
        cloned = {name: clone_tree(node) for name, node in roots.items()}
        count = 0
        for root in cloned.values():
            count += prune_into(root, total_weight, current_threshold)
        best = (cloned, count)
        if count <= max_nodes:
            return cloned, count
        current_threshold *= 2.0
    return best


def node_to_list(node):
    return [
        node.name,
        node.module,
        node.weight,
        [node_to_list(child) for child in sorted(
            node.children.values(), key=lambda item: (-item.weight, item.name))],
        node.key,
    ]


def collect_tree_modules(roots):
    modules = set()
    stack = list(roots.values())
    while stack:
        node = stack.pop()
        modules.add(node.module)
        stack.extend(node.children.values())
    return modules


def compact_html_function(entry):
    def compact_relation(item):
        return {
            "id": item.get("id"),
            "display": item.get("display"),
            "function": item.get("function"),
            "ms": item.get("ms", 0.0),
            "pct": item.get("pct", 0.0),
            "source": item.get("source", ""),
        }
    return {
        "id": entry.get("id"),
        "display": entry.get("display"),
        "function": entry.get("function"),
        "module": entry.get("module"),
        "source": entry.get("source", ""),
        "file": entry.get("file", ""),
        "line": entry.get("line", 0),
        "own_ms": entry.get("own_ms", 0.0),
        "total_ms": entry.get("total_ms", 0.0),
        "own_pct": entry.get("own_pct", 0.0),
        "total_pct": entry.get("total_pct", 0.0),
        "own_seconds": entry.get("own_seconds", 0.0),
        "total_seconds": entry.get("total_seconds", 0.0),
        "samples": entry.get("samples", 0),
        "total_samples": entry.get("total_samples", entry.get("samples", 0)),
        "relative_error": entry.get("relative_error"),
        "total_relative_error": entry.get("total_relative_error"),
        "uncertain": bool(entry.get("uncertain")),
        "total_uncertain": bool(entry.get("total_uncertain", entry.get("uncertain"))),
        "plumbing": bool(entry.get("plumbing")),
        "line_known": bool(entry.get("line_known", True)),
        "start_line": entry.get("start_line"),
        "sampled_line": entry.get("sampled_line"),
        "threads": [
            {"name": item.get("name"), "pct": item.get("pct", 0.0),
             "ms": item.get("ms", 0.0)}
            for item in entry.get("threads", [])
        ],
        "callers": [compact_relation(item) for item in entry.get("callers", [])],
        "callees": [compact_relation(item) for item in entry.get("callees", [])],
    }


def render_html(summary, samples):
    function_section = summary.get("functions") or {}
    function_entries = [compact_html_function(entry)
                        for entry in function_section.get("list") or []]
    waiting_entries = [compact_html_function(entry)
                       for entry in function_section.get("waiting") or []]
    display_map = {entry["id"]: entry["display"]
                   for entry in function_entries + waiting_entries}
    roots, total_weight = build_tree(summary.get("meta") or {}, samples, display_map)
    roots, node_count = prune_roots(roots, total_weight, MERGE_THRESHOLD, MAX_TREE_NODES)
    sorted_roots = sorted(roots.values(), key=lambda item: (-item.weight, item.name))
    top_nodes = [node_to_list(node) for node in sorted_roots]
    all_modules = {item["name"] for item in summary.get("modules") or []}
    all_modules.update(collect_tree_modules(roots))
    all_modules.update(("thread", "other"))
    colors = {name: module_color(name) for name in sorted(all_modules)}
    payload = {
        "total_weight": total_weight,
        "total_cpu_ms": summary["cpu"]["total_ms"],
        "metric": summary["metric"],
        "base_metric": summary["base_metric"],
        "top": top_nodes,
        "colors": colors,
        "threads": summary.get("threads") or [],
        "functions": function_entries,
        "waiting_functions": waiting_entries,
        "function_cap": function_section.get("cap", FUNCTION_CAP),
        "omitted_functions": function_section.get("omitted_functions", 0),
        "omitted_own_seconds": function_section.get("omitted_own_seconds", 0.0),
    }
    bars = []

    def module_bar_rows(items):
        rows = []
        for item in items:
            color = module_color(item["name"])
            charged_width = max(0.0, min(100.0, item["charged_pct"]))
            self_width = max(0.0, min(100.0, item["self_pct"]))
            module_attr = escape_html(item["name"])
            rows.append(
                "<div class=\"modrow\">"
                "<div class=\"modname\">"
                f"<button type=\"button\" class=\"modlink\" data-module=\"{module_attr}\" "
                "aria-pressed=\"false\">"
                f"<span class=\"swatch\" style=\"background:{color}\"></span>"
                f"{escape_html(item['name'])}</button></div>"
                f"<div class=\"barbox\" role=\"button\" tabindex=\"0\" data-module=\"{module_attr}\" "
                f"aria-label=\"Filter functions by {module_attr}\">"
                f"<div class=\"bar charged\" style=\"width:{charged_width:.3f}%;background:{color}\" "
                f"title=\"charged {item['charged_pct']:.2f}% {format_ms(item['charged_ms'])}\"></div>"
                "</div>"
                f"<div class=\"num\">{item['charged_pct']:.1f}% {escape_html(format_ms(item['charged_ms']))}</div>"
                f"<div class=\"barbox\" role=\"button\" tabindex=\"0\" data-module=\"{module_attr}\" "
                f"aria-label=\"Filter functions by {module_attr}\">"
                f"<div class=\"bar self\" style=\"width:{self_width:.3f}%;background:{color}\" "
                f"title=\"self {item['self_pct']:.2f}% {format_ms(item['self_ms'])}\"></div>"
                "</div>"
                f"<div class=\"num\">{item['self_pct']:.1f}% {escape_html(format_ms(item['self_ms']))}</div>"
                "</div>"
            )
        return rows

    if summary["modules"]:
        project_items = [item for item in summary["modules"] if not item.get("special")]
        special_items = [item for item in summary["modules"] if item.get("special")]
        bar_headers = (
            "<div class=\"modhead\">module</div><div class=\"modhead\">charged</div>"
            "<div class=\"modhead\"></div><div class=\"modhead\">self</div>"
            "<div class=\"modhead\"></div>"
        )
        bars.append("<div class=\"modblock\">Project modules</div>")
        bars.append(bar_headers)
        if project_items:
            bars.extend(module_bar_rows(project_items))
        else:
            bars.append("<div class=\"empty\">none</div>")
        bars.append("<div class=\"modblock\">Special buckets</div>")
        bars.append(bar_headers)
        if special_items:
            bars.extend(module_bar_rows(special_items))
        else:
            bars.append("<div class=\"empty\">none</div>")
    else:
        bars.append("<p class=\"empty\">No samples recorded.</p>")
    thread_options = ["<option value=\"__all__\">All threads</option>"]
    for item in summary.get("threads") or []:
        label = item["name"]
        if item["count"] > 1:
            label = f"{label} x{item['count']}"
        if item["busy_pct"] is not None:
            label = f"{label} ({item['busy_pct']:.0f}% busy)"
        thread_options.append(
            f"<option value=\"{escape_html(item['name'])}\">{escape_html(label)}</option>")
    thread_options_text = "\n".join(thread_options)
    meta = summary.get("meta") or {}
    debug = meta.get("debug_server") or {}
    info_parts = []
    info_parts.append(f"binary {meta.get('binary') or 'unknown'}")
    info_parts.append(f"build {meta.get('build_id') or 'no build id'}")
    info_parts.append(f"commit {meta.get('git_commit') or 'unknown'}")
    info_parts.append(f"wall {format_seconds(meta.get('wall_seconds'))}")
    info_parts.append(f"rate {meta.get('rate')} Hz")
    info_parts.append(f"samples {summary['samples']['total']}")
    info_parts.append(f"lost {summary['samples']['lost']}")
    if summary["cpu"].get("frames"):
        info_parts.append(f"{summary['cpu']['frames']} frames")
        info_parts.append(f"{summary['cpu']['ms_per_frame']:.2f} CPU ms/frame")
    else:
        info_parts.append(f"presents unavailable ({debug.get('note') or 'no answer'})")
        if summary["cpu"].get("cpu_ms_per_s") is not None:
            info_parts.append(f"{summary['cpu']['cpu_ms_per_s']:.2f} CPU ms/s")
    info_parts.append(f"CPU {format_seconds(summary['cpu']['total_seconds'])}")
    waiting = summary.get("waiting") or {}
    info_parts.append(f"waiting {waiting.get('pct', 0.0):.1f}%")
    warnings_html = ""
    if summary.get("warnings"):
        warnings_html = "<ul class=\"warnings\">" + "".join(
            f"<li>{escape_html(item)}</li>" for item in summary["warnings"]) + "</ul>"
    html = HTML_TEMPLATE
    html = html.replace("__TITLE__", escape_html(f"Flame report - {meta.get('binary') or 'Eglantine'}"))
    html = html.replace("__INFO__", escape_html(" · ".join(info_parts)))
    html = html.replace("__WARNINGS__", warnings_html)
    html = html.replace("__BARS__", "\n".join(bars))
    html = html.replace("__THREAD_OPTIONS__", thread_options_text)
    html = html.replace("__FUNCTION_THREAD_OPTIONS__", thread_options_text)
    html = html.replace("__PAYLOAD__", json_for_script(payload))
    html = html.replace("__METRIC__", escape_html(summary["metric"]))
    return html


HTML_TEMPLATE = """<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>__TITLE__</title>
<style>
:root{--bg:#fff;--fg:#151515;--muted:#555;--panel:#f3f4f6;--panel2:#e9edf2;--border:#d1d5db;--track:#e5e7eb;--tip:#fff;--blue:#2563eb;--selected:#dbeafe}
@media (prefers-color-scheme:dark){:root{--bg:#111418;--fg:#e8eaed;--muted:#aab0b8;--panel:#1b2027;--panel2:#242b34;--border:#343b45;--track:#2a3038;--tip:#1f242c;--blue:#7aa2ff;--selected:#1e3a5f}}
*{box-sizing:border-box}
body{margin:0;padding:18px;font:14px/1.45 system-ui,-apple-system,Segoe UI,Roboto,sans-serif;background:var(--bg);color:var(--fg)}
h1{font-size:20px;margin:0 0 6px}
h2{font-size:16px;margin:22px 0 8px}
h3{font-size:14px;margin:10px 0 4px}
.meta{color:var(--muted);font-size:12px;word-break:break-all}
.warnings{color:#b45309;margin:8px 0;padding-left:20px}
@media (prefers-color-scheme:dark){.warnings{color:#fbbf24}}
.controls{display:flex;flex-wrap:wrap;gap:10px;align-items:center;margin:12px 0}
select,input,button{font:inherit;padding:4px 8px;border:1px solid var(--border);border-radius:4px;background:var(--panel);color:var(--fg)}
input{min-width:180px}
input[type=checkbox]{min-width:auto;width:auto;padding:0}
button{cursor:pointer}
button:hover{background:var(--panel2)}
:focus-visible{outline:2px solid var(--blue);outline-offset:2px}
#flamewrap{position:relative;border:1px solid var(--border);border-radius:6px;background:var(--panel);padding:4px;overflow:auto}
#flame{display:block;width:100%}
.modbars{display:grid;grid-template-columns:minmax(120px,220px) 1fr 150px 1fr 150px;gap:4px 10px;align-items:center}
.modhead{color:var(--muted);font-size:12px}
.modblock{grid-column:1/-1;font-weight:600;margin-top:8px}
.modrow{display:contents}
.modname{display:flex;align-items:center;gap:6px;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
.modlink{display:flex;align-items:center;gap:6px;background:none;border:1px solid transparent;padding:1px 3px;border-radius:4px;color:var(--fg);text-align:left;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;width:100%;font:inherit}
.modlink:hover{background:var(--panel2)}
.modlink.active,.barbox.active{outline:2px solid var(--blue);outline-offset:1px}
.swatch{width:10px;height:10px;border-radius:2px;flex:0 0 auto}
.barbox{height:16px;background:var(--track);border-radius:3px;overflow:hidden;cursor:pointer}
.bar{height:100%;border-radius:3px;opacity:.9;pointer-events:none}
.bar.self{opacity:.55}
.num{font-variant-numeric:tabular-nums;font-size:12px;color:var(--muted);white-space:nowrap}
.tablewrap{border:1px solid var(--border);border-radius:6px;overflow:auto;max-height:520px;background:var(--panel)}
#fntable{border-collapse:collapse;width:100%;font-size:13px;table-layout:fixed}
#fntable th{position:sticky;top:0;background:var(--panel2);border-bottom:1px solid var(--border);text-align:left;font-weight:600;z-index:1}
#fntable th button{border:0;background:transparent;padding:6px 8px;width:100%;text-align:left;font:inherit;font-weight:600;color:var(--fg);white-space:normal}
#fntable th[aria-sort=ascending] button::after{content:" ↑"}
#fntable th[aria-sort=descending] button::after{content:" ↓"}
#fntable td{padding:4px 8px;border-bottom:1px solid var(--border);vertical-align:top;overflow-wrap:anywhere}
#fntable td.numcell{text-align:right;font-variant-numeric:tabular-nums;white-space:nowrap}
#fntable tr.fnrow{cursor:pointer}
#fntable tr.fnrow:hover{background:var(--panel2)}
#fntable tr.fnrow.selected{background:var(--selected)}
#fntable tr.fnrow.uncertain .fnname{font-style:italic}
.fnname{overflow-wrap:anywhere}
.fnsource{overflow-wrap:anywhere;color:var(--muted)}
.fnthreads{overflow-wrap:anywhere;color:var(--muted)}
.uncertain{display:inline-block;margin-left:5px;padding:0 4px;border:1px solid #b45309;border-radius:3px;color:#b45309;font-size:11px;white-space:nowrap}
@media (prefers-color-scheme:dark){.uncertain{border-color:#fbbf24;color:#fbbf24}}
.detail{border:1px solid var(--border);border-radius:6px;background:var(--panel);padding:10px 12px;margin:8px 0}
.detail h3{margin:0 0 6px}
.detail code{font-size:12px;word-break:break-all}
.detail .fullname{color:var(--muted);font-size:12px;word-break:break-all;margin:2px 0 6px}
.detail .closebtn{float:right;margin-left:10px}
.detail .relgrid{display:grid;grid-template-columns:repeat(auto-fit,minmax(260px,1fr));gap:10px 18px}
.detail .rellist{margin:0;padding-left:18px}
.detail .rellist li{margin:3px 0}
.rellink{border:0;background:none;padding:0;color:var(--blue);text-decoration:underline;font:inherit;cursor:pointer}
.relmeta{color:var(--muted);font-size:12px}
.hl{color:var(--muted);font-size:12px}
#tooltip{position:fixed;pointer-events:none;display:none;z-index:10;background:var(--tip);color:var(--fg);border:1px solid var(--border);border-radius:5px;padding:6px 8px;font-size:12px;max-width:520px;box-shadow:0 4px 14px rgba(0,0,0,.18)}
#tooltip b{display:block;margin-bottom:2px;word-break:break-all}
#status{color:var(--muted);font-size:12px}
.empty{color:var(--muted);font-style:italic}
#flame rect{stroke:var(--border);stroke-width:.6}
#flame text{pointer-events:none;font-size:11px;fill:#fff;paint-order:stroke;stroke:rgba(0,0,0,.55);stroke-width:2px}
</style>
</head>
<body>
<h1>Flame report</h1>
<div class="meta">__INFO__</div>
__WARNINGS__
<h2>Module CPU (charged and self, __METRIC__)</h2>
<div class="modbars">
__BARS__
</div>
<h2 id="functions">Functions</h2>
<div class="controls">
<label>Filter <input id="fnfilter" type="search" placeholder="function, module or source"></label>
<label>Thread <select id="funthread">__FUNCTION_THREAD_OPTIONS__</select></label>
<label><input id="showplumbing" type="checkbox"> Show thread/std plumbing</label>
<button id="fnreset" type="button">Clear filters</button>
<span id="fnstatus"></span>
</div>
<div id="fndetail" class="detail" hidden></div>
<div class="tablewrap">
<table id="fntable">
<colgroup><col style="width:32%"><col style="width:10%"><col style="width:20%"><col style="width:8%"><col style="width:8%"><col style="width:6%"><col style="width:6%"><col style="width:10%"></colgroup>
<thead>
<tr>
<th><button type="button" class="sort" data-sort="display">Function</button></th>
<th><button type="button" class="sort" data-sort="module">Module</button></th>
<th><button type="button" class="sort" data-sort="source">Source</button></th>
<th><button type="button" class="sort" data-sort="own_seconds">Own __METRIC__</button></th>
<th><button type="button" class="sort" data-sort="total_seconds">Total __METRIC__</button></th>
<th><button type="button" class="sort" data-sort="own_pct">%</button></th>
<th><button type="button" class="sort" data-sort="samples">Samples own/total</button></th>
<th><button type="button" class="sort" data-sort="threads">Threads</button></th>
</tr>
</thead>
<tbody id="fnbody"></tbody>
</table>
</div>
<div id="fnfoot" class="relmeta"></div>
<h2>Flame graph</h2>
<div class="controls">
<label>Thread <select id="threadsel">__THREAD_OPTIONS__</select></label>
<button id="resetbtn" type="button">Reset zoom</button>
<label>Search <input id="search" type="search" placeholder="function or module"></label>
<span id="status"></span>
<span id="flamehlinfo" class="hl"></span>
</div>
<div id="flamewrap"><svg id="flame" xmlns="http://www.w3.org/2000/svg"></svg></div>
<div id="tooltip"></div>
<script>
var DATA=__PAYLOAD__;
var state={group:"__all__",view:null,zoomStack:[],matches:[],moduleFilter:null,threadFilter:"__all__",fnSort:{key:"own_seconds",dir:-1},selectedFunction:null,viewLabel:"",showPlumbing:false};
var svg=document.getElementById("flame");
var tip=document.getElementById("tooltip");
var statusEl=document.getElementById("status");
var hlInfoEl=document.getElementById("flamehlinfo");
var fnbody=document.getElementById("fnbody");
var fndetail=document.getElementById("fndetail");
var fnstatus=document.getElementById("fnstatus");
var fnfoot=document.getElementById("fnfoot");
var fnfilter=document.getElementById("fnfilter");
var funthread=document.getElementById("funthread");
var threadsel=document.getElementById("threadsel");
var search=document.getElementById("search");
var showplumbing=document.getElementById("showplumbing");
var FBYID={};
(DATA.functions||[]).forEach(function(e){FBYID[e.id]=e});
(DATA.waiting_functions||[]).forEach(function(e){FBYID[e.id]=e});
function fmtMs(value){
  if(value===null||value===undefined)return "-";
  var n=Number(value);
  if(!isFinite(n))return "-";
  if(Math.abs(n)>=1000)return n.toFixed(0);
  if(Math.abs(n)>=10)return n.toFixed(2);
  return n.toFixed(3);
}
function pctText(part,whole){return whole>0?(100*part/whole).toFixed(1):"0.0"}
function colorForNode(node){var m=node[1];return DATA.colors[m]||DATA.colors["other"]||"#888"}
function colorForModule(name){return DATA.colors[name]||"#888"}
function nameOf(node){return String(node[0])}
function fullNameOf(node){var e=FBYID[keyOf(node)];return e?e.function:nameOf(node)}
function weightOf(node){return Number(node[2])||0}
function childrenOf(node){return node[3]||[]}
function keyOf(node){return (node.length>4&&node[4])?String(node[4]):""}
function baseNodes(){
  if(state.group==="__all__"){return DATA.top}
  for(var i=0;i<DATA.top.length;i++){if(DATA.top[i][0]===state.group){return DATA.top[i][3]||[]}}
  return [];
}
function msText(w){return DATA.total_weight>0?(DATA.base_metric*w/DATA.total_weight):0}
function makeRect(x,y,w,h,node,viewTotal){
  var r=document.createElementNS("http://www.w3.org/2000/svg","rect");
  r.setAttribute("x",x.toFixed(2));r.setAttribute("y",y);r.setAttribute("width",Math.max(0.1,w).toFixed(2));r.setAttribute("height",h);
  r.setAttribute("fill",colorForNode(node));
  r.style.cursor="pointer";
  r.addEventListener("mouseenter",function(ev){showTip(ev,node,viewTotal)});
  r.addEventListener("mousemove",function(ev){moveTip(ev)});
  r.addEventListener("mouseleave",hideTip);
  r.addEventListener("click",function(){
    if(node[1]==="thread"){setThreadFilter(nameOf(node));return;}
    var ch=childrenOf(node);
    if(ch.length){state.view=[node];state.zoomStack.push(nameOf(node));render();}
    else{var k=keyOf(node);if(k&&FBYID[k])selectFunction(k);}
  });
  svg.appendChild(r);
  state.matches.push({node:node,rect:r});
  if(w>34){
    var label=nameOf(node);
    var maxChars=Math.max(2,Math.floor(w/7));
    if(label.length>maxChars){label=label.slice(0,maxChars-1)+"…"}
    var t=document.createElementNS("http://www.w3.org/2000/svg","text");
    t.setAttribute("x",(x+3).toFixed(2));t.setAttribute("y",y+h-5);
    t.textContent=label;
    svg.appendChild(t);
  }
}
function describeView(nodes){
  var base;
  if(state.zoomStack.length){base="Zoomed into "+state.zoomStack.join(" > ");}
  else if(state.group==="__all__"){base="All threads";}
  else{base="Thread "+state.group;}
  var kind=(state.group==="__all__"&&!state.zoomStack.length)?"thread bars":"bars";
  return base+" · "+nodes.length+" "+kind;
}
function render(){
  var nodes=state.view||baseNodes();
  while(svg.firstChild){svg.removeChild(svg.firstChild)}
  state.matches=[];
  var total=0;
  for(var i=0;i<nodes.length;i++){total+=weightOf(nodes[i])}
  if(!nodes.length||total<=0){
    state.viewLabel="No samples for this selection";
    statusEl.textContent=state.viewLabel;
    svg.setAttribute("height","20");
    applyFlameStyles();
    return;
  }
  var wrap=document.getElementById("flamewrap");
  var W=Math.max(320,Math.floor((wrap.clientWidth||1004)-8));
  var rowH=20,maxDepth=0;
  function measure(node,d){if(d>maxDepth)maxDepth=d;var ch=childrenOf(node);for(var i=0;i<ch.length;i++)measure(ch[i],d+1)}
  for(var i=0;i<nodes.length;i++){measure(nodes[i],1)}
  var H=(maxDepth+1)*rowH+4;
  svg.setAttribute("viewBox","0 0 "+W+" "+H);svg.setAttribute("height",H);
  function place(node,x,w,d){
    makeRect(x,d*rowH+2,w,rowH-3,node,total);
    var ch=childrenOf(node);
    if(!ch.length)return;
    var childTotal=0;
    for(var i=0;i<ch.length;i++){childTotal+=weightOf(ch[i])}
    if(childTotal<=0)return;
    var fullWeight=Math.max(weightOf(node),childTotal);
    var cx=x;
    for(var i=0;i<ch.length;i++){
      var cw=w*weightOf(ch[i])/fullWeight;
      place(ch[i],cx,cw,d+1);
      cx+=cw;
    }
  }
  var x=0;
  for(var i=0;i<nodes.length;i++){
    var w=W*weightOf(nodes[i])/total;
    place(nodes[i],x,w,0);
    x+=w;
  }
  state.viewLabel=describeView(nodes);
  applyFlameStyles();
}
function showTip(ev,node,viewTotal){
  var w=weightOf(node);
  tip.textContent="";
  var title=document.createElement("b");title.textContent=fullNameOf(node);tip.appendChild(title);
  var l2=document.createElement("div");l2.textContent="module: "+node[1];tip.appendChild(l2);
  var l3=document.createElement("div");
  l3.textContent=pctText(w,viewTotal)+"% of view · "+pctText(w,DATA.total_weight)+"% of all · "+msText(w).toFixed(3)+" "+DATA.metric;
  tip.appendChild(l3);
  tip.style.display="block";moveTip(ev);
}
function moveTip(ev){tip.style.left=Math.min(window.innerWidth-260,ev.clientX+14)+"px";tip.style.top=Math.min(window.innerHeight-90,ev.clientY+14)+"px"}
function hideTip(){tip.style.display="none"}
function applyFlameStyles(){
  var q=search.value.trim().toLowerCase();
  var sel=state.selectedFunction;
  var hits=0;
  var hlCount=0;
  var hlWeight=0;
  for(var i=0;i<state.matches.length;i++){
    var item=state.matches[i];
    var node=item.node;
    var rect=item.rect;
    var full=fullNameOf(node).toLowerCase();
    var searchMatch=!q||nameOf(node).toLowerCase().indexOf(q)>=0||String(node[1]).toLowerCase().indexOf(q)>=0||full.indexOf(q)>=0;
    if(searchMatch&&q)hits++;
    var selMatch=!sel||keyOf(node)===sel;
    if(sel&&selMatch){hlCount++;hlWeight+=weightOf(node);}
    if(!q&&!sel){
      rect.style.opacity="1";rect.style.stroke="";rect.style.strokeWidth="";
    }else{
      var visible=searchMatch&&selMatch;
      rect.style.opacity=visible?"1":"0.14";
      if(sel&&selMatch){rect.style.stroke="#2563eb";rect.style.strokeWidth="3";}
      else if(q&&searchMatch){rect.style.stroke="#000";rect.style.strokeWidth="2";}
      else{rect.style.stroke="";rect.style.strokeWidth="";}
    }
  }
  var parts=[state.viewLabel];
  if(q){parts.push(hits+" matches");}
  statusEl.textContent=parts.join(" · ");
  if(sel&&FBYID[sel]){
    var entry=FBYID[sel];
    hlInfoEl.textContent="Highlighted "+hlCount+" flame bars, bar sum "+fmtMs(msText(hlWeight))+" "+DATA.metric+"; function total "+fmtMs(entry.total_ms)+" "+DATA.metric+" ("+entry.total_pct.toFixed(2)+"%)";
  }else{
    hlInfoEl.textContent="";
  }
}
function functionSortValue(entry,key){
  if(key==="display")return (entry.display||"").toLowerCase();
  if(key==="module")return (entry.module||"").toLowerCase();
  if(key==="source")return (entry.source||"").toLowerCase();
  if(key==="own_seconds")return Number(entry.own_seconds)||0;
  if(key==="total_seconds")return Number(entry.total_seconds)||0;
  if(key==="own_pct")return Number(entry.own_pct)||0;
  if(key==="samples")return Number(entry.samples)||0;
  if(key==="threads")return entry.threads&&entry.threads.length?(entry.threads[0].name||"").toLowerCase():"";
  return 0;
}
function updateModuleActive(){
  var nodes=document.querySelectorAll("[data-module]");
  for(var i=0;i<nodes.length;i++){
    var el=nodes[i];
    var active=state.moduleFilter!==null&&el.getAttribute("data-module")===state.moduleFilter;
    el.classList.toggle("active",active);
    if(el.tagName==="BUTTON"){el.setAttribute("aria-pressed",active?"true":"false");}
  }
}
function updateSortHeaders(){
  var buttons=document.querySelectorAll("#fntable th");
  for(var i=0;i<buttons.length;i++){
    var th=buttons[i];
    var btn=th.querySelector("button.sort");
    if(!btn)continue;
    if(btn.getAttribute("data-sort")===state.fnSort.key){
      th.setAttribute("aria-sort",state.fnSort.dir>0?"ascending":"descending");
    }else{
      th.setAttribute("aria-sort","none");
    }
  }
}
function toggleModuleFilter(name){
  state.moduleFilter=(state.moduleFilter===name)?null:name;
  updateModuleActive();
  renderFunctions();
}
function setThreadFilter(value){
  state.threadFilter=value;
  state.group=value;
  funthread.value=value;
  threadsel.value=value;
  state.view=null;
  state.zoomStack=[];
  renderFunctions();
  render();
}
function clearFunctionSelection(){
  state.selectedFunction=null;
  renderDetail();
  applyFlameStyles();
  renderFunctions();
}
function selectFunction(id){
  if(!FBYID[id])return;
  state.selectedFunction=id;
  renderFunctions();
  renderDetail();
  applyFlameStyles();
}
function clearAllFilters(){
  state.moduleFilter=null;
  state.threadFilter="__all__";
  state.group="__all__";
  state.view=null;
  state.zoomStack=[];
  state.selectedFunction=null;
  state.showPlumbing=false;
  fnfilter.value="";
  search.value="";
  funthread.value="__all__";
  threadsel.value="__all__";
  showplumbing.checked=false;
  updateModuleActive();
  renderFunctions();
  renderDetail();
  render();
}
function renderFunctions(){
  var q=fnfilter.value.trim().toLowerCase();
  var module=state.moduleFilter;
  var waitingMode=module!==null&&module.toLowerCase()==="waiting (spin)";
  var sourceList=waitingMode?(DATA.waiting_functions||[]):(DATA.functions||[]);
  var totalSort=state.fnSort.key==="total_seconds";
  var hiddenPlumbing=0;
  var rows=sourceList.filter(function(entry){
    if(module!==null&&!waitingMode&&String(entry.module)!==module)return false;
    if(state.threadFilter!=="__all__"){
      var ok=false;
      var threads=entry.threads||[];
      for(var i=0;i<threads.length;i++){if(threads[i].name===state.threadFilter){ok=true;break;}}
      if(!ok)return false;
    }
    if(q){
      var hay=(entry.display+" "+entry.function+" "+entry.module+" "+(entry.source||"")+" "+(entry.file||"")).toLowerCase();
      if(hay.indexOf(q)<0)return false;
    }
    if(totalSort&&!state.showPlumbing&&entry.plumbing){hiddenPlumbing++;return false;}
    return true;
  });
  var basisTotal=totalSort;
  var key=state.fnSort.key;
  var dir=state.fnSort.dir;
  rows.sort(function(a,b){
    var va=functionSortValue(a,key);
    var vb=functionSortValue(b,key);
    var cmp=0;
    if(typeof va==="number"&&typeof vb==="number"){cmp=va-vb;}
    else{cmp=String(va).localeCompare(String(vb));}
    if(cmp===0){cmp=String(a.display||"").localeCompare(String(b.display||""));}
    return cmp*dir;
  });
  var keepFocus=null;
  var active=document.activeElement;
  if(active&&active.classList&&active.classList.contains("fnrow")){
    keepFocus=active.getAttribute("data-id");
  }
  var frag=document.createDocumentFragment();
  for(var i=0;i<rows.length;i++){
    var entry=rows[i];
    var activeUncertain=basisTotal?Boolean(entry.total_uncertain):Boolean(entry.uncertain);
    var tr=document.createElement("tr");
    tr.className="fnrow"+(activeUncertain?" uncertain":"")+(state.selectedFunction===entry.id?" selected":"");
    tr.tabIndex=0;
    tr.setAttribute("role","button");
    tr.setAttribute("data-id",entry.id);
    (function(item){
      tr.addEventListener("click",function(){selectFunction(item.id)});
      tr.addEventListener("keydown",function(ev){
        if(ev.key==="Enter"||ev.key===" "){ev.preventDefault();selectFunction(item.id);}
      });
    })(entry);
    var tdName=document.createElement("td");
    tdName.className="fnname";
    tdName.title=entry.function;
    var nameSpan=document.createElement("span");
    nameSpan.textContent=entry.display;
    tdName.appendChild(nameSpan);
    if(activeUncertain){
      var badge=document.createElement("span");
      badge.className="uncertain";
      var rel=entry.relative_error!==null&&entry.relative_error!==undefined?Math.round(entry.relative_error*100):null;
      var trel=entry.total_relative_error!==null&&entry.total_relative_error!==undefined?Math.round(entry.total_relative_error*100):null;
      badge.textContent="uncertain";
      badge.title="own: "+entry.samples+" samples"+(rel!==null?" ("+rel+"%)":"")+"; total: "+(entry.total_samples!==undefined?entry.total_samples:entry.samples)+" samples"+(trel!==null?" ("+trel+"%)":"");
      tdName.appendChild(badge);
    }
    tr.appendChild(tdName);
    var tdModule=document.createElement("td");
    var dot=document.createElement("span");
    dot.className="swatch";
    dot.style.background=colorForModule(entry.module);
    dot.style.display="inline-block";
    dot.style.marginRight="5px";
    tdModule.appendChild(dot);
    tdModule.appendChild(document.createTextNode(entry.module));
    tr.appendChild(tdModule);
    var tdSource=document.createElement("td");
    tdSource.className="fnsource";
    tdSource.textContent=entry.source||"-";
    var linePrefix=entry.line_known===false?"~":"";
    tdSource.title=entry.file?(entry.file+(entry.line?":"+linePrefix+entry.line:"")):"";
    tr.appendChild(tdSource);
    var tdOwn=document.createElement("td");
    tdOwn.className="numcell";
    tdOwn.textContent=fmtMs(entry.own_ms)+(entry.uncertain?" ?":"");
    tr.appendChild(tdOwn);
    var tdTotal=document.createElement("td");
    tdTotal.className="numcell";
    tdTotal.textContent=fmtMs(entry.total_ms)+(entry.total_uncertain?" ?":"");
    tr.appendChild(tdTotal);
    var tdPct=document.createElement("td");
    tdPct.className="numcell";
    tdPct.textContent=Number(entry.own_pct).toFixed(2)+"%";
    tr.appendChild(tdPct);
    var tdSamples=document.createElement("td");
    tdSamples.className="numcell";
    tdSamples.textContent=String(entry.samples)+"/"+String(entry.total_samples!==undefined?entry.total_samples:entry.samples);
    tr.appendChild(tdSamples);
    var tdThreads=document.createElement("td");
    tdThreads.className="fnthreads";
    var threadItems=entry.threads||[];
    tdThreads.textContent=threadItems.slice(0,2).map(function(t){return t.name+" "+t.pct.toFixed(0)+"%"}).join(", ");
    tdThreads.title=threadItems.map(function(t){return t.name+" "+t.pct.toFixed(1)+"%"}).join("; ");
    tr.appendChild(tdThreads);
    frag.appendChild(tr);
  }
  while(fnbody.firstChild){fnbody.removeChild(fnbody.firstChild)}
  fnbody.appendChild(frag);
  if(keepFocus!==null){
    var children=fnbody.children;
    for(var i=0;i<children.length;i++){
      if(children[i].getAttribute("data-id")===keepFocus){children[i].focus();break;}
    }
  }
  var label=rows.length+" of "+sourceList.length+" functions";
  var filters=[];
  if(module!==null)filters.push("module "+module);
  if(state.threadFilter!=="__all__")filters.push("thread "+state.threadFilter);
  if(q)filters.push("text \\""+fnfilter.value.trim()+"\\"");
  if(totalSort&&!state.showPlumbing&&hiddenPlumbing>0)filters.push(hiddenPlumbing+" plumbing hidden");
  fnstatus.textContent=label+(filters.length?" · "+filters.join(" · "):"");
  fnfoot.textContent="Showing "+rows.length+" function rows; cap "+(DATA.function_cap||0)+", omitted "+(DATA.omitted_functions||0)+" functions ("+fmtMs(DATA.omitted_own_seconds*1000)+" ms own)."+(waitingMode?" Showing waiting (spin) functions.":"");
  updateSortHeaders();
}
function addRelationRow(list,item,denom){
  var li=document.createElement("li");
  var name;
  if(FBYID[item.id]){
    name=document.createElement("button");
    name.type="button";
    name.className="rellink";
    name.textContent=item.display||item.function;
    name.title=item.function;
    name.addEventListener("click",function(){selectFunction(item.id)});
  }else{
    name=document.createElement("span");
    name.textContent=item.display||item.function;
    name.title=item.function;
  }
  li.appendChild(name);
  var meta=document.createElement("span");
  meta.className="relmeta";
  meta.textContent=" — "+fmtMs(item.ms)+" "+DATA.metric+" ("+Number(item.pct||0).toFixed(1)+"%)"+(item.source?" · "+item.source:"");
  li.appendChild(meta);
  list.appendChild(li);
}
function renderDetail(){
  var entry=state.selectedFunction?FBYID[state.selectedFunction]:null;
  while(fndetail.firstChild){fndetail.removeChild(fndetail.firstChild)}
  if(!entry){fndetail.hidden=true;return;}
  fndetail.hidden=false;
  var close=document.createElement("button");
  close.type="button";
  close.className="closebtn";
  close.textContent="Clear selection";
  close.addEventListener("click",clearFunctionSelection);
  fndetail.appendChild(close);
  var h=document.createElement("h3");
  h.textContent=entry.display;
  fndetail.appendChild(h);
  var full=document.createElement("div");
  full.className="fullname";
  full.textContent="Full name: "+entry.function;
  fndetail.appendChild(full);
  var meta=document.createElement("div");
  meta.className="relmeta";
  var sourceLine=entry.source||"-";
  var ownRel=entry.relative_error!==null&&entry.relative_error!==undefined?Math.round(entry.relative_error*100)+"%":"unknown";
  var totalRel=entry.total_relative_error!==null&&entry.total_relative_error!==undefined?Math.round(entry.total_relative_error*100)+"%":"unknown";
  meta.textContent="module "+entry.module+" · source "+sourceLine+" · own "+fmtMs(entry.own_ms)+" "+DATA.metric+" ("+entry.own_pct.toFixed(2)+"%) · total "+fmtMs(entry.total_ms)+" "+DATA.metric+" ("+entry.total_pct.toFixed(2)+"%) · samples own "+entry.samples+(entry.uncertain?" (uncertain: "+ownRel+")":"")+", total "+entry.total_samples+(entry.total_uncertain?" (uncertain: "+totalRel+")":"");
  fndetail.appendChild(meta);
  var threads=entry.threads||[];
  if(threads.length){
    var tdiv=document.createElement("div");
    tdiv.className="relmeta";
    tdiv.textContent="Threads: "+threads.map(function(t){return t.name+" "+t.pct.toFixed(1)+"% ("+fmtMs(t.ms)+" "+DATA.metric+")"}).join("; ");
    fndetail.appendChild(tdiv);
  }
  var grid=document.createElement("div");
  grid.className="relgrid";
  [["Callers",entry.callers||[]],["Callees",entry.callees||[]]].forEach(function(pair){
    var box=document.createElement("div");
    var title=document.createElement("h3");
    title.textContent=pair[0];
    box.appendChild(title);
    var ul=document.createElement("ul");
    ul.className="rellist";
    if(!pair[1].length){
      var li=document.createElement("li");
      li.className="relmeta";
      li.textContent="none";
      ul.appendChild(li);
    }else{
      pair[1].forEach(function(item){addRelationRow(ul,item,entry.total_seconds||entry.own_seconds||0)});
    }
    box.appendChild(ul);
    grid.appendChild(box);
  });
  fndetail.appendChild(grid);
}
document.querySelectorAll("[data-module]").forEach(function(el){
  el.addEventListener("click",function(){toggleModuleFilter(el.getAttribute("data-module"));});
  if(el.tagName!=="BUTTON"){
    el.addEventListener("keydown",function(ev){
      if(ev.key==="Enter"||ev.key===" "){ev.preventDefault();toggleModuleFilter(el.getAttribute("data-module"));}
    });
  }
});
fnfilter.addEventListener("input",renderFunctions);
showplumbing.addEventListener("change",function(ev){state.showPlumbing=ev.target.checked;renderFunctions();});
funthread.addEventListener("change",function(ev){setThreadFilter(ev.target.value);});
threadsel.addEventListener("change",function(ev){setThreadFilter(ev.target.value);});
document.getElementById("fnreset").addEventListener("click",clearAllFilters);
document.querySelectorAll("#fntable th button.sort").forEach(function(btn){
  btn.addEventListener("click",function(){
    var key=btn.getAttribute("data-sort");
    if(state.fnSort.key===key){state.fnSort.dir=-state.fnSort.dir;}
    else{state.fnSort.key=key;state.fnSort.dir=(key==="display"||key==="module"||key==="source"||key==="threads")?1:-1;}
    renderFunctions();
  });
});
document.getElementById("resetbtn").addEventListener("click",function(){
  state.view=null;state.zoomStack=[];render();
});
search.addEventListener("input",applyFlameStyles);
document.addEventListener("keydown",function(ev){
  if(ev.key!=="Escape")return;
  if(state.selectedFunction){clearFunctionSelection();}
  else if(state.moduleFilter!==null||state.threadFilter!=="__all__"||fnfilter.value.trim()!==""||search.value.trim()!==""){clearAllFilters();}
});
window.addEventListener("resize",function(){render()});
renderFunctions();
render();
renderDetail();
</script>
</body>
</html>
"""


def write_report_files(directory, summary, samples):
    directory = Path(directory)
    (directory / "summary.json").write_text(
        json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    (directory / "flame.html").write_text(render_html(summary, samples), encoding="utf-8")


def report_recording(directory, runner=None, symbolizer=None, perf_files=None,
                     sample_window=None, write=True):
    analysis = analyze_recording(
        directory, runner=runner, symbolizer=symbolizer, perf_files=perf_files,
        sample_window=sample_window)
    if write:
        write_report_files(directory, analysis.summary, analysis.samples)
    return analysis


def run_report(args):
    directory = Path(args.directory)
    try:
        analysis = report_recording(directory)
    except FlameError as error:
        print(f"flame: {error}", file=sys.stderr)
        return 1
    summary = analysis.summary
    if args.json:
        print(json.dumps(summary, indent=2))
    else:
        sys.stdout.write(report_text(summary, show_all=args.all))
    return 0


def compact_result_function(entry):
    return {
        "display": entry.get("display"),
        "module": entry.get("module"),
        "source": entry.get("source", ""),
        "own_ms": entry.get("own_ms", 0.0),
        "total_ms": entry.get("total_ms", 0.0),
        "own_pct": entry.get("own_pct", 0.0),
        "total_pct": entry.get("total_pct", 0.0),
        "samples": entry.get("samples", 0),
        "total_samples": entry.get("total_samples", entry.get("samples", 0)),
        "uncertain": bool(entry.get("uncertain")),
        "total_uncertain": bool(entry.get("total_uncertain", entry.get("uncertain"))),
        "threads": [
            {"name": item.get("name"), "pct": item.get("pct", 0.0)}
            for item in entry.get("threads", [])[:3]
        ],
    }


def compact_report(summary, thread=None, module=None):
    directory = summary.get("directory") or (summary.get("meta") or {}).get("directory")
    directory_path = Path(directory).resolve() if directory else Path.cwd().resolve()
    meta = summary.get("meta") or {}
    cpu = summary.get("cpu") or {}
    samples = summary.get("samples") or {}
    warnings = list(summary.get("warnings") or [])
    sample_count = samples.get("total", 0)
    if isinstance(sample_count, int) and sample_count < FEW_SAMPLES_WARNING:
        warnings.append(
            f"few samples ({sample_count}, fewer than {FEW_SAMPLES_WARNING}); results are noisy")
    if meta.get("has_line_tables") is False:
        warnings.append(
            "wrong build: recorded binary has no line tables; run flame.py build-help and use "
            "the profiling binary")
    debug = meta.get("debug_server")
    if isinstance(debug, dict) and not debug.get("available"):
        warnings.append(
            "debug server did not answer; FPS and ms per frame unavailable")
    deduped_warnings = []
    for item in warnings:
        if item not in deduped_warnings:
            deduped_warnings.append(item)
    modules = sorted(
        summary.get("modules") or [],
        key=lambda item: (-item.get("charged_seconds", 0.0),
                          -item.get("self_seconds", 0.0), item.get("name", "")))
    compact_modules = [
        {
            "name": item.get("name"),
            "special": bool(item.get("special")),
            "charged_pct": item.get("charged_pct", 0.0),
            "self_pct": item.get("self_pct", 0.0),
            "charged_ms": item.get("charged_ms", 0.0),
            "self_ms": item.get("self_ms", 0.0),
            "charged_samples": item.get("charged_samples", 0),
        }
        for item in modules[:RESULT_MODULE_LIMIT]
    ]
    threads = [item for item in (summary.get("threads") or [])
               if isinstance(item.get("busy_pct"), (int, float))]
    threads.sort(key=lambda item: (-item.get("busy_pct", 0.0),
                                   -item.get("waiting_pct", 0.0), item.get("name", "")))
    compact_threads = [
        {
            "name": item.get("name"),
            "count": item.get("count", 1),
            "busy_pct": item.get("busy_pct", 0.0),
            "waiting_pct": item.get("waiting_pct", 0.0),
            "cpu_seconds": item.get("cpu_seconds", 0.0),
            "waiting_seconds": item.get("waiting_seconds", 0.0),
            "samples": item.get("samples", 0),
        }
        for item in threads[:RESULT_THREAD_LIMIT]
    ]
    own_functions = select_functions(
        summary, module=module, thread=thread, sort="own", limit=RESULT_FUNCTION_LIMIT,
        show_plumbing=False, hide_plumbing=True)
    total_functions = select_functions(
        summary, module=module, thread=thread, sort="total",
        limit=RESULT_FUNCTION_LIMIT + 1, show_plumbing=False, hide_plumbing=True)
    total_functions = [entry for entry in total_functions
                       if entry.get("module") != "unknown"][:RESULT_FUNCTION_LIMIT]
    waiting = summary.get("waiting") or {}
    frame_rate = cpu.get("frame_rate")
    result = {
        "directory": str(directory_path),
        "flame_html": str(directory_path / "flame.html"),
        "summary_json": str(directory_path / "summary.json"),
        "fps": cpu.get("frame_rate"),
        "frame_ms": 1000.0 / frame_rate if frame_rate else None,
        "cpu_ms_per_frame": cpu.get("ms_per_frame"),
        "waiting_pct": waiting.get("pct", 0.0),
        "modules": compact_modules,
        "threads": compact_threads,
        "functions": {
            "own": [compact_result_function(entry) for entry in own_functions],
            "total": [compact_result_function(entry) for entry in total_functions],
        },
        "warnings": deduped_warnings,
    }
    return result


def rolling_rotation(keep_seconds):
    keep = int(keep_seconds)
    interval = max(1, keep // 6)
    max_files = max(3, math.ceil(keep / interval) + 2)
    return interval, max_files


def perf_data_files(directory):
    directory = Path(directory)
    try:
        entries = list(directory.iterdir())
    except OSError:
        return []
    rotated = []
    for entry in entries:
        if not entry.is_file() or not entry.name.startswith("perf.data."):
            continue
        suffix = entry.name[len("perf.data."):]
        if suffix.isdigit():
            rotated.append(entry)
    if rotated:
        return sorted(rotated, key=lambda item: item.name)
    base = directory / "perf.data"
    if base.is_file():
        return [base]
    return []


def directory_bytes(directory):
    total = 0
    try:
        for root, _dirs, files in os.walk(directory):
            for name in files:
                try:
                    total += os.stat(os.path.join(root, name)).st_size
                except OSError:
                    pass
    except OSError:
        pass
    return total


class RollingRecorder:
    def __init__(self, pid, binary, elf, out, proc, keep_seconds, max_minutes,
                 rate, debug_address=None, status_provider=None, clock=None,
                 snapshot_fn=None, now_wall=None, started_mono=None,
                 started_iso=None, rotation_interval=None, max_files=None,
                 max_bytes=ROLLING_MAX_BYTES, poll_interval=ROLLING_POLL_SECONDS,
                 background=True, log_file=None, log_path=None,
                 flush_timeout=1.0, perf_cpu_seconds=None, git_commit_value=None):
        self.pid = int(pid)
        self.binary = binary
        self.build_id = elf.build_id if elf is not None else None
        self.has_line_tables = bool(elf.has_debug_line) if elf is not None else True
        self.out = Path(out)
        self.proc = proc
        self.keep_seconds = int(keep_seconds)
        self.max_minutes = float(max_minutes)
        self.max_seconds = self.max_minutes * 60.0
        self.rate = int(rate)
        self.debug_address = debug_address
        self.status_provider = status_provider
        self.clock = clock or time.monotonic
        self.snapshot_fn = snapshot_fn or snapshot_target
        self.now_wall = now_wall or (
            lambda: datetime.datetime.now().isoformat(timespec="seconds"))
        self.started_mono = float(started_mono if started_mono is not None else self.clock())
        self.started_iso = started_iso or self.now_wall()
        self.rotation_interval = int(
            rotation_interval if rotation_interval is not None else
            rolling_rotation(self.keep_seconds)[0])
        self.max_files = int(
            max_files if max_files is not None else
            rolling_rotation(self.keep_seconds)[1])
        self.max_bytes = int(max_bytes)
        self.poll_interval = float(poll_interval)
        self.log_file = log_file
        self.log_path = Path(log_path) if log_path else None
        self.flush_timeout = float(flush_timeout)
        self.perf_cpu_seconds = perf_cpu_seconds
        self.git_commit_value = git_commit_value
        self.running = True
        self.last_reason = None
        self.last_error = None
        self._lock = threading.RLock()
        self._stop_event = threading.Event()
        self._thread = None
        self._last_rotation = self.started_mono
        initial_snapshot = self.snapshot_fn(self.pid)
        initial_status = status_snapshot(
            debug_address=self.debug_address, status_provider=self.status_provider)
        self.history = [self._entry_from(initial_snapshot, initial_status)]
        if background:
            self._thread = threading.Thread(target=self._monitor, daemon=True)
            self._thread.start()

    def _entry_from(self, snapshot, status):
        timestamp = snapshot.get("monotonic") if isinstance(snapshot, dict) else None
        if not isinstance(timestamp, (int, float)) or isinstance(timestamp, bool):
            timestamp = self.clock()
        return {"time": float(timestamp), "snapshot": snapshot or {}, "status": status}

    def _capture_entry(self):
        snapshot = self.snapshot_fn(self.pid)
        status = status_snapshot(
            debug_address=self.debug_address, status_provider=self.status_provider)
        return self._entry_from(snapshot, status)

    def _prune_history(self, now):
        cutoff = now - self.keep_seconds - self.rotation_interval - 5.0
        if len(self.history) <= 1:
            return
        kept = [entry for entry in self.history if entry["time"] >= cutoff]
        if not kept:
            kept = [self.history[-1]]
        self.history = kept[-256:]

    def _perf_files(self):
        return perf_data_files(self.out)

    def _enforce_file_limit(self):
        files = [path for path in self._perf_files()
                 if path.name.startswith("perf.data.")]
        if len(files) <= self.max_files:
            return
        for path in files[:len(files) - self.max_files]:
            try:
                path.unlink()
            except OSError:
                pass

    def disk_bytes(self):
        return directory_bytes(self.out)

    def _perf_cpu(self):
        if self.perf_cpu_seconds is not None:
            return self.perf_cpu_seconds
        if self.proc is None:
            return None
        pid = getattr(self.proc, "pid", None)
        if isinstance(pid, int):
            return read_perf_cpu(pid)
        return None

    def _signal_rotate(self):
        if self.proc is not None and self.proc.poll() is None:
            try:
                self.proc.send_signal(signal.SIGUSR2)
            except OSError:
                pass

    def _flush_rotation(self):
        if self.proc is None or self.proc.poll() is not None:
            return False
        before = {path.name for path in self._perf_files()}
        self._signal_rotate()
        deadline = time.monotonic() + self.flush_timeout
        last_size = None
        while time.monotonic() < deadline:
            fresh = [path for path in self._perf_files() if path.name not in before]
            if self.proc.poll() is not None:
                return bool(fresh)
            if fresh:
                try:
                    size = sum(path.stat().st_size for path in fresh)
                except OSError:
                    size = None
                if size is not None and size > 0 and size == last_size:
                    return True
                last_size = size
            time.sleep(0.02)
        return False

    def _stop_process(self):
        if self.proc is None:
            return
        if self.proc.poll() is None:
            try:
                self.proc.send_signal(signal.SIGINT)
            except OSError:
                pass
            deadline = time.monotonic() + 3.0
            while self.proc.poll() is None and time.monotonic() < deadline:
                time.sleep(0.01)
            if self.proc.poll() is None:
                try:
                    self.proc.kill()
                except OSError:
                    pass
        try:
            self.proc.wait(timeout=2)
        except (OSError, subprocess.SubprocessError):
            pass

    def _close_log(self):
        if self.log_file is not None:
            try:
                self.log_file.close()
            except OSError:
                pass
            self.log_file = None

    def _finish(self, reason, cleanup=True):
        with self._lock:
            if not self.running:
                if reason and self.last_reason is None:
                    self.last_reason = reason
                return
            self.running = False
            self.last_reason = reason
            self._stop_event.set()
            self._stop_process()
            self._close_log()
            if cleanup:
                shutil.rmtree(self.out, ignore_errors=True)

    def poll(self):
        with self._lock:
            if not self.running:
                return False
            if not pid_exists(self.pid):
                self._finish("game exited", cleanup=True)
                return False
            if self.proc is not None and self.proc.poll() is not None:
                self._finish("perf exited", cleanup=True)
                return False
            now = self.clock()
            if now - self.started_mono >= self.max_seconds:
                self._finish("maximum time reached", cleanup=True)
                return False
            if now - self._last_rotation >= self.rotation_interval:
                self._signal_rotate()
                self._last_rotation = now
            entry = self._capture_entry()
            self.history.append(entry)
            self._prune_history(entry["time"])
            self._enforce_file_limit()
            if self.disk_bytes() > self.max_bytes:
                self._finish("disk limit reached", cleanup=True)
                return False
            return True

    def _monitor(self):
        while not self._stop_event.is_set():
            try:
                if not self.poll():
                    return
            except Exception as error:
                with self._lock:
                    self.last_error = str(error)
                    self._finish("monitor error", cleanup=True)
                return
            if self._stop_event.wait(self.poll_interval):
                return

    def _join(self):
        thread = self._thread
        if thread is not None and thread is not threading.current_thread():
            thread.join(timeout=max(1.0, self.poll_interval * 4))

    def close(self):
        self._finish("adapter exited", cleanup=True)
        self._join()

    def state(self):
        with self._lock:
            if not self.running:
                result = {
                    "running": False,
                    "since": None,
                    "disk_bytes": 0,
                    "disk_mb": 0.0,
                }
                if self.last_reason:
                    result["last_reason"] = self.last_reason
                if self.last_error:
                    result["last_error"] = self.last_error
                return result
            now = self.clock()
            disk = self.disk_bytes()
            return {
                "running": True,
                "since": self.started_iso,
                "since_seconds": round(max(0.0, now - self.started_mono), 3),
                "disk_bytes": disk,
                "disk_mb": round(disk / 1048576.0, 3),
                "game_pid": self.pid,
                "keep_seconds": self.keep_seconds,
                "max_minutes": self.max_minutes,
                "directory": str(self.out.resolve()),
                "perf_files": len(self._perf_files()),
            }

    def stop(self):
        with self._lock:
            was_running = self.running
            if was_running:
                self._finish("stopped", cleanup=True)
        if was_running:
            self._join()
        result = self.state()
        result["stopped"] = was_running
        return result

    def grab(self, thread=None, module=None):
        with self._lock:
            if not self.running:
                raise FlameError(
                    "no rolling recording is running; call flame_graph action start first")
            flushed = self._flush_rotation()
            end_entry = self._capture_entry()
            end_time = end_entry["time"]
            target_start = end_time - self.keep_seconds
            start_entry = None
            for entry in reversed(self.history):
                if entry["time"] <= target_start + 1e-9:
                    start_entry = entry
                    break
            if start_entry is None:
                start_entry = self.history[0]
            self.history.append(end_entry)
            self._prune_history(end_time)
            self._enforce_file_limit()
            files = self._perf_files()
            if not files:
                raise FlameError(
                    "rolling recording has no perf data yet; wait and call grab again")
            start_snapshot = start_entry["snapshot"] or {}
            end_snapshot = end_entry["snapshot"] or {}
            start_mono = start_snapshot.get("monotonic")
            end_mono = end_snapshot.get("monotonic")
            if not isinstance(start_mono, (int, float)):
                start_mono = start_entry["time"]
            if not isinstance(end_mono, (int, float)):
                end_mono = end_entry["time"]
            window_seconds = max(0.0, float(end_mono) - float(start_mono))
            start_status = start_entry["status"] or {}
            end_status = end_entry["status"] or {}
            status_before = start_status.get("monotonic")
            status_after = end_status.get("monotonic")
            status_seconds = None
            if isinstance(status_before, (int, float)) \
                    and isinstance(status_after, (int, float)):
                status_seconds = max(0.0, float(status_after) - float(status_before))
            process = process_cpu_delta(
                start_snapshot, end_snapshot, window_seconds)
            threads = merge_thread_stats(
                start_snapshot, end_snapshot, window_seconds)
            debug_server = debug_server_summary(start_status, end_status)
            output_dir = default_output_dir(prefix="grab")
            output_dir.mkdir(parents=True, exist_ok=True)
            meta = {
                "version": 1,
                "recorded_at": self.now_wall(),
                "wall_seconds": window_seconds,
                "rate": self.rate,
                "pid": self.pid,
                "binary": self.binary,
                "build_id": self.build_id,
                "has_line_tables": self.has_line_tables,
                "any_build": False,
                "repo_root": str(ROOT),
                "git_commit": (self.git_commit_value
                               if self.git_commit_value is not None else git_commit()),
                "perf_cpu_seconds": self._perf_cpu(),
                "lost_samples": None,
                "max_size": self.max_bytes,
                "size_limit_hit": False,
                "interrupted": False,
                "timing": {
                    "snapshot_before_monotonic": start_mono,
                    "snapshot_after_monotonic": end_mono,
                    "snapshot_seconds": window_seconds,
                    "status_before_monotonic": status_before,
                    "status_after_monotonic": status_after,
                    "status_seconds": status_seconds,
                    "rolling_flushed": bool(flushed),
                },
                "process": process,
                "threads": threads,
                "debug_server": debug_server,
                "warnings": [],
            }
            (output_dir / "meta.json").write_text(
                json.dumps(meta, indent=2) + "\n", encoding="utf-8")
            analysis = report_recording(
                output_dir, perf_files=files,
                sample_window=(float(start_mono), float(end_mono)))
            return compact_report(analysis.summary, thread=thread, module=module)


def start_rolling_recording(keep_seconds=DEFAULT_KEEP_SECONDS,
                            max_minutes=DEFAULT_MAX_MINUTES, pid=None,
                            rate=DEFAULT_RATE, debug_address=None,
                            status_provider=None, out=None, popen=None,
                            clock=None, snapshot_fn=None, background=True,
                            poll_interval=ROLLING_POLL_SECONDS, max_bytes=ROLLING_MAX_BYTES,
                            now_wall=None, flush_timeout=1.0):
    ensure_linux()
    require_perf()
    try:
        keep = int(keep_seconds)
    except (TypeError, ValueError) as error:
        raise FlameError("keep_seconds must be between 1 and 120") from error
    if keep < 1 or keep > MAX_KEEP_SECONDS:
        raise FlameError("keep_seconds must be between 1 and 120")
    try:
        max_minutes_value = float(max_minutes)
    except (TypeError, ValueError) as error:
        raise FlameError("max_minutes must be positive") from error
    if max_minutes_value <= 0:
        raise FlameError("max_minutes must be positive")
    try:
        rate_value = int(rate)
    except (TypeError, ValueError) as error:
        raise FlameError("rate must be positive") from error
    if rate_value <= 0:
        raise FlameError("rate must be positive")
    if debug_address:
        pid, binary = resolve_target(pid, debug_address=debug_address)
    else:
        pid, binary = resolve_target(pid)
    elf = parse_elf(binary)
    if not elf.has_debug_line:
        raise FlameError(
            f"{binary} has no line tables (.debug_line), so it is not the "
            "frame-pointer profiling build.\n\n" + build_instructions()
            + "\n\n(flame.py build-help prints these commands.)")
    out_path = Path(out).expanduser() if out else default_output_dir(prefix="rolling")
    created = not out_path.exists()
    out_path.mkdir(parents=True, exist_ok=True)
    interval, max_files = rolling_rotation(keep)
    log_path = out_path / "perf.log"
    try:
        log_file = open(log_path, "w", encoding="utf-8", errors="replace")
    except OSError as error:
        if created:
            shutil.rmtree(out_path, ignore_errors=True)
        raise FlameError(f"cannot create {log_path}: {error}") from error
    command = [
        "perf", "record", "-p", str(pid), "-e", "cycles:u", "-F", str(rate_value),
        "--user-callchains", "-g", "-o", str(out_path / "perf.data"),
        "--switch-output=signal", f"--switch-max-files={max_files}",
    ]
    launcher = popen or subprocess.Popen
    try:
        proc = launcher(
            command, stdout=subprocess.DEVNULL, stderr=log_file, text=True)
    except OSError as error:
        log_file.close()
        if created:
            shutil.rmtree(out_path, ignore_errors=True)
        raise FlameError(f"cannot start perf: {error}") from error
    if proc.poll() is not None:
        log_file.flush()
        try:
            detail = log_path.read_text(encoding="utf-8", errors="replace").strip()
        except OSError:
            detail = ""
        log_file.close()
        if created:
            shutil.rmtree(out_path, ignore_errors=True)
        raise FlameError(f"perf record failed: {detail or 'perf exited immediately'}")
    return RollingRecorder(
        pid=pid, binary=binary, elf=elf, out=out_path, proc=proc,
        keep_seconds=keep, max_minutes=max_minutes_value, rate=rate_value,
        debug_address=debug_address, status_provider=status_provider, clock=clock,
        snapshot_fn=snapshot_fn, now_wall=now_wall, rotation_interval=interval,
        max_files=max_files, max_bytes=max_bytes, poll_interval=poll_interval,
        background=background, log_file=log_file, log_path=log_path,
        flush_timeout=flush_timeout)


def run_functions(args):
    try:
        analysis = analyze_directory(Path(args.directory))
    except FlameError as error:
        print(f"flame: {error}", file=sys.stderr)
        return 1
    summary = analysis.summary
    selected = select_functions(
        summary, module=args.module, thread=args.thread, sort=args.sort, limit=args.limit,
        show_plumbing=args.show_plumbing)
    functions = summary.get("functions") or {}
    if args.json:
        payload = {
            "directory": str(args.directory),
            "module": args.module,
            "thread": args.thread,
            "sort": args.sort,
            "limit": args.limit,
            "show_plumbing": bool(args.show_plumbing),
            "cap": functions.get("cap", FUNCTION_CAP),
            "observed_functions": functions.get("observed_functions", 0),
            "listed_functions": functions.get("listed_functions", 0),
            "omitted_functions": functions.get("omitted_functions", 0),
            "omitted_own_seconds": functions.get("omitted_own_seconds", 0.0),
            "functions": selected,
        }
        print(json.dumps(payload, indent=2))
        return 0
    lines = [f"functions: {args.directory}",
             f"metric: {summary['metric']} ({summary['base_metric']:.2f})"]
    filters = []
    if args.module:
        filters.append(f"module={args.module}")
    if args.thread:
        filters.append(f"thread={args.thread}")
    if filters:
        lines.append("filters: " + ", ".join(filters))
    if not selected:
        lines.append("no matching functions")
    else:
        note = (f"showing {len(selected)} function(s); cap {functions.get('cap', FUNCTION_CAP)}, "
                f"{functions.get('omitted_functions', 0)} omitted "
                f"({functions.get('omitted_own_seconds', 0.0):.3f} s own)")
        if args.sort == "total" and not args.show_plumbing:
            note += "; thread/std plumbing hidden (--show-plumbing to show)"
        lines.append(format_function_section(
            selected, summary["metric"], note, basis=args.sort))
    sys.stdout.write("\n".join(lines) + "\n")
    return 0


def valid_frames(summary):
    frames = summary.get("cpu", {}).get("frames")
    return isinstance(frames, int) and not isinstance(frames, bool) and frames > 0


def metric_for_summary(summary, use_frame_unit):
    cpu = summary.get("cpu") or {}
    if use_frame_unit:
        if valid_frames(summary):
            return cpu.get("ms_per_frame")
        return None
    value = cpu.get("cpu_ms_per_s")
    if value is not None:
        return value
    wall = cpu.get("wall_seconds") or 0.0
    total = cpu.get("total_ms")
    if total is not None and wall > 0:
        return total / wall
    return None


def poisson_share_sigma(samples, total_samples):
    if total_samples is None or total_samples <= 0:
        return None
    count = samples if isinstance(samples, int) and samples > 0 else 0
    return math.sqrt(count) / float(total_samples)


def module_share(summary, item, kind):
    if item is None:
        return 0.0
    if item.get(kind + "_seconds") is not None:
        total = summary.get("cpu", {}).get("total_seconds") or 0.0
        if total > 0:
            return item[kind + "_seconds"] / total
    return (item.get(kind + "_pct") or 0.0) / 100.0


def thread_share(summary, item):
    if item is None:
        return 0.0
    cpu_seconds = item.get("cpu_seconds")
    total = summary.get("cpu", {}).get("total_seconds") or 0.0
    if cpu_seconds is not None and total > 0:
        return cpu_seconds / total
    weight = item.get("weight") or 0.0
    total_weight = summary.get("samples", {}).get("weight") or 0.0
    if total_weight > 0:
        return weight / total_weight
    return 0.0


def block_share_values(summary, name, kind, thread=False):
    blocks = summary.get("blocks")
    if not blocks:
        return None
    totals = blocks.get("totals") or []
    if thread:
        values = (blocks.get("threads") or {}).get(name)
    else:
        entry = (blocks.get("modules") or {}).get(name)
        values = entry.get(kind) if isinstance(entry, dict) else None
    if values is None:
        values = [0.0] * len(totals)
    if len(values) != len(totals):
        values = list(values)
    selected = []
    for index, value in enumerate(values):
        if index < len(totals) and totals[index] > 0:
            selected.append(value)
    return selected


def function_block_values(summary, function_id_value):
    blocks = summary.get("blocks")
    if not blocks:
        return None
    totals = blocks.get("totals") or []
    values = (blocks.get("functions") or {}).get(function_id_value)
    if values is None:
        values = [0.0] * len(totals)
    selected = []
    for index, value in enumerate(values):
        if index < len(totals) and totals[index] > 0:
            selected.append(value)
    return selected


def sigma_share_from(summary, block_values, samples):
    total_samples = summary.get("samples", {}).get("total") or 0
    poisson = poisson_share_sigma(samples, total_samples) if total_samples > 0 else None
    block_sigma = block_stdev(block_values) if block_values and len(block_values) >= 2 else None
    candidates = [value for value in (poisson, block_sigma) if value is not None]
    if not candidates:
        return None
    return max(candidates)


def combined_noise(total_a, total_b, sigma_a, sigma_b):
    if sigma_a is None and sigma_b is None:
        return None
    return 3.0 * math.hypot(total_a * (sigma_a or 0.0), total_b * (sigma_b or 0.0))


def compare_summaries(summary_a, summary_b):
    frames_a = summary_a.get("cpu", {}).get("frames")
    frames_b = summary_b.get("cpu", {}).get("frames")
    both_frames = valid_frames(summary_a) and valid_frames(summary_b)
    if both_frames:
        unit = "ms per frame"
    else:
        unit = "CPU ms per second"
    total_a = metric_for_summary(summary_a, both_frames) or 0.0
    total_b = metric_for_summary(summary_b, both_frames) or 0.0
    warnings = []
    meta_a = summary_a.get("meta") or {}
    meta_b = summary_b.get("meta") or {}
    source_a = meta_sources(meta_a)
    source_b = meta_sources(meta_b)
    if source_a["binary"] != source_b["binary"]:
        warnings.append(f"binary differs: A {source_a['binary']} vs B {source_b['binary']}")
    if source_a["build_id"] != source_b["build_id"]:
        warnings.append(
            f"build id differs: A {source_a['build_id']} vs B {source_b['build_id']}")
    if source_a["git_commit"] != source_b["git_commit"]:
        warnings.append(
            f"git commit differs: A {source_a['git_commit']} vs B {source_b['git_commit']}")
    if source_a["has_line_tables"] != source_b["has_line_tables"]:
        warnings.append(
            "line-table build mode differs: A "
            f"{source_a['has_line_tables']} vs B {source_b['has_line_tables']}")
    if source_a["any_build"] or source_b["any_build"]:
        warnings.append(
            "at least one side used --any-build: "
            f"A {source_a['any_build']} vs B {source_b['any_build']}")
    if source_a["rate"] != source_b["rate"]:
        warnings.append(f"sample rate differs: A {source_a['rate']} vs B {source_b['rate']}")
    if source_a["graphics_path"] != source_b["graphics_path"]:
        warnings.append(
            f"graphics mode differs: A {source_a['graphics_path']} vs "
            f"B {source_b['graphics_path']}")
    if not both_frames:
        warnings.append(
            "frame counts are not available on both sides (A "
            f"{frames_a} vs B {frames_b}); comparing CPU ms per second instead of ms per frame")
    total_samples_a = summary_a.get("samples", {}).get("total") or 0
    total_samples_b = summary_b.get("samples", {}).get("total") or 0
    modules_a = {item["name"]: item for item in summary_a.get("modules") or []}
    modules_b = {item["name"]: item for item in summary_b.get("modules") or []}
    module_rows = []
    for name in sorted(set(modules_a) | set(modules_b)):
        item_a = modules_a.get(name)
        item_b = modules_b.get(name)
        share_a = module_share(summary_a, item_a, "charged")
        share_b = module_share(summary_b, item_b, "charged")
        self_share_a = module_share(summary_a, item_a, "self")
        self_share_b = module_share(summary_b, item_b, "self")
        a_charged = total_a * share_a
        b_charged = total_b * share_b
        a_self = total_a * self_share_a
        b_self = total_b * self_share_b
        charged_diff = b_charged - a_charged
        self_diff = b_self - a_self
        a_charged_samples = int(item_a.get("charged_samples", 0)) if item_a else 0
        b_charged_samples = int(item_b.get("charged_samples", 0)) if item_b else 0
        a_self_samples = int(item_a.get("self_samples", 0)) if item_a else 0
        b_self_samples = int(item_b.get("self_samples", 0)) if item_b else 0
        sigma_a = sigma_share_from(
            summary_a, block_share_values(summary_a, name, "charged"), a_charged_samples)
        sigma_b = sigma_share_from(
            summary_b, block_share_values(summary_b, name, "charged"), b_charged_samples)
        noise = combined_noise(total_a, total_b, sigma_a, sigma_b)
        within = None if noise is None else abs(charged_diff) <= noise + 1e-12
        sigma_self_a = sigma_share_from(
            summary_a, block_share_values(summary_a, name, "self"), a_self_samples)
        sigma_self_b = sigma_share_from(
            summary_b, block_share_values(summary_b, name, "self"), b_self_samples)
        self_noise = combined_noise(total_a, total_b, sigma_self_a, sigma_self_b)
        self_within = None if self_noise is None else abs(self_diff) <= self_noise + 1e-12
        module_rows.append({
            "name": name,
            "a_charged": a_charged,
            "b_charged": b_charged,
            "charged_diff": charged_diff,
            "charged_noise": noise,
            "charged_within_noise": within,
            "a_self": a_self,
            "b_self": b_self,
            "self_diff": self_diff,
            "self_noise": self_noise,
            "self_within_noise": self_within,
            "a_charged_samples": a_charged_samples,
            "b_charged_samples": b_charged_samples,
            "a_self_samples": a_self_samples,
            "b_self_samples": b_self_samples,
        })
    module_rows.sort(key=lambda item: (-abs(item["charged_diff"]), item["name"]))
    functions_a = {}
    for item in ((summary_a.get("functions") or {}).get("list") or []) + \
            ((summary_a.get("functions") or {}).get("waiting") or []):
        functions_a[item["id"]] = item
    functions_b = {}
    for item in ((summary_b.get("functions") or {}).get("list") or []) + \
            ((summary_b.get("functions") or {}).get("waiting") or []):
        functions_b[item["id"]] = item
    total_cpu_a = summary_a.get("cpu", {}).get("total_seconds") or 0.0
    total_cpu_b = summary_b.get("cpu", {}).get("total_seconds") or 0.0
    function_rows = []
    for fid in sorted(set(functions_a) | set(functions_b)):
        item_a = functions_a.get(fid)
        item_b = functions_b.get(fid)
        if item_a is not None and total_cpu_a > 0:
            share_a = item_a.get("own_seconds", 0.0) / total_cpu_a
        else:
            share_a = (item_a.get("own_pct", 0.0) / 100.0) if item_a else 0.0
        if item_b is not None and total_cpu_b > 0:
            share_b = item_b.get("own_seconds", 0.0) / total_cpu_b
        else:
            share_b = (item_b.get("own_pct", 0.0) / 100.0) if item_b else 0.0
        if max(share_a, share_b) * 100.0 < FUNCTION_COMPARE_MIN_PCT:
            continue
        a_own = total_a * share_a
        b_own = total_b * share_b
        own_diff = b_own - a_own
        a_samples = int(item_a.get("samples", 0)) if item_a else 0
        b_samples = int(item_b.get("samples", 0)) if item_b else 0
        sigma_a = sigma_share_from(
            summary_a, function_block_values(summary_a, fid), a_samples)
        sigma_b = sigma_share_from(
            summary_b, function_block_values(summary_b, fid), b_samples)
        noise = combined_noise(total_a, total_b, sigma_a, sigma_b)
        within = None if noise is None else abs(own_diff) <= noise + 1e-12
        info = item_a or item_b
        function_rows.append({
            "id": fid,
            "module": info.get("module"),
            "function": info.get("function"),
            "display": info.get("display"),
            "source": info.get("source"),
            "file": info.get("file"),
            "line": info.get("line"),
            "a_own": a_own,
            "b_own": b_own,
            "own_diff": own_diff,
            "own_noise": noise,
            "within_noise": within,
            "a_samples": a_samples,
            "b_samples": b_samples,
            "a_uncertain": bool(item_a.get("uncertain")) if item_a else True,
            "b_uncertain": bool(item_b.get("uncertain")) if item_b else True,
        })
    function_rows.sort(key=lambda item: (
        -abs(item["own_diff"]), item.get("display") or "", item.get("module") or ""))
    threads_a = {item["name"]: item for item in summary_a.get("threads") or []}
    threads_b = {item["name"]: item for item in summary_b.get("threads") or []}
    thread_rows = []
    for name in sorted(set(threads_a) | set(threads_b)):
        item_a = threads_a.get(name)
        item_b = threads_b.get(name)
        share_a = thread_share(summary_a, item_a)
        share_b = thread_share(summary_b, item_b)
        value_a = total_a * share_a
        value_b = total_b * share_b
        diff = value_b - value_a
        a_samples = int(item_a.get("samples", 0)) if item_a else 0
        b_samples = int(item_b.get("samples", 0)) if item_b else 0
        sigma_a = sigma_share_from(
            summary_a, block_share_values(summary_a, name, "", thread=True), a_samples)
        sigma_b = sigma_share_from(
            summary_b, block_share_values(summary_b, name, "", thread=True), b_samples)
        noise = combined_noise(total_a, total_b, sigma_a, sigma_b)
        no_samples = a_samples == 0 and b_samples == 0
        within = None if noise is None or no_samples else abs(diff) <= noise + 1e-12
        a_busy = item_a.get("busy_pct") if item_a else None
        b_busy = item_b.get("busy_pct") if item_b else None
        busy_diff = (b_busy - a_busy) if a_busy is not None and b_busy is not None else None
        thread_rows.append({
            "name": name,
            "a_busy_pct": a_busy,
            "b_busy_pct": b_busy,
            "busy_diff": busy_diff,
            "a_value": value_a,
            "b_value": value_b,
            "diff": diff,
            "noise": noise,
            "within_noise": within,
            "a_samples": a_samples,
            "b_samples": b_samples,
            "a_count": item_a.get("count") if item_a else 0,
            "b_count": item_b.get("count") if item_b else 0,
            "a_limiting": bool(item_a.get("limiting")) if item_a else False,
            "b_limiting": bool(item_b.get("limiting")) if item_b else False,
        })
    thread_rows.sort(key=lambda item: (-abs(item["diff"]), item["name"]))
    return {
        "a": summary_a.get("directory"),
        "b": summary_b.get("directory"),
        "unit": unit,
        "both_have_frames": both_frames,
        "caveat": "One pair of runs is weak evidence; scenes must match.",
        "multiple_testing_note": (
            "Many functions are tested at once; at 3 sigma about 0.27% of unchanged "
            "function rows can still appear as change by chance."),
        "warnings": warnings,
        "modules": module_rows,
        "functions": function_rows,
        "function_threshold_pct": FUNCTION_COMPARE_MIN_PCT,
        "threads": thread_rows,
    }


def compare_text(result):
    lines = []
    lines.append(f"compare A: {result['a']}")
    lines.append(f"compare B: {result['b']}")
    lines.append(f"unit: {result['unit']}")
    lines.append("note: one pair of runs is weak evidence; scenes must match.")
    if result["warnings"]:
        lines.append("warnings:")
        for warning in result["warnings"]:
            lines.append(f"  - {warning}")
    lines.append("")
    rows = []
    for item in result["modules"]:
        noise_text = "-" if item["charged_noise"] is None else f"±{item['charged_noise']:.2f}"
        flag = "within noise" if item["charged_within_noise"] else (
            "change" if item["charged_within_noise"] is False else "-")
        rows.append([
            item["name"], f"{item['a_charged']:.2f}", f"{item['b_charged']:.2f}",
            f"{item['charged_diff']:+.2f}", noise_text, flag,
            f"{item['a_self']:.2f}", f"{item['b_self']:.2f}", f"{item['self_diff']:+.2f}",
        ])
    headers = ["module", "A charged", "B charged", "diff", "3σ noise", "note",
               "A self", "B self", "self diff"]
    if rows:
        lines.append(table_text(rows, headers, right_align=headers[1:5] + headers[6:9]))
    else:
        lines.append("no module samples")
    lines.append("")
    function_rows = result.get("functions") or []
    threshold = result.get("function_threshold_pct", FUNCTION_COMPARE_MIN_PCT)
    lines.append(
        f"functions (own, {result['unit']}; rows above {threshold:g}% of CPU in either run)")
    if function_rows:
        function_table = []
        for item in function_rows:
            name = item.get("display") or item.get("function") or ""
            if item.get("a_uncertain") or item.get("b_uncertain"):
                name += " ?"
            noise_text = "-" if item.get("own_noise") is None else \
                f"±{item['own_noise']:.2f}"
            flag = "within noise" if item.get("within_noise") else (
                "change" if item.get("within_noise") is False else "-")
            function_table.append([
                name,
                item.get("module") or "",
                item.get("source") or "-",
                f"{item['a_own']:.2f}",
                f"{item['b_own']:.2f}",
                f"{item['own_diff']:+.2f}",
                noise_text,
                flag,
                f"{item['a_samples']}/{item['b_samples']}",
            ])
        fn_headers = ["function", "module", "source", "A own", "B own", "diff",
                      "3σ noise", "note", "samples"]
        lines.append(table_text(function_table, fn_headers,
                                right_align=fn_headers[3:7] + fn_headers[8:]))
    else:
        lines.append("no functions above threshold")
    if result.get("multiple_testing_note"):
        lines.append(result["multiple_testing_note"])
    lines.append("")
    thread_rows = []
    for item in result["threads"]:
        noise_text = "-" if item["noise"] is None else f"±{item['noise']:.2f}"
        flag = "within noise" if item["within_noise"] else (
            "change" if item["within_noise"] is False else "-")
        a_busy = "-" if item["a_busy_pct"] is None else f"{item['a_busy_pct']:.1f}%"
        b_busy = "-" if item["b_busy_pct"] is None else f"{item['b_busy_pct']:.1f}%"
        thread_rows.append([
            item["name"], a_busy, b_busy, f"{item['a_value']:.2f}", f"{item['b_value']:.2f}",
            f"{item['diff']:+.2f}", noise_text, flag,
        ])
    headers = ["thread", "A busy", "B busy", "A value", "B value", "diff", "3σ noise", "note"]
    lines.append(f"threads (value in {result['unit']})")
    if thread_rows:
        lines.append(table_text(thread_rows, headers, right_align=headers[1:7]))
    else:
        lines.append("no thread samples")
    lines.append("")
    lines.append(
        "'within noise' means |diff| <= 3 sigma combined from block-to-block spread (10 equal "
        "time blocks) and Poisson sample counts; otherwise 'change'.")
    return "\n".join(lines) + "\n"


def run_compare(args):
    try:
        analysis_a = analyze_directory(Path(args.a))
        analysis_b = analyze_directory(Path(args.b))
    except FlameError as error:
        print(f"flame: {error}", file=sys.stderr)
        return 1
    result = compare_summaries(analysis_a.summary, analysis_b.summary)
    result["a"] = str(args.a)
    result["b"] = str(args.b)
    if args.json:
        print(json.dumps(result, indent=2))
    else:
        sys.stdout.write(compare_text(result))
    return 0


def build_parser():
    parser = argparse.ArgumentParser(prog="flame.py", description=__doc__.splitlines()[0])
    sub = parser.add_subparsers(dest="command", required=True)
    record = sub.add_parser("record", help="attach perf to a running emulator and save a recording")
    record.add_argument("--pid", type=int, default=None)
    record.add_argument("--seconds", type=float, default=DEFAULT_SECONDS)
    record.add_argument("--rate", type=int, default=DEFAULT_RATE)
    record.add_argument("--out", default=None)
    record.add_argument("--any-build", action="store_true")
    record.add_argument("--max-size", default=DEFAULT_MAX_SIZE)
    report = sub.add_parser("report", help="print the module table and write flame.html/summary.json")
    report.add_argument("directory")
    report.add_argument("--json", action="store_true")
    report.add_argument("--all", action="store_true")
    functions = sub.add_parser("functions", help="list functions by own or total CPU time")
    functions.add_argument("directory")
    functions.add_argument("--module", default=None)
    functions.add_argument("--thread", default=None)
    functions.add_argument("--sort", choices=("own", "total"), default="own")
    functions.add_argument("--limit", type=int, default=20)
    functions.add_argument("--show-plumbing", action="store_true")
    functions.add_argument("--json", action="store_true")
    compare = sub.add_parser("compare", help="compare two recordings by module and thread")
    compare.add_argument("a")
    compare.add_argument("b")
    compare.add_argument("--json", action="store_true")
    sub.add_parser("build-help", help="print the profiling build commands")
    return parser


def main(argv=None):
    args = build_parser().parse_args(argv)
    try:
        if args.command == "record":
            return run_record(args)
        if args.command == "report":
            return run_report(args)
        if args.command == "functions":
            return run_functions(args)
        if args.command == "compare":
            return run_compare(args)
        if args.command == "build-help":
            return command_build_help(args)
    except FlameError as error:
        print(f"flame: {error}", file=sys.stderr)
        return 1
    return 1


if __name__ == "__main__":
    sys.exit(main())
