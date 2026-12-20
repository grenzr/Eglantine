#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Capture a bounded camera A/B/reset trial in a stationary Free Roam scene.

Uses only the emulator's loopback developer interfaces. No guest writes, desktop
input, persistent configuration changes, or automatic claims from image differences.
"""

import argparse
import base64
import importlib.util
import json
from pathlib import Path
import socket


def control(command):
    with socket.create_connection(("127.0.0.1", 9930), timeout=10) as connection:
        connection.sendall((command + "\n").encode())
        response = b""
        while b"\n" not in response:
            chunk = connection.recv(65536)
            if not chunk:
                raise RuntimeError("VR control disconnected")
            response += chunk
            if len(response) > 65536:
                raise RuntimeError("Oversized VR control response")
    text = response.decode().strip()
    if text.startswith("ERR"):
        raise RuntimeError(text)
    return text


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, help="New directory for trial evidence")
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=False)
    spec = importlib.util.spec_from_file_location("debug_mcp", Path(__file__).with_name("debug_mcp.py"))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    emulator = module.Emulator("127.0.0.1:6545")
    evidence = {"purpose": "Camera control experiment; inspect pictures for causality", "steps": []}
    try:
        evidence["status"] = emulator.call("status", {}, 10)
        if evidence["status"]["program_id"] != "0400C3F00006E000":
            raise RuntimeError("This experiment is scoped to MKW 1.0")
        control("enable 0")
        for name, command in [
            ("baseline", "render 0"),
            ("yaw-right-20", "render 1 20 0 0 0 0 0"),
            ("reset-yaw", "render 0"),
            ("up-50", "render 1 0 0 0 0 50 0"),
            ("reset-position", "render 0"),
            ("forward-150", "render 1 0 0 0 0 0 150"),
            ("final-reset", "render 0"),
        ]:
            result = control(command)
            emulator.call("input_sequence", {"steps": [{"frames": 90}]}, 20)
            shot = emulator.call("screenshot", {"height": 720}, 20)
            png = base64.b64decode(shot.pop("png_base64"))
            (args.output / (name + ".png")).write_bytes(png)
            step = {"name": name, "command": command, "result": result,
                    "vr_status": control("status"), "screenshot": shot}
            evidence["steps"].append(step)
            print(name, step["vr_status"], flush=True)
    finally:
        try:
            evidence["cleanup"] = control("render 0")
        finally:
            emulator.close()
            (args.output / "trial.json").write_text(json.dumps(evidence, indent=2), encoding="utf-8")


if __name__ == "__main__":
    main()
