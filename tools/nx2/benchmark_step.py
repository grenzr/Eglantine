#!/usr/bin/env python3

# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

"""Inspect or drive an emulator held open by benchmark.py --hold."""

import argparse
import json
import os
from pathlib import Path
import signal
import subprocess
import sys
import time

sys.path.insert(0, str(Path(__file__).resolve().parent))
from debug_mcp import BUTTONS, Emulator, EmulatorError
import benchmark
import benchmark_mkw as mkw


def load_hold(path):
    path = Path(path)
    if path.is_dir():
        path = path / "hold.json"
    data = json.loads(path.read_text())
    missing = [key for key in ("address", "pid", "manifest", "case") if key not in data]
    if missing:
        raise ValueError(f"hold file is missing {', '.join(missing)}: {path}")
    return data, path.parent


def load_case(hold):
    manifest = Path(hold["manifest"]).resolve()
    suite, cases, _variants = benchmark.load_suite(
        manifest, [hold["case"]], None, include_disabled=True)
    if hold["case"] not in cases:
        raise ValueError(f"case {hold['case']!r} is not in {manifest}")
    return manifest, suite, cases, cases[hold["case"]]


def parse_stages(spec, count):
    if count <= 0:
        raise ValueError("the held case has no boot stages")
    text = spec.strip()
    try:
        if ":" in text:
            start_text, _, end_text = text.partition(":")
            if ":" in end_text or not start_text:
                raise ValueError
            start = int(start_text)
            end = int(end_text) if end_text else count - 1
        else:
            start = end = int(text)
    except ValueError:
        raise ValueError(f"invalid --stages {spec!r}; use A:B, N or N:") from None
    if start < 0 or end >= count or start > end:
        raise ValueError(f"--stages {spec!r} is out of range; the held case has stages 0..{count - 1}")
    return list(range(start, end + 1))


def parse_buttons(text):
    buttons = [item.strip() for item in text.split(",") if item.strip()]
    if not buttons:
        raise ValueError("--press needs at least one button")
    unknown = [button for button in buttons if button not in BUTTONS]
    if unknown:
        raise ValueError(f"unknown button(s): {', '.join(unknown)}; available: {', '.join(BUTTONS)}")
    return buttons


def process_alive(pid):
    try:
        stat = Path(f"/proc/{pid}/stat").read_text()
    except (FileNotFoundError, ProcessLookupError, PermissionError):
        return False
    try:
        state = stat.rsplit(")", 1)[1].split()[0]
    except IndexError:
        return True
    return state != "Z"


def stop_held(pid):
    if type(pid) is not int or pid <= 0:
        raise ValueError(f"invalid held benchmark PID: {pid!r}")
    try:
        raw = Path(f"/proc/{pid}/cmdline").read_bytes()
    except (FileNotFoundError, ProcessLookupError, PermissionError) as error:
        raise RuntimeError(f"held benchmark process {pid} is not running") from error
    fields = raw.split(b"\0")
    if not (any(b"benchmark.py" in field for field in fields)
            and any(b"--hold" in field for field in fields)):
        raise RuntimeError(f"refusing to stop PID {pid}: it is not a held benchmark.py")
    try:
        os.kill(pid, signal.SIGTERM)
    except ProcessLookupError as error:
        raise RuntimeError(f"held benchmark process {pid} is not running") from error
    deadline = time.monotonic() + 20
    while time.monotonic() < deadline:
        if not process_alive(pid):
            return
        time.sleep(0.1)
    raise RuntimeError(f"held benchmark process {pid} did not exit within 20 s")


def ensure_alive(client):
    try:
        return client.call("status", {"fps_window_ms": 0}, 3)
    except EmulatorError as error:
        raise RuntimeError(f"the held game is gone ({error})") from error


def file_stamp(path):
    try:
        stat = path.stat()
    except OSError:
        return None
    return (stat.st_mtime_ns, stat.st_size)


def save_failure(client, hold_dir, before=None):
    path = hold_dir / "checkpoint-failed.png"
    try:
        if path.is_file() and path.stat().st_size and file_stamp(path) != before:
            return
        path.write_bytes(benchmark.screenshot(client, 720))
    except (EmulatorError, OSError, subprocess.SubprocessError):
        pass


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("hold", type=Path, help="hold directory or its hold.json")
    parser.add_argument("--list", action="store_true", help="print numbered boot stages")
    parser.add_argument("--stages", metavar="A:B|N|N:", help="run boot stages with inclusive indexes")
    parser.add_argument("--press", metavar="BUTTON[,BUTTON]", help="press one or more buttons")
    parser.add_argument("--frames", type=int, default=6, help="frames per press (default: 6)")
    parser.add_argument("--shot", type=Path, metavar="FILE.png", help="save a 720p screenshot")
    parser.add_argument("--stop", action="store_true", help="SIGTERM the held benchmark.py")
    args = parser.parse_args(argv)
    try:
        hold, hold_dir = load_hold(args.hold)
        manifest = suite = cases = case = stages = None
        if args.list or args.stages is not None:
            manifest, suite, cases, case = load_case(hold)
            stages = case.get("boot", [])
        if args.list:
            for index, stage in enumerate(stages):
                print(f"{index}: {json.dumps(stage, sort_keys=True)}", flush=True)
        needs_client = args.press is not None or args.stages is not None or args.shot is not None
        if needs_client:
            buttons = parse_buttons(args.press) if args.press is not None else None
            if args.frames < 1:
                raise ValueError("--frames must be positive")
            indexes = parse_stages(args.stages, len(stages)) if args.stages is not None else None
            stage_args = None
            if indexes is not None:
                course_map = benchmark.course_map_path(manifest, suite, {hold["case"]: case})
                stage_args = argparse.Namespace(course_map=course_map)
            client = Emulator(hold["address"])
            try:
                ensure_alive(client)
                if buttons is not None:
                    mkw.press(client, buttons, args.frames)
                if indexes is not None:
                    deadline = time.monotonic() + 3600
                    for index in indexes:
                        started = time.monotonic()
                        before = file_stamp(hold_dir / "checkpoint-failed.png")
                        try:
                            benchmark.run_stage(client, None, stages[index], deadline, hold_dir,
                                                stage_args)
                        except Exception as error:
                            elapsed = time.monotonic() - started
                            save_failure(client, hold_dir, before)
                            print(f"stage {index}: failed after {elapsed:.1f} s: {error}", flush=True)
                            return 1
                        elapsed = time.monotonic() - started
                        print(f"stage {index}: ok ({elapsed:.1f} s)", flush=True)
                if args.shot is not None:
                    args.shot.parent.mkdir(parents=True, exist_ok=True)
                    args.shot.write_bytes(benchmark.screenshot(client, 720))
                    print(f"wrote {args.shot}", flush=True)
            finally:
                client.close()
        if args.stop:
            stop_held(hold["pid"])
            print(f"stopped held benchmark.py (PID {hold['pid']})", flush=True)
        if not (args.list or needs_client or args.stop):
            raise ValueError("choose an action: --list, --stages, --press, --shot or --stop")
        return 0
    except (OSError, RuntimeError, ValueError, KeyError, json.JSONDecodeError,
            EmulatorError, subprocess.SubprocessError) as error:
        print(f"benchmark_step: {error}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())
