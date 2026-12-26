#!/usr/bin/env python3

# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

"""Calibrate and exercise the Mario Kart World Time Trials course map.

Run against a game already sitting on the course map (the debug server address
comes from EDEN_NX2_DEBUG_SERVER):

  python3 -I tools/nx2/mkw_courses.py --address 127.0.0.1:6545 --scan \\
      --suite tools/nx2/benchmarks/mario-kart-world.json \\
      --out tools/nx2/benchmarks/mkw-course-map.json
  python3 -I tools/nx2/mkw_courses.py --address 127.0.0.1:6545 \\
      --select "Rainbow Road"
"""

import argparse
import json
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
from debug_mcp import Emulator, EmulatorError
import benchmark_mkw as mkw


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--address", required=True)
    parser.add_argument("--suite", default=str(Path(__file__).resolve().parent
                                              / "benchmarks/mario-kart-world.json"))
    parser.add_argument("--out", default=str(Path(__file__).resolve().parent
                                             / "benchmarks/mkw-course-map.json"))
    parser.add_argument("--scan", action="store_true")
    parser.add_argument("--select", metavar="COURSE")
    parser.add_argument("--timeout", type=int, default=1800)
    args = parser.parse_args()

    client = Emulator(args.address)
    try:
        status = client.call("status", {}, 5)
        if not status.get("title") or "Mario Kart" not in status.get("title", ""):
            raise SystemExit(f"not Mario Kart World: {status.get('title')!r}")
        names = mkw.course_names(args.suite)
        if args.scan:
            deadline = time.monotonic() + args.timeout
            found = mkw.scan(client, names, deadline)
            if not found:
                raise SystemExit("no course was found on the map")
            table = {"screen": [1280, 720], "courses": dict(sorted(found.items()))}
            path = Path(args.out)
            path.write_text(json.dumps(table, indent=2) + "\n")
            missing = [name for name in names if name not in found]
            print(f"wrote {path} with {len(found)} courses; missing {len(missing)}")
            for name in missing:
                print("  missing:", name)
        elif args.select:
            table = json.loads(Path(args.out).read_text())
            target = table["courses"].get(args.select)
            if target is None:
                raise SystemExit(f"{args.select!r} is not in {args.out}")
            if (not mkw.open_map(client, names)
                    or mkw.go_to(client, tuple(target), names) != args.select):
                raise SystemExit(f"could not hover {args.select!r}")
            print(f"hovered {args.select!r}")
        else:
            raise SystemExit("choose --scan or --select")
    finally:
        client.close()


if __name__ == "__main__":
    main()
