# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

import hashlib
import hmac
import json
import os
import secrets
import sqlite3
import threading
import time
from collections import deque
from pathlib import Path

from schema import DEFAULT_REPORT_STATUS, REPORT_ID_ALPHABET, analyze_log


class RateLimiter:
    def __init__(self, hourly_per_ip, daily_limit):
        self.hourly_per_ip = hourly_per_ip
        self.daily_limit = daily_limit
        self.lock = threading.Lock()
        self.seed = secrets.token_bytes(32)
        self.per_ip = {}
        self.daily = deque()

    def prune(self, now):
        cutoff_hour = now - 3600
        for key in list(self.per_ip.keys()):
            bucket = self.per_ip[key]
            while bucket and bucket[0] < cutoff_hour:
                bucket.popleft()
            if not bucket:
                del self.per_ip[key]
        cutoff_day = now - 86400
        while self.daily and self.daily[0] < cutoff_day:
            self.daily.popleft()

    def allow(self, address, now=None):
        now = time.time() if now is None else now
        with self.lock:
            self.prune(now)
            if self.daily_limit is not None:
                if self.daily_limit == 0:
                    return False, "report_limit"
                if len(self.daily) >= self.daily_limit:
                    return False, "report_limit"
            if self.hourly_per_ip == 0:
                return False, "rate_limited"
            key = hashlib.blake2b(address.encode("utf-8", "replace"), key=self.seed, digest_size=16).hexdigest()
            bucket = self.per_ip.setdefault(key, deque())
            if len(bucket) >= self.hourly_per_ip:
                return False, "rate_limited"
            bucket.append(now)
            if self.daily_limit is not None:
                self.daily.append(now)
            return True, ""


