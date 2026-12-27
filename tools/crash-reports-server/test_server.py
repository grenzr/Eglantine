#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

import base64
import http.client
import http.server
import json
import tempfile
import threading
import unittest
import urllib.parse
from pathlib import Path

import server


def sample_report(kind="crash"):
    failure = {
        "code": "SIGSEGV" if kind == "crash" else kind,
        "where": "crash_record.cpp",
        "thread": "CPUThread",
        "frames": [{"module": "eglantine", "offset": "0x1234"}],
    }
    if kind == "freeze":
        failure = {
            "code": "no_frames",
            "where": "crash_report.cpp",
            "thread": "main",
            "frames": [],
            "elapsed_s": 35,
            "still_s": 35,
        }
    if kind == "launch_failed":
        failure["code"] = "video_core"
    if kind == "device_lost":
        failure["code"] = "device_lost"
    if kind == "out_of_memory":
        failure["code"] = "out_of_memory"
    return {
        "schema": 1,
        "kind": kind,
        "day": "2026-12-25",
        "build": {"tag": "v1.1.0", "commit": "a" * 40, "channel": "stable"},
        "platform": {"os": "linux", "os_version": "Ubuntu 24.04", "arch": "x86_64"},
        "game": {"program_id": "0100000000010000", "version": "1.0.0"},
        "state": "running",
        "hardware": {
            "cpu": "AMD Ryzen 7 5800X",
            "memory_gib": 16,
            "gpu": "NVIDIA GeForce RTX 3070",
            "gpu_driver": "570.86",
            "gpu_api": "Vulkan",
        },
        "failure": failure,
        "settings": {"resolution_setup": 2, "use_multi_core": True},
        "consent": {"granted": True, "version": 3},
    }


class ServerTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        environ = {
            "CRASH_REPORTS_DATA_DIR": self.tmp.name,
            "CRASH_REPORTS_TRUST_PROXY": "1",
            "CRASH_REPORTS_HOURLY_PER_IP": "30",
            "CRASH_REPORTS_AUTOMATIC_PER_DAY": "2000",
            "CRASH_REPORTS_PUBLIC_URL": "https://reports.example.test",
            "CRASH_REPORTS_CONTACT": "https://github.com/example/issues",
        }
        self.config = server.Config(environ)
        self.app = server.App(self.config)
        self.upload = server.ThreadedServer(("127.0.0.1", 0), server.UploadHandler, self.app)
        self.admin = server.ThreadedServer(("127.0.0.1", 0), server.AdminHandler, self.app)
        self.threads = [
            threading.Thread(target=self.upload.serve_forever, daemon=True),
            threading.Thread(target=self.admin.serve_forever, daemon=True),
        ]
        for thread in self.threads:
            thread.start()

    def tearDown(self):
        self.upload.shutdown()
        self.admin.shutdown()
        self.upload.server_close()
        self.admin.server_close()
        self.app.store.close()
        self.tmp.cleanup()

    def request(self, method, path, body=None, headers=None, admin=False):
        address = self.admin.server_address if admin else self.upload.server_address
        connection = http.client.HTTPConnection(*address, timeout=5)
        payload = None if body is None else json.dumps(body).encode("utf-8")
        all_headers = dict(headers or {})
        if payload is not None:
            all_headers.setdefault("Content-Type", "application/json")
        connection.request(method, path, body=payload, headers=all_headers)
        response = connection.getresponse()
        data = response.read()
        connection.close()
        return response.status, data

    def post_report(self, report, headers=None):
        return self.request("POST", "/v1/reports", report, headers)

    def test_status_and_privacy(self):
        status, data = self.request("GET", "/healthz")
        self.assertEqual(status, 200)
        self.assertEqual(json.loads(data), {"ok": True})
        status, data = self.request("GET", "/v1/status")
        self.assertEqual(status, 200)
        info = json.loads(data)
        self.assertTrue(info["accepting"])
        self.assertEqual(info["retention_days"], 90)
        self.assertEqual(info["privacy_url"], "https://reports.example.test/privacy")
        self.assertEqual(info["max_bytes"], 16777216)
        status, page = self.request("GET", "/privacy")
        self.assertEqual(status, 200)
        text = page.decode("utf-8")
        self.assertIn("General Data Protection", text)
        self.assertIn("90", text)
        self.assertIn("https://github.com/example/issues", text)
        self.assertIn("Policy version 3", text)
        self.assertIn("color attachments", text)

    def test_upload_retrieve_delete(self):
        status, data = self.post_report(sample_report())
        self.assertEqual(status, 201, data)
        result = json.loads(data)
        report_id = result["id"]
        key = result["delete_key"]
        self.assertRegex(report_id, r"^ER-[A-Z0-9]{4}-[A-Z0-9]{4}$")
        self.assertNotIn(key, self.app.store.path.read_bytes().decode("utf-8", "ignore"))
        status, data = self.request("GET", f"/v1/reports/{report_id}", headers={"X-Delete-Key": key})
        self.assertEqual(status, 200, data)
        fetched = json.loads(data)
        self.assertEqual(fetched["report"]["kind"], "crash")
        self.assertEqual(fetched["report"]["game"]["program_id"], "0100000000010000")
        status, data = self.request("GET", f"/v1/reports/{report_id}", headers={"X-Delete-Key": "wrong"})
        self.assertEqual(status, 404)
        status, data = self.request("DELETE", f"/v1/reports/{report_id}", headers={"X-Delete-Key": "wrong"})
        self.assertEqual(status, 404)
        status, _ = self.request("GET", f"/v1/reports/{report_id}", headers={"X-Delete-Key": key})
        self.assertEqual(status, 200)
        status, _ = self.request("DELETE", f"/v1/reports/{report_id}", headers={"X-Delete-Key": key})
        self.assertEqual(status, 204)
        status, _ = self.request("GET", f"/v1/reports/{report_id}", headers={"X-Delete-Key": key})
        self.assertEqual(status, 404)

    def test_kinds(self):
        for kind in ("freeze", "device_lost", "out_of_memory", "launch_failed"):
            report = sample_report(kind)
            status, data = self.post_report(report)
            self.assertEqual(status, 201, (kind, data))

    def test_log_is_optional_and_bounded(self):
        report = sample_report()
        report["log"] = "[1.000000] Core <Info> test.cpp:1:line with /home/alice/game and 192.168.1.2\n"
        status, data = self.post_report(report)
        self.assertEqual(status, 201, data)
        result = json.loads(data)
        status, fetched = self.request(
            "GET", f"/v1/reports/{result['id']}", headers={"X-Delete-Key": result["delete_key"]}
        )
        self.assertEqual(status, 200)
        self.assertEqual(json.loads(fetched)["report"]["log"], report["log"])
        report = sample_report()
        report["log"] = 42
        status, _ = self.post_report(report)
        self.assertEqual(status, 400)
        report = sample_report()
        report["log"] = "x" * (self.config.max_log_bytes + 1)
        status, _ = self.post_report(report)
        self.assertEqual(status, 400)
        report = sample_report()
        report["log"] = "bad\x00text"
        status, _ = self.post_report(report)
        self.assertEqual(status, 400)

    def test_manual_report_with_attachments(self):
        import base64
        report = sample_report("freeze")
        report["kind"] = "manual"
        report["failure"] = {"code": "", "where": "", "thread": "", "frames": []}
        report["description"] = "The minimap is black after entering a city."
        report["log"] = "line\n"
        report["attachments"] = [
            {
                "name": "screenshot.png",
                "kind": "screenshot",
                "mime": "image/png",
                "data_base64": base64.b64encode(b"fake png bytes").decode(),
            },
            {
                "name": "pass000_color.png",
                "kind": "color_attachment",
                "mime": "image/png",
                "data_base64": base64.b64encode(b"fake color bytes").decode(),
            },
        ]
        status, data = self.post_report(report)
        self.assertEqual(status, 201, data)
        result = json.loads(data)
        status, fetched = self.request(
            "GET", f"/v1/reports/{result['id']}", headers={"X-Delete-Key": result["delete_key"]}
        )
        self.assertEqual(status, 200)
        body = json.loads(fetched)["report"]
        self.assertEqual(body["kind"], "manual")
        self.assertEqual(body["description"], report["description"])
        self.assertEqual(len(body["attachments"]), 2)
        for bad in (
            lambda r: r.update({"description": "x" * 4001}),
            lambda r: r.update({"description": "bad\x00text"}),
            lambda r: r["attachments"][0].update({"data_base64": "not base64!"}),
            lambda r: r["attachments"][0].update({"name": "../escape.png"}),
            lambda r: r["attachments"][0].update({"kind": "arbitrary"}),
            lambda r: r["attachments"][0].update({"mime": "text/plain"}),
            lambda r: r.update({"attachments": report["attachments"] * 33}),
            lambda r: r.update({"attachments": "not a list"}),
        ):
            bad_report = json.loads(json.dumps(report))
            bad(bad_report)
            status, _ = self.post_report(bad_report)
            self.assertEqual(status, 400)
        for kind in ("crash", "freeze", "device_lost", "out_of_memory", "launch_failed"):
            bad_report = sample_report(kind)
            bad_report["description"] = "free text"
            status, _ = self.post_report(bad_report)
            self.assertEqual(status, 400)
            bad_report = sample_report(kind)
            bad_report["attachments"] = report["attachments"]
            status, _ = self.post_report(bad_report)
            self.assertEqual(status, 400)
        bad_report = sample_report("freeze")
        bad_report["kind"] = "manual"
        status, _ = self.post_report(bad_report)
        self.assertEqual(status, 400)

    def test_rejects_bad_reports(self):
        bad_cases = []
        report = sample_report()
        report["extra"] = "x"
        bad_cases.append(report)
        report = sample_report()
        report["consent"]["granted"] = False
        bad_cases.append(report)
        report = sample_report()
        report["consent"]["version"] = 0
        bad_cases.append(report)
        report = sample_report()
        report["settings"]["unknown_setting"] = 1
        bad_cases.append(report)
        report = sample_report()
        report["settings"]["log_filter"] = "mine"
        bad_cases.append(report)
        report = sample_report()
        report["failure"]["thread"] = "C:/Users/Alice"
        bad_cases.append(report)
        report = sample_report()
        report["failure"]["frames"] = []
        bad_cases.append(report)
        report = sample_report()
        report["failure"]["frames"][0]["module"] = "C:/Users/Alice/module.dll"
        bad_cases.append(report)
        report = sample_report()
        report["hardware"]["memory_gib"] = 16384
        bad_cases.append(report)
        report = sample_report()
        report["game"]["version"] = "1.0 beta with user text"
        bad_cases.append(report)
        report = sample_report("freeze")
        report["failure"]["elapsed_s"] = 1
        report["failure"]["still_s"] = 2
        bad_cases.append(report)
        report = sample_report()
        report["platform"]["os_version"] = "<script>"
        bad_cases.append(report)
        for index, report in enumerate(bad_cases):
            status, data = self.post_report(report)
            self.assertEqual(status, 400, (index, data))

    def test_only_exact_schema_fields(self):
        report = sample_report()
        report["build"]["extra"] = "x"
        status, _ = self.post_report(report)
        self.assertEqual(status, 400)
        report = sample_report()
        report["game"] = None
        status, _ = self.post_report(report)
        self.assertEqual(status, 201)

    def test_rate_limit(self):
        self.config.hourly_per_ip = 1
        self.app.limiter.hourly_per_ip = 1
        status, _ = self.post_report(sample_report(), headers={"X-Real-IP": "203.0.113.1"})
        self.assertEqual(status, 201)
        status, data = self.post_report(sample_report(), headers={"X-Real-IP": "203.0.113.1"})
        self.assertEqual(status, 429, data)
        status, _ = self.post_report(sample_report(), headers={"X-Real-IP": "203.0.113.2"})
        self.assertEqual(status, 201)

    def test_retention_cleanup(self):
        report_id, _ = self.app.store.add(sample_report(), now=1000)
        current, _ = self.app.store.add(sample_report(), now=1000 + 91 * 86400)
        deleted = self.app.store.cleanup(90, now=1000 + 91 * 86400)
        self.assertEqual(deleted, 1)
        self.assertIsNone(self.app.store.get(report_id))
        self.assertIsNotNone(self.app.store.get(current))

    def test_admin_auth_and_delete(self):
        status, _ = self.request("GET", "/", admin=True)
        self.assertEqual(status, 503)
        self.app.config.admin_token = "test-token"
        status, _ = self.request("GET", "/", admin=True)
        self.assertEqual(status, 401)
        status, data = self.post_report(sample_report())
        report_id = json.loads(data)["id"]
        status, page = self.request("GET", "/", headers={"Authorization": "Bearer test-token"}, admin=True)
        self.assertEqual(status, 200)
        self.assertIn(report_id, page.decode("utf-8"))
        status, page = self.request("GET", f"/report/{report_id}", headers={"Authorization": "Bearer test-token"}, admin=True)
        self.assertEqual(status, 200)
        self.assertIn("SIGSEGV", page.decode("utf-8"))
        status, _ = self.request("POST", f"/delete/{report_id}", headers={"Authorization": "Bearer test-token"}, admin=True)
        self.assertEqual(status, 303)
        self.assertIsNone(self.app.store.get(report_id))

    def test_settings_allowlist_matches_client(self):
        source = Path(__file__).resolve().parents[2] / "src/yuzu/crash_report.cpp"
        text = source.read_text(encoding="utf-8")
        start = text.index("constexpr auto SettingNames")
        block = text[start:text.index("});", start)]
        import re
        names = set(re.findall(r'"([a-z0-9_]+)"', block))
        self.assertEqual(names, set(server.SETTING_NAMES))
        header = (Path(__file__).resolve().parents[2] / "src/yuzu/crash_report.h").read_text(
            encoding="utf-8"
        )
        match = re.search(r"PolicyVersion\s*=\s*(\d+)", header)
        self.assertIsNotNone(match)
        self.assertEqual(int(match.group(1)), server.POLICY_VERSION)


