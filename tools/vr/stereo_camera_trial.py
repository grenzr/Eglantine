#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Bounded A/B captures of fixed and alternating cameras in stationary MKW Free Roam.

Uses the running emulator's loopback interfaces, never guest writes. Inspect the PNGs;
successful captures alone do not prove stereo. Restores the override in finally.
"""

import argparse
import base64
import importlib.util
import json
from pathlib import Path


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, help="New evidence directory")
    parser.add_argument("--frames", type=int, default=60)
    args = parser.parse_args()
    if not 1 <= args.frames <= 180:
        parser.error("frames must be 1..180")
    args.output.mkdir(parents=True, exist_ok=False)
    path = Path(__file__).resolve().parents[1] / "nx2" / "vr_camera_trial.py"
    spec = importlib.util.spec_from_file_location("camera_trial", path)
    helper = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(helper)
    spec = importlib.util.spec_from_file_location("debug_mcp", path.with_name("debug_mcp.py"))
    debug = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(debug)
    emulator = debug.Emulator("127.0.0.1:6545")
    evidence = {"steps": []}
    control = helper.control
    try:
        evidence["status"] = emulator.call("status", {}, 10)
        if evidence["status"]["program_id"] != "0400C3F00006E000":
            raise RuntimeError("This test is only for MKW 1.0")
        if "pairs=0" not in control("vr"):
            raise RuntimeError("Do not run the desktop trial with an active HMD presenter")
        control("enable 0")
        control("vr_banks 15")
        control("vr_taa 1")
        for name, pose, separation in [
            ("baseline", None, 0),
            ("fixed-right", "0 0 0 0.034 0 0", 0),
            ("alternating", "0 0 0 0 0 0", .034),
            ("fixed-mount", "0 10 0 0 -0.5 5.5", 0),
            ("alternating-mount", "0 10 0 0 -0.5 5.5", .034),
            ("alternating-yaw", "20 0 0 0 0 0", .034),
            ("reset", None, 0),
        ]:
            control("vr_alt 0")
            control("render 0")
            emulator.call("input", {"frames": 30}, 15)
            control("render 1 " + pose if pose else "render 0")
            control(f"vr_alt {separation}")
            before = control("vr_count")
            emulator.call("input", {"frames": args.frames}, 30)
            shot = emulator.call("screenshot", {"height": 540}, 15)
            (args.output / f"{name}.png").write_bytes(base64.b64decode(shot.pop("png_base64")))
            evidence["steps"].append({"name": name, "pose": pose, "separation": separation,
                                      "before": before, "after": control("vr_count"),
                                      "vr_status": control("status"), "screenshot": shot})
            print(name, evidence["steps"][-1]["after"], flush=True)
    finally:
        try:
            control("vr_alt 0")
            evidence["cleanup"] = control("render 0")
        finally:
            emulator.close()
            (args.output / "trial.json").write_text(json.dumps(evidence, indent=2), encoding="utf-8")


if __name__ == "__main__":
    main()