class Store:
    def __init__(self, data_dir):
        self.data_dir = Path(data_dir)
        self.data_dir.mkdir(parents=True, exist_ok=True, mode=0o700)
        try:
            os.chmod(self.data_dir, 0o700)
        except OSError:
            pass
        self.path = self.data_dir / "reports.sqlite3"
        self.lock = threading.Lock()
        self.db = sqlite3.connect(self.path, check_same_thread=False)
        self.db.execute("PRAGMA journal_mode=WAL")
        self.db.execute("PRAGMA synchronous=NORMAL")
        self.db.execute("PRAGMA foreign_keys=ON")
        self.db.execute("""
            CREATE TABLE IF NOT EXISTS reports (
                id TEXT PRIMARY KEY,
                key_hash TEXT NOT NULL,
                received_at INTEGER NOT NULL,
                kind TEXT NOT NULL,
                build_tag TEXT NOT NULL,
                program_id TEXT NOT NULL,
                body TEXT NOT NULL,
                outcome TEXT NOT NULL DEFAULT '',
                description TEXT NOT NULL DEFAULT '',
                attachment_count INTEGER NOT NULL DEFAULT 0,
                log_bytes INTEGER NOT NULL DEFAULT 0,
                log_warnings INTEGER NOT NULL DEFAULT 0,
                log_errors INTEGER NOT NULL DEFAULT 0,
                log_criticals INTEGER NOT NULL DEFAULT 0,
                log_nvn_lines INTEGER NOT NULL DEFAULT 0,
                status TEXT NOT NULL DEFAULT 'unreviewed',
                assignee TEXT NOT NULL DEFAULT '',
                notes TEXT NOT NULL DEFAULT '',
                notes_updated_at INTEGER NOT NULL DEFAULT 0,
                notes_updated_by TEXT NOT NULL DEFAULT ''
            )
        """)
        self.db.execute("""
            CREATE TABLE IF NOT EXISTS messages (
                id INTEGER PRIMARY KEY AUTOINCREMENT,
                report_id TEXT NOT NULL REFERENCES reports(id) ON DELETE CASCADE,
                author TEXT NOT NULL CHECK(author IN ('maintainer', 'sender')),
                author_login TEXT NOT NULL DEFAULT '',
                body TEXT NOT NULL,
                created_at INTEGER NOT NULL,
                read_by_sender INTEGER NOT NULL DEFAULT 0,
                read_by_maintainer INTEGER NOT NULL DEFAULT 0
            )
        """)
        columns = {row[1] for row in self.db.execute("PRAGMA table_info(reports)")}
        if "description" not in columns:
            self.db.execute("ALTER TABLE reports ADD COLUMN description TEXT NOT NULL DEFAULT ''")
        if "attachment_count" not in columns:
            self.db.execute(
                "ALTER TABLE reports ADD COLUMN attachment_count INTEGER NOT NULL DEFAULT 0"
            )
        added_log_columns = False
        for name in ("log_bytes", "log_warnings", "log_errors", "log_criticals",
                     "log_nvn_lines"):
            if name not in columns:
                self.db.execute(
                    f"ALTER TABLE reports ADD COLUMN {name} INTEGER NOT NULL DEFAULT 0"
                )
                added_log_columns = True
        if "status" not in columns:
            self.db.execute(
                "ALTER TABLE reports ADD COLUMN status TEXT NOT NULL DEFAULT 'unreviewed'"
            )
        if "assignee" not in columns:
            self.db.execute("ALTER TABLE reports ADD COLUMN assignee TEXT NOT NULL DEFAULT ''")
        if "notes" not in columns:
            self.db.execute("ALTER TABLE reports ADD COLUMN notes TEXT NOT NULL DEFAULT ''")
        if "notes_updated_at" not in columns:
            self.db.execute(
                "ALTER TABLE reports ADD COLUMN notes_updated_at INTEGER NOT NULL DEFAULT 0"
            )
        if "notes_updated_by" not in columns:
            self.db.execute(
                "ALTER TABLE reports ADD COLUMN notes_updated_by TEXT NOT NULL DEFAULT ''"
            )
        if added_log_columns:
            self.backfill_log_metrics()
        self.db.execute("CREATE INDEX IF NOT EXISTS reports_received ON reports(received_at)")
        self.db.execute("CREATE INDEX IF NOT EXISTS reports_status ON reports(status)")
        self.db.execute("CREATE INDEX IF NOT EXISTS messages_report ON messages(report_id, id)")
        self.db.commit()

    def backfill_log_metrics(self):
        rows = self.db.execute("SELECT id, body FROM reports").fetchall()
        updates = []
        for report_id, raw_body in rows:
            try:
                report = json.loads(raw_body)
            except (TypeError, ValueError):
                continue
            log = report.get("log") if isinstance(report, dict) else None
            counts, _, _ = analyze_log(log)
            updates.append(
                (
                    counts["bytes"],
                    counts["warnings"],
                    counts["errors"],
                    counts["criticals"],
                    counts["nvn_lines"],
                    report_id,
                )
            )
        if updates:
            self.db.executemany(
                "UPDATE reports SET log_bytes = ?, log_warnings = ?, log_errors = ?, "
                "log_criticals = ?, log_nvn_lines = ? WHERE id = ?",
                updates,
            )

    def close(self):
        with self.lock:
            self.db.close()

    def new_id(self):
        while True:
            parts = []
            for _ in range(2):
                parts.append("".join(secrets.choice(REPORT_ID_ALPHABET) for _ in range(4)))
            candidate = f"ER-{parts[0]}-{parts[1]}"
            with self.lock:
                row = self.db.execute("SELECT 1 FROM reports WHERE id = ?", (candidate,)).fetchone()
            if row is None:
                return candidate

    def add(self, report, now=None):
        now = int(time.time() if now is None else now)
        report_id = self.new_id()
        delete_key = secrets.token_urlsafe(32)
        key_hash = hashlib.sha256(delete_key.encode("utf-8")).hexdigest()
        game = report.get("game")
        program_id = game["program_id"] if game else ""
        body = json.dumps(report, ensure_ascii=False, separators=(",", ":"), sort_keys=True)
        description = report.get("description", "")
        if not isinstance(description, str):
            description = ""
        attachments = report.get("attachments")
        attachment_count = len(attachments) if isinstance(attachments, list) else 0
        log_counts, _, _ = analyze_log(report.get("log"))
        with self.lock:
            self.db.execute(
                "INSERT INTO reports (id, key_hash, received_at, kind, build_tag, program_id, body, "
                "description, attachment_count, log_bytes, log_warnings, log_errors, "
                "log_criticals, log_nvn_lines) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)",
                (
                    report_id,
                    key_hash,
                    now,
                    report["kind"],
                    report["build"]["tag"],
                    program_id,
                    body,
                    description,
                    attachment_count,
                    log_counts["bytes"],
                    log_counts["warnings"],
                    log_counts["errors"],
                    log_counts["criticals"],
                    log_counts["nvn_lines"],
                ),
            )
            self.db.commit()
        return report_id, delete_key

    def get(self, report_id):
        with self.lock:
            row = self.db.execute(
                "SELECT id, key_hash, received_at, kind, build_tag, program_id, body, outcome, "
                "status, assignee, notes, notes_updated_at, notes_updated_by "
                "FROM reports WHERE id = ?",
                (report_id,),
            ).fetchone()
        if row is None:
            return None
        return {
            "id": row[0],
            "key_hash": row[1],
            "received_at": row[2],
            "kind": row[3],
            "build_tag": row[4],
            "program_id": row[5],
            "body": json.loads(row[6]),
            "outcome": row[7],
            "status": row[8] or DEFAULT_REPORT_STATUS,
            "assignee": row[9] or "",
            "notes": row[10] or "",
            "notes_updated_at": row[11] or 0,
            "notes_updated_by": row[12] or "",
        }

    def update_report(
        self, report_id, status=None, assignee=None, notes=None, editor="", now=None
    ):
        assignments = []
        parameters = []
        if status is not None:
            assignments.append("status = ?")
            parameters.append(status)
        if assignee is not None:
            assignments.append("assignee = ?")
            parameters.append(assignee)
        if notes is not None:
            assignments.append("notes = ?")
            parameters.append(notes)
            assignments.append("notes_updated_at = ?")
            parameters.append(int(time.time() if now is None else now))
            assignments.append("notes_updated_by = ?")
            parameters.append(editor or "")
        if not assignments:
            return False
        parameters.append(report_id)
        with self.lock:
            changed = self.db.execute(
                "UPDATE reports SET " + ", ".join(assignments) + " WHERE id = ?",
                parameters,
            ).rowcount
            self.db.commit()
        return changed != 0

    def update_triage(self, report_id, status=None, assignee=None):
        return self.update_report(report_id, status=status, assignee=assignee)

    def add_message(self, report_id, author, author_login, body, now=None):
        now = int(time.time() if now is None else now)
        read_by_sender = 1 if author == "sender" else 0
        read_by_maintainer = 1 if author == "maintainer" else 0
        with self.lock:
            exists = self.db.execute(
                "SELECT 1 FROM reports WHERE id = ?", (report_id,)
            ).fetchone()
            if exists is None:
                return None
            cursor = self.db.execute(
                "INSERT INTO messages (report_id, author, author_login, body, created_at, "
                "read_by_sender, read_by_maintainer) VALUES (?, ?, ?, ?, ?, ?, ?)",
                (
                    report_id,
                    author,
                    author_login,
                    body,
                    now,
                    read_by_sender,
                    read_by_maintainer,
                ),
            )
            message_id = cursor.lastrowid
            self.db.commit()
        return {
            "id": message_id,
            "report_id": report_id,
            "author": author,
            "author_login": author_login,
            "body": body,
            "created_at": now,
            "read_by_sender": bool(read_by_sender),
            "read_by_maintainer": bool(read_by_maintainer),
        }

    def list_messages(self, report_id, mark_read=None):
        with self.lock:
            marked = 0
            if mark_read == "sender":
                marked = self.db.execute(
                    "UPDATE messages SET read_by_sender = 1 "
                    "WHERE report_id = ? AND author = 'maintainer' AND read_by_sender = 0",
                    (report_id,),
                ).rowcount
            elif mark_read == "maintainer":
                marked = self.db.execute(
                    "UPDATE messages SET read_by_maintainer = 1 "
                    "WHERE report_id = ? AND author = 'sender' AND read_by_maintainer = 0",
                    (report_id,),
                ).rowcount
            if marked:
                self.db.commit()
            rows = self.db.execute(
                "SELECT id, author, author_login, body, created_at, read_by_sender, "
                "read_by_maintainer FROM messages WHERE report_id = ? "
                "ORDER BY created_at ASC, id ASC",
                (report_id,),
            ).fetchall()
        messages = [
            {
                "id": row[0],
                "author": row[1],
                "author_login": row[2],
                "body": row[3],
                "created_at": row[4],
                "read_by_sender": bool(row[5]),
                "read_by_maintainer": bool(row[6]),
            }
            for row in rows
        ]
        unread_from_sender = sum(
            1
            for message in messages
            if message["author"] == "sender" and not message["read_by_maintainer"]
        )
        unread_from_maintainer = sum(
            1
            for message in messages
            if message["author"] == "maintainer" and not message["read_by_sender"]
        )
        return messages, marked, unread_from_sender, unread_from_maintainer

    def message_counts(self, report_id):
        with self.lock:
            row = self.db.execute(
                "SELECT count(*), "
                "coalesce(sum(CASE WHEN author = 'sender' AND read_by_maintainer = 0 "
                "THEN 1 ELSE 0 END), 0), "
                "coalesce(sum(CASE WHEN author = 'maintainer' AND read_by_sender = 0 "
                "THEN 1 ELSE 0 END), 0) "
                "FROM messages WHERE report_id = ?",
                (report_id,),
            ).fetchone()
        return {
            "total": row[0],
            "unread_from_sender": row[1],
            "unread_from_maintainer": row[2],
        }

    def authorized(self, report_id, key):
        if not isinstance(key, str) or not key:
            return False
        row = self.get(report_id)
        if row is None:
            return False
        digest = hashlib.sha256(key.encode("utf-8")).hexdigest()
        return hmac.compare_digest(digest, row["key_hash"])

    def delete(self, report_id, key):
        if not self.authorized(report_id, key):
            return False
        with self.lock:
            self.db.execute("DELETE FROM messages WHERE report_id = ?", (report_id,))
            self.db.execute("DELETE FROM reports WHERE id = ?", (report_id,))
            self.db.commit()
        return True

    def list_reports(self):
        with self.lock:
            rows = self.db.execute(
                "SELECT id, received_at, kind, build_tag, program_id, outcome, description, "
                "attachment_count, length(body), "
                "coalesce(json_extract(body, '$.platform.os'), ''), "
                "coalesce(json_extract(body, '$.platform.os_version'), ''), "
                "coalesce(json_extract(body, '$.platform.arch'), ''), "
                "coalesce(json_extract(body, '$.hardware.gpu'), ''), "
                "coalesce(json_extract(body, '$.hardware.gpu_driver'), ''), "
                "coalesce(json_extract(body, '$.hardware.gpu_api'), ''), "
                "coalesce(json_extract(body, '$.hardware.cpu'), ''), "
                "json_extract(body, '$.hardware.memory_gib'), "
                "coalesce(json_extract(body, '$.state'), ''), "
                "coalesce(json_extract(body, '$.build.channel'), ''), "
                "log_bytes, log_warnings, log_errors, log_criticals, log_nvn_lines, "
                "status, assignee, "
                "(SELECT count(*) FROM messages m WHERE m.report_id = reports.id), "
                "(SELECT count(*) FROM messages m WHERE m.report_id = reports.id "
                "AND m.author = 'sender' AND m.read_by_maintainer = 0), "
                "notes, notes_updated_at, notes_updated_by, "
                "coalesce(json_extract(body, '$.hardware.available_gib'), 0), "
                "coalesce(json_extract(body, '$.hardware.pagefile_gib'), 0), "
                "coalesce(json_extract(body, '$.failure.access'), ''), "
                "coalesce(json_extract(body, '$.failure.error'), ''), "
                "coalesce(json_extract(body, '$.failure.gpu_fault'), ''), "
                "coalesce(json_array_length(json_extract(body, '$.failure.threads')), 0) "
                "+ CASE WHEN coalesce(json_extract(body, '$.failure.thread'), '') != '' "
                "THEN 1 ELSE 0 END, "
                "coalesce(json_extract(body, '$.session.force_stopped'), 0), "
                "coalesce(json_extract(body, '$.session.after_shutdown'), 0), "
                "coalesce(json_extract(body, '$.first_failure.kind'), ''), "
                "coalesce(json_extract(body, '$.first_failure.code'), ''), "
                "coalesce(json_array_length(json_extract(body, '$.ipc')), 0), "
                "coalesce(json_array_length(json_extract(body, '$.gpu_breadcrumbs')), 0), "
                "coalesce(json_extract(body, '$.gpu_breadcrumbs[#-1].kind'), ''), "
                "coalesce(json_extract(body, '$.gpu_breadcrumbs[#-1].api'), ''), "
                "coalesce(json_extract(body, '$.gpu_breadcrumbs[#-1].result'), ''), "
                "coalesce(json_extract(body, '$.hardware.commit_used_gib'), 0), "
                "coalesce(json_extract(body, '$.hardware.commit_limit_gib'), 0), "
                "coalesce(json_extract(body, '$.failed_api.api'), ''), "
                "coalesce(json_extract(body, '$.failed_api.result'), ''), "
                "coalesce(json_extract(body, '$.failed_api.allocation_bytes'), 0) "
                "FROM reports ORDER BY received_at DESC"
            ).fetchall()
        return rows

    def count(self):
        with self.lock:
            return self.db.execute("SELECT count(*) FROM reports").fetchone()[0]

    def delete_by_id(self, report_id):
        with self.lock:
            deleted = self.db.execute(
                "SELECT 1 FROM reports WHERE id = ?", (report_id,)
            ).fetchone()
            if deleted is None:
                return False
            self.db.execute("DELETE FROM messages WHERE report_id = ?", (report_id,))
            self.db.execute("DELETE FROM reports WHERE id = ?", (report_id,))
            self.db.commit()
        return True

    def cleanup(self, retention_days, now=None):
        now = int(time.time() if now is None else now)
        cutoff = now - int(retention_days) * 86400
        with self.lock:
            self.db.execute(
                "DELETE FROM messages WHERE report_id IN "
                "(SELECT id FROM reports WHERE received_at < ?)",
                (cutoff,),
            )
            deleted = self.db.execute(
                "DELETE FROM reports WHERE received_at < ?", (cutoff,)
            ).rowcount
            self.db.commit()
        return deleted
