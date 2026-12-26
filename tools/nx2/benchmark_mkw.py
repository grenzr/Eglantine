#!/usr/bin/env python3

# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

"""Mario Kart World course-map helpers shared by the benchmark runner and the calibrator.

The Time Trials course map is a free world map: the left stick moves a yellow
ring that snaps onto a course, and a white card then names it. Course positions
are recorded in tools/nx2/benchmarks/mkw-course-map.json; selecting a course
moves the ring there and checks the card before confirming.
"""

import difflib
import json
import re
import subprocess
import time
from pathlib import Path

RING_MIN_RED = 235
RING_MIN_GREEN = 195
RING_MAX_BLUE = 70
CURSOR_SPEED = 1850
MAX_MISSES = 5
COURSE_SPOTS = (
    (640, 63), (431, 123), (536, 120), (759, 117), (645, 193), (849, 167), (949, 249),
    (325, 223), (543, 251), (751, 263), (640, 309), (849, 313), (427, 309), (309, 371),
    (531, 383), (755, 384), (960, 397), (851, 451), (400, 443), (643, 424), (304, 520),
    (535, 529), (640, 525), (749, 512), (952, 517), (407, 600), (544, 629), (636, 605),
    (773, 653), (877, 605),
)


def normalize_label(text):
    return "".join(char for char in text.casefold() if char.isalnum())


def raw_rgb(png, width=320, height=180, flags="area"):
    result = subprocess.run(
        ["ffmpeg", "-v", "error", "-f", "image2pipe", "-i", "-", "-vf",
         f"scale={width}:{height}:flags={flags}", "-pix_fmt", "rgb24", "-f", "rawvideo",
         "-frames:v", "1", "-"],
        input=png, capture_output=True, check=True, timeout=5,
    )
    return result.stdout


