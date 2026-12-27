#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

import base64
import datetime as dt
import hashlib
import hmac
import html
import http.cookies
import http.server
import json
import logging
import os
import re
import secrets
import shutil
import signal
import sqlite3
import sys
import threading
import time
import urllib.error
import urllib.parse
import urllib.request
from collections import deque
from pathlib import Path

SCHEMA_VERSION = 1
POLICY_VERSION = 3
MAX_FRAMES = 64
MAX_SETTINGS = 128
REPORT_ID_ALPHABET = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789"

SETTING_NAMES = frozenset({
    "use_multi_core", "memory_layout_mode", "use_speed_limit", "speed_limit", "fast_cpu_time",
    "fast_gpu_time", "use_docked_mode", "graphics_path", "cpu_backend", "cpu_accuracy",
    "cpuopt_page_tables", "cpuopt_block_linking", "cpuopt_return_stack_buffer",
    "cpuopt_fast_dispatcher", "cpuopt_context_elimination", "cpuopt_const_prop", "cpuopt_misc_ir",
    "cpuopt_reduce_misalign_checks", "cpuopt_fastmem", "cpuopt_fastmem_exclusives",
    "cpuopt_recompile_exclusives", "cpuopt_ignore_memory_aborts", "cpuopt_unsafe_unfuse_fma",
    "cpuopt_unsafe_reduce_fp_error", "cpuopt_unsafe_ignore_standard_fpcr",
    "cpuopt_unsafe_inaccurate_nan", "cpuopt_unsafe_fastmem_check",
    "cpuopt_unsafe_ignore_global_monitor", "renderer_backend", "resolution_setup",
    "use_vsync", "scaling_filter", "upscaler", "anti_aliasing", "aspect_ratio",
    "fullscreen_mode", "vsync_mode", "frame_pacing_mode", "graphics_pipeline_library",
    "use_asynchronous_gpu_emulation", "gpu_accuracy", "dma_accuracy", "gpu_fence_behavior",
    "nvdec_emulation", "max_anisotropy", "accelerate_astc", "astc_recompression",
    "sync_memory_operations", "use_disk_shader_cache", "use_vulkan_driver_pipeline_cache",
    "async_presentation", "use_asynchronous_shaders", "vram_usage_mode", "vram_reserve_mib",
    "frame_gen", "mesh_shader_mode", "enable_compute_pipelines", "use_reactive_flushing",
    "barrier_feedback_loops", "enable_buffer_history", "cold_hint_mode",
    "vertex_input_dynamic_state", "sample_shading_fraction", "emulate_bgr565", "fix_bloom_effects",
    "force_max_clock", "use_video_framerate", "mkw_30fps", "mkw_60fps", "mkw_dynamic_fps",
    "hyrule_dynamic_fps", "hyrule_30fps", "nvidia_dlss", "nvidia_dlss_quality",
    "frame_gen_type", "frame_gen_multiplier", "frame_gen_target_rate", "frame_gen_queue_target",
    "disable_shader_loop_safety_checks", "disable_buffer_reorder", "disable_macro_jit",
    "disable_macro_hle", "debug", "shader_feedback", "nsight_aftermath", "reporting_services",
    "extended_logging", "use_debug_asserts", "enable_fs_access_log", "dump_guest_shaders",
    "dump_macros", "use_dev_keys",
})

THREAD_NAMES = frozenset({
    "main", "AudioManager", "AudioRenderSystemManager", "BugReportUpload", "CPUCore_0",
    "CPUCore_1", "CPUCore_2", "CPUCore_3", "CPUCore_4", "CPUCore_5", "CPUCore_6", "CPUCore_7",
    "CPUCore_8", "CPUCore_9", "CPUCore_10", "CPUCore_11", "CPUCore_12", "CPUCore_13",
    "CPUCore_14", "CPUCore_15", "CPUThread", "DSP_AudioRenderer_Main", "DSP_OpusDecoder_Init",
    "DSP_OpusDecoder_Main", "DebugServer", "DualSenseBTHaptics", "EmuControlThread", "FreezeWatch",
    "GPU", "GPUBack", "GPUFencingThread", "GPURender", "GPUSnapshot", "HostTiming",
    "JoyconInput", "JoyconScanThread", "LogFlush", "NullSinkStream", "NvnLossReport",
    "PlayTimeReport", "ShaderCacheWriter", "ShaderJobsCpu", "ShaderJobsDriver", "ShaderWarmBuild",
    "TextureDecoder", "TimeWorker", "VSyncThread", "VkFragmentBuilder", "VkPipelineSerialization",
    "VulkanPresent", "VulkanPresentWait", "VulkanPresentWatch", "VulkanWorker", "ZeroTrim",
    "nx2:vdec", "Qt", "other", "",
})

MODULE_NAMES = frozenset({
    "eglantine", "guest", "other", "libc", "libstdc++", "libgcc_s", "libpthread", "libm",
    "ld-linux", "libvulkan", "nvidia", "amd", "intel", "mesa", "qt", "display", "audio",
    "openssl", "llvm", "system", "vulkan",
})

SETTING_KEYS = frozenset({
    "schema", "kind", "day", "build", "platform", "game", "state", "hardware", "failure",
    "settings", "consent",
})

TAG_RE = re.compile(r"^(v\d+\.\d+\.\d+(-rc\d+)?|daily-\d{8}|dev)$")
COMMIT_RE = re.compile(r"^[0-9a-f]{40}$")
COMMIT_OR_EMPTY_RE = re.compile(r"^(|[0-9a-f]{40})$")
PROGRAM_RE = re.compile(r"^[0-9A-F]{16}$")
VERSION_RE = re.compile(r"^(|\d{1,5}(\.\d{1,5}){0,3})$")
SAFE_TEXT_RE = re.compile(r"^[A-Za-z0-9 ._+()/,\-]{1,100}$")
SOURCE_RE = re.compile(r"^[a-z0-9_]{1,60}\.(cpp|h|hpp|inc)$")
OFFSET_RE = re.compile(r"^0x[0-9a-fA-F]{1,16}$")
HEX_CODE_RE = re.compile(r"^0x[0-9a-fA-F]{1,16}$")
REPORT_ID_RE = re.compile(r"^ER-[A-Z0-9]{4}-[A-Z0-9]{4}$")
MEMORY_SIZES = frozenset({2, 4, 8, 12, 16, 24, 32, 48, 64, 96, 128, 192, 256, 512})

FAILURE_CODES = {
    "device_lost": frozenset({"device_lost"}),
    "out_of_memory": frozenset({"out_of_memory", "terminate"}),
    "freeze": frozenset({"no_frames", "no_first_frame"}),
    "launch_failed": frozenset({"video_core", "memory", "system_files", "shared_font", "unknown"}),
}
CRASH_CODES = frozenset({
    "SIGSEGV", "SIGBUS", "SIGILL", "SIGFPE", "SIGTRAP", "SIGABRT", "SIGNAL", "terminate",
    "minidump",
})


class ConfigError(ValueError):
    pass


def normalize_admin_path(value):
    value = (value or "").strip()
    if not value or value == "/":
        return ""
    if not value.startswith("/"):
        value = "/" + value
    return value.rstrip("/")


def load_dotenv(path):
    if not path.exists():
        return {}
    values = {}
    for raw in path.read_text(encoding="utf-8").splitlines():
        line = raw.strip()
        if not line or line.startswith("#") or "=" not in line:
            continue
        name, value = line.split("=", 1)
        values[name.strip()] = value.strip()
    return values


def env_value(name, default=None, environ=None):
    environ = os.environ if environ is None else environ
    if name in environ:
        return environ[name]
    return default


def env_int(environ, name, default, minimum=0, maximum=1_000_000_000):
    raw = env_value(name, None, environ)
    if raw is None or raw == "":
        return default
    try:
        value = int(raw)
    except ValueError as error:
        raise ConfigError(f"{name} must be an integer") from error
    if value < minimum or value > maximum:
        raise ConfigError(f"{name} must be between {minimum} and {maximum}")
    return value


