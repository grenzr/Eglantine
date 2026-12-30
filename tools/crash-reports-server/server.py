#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import http.server
import logging
import signal
import threading

from admin_handler import AdminHandler
from app import App, load_game_titles, security_headers
from config import Config, ConfigError, env_int, env_value, load_dotenv, normalize_admin_path
from github_auth import GitHubAuth, GitHubAuthError
from notifications import report_notification
from schema import (
    SCHEMA_VERSION, POLICY_VERSION, MAX_FRAMES, MAX_SETTINGS,
    REPORT_ID_ALPHABET, SETTING_NAMES, GRAPHICS_SETTING_NAMES, THREAD_NAMES, MODULE_NAMES,
    SETTING_KEYS, TAG_RE, COMMIT_RE, COMMIT_OR_EMPTY_RE,
    PROGRAM_RE, VERSION_RE, SAFE_TEXT_RE, SOURCE_RE,
    OFFSET_RE, HEX_CODE_RE, REPORT_ID_RE, LOG_LEVEL_RE,
    MEMORY_SIZES, REPORT_KINDS, REPORT_STATUSES, REPORT_STATUS_LABELS,
    REPORT_STATUS_ORDER, DEFAULT_REPORT_STATUS, MAX_MESSAGE_CHARS, MAX_MESSAGE_BYTES,
    MAX_MESSAGE_REQUEST_BYTES, MAX_NOTES_CHARS, MAX_NOTES_BYTES, MAX_JSON_REQUEST_BYTES,
    GITHUB_LOGIN_RE, REPORT_SUMMARY_FIELDS, REPORT_STRING_FILTERS, REPORT_MIN_FILTERS,
    REPORT_MAX_FILTERS, REPORT_BOOL_FILTERS, REPORT_SORT_FIELDS, LOG_TYPES,
    LOG_SORTS, FAILURE_CODES, CRASH_CODES, ValidationError,
    require_keys, require_string, normalize_status, normalize_assignee,
    resolve_assignee, validate_message_body, validate_notes, validate_report,
    log_line_level, analyze_log, normalize_log_options, select_log_lines,
    query_optional_bool, parse_time_bound, attachment_metadata, log_metrics,
    format_message,
)
from store import RateLimiter, Store
from upload_handler import UploadHandler


class ThreadedServer(http.server.ThreadingHTTPServer):
    daemon_threads = True
    allow_reuse_address = True

    def __init__(self, address, handler, app):
        super().__init__(address, handler)
        self.app = app

    def handle_error(self, request, client_address):
        logging.exception("request failed")


def serve(config, ready=None):
    app = App(config)
    app.store.cleanup(config.retention_days)
    cleanup_thread = threading.Thread(target=app.cleanup_loop, daemon=True)
    cleanup_thread.start()
    upload = ThreadedServer((config.upload_host, config.upload_port), UploadHandler, app)
    admin = ThreadedServer((config.admin_host, config.admin_port), AdminHandler, app)
    threads = [
        threading.Thread(target=upload.serve_forever, daemon=True),
        threading.Thread(target=admin.serve_forever, daemon=True),
    ]
    for thread in threads:
        thread.start()
    if ready is not None:
        ready((upload.server_address, admin.server_address))
    stopping = threading.Event()

    def stop(signum=None, frame=None):
        stopping.set()

    signal.signal(signal.SIGTERM, stop)
    signal.signal(signal.SIGINT, stop)
    logging.info("uploads on %s, admin on %s", upload.server_address, admin.server_address)
    if config.github_enabled:
        logging.info("admin GitHub login enabled for organizations: %s", ", ".join(config.github_orgs))
    elif not config.admin_token and not config.local_login:
        logging.info("admin disabled until CRASH_REPORTS_ADMIN_TOKEN or GitHub login is configured")
    try:
        while not stopping.wait(1):
            pass
    finally:
        app.stopped.set()
        upload.shutdown()
        admin.shutdown()
        upload.server_close()
        admin.server_close()
        app.store.close()
    return app


def main(argv):
    logging.basicConfig(level=logging.INFO, format="%(levelname)s: %(message)s")
    try:
        config = Config()
        if len(argv) > 1 and argv[1] == "check":
            App(config).store.close()
            print("configuration ok")
            return 0
        if len(argv) > 1 and argv[1] == "cleanup":
            app = App(config)
            deleted = app.store.cleanup(config.retention_days)
            app.store.close()
            print(f"deleted {deleted} expired reports")
            return 0
    except ConfigError as error:
        logging.error("configuration error: %s", error)
        return 2
    serve(config)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