class FakeGitHub(http.server.BaseHTTPRequestHandler):
    def log_message(self, format, *args):
        return

    def send_json(self, status, value):
        body = json.dumps(value).encode("utf-8")
        self.send_response(status)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_POST(self):
        length = int(self.headers.get("Content-Length", "0"))
        form = urllib.parse.parse_qs(self.rfile.read(length).decode("utf-8"))
        code = form.get("code", [""])[0]
        tokens = {"member": "gho_member", "outsider": "gho_outsider"}
        if self.path == "/login/oauth/access_token" and code in tokens:
            self.send_json(200, {"access_token": tokens[code], "token_type": "bearer"})
        else:
            self.send_json(200, {"error": "bad_verification_code"})

    def do_GET(self):
        header = self.headers.get("Authorization", "")
        token = header[7:] if header.startswith("Bearer ") else ""
        users = {"gho_member": "alice", "gho_outsider": "bob"}
        if token not in users:
            self.send_json(401, {"message": "Bad credentials"})
            return
        if self.path == "/user":
            self.send_json(200, {"login": users[token]})
            return
        if self.path.startswith("/user/memberships/orgs/"):
            org = urllib.parse.unquote(self.path[len("/user/memberships/orgs/"):])
            if token == "gho_member" and org == "Eglantine-Community":
                self.send_json(200, {"state": "active", "organization": {"login": org}})
            else:
                self.send_json(404, {"message": "Not Found"})
            return
        if self.path.startswith("/user/orgs"):
            self.send_json(
                200,
                [{"login": "Eglantine-Community"}]
                if token == "gho_member"
                else [],
            )
            return
        self.send_json(404, {"message": "Not Found"})


class GitHubAdminTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.github = http.server.ThreadingHTTPServer(("127.0.0.1", 0), FakeGitHub)
        self.github_thread = threading.Thread(target=self.github.serve_forever, daemon=True)
        self.github_thread.start()
        github_url = f"http://127.0.0.1:{self.github.server_address[1]}"
        environ = {
            "CRASH_REPORTS_DATA_DIR": self.tmp.name,
            "CRASH_REPORTS_TRUST_PROXY": "1",
            "CRASH_REPORTS_HOURLY_PER_IP": "30",
            "CRASH_REPORTS_AUTOMATIC_PER_DAY": "2000",
            "CRASH_REPORTS_PUBLIC_URL": "https://reports.example.test",
            "CRASH_REPORTS_CONTACT": "https://github.com/example/issues",
            "CRASH_REPORTS_ADMIN_TOKEN": "admin-secret-token",
            "CRASH_REPORTS_SESSION_SECRET": "test-session-secret",
            "CRASH_REPORTS_GITHUB_CLIENT_ID": "client-id",
            "CRASH_REPORTS_GITHUB_CLIENT_SECRET": "client-secret",
            "CRASH_REPORTS_GITHUB_ORGS": "Eglantine-Community",
            "CRASH_REPORTS_GITHUB_API": github_url,
            "CRASH_REPORTS_GITHUB_OAUTH": github_url + "/login/oauth/access_token",
            "CRASH_REPORTS_GITHUB_AUTHORIZE": github_url + "/login/oauth/authorize",
        }
        self.config = server.Config(environ)
        self.app = server.App(self.config)
        self.upload = server.ThreadedServer(("127.0.0.1", 0), server.UploadHandler, self.app)
        self.admin = server.ThreadedServer(("127.0.0.1", 0), server.AdminHandler, self.app)
        self.threads = [
            threading.Thread(target=self.upload.serve_forever, daemon=True),
            threading.Thread(target=self.admin.serve_forever, daemon=True),
        ]
        for thread in self.threads:
            thread.start()

    def tearDown(self):
        self.upload.shutdown()
        self.admin.shutdown()
        self.github.shutdown()
        self.upload.server_close()
        self.admin.server_close()
        self.github.server_close()
        self.app.store.close()
        self.tmp.cleanup()

    def admin_request(self, method, path, headers=None, body=None):
        connection = http.client.HTTPConnection(*self.admin.server_address, timeout=5)
        payload = json.dumps(body).encode("utf-8") if body is not None else None
        all_headers = dict(headers or {})
        if payload is not None:
            all_headers.setdefault("Content-Type", "application/json")
        connection.request(method, path, body=payload, headers=all_headers)
        response = connection.getresponse()
        data = response.read()
        response_headers = response.getheaders()
        connection.close()
        return response.status, response_headers, data

    def cookie_from(self, headers, name):
        for key, value in headers:
            if key.lower() == "set-cookie" and value.startswith(name + "="):
                return value.split(";", 1)[0]
        return None

    def login(self, code):
        status, headers, _ = self.admin_request("GET", "/auth/github/login")
        self.assertEqual(status, 302)
        location = dict((k.lower(), v) for k, v in headers)["location"]
        query = urllib.parse.parse_qs(urllib.parse.urlsplit(location).query)
        state = query["state"][0]
        state_cookie = self.cookie_from(headers, server.AdminHandler.state_cookie)
        self.assertIsNotNone(state_cookie)
        status, headers, body = self.admin_request(
            "GET",
            "/auth/github/callback?" + urllib.parse.urlencode({"code": code, "state": state}),
            headers={"Cookie": state_cookie},
        )
        return status, headers, body

    def add_manual_report(self):
        report = sample_report("freeze")
        report["kind"] = "manual"
        report["failure"] = {"code": "", "where": "", "thread": "", "frames": []}
        report["description"] = "The minimap is black after entering a city."
        report["log"] = "line\n"
        report["attachments"] = [
            {
                "name": "screenshot.png",
                "kind": "screenshot",
                "mime": "image/png",
                "data_base64": base64.b64encode(b"fake png bytes").decode(),
            }
        ]
        report_id, _ = self.app.store.add(report)
        return report_id

    def test_frontend_login_and_agent_api(self):
        report_id = self.add_manual_report()
        status, headers, _ = self.admin_request("GET", "/")
        self.assertEqual(status, 302)
        self.assertIn("/auth/github/login", dict(headers)["Location"])
        status, _, _ = self.admin_request(
            "GET",
            "/",
            headers={"X-Real-IP": "203.0.113.9", "Authorization": "Bearer admin-secret-token"},
        )
        self.assertIn(status, (401, 403))
        status, headers, _ = self.login("member")
        self.assertEqual(status, 302)
        session = self.cookie_from(headers, server.AdminHandler.session_cookie)
        self.assertIsNotNone(session)
        status, _, page = self.admin_request("GET", "/", headers={"Cookie": session})
        self.assertEqual(status, 200)
        self.assertIn(report_id, page.decode())
        self.assertIn("The minimap is black", page.decode())
        status, _, page = self.admin_request(
            "GET", f"/report/{report_id}", headers={"Cookie": session}
        )
        self.assertEqual(status, 200)
        self.assertIn("data:image/png;base64,", page.decode())
        self.assertIn("Description", page.decode())
        status, _, body = self.admin_request("GET", "/api/me", headers={"Cookie": session})
        self.assertEqual(status, 200)
        self.assertEqual(json.loads(body)["login"], "alice")
        status, _, body = self.admin_request("GET", "/api/reports", headers={"Cookie": session})
        self.assertEqual(status, 200)
        listing = json.loads(body)
        self.assertEqual(listing["total"], 1)
        self.assertEqual(listing["reports"][0]["description"], "The minimap is black after entering a city.")
        self.assertEqual(listing["reports"][0]["attachment_count"], 1)
        status, _, body = self.admin_request(
            "GET", f"/api/reports/{report_id}", headers={"Cookie": session}
        )
        self.assertEqual(status, 200)
        detail = json.loads(body)
        self.assertEqual(detail["report"]["description"], "The minimap is black after entering a city.")
        status, _, body = self.admin_request(
            "GET", f"/api/reports/{report_id}/attachments/0", headers={"Cookie": session}
        )
        self.assertEqual(status, 200)
        self.assertEqual(body, b"fake png bytes")
        agent_headers = {"X-Real-IP": "203.0.113.9", "Authorization": "Bearer gho_member"}
        status, _, body = self.admin_request("GET", "/api/reports", headers=agent_headers)
        self.assertEqual(status, 200, body)
        status, _, body = self.admin_request("GET", "/api/me", headers=agent_headers)
        self.assertEqual(status, 200)
        self.assertEqual(json.loads(body)["login"], "alice")
        status, _, body = self.admin_request(
            "GET", "/api/reports", headers={"Authorization": "Bearer gho_outsider"}
        )
        self.assertEqual(status, 403)
        self.assertEqual(json.loads(body)["error"]["code"], "github_forbidden")
        status, _, body = self.admin_request(
            "GET", "/api/reports", headers={"Authorization": "Bearer wrong-token"}
        )
        self.assertEqual(status, 401)
        status, _, _ = self.admin_request(
            "DELETE", f"/api/reports/{report_id}", headers=agent_headers
        )
        self.assertEqual(status, 204)
        self.assertIsNone(self.app.store.get(report_id))
        second_id = self.add_manual_report()
        status, _, _ = self.admin_request(
            "POST",
            f"/delete/{second_id}",
            headers={"Cookie": session, "Origin": "https://evil.example"},
        )
        self.assertEqual(status, 403)
        self.assertIsNotNone(self.app.store.get(second_id))
        status, _, _ = self.admin_request(
            "POST",
            f"/delete/{second_id}",
            headers={"Cookie": session, "Origin": "https://reports.example.test"},
        )
        self.assertEqual(status, 303)
        self.assertIsNone(self.app.store.get(second_id))

    def test_outsider_and_bad_state_are_rejected(self):
        status, headers, body = self.login("outsider")
        self.assertEqual(status, 403)
        self.assertIn(b"not a member", body)
        self.assertIsNone(self.cookie_from(headers, server.AdminHandler.session_cookie))
        status, headers, _ = self.admin_request("GET", "/auth/github/login")
        state_cookie = self.cookie_from(headers, server.AdminHandler.state_cookie)
        status, _, _ = self.admin_request(
            "GET",
            "/auth/github/callback?code=member&state=wrong",
            headers={"Cookie": state_cookie},
        )
        self.assertEqual(status, 400)

    def test_direct_admin_token_still_works(self):
        report_id = self.add_manual_report()
        status, _, page = self.admin_request(
            "GET", "/", headers={"Authorization": "Bearer admin-secret-token"}
        )
        self.assertEqual(status, 200)
        self.assertIn(report_id, page.decode())
        status, _, _ = self.admin_request(
            "POST", f"/delete/{report_id}", headers={"Authorization": "Bearer admin-secret-token"}
        )
        self.assertEqual(status, 303)
        self.assertIsNone(self.app.store.get(report_id))


if __name__ == "__main__":
    unittest.main()