class Config:
    def __init__(self, environ=None):
        environ = os.environ if environ is None else environ
        dotenv = load_dotenv(Path(env_value("CRASH_REPORTS_ENV_FILE", ".env.server", environ)))
        merged = dict(dotenv)
        merged.update({k: v for k, v in environ.items() if k.startswith("CRASH_REPORTS_")})
        self.data_dir = Path(env_value("CRASH_REPORTS_DATA_DIR", "./data", merged))
        self.max_bytes = env_int(merged, "CRASH_REPORTS_MAX_BYTES", 16_777_216, 1024, 67_108_864)
        self.max_log_bytes = min(
            self.max_bytes,
            env_int(merged, "CRASH_REPORTS_MAX_LOG_BYTES", 524_288, 0, 4_194_304),
        )
        self.max_attachment_bytes = min(
            self.max_bytes,
            env_int(merged, "CRASH_REPORTS_MAX_ATTACHMENT_BYTES", 2_097_152, 1024, 16_777_216),
        )
        self.retention_days = env_int(merged, "CRASH_REPORTS_RETENTION_DAYS", 90, 1, 3650)
        self.daily_limit = env_int(merged, "CRASH_REPORTS_AUTOMATIC_PER_DAY", 2000, 0, 10_000_000)
        self.hourly_per_ip = env_int(merged, "CRASH_REPORTS_HOURLY_PER_IP", 30, 0, 10_000)
        self.min_free_bytes = env_int(merged, "CRASH_REPORTS_MIN_FREE_MIB", 1024, 0, 1_000_000) * 1024 * 1024
        self.paused = env_value("CRASH_REPORTS_PAUSED", "0", merged) in {"1", "true", "yes"}
        self.message = env_value("CRASH_REPORTS_MESSAGE", "", merged)
        self.trust_proxy = env_value("CRASH_REPORTS_TRUST_PROXY", "0", merged) in {"1", "true", "yes"}
        self.public_url = env_value("CRASH_REPORTS_PUBLIC_URL", "https://reports.eglantine-emu.org", merged).rstrip("/")
        self.contact_url = env_value(
            "CRASH_REPORTS_CONTACT",
            "https://github.com/Eglantine-Community/Eglantine/issues",
            merged,
        )
        self.admin_token = env_value("CRASH_REPORTS_ADMIN_TOKEN", "", merged)
        self.upload_host = env_value("CRASH_REPORTS_HOST", "127.0.0.1", merged)
        self.upload_port = env_int(merged, "CRASH_REPORTS_PORT", 8770, 0, 65535)
        self.admin_host = env_value("CRASH_REPORTS_ADMIN_HOST", "127.0.0.1", merged)
        self.admin_port = env_int(merged, "CRASH_REPORTS_ADMIN_PORT", 8780, 0, 65535)
        self.admin_path = normalize_admin_path(env_value("CRASH_REPORTS_ADMIN_PATH", "", merged))
        self.github_client_id = env_value("CRASH_REPORTS_GITHUB_CLIENT_ID", "", merged)
        self.github_client_secret = env_value("CRASH_REPORTS_GITHUB_CLIENT_SECRET", "", merged)
        self.github_orgs = [
            org.strip()
            for org in env_value(
                "CRASH_REPORTS_GITHUB_ORGS", "Eglantine-Community", merged
            ).split(",")
            if org.strip()
        ]
        self.github_api = env_value(
            "CRASH_REPORTS_GITHUB_API", "https://api.github.com", merged
        ).rstrip("/")
        self.github_oauth = env_value(
            "CRASH_REPORTS_GITHUB_OAUTH",
            "https://github.com/login/oauth/access_token",
            merged,
        )
        self.github_authorize = env_value(
            "CRASH_REPORTS_GITHUB_AUTHORIZE",
            "https://github.com/login/oauth/authorize",
            merged,
        )
        self.session_secret = (
            env_value("CRASH_REPORTS_SESSION_SECRET", "", merged)
            or self.admin_token
            or secrets.token_urlsafe(32)
        )
        self.github_enabled = bool(
            self.github_client_id and self.github_client_secret and self.github_orgs
        )
        self.local_login = env_value("CRASH_REPORTS_LOCAL_LOGIN", "0", merged) in {"1", "true", "yes"}
        self.privacy_file = Path(env_value(
            "CRASH_REPORTS_PRIVACY_FILE",
            str(Path(__file__).resolve().parent / "privacy.html"),
            merged,
        ))


class ValidationError(ValueError):
    pass


def require_keys(value, keys, name):
    if not isinstance(value, dict):
        raise ValidationError(f"{name} must be an object")
    if set(value.keys()) != set(keys):
        raise ValidationError(f"{name} has unexpected fields")


def require_string(value, name, pattern=None, maximum=100):
    if not isinstance(value, str) or len(value) > maximum:
        raise ValidationError(f"{name} must be a string")
    if pattern is not None and not pattern.fullmatch(value):
        raise ValidationError(f"{name} has an invalid value")
    return value