def find_ring(png, width=640, height=360, scale=2, previous=None):
    """Center of the selection marker (four yellow brackets) in full-resolution coordinates."""
    data = raw_rgb(png, width, height, flags="neighbor")
    points = []
    for pixel in range(width * height):
        index = pixel * 3
        if (data[index] > RING_MIN_RED and data[index + 1] > RING_MIN_GREEN
                and data[index + 2] < RING_MAX_BLUE):
            points.append((pixel % width, pixel // width))
    if len(points) < 12:
        return None
    cells = {}
    for x, y in points:
        cells[(x // 16, y // 16)] = cells.get((x // 16, y // 16), 0) + 1
    (cx, cy), count = max(cells.items(), key=lambda item: item[1])
    if count < 4:
        return None
    origin = (cx * 16 + 8, cy * 16 + 8)
    near = [(x, y) for x, y in points
            if (x - origin[0]) ** 2 + (y - origin[1]) ** 2 <= 40 * 40]
    if len(near) < 12:
        return None
    mx = sum(x for x, _ in near) / len(near)
    my = sum(y for _, y in near) / len(near)
    return (mx * scale, my * scale, len(near))


BLACK_TEXT = "format=gray,lutyuv=y='if(gt(val,110),255,0)'"


def ocr(png, box, scale=6, psm="7", filters="format=gray"):
    left, top, right, bottom = (int(value) for value in box)
    width, height = right - left, bottom - top
    if width <= 0 or height <= 0:
        return ""
    result = subprocess.run(
        ["tesseract", "stdin", "stdout", "--psm", psm], input=subprocess.run(
            ["ffmpeg", "-v", "error", "-f", "image2pipe", "-i", "-", "-vf",
             f"crop={width}:{height}:{left}:{top},"
             f"scale={width * scale}:{height * scale}:flags=lanczos,"
             + filters, "-frames:v", "1", "-c:v", "png", "-f", "image2pipe", "-"],
            input=png, capture_output=True, check=True, timeout=5).stdout,
        capture_output=True, check=True, timeout=5)
    return " ".join(result.stdout.decode(errors="replace").split())


def present_scale(client, window=0.15):
    """How many presents the game makes in the time one frame takes at 60 fps."""
    first = int(client.call("status", {"fps_window_ms": 0}, 3).get("presents", 0))
    begin = time.monotonic()
    time.sleep(window)
    last = int(client.call("status", {"fps_window_ms": 0}, 3).get("presents", 0))
    return max(1.0, (last - first) / (time.monotonic() - begin) / 60)


def send(client, steps, timeout=30):
    """Play steps whose frames are 1/60 s of real time, whatever the present rate is.

    The debug server counts presents. An unlocked menu presents over 300 times per
    second, so an unscaled press ends before the game polls the controller.
    """
    if not any(step.keys() - {"frames"} for step in steps):
        time.sleep(min(timeout, sum(step["frames"] for step in steps) / 60))
        return
    scale = present_scale(client)
    steps = [{"left_stick": [0, 0], "right_stick": [0, 0], **step,
              "frames": max(1, round(step["frames"] * scale))} for step in steps]
    client.call("input_sequence", {"steps": steps, "timeout_s": timeout}, timeout + 1)


def press(client, buttons, frames=6):
    send(client, [{"frames": frames, "buttons": list(buttons)}])


def match_course(text, names):
    wanted = {normalize_label(name): name for name in names}
    match = difflib.get_close_matches(normalize_label(text), wanted, n=1, cutoff=0.8)
    return wanted[match[0]] if match else None


def snapped_spot(png, width=640, height=360):
    """The course icon that has a yellow bracket at all four corners, or None."""
    data = raw_rgb(png, width, height, flags="neighbor")
    best = (0, None)
    for spot in COURSE_SPOTS:
        x, y = spot[0] // 2, spot[1] // 2
        corners = [0, 0, 0, 0]
        for dy in range(-32, 33):
            for dx in range(-32, 33):
                if (dx * dx + dy * dy < 400 or abs(dx) < 6 or abs(dy) < 6
                        or not 0 <= y + dy < height):
                    continue
                index = ((y + dy) * width + x + dx) * 3
                corners[(dx > 0) + 2 * (dy > 0)] += (
                    data[index] > 200 and data[index + 1] > 150 and data[index + 2] < 80
                    and data[index] - data[index + 2] > 140)
        best = max(best, (min(corners), spot), key=lambda item: item[0])
    return best[1] if best[0] >= 10 else None


def card_name(png, spot, names):
    """Course named on the card of an icon: above it, or below it near the top edge."""
    x, y = spot
    for center in (y - 69, y + 174):
        if not 15 <= center <= 705:
            continue
        name = match_course(ocr(png, (x - 85, center - 15, x + 85, center + 15), scale=4,
                                psm="6", filters=BLACK_TEXT), names)
        if name is not None:
            return name
    return None


def cursor_position(png):
    spot = snapped_spot(png)
    if spot is not None:
        return spot
    ring = find_ring(png)
    return ring[:2] if ring is not None and ring[2] >= 50 else None


def move_cursor(client, dx, dy):
    distance = max(1.0, (dx * dx + dy * dy) ** 0.5)
    frames = min(30, max(2, distance / CURSOR_SPEED * 60))
    send(client, [{"frames": frames, "left_stick": [dx / distance, -dy / distance]}])
    time.sleep(0.3)


def save_screen(out, reader, value, png):
    directory = Path(out) / "screens"
    directory.mkdir(parents=True, exist_ok=True)
    numbers = [int(path.name.split("-", 1)[0]) for path in directory.iterdir()
               if path.name.split("-", 1)[0].isdigit()]
    number = max(numbers, default=0) + 1
    slug = re.sub(r"[^a-z0-9]+", "-", value.casefold()).strip("-") or "screen"
    (directory / f"{number:02d}-{reader}-{slug}.png").write_bytes(png)


def go_to(client, spot, names, attempts=25, out=None):
    """Move the cursor onto a course icon and return the name on its card, or None."""
    no_cursor = 0
    last_cursor = None
    small_moves = 0
    for _ in range(attempts):
        png = screenshot(client)
        cursor = cursor_position(png)
        if cursor is None:
            no_cursor += 1
            if no_cursor >= 8:
                return None
            time.sleep(0.2)
            continue
        no_cursor = 0
        if cursor != spot:
            if last_cursor is not None:
                dx = cursor[0] - last_cursor[0]
                dy = cursor[1] - last_cursor[1]
                if dx * dx + dy * dy < 36:
                    small_moves += 1
                else:
                    small_moves = 0
                if small_moves >= 4:
                    return None
            last_cursor = cursor
            move_cursor(client, spot[0] - cursor[0], spot[1] - cursor[1])
        else:
            last_cursor = cursor
            small_moves = 0
            name = card_name(png, spot, names)
            if name is not None:
                if out is not None:
                    save_screen(out, "course", name, png)
                return name
            time.sleep(0.2)
    return None


def shows_course_card(png, names):
    enlarged = subprocess.run(
        ["ffmpeg", "-v", "error", "-f", "image2pipe", "-i", "-", "-vf",
         "scale=iw*2:ih*2,format=gray", "-frames:v", "1", "-c:v", "png", "-f", "image2pipe", "-"],
        input=png, capture_output=True, check=True, timeout=10).stdout
    text = subprocess.run(["tesseract", "stdin", "stdout", "--psm", "11"], input=enlarged,
                          capture_output=True, check=True, timeout=10).stdout
    return any(match_course(line, names) for line in text.decode(errors="replace").splitlines())


def open_map(client, names, timeout=60):
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        png = screenshot(client)
        if (ocean_margin(png) >= 0.85 or shows_course_card(png, names)) and ensure_zoomed_out(client):
            return True
        time.sleep(0.5)
    return False


def scan(client, names, deadline=None):
    """Visit every course icon on the zoomed-out map and record the name on its card."""
    if not open_map(client, names):
        return None
    found = {}
    misses = []
    for x, y in COURSE_SPOTS:
        if deadline is not None and time.monotonic() >= deadline:
            break
        name = go_to(client, (x, y), names)
        if name is None:
            misses.append((x, y))
            print(f"  no course card at {(x, y)}", flush=True)
            if len(misses) >= MAX_MISSES:
                listed = ", ".join(f"{(mx, my)}" for mx, my in misses)
                raise RuntimeError(f"no course card on {MAX_MISSES} consecutive icons: {listed}")
            continue
        misses = []
        found[name] = [x, y]
        print(f"  {name:32} {(x, y)}", flush=True)
    return found


def screenshot(client, height=720, attempts=160):
    """PNG of the presented frame, retrying while the game loads or presents slowly."""
    import base64
    from debug_mcp import EmulatorError
    for attempt in range(attempts):
        try:
            result = client.call("screenshot", {"height": height, "timeout_s": 3}, 4)
            return base64.b64decode(result["png_base64"])
        except EmulatorError:
            if attempt + 1 == attempts:
                raise
            time.sleep(0.5)


def ocean_margin(png):
    """Fraction of the screenshot border that is ocean blue: high when the map is zoomed out."""
    data = raw_rgb(png, 160, 90)
    width = height = None
    width, height = 160, 90
    blue = border = 0
    for y in range(height):
        for x in range(width):
            if 4 < x < width - 5 and 4 < y < height - 5:
                continue
            index = (y * width + x) * 3
            red, green, blue_pixel = data[index], data[index + 1], data[index + 2]
            border += 1
            blue += blue_pixel > 110 and blue_pixel > red + 30 and green > 60
    return blue / max(1, border)


def ensure_zoomed_out(client):
    for attempt in range(2):
        for _ in range(3 if attempt == 0 else 40):
            if ocean_margin(screenshot(client)) >= 0.85:
                return True
            time.sleep(0.1)
        if attempt == 0:
            press(client, ["X"])
    return False


def wait_for_presents(client, timeout=150):
    """Wait until the game is presenting; requesting a screenshot earlier wedges the hook."""
    from debug_mcp import EmulatorError
    end = time.monotonic() + timeout
    last = None
    while time.monotonic() < end:
        try:
            status = client.call("status", {"fps_window_ms": 0}, 3)
        except EmulatorError:
            time.sleep(0.5)
            continue
        presents = int(status.get("presents", 0))
        if last is not None and presents > last:
            return presents
        last = presents
        time.sleep(0.5)
    return None


MENU_ROWS = {
    "singleplayer": 117, "multiplayer": 222, "onlineplay": 327, "wirelessplay": 429,
    "grandprix": 134, "knockouttour": 262, "timetrials": 383, "vsrace": 487, "battle": 590,
}


def highlighted_row(png, width=640, height=360):
    """Row of the menu entry with yellow text on a dark banner, in 1280x720, or None."""
    data = raw_rgb(png, width, height, flags="neighbor")
    yellow, dark = [], []
    for y in range(height):
        row = [data[(y * width + x) * 3:(y * width + x) * 3 + 3] for x in range(72, 190)]
        yellow.append(sum(r > 200 and g > 170 and b < 110 for r, g, b in row))
        dark.append(sum(max(pixel) < 70 for pixel in row))
    scores = [min(sum(yellow[y - 12:y + 13]), sum(dark[y - 12:y + 13]))
              for y in range(12, height - 12)]
    best = max(scores)
    if best < 60:
        return None
    rows = [y + 12 for y, score in enumerate(scores) if score >= best * 0.95]
    return 2 * sum(rows) / len(rows)


def menu_select(client, target, limit=24, deadline=None):
    wanted = MENU_ROWS[normalize_label(target)]
    confirmed = False
    for _ in range(limit):
        if deadline is not None and time.monotonic() >= deadline:
            return False
        row = highlighted_row(screenshot(client))
        if row is not None and abs(row - wanted) <= 40:
            if confirmed:
                return True
            confirmed = True
            time.sleep(0.3)
            if deadline is not None and time.monotonic() >= deadline:
                return False
            continue
        confirmed = False
        print(f"menu_select {target!r}: highlight at {row}, want {wanted}", flush=True)
        press(client, ["Down"], 6)
        if deadline is not None:
            left = deadline - time.monotonic()
            if left <= 0:
                return False
            time.sleep(min(0.5, left))
        else:
            time.sleep(0.5)
    return False


def selection_screen(png):
    hint = normalize_label(ocr(png, (800, 620, 1280, 720), scale=3, psm="6"))
    if "sort" in hint:
        return "character"
    if "details" in hint or "settings" in hint or "controller" in hint:
        return "kart"
    return None


def course_names(suite_path=Path(__file__).resolve().parent / "benchmarks/mario-kart-world.json"):
    """Every course the course suite selects."""
    return sorted({stage["select_course"] for case in json.loads(Path(suite_path).read_text())["cases"]
                   for stage in case.get("boot", []) if "select_course" in stage})


def load_course_map(path):
    return json.loads(Path(path).read_text())


def save_course_map(path, data):
    Path(path).write_text(json.dumps(data, indent=2) + "\n")
