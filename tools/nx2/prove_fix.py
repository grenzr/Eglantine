#!/usr/bin/env python3

# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

"""Prove that a fix removes a bug: show the bug without the fix, then its absence with it.

    prove_fix.py run <proof.json> --output <new dir> [--broken-binary <path>] [--fixed-binary <path>]
    prove_fix.py observe <proof.json> --side broken|fixed --gpu <name> --driver <version> --output <dir>
    prove_fix.py calibrate <proof.json> --broken <image>... --good <image>...
    prove_fix.py report <dir>...

`run` boots both sides itself, interleaved. `observe` judges a game somebody else is running, on any
system, and adds one run per call to the same folder. `report` puts the results of several machines
in one table.
"""

import argparse
import base64
import hashlib
import json
from math import comb
import os
from pathlib import Path
import platform
import re
import statistics
import subprocess
import sys
import tempfile
import time

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import debug_mcp

Emulator = debug_mcp.Emulator
EmulatorError = debug_mcp.EmulatorError

ROOT = HERE.parents[1]
IMAGE_METRICS = ("dark", "stripes", "seam", "flicker", "jump", "difference")
SEQUENCE_METRICS = ("flicker", "jump")
METRICS = (*IMAGE_METRICS, "fps", "stops", "boot_seconds")
SIDES = ("broken", "fixed")
LIMIT = 0.05
SIDE_EFFECT = {"dark": 0.15, "stripes": 0.1, "flicker": 0.05}
FPS_LOSS = 0.05


def require(condition, message):
    if not condition:
        raise ValueError(message)


def load_proof(path, need_reference=True):
    proof = json.loads(path.read_text(encoding="utf-8"))
    require(isinstance(proof, dict) and proof.keys() == {"bug", "case", "detector", "sides"},
            "a proof has exactly: bug, case, detector, sides")
    require(isinstance(proof["bug"], str) and proof["bug"].strip(), "bug must describe the symptom")
    require(isinstance(proof["sides"], dict) and proof["sides"].keys() == set(SIDES),
            "sides needs broken and fixed")
    detector = proof["detector"]
    require(isinstance(detector, dict) and detector.get("metric") in METRICS,
            f"detector.metric must be one of {', '.join(METRICS)}")
    metric = detector["metric"]
    allowed = {"stops": {"metric"}, "fps": {"metric", "below"},
               "boot_seconds": {"metric", "above"}}.get(
        metric, {"metric", "above", "frames", "capture", "region", "reference"})
    require(detector.keys() <= allowed, f"{metric} accepts only {', '.join(sorted(allowed))}")
    for key in allowed & {"above", "below"}:
        require(type(detector.get(key)) in (int, float), f"{metric} needs a number in {key}")
    require(type(detector.get("frames", 1)) is int and detector.get("frames", 1) >= 1,
            "frames must be a positive integer")
    frames = detector.get("frames", 1)
    require(type(detector.get("capture", frames)) is int and detector.get("capture", frames) >= frames,
            "capture must be an integer of at least frames")
    require(metric != "difference" or detector.get("reference"), "difference needs a reference image")
    if "reference" in detector:
        reference = (path.parent / Path(os.path.expandvars(detector["reference"])).expanduser()).resolve()
        require(reference.is_file() or not need_reference, f"missing reference image: {reference}")
        detector["reference"] = str(reference)
    return proof


def measure_images(tool, detector, images):
    command = [str(tool)]
    if "region" in detector:
        command += ["--region", ",".join(str(value) for value in detector["region"])]
    if "reference" in detector:
        command += ["--reference", detector["reference"]]
    result = subprocess.run([*command, *map(str, images)], capture_output=True, text=True, check=False)
    require(result.returncode == 0, f"frame-check failed: {result.stderr.strip()}")
    header, *rows = [line.split("\t") for line in result.stdout.splitlines()]
    return [{name: (value if name == "path" else None if value == "-" else float(value))
             for name, value in zip(header, row)} for row in rows]


