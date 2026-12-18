#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Capture same-frame PRIVATE GEOMETRY eye pairs, not finished stereo presentation.

Run on a stationary Free Roam scene. Guest execution/canonical rendering continues normally.
No guest commands, fences or simulation dispatches are submitted a second time.
"""

import argparse
import hashlib
import importlib.util
import json
from pathlib import Path
import shutil


def load(name):
    spec = importlib.util.spec_from_file_location(name, Path(__file__).with_name(name + ".py"))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, help="New directory for copied evidence")
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=False)
    emulator = load("debug_mcp").Emulator("127.0.0.1:6545")
    control = load("vr_camera_trial").control
    evidence = {"full_frame_stereo": False, "trials": []}
    try:
        status = emulator.call("status", {}, 10)
        evidence["status"] = status
        if status["program_id"] != "0400C3F00006E000":
            raise RuntimeError("This experiment is scoped to MKW 1.0")
        root = Path(status["dump_dir"]).resolve()
        control("enable 0")
        control("render 0")
        for name, separation in [("zero", 0), ("ipd-0064", .064), ("wide-05", .5)]:
            control(f"stereo_probe 1 {separation}")
            result = emulator.call("capture_frame", {"buffers": False, "manifest_lines": 1}, 180)
            directory = Path(result["directory"]).resolve()
            if not directory.is_relative_to(root):
                raise RuntimeError("Capture path is outside the emulator dump directory")
            manifest = [json.loads(line) for line in (directory / "manifest.jsonl").read_text().splitlines()]
            eyes = [entry for entry in manifest if entry.get("kind") == "stereo_geometry"]
            if len(eyes) != 2 or {e["eye"] for e in eyes} != {"left", "right"}:
                raise RuntimeError(f"{name}: no complete eye pair; check scene and supported draw policy")
            if len({e["guest_frame"] for e in eyes}) != 1:
                raise RuntimeError("Eye images came from different game frames")
            trial = {"name": name, "directory": str(directory), "eyes": eyes,
                     "vr_status": control("status")}
            hashes = []
            for entry in eyes:
                filename = entry["png"]
                if not filename or Path(filename).name != filename:
                    raise RuntimeError("Invalid capture image name")
                source = directory / filename
                hashes.append(hashlib.sha256(source.read_bytes()).hexdigest())
                shutil.copyfile(source, args.output / f"{name}-{entry['eye']}.png")
            trial["identical_png_bytes"] = hashes[0] == hashes[1]
            evidence["trials"].append(trial)
            print(name, "same_frame", eyes[0]["guest_frame"], "draws", eyes[0]["replayed_draws"],
                  "skipped", eyes[0]["skipped_draws"], "identical", trial["identical_png_bytes"], flush=True)
    finally:
        try:
            evidence["cleanup"] = control("stereo_probe 0")
        finally:
            emulator.close()
            (args.output / "trial.json").write_text(json.dumps(evidence, indent=2), encoding="utf-8")


if __name__ == "__main__":
    main()