def validate_report(report, max_log_bytes=524_288, max_attachment_bytes=2_097_152):
    if not isinstance(report, dict):
        raise ValidationError("report must be an object")
    required = set(SETTING_KEYS)
    allowed = required | {"log", "description", "attachments"}
    if required - set(report.keys()):
        raise ValidationError("report is missing fields")
    if set(report.keys()) - allowed:
        raise ValidationError("report has unexpected fields")
    if "log" in report:
        log = report["log"]
        if not isinstance(log, str) or "\x00" in log:
            raise ValidationError("log must be text")
        if len(log.encode("utf-8")) > max_log_bytes:
            raise ValidationError("log is too large")
    if report["schema"] != SCHEMA_VERSION or isinstance(report["schema"], bool):
        raise ValidationError("unsupported schema")
    kind = report["kind"]
    if kind not in ("crash", "device_lost", "out_of_memory", "freeze", "launch_failed", "manual"):
        raise ValidationError("invalid kind")
    day = require_string(report["day"], "day", re.compile(r"^\d{4}-\d{2}-\d{2}$"), 10)
    try:
        parsed_day = dt.date.fromisoformat(day)
    except ValueError as error:
        raise ValidationError("invalid day") from error
    if parsed_day.year < 2020 or parsed_day.year > 2100:
        raise ValidationError("day out of range")

    consent = report["consent"]
    require_keys(consent, ("granted", "version"), "consent")
    if consent["granted"] is not True or consent["version"] != POLICY_VERSION:
        raise ValidationError("consent missing or out of date")

    build = report["build"]
    require_keys(build, ("tag", "commit", "channel"), "build")
    require_string(build["tag"], "build.tag", TAG_RE, 32)
    require_string(build["commit"], "build.commit", COMMIT_OR_EMPTY_RE, 40)
    if build["channel"] not in ("stable", "rc", "daily", "dev"):
        raise ValidationError("build.channel is invalid")

    platform = report["platform"]
    require_keys(platform, ("os", "os_version", "arch"), "platform")
    if platform["os"] not in ("linux", "windows", "macos", "android"):
        raise ValidationError("platform.os is invalid")
    require_string(platform["os_version"], "platform.os_version", SAFE_TEXT_RE, 64)
    if platform["arch"] not in ("x86_64", "arm64", "other"):
        raise ValidationError("platform.arch is invalid")

    game = report["game"]
    if game is None:
        pass
    else:
        require_keys(game, ("program_id", "version"), "game")
        require_string(game["program_id"], "game.program_id", PROGRAM_RE, 16)
        require_string(game["version"], "game.version", VERSION_RE, 32)

    if report["state"] not in ("menu", "loading", "running"):
        raise ValidationError("state is invalid")

    hardware = report["hardware"]
    require_keys(hardware, ("cpu", "memory_gib", "gpu", "gpu_driver", "gpu_api"), "hardware")
    require_string(hardware["cpu"], "hardware.cpu", SAFE_TEXT_RE, 100)
    if hardware["cpu"] != "other" and not SAFE_TEXT_RE.fullmatch(hardware["cpu"]):
        raise ValidationError("hardware.cpu is invalid")
    if type(hardware["memory_gib"]) is not int or hardware["memory_gib"] not in MEMORY_SIZES:
        raise ValidationError("hardware.memory_gib is invalid")
    if hardware["gpu"]:
        require_string(hardware["gpu"], "hardware.gpu", SAFE_TEXT_RE, 100)
    if hardware["gpu_driver"]:
        require_string(hardware["gpu_driver"], "hardware.gpu_driver", VERSION_RE, 32)
    if hardware["gpu_api"] not in ("", "Vulkan", "OpenGL", "Null"):
        raise ValidationError("hardware.gpu_api is invalid")

    failure = report["failure"]
    allowed_failure = {"code", "where", "thread", "frames"}
    if kind == "freeze":
        allowed_failure.update({"elapsed_s", "still_s"})
    require_keys(failure, allowed_failure, "failure")
    code = require_string(failure["code"], "failure.code", None, 32)
    if kind == "crash":
        if code not in CRASH_CODES and not HEX_CODE_RE.fullmatch(code):
            raise ValidationError("failure.code is invalid")
    elif kind == "manual":
        if code != "":
            raise ValidationError("failure.code is invalid")
    elif code not in FAILURE_CODES[kind]:
        raise ValidationError("failure.code is invalid")
    require_string(failure["where"], "failure.where", None, 64)
    if failure["where"] and not SOURCE_RE.fullmatch(failure["where"]):
        raise ValidationError("failure.where is invalid")
    require_string(failure["thread"], "failure.thread", None, 32)
    if failure["thread"] not in THREAD_NAMES:
        raise ValidationError("failure.thread is invalid")
    frames = failure["frames"]
    if not isinstance(frames, list) or len(frames) > MAX_FRAMES:
        raise ValidationError("failure.frames is invalid")
    cleaned_frames = []
    for frame in frames:
        require_keys(frame, ("module", "offset"), "frame")
        require_string(frame["module"], "frame.module", None, 32)
        if frame["module"] not in MODULE_NAMES:
            raise ValidationError("frame.module is invalid")
        offset = require_string(frame["offset"], "frame.offset", OFFSET_RE, 18)
        cleaned_frames.append({"module": frame["module"], "offset": offset})
    failure["frames"] = cleaned_frames
    if kind == "freeze":
        for field in ("elapsed_s", "still_s"):
            value = failure.get(field)
            if type(value) is not int or value < 0 or value > 86400:
                raise ValidationError(f"failure.{field} is invalid")
        if failure["elapsed_s"] < failure["still_s"]:
            raise ValidationError("failure elapsed_s must not be below still_s")
    if kind == "crash" and not frames:
        raise ValidationError("crash report has no frames")
    if kind == "manual" and frames:
        raise ValidationError("manual report has frames")

    description = report.get("description")
    attachments = report.get("attachments")
    if kind != "manual":
        if description is not None or attachments is not None:
            raise ValidationError("only manual reports may have a description or attachments")
    else:
        if description is not None:
            require_string(description, "description", None, 4000)
            if "\x00" in description:
                raise ValidationError("description must be text")
        if attachments is not None:
            if not isinstance(attachments, list) or len(attachments) > 64:
                raise ValidationError("attachments is invalid")
            total_bytes = 0
            for attachment in attachments:
                require_keys(attachment, ("name", "kind", "mime", "data_base64"), "attachment")
                require_string(attachment["name"], "attachment.name",
                               re.compile(r"^[A-Za-z0-9._-]{1,100}$"), 100)
                if attachment["kind"] not in ("screenshot", "color_attachment", "present"):
                    raise ValidationError("attachment.kind is invalid")
                if attachment["mime"] not in ("image/png", "image/jpeg"):
                    raise ValidationError("attachment.mime is invalid")
                data = require_string(attachment["data_base64"], "attachment.data_base64", None,
                                      ((max_attachment_bytes + 2) // 3) * 4 + 4)
                if len(data) > ((max_attachment_bytes + 2) // 3) * 4 + 4:
                    raise ValidationError("attachment is too large")
                try:
                    raw = base64.b64decode(data, validate=True)
                except Exception as error:
                    raise ValidationError("attachment data is not base64") from error
                if not raw or len(raw) > max_attachment_bytes:
                    raise ValidationError("attachment is too large")
                total_bytes += len(raw)
            if total_bytes > 8 * 1024 * 1024:
                raise ValidationError("attachments are too large")

    settings = report["settings"]
    if not isinstance(settings, dict) or len(settings) > MAX_SETTINGS:
        raise ValidationError("settings is invalid")
    for key, value in settings.items():
        if key not in SETTING_NAMES:
            raise ValidationError("setting is not allowed")
        if not isinstance(value, (bool, int)) or isinstance(value, float):
            raise ValidationError("setting value must be boolean or integer")
        if type(value) is int and (value < -2_147_483_648 or value > 4_294_967_295):
            raise ValidationError("setting integer is out of range")
    return report


class RateLimiter:
    def __init__(self, hourly_per_ip, daily_limit):
        self.hourly_per_ip = hourly_per_ip
        self.daily_limit = daily_limit
        self.lock = threading.Lock()
        self.seed = secrets.token_bytes(32)
        self.per_ip = {}
        self.daily = deque()

    def prune(self, now):
        cutoff_hour = now - 3600
        for key in list(self.per_ip.keys()):
            bucket = self.per_ip[key]
            while bucket and bucket[0] < cutoff_hour:
                bucket.popleft()
            if not bucket:
                del self.per_ip[key]
        cutoff_day = now - 86400
        while self.daily and self.daily[0] < cutoff_day:
            self.daily.popleft()

    def allow(self, address, now=None):
        now = time.time() if now is None else now
        with self.lock:
            self.prune(now)
            if self.daily_limit == 0:
                return False, "report_limit"
            if len(self.daily) >= self.daily_limit:
                return False, "report_limit"
            if self.hourly_per_ip == 0:
                return False, "rate_limited"
            key = hashlib.blake2b(address.encode("utf-8", "replace"), key=self.seed, digest_size=16).hexdigest()
            bucket = self.per_ip.setdefault(key, deque())
            if len(bucket) >= self.hourly_per_ip:
                return False, "rate_limited"
            bucket.append(now)
            self.daily.append(now)
            return True, ""


class Store:
    def __init__(self, data_dir):
        self.data_dir = Path(data_dir)
        self.data_dir.mkdir(parents=True, exist_ok=True, mode=0o700)
        try:
            os.chmod(self.data_dir, 0o700)
        except OSError:
            pass
        self.path = self.data_dir / "reports.sqlite3"
        self.lock = threading.Lock()
        self.db = sqlite3.connect(self.path, check_same_thread=False)
        self.db.execute("PRAGMA journal_mode=WAL")
        self.db.execute("PRAGMA synchronous=NORMAL")
        self.db.execute("""
            CREATE TABLE IF NOT EXISTS reports (
                id TEXT PRIMARY KEY,
                key_hash TEXT NOT NULL,
                received_at INTEGER NOT NULL,
                kind TEXT NOT NULL,
                build_tag TEXT NOT NULL,
                program_id TEXT NOT NULL,
                body TEXT NOT NULL,
                outcome TEXT NOT NULL DEFAULT '',
                description TEXT NOT NULL DEFAULT '',
                attachment_count INTEGER NOT NULL DEFAULT 0
            )
        """)
        columns = {row[1] for row in self.db.execute("PRAGMA table_info(reports)")}
        if "description" not in columns:
            self.db.execute("ALTER TABLE reports ADD COLUMN description TEXT NOT NULL DEFAULT ''")
        if "attachment_count" not in columns:
            self.db.execute(
                "ALTER TABLE reports ADD COLUMN attachment_count INTEGER NOT NULL DEFAULT 0"
            )
        self.db.execute("CREATE INDEX IF NOT EXISTS reports_received ON reports(received_at)")
        self.db.commit()

    def close(self):
        with self.lock:
            self.db.close()

    def new_id(self):
        while True:
            parts = []
            for _ in range(2):
                parts.append("".join(secrets.choice(REPORT_ID_ALPHABET) for _ in range(4)))
            candidate = f"ER-{parts[0]}-{parts[1]}"
            with self.lock:
                row = self.db.execute("SELECT 1 FROM reports WHERE id = ?", (candidate,)).fetchone()
            if row is None:
                return candidate

    def add(self, report, now=None):
        now = int(time.time() if now is None else now)
        report_id = self.new_id()
        delete_key = secrets.token_urlsafe(32)
        key_hash = hashlib.sha256(delete_key.encode("utf-8")).hexdigest()
        game = report.get("game")
        program_id = game["program_id"] if game else ""
        body = json.dumps(report, ensure_ascii=False, separators=(",", ":"), sort_keys=True)
        description = report.get("description", "")
        if not isinstance(description, str):
            description = ""
        attachments = report.get("attachments")
        attachment_count = len(attachments) if isinstance(attachments, list) else 0
        with self.lock:
            self.db.execute(
                "INSERT INTO reports (id, key_hash, received_at, kind, build_tag, program_id, body, "
                "description, attachment_count) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)",
                (
                    report_id,
                    key_hash,
                    now,
                    report["kind"],
                    report["build"]["tag"],
                    program_id,
                    body,
                    description,
                    attachment_count,
                ),
            )
            self.db.commit()
        return report_id, delete_key

    def get(self, report_id):
        with self.lock:
            row = self.db.execute(
                "SELECT id, key_hash, received_at, kind, build_tag, program_id, body, outcome "
                "FROM reports WHERE id = ?",
                (report_id,),
            ).fetchone()
        if row is None:
            return None
        return {
            "id": row[0],
            "key_hash": row[1],
            "received_at": row[2],
            "kind": row[3],
            "build_tag": row[4],
            "program_id": row[5],
            "body": json.loads(row[6]),
            "outcome": row[7],
        }

    def authorized(self, report_id, key):
        if not isinstance(key, str) or not key:
            return False
        row = self.get(report_id)
        if row is None:
            return False
        digest = hashlib.sha256(key.encode("utf-8")).hexdigest()
        return hmac.compare_digest(digest, row["key_hash"])

    def delete(self, report_id, key):
        if not self.authorized(report_id, key):
            return False
        with self.lock:
            self.db.execute("DELETE FROM reports WHERE id = ?", (report_id,))
            self.db.commit()
        return True

    def list_reports(self):
        with self.lock:
            rows = self.db.execute(
                "SELECT id, received_at, kind, build_tag, program_id, outcome, description, "
                "attachment_count, length(body) FROM reports ORDER BY received_at DESC"
            ).fetchall()
        return rows

    def delete_by_id(self, report_id):
        with self.lock:
            deleted = self.db.execute(
                "DELETE FROM reports WHERE id = ?", (report_id,)
            ).rowcount
            self.db.commit()
        return deleted != 0

    def cleanup(self, retention_days, now=None):
        now = int(time.time() if now is None else now)
        cutoff = now - int(retention_days) * 86400
        with self.lock:
            deleted = self.db.execute("DELETE FROM reports WHERE received_at < ?", (cutoff,)).rowcount
            self.db.commit()
        return deleted


class GitHubAuthError(Exception):
    def __init__(self, status, message):
        super().__init__(message)
        self.status = status
        self.message = message


class GitHubAuth:
    def __init__(self, config):
        self.config = config
        self.lock = threading.Lock()
        self.cache = {}

    def request(self, method, url, data=None, headers=None):
        all_headers = {
            "Accept": "application/vnd.github+json",
            "User-Agent": "EglantineCrashReports",
        }
        all_headers.update(headers or {})
        request = urllib.request.Request(url, data=data, headers=all_headers, method=method)
        try:
            with urllib.request.urlopen(request, timeout=8) as response:
                return response.status, response.read(2_000_000)
        except urllib.error.HTTPError as error:
            try:
                return error.code, error.read(2_000_000)
            except Exception:
                return error.code, b""
            finally:
                error.close()
        except Exception:
            return 0, b""

    def json_request(self, method, url, data=None, headers=None):
        status, raw = self.request(method, url, data=data, headers=headers)
        try:
            value = json.loads(raw.decode("utf-8"))
        except Exception:
            value = None
        return status, value

    def exchange_code(self, code, redirect_uri):
        body = urllib.parse.urlencode(
            {
                "client_id": self.config.github_client_id,
                "client_secret": self.config.github_client_secret,
                "code": code,
                "redirect_uri": redirect_uri,
            }
        ).encode("utf-8")
        status, value = self.json_request(
            "POST",
            self.config.github_oauth,
            data=body,
            headers={
                "Accept": "application/json",
                "Content-Type": "application/x-www-form-urlencoded",
            },
        )
        if status != 200 or not isinstance(value, dict):
            raise GitHubAuthError(502, "GitHub login could not be completed.")
        if value.get("error"):
            raise GitHubAuthError(401, "GitHub refused the login request.")
        token = value.get("access_token")
        if not isinstance(token, str) or not token or len(token) > 512:
            raise GitHubAuthError(401, "GitHub returned no access token.")
        return token

    def verify_token(self, token):
        if not isinstance(token, str) or not token or len(token) > 512:
            raise GitHubAuthError(401, "GitHub token is missing or invalid.")
        if not re.fullmatch(r"(gh[pousr]_[A-Za-z0-9_]+|github_pat_[A-Za-z0-9_]+)", token):
            raise GitHubAuthError(401, "GitHub token is missing or invalid.")
        key = hashlib.sha256(token.encode("utf-8")).hexdigest()
        now = time.time()
        with self.lock:
            cached = self.cache.get(key)
            if cached and cached[0] > now:
                if isinstance(cached[1], GitHubAuthError):
                    raise cached[1]
                return dict(cached[1])
        headers = {"Authorization": f"Bearer {token}"}
        try:
            status, user = self.json_request(
                "GET", self.config.github_api + "/user", headers=headers
            )
            if status in (401, 403):
                raise GitHubAuthError(401, "GitHub token is invalid.")
            if status != 200 or not isinstance(user, dict):
                raise GitHubAuthError(502, "GitHub could not verify the account.")
            login = user.get("login")
            if not isinstance(login, str) or not login or len(login) > 100:
                raise GitHubAuthError(502, "GitHub returned an invalid account.")
            matched = []
            for org in self.config.github_orgs:
                status, membership = self.json_request(
                    "GET",
                    self.config.github_api
                    + "/user/memberships/orgs/"
                    + urllib.parse.quote(org, safe=""),
                    headers=headers,
                )
                if status == 200 and isinstance(membership, dict) and membership.get("state") == "active":
                    matched.append(org)
            if not matched:
                status, listed = self.json_request(
                    "GET",
                    self.config.github_api + "/user/orgs?per_page=100",
                    headers=headers,
                )
                if status == 200 and isinstance(listed, list):
                    names = {
                        item.get("login", "").casefold()
                        for item in listed
                        if isinstance(item, dict) and isinstance(item.get("login"), str)
                    }
                    for org in self.config.github_orgs:
                        if org.casefold() in names and org not in matched:
                            matched.append(org)
            if not matched:
                raise GitHubAuthError(
                    403,
                    f"GitHub account {login} is not a member of an allowed organization.",
                )
            identity = {"via": "github", "login": login, "orgs": matched}
            with self.lock:
                self.cache[key] = (now + 120, identity)
            return dict(identity)
        except GitHubAuthError as error:
            with self.lock:
                self.cache[key] = (now + 60, error)
            raise


class App:
    def __init__(self, config):
        self.config = config
        self.store = Store(config.data_dir)
        self.limiter = RateLimiter(config.hourly_per_ip, config.daily_limit)
        self.github = GitHubAuth(config)
        self.started = time.time()
        self.stopped = threading.Event()

    def accepting(self):
        if self.config.paused:
            return False, "paused"
        try:
            free = shutil.disk_usage(self.config.data_dir).free
        except OSError:
            free = 0
        if free < self.config.min_free_bytes:
            return False, "storage_full"
        return True, ""

    def cleanup_loop(self):
        while not self.stopped.wait(3600):
            try:
                self.store.cleanup(self.config.retention_days)
            except Exception as error:
                logging.error("retention cleanup failed: %s", error)

    def privacy_html(self):
        template = self.config.privacy_file.read_text(encoding="utf-8")
        return (
            template.replace("{{RETENTION_DAYS}}", str(self.config.retention_days))
            .replace("{{POLICY_VERSION}}", str(POLICY_VERSION))
            .replace("{{PUBLIC_URL}}", html.escape(self.config.public_url))
            .replace("{{CONTACT_URL}}", html.escape(self.config.contact_url))
            .replace("{{UPDATED}}", dt.date.today().isoformat())
        )


def security_headers(handler, content_type):
    handler.send_header("Content-Type", content_type)
    handler.send_header("X-Content-Type-Options", "nosniff")
    handler.send_header("X-Frame-Options", "DENY")
    handler.send_header("Referrer-Policy", "no-referrer")
    handler.send_header("Permissions-Policy", "geolocation=(), microphone=(), camera=()")
    handler.send_header("Cache-Control", "no-store")


class UploadHandler(http.server.BaseHTTPRequestHandler):
    server_version = "EglantineCrashReports"
    sys_version = ""
    protocol_version = "HTTP/1.1"

    def log_message(self, format, *args):
        return

    def log_error(self, format, *args):
        return

    @property
    def app(self):
        return self.server.app

    def send_json(self, status, value):
        body = json.dumps(value, ensure_ascii=False).encode("utf-8")
        self.send_response(status)
        security_headers(self, "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def send_error_json(self, status, code, message):
        self.send_json(status, {"error": {"code": code, "message": message}})

    def send_html(self, status, text):
        body = text.encode("utf-8")
        self.send_response(status)
        security_headers(self, "text/html; charset=utf-8")
        self.send_header("Content-Security-Policy", "default-src 'none'; style-src 'unsafe-inline'; base-uri 'none'; form-action 'none'; frame-ancestors 'none'")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def client_address_key(self):
        if self.app.config.trust_proxy:
            forwarded = self.headers.get("X-Real-IP") or self.headers.get("X-Forwarded-For")
            if forwarded:
                return forwarded.split(",", 1)[0].strip()
        return self.client_address[0]

    def read_body(self):
        raw_length = self.headers.get("Content-Length")
        if raw_length is None:
            raise ValidationError("Content-Length is required")
        try:
            length = int(raw_length)
        except ValueError as error:
            raise ValidationError("Content-Length is invalid") from error
        if length < 0 or length > self.app.config.max_bytes:
            raise ValidationError("report too large")
        return self.rfile.read(length)

    def delete_key(self):
        return self.headers.get("X-Delete-Key", "")

    def report_id(self, path):
        suffix = path[len("/v1/reports/"):]
        if not REPORT_ID_RE.fullmatch(suffix):
            return None
        return suffix

    def do_GET(self):
        parsed = urllib.parse.urlsplit(self.path)
        path = parsed.path
        if path == "/healthz":
            self.send_json(200, {"ok": True})
            return
        if path == "/v1/status":
            accepting, reason = self.app.accepting()
            self.send_json(200, {
                "schema": SCHEMA_VERSION,
                "accepting": accepting,
                "reason": reason,
                "max_bytes": self.app.config.max_bytes,
                "retention_days": self.app.config.retention_days,
                "privacy_url": self.app.config.public_url + "/privacy",
                "message": self.app.config.message,
            })
            return
        if path.startswith("/v1/reports/"):
            report_id = self.report_id(path)
            if report_id is None:
                self.send_error_json(404, "not_found", "Report not found.")
                return
            key = self.delete_key() or urllib.parse.parse_qs(parsed.query).get("key", [""])[0]
            if not self.app.store.authorized(report_id, key):
                self.send_error_json(404, "not_found", "Report not found.")
                return
            row = self.app.store.get(report_id)
            received = dt.datetime.fromtimestamp(row["received_at"], tz=dt.UTC).date().isoformat()
            self.send_json(200, {
                "id": row["id"],
                "received_day": received,
                "outcome": row["outcome"],
                "report": row["body"],
            })
            return
        if path == "/privacy":
            self.send_html(200, self.app.privacy_html())
            return
        if path == "/":
            self.send_html(200, (
                "<!DOCTYPE html><html lang=\"en\"><head><meta charset=\"utf-8\">"
                "<title>Eglantine crash and bug reports</title></head><body>"
                "<h1>Eglantine crash and bug reports</h1>"
                "<p>This service receives opt-in crash reports and manual bug reports that "
                "Eglantine users explicitly choose to send. Manual reports can include a "
                "description, a redacted log and frame images; automatic crash reports do not. "
                "Read the privacy notice before sending.</p>"
                f"<p><a href=\"{html.escape(self.app.config.public_url)}/privacy\">Privacy notice</a></p>"
                "</body></html>"
            ))
            return
        self.send_error_json(404, "not_found", "Not found.")

    def do_POST(self):
        parsed = urllib.parse.urlsplit(self.path)
        if parsed.path != "/v1/reports":
            self.send_error_json(404, "not_found", "Not found.")
            return
        try:
            body = self.read_body()
            report = json.loads(body.decode("utf-8"))
            validate_report(report, self.app.config.max_log_bytes, self.app.config.max_attachment_bytes)
        except (ValidationError, UnicodeDecodeError, json.JSONDecodeError) as error:
            self.send_error_json(400, "invalid_report", str(error))
            return
        accepting, reason = self.app.accepting()
        if not accepting:
            self.send_error_json(503, reason or "unavailable", self.app.config.message or "Reports are not accepted right now.")
            return
        allowed, reason = self.app.limiter.allow(self.client_address_key())
        if not allowed:
            self.send_error_json(429 if reason == "rate_limited" else 503, reason, "Please try again later.")
            return
        report_id, delete_key = self.app.store.add(report)
        self.send_response(201)
        security_headers(self, "application/json; charset=utf-8")
        payload = json.dumps({
            "id": report_id,
            "delete_key": delete_key,
            "retention_days": self.app.config.retention_days,
        }).encode("utf-8")
        self.send_header("Location", f"/v1/reports/{report_id}")
        self.send_header("Content-Length", str(len(payload)))
        self.end_headers()
        self.wfile.write(payload)

    def do_DELETE(self):
        parsed = urllib.parse.urlsplit(self.path)
        if not parsed.path.startswith("/v1/reports/"):
            self.send_error_json(404, "not_found", "Not found.")
            return
        report_id = self.report_id(parsed.path)
        if report_id is None:
            self.send_error_json(404, "not_found", "Report not found.")
            return
        key = self.delete_key() or urllib.parse.parse_qs(parsed.query).get("key", [""])[0]
        if not self.app.store.delete(report_id, key):
            self.send_error_json(404, "not_found", "Report not found.")
            return
        self.send_response(204)
        security_headers(self, "application/json; charset=utf-8")
        self.send_header("Content-Length", "0")
        self.end_headers()

    def do_PUT(self):
        self.send_error_json(405, "method_not_allowed", "Method not allowed.")

    def do_PATCH(self):
        self.send_error_json(405, "method_not_allowed", "Method not allowed.")


class AdminHandler(http.server.BaseHTTPRequestHandler):
    server_version = "EglantineCrashAdmin"
    sys_version = ""
    protocol_version = "HTTP/1.1"
    session_cookie = "eglantine_reports_session"
    state_cookie = "eglantine_reports_oauth_state"

    def log_message(self, format, *args):
        return

    def log_error(self, format, *args):
        return

    @property
    def app(self):
        return self.server.app

    @property
    def config(self):
        return self.app.config

    @property
    def identity(self):
        return getattr(self, "_identity", None) or {"via": "none", "login": "", "orgs": []}

    def admin_url(self, path):
        return self.config.admin_path + path

    def callback_url(self):
        return self.config.public_url + self.config.admin_path + "/auth/github/callback"

    def is_proxied(self):
        return bool(
            self.headers.get("X-Real-IP")
            or self.headers.get("X-Forwarded-For")
            or self.headers.get("X-Eglantine-Admin-Proxy")
        )

    def send_bytes(self, status, body, content_type, extra_headers=None, csp=None, head_only=False):
        self.send_response(status)
        security_headers(self, content_type)
        if csp is not None:
            self.send_header("Content-Security-Policy", csp)
        for name, value in extra_headers or ():
            self.send_header(name, value)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        if not head_only:
            self.wfile.write(body)

    def send_text(self, status, text, content_type="text/plain; charset=utf-8"):
        self.send_bytes(
            status,
            text.encode("utf-8"),
            content_type,
            csp="default-src 'none'; style-src 'unsafe-inline'; base-uri 'none'; form-action 'self'; frame-ancestors 'none'",
        )

    def send_html(self, status, text):
        self.send_bytes(
            status,
            text.encode("utf-8"),
            "text/html; charset=utf-8",
            csp="default-src 'none'; style-src 'unsafe-inline'; img-src data:; base-uri 'none'; form-action 'self'; frame-ancestors 'none'",
        )

    def send_json(self, status, value, extra_headers=None):
        body = json.dumps(value, ensure_ascii=False).encode("utf-8")
        self.send_bytes(status, body, "application/json; charset=utf-8", extra_headers=extra_headers)

    def send_error_json(self, status, code, message):
        self.send_json(status, {"error": {"code": code, "message": message}})

    def send_redirect(self, location, extra_cookies=None):
        self.send_response(302)
        security_headers(self, "text/plain; charset=utf-8")
        self.send_header("Location", location)
        for cookie in extra_cookies or ():
            self.send_header("Set-Cookie", cookie)
        self.send_header("Content-Length", "0")
        self.end_headers()

    def cookie_value(self, name):
        raw = self.headers.get("Cookie", "")
        if not raw:
            return ""
        jar = http.cookies.SimpleCookie()
        try:
            jar.load(raw)
        except Exception:
            return ""
        morsel = jar.get(name)
        return morsel.value if morsel is not None else ""

    def cookie_header(self, name, value, max_age):
        path = self.config.admin_path or "/"
        secure = "; Secure" if self.config.public_url.startswith("https://") else ""
        return f"{name}={value}; Path={path}; Max-Age={max_age}; HttpOnly; SameSite=Lax{secure}"

    def session_token(self, identity):
        payload = {
            "login": identity["login"],
            "orgs": identity["orgs"],
            "via": "github",
            "exp": int(time.time()) + 12 * 3600,
        }
        raw = json.dumps(payload, separators=(",", ":"), sort_keys=True).encode("utf-8")
        data = base64.urlsafe_b64encode(raw).decode("ascii").rstrip("=")
        signature = hmac.new(
            self.config.session_secret.encode("utf-8"), data.encode("ascii"), hashlib.sha256
        ).hexdigest()
        return data + "." + signature

    def session_identity(self):
        token = self.cookie_value(self.session_cookie)
        if not token or "." not in token:
            return None
        data, signature = token.rsplit(".", 1)
        expected = hmac.new(
            self.config.session_secret.encode("utf-8"), data.encode("ascii"), hashlib.sha256
        ).hexdigest()
        if not hmac.compare_digest(signature, expected):
            return None
        try:
            padded = data + "=" * (-len(data) % 4)
            payload = json.loads(base64.urlsafe_b64decode(padded).decode("utf-8"))
        except Exception:
            return None
        if not isinstance(payload, dict) or payload.get("via") != "github":
            return None
        if not isinstance(payload.get("login"), str) or not isinstance(payload.get("orgs"), list):
            return None
        expires = payload.get("exp")
        if not isinstance(expires, int) or expires < time.time():
            return None
        return {
            "via": "github",
            "login": payload["login"],
            "orgs": [org for org in payload["orgs"] if isinstance(org, str)],
        }

    def admin_header_token(self):
        if self.is_proxied() or not self.config.admin_token:
            return False
        header = self.headers.get("Authorization", "")
        if header.startswith("Bearer "):
            return hmac.compare_digest(header[7:], self.config.admin_token)
        if header.startswith("Basic "):
            try:
                decoded = base64.b64decode(header[6:]).decode("utf-8")
            except Exception:
                return False
            if ":" in decoded:
                user, password = decoded.split(":", 1)
                return user == "admin" and hmac.compare_digest(password, self.config.admin_token)
        return False

    def auth_identity(self):
        session = self.session_identity()
        if session:
            return session, None
        if self.admin_header_token():
            return {"via": "admin", "login": "admin", "orgs": []}, None
        if (
            not self.is_proxied()
            and self.config.local_login
            and self.client_address[0] in ("127.0.0.1", "::1")
        ):
            return {"via": "local", "login": "local", "orgs": []}, None
        header = self.headers.get("Authorization", "")
        if header.startswith("Bearer ") and self.config.github_enabled:
            token = header[7:].strip()
            if self.config.admin_token and hmac.compare_digest(token, self.config.admin_token):
                return None, (
                    403,
                    "forbidden",
                    "Admin token access is limited to localhost.",
                )
            try:
                return self.app.github.verify_token(token), None
            except GitHubAuthError as error:
                code = "invalid_github_token" if error.status == 401 else "github_forbidden"
                return None, (error.status, code, error.message)
        return None, None

    def require_auth(self, json_api=False):
        if not (self.config.admin_token or self.config.local_login or self.config.github_enabled):
            if json_api:
                self.send_error_json(503, "admin_disabled", "The admin interface is disabled.")
            else:
                self.send_text(503, "admin_disabled\n")
            return False
        identity, failure = self.auth_identity()
        if identity is not None:
            self._identity = identity
            return True
        if failure is not None:
            status, code, message = failure
            if json_api:
                self.send_json(
                    status,
                    {"error": {"code": code, "message": message}},
                    extra_headers=(("WWW-Authenticate", "Bearer"),),
                )
            else:
                self.send_text(status, message + "\n")
            return False
        if self.config.github_enabled:
            if json_api:
                self.send_json(
                    401,
                    {
                        "error": {
                            "code": "auth_required",
                            "message": "A GitHub token for an allowed organization member is required.",
                        }
                    },
                    extra_headers=(("WWW-Authenticate", "Bearer"),),
                )
            elif self.command == "GET":
                self.send_redirect(self.admin_url("/auth/github/login"))
            else:
                self.send_text(401, "GitHub authentication required.\n")
            return False
        if self.is_proxied():
            if not self.config.github_enabled:
                if json_api:
                    self.send_error_json(
                        503, "github_login_disabled", "GitHub login is not configured."
                    )
                else:
                    self.send_text(503, "GitHub login is not configured.\n")
                return False
            if json_api:
                self.send_error_json(403, "forbidden", "Admin token access is limited to localhost.")
            else:
                self.send_text(403, "Admin token access is limited to localhost.\n")
            return False
        if json_api:
            self.send_json(
                401,
                {"error": {"code": "auth_required", "message": "Authentication is required."}},
                extra_headers=(("WWW-Authenticate", 'Basic realm="Eglantine crash reports"'),),
            )
        else:
            self.send_response(401)
            security_headers(self, "text/plain; charset=utf-8")
            self.send_header("WWW-Authenticate", 'Basic realm="Eglantine crash reports"')
            self.send_header("Content-Length", "0")
            self.end_headers()
        return False

    def handle_github_login(self):
        if not self.config.github_enabled:
            self.send_text(503, "GitHub login is not configured.\n")
            return
        state = secrets.token_urlsafe(24)
        query = urllib.parse.urlencode(
            {
                "client_id": self.config.github_client_id,
                "redirect_uri": self.callback_url(),
                "scope": "read:org",
                "state": state,
                "allow_signup": "false",
            }
        )
        self.send_redirect(
            self.config.github_authorize + "?" + query,
            extra_cookies=(self.cookie_header(self.state_cookie, state, 600),),
        )

    def handle_github_callback(self, query):
        if not self.config.github_enabled:
            self.send_text(503, "GitHub login is not configured.\n")
            return
        clear_state = self.cookie_header(self.state_cookie, "", 0)
        state = query.get("state", [""])[0]
        expected = self.cookie_value(self.state_cookie)
        if not state or not expected or not hmac.compare_digest(state, expected):
            self.send_bytes(
                400,
                b"Invalid GitHub login state.\n",
                "text/plain; charset=utf-8",
                extra_headers=(("Set-Cookie", clear_state),),
            )
            return
        if query.get("error"):
            self.send_bytes(
                403,
                b"GitHub login was cancelled.\n",
                "text/plain; charset=utf-8",
                extra_headers=(("Set-Cookie", clear_state),),
            )
            return
        code = query.get("code", [""])[0]
        if not code or len(code) > 256:
            self.send_bytes(
                400,
                b"GitHub login code is missing.\n",
                "text/plain; charset=utf-8",
                extra_headers=(("Set-Cookie", clear_state),),
            )
            return
        try:
            token = self.app.github.exchange_code(code, self.callback_url())
            identity = self.app.github.verify_token(token)
        except GitHubAuthError as error:
            self.send_bytes(
                error.status,
                (error.message + "\n").encode("utf-8"),
                "text/plain; charset=utf-8",
                extra_headers=(("Set-Cookie", clear_state),),
            )
            return
        session = self.session_token(identity)
        self.send_redirect(
            self.admin_url("/"),
            extra_cookies=(
                clear_state,
                self.cookie_header(self.session_cookie, session, 12 * 3600),
            ),
        )

    def handle_github_logout(self):
        clear_session = self.cookie_header(self.session_cookie, "", 0)
        self.send_redirect(self.admin_url("/"), extra_cookies=(clear_session,))

    def report_summaries(self, query):
        q = query.get("q", [""])[0].strip().casefold()
        kind = query.get("kind", [""])[0].strip()
        rows = self.app.store.list_reports()
        items = []
        for row in rows:
            summary = {
                "id": row[0],
                "received_at": dt.datetime.fromtimestamp(row[1], tz=dt.UTC).isoformat(),
                "kind": row[2],
                "build_tag": row[3],
                "program_id": row[4],
                "outcome": row[5],
                "description": row[6] or "",
                "attachment_count": row[7] or 0,
                "size_bytes": row[8] or 0,
            }
            if kind and summary["kind"] != kind:
                continue
            if q:
                haystack = " ".join(
                    str(summary[key])
                    for key in ("id", "kind", "build_tag", "program_id", "outcome", "description")
                ).casefold()
                if q not in haystack:
                    continue
            items.append(summary)
        return items

    def page_shell(self, title, content):
        login = self.identity.get("login", "")
        via = self.identity.get("via", "")
        account = ""
        if via == "github":
            account = (
                f'<span class="account">Signed in as {html.escape(login)} · '
                f'<a href="{html.escape(self.admin_url("/auth/logout"))}">Sign out</a></span>'
            )
        return (
            "<!DOCTYPE html><html lang=\"en\"><head><meta charset=\"utf-8\">"
            "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">"
            f"<title>{html.escape(title)}</title><style>"
            "body{font-family:system-ui,-apple-system,'Segoe UI',sans-serif;margin:0;background:#f5f5f8;color:#1b1b1f;}"
            "main{max-width:78rem;margin:0 auto;padding:1.5rem;}"
            "header{display:flex;justify-content:space-between;align-items:baseline;gap:1rem;flex-wrap:wrap;margin-bottom:1rem;}"
            "h1{font-size:1.45rem;margin:0;}h2{font-size:1.05rem;margin:1.5rem 0 .5rem;}"
            "a{color:#9f2d5a;}table{border-collapse:collapse;width:100%;background:#fff;border-radius:8px;overflow:hidden;}"
            "th,td{border-bottom:1px solid #e7e7ec;padding:.45rem .55rem;text-align:left;vertical-align:top;font-size:.92rem;}"
            "th{background:#eeeef3;}tr:last-child td{border-bottom:0;}"
            ".desc{max-width:20rem;overflow-wrap:anywhere;}.muted{color:#666;}"
            ".account{font-size:.9rem;color:#555;}form.search{display:flex;gap:.5rem;margin:1rem 0;}"
            "input[type=search]{min-width:18rem;padding:.4rem .5rem;border:1px solid #bbb;border-radius:6px;}"
            "button{padding:.4rem .7rem;border:1px solid #aaa;border-radius:6px;background:#fff;cursor:pointer;}"
            "button.danger{border-color:#c33;color:#a11;}"
            ".card{background:#fff;border-radius:8px;padding:1rem;margin:.8rem 0;}"
            "pre{background:#f0f0f4;padding:.8rem;border-radius:6px;overflow:auto;white-space:pre-wrap;overflow-wrap:anywhere;}"
            ".attachments{display:grid;grid-template-columns:repeat(auto-fit,minmax(18rem,1fr));gap:1rem;}"
            "figure{margin:0;background:#fff;border:1px solid #e0e0e6;border-radius:8px;padding:.6rem;}"
            "figure img{display:block;max-width:100%;max-height:28rem;margin:0 auto;border-radius:4px;background:#222;}"
            "figcaption{font-size:.85rem;margin-top:.4rem;color:#555;}"
            "</style></head><body><main><header><h1>"
            f"{html.escape(title)}</h1>{account}</header>{content}</main></body></html>"
        )

    def handle_index(self, query):
        summaries = self.report_summaries(query)
        q = query.get("q", [""])[0]
        rows = []
        for item in summaries:
            link = self.admin_url("/report/" + urllib.parse.quote(item["id"]))
            rows.append(
                f'<tr><td><a href="{html.escape(link)}">{html.escape(item["id"])}</a></td>'
                f'<td>{html.escape(item["received_at"])}</td>'
                f'<td>{html.escape(item["kind"])}</td>'
                f'<td>{html.escape(item["build_tag"])}</td>'
                f'<td>{html.escape(item["program_id"])}</td>'
                f'<td class="desc">{html.escape(item["description"])}</td>'
                f'<td>{item["attachment_count"]}</td>'
                f'<td>{html.escape(item["outcome"])}</td></tr>'
            )
        content = (
            f'<p class="muted">Stored reports: {len(summaries)} · Retention: '
            f'{self.config.retention_days} days. These reports are private to maintainers.</p>'
            f'<form class="search" method="get" action="{html.escape(self.admin_url("/"))}">'
            f'<input type="search" name="q" value="{html.escape(q)}" placeholder="Search reports">'
            '<button type="submit">Search</button></form>'
            "<table><tr><th>ID</th><th>Received</th><th>Kind</th><th>Build</th><th>Game</th>"
            "<th>Description</th><th>Images</th><th>Outcome</th></tr>"
            + "".join(rows)
            + "</table>"
        )
        self.send_html(200, self.page_shell("Eglantine crash reports", content))

    def handle_detail(self, report_id):
        row = self.app.store.get(report_id)
        if row is None:
            self.send_text(404, "Report not found.\n")
            return
        body = row["body"]
        attachments = body.get("attachments")
        attachment_html = ""
        if isinstance(attachments, list) and attachments:
            figures = []
            for attachment in attachments:
                if not isinstance(attachment, dict):
                    continue
                name = attachment.get("name", "")
                kind = attachment.get("kind", "")
                mime = attachment.get("mime", "")
                data = attachment.get("data_base64", "")
                if mime not in ("image/png", "image/jpeg") or not isinstance(data, str):
                    continue
                if not re.fullmatch(r"[A-Za-z0-9+/=]+", data):
                    continue
                figures.append(
                    f'<figure><img src="data:{mime};base64,{data}" alt="{html.escape(str(name))}">'
                    f'<figcaption>{html.escape(str(kind))} · {html.escape(str(name))} · '
                    f'{len(data) * 3 // 4} bytes</figcaption></figure>'
                )
            if figures:
                attachment_html = (
                    '<h2>Attachments</h2><div class="attachments">'
                    + "".join(figures)
                    + "</div>"
                )
        description = body.get("description")
        description_html = ""
        if isinstance(description, str) and description:
            description_html = f"<h2>Description</h2><pre>{html.escape(description)}</pre>"
        log = body.get("log")
        log_html = ""
        if isinstance(log, str) and log:
            log_html = (
                f'<h2>Log <span class="muted">({len(log.encode("utf-8"))} bytes)</span></h2>'
                f"<pre>{html.escape(log)}</pre>"
            )
        display = dict(body)
        display.pop("log", None)
        if isinstance(display.get("attachments"), list):
            display["attachments"] = [
                {
                    **{key: value for key, value in item.items() if key != "data_base64"},
                    "data_base64": f"<{len(item.get('data_base64', ''))} base64 characters omitted>",
                }
                if isinstance(item, dict)
                else item
                for item in display["attachments"]
            ]
        raw = json.dumps(display, ensure_ascii=False, indent=2, sort_keys=True)
        content = (
            f'<p><a href="{html.escape(self.admin_url("/"))}">← All reports</a></p>'
            f"<h2>{html.escape(report_id)}</h2>"
            f'<div class="card">Kind: <strong>{html.escape(row["kind"])}</strong> · '
            f'Build: {html.escape(row["build_tag"])} · '
            f'Received: {dt.datetime.fromtimestamp(row["received_at"], tz=dt.UTC).isoformat()} · '
            f'Outcome: {html.escape(row["outcome"])}</div>'
            f"{description_html}{attachment_html}{log_html}"
            "<h2>Report fields</h2>"
            f"<details><summary>Show JSON</summary><pre>{html.escape(raw)}</pre></details>"
            f'<form method="post" action="{html.escape(self.admin_url("/delete/" + report_id))}">'
            '<button class="danger" type="submit">Delete report</button></form>'
        )
        self.send_html(200, self.page_shell("Report " + report_id, content))

    def handle_api_me(self):
        self.send_json(
            200,
            {
                "login": self.identity.get("login", ""),
                "via": self.identity.get("via", ""),
                "orgs": self.identity.get("orgs", []),
            },
        )

    def handle_api_list(self, query):
        summaries = self.report_summaries(query)
        try:
            limit = int(query.get("limit", ["100"])[0])
        except ValueError:
            limit = 100
        try:
            offset = int(query.get("offset", ["0"])[0])
        except ValueError:
            offset = 0
        limit = max(1, min(limit, 500))
        offset = max(0, offset)
        page = summaries[offset : offset + limit]
        self.send_json(
            200,
            {"reports": page, "total": len(summaries), "limit": limit, "offset": offset},
        )

    def handle_api_detail(self, report_id):
        row = self.app.store.get(report_id)
        if row is None:
            self.send_error_json(404, "not_found", "Report not found.")
            return
        self.send_json(
            200,
            {
                "id": row["id"],
                "received_at": dt.datetime.fromtimestamp(row["received_at"], tz=dt.UTC).isoformat(),
                "kind": row["kind"],
                "build_tag": row["build_tag"],
                "program_id": row["program_id"],
                "outcome": row["outcome"],
                "report": row["body"],
            },
        )

    def handle_api_attachment(self, report_id, index):
        row = self.app.store.get(report_id)
        if row is None:
            self.send_error_json(404, "not_found", "Report not found.")
            return
        attachments = row["body"].get("attachments")
        if not isinstance(attachments, list) or index < 0 or index >= len(attachments):
            self.send_error_json(404, "not_found", "Attachment not found.")
            return
        attachment = attachments[index]
        if not isinstance(attachment, dict):
            self.send_error_json(404, "not_found", "Attachment not found.")
            return
        mime = attachment.get("mime")
        data = attachment.get("data_base64")
        if mime not in ("image/png", "image/jpeg") or not isinstance(data, str):
            self.send_error_json(404, "not_found", "Attachment not found.")
            return
        try:
            raw = base64.b64decode(data, validate=True)
        except Exception:
            self.send_error_json(404, "not_found", "Attachment not found.")
            return
        name = re.sub(r"[^A-Za-z0-9._-]", "_", str(attachment.get("name", "image")))
        self.send_bytes(
            200,
            raw,
            mime,
            extra_headers=(("Content-Disposition", f'inline; filename="{name}"'),),
        )

    def do_GET(self):
        parsed = urllib.parse.urlsplit(self.path)
        path = parsed.path
        query = urllib.parse.parse_qs(parsed.query)
        if path == "/auth/github/login":
            self.handle_github_login()
            return
        if path == "/auth/github/callback":
            self.handle_github_callback(query)
            return
        if path == "/auth/logout":
            self.handle_github_logout()
            return
        json_api = path.startswith("/api/")
        if not self.require_auth(json_api):
            return
        if path in ("/", ""):
            self.handle_index(query)
            return
        if path.startswith("/report/"):
            self.handle_detail(path[len("/report/"):])
            return
        if path == "/api/me":
            self.handle_api_me()
            return
        if path == "/api/reports":
            self.handle_api_list(query)
            return
        if path.startswith("/api/reports/"):
            rest = path[len("/api/reports/"):]
            parts = rest.split("/")
            if not parts[0] or not REPORT_ID_RE.fullmatch(parts[0]):
                self.send_error_json(404, "not_found", "Report not found.")
                return
            if len(parts) == 1:
                self.handle_api_detail(parts[0])
                return
            if len(parts) == 3 and parts[1] == "attachments" and parts[2].isdigit():
                self.handle_api_attachment(parts[0], int(parts[2]))
                return
        if json_api:
            self.send_error_json(404, "not_found", "Not found.")
        else:
            self.send_text(404, "Not found.\n")

    def do_POST(self):
        path = urllib.parse.urlsplit(self.path).path
        if not self.require_auth(path.startswith("/api/")):
            return
        if path.startswith("/delete/"):
            if self.identity.get("via") == "github":
                origin = self.headers.get("Origin", "")
                if origin != self.config.public_url:
                    self.send_text(403, "Cross-origin form submission is not allowed.\n")
                    return
            report_id = path[len("/delete/"):]
            if not REPORT_ID_RE.fullmatch(report_id):
                self.send_text(404, "Report not found.\n")
                return
            if not self.app.store.delete_by_id(report_id):
                self.send_text(404, "Report not found.\n")
                return
            self.send_response(303)
            security_headers(self, "text/plain; charset=utf-8")
            self.send_header("Location", self.admin_url("/"))
            self.send_header("Content-Length", "0")
            self.end_headers()
            return
        if path.startswith("/api/"):
            self.send_error_json(404, "not_found", "Not found.")
        else:
            self.send_text(404, "Not found.\n")

    def do_DELETE(self):
        path = urllib.parse.urlsplit(self.path).path
        if not self.require_auth(path.startswith("/api/")):
            return
        if path.startswith("/api/reports/"):
            report_id = path[len("/api/reports/"):]
            if not REPORT_ID_RE.fullmatch(report_id):
                self.send_error_json(404, "not_found", "Report not found.")
                return
            if not self.app.store.delete_by_id(report_id):
                self.send_error_json(404, "not_found", "Report not found.")
                return
            self.send_response(204)
            security_headers(self, "application/json; charset=utf-8")
            self.send_header("Content-Length", "0")
            self.end_headers()
            return
        if path.startswith("/api/"):
            self.send_error_json(404, "not_found", "Not found.")
        else:
            self.send_text(404, "Not found.\n")

    def do_PUT(self):
        path = urllib.parse.urlsplit(self.path).path
        if path.startswith("/api/"):
            self.send_error_json(405, "method_not_allowed", "Method not allowed.")
        else:
            self.send_text(405, "Method not allowed.\n")

    def do_PATCH(self):
        path = urllib.parse.urlsplit(self.path).path
        if path.startswith("/api/"):
            self.send_error_json(405, "method_not_allowed", "Method not allowed.")
        else:
            self.send_text(405, "Method not allowed.\n")


class ThreadedServer(http.server.ThreadingHTTPServer):
    daemon_threads = True
    allow_reuse_address = True

    def __init__(self, address, handler, app):
        super().__init__(address, handler)
        self.app = app

    def handle_error(self, request, client_address):
        logging.exception("request failed")


def serve(config, ready=None):
    app = App(config)
    app.store.cleanup(config.retention_days)
    cleanup_thread = threading.Thread(target=app.cleanup_loop, daemon=True)
    cleanup_thread.start()
    upload = ThreadedServer((config.upload_host, config.upload_port), UploadHandler, app)
    admin = ThreadedServer((config.admin_host, config.admin_port), AdminHandler, app)
    threads = [
        threading.Thread(target=upload.serve_forever, daemon=True),
        threading.Thread(target=admin.serve_forever, daemon=True),
    ]
    for thread in threads:
        thread.start()
    if ready is not None:
        ready((upload.server_address, admin.server_address))
    stopping = threading.Event()

    def stop(signum=None, frame=None):
        stopping.set()

    signal.signal(signal.SIGTERM, stop)
    signal.signal(signal.SIGINT, stop)
    logging.info("uploads on %s, admin on %s", upload.server_address, admin.server_address)
    if config.github_enabled:
        logging.info("admin GitHub login enabled for organizations: %s", ", ".join(config.github_orgs))
    elif not config.admin_token and not config.local_login:
        logging.info("admin disabled until CRASH_REPORTS_ADMIN_TOKEN or GitHub login is configured")
    try:
        while not stopping.wait(1):
            pass
    finally:
        app.stopped.set()
        upload.shutdown()
        admin.shutdown()
        upload.server_close()
        admin.server_close()
        app.store.close()
    return app


def main(argv):
    logging.basicConfig(level=logging.INFO, format="%(levelname)s: %(message)s")
    try:
        config = Config()
        if len(argv) > 1 and argv[1] == "check":
            App(config).store.close()
            print("configuration ok")
            return 0
        if len(argv) > 1 and argv[1] == "cleanup":
            app = App(config)
            deleted = app.store.cleanup(config.retention_days)
            app.store.close()
            print(f"deleted {deleted} expired reports")
            return 0
    except ConfigError as error:
        logging.error("configuration error: %s", error)
        return 2
    serve(config)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