def judge(detector, frames, fps, boot_seconds=None):
    """(whether the bug showed, the number that decides it)."""
    metric = detector["metric"]
    if metric == "stops":
        return False, 0
    if metric == "fps":
        require(fps is not None, "the run has no frame rate")
        return fps < detector["below"], fps
    if metric == "boot_seconds":
        require(boot_seconds is not None, "the run has no boot time")
        return boot_seconds > detector["above"], boot_seconds
    needed = detector.get("frames", 1)
    values = sorted((frame[metric] for frame in frames), reverse=True)
    require(len(values) >= max(needed, 3 if metric in SEQUENCE_METRICS else 1),
            f"only {len(values)} frames were captured")
    return values[needed - 1] > detector["above"], values[needed - 1]


def chance(broken_hits, broken_runs, fixed_hits, fixed_runs):
    """One-sided Fisher test: how often luck alone splits the runs at least this well."""
    hits, runs = broken_hits + fixed_hits, broken_runs + fixed_runs
    if not broken_runs or not fixed_runs:
        return 1.0
    return sum(comb(broken_runs, count) * comb(fixed_runs, hits - count)
               for count in range(broken_hits, min(hits, broken_runs) + 1)
               if hits - count <= fixed_runs) / comb(runs, hits)


def runs_needed(broken_hits, broken_runs):
    for runs in range(broken_runs, 201):
        if chance(round(broken_hits / broken_runs * runs), runs, 0, runs) <= LIMIT:
            return runs
    return None


def decide(runs):
    """(verdict, reason) from the runs of both sides."""
    valid = {side: [run for run in runs if run["side"] == side and run["valid"]] for side in SIDES}
    hits = {side: sum(run["bug"] for run in valid[side]) for side in SIDES}
    count = {side: len(valid[side]) for side in SIDES}
    seen = (f"bug in {hits['broken']} of {count['broken']} runs without the fix, "
            f"{hits['fixed']} of {count['fixed']} with it")
    lost = {side: sum(run["side"] == side and not run["valid"] for run in runs) for side in SIDES}
    for side in SIDES:
        identities = {json.dumps(run["identity"], sort_keys=True) for run in valid[side]}
        if len(identities) > 1:
            return "inconclusive", f"{seen}; the {side} runs did not all use the same build and settings"
    if count["broken"] and count["fixed"] and \
            valid["broken"][0]["identity"] == valid["fixed"][0]["identity"]:
        return "inconclusive", f"{seen}; both sides are the same build with the same settings"
    if len({json.dumps(run["machine"], sort_keys=True) for side in SIDES for run in valid[side]}) > 1:
        return "inconclusive", f"{seen}; the runs come from different machines, keep one folder each"
    if not count["broken"]:
        return "inconclusive", f"{seen}; no valid run without the fix"
    if not hits["broken"]:
        return "not reproduced", f"{seen}; this says nothing about the fix"
    if hits["fixed"]:
        return "refuted", f"{seen}; the bug still happens with the fix"
    if not count["fixed"]:
        return "inconclusive", f"{seen}; no valid run with the fix"
    if lost["fixed"]:
        return "inconclusive", f"{seen}; {lost['fixed']} run(s) with the fix did not finish"
    luck = chance(hits["broken"], count["broken"], 0, count["fixed"])
    if luck > LIMIT:
        needed = runs_needed(hits["broken"], count["broken"])
        return "inconclusive", (f"{seen}; luck alone gives this {luck:.0%} of the time, "
                                f"use about {needed or 'over 200'} runs per side")
    return "proven", f"{seen}; luck alone gives this {luck:.1%} of the time"


def side_effects(detector, runs):
    valid = {side: [run for run in runs if run["side"] == side and run["valid"]] for side in SIDES}
    found = []
    for metric, alarm in SIDE_EFFECT.items():
        if metric == detector["metric"]:
            continue
        worst = {side: max((run["worst"].get(metric) or 0 for run in valid[side]), default=0)
                 for side in SIDES}
        if worst["fixed"] > alarm and worst["fixed"] > 1.5 * worst["broken"]:
            found.append(f"{metric} rose from {worst['broken']:.3f} to {worst['fixed']:.3f}")
    rates = {side: [run["fps"] for run in valid[side] if run["fps"]] for side in SIDES}
    if rates["broken"] and rates["fixed"]:
        before, after = statistics.median(rates["broken"]), statistics.median(rates["fixed"])
        if after < before * (1 - FPS_LOSS):
            found.append(f"frame rate fell from {before:.1f} to {after:.1f}")
    return found


def read_results(folder):
    path = folder / "results.json"
    return json.loads(path.read_text(encoding="utf-8")) if path.is_file() else None


