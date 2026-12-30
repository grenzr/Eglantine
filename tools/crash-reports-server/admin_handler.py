# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

import http.server
import urllib.parse

from admin_api import AdminApiMixin
from admin_core import AdminCoreMixin
from admin_report_ui import AdminReportUiMixin
from admin_ui import AdminUiMixin
from app import security_headers
from schema import REPORT_ID_RE, ValidationError


class AdminHandler(
    AdminCoreMixin,
    AdminUiMixin,
    AdminReportUiMixin,
    AdminApiMixin,
    http.server.BaseHTTPRequestHandler,
):
    server_version = "EglantineCrashAdmin"
    sys_version = ""
    protocol_version = "HTTP/1.1"
    session_cookie = "eglantine_reports_session"
    state_cookie = "eglantine_reports_oauth_state"

    def do_GET(self):
        parsed = urllib.parse.urlsplit(self.path)
        path = parsed.path
        query = urllib.parse.parse_qs(parsed.query)
        if path == "/auth/github/login":
            self.handle_github_login()
            return
        if path == "/auth/github/callback":
            self.handle_github_callback(query)
            return
        if path == "/auth/logout":
            self.handle_github_logout()
            return
        json_api = path.startswith("/api/")
        if not self.require_auth(json_api):
            return
        if path.startswith("/avatar/"):
            self.handle_avatar(urllib.parse.unquote(path[len("/avatar/"):]))
            return
        if path in ("/", ""):
            self.handle_index(query)
            return
        if path in ("/status", "/status/"):
            self.handle_status_page()
            return
        if path in ("/agent", "/agent/"):
            self.handle_agent_page()
            return
        if path.startswith("/report/"):
            self.handle_detail(path[len("/report/"):], query)
            return
        if path.startswith("/delete/"):
            report_id = path[len("/delete/"):]
            if not REPORT_ID_RE.fullmatch(report_id):
                self.send_text(404, "Report not found.\n")
                return
            self.handle_delete_confirm(report_id)
            return
        if path == "/api/me":
            self.handle_api_me()
            return
        if path == "/api/capabilities":
            self.handle_api_capabilities()
            return
        if path == "/api/reports":
            self.handle_api_list(query)
            return
        if path.startswith("/api/reports/"):
            rest = path[len("/api/reports/"):]
            parts = rest.split("/")
            if not parts[0] or not REPORT_ID_RE.fullmatch(parts[0]):
                self.send_error_json(404, "not_found", "Report not found.")
                return
            if len(parts) == 1:
                self.handle_api_detail(parts[0], query)
                return
            if len(parts) == 2 and parts[1] == "log":
                self.handle_api_log(parts[0], query)
                return
            if len(parts) == 2 and parts[1] == "messages":
                self.handle_api_messages_list(parts[0], query)
                return
            if len(parts) == 3 and parts[1] == "attachments" and parts[2].isdigit():
                self.handle_api_attachment(parts[0], int(parts[2]))
                return
        if json_api:
            self.send_error_json(404, "not_found", "Not found.")
        else:
            self.send_text(404, "Not found.\n")


    def do_POST(self):
        path = urllib.parse.urlsplit(self.path).path
        json_api = path.startswith("/api/")
        if not self.require_auth(json_api):
            return
        if path.startswith("/delete/"):
            if not self.require_mutation_origin(json_api=False, browser_form=True):
                return
            report_id = path[len("/delete/"):]
            if not REPORT_ID_RE.fullmatch(report_id):
                self.send_text(404, "Report not found.\n")
                return
            if not self.app.store.delete_by_id(report_id):
                self.send_text(404, "Report not found.\n")
                return
            self.send_response(303)
            security_headers(self, "text/plain; charset=utf-8")
            self.send_header("Location", self.admin_url("/"))
            self.send_header("Content-Length", "0")
            self.end_headers()
            return
        if path.startswith("/report/"):
            parts = path[len("/report/"):].split("/")
            if len(parts) != 2 or not REPORT_ID_RE.fullmatch(parts[0]):
                self.send_text(404, "Report not found.\n")
                return
            report_id, action = parts
            if action not in ("status", "assignee", "notes", "messages"):
                self.send_text(404, "Not found.\n")
                return
            if not self.require_mutation_origin(json_api=False, browser_form=True):
                return
            try:
                form = self.read_form_body()
            except ValidationError as error:
                self.send_text(400, str(error) + "\n")
                return
            if action == "status":
                self.handle_report_status(report_id, form)
            elif action == "assignee":
                self.handle_report_assignee(report_id, form)
            elif action == "notes":
                self.handle_report_notes(report_id, form)
            else:
                self.handle_report_message(report_id, form)
            return
        if path.startswith("/api/reports/"):
            parts = path[len("/api/reports/"):].split("/")
            if len(parts) != 2 or not REPORT_ID_RE.fullmatch(parts[0]) or parts[1] != "messages":
                self.send_error_json(404, "not_found", "Not found.")
                return
            if not self.require_mutation_origin(json_api=True):
                return
            self.handle_api_messages_post(parts[0])
            return
        if json_api:
            self.send_error_json(404, "not_found", "Not found.")
        else:
            self.send_text(404, "Not found.\n")


    def do_DELETE(self):
        path = urllib.parse.urlsplit(self.path).path
        json_api = path.startswith("/api/")
        if not self.require_auth(json_api):
            return
        if path.startswith("/api/reports/"):
            if not self.require_mutation_origin(json_api=True):
                return
            report_id = path[len("/api/reports/"):]
            if not REPORT_ID_RE.fullmatch(report_id):
                self.send_error_json(404, "not_found", "Report not found.")
                return
            if not self.app.store.delete_by_id(report_id):
                self.send_error_json(404, "not_found", "Report not found.")
                return
            self.send_response(204)
            security_headers(self, "application/json; charset=utf-8")
            self.send_header("Content-Length", "0")
            self.end_headers()
            return
        if json_api:
            self.send_error_json(404, "not_found", "Not found.")
        else:
            self.send_text(404, "Not found.\n")


    def do_PUT(self):
        path = urllib.parse.urlsplit(self.path).path
        if path.startswith("/api/"):
            self.send_error_json(405, "method_not_allowed", "Method not allowed.")
        else:
            self.send_text(405, "Method not allowed.\n")


    def do_PATCH(self):
        path = urllib.parse.urlsplit(self.path).path
        json_api = path.startswith("/api/")
        if not self.require_auth(json_api):
            return
        if path.startswith("/api/reports/"):
            parts = path[len("/api/reports/"):].split("/")
            if len(parts) != 1 or not REPORT_ID_RE.fullmatch(parts[0]):
                self.send_error_json(404, "not_found", "Report not found.")
                return
            if not self.require_mutation_origin(json_api=True):
                return
            self.handle_api_update(parts[0])
            return
        if json_api:
            self.send_error_json(404, "not_found", "Not found.")
        else:
            self.send_text(405, "Method not allowed.\n")
