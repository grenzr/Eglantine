# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

import base64
import datetime as dt
import re

from schema import (
    DEFAULT_REPORT_STATUS,
    LOG_TYPES,
    MAX_MESSAGE_CHARS,
    MAX_NOTES_CHARS,
    REPORT_BOOL_FILTERS,
    REPORT_KINDS,
    REPORT_MAX_FILTERS,
    REPORT_MIN_FILTERS,
    REPORT_SORT_FIELDS,
    REPORT_STATUS_LABELS,
    REPORT_STATUSES,
    REPORT_STRING_FILTERS,
    REPORT_SUMMARY_FIELDS,
    ValidationError,
    analyze_log,
    attachment_metadata,
    format_message,
    log_metrics,
    normalize_log_options,
    normalize_status,
    query_optional_bool,
    require_keys,
    resolve_assignee,
    select_log_lines,
    validate_message_body,
    validate_notes,
)


class AdminApiMixin:
    def handle_api_me(self):
        self.send_json(
            200,
            {
                "login": self.identity.get("login", ""),
                "via": self.identity.get("via", ""),
                "orgs": self.identity.get("orgs", []),
            },
        )


    def handle_api_capabilities(self):
        self.send_json(
            200,
            {
                "summary_fields": list(REPORT_SUMMARY_FIELDS),
                "string_filters": list(REPORT_STRING_FILTERS),
                "min_filters": list(REPORT_MIN_FILTERS),
                "max_filters": list(REPORT_MAX_FILTERS),
                "bool_filters": list(REPORT_BOOL_FILTERS),
                "date_filters": ["since", "until"],
                "sort_fields": list(REPORT_SORT_FIELDS),
                "default_sort": {"sort": "received", "dir": "desc"},
                "log_types": list(LOG_TYPES),
                "log_sorts": ["time", "newest", "type"],
                "kinds": list(REPORT_KINDS),
                "statuses": list(REPORT_STATUSES),
                "status_labels": dict(REPORT_STATUS_LABELS),
                "default_status": DEFAULT_REPORT_STATUS,
                "message_max_length": MAX_MESSAGE_CHARS,
                "notes_max_length": MAX_NOTES_CHARS,
            },
        )


    def handle_api_list(self, query):
        summaries = self.report_summaries(query)
        fields = None
        raw_fields = query.get("fields", [""])[0].strip()
        if raw_fields and raw_fields.lower() != "all":
            requested = [name.strip() for name in raw_fields.split(",") if name.strip()]
            if not requested:
                self.send_error_json(400, "invalid_request", "fields must not be empty")
                return
            unknown = [name for name in requested if name not in REPORT_SUMMARY_FIELDS]
            if unknown:
                self.send_error_json(
                    400,
                    "invalid_request",
                    "Unknown fields: " + ", ".join(unknown),
                )
                return
            fields = requested
        try:
            limit = int(query.get("limit", ["100"])[0])
        except ValueError:
            limit = 100
        try:
            offset = int(query.get("offset", ["0"])[0])
        except ValueError:
            offset = 0
        limit = max(1, min(limit, 500))
        offset = max(0, offset)
        page = summaries[offset : offset + limit]
        if fields is not None:
            page = [{name: item[name] for name in fields} for item in page]
        response = {
            "reports": page,
            "total": len(summaries),
            "limit": limit,
            "offset": offset,
        }
        if fields is not None:
            response["fields"] = fields
        self.send_json(200, response)


    def handle_api_detail(self, report_id, query):
        row = self.app.store.get(report_id)
        if row is None:
            self.send_error_json(404, "not_found", "Report not found.")
            return
        report = dict(row["body"])
        self.app.symbols.symbolize_report(report)
        log = report.get("log")
        counts, _, log_lines = analyze_log(log)
        log_type, log_sort = normalize_log_options(query)
        entries = select_log_lines(log_lines, log_type, log_sort)
        include_log = query_optional_bool(query, "include_log")
        if include_log is False:
            report.pop("log", None)
        elif isinstance(log, str) and log and (log_type != "all" or log_sort != "time"):
            text = "\n".join(line for _, line, _ in entries)
            if text and log.endswith("\n"):
                text += "\n"
            report["log"] = text
        include_attachments = query_optional_bool(query, "include_attachments")
        if include_attachments is False and isinstance(report.get("attachments"), list):
            report["attachments"] = [
                attachment_metadata(item) if isinstance(item, dict) else item
                for item in report["attachments"]
            ]
        message_counts = self.app.store.message_counts(report_id)
        response = {
            "id": row["id"],
            "received_at": dt.datetime.fromtimestamp(row["received_at"], tz=dt.UTC).isoformat(),
            "kind": row["kind"],
            "build_tag": row["build_tag"],
            "program_id": row["program_id"],
            "game_title": self.app.game_title(row["program_id"]),
            "outcome": row["outcome"],
            "status": row["status"],
            "status_label": REPORT_STATUS_LABELS.get(row["status"], row["status"]),
            "assignee": row["assignee"],
            "notes": row["notes"],
            "notes_updated_at": (
                dt.datetime.fromtimestamp(row["notes_updated_at"], tz=dt.UTC).isoformat()
                if row["notes_updated_at"]
                else ""
            ),
            "notes_updated_by": row["notes_updated_by"],
            "message_count": message_counts["total"],
            "unread_messages": message_counts["unread_from_sender"],
            "log_metrics": log_metrics(counts, len(log_lines)),
            "report": report,
        }
        if log_type != "all" or log_sort != "time":
            response["log_view"] = {
                "type": log_type,
                "sort": log_sort,
                "matched_lines": len(entries),
            }
        self.send_json(200, response)


    def handle_api_update(self, report_id):
        try:
            value = self.read_json_body()
        except ValidationError as error:
            self.send_error_json(400, "invalid_request", str(error))
            return
        unknown = set(value) - {"status", "assignee", "notes"}
        if unknown:
            self.send_error_json(
                400, "invalid_request", "Unknown fields: " + ", ".join(sorted(unknown))
            )
            return
        if not value:
            self.send_error_json(
                400, "invalid_request", "Provide status, assignee and/or notes."
            )
            return
        try:
            status = normalize_status(value["status"]) if "status" in value else None
            assignee = (
                resolve_assignee(value["assignee"], self.identity)
                if "assignee" in value
                else None
            )
            notes = validate_notes(value["notes"]) if "notes" in value else None
        except ValidationError as error:
            self.send_error_json(400, "invalid_request", str(error))
            return
        if not self.app.store.update_report(
            report_id,
            status=status,
            assignee=assignee,
            notes=notes,
            editor=self.identity.get("login", ""),
        ):
            self.send_error_json(404, "not_found", "Report not found.")
            return
        row = self.app.store.get(report_id)
        self.send_json(
            200,
            {
                "id": row["id"],
                "status": row["status"],
                "status_label": REPORT_STATUS_LABELS.get(row["status"], row["status"]),
                "assignee": row["assignee"],
                "notes": row["notes"],
                "notes_updated_at": (
                    dt.datetime.fromtimestamp(row["notes_updated_at"], tz=dt.UTC).isoformat()
                    if row["notes_updated_at"]
                    else ""
                ),
                "notes_updated_by": row["notes_updated_by"],
            },
        )


    def handle_api_messages_list(self, report_id, query):
        row = self.app.store.get(report_id)
        if row is None:
            self.send_error_json(404, "not_found", "Report not found.")
            return
        mark_read = query_optional_bool(query, "mark_read") is True
        messages, marked, unread_sender, _ = self.app.store.list_messages(
            report_id, mark_read="maintainer" if mark_read else None
        )
        self.send_json(
            200,
            {
                "report_id": report_id,
                "status": row["status"],
                "status_label": REPORT_STATUS_LABELS.get(row["status"], row["status"]),
                "assignee": row["assignee"],
                "unread_messages": unread_sender,
                "marked_read": marked,
                "messages": [format_message(message) for message in messages],
            },
        )


    def handle_api_messages_post(self, report_id):
        try:
            value = self.read_json_body()
            require_keys(value, ("body",), "message")
            text = validate_message_body(value["body"])
        except ValidationError as error:
            self.send_error_json(400, "invalid_request", str(error))
            return
        message = self.app.store.add_message(
            report_id,
            "maintainer",
            self.identity.get("login", ""),
            text,
        )
        if message is None:
            self.send_error_json(404, "not_found", "Report not found.")
            return
        self.send_json(201, {"message": format_message(message)})


    def handle_api_log(self, report_id, query):
        row = self.app.store.get(report_id)
        if row is None:
            self.send_error_json(404, "not_found", "Report not found.")
            return
        log = row["body"].get("log")
        log = log if isinstance(log, str) else ""
        counts, _, log_lines = analyze_log(log)
        log_type, log_sort = normalize_log_options(query)
        entries = select_log_lines(log_lines, log_type, log_sort)
        try:
            offset = max(0, int(query.get("offset", ["0"])[0]))
        except ValueError:
            offset = 0
        limit = None
        raw_limit = query.get("limit", [""])[0].strip()
        if raw_limit:
            try:
                limit = max(1, min(int(raw_limit), 5000))
            except ValueError:
                limit = None
        page = entries[offset:] if limit is None else entries[offset : offset + limit]
        self.send_json(
            200,
            {
                "id": row["id"],
                "game_title": self.app.game_title(row["program_id"]),
                "log_type": log_type,
                "log_sort": log_sort,
                "total_lines": len(log_lines),
                "matched_lines": len(entries),
                "returned_lines": len(page),
                "offset": offset,
                "limit": limit,
                "counts": log_metrics(counts, len(log_lines)),
                "lines": [
                    {
                        "number": number,
                        "severity": level or None,
                        "nvn": "nvn" in line.casefold(),
                        "text": line,
                    }
                    for number, line, level in page
                ],
            },
        )


    def handle_api_attachment(self, report_id, index):
        row = self.app.store.get(report_id)
        if row is None:
            self.send_error_json(404, "not_found", "Report not found.")
            return
        attachments = row["body"].get("attachments")
        if not isinstance(attachments, list) or index < 0 or index >= len(attachments):
            self.send_error_json(404, "not_found", "Attachment not found.")
            return
        attachment = attachments[index]
        if not isinstance(attachment, dict):
            self.send_error_json(404, "not_found", "Attachment not found.")
            return
        mime = attachment.get("mime")
        data = attachment.get("data_base64")
        if mime not in ("image/png", "image/jpeg") or not isinstance(data, str):
            self.send_error_json(404, "not_found", "Attachment not found.")
            return
        try:
            raw = base64.b64decode(data, validate=True)
        except Exception:
            self.send_error_json(404, "not_found", "Attachment not found.")
            return
        name = re.sub(r"[^A-Za-z0-9._-]", "_", str(attachment.get("name", "image")))
        self.send_bytes(
            200,
            raw,
            mime,
            extra_headers=(("Content-Disposition", f'inline; filename="{name}"'),),
        )