def save_results(folder, proof, runs):
    verdict, reason = decide(runs)
    results = {"bug": proof["bug"], "detector": {key: value for key, value in proof["detector"].items()
                                                 if key != "reference"},
               "verdict": verdict, "reason": reason,
               "side_effects": side_effects(proof["detector"], runs), "runs": runs}
    allowed = [run["allow_changes"] for run in runs if run.get("allow_changes")]
    if allowed:
        results["allow_changes"] = allowed[-1] if len(set(allowed)) == 1 else allowed
    if "reference" in proof["detector"]:
        results["detector"]["reference_sha256"] = digest(Path(proof["detector"]["reference"]))
    temporary = folder / "results.tmp"
    temporary.write_text(json.dumps(results, indent=2) + "\n", encoding="utf-8")
    temporary.replace(folder / "results.json")
    return results


def shown(value):
    return "none" if value is None else f"{value:.4g}"


def print_results(results):
    print(f"{results['verdict'].upper()}: {results['reason']}")
    for effect in results["side_effects"]:
        print(f"  check: {effect}")


def digest(path):
    value = hashlib.sha256()
    with path.open("rb") as stream:
        while block := stream.read(1 << 20):
            value.update(block)
    return value.hexdigest()[:16]


def local_cpu():
    info = Path("/proc/cpuinfo")
    match = re.search(r"model name\s*: (.+)", info.read_text()) if info.is_file() else None
    return match[1].strip() if match else platform.processor() or "unknown"


def machine_of(text):
    text = re.sub(r"\x1b\[[0-9;]*m", "", text)
    machine = {"os": f"{platform.system()} {platform.release()}"}
    for name, label in (("gpu", "Device"), ("driver", "Driver")):
        match = re.search(rf"Report: {label}: (.+)", text)
        machine[name] = match[1].strip() if match else "unknown"
    match = re.search(r"Host CPU: ([^|\n]+)", text)
    machine["cpu"] = match[1].strip() if match else local_cpu()
    return machine


def new_run(side, identity):
    return {"side": side, "valid": False, "bug": False, "value": None, "fps": None, "worst": {},
            "worst_frame": None, "identity": identity, "machine": {}, "error": None}


def finish_run(run, detector, tool, images, fps, out):
    frames = measure_images(tool, detector, images) if images else []
    run["fps"] = fps
    run["worst"] = {metric: max(frame[metric] for frame in frames) for metric in IMAGE_METRICS
                    if frames and frames[0][metric] is not None}
    run["bug"], run["value"] = judge(detector, frames, fps, run.get("boot_seconds"))
    run["valid"] = True
    if frames:
        metric = detector["metric"] if detector["metric"] in IMAGE_METRICS else "flicker"
        worst = Path(max(frames, key=lambda frame: frame[metric])["path"])
        kept = out / "worst.png"
        if worst.suffix == ".tga":
            from lab_ctl import save_png
            save_png(str(worst), str(kept))
        else:
            kept.write_bytes(worst.read_bytes())
        run["worst_frame"] = str(kept)


def watch_rate(replay, client, steps, below, out):
    """Play the input and return the lowest rate held for two samples in a row; stops once the bug shows."""
    parts, rates = [[]], []
    for step in steps:
        if sum(each["frames"] for each in parts[-1]) >= 120:
            parts.append([])
        parts[-1].append(step)
    while parts or len(rates) < 2:
        if parts:
            part = parts.pop(0)
            try:
                replay(client, part, max(10, sum(step["frames"] for step in part) / 15))
            except EmulatorError as error:
                print(f"  input stalled: {error}", flush=True)
        rates.append(client.call("status", {"fps_window_ms": 1000}, 15)["fps"])
        if len(rates) > 1 and max(rates[-2:]) < below:
            break
    try:
        shot = client.call("screenshot", {"height": 720, "timeout_s": 30}, 40)["png_base64"]
        (out / "worst.png").write_bytes(base64.b64decode(shot))
    except EmulatorError as error:
        print(f"  no screenshot: {error}", flush=True)
    return min(max(pair) for pair in zip(rates, rates[1:]))


