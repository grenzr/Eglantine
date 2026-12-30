#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

import base64
import datetime as dt
import http.client
import http.server
import json
import sqlite3
import tempfile
import threading
import time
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
    if kind == "crash":
        failure["access"] = "read"
        failure["error"] = "access_violation"
    else:
        failure["access"] = ""
        failure["error"] = ""
    failure["gpu_fault"] = "read_invalid" if kind == "device_lost" else ""
    failure["threads"] = []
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
            "available_gib": 8,
            "pagefile_gib": 4,
            "gpu": "NVIDIA GeForce RTX 3070",
            "gpu_driver": "570.86",
            "gpu_api": "Vulkan",
        },
        "failure": failure,
        "settings": {"resolution_setup": 2, "use_multi_core": True},
        "consent": {"granted": True, "version": 10},
    }


class ServerTest(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.symbols_dir = Path(self.tmp.name) / "symbols"
        self.symbols_dir.mkdir()
        symbolizer = Path(self.tmp.name) / "fake-symbolizer"
        symbolizer.write_text(
            "#!/usr/bin/env python3\n"
            "import sys\n"
            "args = sys.argv[1:]\n"
            "address = args[-1].lower()\n"
            "if address == '0x1234':\n"
            "    print('DemoFunction')\n"
            "    print('/build/src/demo.cpp:123:4')\n"
            "else:\n"
            "    print('??')\n"
            "    print('??:0')\n",
            encoding="utf-8",
        )
        symbolizer.chmod(0o755)
        environ = {
            "CRASH_REPORTS_DATA_DIR": self.tmp.name,
            "CRASH_REPORTS_TRUST_PROXY": "1",
            "CRASH_REPORTS_HOURLY_PER_IP": "30",
            "CRASH_REPORTS_AUTOMATIC_PER_DAY": "2000",
            "CRASH_REPORTS_PUBLIC_URL": "https://reports.example.test",
            "CRASH_REPORTS_CONTACT": "https://github.com/example/issues",
            "CRASH_REPORTS_SYMBOL_DIR": str(self.symbols_dir),
            "CRASH_REPORTS_SYMBOLIZER": str(symbolizer),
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

    def request(self, method, path, body=None, headers=None, admin=False, form=False):
        address = self.admin.server_address if admin else self.upload.server_address
        connection = http.client.HTTPConnection(*address, timeout=5)
        all_headers = dict(headers or {})
        if body is None:
            payload = None
        elif form:
            payload = urllib.parse.urlencode(body).encode("utf-8")
            all_headers.setdefault("Content-Type", "application/x-www-form-urlencoded")
        else:
            payload = json.dumps(body).encode("utf-8")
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
        self.assertIn("Policy version 10", text)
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

    def test_accepts_legacy_report_versions(self):
        report = sample_report()
        report["consent"]["version"] = 6
        status, data = self.post_report(report)
        self.assertEqual(status, 201, data)

        for kind in ("crash", "freeze", "device_lost", "out_of_memory", "launch_failed"):
            legacy = sample_report(kind)
            legacy["consent"]["version"] = 3
            legacy["hardware"].pop("available_gib")
            legacy["hardware"].pop("pagefile_gib")
            legacy["failure"].pop("access")
            legacy["failure"].pop("error")
            legacy["failure"].pop("gpu_fault")
            legacy["failure"].pop("threads")
            status, data = self.post_report(legacy)
            self.assertEqual(status, 201, (kind, data))

        for version in (2, 11, True):
            report = sample_report()
            report["consent"]["version"] = version
            status, _ = self.post_report(report)
            self.assertEqual(status, 400, version)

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
        report["failure"] = {"code": "", "where": "", "thread": "", "access": "", "error": "", "gpu_fault": "", "frames": [], "threads": []}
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
            described = sample_report(kind)
            described["description"] = "free text"
            status, data = self.post_report(described)
            self.assertEqual(status, 201, data)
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
        report = sample_report()
        report["hardware"]["available_gib"] = 513
        bad_cases.append(report)
        report = sample_report()
        report["hardware"]["pagefile_gib"] = -1
        bad_cases.append(report)
        report = sample_report()
        report["failure"]["access"] = "arbitrary"
        bad_cases.append(report)
        report = sample_report()
        report["failure"]["error"] = "arbitrary"
        bad_cases.append(report)
        report = sample_report()
        report["failure"]["access"] = ""
        bad_cases.append(report)
        report = sample_report("freeze")
        report["failure"]["error"] = "access_violation"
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
        self.app.store.add_message(report_id, "maintainer", "alice", "old message", now=1000)
        self.app.store.add_message(current, "maintainer", "alice", "new message", now=1000)
        deleted = self.app.store.cleanup(90, now=1000 + 91 * 86400)
        self.assertEqual(deleted, 1)
        self.assertIsNone(self.app.store.get(report_id))
        self.assertIsNotNone(self.app.store.get(current))
        with self.app.store.lock:
            old_messages = self.app.store.db.execute(
                "SELECT count(*) FROM messages WHERE report_id = ?", (report_id,)
            ).fetchone()[0]
            new_messages = self.app.store.db.execute(
                "SELECT count(*) FROM messages WHERE report_id = ?", (current,)
            ).fetchone()[0]
        self.assertEqual(old_messages, 0)
        self.assertEqual(new_messages, 1)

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

    def test_admin_sort_filter_and_system_summary(self):
        self.app.config.admin_token = "test-token"
        auth = {"Authorization": "Bearer test-token"}
        windows = sample_report()
        windows["platform"] = {"os": "windows", "os_version": "Windows 11", "arch": "x86_64"}
        windows["hardware"]["gpu"] = "AMD Radeon RX 6800"
        windows["hardware"]["gpu_driver"] = "24.12.1"
        windows["hardware"]["gpu_api"] = "Vulkan"
        windows_id, _ = self.app.store.add(windows, now=2000)
        linux = sample_report("freeze")
        linux["platform"] = {"os": "linux", "os_version": "Ubuntu 24.04", "arch": "x86_64"}
        linux["hardware"]["gpu"] = "NVIDIA GeForce RTX 3070"
        linux_id, _ = self.app.store.add(linux, now=1000)
        manual = sample_report("freeze")
        manual["kind"] = "manual"
        manual["failure"] = {"code": "", "where": "", "thread": "", "access": "", "error": "", "gpu_fault": "", "frames": [], "threads": []}
        manual["description"] = "Colours are wrong in this scene."
        manual["platform"] = {"os": "linux", "os_version": "Fedora 41", "arch": "x86_64"}
        manual["hardware"]["gpu"] = "Intel Arc A770"
        manual["attachments"] = [
            {
                "name": "screenshot.png",
                "kind": "screenshot",
                "mime": "image/png",
                "data_base64": base64.b64encode(b"fake png bytes").decode(),
            }
        ]
        manual_id, _ = self.app.store.add(manual, now=3000)

        status, data = self.request("GET", "/api/reports?sort=os&dir=asc", headers=auth, admin=True)
        self.assertEqual(status, 200)
        listing = json.loads(data)
        self.assertEqual(
            [item["id"] for item in listing["reports"]],
            [manual_id, linux_id, windows_id],
        )
        status, data = self.request("GET", "/api/reports?sort=gpu&dir=desc", headers=auth, admin=True)
        self.assertEqual(status, 200)
        self.assertEqual(
            [item["id"] for item in json.loads(data)["reports"]],
            [linux_id, manual_id, windows_id],
        )
        status, data = self.request("GET", "/api/reports?os=windows", headers=auth, admin=True)
        self.assertEqual(status, 200)
        listing = json.loads(data)
        self.assertEqual([item["id"] for item in listing["reports"]], [windows_id])
        summary = listing["reports"][0]
        self.assertEqual(summary["os"], "windows")
        self.assertEqual(summary["os_version"], "Windows 11")
        self.assertEqual(summary["arch"], "x86_64")
        self.assertEqual(summary["gpu"], "AMD Radeon RX 6800")
        self.assertEqual(summary["gpu_driver"], "24.12.1")
        self.assertEqual(summary["gpu_api"], "Vulkan")
        self.assertEqual(summary["cpu"], "AMD Ryzen 7 5800X")
        self.assertEqual(summary["memory_gib"], 16)
        self.assertEqual(summary["state"], "running")
        self.assertEqual(summary["build_channel"], "stable")
        self.assertEqual(summary["game_title"], "Super Mario Odyssey")
        status, data = self.request(
            "GET",
            "/api/reports?gpu=" + urllib.parse.quote("amd radeon rx 6800"),
            headers=auth,
            admin=True,
        )
        self.assertEqual(status, 200)
        self.assertEqual(
            [item["id"] for item in json.loads(data)["reports"]],
            [windows_id],
        )
        status, page = self.request("GET", "/?sort=os&dir=asc", headers=auth, admin=True)
        self.assertEqual(status, 200)
        html_page = page.decode("utf-8")
        self.assertIn("AMD Radeon RX 6800", html_page)
        self.assertIn("Windows 11", html_page)
        self.assertIn("Super Mario Odyssey", html_page)
        self.assertIn("sort=gpu", html_page)
        self.assertIn("Images appear only on manual bug reports", html_page)
        status, page = self.request(
            "GET", f"/report/{windows_id}", headers=auth, admin=True
        )
        self.assertEqual(status, 200)
        detail = page.decode("utf-8")
        for expected in (
            "System",
            "Windows 11",
            "AMD Ryzen 7 5800X",
            "AMD Radeon RX 6800",
            "24.12.1",
            "16 GiB",
            "Super Mario Odyssey",
            "SIGSEGV",
            "Automatic reports never include screenshots",
        ):
            self.assertIn(expected, detail)
        self.assertLess(detail.index("System"), detail.index("Failure"))
        status, page = self.request(
            "GET", f"/report/{manual_id}", headers=auth, admin=True
        )
        self.assertEqual(status, 200)
        manual_page = page.decode("utf-8")
        self.assertIn("data:image/png;base64,", manual_page)
        self.assertLess(manual_page.index("System"), manual_page.index("Description"))

    def test_detail_identifies_log_errors(self):
        self.app.config.admin_token = "test-token"
        report = sample_report()
        report["log"] = "\n".join(
            [
                "[   1.000000] Core <Info> loader.cpp:10:Load: started",
                "[   2.000000] Render <Warning> pipeline.cpp:20:Build: slow shader",
                "[   3.000000] Service <Error> crypto.cpp:30:Decrypt: failed",
                "[   4.000000] Core <Critical> kernel.cpp:40:Run: fatal condition",
                "[   5.000000] Service.Nvnflinger <Info> display.cpp:50:Poll: [nvn] tick",
            ]
        )
        report_id, _ = self.app.store.add(report)
        status, page = self.request(
            "GET",
            f"/report/{report_id}",
            headers={"Authorization": "Bearer test-token"},
            admin=True,
        )
        self.assertEqual(status, 200)
        html_page = page.decode("utf-8")
        self.assertIn("Errors in log", html_page)
        self.assertIn("Line 3", html_page)
        self.assertIn("Line 4", html_page)
        self.assertIn("1 error", html_page)
        self.assertIn("1 critical", html_page)
        self.assertIn("1 warning", html_page)
        self.assertIn('class="log-line log-error"', html_page)
        self.assertIn('class="log-line log-critical"', html_page)
        self.assertIn('class="log-line log-warning"', html_page)
        self.assertIn("Sort by type", html_page)
        self.assertIn("Latest → oldest", html_page)
        self.assertIn("log_sort=newest", html_page)
        self.assertIn("log_type=error", html_page)
        self.assertIn("Delete report", html_page)
        self.assertLess(html_page.index("Delete report"), html_page.index("System"))
        status, page = self.request(
            "GET",
            f"/report/{report_id}?log_type=critical",
            headers={"Authorization": "Bearer test-token"},
            admin=True,
        )
        self.assertEqual(status, 200)
        filtered = page.decode("utf-8")
        self.assertIn("Showing 1 of 5 lines", filtered)
        self.assertIn('id="log-4"', filtered)
        self.assertNotIn('id="log-1"', filtered)
        self.assertNotIn('id="log-3"', filtered)
        status, page = self.request(
            "GET",
            f"/report/{report_id}?log_type=nvn",
            headers={"Authorization": "Bearer test-token"},
            admin=True,
        )
        self.assertEqual(status, 200)
        nvn_page = page.decode("utf-8")
        self.assertIn('id="log-5"', nvn_page)
        self.assertNotIn('id="log-1"', nvn_page)
        status, page = self.request(
            "GET",
            f"/report/{report_id}?log_sort=type",
            headers={"Authorization": "Bearer test-token"},
            admin=True,
        )
        self.assertEqual(status, 200)
        sorted_page = page.decode("utf-8")
        self.assertLess(sorted_page.index('id="log-4"'), sorted_page.index('id="log-3"'))
        self.assertLess(sorted_page.index('id="log-3"'), sorted_page.index('id="log-2"'))
        self.assertLess(sorted_page.index('id="log-2"'), sorted_page.index('id="log-1"'))
        status, page = self.request(
            "GET",
            f"/report/{report_id}?log_sort=newest",
            headers={"Authorization": "Bearer test-token"},
            admin=True,
        )
        self.assertEqual(status, 200)
        newest_page = page.decode("utf-8")
        self.assertLess(newest_page.index('id="log-5"'), newest_page.index('id="log-4"'))
        self.assertLess(newest_page.index('id="log-4"'), newest_page.index('id="log-3"'))
        self.assertLess(newest_page.index('id="log-3"'), newest_page.index('id="log-2"'))
        self.assertLess(newest_page.index('id="log-2"'), newest_page.index('id="log-1"'))
        status, page = self.request(
            "GET",
            f"/delete/{report_id}",
            headers={"Authorization": "Bearer test-token"},
            admin=True,
        )
        self.assertEqual(status, 200)
        confirm = page.decode("utf-8")
        self.assertIn("permanently deletes", confirm)
        self.assertIn("Yes, delete report permanently", confirm)
        self.assertIsNotNone(self.app.store.get(report_id))
        no_error = sample_report()
        no_error["log"] = "[   1.000000] Core <Info> loader.cpp:10:Load: clean\n"
        clean_id, _ = self.app.store.add(no_error)
        status, page = self.request(
            "GET",
            f"/report/{clean_id}",
            headers={"Authorization": "Bearer test-token"},
            admin=True,
        )
        self.assertEqual(status, 200)
        self.assertIn("No Warning, Error or Critical log entries were found.", page.decode("utf-8"))

    def test_admin_sorts_log_metrics(self):
        self.app.config.admin_token = "test-token"
        auth = {"Authorization": "Bearer test-token"}
        busy = sample_report()
        busy["log"] = "\n".join(
            [
                "[1.000000] Core <Info> a.cpp:1:fn: ok",
                "[2.000000] Core <Error> a.cpp:2:fn: fail one",
                "[3.000000] Core <Error> a.cpp:3:fn: fail two",
                "[4.000000] Core <Critical> a.cpp:4:fn: fatal",
                "[5.000000] Core <Info> a.cpp:5:fn: [nvn] line one",
                "[6.000000] Core <Info> a.cpp:6:fn: [nvn] line two",
                "[7.000000] Service.Nvnflinger <Info> a.cpp:7:fn: third nvn",
                "[8.000000] Render <Warning> a.cpp:8:fn: warn",
            ]
        )
        busy_id, _ = self.app.store.add(busy, now=1000)
        some = sample_report()
        some["log"] = (
            "[1.000000] Core <Error> a.cpp:1:fn: one\n"
            "[2.000000] Core <Info> a.cpp:2:fn: [nvn] one\n"
        )
        some_id, _ = self.app.store.add(some, now=2000)
        clean_id, _ = self.app.store.add(sample_report(), now=3000)

        status, data = self.request(
            "GET", "/api/reports?sort=errors&dir=desc", headers=auth, admin=True
        )
        self.assertEqual(status, 200)
        listing = json.loads(data)
        self.assertEqual(
            [item["id"] for item in listing["reports"]],
            [busy_id, some_id, clean_id],
        )
        summary = listing["reports"][0]
        self.assertEqual(summary["log_warnings"], 1)
        self.assertEqual(summary["log_errors"], 2)
        self.assertEqual(summary["log_criticals"], 1)
        self.assertEqual(summary["log_nvn_lines"], 3)
        self.assertGreater(summary["log_bytes"], 0)
        status, data = self.request(
            "GET", "/api/reports?sort=criticals&dir=desc", headers=auth, admin=True
        )
        self.assertEqual(status, 200)
        self.assertEqual(
            [item["id"] for item in json.loads(data)["reports"]],
            [busy_id, clean_id, some_id],
        )
        status, data = self.request(
            "GET", "/api/reports?sort=nvn&dir=desc", headers=auth, admin=True
        )
        self.assertEqual(status, 200)
        self.assertEqual(
            [item["id"] for item in json.loads(data)["reports"]],
            [busy_id, some_id, clean_id],
        )
        status, page = self.request("GET", "/?sort=errors&dir=desc", headers=auth, admin=True)
        self.assertEqual(status, 200)
        html_page = page.decode("utf-8")
        for expected in ("sort=criticals", "sort=nvn", "NVN log", ">2</span>"):
            self.assertIn(expected, html_page)

    def test_agent_api_granularity_and_sidebar(self):
        self.app.config.admin_token = "test-token"
        auth = {"Authorization": "Bearer test-token"}
        base = 1_767_225_600
        crash = sample_report()
        crash["build"] = {"tag": "v1.2.0", "commit": "b" * 40, "channel": "daily"}
        crash["platform"] = {"os": "windows", "os_version": "Windows 11", "arch": "x86_64"}
        crash["hardware"]["gpu"] = "AMD Radeon RX 6800"
        crash["hardware"]["memory_gib"] = 32
        crash["state"] = "running"
        crash["game"] = {"program_id": "0100000000010000", "version": "1.0.0"}
        crash["log"] = "\n".join(
            [
                "[1.000000] Core <Info> a.cpp:1:fn: start [nvn]",
                "[2.000000] Core <Error> a.cpp:2:fn: first error",
                "[3.000000] Core <Error> a.cpp:3:fn: second error",
                "[4.000000] Core <Critical> a.cpp:4:fn: fatal",
                "[5.000000] Core <Warning> a.cpp:5:fn: warning",
            ]
        )
        crash_id, _ = self.app.store.add(crash, now=base)
        manual = sample_report("freeze")
        manual["kind"] = "manual"
        manual["failure"] = {"code": "", "where": "", "thread": "", "access": "", "error": "", "gpu_fault": "", "frames": [], "threads": []}
        manual["build"] = {"tag": "v1.1.0", "commit": "c" * 40, "channel": "stable"}
        manual["platform"] = {"os": "linux", "os_version": "Ubuntu 24.04", "arch": "arm64"}
        manual["hardware"]["gpu"] = "NVIDIA GeForce RTX 3070"
        manual["hardware"]["memory_gib"] = 16
        manual["state"] = "menu"
        manual["game"] = {"program_id": "0100000000020000", "version": "2.0.0"}
        manual["description"] = "visual bug"
        manual["attachments"] = [
            {
                "name": "screenshot.png",
                "kind": "screenshot",
                "mime": "image/png",
                "data_base64": base64.b64encode(b"fake png bytes").decode(),
            }
        ]
        manual["log"] = "[1.000000] Core <Warning> b.cpp:1:fn: warn [nvn]\n"
        manual_id, _ = self.app.store.add(manual, now=base + 3600)
        freeze = sample_report("freeze")
        freeze["build"] = {"tag": "v1.1.0", "commit": "d" * 40, "channel": "stable"}
        freeze["platform"] = {"os": "linux", "os_version": "Fedora 41", "arch": "x86_64"}
        freeze["hardware"]["gpu"] = "Intel Arc A770"
        freeze["hardware"]["memory_gib"] = 16
        freeze["state"] = "loading"
        freeze["game"] = None
        freeze_id, _ = self.app.store.add(freeze, now=base + 7200)

        status, body = self.request("GET", "/api/capabilities", headers=auth, admin=True)
        self.assertEqual(status, 200)
        capabilities = json.loads(body)
        self.assertIn("min_errors", capabilities["min_filters"])
        self.assertIn("log_errors", capabilities["summary_fields"])
        self.assertIn("newest", capabilities["log_sorts"])

        def listing(query):
            status, body = self.request(
                "GET", "/api/reports?" + query, headers=auth, admin=True
            )
            self.assertEqual(status, 200, body)
            return json.loads(body)

        self.assertEqual(
            [item["id"] for item in listing("arch=arm64")["reports"]], [manual_id]
        )
        self.assertEqual(
            [item["id"] for item in listing("build=v1.2.0")["reports"]], [crash_id]
        )
        self.assertEqual(
            [item["id"] for item in listing("channel=daily")["reports"]], [crash_id]
        )
        self.assertEqual(
            [item["id"] for item in listing("state=loading")["reports"]], [freeze_id]
        )
        self.assertEqual(
            [item["id"] for item in listing("program_id=0100000000020000")["reports"]],
            [manual_id],
        )
        self.assertEqual(
            [item["id"] for item in listing("min_errors=1")["reports"]], [crash_id]
        )
        self.assertEqual(
            [item["id"] for item in listing("max_errors=0")["reports"]],
            [freeze_id, manual_id],
        )
        self.assertEqual(
            [item["id"] for item in listing("has_log=1")["reports"]],
            [manual_id, crash_id],
        )
        self.assertEqual(
            [item["id"] for item in listing("has_images=1")["reports"]], [manual_id]
        )
        self.assertEqual(
            [item["id"] for item in listing("min_memory=24")["reports"]], [crash_id]
        )
        self.assertEqual(
            [item["id"] for item in listing("max_memory=16")["reports"]],
            [freeze_id, manual_id],
        )
        since = dt.datetime.fromtimestamp(base + 1800, tz=dt.UTC).isoformat()
        until = dt.datetime.fromtimestamp(base + 3600, tz=dt.UTC).isoformat()
        self.assertEqual(
            [item["id"] for item in listing("since=" + urllib.parse.quote(since))["reports"]],
            [freeze_id, manual_id],
        )
        self.assertEqual(
            [item["id"] for item in listing("until=" + urllib.parse.quote(until))["reports"]],
            [crash_id],
        )
        self.assertEqual(
            [item["id"] for item in listing("sort=memory&dir=desc")["reports"]],
            [crash_id, freeze_id, manual_id],
        )
        fields = listing("fields=id,os,log_errors")
        self.assertEqual(fields["fields"], ["id", "os", "log_errors"])
        self.assertEqual(set(fields["reports"][0].keys()), {"id", "os", "log_errors"})
        status, body = self.request(
            "GET", "/api/reports?fields=bogus", headers=auth, admin=True
        )
        self.assertEqual(status, 400)
        self.assertEqual(json.loads(body)["error"]["code"], "invalid_request")

        status, body = self.request(
            "GET", f"/api/reports/{crash_id}?include_log=0", headers=auth, admin=True
        )
        self.assertEqual(status, 200)
        detail = json.loads(body)
        self.assertNotIn("log", detail["report"])
        self.assertEqual(detail["log_metrics"]["errors"], 2)
        self.assertEqual(detail["log_metrics"]["criticals"], 1)
        status, body = self.request(
            "GET", f"/api/reports/{manual_id}?include_attachments=0",
            headers=auth, admin=True,
        )
        self.assertEqual(status, 200)
        attachment = json.loads(body)["report"]["attachments"][0]
        self.assertNotIn("data_base64", attachment)
        self.assertEqual(attachment["bytes"], len(b"fake png bytes"))
        status, body = self.request(
            "GET",
            f"/api/reports/{crash_id}?log_type=error&log_sort=newest",
            headers=auth,
            admin=True,
        )
        self.assertEqual(status, 200)
        detail = json.loads(body)
        filtered_log = detail["report"]["log"]
        self.assertIn("second error", filtered_log)
        self.assertIn("first error", filtered_log)
        self.assertLess(filtered_log.index("second error"), filtered_log.index("first error"))
        self.assertNotIn("fatal", filtered_log)
        self.assertEqual(detail["log_view"]["matched_lines"], 2)
        status, body = self.request(
            "GET",
            f"/api/reports/{crash_id}/log?log_type=nvn&log_sort=type&limit=1&offset=0",
            headers=auth,
            admin=True,
        )
        self.assertEqual(status, 200)
        log_page = json.loads(body)
        self.assertEqual(log_page["total_lines"], 5)
        self.assertEqual(log_page["matched_lines"], 1)
        self.assertEqual(log_page["returned_lines"], 1)
        self.assertEqual(log_page["lines"][0]["number"], 1)
        self.assertTrue(log_page["lines"][0]["nvn"])

        status, page = self.request("GET", "/", headers=auth, admin=True)
        self.assertEqual(status, 200)
        html_page = page.decode("utf-8")
        self.assertIn('class="sidebar"', html_page)
        self.assertIn('class="side-button active" href="/"', html_page)
        self.assertIn('href="/agent"', html_page)
        self.assertIn('href="/status"', html_page)
        self.assertIn('href="/?kind=crash"', html_page)
        self.assertIn('href="/?min_errors=1"', html_page)
        status, page = self.request("GET", "/?kind=crash", headers=auth, admin=True)
        self.assertEqual(status, 200)
        self.assertIn('class="side-button active" href="/?kind=crash"', page.decode())
        status, page = self.request("GET", "/agent", headers=auth, admin=True)
        self.assertEqual(status, 200)
        agent_page = page.decode("utf-8")
        self.assertIn("Agent API", agent_page)
        self.assertIn("capabilities", agent_page)
        self.assertIn("include_log", agent_page)
        self.assertIn("min_errors", agent_page)
        self.assertIn('class="side-button active" href="/agent"', agent_page)
        status, page = self.request("GET", "/status", headers=auth, admin=True)
        self.assertEqual(status, 200)
        status_page = page.decode("utf-8")
        self.assertIn("Stored reports", status_page)
        self.assertIn("Report webhook", status_page)
        self.assertIn('class="side-button active" href="/status"', status_page)
        status, page = self.request(
            "GET", f"/report/{crash_id}", headers=auth, admin=True
        )
        self.assertEqual(status, 200)
        self.assertIn('class="sidebar"', page.decode("utf-8"))
        status, page = self.request(
            "GET", f"/delete/{crash_id}", headers=auth, admin=True
        )
        self.assertEqual(status, 200)
        self.assertIn('class="sidebar"', page.decode("utf-8"))

    def test_triage_assignee_messages_and_agent_api(self):
        self.app.config.admin_token = "test-token"
        auth = {"Authorization": "Bearer test-token"}
        report = sample_report()
        report["log"] = "[1.000000] Core <Error> a.cpp:1:fn: fail\n"
        status, data = self.post_report(report)
        self.assertEqual(status, 201, data)
        result = json.loads(data)
        report_id = result["id"]
        key = result["delete_key"]

        status, data = self.request(
            "GET", f"/v1/reports/{report_id}", headers={"X-Delete-Key": key}
        )
        self.assertEqual(status, 200)
        public = json.loads(data)
        self.assertEqual(public["status"], "unreviewed")
        self.assertEqual(public["status_label"], "Unreviewed")
        self.assertEqual(public["message_count"], 0)
        self.assertEqual(public["unread_messages"], 0)
        self.assertNotIn("assignee", public)

        status, data = self.request("GET", "/api/capabilities", headers=auth, admin=True)
        self.assertEqual(status, 200)
        caps = json.loads(data)
        self.assertEqual(caps["statuses"], list(server.REPORT_STATUSES))
        self.assertEqual(caps["status_labels"]["fixed_untested"], "Fixed, untested")
        self.assertEqual(caps["default_status"], "unreviewed")
        self.assertEqual(caps["message_max_length"], server.MAX_MESSAGE_CHARS)
        self.assertEqual(caps["notes_max_length"], server.MAX_NOTES_CHARS)
        self.assertIn("status", caps["string_filters"])
        self.assertIn("assignee", caps["sort_fields"])
        self.assertIn("message_count", caps["summary_fields"])
        self.assertIn("notes", caps["summary_fields"])
        self.assertIn("has_unread_messages", caps["bool_filters"])
        self.assertIn("has_notes", caps["bool_filters"])

        for bad_body in (
            {},
            {"status": "bogus"},
            {"assignee": "bad login!"},
            {"notes": 5},
            {"notes": "bad\x00text"},
            {"notes": "x" * (server.MAX_NOTES_CHARS + 1)},
            {"extra": 1},
        ):
            status, data = self.request(
                "PATCH", f"/api/reports/{report_id}", body=bad_body, headers=auth, admin=True
            )
            self.assertEqual(status, 400, (bad_body, data))
        status, data = self.request(
            "PATCH",
            f"/api/reports/{report_id}",
            body={
                "status": "Fixed, untested",
                "assignee": "alice",
                "notes": "Agent memory: suspect shader cache <script>alert(2)</script>",
            },
            headers=auth,
            admin=True,
        )
        self.assertEqual(status, 200, data)
        updated = json.loads(data)
        self.assertEqual(updated["status"], "fixed_untested")
        self.assertEqual(updated["status_label"], "Fixed, untested")
        self.assertEqual(updated["assignee"], "alice")
        self.assertEqual(
            updated["notes"], "Agent memory: suspect shader cache <script>alert(2)</script>"
        )
        self.assertEqual(updated["notes_updated_by"], "admin")
        self.assertTrue(updated["notes_updated_at"])
        status, data = self.request(
            "PATCH",
            f"/api/reports/{report_id}",
            body={"status": "not fixed"},
            headers=auth,
            admin=True,
        )
        self.assertEqual(status, 200)
        self.assertEqual(json.loads(data)["status"], "not_fixed")
        status, data = self.request(
            "PATCH",
            f"/api/reports/{report_id}",
            body={"status": "finished"},
            headers=auth,
            admin=True,
        )
        self.assertEqual(status, 200)

        status, data = self.request(
            "GET", "/api/reports?status=finished&assignee=ALICE", headers=auth, admin=True
        )
        self.assertEqual(status, 200)
        listing = json.loads(data)
        self.assertEqual([item["id"] for item in listing["reports"]], [report_id])
        summary = listing["reports"][0]
        self.assertEqual(summary["status"], "finished")
        self.assertEqual(summary["status_label"], "Finished")
        self.assertEqual(summary["assignee"], "alice")
        self.assertEqual(summary["message_count"], 0)
        self.assertEqual(summary["unread_messages"], 0)
        self.assertIn("suspect shader cache", summary["notes"])
        self.assertEqual(summary["notes_updated_by"], "admin")
        self.assertTrue(summary["notes_updated_at"])
        status, data = self.request(
            "GET", "/api/reports?has_assignee=1", headers=auth, admin=True
        )
        self.assertEqual([item["id"] for item in json.loads(data)["reports"]], [report_id])
        status, data = self.request(
            "GET", "/api/reports?has_notes=1", headers=auth, admin=True
        )
        self.assertEqual([item["id"] for item in json.loads(data)["reports"]], [report_id])
        status, data = self.request(
            "GET", "/api/reports?q=" + urllib.parse.quote("suspect shader cache"),
            headers=auth, admin=True,
        )
        self.assertEqual([item["id"] for item in json.loads(data)["reports"]], [report_id])
        status, data = self.request(
            "GET", "/api/reports?status=bogus", headers=auth, admin=True
        )
        self.assertEqual(status, 200)
        self.assertEqual(json.loads(data)["reports"], [])
        status, data = self.request(
            "GET", "/api/reports?sort=status&dir=desc", headers=auth, admin=True
        )
        self.assertEqual(status, 200)
        self.assertEqual(json.loads(data)["reports"][0]["id"], report_id)
        status, data = self.request(
            "GET", f"/api/reports/{report_id}", headers=auth, admin=True
        )
        detail = json.loads(data)
        self.assertEqual(detail["status"], "finished")
        self.assertEqual(detail["assignee"], "alice")
        self.assertEqual(detail["message_count"], 0)
        self.assertEqual(detail["unread_messages"], 0)
        self.assertIn("suspect shader cache", detail["notes"])
        self.assertEqual(detail["notes_updated_by"], "admin")
        self.assertTrue(detail["notes_updated_at"])

        for method, body in (("GET", None), ("POST", {"body": "hi"})):
            status, _ = self.request(method, f"/v1/reports/{report_id}/messages", body=body)
            self.assertEqual(status, 404)
            status, _ = self.request(
                method,
                f"/v1/reports/{report_id}/messages",
                body=body,
                headers={"X-Delete-Key": "wrong"},
            )
            self.assertEqual(status, 404)

        status, data = self.request(
            "POST",
            f"/api/reports/{report_id}/messages",
            body={"body": "Please test the new build."},
            headers=auth,
            admin=True,
        )
        self.assertEqual(status, 201, data)
        sent = json.loads(data)["message"]
        self.assertEqual(sent["author"], "maintainer")
        self.assertEqual(sent["author_login"], "admin")
        self.assertIs(sent["read_by_sender"], False)
        self.assertEqual(sent["body"], "Please test the new build.")

        status, data = self.request(
            "GET", f"/v1/reports/{report_id}/messages", headers={"X-Delete-Key": key}
        )
        self.assertEqual(status, 200, data)
        inbox = json.loads(data)
        self.assertEqual(inbox["unread_messages"], 1)
        self.assertEqual(len(inbox["messages"]), 1)
        self.assertEqual(inbox["messages"][0]["author"], "maintainer")
        self.assertEqual(inbox["messages"][0]["author_login"], "admin")
        self.assertIs(inbox["messages"][0]["read"], False)
        self.assertNotIn("read_by_maintainer", inbox["messages"][0])
        status, data = self.request(
            "GET",
            f"/v1/reports/{report_id}/messages?mark_read=1",
            headers={"X-Delete-Key": key},
        )
        self.assertEqual(status, 200)
        inbox = json.loads(data)
        self.assertEqual(inbox["marked_read"], 1)
        self.assertEqual(inbox["unread_messages"], 0)
        self.assertIs(inbox["messages"][0]["read"], True)

        status, data = self.request(
            "POST",
            f"/v1/reports/{report_id}/messages",
            body={"body": "Still repro on <script>alert(1)</script>"},
            headers={"X-Delete-Key": key},
        )
        self.assertEqual(status, 201, data)
        reply = json.loads(data)["message"]
        self.assertEqual(reply["author"], "sender")
        self.assertEqual(reply["author_login"], "")
        status, data = self.request(
            "GET", f"/api/reports/{report_id}/messages", headers=auth, admin=True
        )
        self.assertEqual(status, 200)
        thread = json.loads(data)
        self.assertEqual(thread["unread_messages"], 1)
        self.assertEqual(len(thread["messages"]), 2)
        self.assertEqual(thread["messages"][1]["author"], "sender")
        self.assertIs(thread["messages"][1]["read_by_maintainer"], False)
        status, data = self.request(
            "GET", "/api/reports?has_unread_messages=1", headers=auth, admin=True
        )
        self.assertEqual([i["id"] for i in json.loads(data)["reports"]], [report_id])
        self.assertEqual(json.loads(data)["reports"][0]["unread_messages"], 1)
        status, data = self.request(
            "GET",
            f"/api/reports/{report_id}/messages?mark_read=1",
            headers=auth,
            admin=True,
        )
        self.assertEqual(status, 200)
        thread = json.loads(data)
        self.assertEqual(thread["marked_read"], 1)
        self.assertEqual(thread["unread_messages"], 0)
        self.assertIs(thread["messages"][1]["read_by_maintainer"], True)

        status, data = self.request(
            "GET", f"/v1/reports/{report_id}", headers={"X-Delete-Key": key}
        )
        public = json.loads(data)
        self.assertEqual(public["status"], "finished")
        self.assertEqual(public["message_count"], 2)
        self.assertEqual(public["unread_messages"], 0)
        self.assertNotIn("assignee", public)
        self.assertNotIn("notes", public)

        status, page = self.request("GET", "/?status=finished", headers=auth, admin=True)
        self.assertEqual(status, 200)
        html_page = page.decode("utf-8")
        self.assertIn("Finished", html_page)
        self.assertIn("alice", html_page)
        self.assertIn('value="finished" selected', html_page)
        self.assertIn('name="assignee"', html_page)
        self.assertIn("Messages", html_page)
        self.assertNotIn("suspect shader cache", html_page)
        self.assertNotIn(">Description</a>", html_page)
        self.assertNotIn(">Notes</a>", html_page)
        status, page = self.request(
            "GET", f"/report/{report_id}", headers=auth, admin=True
        )
        self.assertEqual(status, 200)
        detail_page = page.decode("utf-8")
        for expected in (
            "Triage",
            "Internal notes",
            "Save notes",
            "Messages",
            "Send message",
            "Please test the new build.",
            f"/report/{report_id}/status",
            f"/report/{report_id}/assignee",
            f"/report/{report_id}/notes",
            f"/report/{report_id}/messages",
            "Fixed, untested",
        ):
            self.assertIn(expected, detail_page)
        self.assertNotIn("<script>alert(1)</script>", detail_page)
        self.assertNotIn("<script>alert(2)</script>", detail_page)
        self.assertIn("&lt;script&gt;alert(1)&lt;/script&gt;", detail_page)
        self.assertIn("&lt;script&gt;alert(2)&lt;/script&gt;", detail_page)

        status, _ = self.request(
            "POST",
            f"/report/{report_id}/status",
            body={"status": "fixed"},
            headers=auth,
            admin=True,
            form=True,
        )
        self.assertEqual(status, 303)
        status, _ = self.request(
            "POST",
            f"/report/{report_id}/assignee",
            body={"assignee": "bob"},
            headers=auth,
            admin=True,
            form=True,
        )
        self.assertEqual(status, 303)
        status, _ = self.request(
            "POST",
            f"/report/{report_id}/messages",
            body={"body": "Form message"},
            headers=auth,
            admin=True,
            form=True,
        )
        self.assertEqual(status, 303)
        self.assertEqual(self.app.store.get(report_id)["status"], "fixed")
        self.assertEqual(self.app.store.get(report_id)["assignee"], "bob")
        status, _ = self.request(
            "POST",
            f"/report/{report_id}/notes",
            body={"notes": "Form notes update"},
            headers=auth,
            admin=True,
            form=True,
        )
        self.assertEqual(status, 303)
        row = self.app.store.get(report_id)
        self.assertEqual(row["notes"], "Form notes update")
        self.assertEqual(row["notes_updated_by"], "admin")
        self.assertTrue(row["notes_updated_at"])
        status, _ = self.request(
            "POST",
            f"/report/{report_id}/notes",
            body={"notes": "x" * (server.MAX_NOTES_CHARS + 1)},
            headers=auth,
            admin=True,
            form=True,
        )
        self.assertEqual(status, 400)
        status, _ = self.request(
            "PATCH", f"/api/reports/{report_id}", body={"notes": ""},
            headers=auth, admin=True,
        )
        self.assertEqual(status, 200)
        self.assertEqual(self.app.store.get(report_id)["notes"], "")
        status, _ = self.request(
            "POST",
            f"/report/{report_id}/status",
            body={"status": "bad"},
            headers=auth,
            admin=True,
            form=True,
        )
        self.assertEqual(status, 400)

        for bad_body in (
            {"body": ""},
            {"body": "   "},
            {"body": "bad\x00text"},
            {"body": "x" * 4001},
            {"body": "x", "extra": 1},
            {"body": 5},
        ):
            status, data = self.request(
                "POST",
                f"/v1/reports/{report_id}/messages",
                body=bad_body,
                headers={"X-Delete-Key": key},
            )
            self.assertEqual(status, 400, (bad_body, data))
            self.assertEqual(json.loads(data)["error"]["code"], "invalid_message")

        other_id, other_key = self.app.store.add(sample_report())
        status, _ = self.request(
            "GET", f"/v1/reports/{other_id}/messages", headers={"X-Delete-Key": key}
        )
        self.assertEqual(status, 404)
        status, _ = self.request(
            "GET", f"/v1/reports/{report_id}/messages", headers={"X-Delete-Key": other_key}
        )
        self.assertEqual(status, 404)
        status, _ = self.request(
            "POST",
            f"/v1/reports/{report_id}/messages",
            body={"body": "spoof"},
            headers={"X-Delete-Key": other_key},
        )
        self.assertEqual(status, 404)

        status, _ = self.request(
            "DELETE", f"/v1/reports/{report_id}", headers={"X-Delete-Key": key}
        )
        self.assertEqual(status, 204)
        with self.app.store.lock:
            count = self.app.store.db.execute(
                "SELECT count(*) FROM messages WHERE report_id = ?", (report_id,)
            ).fetchone()[0]
        self.assertEqual(count, 0)

    def test_message_rate_limit(self):
        self.app.message_limiter.hourly_per_ip = 1
        status, data = self.post_report(sample_report())
        self.assertEqual(status, 201)
        result = json.loads(data)
        report_id, key = result["id"], result["delete_key"]
        headers = {"X-Delete-Key": key, "X-Real-IP": "203.0.113.50"}
        status, data = self.request(
            "POST", f"/v1/reports/{report_id}/messages",
            body={"body": "first"}, headers=headers,
        )
        self.assertEqual(status, 201, data)
        status, data = self.request(
            "POST", f"/v1/reports/{report_id}/messages",
            body={"body": "second"}, headers=headers,
        )
        self.assertEqual(status, 429, data)
        status, _ = self.request(
            "POST", f"/v1/reports/{report_id}/messages",
            body={"body": "third"},
            headers={"X-Delete-Key": key, "X-Real-IP": "203.0.113.51"},
        )
        self.assertEqual(status, 201)

    def test_memory_fault_and_optional_description(self):
        self.app.config.admin_token = "test-token"
        auth = {"Authorization": "Bearer test-token"}
        report = sample_report()
        report["description"] = "Loading screen after the first race."
        report["hardware"]["available_gib"] = 3
        report["hardware"]["pagefile_gib"] = 12
        report["failure"]["access"] = "write"
        report["failure"]["error"] = "access_violation"
        status, data = self.post_report(report)
        self.assertEqual(status, 201, data)
        report_id = json.loads(data)["id"]
        status, data = self.request(
            "GET", "/api/reports?min_available=2&max_pagefile=12&fault_access=write"
            "&fault_error=access_violation&q=loading%20screen",
            headers=auth, admin=True,
        )
        self.assertEqual(status, 200, data)
        listing = json.loads(data)
        self.assertEqual([item["id"] for item in listing["reports"]], [report_id])
        summary = listing["reports"][0]
        self.assertEqual(summary["available_gib"], 3)
        self.assertEqual(summary["pagefile_gib"], 12)
        self.assertEqual(summary["fault_access"], "write")
        self.assertEqual(summary["fault_error"], "access_violation")
        self.assertEqual(summary["description"], "Loading screen after the first race.")
        status, page = self.request(
            "GET", f"/report/{report_id}", headers=auth, admin=True
        )
        self.assertEqual(status, 200)
        detail = page.decode("utf-8")
        for expected in ("Available memory", "3 GiB", "Page file / swap", "12 GiB",
                         "Fault access", "write", "Fault error", "access_violation"):
            self.assertIn(expected, detail)
        freeze = sample_report("freeze")
        freeze["description"] = "Was idle in the menu."
        status, data = self.post_report(freeze)
        self.assertEqual(status, 201, data)
        status, data = self.request(
            "GET", "/api/reports?fault_access=none", headers=auth, admin=True
        )
        self.assertEqual(status, 200)
        self.assertEqual(json.loads(data)["reports"], [])

    def test_device_loss_gpu_fault(self):
        self.app.config.admin_token = "test-token"
        auth = {"Authorization": "Bearer test-token"}
        report = sample_report("device_lost")
        report["failure"]["gpu_fault"] = "execute_invalid"
        status, data = self.post_report(report)
        self.assertEqual(status, 201, data)
        report_id = json.loads(data)["id"]
        status, data = self.request(
            "GET", "/api/reports?gpu_fault=execute_invalid&kind=device_lost",
            headers=auth, admin=True,
        )
        self.assertEqual(status, 200, data)
        listing = json.loads(data)
        self.assertEqual([item["id"] for item in listing["reports"]], [report_id])
        self.assertEqual(listing["reports"][0]["gpu_fault"], "execute_invalid")
        status, page = self.request(
            "GET", f"/report/{report_id}", headers=auth, admin=True
        )
        self.assertEqual(status, 200)
        detail = page.decode("utf-8")
        self.assertIn("GPU fault", detail)
        self.assertIn("execute_invalid", detail)
        bad = sample_report("device_lost")
        bad["failure"]["gpu_fault"] = "C:/secret/address"
        status, data = self.post_report(bad)
        self.assertEqual(status, 400, data)
        crash = sample_report()
        crash["failure"]["gpu_fault"] = "read_invalid"
        status, data = self.post_report(crash)
        self.assertEqual(status, 400, data)

    def test_freeze_thread_stacks(self):
        self.app.config.admin_token = "test-token"
        auth = {"Authorization": "Bearer test-token"}
        freeze = sample_report("freeze")
        freeze["failure"]["threads"] = [
            {"thread": "GPU", "frames": [{"module": "eglantine", "offset": "0x2000"}]},
            {"thread": "CPUCore_0", "frames": [{"module": "eglantine", "offset": "0x3000"}]},
        ]
        status, data = self.post_report(freeze)
        self.assertEqual(status, 201, data)
        report_id = json.loads(data)["id"]
        status, data = self.request(
            "GET", "/api/reports?min_threads=2&max_threads=3&sort=threads&dir=desc",
            headers=auth, admin=True,
        )
        self.assertEqual(status, 200, data)
        listing = json.loads(data)
        self.assertEqual([item["id"] for item in listing["reports"]], [report_id])
        self.assertEqual(listing["reports"][0]["thread_count"], 3)
        status, data = self.request(
            "GET", f"/api/reports/{report_id}", headers=auth, admin=True
        )
        self.assertEqual(status, 200, data)
        failure = json.loads(data)["report"]["failure"]
        self.assertEqual(len(failure["threads"]), 2)
        self.assertEqual(failure["threads"][0]["thread"], "GPU")
        status, page = self.request(
            "GET", f"/report/{report_id}", headers=auth, admin=True
        )
        self.assertEqual(status, 200)
        detail = page.decode("utf-8")
        for expected in ("Thread stacks", "CPUCore_0", "eglantine 0x3000", "Captured threads"):
            self.assertIn(expected, detail)

        crash = sample_report()
        crash["failure"]["threads"] = [
            {"thread": "GPU", "frames": [{"module": "eglantine", "offset": "0x2000"}]}
        ]
        status, data = self.post_report(crash)
        self.assertEqual(status, 400, data)
        bad = sample_report("freeze")
        bad["failure"]["threads"] = [
            {"thread": "not-a-known-thread", "frames": []}
        ]
        status, data = self.post_report(bad)
        self.assertEqual(status, 400, data)

    def test_symbolized_crash_frames(self):
        self.app.config.admin_token = "test-token"
        auth = {"Authorization": "Bearer test-token"}
        report = sample_report()
        report["platform"] = {"os": "windows", "os_version": "Windows 11", "arch": "x86_64"}
        symbol_dir = self.symbols_dir / report["build"]["commit"]
        symbol_dir.mkdir()
        (symbol_dir / "eglantine.exe").write_bytes(b"fake exe")
        (symbol_dir / "eglantine.pdb").write_bytes(b"fake pdb")
        status, data = self.post_report(report)
        self.assertEqual(status, 201, data)
        report_id = json.loads(data)["id"]
        status, data = self.request(
            "GET", f"/api/reports/{report_id}", headers=auth, admin=True
        )
        self.assertEqual(status, 200, data)
        frame = json.loads(data)["report"]["failure"]["frames"][0]
        self.assertEqual(
            frame["symbol"],
            {"function": "DemoFunction", "file": "demo.cpp", "line": 123},
        )
        status, page = self.request(
            "GET", f"/report/{report_id}", headers=auth, admin=True
        )
        self.assertEqual(status, 200)
        detail = page.decode("utf-8")
        self.assertIn("DemoFunction (demo.cpp:123)", detail)
        self.assertIn("Symbol directory", self.request(
            "GET", "/status", headers=auth, admin=True
        )[1].decode("utf-8"))

        missing = sample_report()
        missing["build"]["commit"] = "b" * 40
        missing["platform"] = {"os": "windows", "os_version": "Windows 11", "arch": "x86_64"}
        status, data = self.post_report(missing)
        self.assertEqual(status, 201, data)
        missing_id = json.loads(data)["id"]
        status, data = self.request(
            "GET", f"/api/reports/{missing_id}", headers=auth, admin=True
        )
        self.assertEqual(status, 200, data)
        frame = json.loads(data)["report"]["failure"]["frames"][0]
        self.assertNotIn("symbol", frame)

        tag_dir = self.symbols_dir / report["build"]["tag"]
        tag_dir.mkdir()
        (tag_dir / "eglantine.exe").write_bytes(b"fake exe")
        (tag_dir / "eglantine.pdb").write_bytes(b"fake pdb")
        status, data = self.request(
            "GET", f"/api/reports/{missing_id}", headers=auth, admin=True
        )
        self.assertEqual(status, 200, data)
        self.assertNotIn("symbol", json.loads(data)["report"]["failure"]["frames"][0])

        manifest_dir = self.symbols_dir / ("c" * 40)
        manifest_dir.mkdir()
        (manifest_dir / "eglantine.exe").write_bytes(b"fake exe")
        (manifest_dir / "eglantine.pdb").write_bytes(b"fake pdb")
        (manifest_dir / "manifest.json").write_text(
            json.dumps({"commit": "c" * 40, "os": "windows", "arch": "x86_64"}),
            encoding="utf-8",
        )
        mismatched = sample_report()
        mismatched["build"]["commit"] = "c" * 40
        mismatched["platform"] = {"os": "linux", "os_version": "Ubuntu 24.04", "arch": "x86_64"}
        status, data = self.post_report(mismatched)
        self.assertEqual(status, 201, data)
        mismatched_id = json.loads(data)["id"]
        status, data = self.request(
            "GET", f"/api/reports/{mismatched_id}", headers=auth, admin=True
        )
        self.assertEqual(status, 200, data)
        self.assertNotIn("symbol", json.loads(data)["report"]["failure"]["frames"][0])

        freeze = sample_report("freeze")
        freeze["platform"] = {"os": "windows", "os_version": "Windows 11", "arch": "x86_64"}
        freeze["failure"]["frames"] = [{"module": "eglantine", "offset": "0x1234"}]
        freeze["failure"]["threads"] = [
            {"thread": "GPU", "frames": [{"module": "eglantine", "offset": "0x1234"}]}
        ]
        status, data = self.post_report(freeze)
        self.assertEqual(status, 201, data)
        freeze_id = json.loads(data)["id"]
        status, data = self.request(
            "GET", f"/api/reports/{freeze_id}", headers=auth, admin=True
        )
        self.assertEqual(status, 200, data)
        failure = json.loads(data)["report"]["failure"]
        self.assertEqual(failure["frames"][0]["symbol"]["function"], "DemoFunction")
        self.assertEqual(
            failure["threads"][0]["frames"][0]["symbol"]["function"], "DemoFunction"
        )

    def test_session_shutdown_timeline(self):
        self.app.config.admin_token = "test-token"
        auth = {"Authorization": "Bearer test-token"}
        report = sample_report()
        report["session"] = {
            "id": "0x1234abcd",
            "force_stopped": True,
            "after_shutdown": True,
            "events": [
                {"at_s": 0, "event": "launch"},
                {"at_s": 42, "event": "shutdown_requested"},
                {"at_s": 43, "event": "force_stop"},
                {"at_s": 44, "event": "abandoned"},
            ],
        }
        status, data = self.post_report(report)
        self.assertEqual(status, 201, data)
        report_id = json.loads(data)["id"]
        status, data = self.request(
            "GET", "/api/reports?after_shutdown=1&force_stopped=1",
            headers=auth, admin=True,
        )
        self.assertEqual(status, 200, data)
        listing = json.loads(data)["reports"]
        self.assertEqual([item["id"] for item in listing], [report_id])
        self.assertTrue(listing[0]["after_shutdown"])
        self.assertTrue(listing[0]["force_stopped"])
        status, page = self.request(
            "GET", f"/report/{report_id}", headers=auth, admin=True
        )
        self.assertEqual(status, 200)
        detail = page.decode("utf-8")
        for expected in ("Session", "Launch timeline", "force_stop", "After shutdown began"):
            self.assertIn(expected, detail)
        status, data = self.request(
            "GET", f"/api/reports/{report_id}", headers=auth, admin=True
        )
        self.assertEqual(status, 200, data)
        self.assertEqual(
            json.loads(data)["report"]["session"]["events"][2]["event"], "force_stop"
        )
        bad = sample_report()
        bad["session"] = {"id": "session", "force_stopped": False, "after_shutdown": False,
                          "events": []}
        status, _ = self.post_report(bad)
        self.assertEqual(status, 400)
        bad = sample_report()
        bad["session"] = {"id": "0x1", "force_stopped": "yes", "after_shutdown": False,
                          "events": []}
        status, _ = self.post_report(bad)
        self.assertEqual(status, 400)
        bad = sample_report()
        bad["session"] = {"id": "0x1", "force_stopped": False, "after_shutdown": False,
                          "events": [{"at_s": 1, "event": "unknown"}]}
        status, _ = self.post_report(bad)
        self.assertEqual(status, 400)

    def test_first_failure_and_recent_ipc(self):
        self.app.config.admin_token = "test-token"
        auth = {"Authorization": "Bearer test-token"}
        report = sample_report()
        report["first_failure"] = {
            "kind": "device_lost",
            "code": "device_lost",
            "where": "vulkan_device.cpp",
            "thread": "GPU",
            "access": "",
            "error": "",
            "gpu_fault": "read_invalid",
            "at_s": 10,
        }
        report["ipc"] = [
            {"at_s": 11, "service": "fsp-srv", "command": 1, "result": 0, "function": "OpenFile"},
            {"at_s": 12, "service": "nx2:gsv", "command": 903, "result": 0xE401, "function": ""},
        ]
        status, data = self.post_report(report)
        self.assertEqual(status, 201, data)
        report_id = json.loads(data)["id"]
        status, data = self.request(
            "GET", f"/api/reports/{report_id}", headers=auth, admin=True
        )
        self.assertEqual(status, 200, data)
        detail_report = json.loads(data)["report"]
        self.assertEqual(detail_report["first_failure"]["kind"], "device_lost")
        self.assertEqual(detail_report["ipc"][1]["result"], 0xE401)
        status, data = self.request(
            "GET", "/api/reports?q=device_lost", headers=auth, admin=True
        )
        self.assertEqual(status, 200, data)
        listing = json.loads(data)["reports"]
        self.assertEqual([item["id"] for item in listing], [report_id])
        self.assertEqual(listing[0]["first_failure_kind"], "device_lost")
        self.assertEqual(listing[0]["first_failure_code"], "device_lost")
        self.assertEqual(listing[0]["ipc_count"], 2)
        status, page = self.request(
            "GET", f"/report/{report_id}", headers=auth, admin=True
        )
        self.assertEqual(status, 200)
        detail = page.decode("utf-8")
        for expected in ("First failure", "Recent guest IPC calls", "OpenFile", "0xe401"):
            self.assertIn(expected, detail)
        bad = sample_report()
        bad["first_failure"] = {"kind": "device_lost", "code": "device_lost", "where": "",
                                "thread": "GPU", "access": "", "error": "",
                                "gpu_fault": "C:/secret", "at_s": 1}
        status, _ = self.post_report(bad)
        self.assertEqual(status, 400)
        bad = sample_report()
        bad["ipc"] = [{"at_s": 1, "service": "fsp srv", "command": 1, "result": 0,
                       "function": ""}]
        status, _ = self.post_report(bad)
        self.assertEqual(status, 400)
        bad = sample_report()
        bad["ipc"] = [{"at_s": 1, "service": "fsp-srv", "command": -1, "result": 0,
                       "function": ""}]
        status, _ = self.post_report(bad)
        self.assertEqual(status, 400)
        manual = sample_report("freeze")
        manual["kind"] = "manual"
        manual["failure"] = {"code": "", "where": "", "thread": "", "access": "",
                             "error": "", "gpu_fault": "", "frames": [], "threads": []}
        manual["ipc"] = []
        status, _ = self.post_report(manual)
        self.assertEqual(status, 400)

    def test_bounded_gpu_breadcrumbs(self):
        self.app.config.admin_token = "test-token"
        auth = {"Authorization": "Bearer test-token"}
        report = sample_report("device_lost")
        report["gpu_breadcrumbs"] = [
            {"at_s": 20, "kind": "submit", "api": "vkQueueSubmit",
             "result": "VK_ERROR_DEVICE_LOST", "hash": "0x0", "size_bytes": 0,
             "budget_bytes": 0, "tick": 42},
            {"at_s": 20, "kind": "fence", "api": "vkWaitForFences",
             "result": "VK_ERROR_DEVICE_LOST", "hash": "0x0", "size_bytes": 0,
             "budget_bytes": 0, "tick": 41},
            {"at_s": 21, "kind": "allocation", "api": "vkCreateImage",
             "result": "VK_ERROR_OUT_OF_DEVICE_MEMORY", "hash": "0x0",
             "size_bytes": 67108864, "budget_bytes": 0, "tick": 0},
            {"at_s": 21, "kind": "pipeline", "api": "Graphics",
             "result": "VK_SUCCESS", "hash": "0x1234abcd", "size_bytes": 0,
             "budget_bytes": 0, "tick": 0},
            {"at_s": 22, "kind": "vram", "api": "vram", "result": "pressure",
             "hash": "0x0", "size_bytes": 7340032000, "budget_bytes": 8589934592,
             "tick": 0},
        ]
        status, data = self.post_report(report)
        self.assertEqual(status, 201, data)
        report_id = json.loads(data)["id"]
        status, data = self.request(
            "GET", f"/api/reports/{report_id}", headers=auth, admin=True
        )
        self.assertEqual(status, 200, data)
        detail_report = json.loads(data)["report"]
        self.assertEqual(len(detail_report["gpu_breadcrumbs"]), 5)
        self.assertEqual(detail_report["gpu_breadcrumbs"][3]["hash"], "0x1234abcd")
        self.assertEqual(detail_report["gpu_breadcrumbs"][4]["budget_bytes"], 8589934592)
        status, data = self.request(
            "GET", "/api/reports?q=pressure", headers=auth, admin=True
        )
        self.assertEqual(status, 200, data)
        listing = json.loads(data)["reports"]
        self.assertEqual([item["id"] for item in listing], [report_id])
        self.assertEqual(listing[0]["gpu_breadcrumb_count"], 5)
        self.assertEqual(listing[0]["gpu_last_kind"], "vram")
        self.assertEqual(listing[0]["gpu_last_api"], "vram")
        self.assertEqual(listing[0]["gpu_last_result"], "pressure")
        status, page = self.request(
            "GET", f"/report/{report_id}", headers=auth, admin=True
        )
        self.assertEqual(status, 200)
        detail = page.decode("utf-8")
        for expected in ("GPU breadcrumbs", "vkQueueSubmit", "0x1234abcd", "pressure"):
            self.assertIn(expected, detail)
        bad = sample_report()
        bad["gpu_breadcrumbs"] = [
            {"at_s": 1, "kind": "unknown", "api": "vkQueueSubmit", "result": "VK_SUCCESS",
             "hash": "0x0", "size_bytes": 0, "budget_bytes": 0, "tick": 0}
        ]
        status, _ = self.post_report(bad)
        self.assertEqual(status, 400)
        bad = sample_report()
        bad["gpu_breadcrumbs"] = [
            {"at_s": 1, "kind": "submit", "api": "vkQueueSubmit", "result": "VK_SUCCESS",
             "hash": "bad", "size_bytes": 0, "budget_bytes": 0, "tick": 0}
        ]
        status, _ = self.post_report(bad)
        self.assertEqual(status, 400)
        bad = sample_report()
        bad["gpu_breadcrumbs"] = [
            {"at_s": 1, "kind": "submit", "api": "vkQueueSubmit", "result": "VK_SUCCESS",
             "hash": "0x0", "size_bytes": -1, "budget_bytes": 0, "tick": 0}
        ]
        status, _ = self.post_report(bad)
        self.assertEqual(status, 400)

    def test_failed_api_commit_usage_and_graphics(self):
        self.app.config.admin_token = "test-token"
        auth = {"Authorization": "Bearer test-token"}
        report = sample_report("out_of_memory")
        report["hardware"]["commit_used_gib"] = 14
        report["hardware"]["commit_limit_gib"] = 24
        report["failed_api"] = {
            "api": "vkAllocateMemory",
            "result": "VK_ERROR_OUT_OF_DEVICE_MEMORY",
            "allocation_bytes": 268435456,
        }
        report["graphics"] = {
            "renderer_backend": 1,
            "graphics_path": 0,
            "resolution_setup": 3,
            "nvn_hle": False,
            "vram_usage_mode": 1,
        }
        status, data = self.post_report(report)
        self.assertEqual(status, 201, data)
        report_id = json.loads(data)["id"]
        status, data = self.request(
            "GET", f"/api/reports/{report_id}", headers=auth, admin=True
        )
        self.assertEqual(status, 200, data)
        detail_report = json.loads(data)["report"]
        self.assertEqual(detail_report["failed_api"]["allocation_bytes"], 268435456)
        self.assertEqual(detail_report["hardware"]["commit_limit_gib"], 24)
        self.assertEqual(detail_report["graphics"]["nvn_hle"], False)
        status, data = self.request(
            "GET", "/api/reports?q=vkAllocateMemory", headers=auth, admin=True
        )
        self.assertEqual(status, 200, data)
        listing = json.loads(data)["reports"]
        self.assertEqual([item["id"] for item in listing], [report_id])
        self.assertEqual(listing[0]["failed_api"], "vkAllocateMemory")
        self.assertEqual(listing[0]["failed_result"], "VK_ERROR_OUT_OF_DEVICE_MEMORY")
        self.assertEqual(listing[0]["allocation_bytes"], 268435456)
        self.assertEqual(listing[0]["commit_used_gib"], 14)
        self.assertEqual(listing[0]["commit_limit_gib"], 24)
        status, page = self.request(
            "GET", f"/report/{report_id}", headers=auth, admin=True
        )
        self.assertEqual(status, 200)
        detail = page.decode("utf-8")
        for expected in ("Failed API", "vkAllocateMemory", "268435456",
                         "Commit used / limit", "14 / 24 GiB",
                         "Effective graphics settings", "nvn_hle = False"):
            self.assertIn(expected, detail)
        bad = sample_report()
        bad["failed_api"] = {"api": "vkQueueSubmit", "result": "VK_ERROR",
                             "allocation_bytes": -1}
        status, _ = self.post_report(bad)
        self.assertEqual(status, 400)
        bad = sample_report()
        bad["graphics"] = {"unknown_setting": 1}
        status, _ = self.post_report(bad)
        self.assertEqual(status, 400)
        bad = sample_report()
        bad["graphics"] = {"nvn_hle": "yes"}
        status, _ = self.post_report(bad)
        self.assertEqual(status, 400)
        bad = sample_report()
        bad["hardware"]["commit_limit_gib"] = 513
        status, _ = self.post_report(bad)
        self.assertEqual(status, 400)

    def test_legacy_store_backfills_log_metrics(self):
        with tempfile.TemporaryDirectory() as directory:
            report = sample_report()
            report["log"] = (
                "[1.000000] Core <Error> a.cpp:1:fn: one\n"
                "[2.000000] Core <Critical> a.cpp:2:fn: two\n"
                "[3.000000] Service.Nvnflinger <Warning> a.cpp:3:fn: three\n"
            )
            db = sqlite3.connect(Path(directory) / "reports.sqlite3")
            db.execute(
                "CREATE TABLE reports (id TEXT PRIMARY KEY, key_hash TEXT NOT NULL, "
                "received_at INTEGER NOT NULL, kind TEXT NOT NULL, build_tag TEXT NOT NULL, "
                "program_id TEXT NOT NULL, body TEXT NOT NULL, outcome TEXT NOT NULL DEFAULT '', "
                "description TEXT NOT NULL DEFAULT '', attachment_count INTEGER NOT NULL DEFAULT 0)"
            )
            db.execute(
                "INSERT INTO reports (id, key_hash, received_at, kind, build_tag, program_id, "
                "body) VALUES (?, ?, ?, ?, ?, ?, ?)",
                (
                    "ER-ABCD-EFGH",
                    "hash",
                    1000,
                    report["kind"],
                    report["build"]["tag"],
                    report["game"]["program_id"],
                    json.dumps(report),
                ),
            )
            db.commit()
            db.close()
            store = server.Store(directory)
            try:
                row = store.list_reports()[0]
                self.assertGreater(row[19], 0)
                self.assertEqual(row[20], 1)
                self.assertEqual(row[21], 1)
                self.assertEqual(row[22], 1)
                self.assertEqual(row[23], 1)
                self.assertEqual(row[24], "unreviewed")
                self.assertEqual(row[25], "")
                self.assertEqual(row[26], 0)
                self.assertEqual(row[27], 0)
                self.assertEqual(row[28], "")
                self.assertEqual(row[29], 0)
                self.assertEqual(row[30], "")
                self.assertEqual(row[31], 8)
                self.assertEqual(row[32], 4)
                self.assertEqual(row[33], "read")
                self.assertEqual(row[34], "access_violation")
                self.assertEqual(row[35], "")
                self.assertEqual(row[36], 1)
                messages, _, _, _ = store.list_messages("ER-ABCD-EFGH")
                self.assertEqual(messages, [])
                messages_table = store.db.execute(
                    "SELECT name FROM sqlite_master WHERE type = 'table' AND name = 'messages'"
                ).fetchone()
                self.assertIsNotNone(messages_table)
            finally:
                store.close()

    def test_new_report_notification(self):
        received = []

        class Webhook(http.server.BaseHTTPRequestHandler):
            def log_message(self, format, *args):
                return

            def do_POST(self):
                length = int(self.headers.get("Content-Length", "0"))
                received.append(json.loads(self.rfile.read(length).decode("utf-8")))
                self.send_response(204)
                self.send_header("Content-Length", "0")
                self.end_headers()

        webhook = http.server.ThreadingHTTPServer(("127.0.0.1", 0), Webhook)
        webhook_thread = threading.Thread(target=webhook.serve_forever, daemon=True)
        webhook_thread.start()
        try:
            self.app.config.discord_webhook = (
                f"http://127.0.0.1:{webhook.server_address[1]}/hook"
            )
            report = sample_report()
            report["log"] = "[1.000000] Core <Error> a.cpp:1:fn: secret log text\n"
            status, data = self.post_report(report)
            self.assertEqual(status, 201, data)
            report_id = json.loads(data)["id"]
            deadline = time.time() + 5
            while not received and time.time() < deadline:
                time.sleep(0.05)
            self.assertEqual(len(received), 1)
            payload = received[0]
            self.assertEqual(payload["allowed_mentions"], {"parse": []})
            embed = payload["embeds"][0]
            self.assertIn(report_id, embed["title"])
            self.assertTrue(embed["url"].endswith(f"/report/{report_id}"))
            fields = {field["name"]: field["value"] for field in embed["fields"]}
            self.assertEqual(fields["Kind"], "crash")
            self.assertEqual(fields["Build"], "v1.1.0")
            self.assertIn("linux", fields["System"])
            self.assertIn("NVIDIA GeForce RTX 3070", fields["GPU"])
            self.assertEqual(fields["Game"], "Super Mario Odyssey · 1.0.0")
            self.assertEqual(fields["Code"], "SIGSEGV")
            self.assertNotIn("secret log text", json.dumps(payload))
            manual = sample_report("freeze")
            manual["kind"] = "manual"
            manual["failure"] = {"code": "", "where": "", "thread": "", "access": "", "error": "", "gpu_fault": "", "frames": [], "threads": []}
            manual["description"] = "private description text"
            manual["attachments"] = [
                {
                    "name": "screenshot.png",
                    "kind": "screenshot",
                    "mime": "image/png",
                    "data_base64": base64.b64encode(b"fake png bytes").decode(),
                }
            ]
            status, data = self.post_report(manual)
            self.assertEqual(status, 201, data)
            deadline = time.time() + 5
            while len(received) < 2 and time.time() < deadline:
                time.sleep(0.05)
            self.assertEqual(len(received), 2)
            manual_payload = json.dumps(received[1])
            self.assertNotIn("private description text", manual_payload)
            manual_fields = {field["name"]: field["value"] for field in received[1]["embeds"][0]["fields"]}
            self.assertEqual(manual_fields["Kind"], "manual")
            self.assertEqual(manual_fields["Images"], "1")
        finally:
            webhook.shutdown()
            webhook.server_close()

    def test_settings_allowlist_matches_client(self):
        source = Path(__file__).resolve().parents[2] / "src/yuzu/crash_report.cpp"
        text = source.read_text(encoding="utf-8")
        start = text.index("constexpr auto SettingNames")
        block = text[start:text.index("});", start)]
        import re
        names = set(re.findall(r'"([a-z0-9_]+)"', block))
        self.assertEqual(names, set(server.SETTING_NAMES))
        start = text.index("constexpr auto GraphicsSettingNames")
        block = text[start:text.index("});", start)]
        graphics = set(re.findall(r'"([a-z0-9_]+)"', block))
        self.assertEqual(graphics, set(server.GRAPHICS_SETTING_NAMES))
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
        parsed = urllib.parse.urlsplit(self.path)
        if parsed.path.startswith("/avatars/"):
            name = parsed.path[len("/avatars/"):]
            bodies = {"alice": b"alice-avatar", "PastaLaPate": b"pasta-avatar"}
            body = bodies.get(name)
            if body is None:
                self.send_json(404, {"message": "Not Found"})
                return
            self.send_response(200)
            self.send_header("Content-Type", "image/png")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)
            return
        header = self.headers.get("Authorization", "")
        token = header[7:] if header.startswith("Bearer ") else ""
        users = {"gho_member": "alice", "gho_outsider": "bob"}
        if token not in users:
            self.send_json(401, {"message": "Bad credentials"})
            return
        if parsed.path == "/user":
            self.send_json(200, {"login": users[token]})
            return
        if parsed.path.startswith("/orgs/") and parsed.path.endswith("/members"):
            org = urllib.parse.unquote(parsed.path[len("/orgs/"):-len("/members")])
            query = urllib.parse.parse_qs(parsed.query)
            page = query.get("page", ["1"])[0]
            if token == "gho_member" and org == "Eglantine-Community" and page == "1":
                host = self.headers.get("Host", "")
                base = f"http://{host}"
                self.send_json(
                    200,
                    [
                        {"login": "alice", "avatar_url": base + "/avatars/alice"},
                        {"login": "PastaLaPate", "avatar_url": base + "/avatars/PastaLaPate"},
                        {"login": "ghost", "avatar_url": base + "/avatars/missing"},
                    ],
                )
            elif token == "gho_member" and org == "Eglantine-Community":
                self.send_json(200, [])
            else:
                self.send_json(403, {"message": "Forbidden"})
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

    def admin_request(self, method, path, headers=None, body=None, form=False):
        connection = http.client.HTTPConnection(*self.admin.server_address, timeout=5)
        all_headers = dict(headers or {})
        if body is None:
            payload = None
        elif form:
            payload = urllib.parse.urlencode(body).encode("utf-8")
            all_headers.setdefault("Content-Type", "application/x-www-form-urlencoded")
        else:
            payload = json.dumps(body).encode("utf-8")
            all_headers.setdefault("Content-Type", "application/json")
        connection.request(method, path, body=payload, headers=all_headers)
        response = connection.getresponse()
        data = response.read()
        response_headers = response.getheaders()
        connection.close()
        return response.status, response_headers, data

    def public_request(self, method, path, body=None, headers=None):
        connection = http.client.HTTPConnection(*self.upload.server_address, timeout=5)
        all_headers = dict(headers or {})
        payload = None
        if body is not None:
            payload = json.dumps(body).encode("utf-8")
            all_headers.setdefault("Content-Type", "application/json")
        connection.request(method, path, body=payload, headers=all_headers)
        response = connection.getresponse()
        data = response.read()
        connection.close()
        return response.status, data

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
        report["failure"] = {"code": "", "where": "", "thread": "", "access": "", "error": "", "gpu_fault": "", "frames": [], "threads": []}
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
        self.assertNotIn("The minimap is black", page.decode())
        self.assertNotIn(">Description</a>", page.decode())
        self.assertNotIn(">Notes</a>", page.decode())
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

    def test_triage_forms_csrf_and_assign_to_me(self):
        status, headers, _ = self.login("member")
        session = self.cookie_from(headers, server.AdminHandler.session_cookie)
        self.assertIsNotNone(session)
        report = sample_report("freeze")
        report["kind"] = "manual"
        report["failure"] = {"code": "", "where": "", "thread": "", "access": "", "error": "", "gpu_fault": "", "frames": [], "threads": []}
        report["description"] = "Triage form test."
        report_id, key = self.app.store.add(report)
        cookie = {"Cookie": session}
        origin = {"Cookie": session, "Origin": "https://reports.example.test"}

        status, _, body = self.admin_request(
            "PATCH", f"/api/reports/{report_id}", headers=cookie,
            body={"status": "not_fixed"},
        )
        self.assertEqual(status, 403)
        self.assertEqual(json.loads(body)["error"]["code"], "cross_origin")
        status, _, body = self.admin_request(
            "PATCH", f"/api/reports/{report_id}",
            headers={"Cookie": session, "Origin": "https://evil.example"},
            body={"status": "not_fixed"},
        )
        self.assertEqual(status, 403)
        status, _, body = self.admin_request(
            "PATCH", f"/api/reports/{report_id}", headers=origin,
            body={"status": "not_fixed", "assignee": "me", "notes": "Checked by agent."},
        )
        self.assertEqual(status, 200, body)
        updated = json.loads(body)
        self.assertEqual(updated["status"], "not_fixed")
        self.assertEqual(updated["assignee"], "alice")
        self.assertEqual(updated["notes"], "Checked by agent.")
        self.assertEqual(updated["notes_updated_by"], "alice")

        status, _, _ = self.admin_request(
            "POST", f"/api/reports/{report_id}/messages", headers=cookie,
            body={"body": "secret"},
        )
        self.assertEqual(status, 403)
        status, _, body = self.admin_request(
            "POST", f"/api/reports/{report_id}/messages", headers=origin,
            body={"body": "Please test the fix."},
        )
        self.assertEqual(status, 201, body)
        self.assertEqual(json.loads(body)["message"]["author_login"], "alice")

        status, _, _ = self.admin_request(
            "POST", f"/report/{report_id}/status", headers=cookie,
            body={"status": "fixed_untested"}, form=True,
        )
        self.assertEqual(status, 403)
        status, _, _ = self.admin_request(
            "POST", f"/report/{report_id}/status",
            headers={"Cookie": session, "Origin": "https://evil.example"},
            body={"status": "fixed_untested"}, form=True,
        )
        self.assertEqual(status, 403)
        status, _, _ = self.admin_request(
            "POST", f"/report/{report_id}/status", headers=origin,
            body={"status": "fixed_untested"}, form=True,
        )
        self.assertEqual(status, 303)
        status, _, _ = self.admin_request(
            "POST", f"/report/{report_id}/assignee", headers=origin,
            body={"assignee": "me"}, form=True,
        )
        self.assertEqual(status, 303)
        status, _, _ = self.admin_request(
            "POST", f"/report/{report_id}/notes", headers=origin,
            body={"notes": "Form agent memory"}, form=True,
        )
        self.assertEqual(status, 303)
        status, _, _ = self.admin_request(
            "POST", f"/report/{report_id}/messages", headers=origin,
            body={"body": "Please confirm on your machine."}, form=True,
        )
        self.assertEqual(status, 303)
        row = self.app.store.get(report_id)
        self.assertEqual(row["status"], "fixed_untested")
        self.assertEqual(row["assignee"], "alice")
        self.assertEqual(row["notes"], "Form agent memory")
        self.assertEqual(row["notes_updated_by"], "alice")
        status, data = self.public_request(
            "GET", f"/v1/reports/{report_id}",
            headers={"X-Delete-Key": key},
        )
        self.assertEqual(status, 200, data)
        self.assertNotIn("notes", json.loads(data))

        status, data = self.public_request(
            "GET", f"/v1/reports/{report_id}/messages",
            headers={"X-Delete-Key": key},
        )
        self.assertEqual(status, 200, data)
        inbox = json.loads(data)
        self.assertEqual(inbox["unread_messages"], 2)
        self.assertEqual(
            [message["body"] for message in inbox["messages"]],
            ["Please test the fix.", "Please confirm on your machine."],
        )
        self.assertTrue(
            all(message["author_login"] == "alice" for message in inbox["messages"])
        )

        status, _, body = self.admin_request(
            "DELETE", f"/api/reports/{report_id}", headers=cookie
        )
        self.assertEqual(status, 403)
        self.assertEqual(json.loads(body)["error"]["code"], "cross_origin")
        status, _, _ = self.admin_request(
            "DELETE", f"/api/reports/{report_id}", headers=origin
        )
        self.assertEqual(status, 204)
        self.assertIsNone(self.app.store.get(report_id))

    def test_assignee_dropdown_members_avatars_and_origin(self):
        report_id = self.add_manual_report()
        status, headers, _ = self.login("member")
        self.assertEqual(status, 302)
        session = self.cookie_from(headers, server.AdminHandler.session_cookie)
        cookie = {"Cookie": session}
        status, _, page = self.admin_request(
            "GET", f"/report/{report_id}", headers=cookie
        )
        html_page = page.decode()
        self.assertEqual(status, 200)
        self.assertIn('class="member-menu"', html_page)
        self.assertIn('name="assignee" value="PastaLaPate"', html_page)
        self.assertIn(f"/avatar/PastaLaPate", html_page)
        self.assertIn("ghost", html_page)
        self.assertNotIn("placeholder=\"GitHub login", html_page)
        status, _, listing_page = self.admin_request("GET", "/", headers=cookie)
        self.assertEqual(status, 200)
        self.assertIn('name="assignee" value="PastaLaPate"', listing_page.decode())
        status, _, avatar = self.admin_request(
            "GET", "/avatar/PastaLaPate", headers=cookie
        )
        self.assertEqual(status, 200)
        self.assertEqual(avatar, b"pasta-avatar")
        status, headers, fallback = self.admin_request(
            "GET", "/avatar/ghost", headers=cookie
        )
        self.assertEqual(status, 200)
        self.assertTrue(fallback.startswith(b"<svg"))
        self.assertIn("image/svg+xml", dict(headers)["Content-Type"])

        origin = {
            "Cookie": session,
            "Host": "reports.alternate.test",
            "X-Forwarded-Proto": "https",
            "Origin": "https://reports.alternate.test",
        }
        status, _, body = self.admin_request(
            "POST",
            f"/report/{report_id}/assignee",
            headers=origin,
            body={"assignee": "PastaLaPate"},
            form=True,
        )
        self.assertEqual(status, 303, body)
        self.assertEqual(self.app.store.get(report_id)["assignee"], "PastaLaPate")
        status, _, _ = self.admin_request(
            "POST",
            f"/report/{report_id}/assignee",
            headers={
                "Cookie": session,
                "Sec-Fetch-Site": "same-origin",
            },
            body={"assignee": "alice"},
            form=True,
        )
        self.assertEqual(status, 303)
        self.assertEqual(self.app.store.get(report_id)["assignee"], "alice")
        status, _, _ = self.admin_request(
            "POST",
            f"/report/{report_id}/assignee",
            headers={"Cookie": session, "Origin": "https://evil.example"},
            body={"assignee": "ghost"},
            form=True,
        )
        self.assertEqual(status, 403)
        self.assertEqual(self.app.store.get(report_id)["assignee"], "alice")
        status, headers, _ = self.admin_request("GET", "/auth/logout", headers=cookie)
        self.assertEqual(status, 302)
        self.assertEqual(self.app.github.session_token(session), "")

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
