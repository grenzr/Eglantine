# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

import datetime as dt
import html
import http.server
import json
import urllib.parse

from app import security_headers
from schema import (
    MAX_MESSAGE_REQUEST_BYTES,
    REPORT_ID_RE,
    REPORT_STATUS_LABELS,
    SCHEMA_VERSION,
    ValidationError,
    format_message,
    query_optional_bool,
    require_keys,
    validate_message_body,
    validate_report,
)


class UploadHandler(http.server.BaseHTTPRequestHandler):
    server_version = "EglantineCrashReports"
    sys_version = ""
    protocol_version = "HTTP/1.1"

    def log_message(self, format, *args):
        return

    def log_error(self, format, *args):
        return

    @property
    def app(self):
        return self.server.app

    def send_json(self, status, value):
        body = json.dumps(value, ensure_ascii=False).encode("utf-8")
        self.send_response(status)
        security_headers(self, "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def send_error_json(self, status, code, message):
        self.send_json(status, {"error": {"code": code, "message": message}})

    def send_html(self, status, text):
        body = text.encode("utf-8")
        self.send_response(status)
        security_headers(self, "text/html; charset=utf-8")
        self.send_header("Content-Security-Policy", "default-src 'none'; style-src 'unsafe-inline'; base-uri 'none'; form-action 'none'; frame-ancestors 'none'")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def client_address_key(self):
        if self.app.config.trust_proxy:
            forwarded = self.headers.get("X-Real-IP") or self.headers.get("X-Forwarded-For")
            if forwarded:
                return forwarded.split(",", 1)[0].strip()
        return self.client_address[0]

    def read_body(self, maximum=None):
        raw_length = self.headers.get("Content-Length")
        if raw_length is None:
            raise ValidationError("Content-Length is required")
        try:
            length = int(raw_length)
        except ValueError as error:
            raise ValidationError("Content-Length is invalid") from error
        limit = self.app.config.max_bytes if maximum is None else min(
            maximum, self.app.config.max_bytes
        )
        if length < 0 or length > limit:
            raise ValidationError("request too large")
        return self.rfile.read(length)

    def delete_key(self):
        return self.headers.get("X-Delete-Key", "")

    def report_id(self, path):
        suffix = path[len("/v1/reports/"):]
        if not REPORT_ID_RE.fullmatch(suffix):
            return None
        return suffix

    def report_path(self, path):
        if not path.startswith("/v1/reports/"):
            return None, None
        parts = path[len("/v1/reports/"):].split("/")
        if not parts[0] or not REPORT_ID_RE.fullmatch(parts[0]):
            return None, None
        return parts[0], parts[1:]

    def do_GET(self):
        parsed = urllib.parse.urlsplit(self.path)
        path = parsed.path
        if path == "/healthz":
            self.send_json(200, {"ok": True})
            return
        if path == "/v1/status":
            accepting, reason = self.app.accepting()
            self.send_json(200, {
                "schema": SCHEMA_VERSION,
                "accepting": accepting,
                "reason": reason,
                "max_bytes": self.app.config.max_bytes,
                "retention_days": self.app.config.retention_days,
                "privacy_url": self.app.config.public_url + "/privacy",
                "message": self.app.config.message,
            })
            return
        if path.startswith("/v1/reports/"):
            report_id, extra = self.report_path(path)
            if report_id is None:
                self.send_error_json(404, "not_found", "Report not found.")
                return
            query = urllib.parse.parse_qs(parsed.query)
            key = self.delete_key() or query.get("key", [""])[0]
            if not self.app.store.authorized(report_id, key):
                self.send_error_json(404, "not_found", "Report not found.")
                return
            row = self.app.store.get(report_id)
            if row is None:
                self.send_error_json(404, "not_found", "Report not found.")
                return
            if extra == ["messages"]:
                mark_read = query_optional_bool(query, "mark_read") is True
                messages, marked, _, unread = self.app.store.list_messages(
                    report_id, mark_read="sender" if mark_read else None
                )
                self.send_json(200, {
                    "report_id": report_id,
                    "status": row["status"],
                    "status_label": REPORT_STATUS_LABELS.get(row["status"], row["status"]),
                    "unread_messages": unread,
                    "marked_read": marked,
                    "messages": [format_message(message, public=True) for message in messages],
                })
                return
            if extra:
                self.send_error_json(404, "not_found", "Report not found.")
                return
            received = dt.datetime.fromtimestamp(row["received_at"], tz=dt.UTC).date().isoformat()
            counts = self.app.store.message_counts(report_id)
            self.send_json(200, {
                "id": row["id"],
                "received_day": received,
                "status": row["status"],
                "status_label": REPORT_STATUS_LABELS.get(row["status"], row["status"]),
                "outcome": row["outcome"],
                "message_count": counts["total"],
                "unread_messages": counts["unread_from_maintainer"],
                "report": row["body"],
            })
            return
        if path == "/privacy":
            self.send_html(200, self.app.privacy_html())
            return
        if path == "/":
            self.send_html(200, (
                "<!DOCTYPE html><html lang=\"en\"><head><meta charset=\"utf-8\">"
                "<title>Eglantine crash and bug reports</title></head><body>"
                "<h1>Eglantine crash and bug reports</h1>"
                "<p>This service receives opt-in crash reports and manual bug reports that "
                "Eglantine users explicitly choose to send. Manual reports can include a "
                "description, a redacted log and frame images; automatic crash reports do not. "
                "Read the privacy notice before sending.</p>"
                f"<p><a href=\"{html.escape(self.app.config.public_url)}/privacy\">Privacy notice</a></p>"
                "</body></html>"
            ))
            return
        self.send_error_json(404, "not_found", "Not found.")

    def do_POST(self):
        parsed = urllib.parse.urlsplit(self.path)
        if parsed.path.startswith("/v1/reports/"):
            report_id, extra = self.report_path(parsed.path)
            if report_id is None:
                self.send_error_json(404, "not_found", "Report not found.")
                return
            query = urllib.parse.parse_qs(parsed.query)
            key = self.delete_key() or query.get("key", [""])[0]
            if not self.app.store.authorized(report_id, key):
                self.send_error_json(404, "not_found", "Report not found.")
                return
            if extra != ["messages"]:
                self.send_error_json(404, "not_found", "Report not found.")
                return
            allowed, reason = self.app.message_limiter.allow(self.client_address_key())
            if not allowed:
                self.send_error_json(
                    429 if reason == "rate_limited" else 503,
                    reason,
                    "Please try again later.",
                )
                return
            try:
                body = self.read_body(MAX_MESSAGE_REQUEST_BYTES)
                payload = json.loads(body.decode("utf-8"))
                require_keys(payload, ("body",), "message")
                text = validate_message_body(payload["body"])
            except (ValidationError, UnicodeDecodeError, json.JSONDecodeError) as error:
                self.send_error_json(400, "invalid_message", str(error))
                return
            message = self.app.store.add_message(report_id, "sender", "", text)
            if message is None:
                self.send_error_json(404, "not_found", "Report not found.")
                return
            self.send_json(201, {"message": format_message(message, public=True)})
            return
        if parsed.path != "/v1/reports":
            self.send_error_json(404, "not_found", "Not found.")
            return
        try:
            body = self.read_body()
            report = json.loads(body.decode("utf-8"))
            validate_report(report, self.app.config.max_log_bytes, self.app.config.max_attachment_bytes)
        except (ValidationError, UnicodeDecodeError, json.JSONDecodeError) as error:
            self.send_error_json(400, "invalid_report", str(error))
            return
        accepting, reason = self.app.accepting()
        if not accepting:
            self.send_error_json(503, reason or "unavailable", self.app.config.message or "Reports are not accepted right now.")
            return
        allowed, reason = self.app.limiter.allow(self.client_address_key())
        if not allowed:
            self.send_error_json(429 if reason == "rate_limited" else 503, reason, "Please try again later.")
            return
        report_id, delete_key = self.app.store.add(report)
        self.app.notify_report(report_id, report)
        self.send_response(201)
        security_headers(self, "application/json; charset=utf-8")
        payload = json.dumps({
            "id": report_id,
            "delete_key": delete_key,
            "retention_days": self.app.config.retention_days,
        }).encode("utf-8")
        self.send_header("Location", f"/v1/reports/{report_id}")
        self.send_header("Content-Length", str(len(payload)))
        self.end_headers()
        self.wfile.write(payload)

    def do_DELETE(self):
        parsed = urllib.parse.urlsplit(self.path)
        if not parsed.path.startswith("/v1/reports/"):
            self.send_error_json(404, "not_found", "Not found.")
            return
        report_id = self.report_id(parsed.path)
        if report_id is None:
            self.send_error_json(404, "not_found", "Report not found.")
            return
        key = self.delete_key() or urllib.parse.parse_qs(parsed.query).get("key", [""])[0]
        if not self.app.store.delete(report_id, key):
            self.send_error_json(404, "not_found", "Report not found.")
            return
        self.send_response(204)
        security_headers(self, "application/json; charset=utf-8")
        self.send_header("Content-Length", "0")
        self.end_headers()

    def do_PUT(self):
        self.send_error_json(405, "method_not_allowed", "Method not allowed.")

    def do_PATCH(self):
        self.send_error_json(405, "method_not_allowed", "Method not allowed.")