def futile(runs, planned):
    """Why more runs cannot change the outcome, or None."""
    for side in SIDES:
        tried = [run for run in runs if run["side"] == side]
        if tried and not any(run["valid"] for run in tried):
            return f"the {side} side never reached a measurement: {tried[-1]['error']}"
    hits = {side: sum(run["bug"] for run in runs if run["side"] == side) for side in SIDES}
    if hits["broken"] and hits["fixed"]:
        return "the bug already happened with the fix"
    silent = sum(run["side"] == "broken" and run["valid"] for run in runs)
    if not hits["broken"] and silent >= max(3, (planned + 1) // 2):
        return f"{silent} runs without the fix never showed the bug; find a better trigger first"
    return None


def knobs_in(config):
    if config is None:
        return 0
    match = re.search(r"^debug_knobs=(\d+)", config.read_text(encoding="utf-8-sig"), re.MULTILINE)
    return int(match[1]) if match else 0


def capture_burst(benchmark, client, folder, count, steps, deadline):
    before, started = client.call("status", {"fps_window_ms": 0}, 10)["presents"], time.monotonic()
    (folder / "burst").write_text(str(count))
    try:
        benchmark.replay(client, steps, benchmark.remaining(deadline, 60))
    except EmulatorError:
        if client.call("status", {"fps_window_ms": 0}, 10)["presents"] == before:
            raise
    elapsed = time.monotonic() - started
    fps = (client.call("status", {"fps_window_ms": 0}, 10)["presents"] - before) / elapsed
    until = min(deadline, time.monotonic() + 20)
    images = []
    while time.monotonic() < until:
        images = sorted(folder.glob("nx2-frame-*.tga"))
        if len(images) >= count:
            break
        time.sleep(0.25)
    time.sleep(0.5)
    return images, fps


def memory_dir(fallback):
    """Uncompressed frames go to memory: on disk they stall the whole PC."""
    shared = Path("/dev/shm")
    return shared if os.access(shared, os.W_OK) else fallback


def boot_side(benchmark, args, proof, seed, side, out, cache):
    variant = proof["sides"][side]
    detector = proof["detector"]
    binary = getattr(args, f"{side}_binary")
    run = new_run(side, {"binary": digest(binary), "settings": variant})
    reached = []
    with tempfile.TemporaryDirectory(prefix="eglantine-frames-", dir=memory_dir(args.scratch_dir)) as frames:
        folder = Path(frames)
        images, rate = [], []

        class Capture:
            @staticmethod
            def background_environment(_out):
                return {"EDEN_NX2_HIDE_WINDOW": "1", "EDEN_NX2_FRAME_CAPTURE": str(folder),
                        "EDEN_NX2_FRAME_CAPTURE_AT": str(2**32 - 1)}

        def measure(_module, client, _pid, _out, case, _name, _variant, _args, deadline, _metadata):
            status = client.call("status", {"fps_window_ms": 0}, 3)
            benchmark.verify_gpu(status, case, variant)
            run["boot_seconds"] = status["uptime_s"]
            reached.append(True)
            if detector["metric"] == "fps":
                rate.append(watch_rate(benchmark.replay, client, case["measure"], detector["below"], out))
                run["worst_frame"] = str(out / "worst.png")
                return
            captured, fps = capture_burst(benchmark, client, folder, args.frames, case["measure"], deadline)
            images.extend(captured)
            rate.append(fps)

        unlocked = detector["metric"] == "fps"
        trial = argparse.Namespace(**{**vars(args), "binary": binary, "background": True,
                                      "capped": not unlocked,
                                      "frame_limit": "unlocked" if unlocked else "capped"})
        try:
            benchmark.run_trial(trial, Capture, seed, proof["case"], side, variant, out, {}, cache,
                                measure=measure)
            finish_run(run, detector, args.frame_check, images, rate[0], out)
        except (EmulatorError, OSError, RuntimeError, ValueError, subprocess.SubprocessError) as error:
            run["error"] = str(error)
            if reached and detector["metric"] == "stops":
                run.update(valid=True, bug=True, value=1)
    log = out / "emulator.log"
    if log.is_file():
        run["machine"] = machine_of(log.read_text(encoding="utf-8", errors="replace"))
    return run


def seed_shader_caches(cache_root, shader_cache, copy_tree):
    for side in SIDES:
        copy_tree(shader_cache, cache_root / side / "eglantine" / "shader")


def seed_scarletnx_profile(cache, profile, program_id):
    import shutil

    directory = cache / "eglantine" / "scarletnx-sail"
    directory.mkdir(parents=True, exist_ok=True)
    target = directory / f"aot-profile-v2-{program_id.lower()}.txt"
    shutil.copyfile(profile, target)


def command_run(args):
    require(sys.platform == "linux", "run needs Linux; use observe on this system")
    import fcntl
    import shutil
    import benchmark
    import benchmark_capture

    proof = load_proof(args.proof)
    case = proof["case"]
    capture = proof["detector"].get("capture", 40)
    args.frames = args.frames or capture
    require(args.frames >= proof["detector"].get("capture", 1),
            f"this bug needs at least {capture} frames per run to show")
    benchmark.validate_case(case)
    require("save" not in case and "input_file" not in case, "a proof case starts from the local save")
    require(not any("wait_manual" in stage for stage in case.get("boot", [])),
            "a proof case cannot wait for a person; use observe")
    config = Path(os.environ.get("XDG_CONFIG_HOME") or Path.home() / ".config") / "eglantine/qt-config.ini"
    args.config = args.config or (config if config.is_file() else None)
    knobs = knobs_in(args.config)
    for side in SIDES:
        settings = proof["sides"][side].setdefault("ini", {}).setdefault("Debugging", {})
        if knobs and "debug_knobs" not in settings:
            print(f"{side}: ignoring debug_knobs={knobs} from your settings, using the default 0", flush=True)
        settings.setdefault("debug_knobs", 0)
        benchmark.validate_variant(proof["sides"][side])
        binary = getattr(args, f"{side}_binary") or args.binary
        require(binary.is_file() and os.access(binary, os.X_OK), f"missing executable: {binary}")
        setattr(args, f"{side}_binary", binary.resolve())
    require(args.broken_binary != args.fixed_binary
            and digest(args.broken_binary) != digest(args.fixed_binary)
            or proof["sides"]["broken"] != proof["sides"]["fixed"],
            "both sides are the same build with the same settings: pass --broken-binary built "
            "without the fix, or give the sides different env or ini")
    game = benchmark.source_path(args.games_dir or args.proof.parent, case["game"])
    require(game.exists(), f"missing game: {game}")
    if args.shader_cache_seed:
        require(args.shader_cache_seed.is_dir(), "--shader-cache-seed must be a shader directory")
    if args.scarletnx_profile_seed:
        require(args.scarletnx_profile_seed.is_file(), "--scarletnx-profile-seed must be a file")
    case["game"] = str(game)
    case.setdefault("measure", [{"frames": max(120, args.frames * 3)}])
    require(args.frame_check.is_file(), f"build it first: ninja -C build frame-check ({args.frame_check})")
    data = args.data_dir or Path(os.environ.get("XDG_DATA_HOME") or Path.home() / ".local/share") / "eglantine"
    args.resolution = None
    args.ignored_pids = set(args.ignore_pid)
    args.output.mkdir(parents=True, exist_ok=False)
    args.output = args.output.resolve()

    lock_path = Path(os.environ.get("XDG_RUNTIME_DIR") or tempfile.gettempdir())
    runs = []
    with (lock_path / f"eglantine-benchmark-{os.getuid()}.lock").open("a") as lock, \
            tempfile.TemporaryDirectory(prefix="eglantine-proof-", dir=args.scratch_dir) as temporary:
        try:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError as error:
            raise RuntimeError("another benchmark or proof is already running") from error
        benchmark.check_idle(args.fixed_binary, args.ignored_pids)
        work = Path(temporary)
        if args.config:
            args.config = Path(shutil.copyfile(args.config, work / "base.ini"))
        for directory in ("keys", "nand", "sdmc"):
            if (data / directory).is_dir():
                benchmark.copy_tree(data / directory, work / "seed" / directory)
        profile_seed = None
        if args.scarletnx_profile_seed:
            profile_seed = Path(shutil.copyfile(args.scarletnx_profile_seed, work / "scarletnx-profile-seed"))
        elif args.shader_cache_seed:
            seed_shader_caches(work / "caches", args.shader_cache_seed, benchmark.copy_tree)
        started, stopped = time.monotonic(), None
        for repetition in range(args.runs):
            if stopped:
                break
            order = SIDES if repetition % 2 == 0 else tuple(reversed(SIDES))
            for side in order:
                available = int(re.search(r"MemAvailable:\s+(\d+)", Path("/proc/meminfo").read_text())[1])
                require(available >= args.min_free_gib << 20,
                        f"only {available >> 20} GiB of memory is free; close something first")
                out = args.output / f"{repetition + 1:02d}-{side}"
                out.mkdir()
                cache = work / "caches" / side
                if profile_seed:
                    cache = work / "caches" / f"{repetition}-{side}"
                    seed_scarletnx_profile(cache, profile_seed, case["program_id"])
                    if args.shader_cache_seed:
                        benchmark.copy_tree(args.shader_cache_seed, cache / "eglantine" / "shader")
                run = boot_side(benchmark, args, proof, work / "seed", side, out, cache)
                if profile_seed:
                    run["identity"]["scarletnx_profile_sha256_prefix"] = digest(profile_seed)
                runs.append(run)
                results = save_results(args.output, proof, runs)
                stopped = futile(runs, args.runs)
                state = ("bug" if run["bug"] else "clean") if run["valid"] else f"failed: {run['error']}"
                rate = "" if run["fps"] is None else f", {run['fps']:.1f} fps"
                print(f"{out.name}: {state} ({proof['detector']['metric']}={shown(run['value'])}{rate})", flush=True)
                if stopped:
                    print(f"stopped early: {stopped}", flush=True)
                    break
                if len(runs) == 1:
                    each = time.monotonic() - started
                    print(f"about {each * (2 * args.runs - 1) / 60:.0f} minutes left at most", flush=True)
    print_results(results)
    return 0 if results["verdict"] == "proven" else 1


def describe_ledger(entries):
    parts = []
    for entry in entries:
        mark = " (uncertain)" if entry.get("uncertain") else ""
        changed = json.dumps(entry.get("changed"), sort_keys=True)
        parts.append(f"{entry.get('tool')}{mark} {changed}")
    return "; ".join(parts)


def command_observe(args):
    proof = load_proof(args.proof)
    metric = proof["detector"]["metric"]
    require(metric != "stops", "observe cannot tell a crash from a closed game; use run")
    require(metric != "boot_seconds", "observe cannot time arrival at the boot scene; use run")
    require(metric != "jump", "observe takes screenshots too far apart to see a jump; use run")
    client = Emulator(args.server)
    status = client.call("status", {"fps_window_ms": 1000}, 10)
    expected = proof["case"]["program_id"].upper()
    require(status.get("program_id") == expected,
            f"the running title is {status.get('program_id')}, the proof is for {expected}")
    entries = debug_mcp.Ledger().entries_for(status)
    if entries and not args.allow_changes:
        client.close()
        raise ValueError(
            f"live debug changes are not restored: {describe_ledger(entries)}; "
            "run restore_all (or restore them) first, or pass --allow-changes \"<reason>\"")
    args.output.mkdir(parents=True, exist_ok=True)
    previous = read_results(args.output)
    runs = previous["runs"] if previous else []
    out = args.output / f"{len(runs) + 1:02d}-{args.side}"
    out.mkdir()
    run = new_run(args.side, {"binary": f"{status['build']} {status['scm_rev']}", "settings": args.label})
    if args.allow_changes:
        run["allow_changes"] = args.allow_changes
    run["machine"] = {**machine_of(""), "gpu": args.gpu, "driver": args.driver}
    images = []
    for index in range(args.frames):
        png = client.call("screenshot", {"height": 720, "timeout_s": 10}, 40)["png_base64"]
        images.append(out / f"frame-{index:03d}.png")
        images[-1].write_bytes(base64.b64decode(png))
    after = client.call("status", {"fps_window_ms": 2000}, 10)
    client.close()
    finish_run(run, proof["detector"], args.frame_check, images, after["fps"], out)
    for image in images:
        image.unlink()
    runs.append(run)
    results = save_results(args.output, proof, runs)
    print(f"{out.name}: {'bug' if run['bug'] else 'clean'} ({metric}={shown(run['value'])})")
    print_results(results)
    return 0 if results["verdict"] == "proven" else 1


def command_calibrate(args):
    proof = load_proof(args.proof)
    detector = proof["detector"]
    metric = detector["metric"]
    require(metric in IMAGE_METRICS, f"{metric} does not judge images")
    wrong = 0
    for expected, images in ((True, args.broken), (False, args.good)):
        groups = [images] if metric in SEQUENCE_METRICS else [[image] for image in images]
        for group in groups:
            shown, value = judge(detector if metric in SEQUENCE_METRICS else {**detector, "frames": 1},
                                 measure_images(args.frame_check, detector, group), None)
            wrong += shown is not expected
            mark = "ok   " if shown is expected else "WRONG"
            print(f"{mark} {'broken' if expected else 'good  '} {metric}={value:.4f} {group[0]}")
    print(f"{wrong} wrong" if wrong else "the detector separates the examples")
    return int(wrong > 0)


def command_report(args):
    rows = []
    for folder in args.folders:
        results = read_results(folder)
        require(results, f"no results.json in {folder}")
        machine = next((run["machine"] for run in results["runs"] if run["machine"]), {})
        rows.append([results["verdict"], *(machine.get(key, "unknown") for key in ("gpu", "driver", "os")),
                     results["reason"]])
    print("| Verdict | GPU | Driver | OS | Evidence |\n| --- | --- | --- | --- | --- |")
    for row in rows:
        print("| " + " | ".join(row) + " |")
    return int(any(row[0] != "proven" for row in rows))


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    suffix = ".exe" if sys.platform == "win32" else ""
    parser.add_argument("--frame-check", type=Path, default=ROOT / f"build/bin/frame-check{suffix}")
    commands = parser.add_subparsers(dest="command", required=True)

    run = commands.add_parser("run", help="boot both sides and compare them")
    run.add_argument("proof", type=Path)
    run.add_argument("--output", type=Path, required=True)
    run.add_argument("--binary", type=Path, default=ROOT / "build/bin/eden-cli", help="used for both sides")
    run.add_argument("--broken-binary", type=Path, help="eden-cli built without the fix")
    run.add_argument("--fixed-binary", type=Path, help="eden-cli built with the fix")
    run.add_argument("--runs", type=int, default=3, help="runs per side (3 is the least that can prove)")
    run.add_argument("--frames", type=int, help="frames captured per run (default: capture in the proof, or 40)")
    run.add_argument("--games-dir", type=Path)
    run.add_argument("--data-dir", type=Path)
    run.add_argument("--config", type=Path)
    run.add_argument("--shader-cache-seed", type=Path,
                     help="copy the same shader directory into both sides before the first run")
    run.add_argument("--scarletnx-profile-seed", type=Path,
                     help="start each trial with the same ScarletNX profile and a fresh module cache")
    run.add_argument("--scratch-dir", type=Path, default=Path.home() / ".cache")
    run.add_argument("--ignore-pid", type=int, action="append", default=[],
                     help="an open emulator window without a game")
    run.add_argument("--min-free-gib", type=int, default=14)

    observe = commands.add_parser("observe", help="judge a game that is already running")
    observe.add_argument("proof", type=Path)
    observe.add_argument("--side", choices=SIDES, required=True)
    observe.add_argument("--gpu", required=True, help="GPU name of this machine")
    observe.add_argument("--driver", required=True, help="driver name and version")
    observe.add_argument("--label", help="what differs on this side when both sides use one build")
    observe.add_argument("--output", type=Path, required=True)
    observe.add_argument("--server", default="127.0.0.1:6545")
    observe.add_argument("--frames", type=int, default=20)
    observe.add_argument("--allow-changes", metavar="REASON",
                         help="record evidence despite unrestored live debug changes, recording "
                              "this reason in results.json")

    calibrate = commands.add_parser("calibrate", help="check the detector against known images")
    calibrate.add_argument("proof", type=Path)
    calibrate.add_argument("--broken", type=Path, nargs="+", required=True)
    calibrate.add_argument("--good", type=Path, nargs="+", required=True)

    report = commands.add_parser("report", help="one table for several machines")
    report.add_argument("folders", type=Path, nargs="+")

    args = parser.parse_args()
    try:
        return {"run": command_run, "observe": command_observe, "calibrate": command_calibrate,
                "report": command_report}[args.command](args)
    except KeyboardInterrupt:
        return 130
    except (OSError, RuntimeError, ValueError, KeyError, EmulatorError, subprocess.SubprocessError) as error:
        print(f"prove_fix: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    sys.exit(main())
