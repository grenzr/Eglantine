# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

import datetime as dt
import html
import json
import logging
import re
import shutil
import threading
import time
import urllib.parse
import urllib.request
from pathlib import Path

from github_auth import GitHubAuth
from notifications import report_notification
from schema import POLICY_VERSION
from store import RateLimiter, Store
from symbols import SymbolStore


def load_game_titles(path):
    try:
        data = json.loads(Path(path).read_text(encoding="utf-8"))
    except (OSError, ValueError):
        return {}
    if not isinstance(data, dict):
        return {}
    return {
        key.upper(): value
        for key, value in data.items()
        if isinstance(key, str) and isinstance(value, str)
        and re.fullmatch(r"[0-9A-Fa-f]{16}", key)
        and value.strip()
    }


class App:
    def __init__(self, config):
        self.config = config
        self.store = Store(config.data_dir)
        self.limiter = RateLimiter(config.hourly_per_ip, config.daily_limit)
        self.message_limiter = RateLimiter(config.message_hourly_per_ip, None)
        self.github = GitHubAuth(config)
        self.game_titles = load_game_titles(config.game_titles_file)
        self.symbols = SymbolStore(config.symbol_dir, config.symbolizer)
        self.started = time.time()
        self.stopped = threading.Event()

    def game_title(self, program_id):
        if not program_id:
            return ""
        return self.game_titles.get(str(program_id).upper(), "")

    def accepting(self):
        if self.config.paused:
            return False, "paused"
        try:
            free = shutil.disk_usage(self.config.data_dir).free
        except OSError:
            free = 0
        if free < self.config.min_free_bytes:
            return False, "storage_full"
        return True, ""

    def cleanup_loop(self):
        while not self.stopped.wait(3600):
            try:
                self.store.cleanup(self.config.retention_days)
            except Exception as error:
                logging.error("retention cleanup failed: %s", error)

    def notify_report(self, report_id, report):
        if not self.config.discord_webhook:
            return
        report_url = (
            f"{self.config.public_url}{self.config.admin_path}/report/"
            f"{urllib.parse.quote(report_id)}"
        )
        game = report.get("game") if isinstance(report.get("game"), dict) else {}
        game_title = self.game_title(game.get("program_id"))
        payload = report_notification(report_id, report, report_url, game_title)
        threading.Thread(target=self.post_webhook, args=(payload,), daemon=True).start()

    def post_webhook(self, payload):
        body = json.dumps(payload, ensure_ascii=False).encode("utf-8")
        request = urllib.request.Request(
            self.config.discord_webhook,
            data=body,
            headers={
                "Content-Type": "application/json",
                "User-Agent": "EglantineCrashReports",
            },
            method="POST",
        )
        try:
            with urllib.request.urlopen(request, timeout=8) as response:
                response.read(4096)
        except Exception as error:
            logging.warning("report notification failed: %s", error)

    def privacy_html(self):
        template = self.config.privacy_file.read_text(encoding="utf-8")
        return (
            template.replace("{{RETENTION_DAYS}}", str(self.config.retention_days))
            .replace("{{POLICY_VERSION}}", str(POLICY_VERSION))
            .replace("{{PUBLIC_URL}}", html.escape(self.config.public_url))
            .replace("{{CONTACT_URL}}", html.escape(self.config.contact_url))
            .replace("{{UPDATED}}", dt.date.today().isoformat())
        )


def security_headers(handler, content_type):
    handler.send_header("Content-Type", content_type)
    handler.send_header("X-Content-Type-Options", "nosniff")
    handler.send_header("X-Frame-Options", "DENY")
    handler.send_header("Referrer-Policy", "no-referrer")
    handler.send_header("Permissions-Policy", "geolocation=(), microphone=(), camera=()")
    handler.send_header("Cache-Control", "no-store")
