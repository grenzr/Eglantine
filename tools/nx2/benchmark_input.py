# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

"""Convert a player-one TAS recording to frame-timed NX2 benchmark input."""

import json


CAMERA = [
    {"frames": 60},
    {"frames": 180, "right_stick": [0.65, 0]},
    {"frames": 180, "right_stick": [-0.65, 0]},
    {"frames": 90, "right_stick": [0, 0.45]},
    {"frames": 90, "right_stick": [0, -0.45]},
    {"frames": 60},
]

TAS_BUTTONS = {
    **{f"KEY_{button}": button for button in ("A", "B", "X", "Y", "L", "R", "ZL", "ZR")},
    **{f"KEY_D{button.upper()}": button for button in ("Up", "Down", "Left", "Right")},
    "KEY_LSTICK": "StickL",
    "KEY_RSTICK": "StickR",
    "KEY_PLUS": "Plus",
    "KEY_MINUS": "Minus",
}


def read_tas(path):
    steps = []
    previous = None

    def append(frames, state):
        nonlocal previous
        if not frames:
            return
        if previous == state:
            steps[-1]["frames"] += frames
        else:
            steps.append({"frames": frames, **state})
            previous = state

    next_frame = 0
    with path.open(encoding="utf-8-sig") as stream:
        for line_number, line in enumerate(stream, 1):
            if not line.strip():
                continue
            try:
                frame_text, buttons, left, right = line.split()
                frame = int(frame_text)
                if not next_frame <= frame < 36000:
                    raise ValueError("frame indices must increase and stay below 36000")
                state = {}
                if buttons != "NONE":
                    names = buttons.removesuffix(";").split(";")
                    state["buttons"] = sorted({TAS_BUTTONS[name] for name in names})
                for key, axes in (("left_stick", left), ("right_stick", right)):
                    x, y = (float(axis) / 32767 for axis in axes.split(";"))
                    if not -1 <= x <= 1 or not -1 <= y <= 1:
                        raise ValueError("stick axes must be in -32767..32767")
                    if x or y:
                        state[key] = [x, y]
                append(frame - next_frame, {})
                append(1, state)
                next_frame = frame + 1
            except KeyError as error:
                raise ValueError(f"{path}:{line_number}: unsupported TAS button {error}") from error
            except ValueError as error:
                raise ValueError(f"{path}:{line_number}: {error}") from error
    return steps


def read_input(path):
    if path.suffix.lower() == ".txt":
        return read_tas(path)
    if path.suffix.lower() == ".json":
        return json.loads(path.read_text(encoding="utf-8-sig"))
    raise ValueError(f"{path}: input_file must be a .json route or .txt TAS recording")
