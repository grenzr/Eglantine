# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

import datetime as dt


def report_notification(report_id, report, report_url, game_title=""):
    kind = report.get("kind", "")
    build = report.get("build") if isinstance(report.get("build"), dict) else {}
    platform = report.get("platform") if isinstance(report.get("platform"), dict) else {}
    hardware = report.get("hardware") if isinstance(report.get("hardware"), dict) else {}
    game = report.get("game") if isinstance(report.get("game"), dict) else {}
    failure = report.get("failure") if isinstance(report.get("failure"), dict) else {}
    attachments = report.get("attachments")
    image_count = len(attachments) if isinstance(attachments, list) else 0
    labels = {
        "crash": "crash",
        "freeze": "freeze",
        "manual": "bug",
        "device_lost": "device loss",
        "out_of_memory": "out of memory",
        "launch_failed": "launch failure",
    }
    colors = {
        "crash": 15548997,
        "freeze": 3447003,
        "manual": 5763719,
        "device_lost": 15158332,
        "out_of_memory": 15158332,
        "launch_failed": 15105570,
    }
    system = " ".join(
        str(part) for part in (
            platform.get("os"), platform.get("os_version"), platform.get("arch")
        ) if part
    )
    gpu = " ".join(
        str(part) for part in (
            hardware.get("gpu"), hardware.get("gpu_driver"), hardware.get("gpu_api")
        ) if part
    )
    game_text = ""
    if game.get("program_id") or game_title:
        game_text = game_title or str(game.get("program_id"))
        if game.get("version"):
            game_text += f" · {game['version']}"
    fields = [
        {"name": "Kind", "value": kind or "unknown", "inline": True},
        {"name": "Build", "value": str(build.get("tag") or "unknown"), "inline": True},
    ]
    if system:
        fields.append({"name": "System", "value": system[:1024], "inline": False})
    if gpu:
        fields.append({"name": "GPU", "value": gpu[:1024], "inline": False})
    if game_text:
        fields.append({"name": "Game", "value": game_text[:1024], "inline": True})
    if failure.get("code"):
        fields.append({"name": "Code", "value": str(failure["code"])[:1024], "inline": True})
    if image_count:
        fields.append({"name": "Images", "value": str(image_count), "inline": True})
    label = labels.get(kind, kind or "report")
    return {
        "allowed_mentions": {"parse": []},
        "embeds": [
            {
                "title": f"New {label} report {report_id}",
                "url": report_url,
                "color": colors.get(kind, 8421504),
                "fields": fields,
                "timestamp": dt.datetime.now(dt.UTC).replace(microsecond=0).isoformat()
                .replace("+00:00", "Z"),
                "footer": {"text": "Eglantine crash reports"},
            }
        ],
    }
