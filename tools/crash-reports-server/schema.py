# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

import base64
import datetime as dt
import re


SCHEMA_VERSION = 1
POLICY_VERSION = 10
MIN_POLICY_VERSION = 3
MAX_FRAMES = 64
MAX_THREAD_STACKS = 16
MAX_THREAD_FRAMES = 32
MAX_IPC_CALLS = 24
MAX_GPU_BREADCRUMBS = 24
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

GRAPHICS_SETTING_NAMES = frozenset({
    "renderer_backend", "graphics_path", "resolution_setup", "use_docked_mode", "use_vsync",
    "vsync_mode", "frame_pacing_mode", "scaling_filter", "upscaler", "anti_aliasing",
    "aspect_ratio", "max_anisotropy", "accelerate_astc", "astc_recompression",
    "use_disk_shader_cache", "use_vulkan_driver_pipeline_cache", "graphics_pipeline_library",
    "use_asynchronous_gpu_emulation", "gpu_accuracy", "dma_accuracy", "gpu_fence_behavior",
    "nvdec_emulation", "sync_memory_operations", "async_presentation",
    "use_asynchronous_shaders", "vram_usage_mode", "vram_reserve_mib", "mesh_shader_mode",
    "enable_compute_pipelines", "use_reactive_flushing", "barrier_feedback_loops",
    "enable_buffer_history", "cold_hint_mode", "vertex_input_dynamic_state",
    "sample_shading_fraction", "emulate_bgr565", "fix_bloom_effects", "force_max_clock",
    "use_video_framerate", "mkw_30fps", "mkw_60fps", "mkw_dynamic_fps", "hyrule_dynamic_fps",
    "hyrule_30fps", "nvidia_dlss", "nvidia_dlss_quality", "frame_gen", "frame_gen_type",
    "frame_gen_multiplier", "frame_gen_target_rate", "frame_gen_queue_target",
    "disable_shader_loop_safety_checks", "disable_buffer_reorder", "disable_macro_jit",
    "disable_macro_hle", "nvn_hle",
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
IPC_SERVICE_RE = re.compile(r"^[A-Za-z0-9_:.\-]{1,64}$")
IPC_FUNCTION_RE = re.compile(r"^[A-Za-z0-9_:.\-<>~,*]{0,96}$")
GPU_BREADCRUMB_KINDS = frozenset({"submit", "fence", "allocation", "pipeline", "vram"})
REPORT_ID_RE = re.compile(r"^ER-[A-Z0-9]{4}-[A-Z0-9]{4}$")
LOG_LEVEL_RE = re.compile(
    r"^\[[^\]\r\n]*\]\s+\S+\s+<(?P<level>Trace|Debug|Info|Warning|Error|Critical)>"
)
MEMORY_SIZES = frozenset({2, 4, 8, 12, 16, 24, 32, 48, 64, 96, 128, 192, 256, 512})
MAX_ROUNDED_GIB = 512
FAULT_ACCESS_VALUES = frozenset({"read", "write", "execute", "unknown"})
FAULT_ERROR_VALUES = frozenset({
    "access_violation", "bus_error", "illegal_instruction", "arithmetic", "stack_overflow",
    "breakpoint", "abort", "other",
})
GPU_FAULT_VALUES = frozenset({
    "unavailable", "none", "read_invalid", "write_invalid", "execute_invalid",
    "instruction_pointer_invalid", "instruction_pointer_unknown", "instruction_pointer_fault",
    "vendor", "other",
})
SESSION_EVENTS = frozenset({
    "launch", "shutdown_requested", "force_stop", "shutdown_complete", "abandoned",
})
REPORT_KINDS = ("crash", "freeze", "manual", "device_lost", "out_of_memory", "launch_failed")
REPORT_STATUSES = ("unreviewed", "not_fixed", "fixed_untested", "fixed", "finished")
REPORT_STATUS_LABELS = {
    "unreviewed": "Unreviewed",
    "not_fixed": "Not fixed",
    "fixed_untested": "Fixed, untested",
    "fixed": "Fixed",
    "finished": "Finished",
}
REPORT_STATUS_ORDER = {status: index for index, status in enumerate(REPORT_STATUSES)}
DEFAULT_REPORT_STATUS = "unreviewed"
MAX_MESSAGE_CHARS = 4000
MAX_MESSAGE_BYTES = 16384
MAX_MESSAGE_REQUEST_BYTES = 32768
MAX_NOTES_CHARS = 8000
MAX_NOTES_BYTES = 32768
MAX_JSON_REQUEST_BYTES = 65536
GITHUB_LOGIN_RE = re.compile(r"^[A-Za-z0-9](?:[A-Za-z0-9-]{0,37}[A-Za-z0-9])?$")
REPORT_SUMMARY_FIELDS = (
    "id", "received_at", "kind", "build_tag", "program_id", "game_title", "outcome",
    "status", "status_label", "assignee", "message_count", "unread_messages",
    "notes", "notes_updated_at", "notes_updated_by",
    "description", "attachment_count", "size_bytes", "os", "os_version", "arch", "gpu",
    "gpu_driver", "gpu_api", "cpu", "memory_gib", "available_gib", "pagefile_gib",
    "fault_access", "fault_error", "gpu_fault", "thread_count", "state", "build_channel", "log_bytes", "log_warnings",
    "log_errors", "log_criticals", "log_nvn_lines", "force_stopped", "after_shutdown",
    "first_failure_kind", "first_failure_code", "ipc_count",
    "gpu_breadcrumb_count", "gpu_last_kind", "gpu_last_api", "gpu_last_result",
    "commit_used_gib", "commit_limit_gib", "failed_api", "failed_result", "allocation_bytes",
)
REPORT_STRING_FILTERS = {
    "kind": "kind",
    "status": "status",
    "assignee": "assignee",
    "os": "os",
    "os_version": "os_version",
    "arch": "arch",
    "gpu": "gpu",
    "gpu_driver": "gpu_driver",
    "gpu_api": "gpu_api",
    "cpu": "cpu",
    "state": "state",
    "build": "build_tag",
    "channel": "build_channel",
    "program_id": "program_id",
    "game_title": "game_title",
    "fault_access": "fault_access",
    "fault_error": "fault_error",
    "gpu_fault": "gpu_fault",
    "outcome": "outcome",
    "id": "id",
}
REPORT_MIN_FILTERS = {
    "min_images": "attachment_count",
    "min_errors": "log_errors",
    "min_criticals": "log_criticals",
    "min_warnings": "log_warnings",
    "min_nvn": "log_nvn_lines",
    "min_log_bytes": "log_bytes",
    "min_size": "size_bytes",
    "min_memory": "memory_gib",
    "min_available": "available_gib",
    "min_pagefile": "pagefile_gib",
    "min_threads": "thread_count",
}
REPORT_MAX_FILTERS = {
    "max_images": "attachment_count",
    "max_errors": "log_errors",
    "max_criticals": "log_criticals",
    "max_warnings": "log_warnings",
    "max_nvn": "log_nvn_lines",
    "max_log_bytes": "log_bytes",
    "max_size": "size_bytes",
    "max_memory": "memory_gib",
    "max_available": "available_gib",
    "max_pagefile": "pagefile_gib",
    "max_threads": "thread_count",
}
REPORT_BOOL_FILTERS = {
    "has_log": "log_bytes",
    "has_images": "attachment_count",
    "has_warnings": "log_warnings",
    "has_errors": "log_errors",
    "has_criticals": "log_criticals",
    "has_nvn": "log_nvn_lines",
    "has_assignee": "assignee",
    "has_messages": "message_count",
    "has_unread_messages": "unread_messages",
    "has_notes": "notes",
    "force_stopped": "force_stopped",
    "after_shutdown": "after_shutdown",
}
REPORT_SORT_FIELDS = {
    "id": "id",
    "received": "received_at",
    "kind": "kind",
    "status": "status",
    "assignee": "assignee",
    "notes": "notes",
    "notes_updated": "notes_updated_at",
    "build": "build_tag",
    "channel": "build_channel",
    "os": "os",
    "os_version": "os_version",
    "arch": "arch",
    "gpu": "gpu",
    "gpu_driver": "gpu_driver",
    "gpu_api": "gpu_api",
    "cpu": "cpu",
    "memory": "memory_gib",
    "available": "available_gib",
    "pagefile": "pagefile_gib",
    "gpu_fault": "gpu_fault",
    "threads": "thread_count",
    "game": "game_title",
    "game_id": "program_id",
    "state": "state",
    "description": "description",
    "images": "attachment_count",
    "warnings": "log_warnings",
    "errors": "log_errors",
    "criticals": "log_criticals",
    "nvn": "log_nvn_lines",
    "log": "log_bytes",
    "messages": "message_count",
    "unread": "unread_messages",
    "size": "size_bytes",
    "outcome": "outcome",
}
LOG_TYPES = ("all", "warning", "error", "critical", "nvn")
LOG_SORTS = {
    "time": "time",
    "oldest": "time",
    "newest": "newest",
    "latest": "newest",
    "type": "type",
}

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


def normalize_status(value, strict=True):
    if not isinstance(value, str):
        raise ValidationError("status must be a string")
    raw = value.strip()
    if raw in REPORT_STATUSES:
        return raw
    folded = raw.casefold()
    for key, label in REPORT_STATUS_LABELS.items():
        if folded in (key.casefold(), label.casefold()):
            return key
    normalized = re.sub(r"[^a-z0-9]+", "_", folded).strip("_")
    if normalized in REPORT_STATUSES:
        return normalized
    if strict:
        raise ValidationError("status is invalid")
    return ""


def normalize_assignee(value):
    if not isinstance(value, str):
        raise ValidationError("assignee must be a string")
    value = value.strip()
    if not value:
        return ""
    if not GITHUB_LOGIN_RE.fullmatch(value):
        raise ValidationError("assignee is invalid")
    return value


def resolve_assignee(value, identity):
    if isinstance(value, str) and value.strip() == "me":
        login = identity.get("login", "") if isinstance(identity, dict) else ""
        if login:
            return login
    return normalize_assignee(value)


def validate_message_body(value):
    if not isinstance(value, str):
        raise ValidationError("message body must be a string")
    if "\x00" in value:
        raise ValidationError("message body must be text")
    if len(value) > MAX_MESSAGE_CHARS or len(value.encode("utf-8")) > MAX_MESSAGE_BYTES:
        raise ValidationError("message is too long")
    if not value.strip():
        raise ValidationError("message must not be empty")
    return value


def validate_notes(value):
    if not isinstance(value, str):
        raise ValidationError("notes must be a string")
    if "\x00" in value:
        raise ValidationError("notes must be text")
    if len(value) > MAX_NOTES_CHARS or len(value.encode("utf-8")) > MAX_NOTES_BYTES:
        raise ValidationError("notes are too long")
    return value


def validate_report(report, max_log_bytes=524_288, max_attachment_bytes=2_097_152):
    if not isinstance(report, dict):
        raise ValidationError("report must be an object")
    required = set(SETTING_KEYS)
    allowed = required | {"log", "description", "attachments", "session",
                          "first_failure", "ipc", "gpu_breadcrumbs", "failed_api", "graphics"}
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
    policy_version = consent["version"]
    if (consent["granted"] is not True or type(policy_version) is not int
            or not (MIN_POLICY_VERSION <= policy_version <= POLICY_VERSION)):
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
    hardware_required = {"cpu", "memory_gib", "gpu", "gpu_driver", "gpu_api"}
    if policy_version >= 6:
        hardware_required.update({"available_gib", "pagefile_gib"})
    hardware_optional = {
        "available_gib", "pagefile_gib", "commit_used_gib", "commit_limit_gib",
    }
    if not isinstance(hardware, dict):
        raise ValidationError("hardware must be an object")
    if hardware_required - set(hardware.keys()):
        raise ValidationError("hardware has unexpected fields")
    if set(hardware.keys()) - hardware_required - hardware_optional:
        raise ValidationError("hardware has unexpected fields")
    require_string(hardware["cpu"], "hardware.cpu", SAFE_TEXT_RE, 100)
    if hardware["cpu"] != "other" and not SAFE_TEXT_RE.fullmatch(hardware["cpu"]):
        raise ValidationError("hardware.cpu is invalid")
    if type(hardware["memory_gib"]) is not int or hardware["memory_gib"] not in MEMORY_SIZES:
        raise ValidationError("hardware.memory_gib is invalid")
    for field in ("available_gib", "pagefile_gib"):
        if field not in hardware:
            continue
        value = hardware[field]
        if type(value) is not int or value < 0 or value > MAX_ROUNDED_GIB:
            raise ValidationError(f"hardware.{field} is invalid")
    for field in hardware_optional:
        if field in hardware:
            value = hardware[field]
            if type(value) is not int or value < 0 or value > MAX_ROUNDED_GIB:
                raise ValidationError(f"hardware.{field} is invalid")
    if hardware["gpu"]:
        require_string(hardware["gpu"], "hardware.gpu", SAFE_TEXT_RE, 100)
    if hardware["gpu_driver"]:
        require_string(hardware["gpu_driver"], "hardware.gpu_driver", VERSION_RE, 32)
    if hardware["gpu_api"] not in ("", "Vulkan", "OpenGL", "Null"):
        raise ValidationError("hardware.gpu_api is invalid")

    failure = report["failure"]
    failure_required = {"code", "where", "thread", "frames"}
    if policy_version >= 6:
        failure_required.update({"access", "error", "gpu_fault", "threads"})
    allowed_failure = failure_required | {"access", "error", "gpu_fault", "threads"}
    if kind == "freeze":
        allowed_failure.update({"elapsed_s", "still_s"})
    if not isinstance(failure, dict):
        raise ValidationError("failure must be an object")
    if failure_required - set(failure.keys()) or set(failure.keys()) - allowed_failure:
        raise ValidationError("failure has unexpected fields")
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
    access = failure.get("access", "")
    error = failure.get("error", "")
    require_string(access, "failure.access", None, 32)
    require_string(error, "failure.error", None, 32)
    if kind == "crash":
        if (access and access not in FAULT_ACCESS_VALUES) or (
                error and error not in FAULT_ERROR_VALUES):
            raise ValidationError("failure fault category is invalid")
        if policy_version >= 6 and (access not in FAULT_ACCESS_VALUES
                                    or error not in FAULT_ERROR_VALUES):
            raise ValidationError("failure fault category is invalid")
    elif access or error:
        raise ValidationError("failure fault category must be empty")
    gpu_fault = failure.get("gpu_fault", "")
    require_string(gpu_fault, "failure.gpu_fault", None, 32)
    if kind == "device_lost":
        if (policy_version >= 6 or gpu_fault) and gpu_fault not in GPU_FAULT_VALUES:
            raise ValidationError("failure.gpu_fault is invalid")
    elif gpu_fault:
        raise ValidationError("failure.gpu_fault must be empty")
    def validate_frames(frames, maximum, label):
        if not isinstance(frames, list) or len(frames) > maximum:
            raise ValidationError(f"{label}.frames is invalid")
        cleaned = []
        for frame in frames:
            require_keys(frame, ("module", "offset"), "frame")
            require_string(frame["module"], "frame.module", None, 32)
            if frame["module"] not in MODULE_NAMES:
                raise ValidationError("frame.module is invalid")
            offset = require_string(frame["offset"], "frame.offset", OFFSET_RE, 18)
            cleaned.append({"module": frame["module"], "offset": offset})
        return cleaned

    frames = failure["frames"]
    failure["frames"] = validate_frames(frames, MAX_FRAMES, "failure")
    threads = failure.get("threads", [])
    if not isinstance(threads, list) or len(threads) > MAX_THREAD_STACKS:
        raise ValidationError("failure.threads is invalid")
    cleaned_threads = []
    for group in threads:
        require_keys(group, ("thread", "frames"), "thread")
        require_string(group["thread"], "thread.thread", None, 32)
        if group["thread"] not in THREAD_NAMES:
            raise ValidationError("thread.thread is invalid")
        cleaned_threads.append({
            "thread": group["thread"],
            "frames": validate_frames(group["frames"], MAX_THREAD_FRAMES, "thread"),
        })
    failure["threads"] = cleaned_threads
    if kind != "freeze" and cleaned_threads:
        raise ValidationError("only freeze reports may have extra thread stacks")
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

    session = report.get("session")
    if session is not None:
        require_keys(session, ("id", "force_stopped", "after_shutdown", "events"), "session")
        require_string(session["id"], "session.id", re.compile(r"^0x[0-9a-f]{1,16}$"), 18)
        for field in ("force_stopped", "after_shutdown"):
            if type(session[field]) is not bool:
                raise ValidationError(f"session.{field} must be a boolean")
        events = session["events"]
        if not isinstance(events, list) or len(events) > 32:
            raise ValidationError("session.events is invalid")
        for item in events:
            require_keys(item, ("at_s", "event"), "session event")
            value = item["at_s"]
            if type(value) is not int or value < 0 or value > 86400:
                raise ValidationError("session event at_s is invalid")
            if item["event"] not in SESSION_EVENTS:
                raise ValidationError("session event is invalid")

    first = report.get("first_failure")
    if first is not None:
        if kind == "manual":
            raise ValidationError("manual reports may not have a first failure")
        require_keys(
            first,
            ("kind", "code", "where", "thread", "access", "error", "gpu_fault", "at_s"),
            "first_failure",
        )
        first_kind = first["kind"]
        if first_kind not in ("crash", "device_lost", "out_of_memory", "freeze",
                              "launch_failed"):
            raise ValidationError("first_failure.kind is invalid")
        first_code = require_string(first["code"], "first_failure.code", None, 32)
        if first_kind == "crash":
            if first_code not in CRASH_CODES and not HEX_CODE_RE.fullmatch(first_code):
                raise ValidationError("first_failure.code is invalid")
        elif first_code not in FAILURE_CODES[first_kind]:
            raise ValidationError("first_failure.code is invalid")
        require_string(first["where"], "first_failure.where", None, 64)
        if first["where"] and not SOURCE_RE.fullmatch(first["where"]):
            raise ValidationError("first_failure.where is invalid")
        require_string(first["thread"], "first_failure.thread", None, 32)
        if first["thread"] not in THREAD_NAMES:
            raise ValidationError("first_failure.thread is invalid")
        require_string(first["access"], "first_failure.access", None, 32)
        require_string(first["error"], "first_failure.error", None, 32)
        if first_kind == "crash":
            if (first["access"] not in FAULT_ACCESS_VALUES
                    or first["error"] not in FAULT_ERROR_VALUES):
                raise ValidationError("first_failure fault category is invalid")
        elif first["access"] or first["error"]:
            raise ValidationError("first_failure fault category must be empty")
        require_string(first["gpu_fault"], "first_failure.gpu_fault", None, 32)
        if first_kind == "device_lost":
            if first["gpu_fault"] not in GPU_FAULT_VALUES:
                raise ValidationError("first_failure.gpu_fault is invalid")
        elif first["gpu_fault"]:
            raise ValidationError("first_failure.gpu_fault must be empty")
        if type(first["at_s"]) is not int or first["at_s"] < 0 or first["at_s"] > 86400:
            raise ValidationError("first_failure.at_s is invalid")

    ipc = report.get("ipc")
    if ipc is not None:
        if kind == "manual":
            raise ValidationError("manual reports may not have IPC calls")
        if not isinstance(ipc, list) or len(ipc) > MAX_IPC_CALLS:
            raise ValidationError("ipc is invalid")
        for call in ipc:
            require_keys(call, ("at_s", "service", "command", "result", "function"),
                         "ipc call")
            if type(call["at_s"]) is not int or call["at_s"] < 0 or call["at_s"] > 86400:
                raise ValidationError("ipc call at_s is invalid")
            require_string(call["service"], "ipc call service", IPC_SERVICE_RE, 64)
            require_string(call["function"], "ipc call function", IPC_FUNCTION_RE, 96)
            if (type(call["command"]) is not int or call["command"] < 0
                    or call["command"] > 4_294_967_295):
                raise ValidationError("ipc call command is invalid")
            if (type(call["result"]) is not int or call["result"] < 0
                    or call["result"] > 4_294_967_295):
                raise ValidationError("ipc call result is invalid")

    breadcrumbs = report.get("gpu_breadcrumbs")
    if breadcrumbs is not None:
        if kind == "manual":
            raise ValidationError("manual reports may not have GPU breadcrumbs")
        if not isinstance(breadcrumbs, list) or len(breadcrumbs) > MAX_GPU_BREADCRUMBS:
            raise ValidationError("gpu_breadcrumbs is invalid")
        for item in breadcrumbs:
            require_keys(
                item,
                ("at_s", "kind", "api", "result", "hash", "size_bytes", "budget_bytes", "tick"),
                "GPU breadcrumb",
            )
            if type(item["at_s"]) is not int or item["at_s"] < 0 or item["at_s"] > 86400:
                raise ValidationError("GPU breadcrumb at_s is invalid")
            if item["kind"] not in GPU_BREADCRUMB_KINDS:
                raise ValidationError("GPU breadcrumb kind is invalid")
            require_string(item["api"], "GPU breadcrumb api",
                           re.compile(r"^[A-Za-z0-9_.\-]{1,64}$"), 64)
            require_string(item["result"], "GPU breadcrumb result",
                           re.compile(r"^[A-Za-z0-9_.\-]{1,64}$"), 64)
            require_string(item["hash"], "GPU breadcrumb hash", OFFSET_RE, 18)
            for field, maximum in (("size_bytes", 1 << 50), ("budget_bytes", 1 << 50),
                                   ("tick", 1 << 62)):
                value = item[field]
                if type(value) is not int or value < 0 or value > maximum:
                    raise ValidationError(f"GPU breadcrumb {field} is invalid")

    failed_api = report.get("failed_api")
    if failed_api is not None:
        if kind == "manual":
            raise ValidationError("manual reports may not have a failed API")
        require_keys(failed_api, ("api", "result", "allocation_bytes"), "failed_api")
        require_string(failed_api["api"], "failed_api.api",
                       re.compile(r"^[A-Za-z0-9_.\-]{1,64}$"), 64)
        require_string(failed_api["result"], "failed_api.result",
                       re.compile(r"^[A-Za-z0-9_.\-]{1,64}$"), 64)
        value = failed_api["allocation_bytes"]
        if type(value) is not int or value < 0 or value > (1 << 50):
            raise ValidationError("failed_api.allocation_bytes is invalid")

    graphics = report.get("graphics")
    if graphics is not None:
        if not isinstance(graphics, dict):
            raise ValidationError("graphics is invalid")
        for key, value in graphics.items():
            if key not in GRAPHICS_SETTING_NAMES:
                raise ValidationError("graphic setting is not allowed")
            if not isinstance(value, (bool, int)) or isinstance(value, float):
                raise ValidationError("graphic setting value must be boolean or integer")
            if type(value) is int and (value < -2_147_483_648 or value > 4_294_967_295):
                raise ValidationError("graphic setting integer is out of range")

    description = report.get("description")
    attachments = report.get("attachments")
    if description is not None:
        require_string(description, "description", None, 4000)
        if "\x00" in description:
            raise ValidationError("description must be text")
    if attachments is not None:
        if kind != "manual":
            raise ValidationError("only manual reports may have attachments")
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


def log_line_level(line):
    match = LOG_LEVEL_RE.match(line)
    return match.group("level") if match is not None else ""


def analyze_log(log):
    lines = log.splitlines() if isinstance(log, str) and log else []
    counts = {
        "bytes": len(log.encode("utf-8")) if isinstance(log, str) else 0,
        "warnings": 0,
        "errors": 0,
        "criticals": 0,
        "nvn_lines": 0,
    }
    findings = []
    for number, line in enumerate(lines, 1):
        if "nvn" in line.casefold():
            counts["nvn_lines"] += 1
        level = log_line_level(line)
        if level == "Warning":
            counts["warnings"] += 1
            findings.append((number, level, line))
        elif level == "Error":
            counts["errors"] += 1
            findings.append((number, level, line))
        elif level == "Critical":
            counts["criticals"] += 1
            findings.append((number, level, line))
    return counts, findings, lines


def normalize_log_options(query):
    log_type = query.get("log_type", ["all"])[0].strip().lower()
    if log_type not in LOG_TYPES:
        log_type = "all"
    raw_sort = query.get("log_sort", ["time"])[0].strip().lower()
    return log_type, LOG_SORTS.get(raw_sort, "time")


def select_log_lines(log_lines, log_type, log_sort):
    entries = []
    for number, line in enumerate(log_lines, 1):
        level = log_line_level(line)
        is_nvn = "nvn" in line.casefold()
        if log_type == "warning" and level != "Warning":
            continue
        if log_type == "error" and level != "Error":
            continue
        if log_type == "critical" and level != "Critical":
            continue
        if log_type == "nvn" and not is_nvn:
            continue
        entries.append((number, line, level))
    if log_sort == "newest":
        entries.reverse()
    elif log_sort == "type":
        order = {"Critical": 0, "Error": 1, "Warning": 2, "Info": 3, "Debug": 4,
                 "Trace": 5}
        entries.sort(key=lambda entry: order.get(entry[2], 6))
    return entries


def query_optional_bool(query, name):
    raw = query.get(name, [""])[0].strip().lower()
    if raw in ("1", "true", "yes", "on"):
        return True
    if raw in ("0", "false", "no", "off"):
        return False
    return None


def parse_time_bound(raw, end_of_day=False):
    raw = raw.strip()
    if not raw:
        return None
    try:
        if re.fullmatch(r"\d{4}-\d{2}-\d{2}", raw):
            day = dt.date.fromisoformat(raw)
            moment = dt.datetime(day.year, day.month, day.day, tzinfo=dt.UTC)
            if end_of_day:
                moment += dt.timedelta(days=1)
            return moment.timestamp()
        text = raw[:-1] + "+00:00" if raw.endswith(("Z", "z")) else raw
        moment = dt.datetime.fromisoformat(text)
        if moment.tzinfo is None:
            moment = moment.replace(tzinfo=dt.UTC)
        return moment.timestamp()
    except ValueError:
        return None


def attachment_metadata(attachment):
    metadata = {key: value for key, value in attachment.items() if key != "data_base64"}
    data = attachment.get("data_base64")
    if isinstance(data, str):
        try:
            metadata["bytes"] = len(base64.b64decode(data, validate=True))
        except Exception:
            metadata["bytes"] = 0
    return metadata


def log_metrics(counts, total_lines):
    return {
        "bytes": counts["bytes"],
        "total_lines": total_lines,
        "warnings": counts["warnings"],
        "errors": counts["errors"],
        "criticals": counts["criticals"],
        "nvn_lines": counts["nvn_lines"],
    }


def format_message(message, public=False):
    view = {
        "id": message["id"],
        "author": message["author"],
        "author_login": message["author_login"] if message["author"] == "maintainer" else "",
        "body": message["body"],
        "created_at": dt.datetime.fromtimestamp(message["created_at"], tz=dt.UTC).isoformat(),
    }
    if public:
        view["read"] = (
            bool(message["read_by_sender"]) if message["author"] == "maintainer" else True
        )
    else:
        view["read_by_sender"] = bool(message["read_by_sender"])
        view["read_by_maintainer"] = bool(message["read_by_maintainer"])
    return view
