# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

import datetime as dt
import html
import json
import re
import urllib.parse

from schema import (
    MAX_MESSAGE_CHARS,
    MAX_NOTES_CHARS,
    REPORT_STATUS_LABELS,
    REPORT_STATUSES,
    ValidationError,
    analyze_log,
    normalize_log_options,
    normalize_status,
    resolve_assignee,
    select_log_lines,
    validate_message_body,
    validate_notes,
)


class AdminReportUiMixin:
    def handle_detail(self, report_id, query=None):
        query = query or {}
        row = self.app.store.get(report_id)
        if row is None:
            self.send_text(404, "Report not found.\n")
            return
        body = row["body"]
        self.app.symbols.symbolize_report(body)
        platform = body.get("platform") if isinstance(body.get("platform"), dict) else {}
        hardware = body.get("hardware") if isinstance(body.get("hardware"), dict) else {}
        build = body.get("build") if isinstance(body.get("build"), dict) else {}
        game = body.get("game") if isinstance(body.get("game"), dict) else {}
        failure = body.get("failure") if isinstance(body.get("failure"), dict) else {}

        def fact(label, value):
            text = "" if value is None else str(value)
            return (
                f'<div class="fact"><span class="label">{html.escape(label)}</span>'
                f'<span class="value">{html.escape(text or "—")}</span></div>'
            )

        def fact_section(title, facts):
            return (
                f"<h2>{html.escape(title)}</h2>"
                f'<div class="card facts">{"".join(facts)}</div>'
            )

        memory = hardware.get("memory_gib")
        memory_text = f"{memory} GiB" if memory is not None else ""
        available = hardware.get("available_gib")
        available_text = f"{available} GiB" if available is not None else ""
        pagefile = hardware.get("pagefile_gib")
        pagefile_text = f"{pagefile} GiB" if pagefile is not None else ""
        system_facts = [
            fact("Operating system", platform.get("os")),
            fact("OS version", platform.get("os_version")),
            fact("Architecture", platform.get("arch")),
            fact("CPU", hardware.get("cpu")),
            fact("Memory", memory_text),
            fact("Available memory", available_text),
            fact("Page file / swap", pagefile_text),
            fact("GPU", hardware.get("gpu")),
            fact("GPU driver", hardware.get("gpu_driver")),
            fact("Graphics API", hardware.get("gpu_api")),
        ]
        if "commit_used_gib" in hardware or "commit_limit_gib" in hardware:
            commit_used = hardware.get("commit_used_gib")
            commit_limit = hardware.get("commit_limit_gib")
            system_facts.append(
                fact(
                    "Commit used / limit",
                    f"{commit_used if commit_used is not None else 0} / "
                    f"{commit_limit if commit_limit is not None else 0} GiB",
                )
            )
        system_html = fact_section("System", system_facts)
        game_title = self.app.game_title(game.get("program_id"))
        build_html = fact_section(
            "Game and build",
            [
                fact("Game", game_title or game.get("program_id")),
                fact("Game version", game.get("version")),
                fact("State", body.get("state")),
                fact("Build channel", build.get("channel")),
                fact("Commit", build.get("commit")),
            ],
        )
        session = body.get("session") if isinstance(body.get("session"), dict) else {}
        session_html = ""
        if session:
            events = session.get("events") if isinstance(session.get("events"), list) else []
            session_facts = [
                fact("Session", session.get("id")),
                fact("Force stopped", "yes" if session.get("force_stopped") else "no"),
                fact("After shutdown began", "yes" if session.get("after_shutdown") else "no"),
                fact("Launch events", len(events)),
            ]
            event_lines = []
            for event in events:
                if not isinstance(event, dict):
                    continue
                event_lines.append(
                    f"{event.get('at_s', 0)} s: {event.get('event', '')}"
                )
            event_text = "\n".join(event_lines) if event_lines else "No session events."
            session_html = fact_section("Session", session_facts) + (
                f'<h2>Launch timeline</h2><div class="card"><pre>'
                f"{html.escape(event_text)}</pre></div>"
            )
        first_failure = (
            body.get("first_failure") if isinstance(body.get("first_failure"), dict) else {}
        )
        first_failure_html = ""
        if first_failure:
            first_failure_html = fact_section(
                "First failure",
                [
                    fact("Kind", first_failure.get("kind")),
                    fact("Code", first_failure.get("code")),
                    fact("Thread", first_failure.get("thread")),
                    fact("Where", first_failure.get("where")),
                    fact("Access", first_failure.get("access")),
                    fact("Error", first_failure.get("error")),
                    fact("GPU fault", first_failure.get("gpu_fault")),
                    fact("At seconds", first_failure.get("at_s")),
                ],
            )
        ipc = body.get("ipc") if isinstance(body.get("ipc"), list) else []
        ipc_html = ""
        if ipc:
            lines = []
            for call in ipc:
                if not isinstance(call, dict):
                    continue
                lines.append(
                    f"{call.get('at_s', 0)} s  {call.get('service', '')}  "
                    f"{call.get('function', '') or '-'}  cmd {call.get('command', 0)}  "
                    f"result {int(call.get('result', 0)):#x}"
                )
            ipc_html = (
                f'<h2>Recent guest IPC calls <span class="muted">({len(lines)})</span></h2>'
                f'<div class="card"><pre>{html.escape(chr(10).join(lines))}</pre></div>'
            )
        failed_api = body.get("failed_api") if isinstance(body.get("failed_api"), dict) else {}
        failed_api_html = ""
        if failed_api:
            failed_api_html = fact_section(
                "Failed API",
                [
                    fact("API", failed_api.get("api")),
                    fact("Result", failed_api.get("result")),
                    fact("Allocation bytes", failed_api.get("allocation_bytes")),
                ],
            )
        graphics = body.get("graphics") if isinstance(body.get("graphics"), dict) else {}
        graphics_html = ""
        if graphics:
            graphics_lines = [
                f"{key} = {value}" for key, value in sorted(graphics.items())
            ]
            graphics_html = (
                f'<h2>Effective graphics settings <span class="muted">({len(graphics)})</span></h2>'
                f'<div class="card"><pre>{html.escape(chr(10).join(graphics_lines))}</pre></div>'
            )
        breadcrumbs = (
            body.get("gpu_breadcrumbs")
            if isinstance(body.get("gpu_breadcrumbs"), list)
            else []
        )
        breadcrumb_html = ""
        if breadcrumbs:
            lines = []
            for item in breadcrumbs:
                if not isinstance(item, dict):
                    continue
                line = (
                    f"{item.get('at_s', 0)} s  {item.get('kind', '')}  "
                    f"{item.get('api', '')}  {item.get('result', '')}"
                )
                if item.get("hash", "0x0") not in ("0x0", ""):
                    line += f"  hash {item.get('hash')}"
                if item.get("size_bytes"):
                    line += f"  bytes {item.get('size_bytes')}"
                if item.get("budget_bytes"):
                    line += f"  budget {item.get('budget_bytes')}"
                if item.get("tick"):
                    line += f"  tick {item.get('tick')}"
                lines.append(line)
            breadcrumb_html = (
                f'<h2>GPU breadcrumbs <span class="muted">({len(lines)})</span></h2>'
                f'<div class="card"><pre>{html.escape(chr(10).join(lines))}</pre></div>'
            )
        failure_html = ""
        stack_html = ""
        if row["kind"] != "manual" and failure:
            frames = failure.get("frames") if isinstance(failure.get("frames"), list) else []
            extra_threads = (
                failure.get("threads") if isinstance(failure.get("threads"), list) else []
            )
            failure_facts = [
                fact("Code", failure.get("code")),
                fact("Fault access", failure.get("access")),
                fact("Fault error", failure.get("error")),
                fact("GPU fault", failure.get("gpu_fault")),
                fact("Thread", failure.get("thread")),
                fact("Where", failure.get("where")),
                fact("Stack frames", len(frames) if frames else None),
            ]
            if extra_threads:
                failure_facts.append(fact("Captured threads", 1 + len(extra_threads)))
            if "elapsed_s" in failure:
                failure_facts.append(fact("Elapsed seconds", failure.get("elapsed_s")))
            if "still_s" in failure:
                failure_facts.append(fact("Still seconds", failure.get("still_s")))
            failure_html = fact_section("Failure", failure_facts)

            def stack_block(thread_name, thread_frames):
                lines = []
                for frame in thread_frames:
                    if not isinstance(frame, dict):
                        continue
                    module = frame.get("module", "")
                    offset = frame.get("offset", "")
                    symbol = frame.get("symbol")
                    text = f"{module} {offset}"
                    if isinstance(symbol, dict):
                        function = symbol.get("function", "")
                        file_name = symbol.get("file", "")
                        line = symbol.get("line")
                        location = file_name
                        if line:
                            location = f"{location}:{line}" if location else f"line {line}"
                        detail = function
                        if location:
                            detail = f"{detail} ({location})" if detail else location
                        if detail:
                            text += f"  {detail}"
                    lines.append(html.escape(text))
                body = "\n".join(lines) if lines else "(no frames)"
                return (
                    f'<div class="stack"><div class="muted">{html.escape(str(thread_name or "thread"))}</div>'
                    f"<pre>{body}</pre></div>"
                )

            stacks = []
            if frames:
                stacks.append(stack_block(failure.get("thread") or "thread", frames))
            for group in extra_threads:
                if not isinstance(group, dict):
                    continue
                group_frames = (
                    group.get("frames") if isinstance(group.get("frames"), list) else []
                )
                stacks.append(stack_block(group.get("thread") or "thread", group_frames))
            if stacks:
                stack_html = (
                    '<h2>Thread stacks</h2><div class="card">'
                    + "".join(stacks)
                    + "</div>"
                )
        attachments = body.get("attachments")
        attachment_html = ""
        if isinstance(attachments, list) and attachments:
            figures = []
            for attachment in attachments:
                if not isinstance(attachment, dict):
                    continue
                name = attachment.get("name", "")
                kind = attachment.get("kind", "")
                mime = attachment.get("mime", "")
                data = attachment.get("data_base64", "")
                if mime not in ("image/png", "image/jpeg") or not isinstance(data, str):
                    continue
                if not re.fullmatch(r"[A-Za-z0-9+/=]+", data):
                    continue
                figures.append(
                    f'<figure><img src="data:{mime};base64,{data}" alt="{html.escape(str(name))}">'
                    f'<figcaption>{html.escape(str(kind))} · {html.escape(str(name))} · '
                    f'{len(data) * 3 // 4} bytes</figcaption></figure>'
                )
            if figures:
                attachment_html = (
                    '<h2>Attachments</h2><div class="attachments">'
                    + "".join(figures)
                    + "</div>"
                )
        description = body.get("description")
        description_html = ""
        if isinstance(description, str) and description:
            description_html = f"<h2>Description</h2><pre>{html.escape(description)}</pre>"
        log = body.get("log")
        log_html = ""
        if isinstance(log, str) and log:
            counts, findings, log_lines = analyze_log(log)
            log_type, log_sort = normalize_log_options(query)
            report_link = self.admin_url("/report/" + urllib.parse.quote(report_id))

            def log_url(type_key, sort_key):
                params = {}
                if type_key != "all":
                    params["log_type"] = type_key
                if sort_key != "time":
                    params["log_sort"] = sort_key
                suffix = "?" + urllib.parse.urlencode(params) if params else ""
                return report_link + suffix

            def pill(label, url, active, count=None):
                count_html = (
                    f'<span class="pill-count">{count}</span>' if count is not None else ""
                )
                cls = "pill active" if active else "pill"
                return (
                    f'<a class="{cls}" href="{html.escape(url)}">'
                    f"{html.escape(label)}{count_html}</a>"
                )

            entries = select_log_lines(log_lines, log_type, log_sort)
            displayed_numbers = {number for number, line, level in entries}
            rendered_lines = []
            for number, line, level in entries:
                css = (
                    " log-" + level.lower()
                    if level in ("Warning", "Error", "Critical")
                    else ""
                )
                rendered_lines.append(
                    f'<span class="log-line{css}" id="log-{number}">{html.escape(line)}</span>'
                )
            errors = [item for item in findings if item[1] in ("Error", "Critical")]
            counts_parts = []
            if counts["criticals"]:
                counts_parts.append(
                    f'<span class="badge critical">{counts["criticals"]} critical</span>'
                )
            if counts["errors"]:
                counts_parts.append(
                    f'<span class="badge error">{counts["errors"]} error'
                    f'{"s" if counts["errors"] != 1 else ""}</span>'
                )
            if counts["warnings"]:
                counts_parts.append(
                    f'<span class="badge warning">{counts["warnings"]} warning'
                    f'{"s" if counts["warnings"] != 1 else ""}</span>'
                )
            if counts["nvn_lines"]:
                counts_parts.append(
                    f'<span class="badge nvn">{counts["nvn_lines"]} NVN</span>'
                )
            counts_html = (
                f'<span class="log-counts">{"".join(counts_parts)}</span>'
                if counts_parts
                else ""
            )
            if errors:
                items = []
                for number, level, line in errors[:50]:
                    if number in displayed_numbers:
                        target = f"#log-{number}"
                    else:
                        target = log_url("all", log_sort) + f"#log-{number}"
                    items.append(
                        f'<li class="log-{level.lower()}"><a href="{html.escape(target)}">'
                        f'Line {number}</a>: {html.escape(line)}</li>'
                    )
                if len(errors) > 50:
                    items.append(
                        f'<li class="muted">... and {len(errors) - 50} more error/critical lines</li>'
                    )
                issues_html = (
                    f'<h2>Errors in log <span class="muted">({len(errors)})</span></h2>'
                    f'<div class="card log-issues"><ul>{"".join(items)}</ul></div>'
                )
            elif counts["warnings"]:
                issues_html = (
                    '<p class="muted">No Error or Critical log entries; '
                    f'{counts["warnings"]} warning line(s) are highlighted in the log.</p>'
                )
            else:
                issues_html = (
                    '<p class="muted">No Warning, Error or Critical log entries were found.</p>'
                )
            tabs = (
                pill("All", log_url("all", log_sort), log_type == "all", len(log_lines))
                + pill("Warnings", log_url("warning", log_sort), log_type == "warning",
                       counts["warnings"])
                + pill("Errors", log_url("error", log_sort), log_type == "error",
                       counts["errors"])
                + pill("Critical", log_url("critical", log_sort), log_type == "critical",
                       counts["criticals"])
                + pill("NVN", log_url("nvn", log_sort), log_type == "nvn",
                       counts["nvn_lines"])
            )
            sorts = (
                '<span class="muted">Sort:</span>'
                + pill("Oldest → latest", log_url(log_type, "time"), log_sort == "time")
                + pill("Latest → oldest", log_url(log_type, "newest"), log_sort == "newest")
                + pill("Sort by type", log_url(log_type, "type"), log_sort == "type")
            )
            controls_html = (
                '<div class="log-controls"><span class="log-tabs">'
                + tabs
                + '</span><span class="log-sort">'
                + sorts
                + "</span></div>"
            )
            shown_note = ""
            if log_type != "all":
                shown_note = (
                    f'<p class="muted">Showing {len(entries)} of {len(log_lines)} lines '
                    f'({html.escape(log_type)}).</p>'
                )
            if rendered_lines:
                log_pre = f'<pre>{"".join(rendered_lines)}</pre>'
            else:
                log_pre = '<p class="notice">No log lines match this type.</p>'
            log_html = (
                issues_html
                + f'<h2>Log <span class="muted">({counts["bytes"]} bytes, '
                f'{len(log_lines)} lines)</span>{counts_html}</h2>'
                + controls_html
                + shown_note
                + log_pre
            )
        display = dict(body)
        display.pop("log", None)
        if isinstance(display.get("attachments"), list):
            display["attachments"] = [
                {
                    **{key: value for key, value in item.items() if key != "data_base64"},
                    "data_base64": f"<{len(item.get('data_base64', ''))} base64 characters omitted>",
                }
                if isinstance(item, dict)
                else item
                for item in display["attachments"]
            ]
        raw = json.dumps(display, ensure_ascii=False, indent=2, sort_keys=True)
        notice = ""
        if row["kind"] != "manual":
            notice = (
                '<p class="notice">Automatic reports never include screenshots or frame images. '
                "Only manual bug reports can attach them.</p>"
            )
        kind_badge = (
            f'<span class="badge {html.escape(row["kind"])}">{html.escape(row["kind"])}</span>'
        )
        status_label = REPORT_STATUS_LABELS.get(row["status"], row["status"])
        status_badge = (
            f'<span class="badge status-{html.escape(row["status"])}">'
            f'{html.escape(status_label)}</span>'
        )
        received = self.format_received(row["received_at"])
        report_link = self.admin_url("/report/" + urllib.parse.quote(report_id))
        messages, _, _, _ = self.app.store.list_messages(report_id, mark_read="maintainer")
        rendered_messages = []
        for message in messages:
            if message["author"] == "maintainer":
                author = "Maintainer"
                if message["author_login"]:
                    author += f" · {message['author_login']}"
                css = "message message-maintainer"
            else:
                author = "Reporter"
                css = "message message-sender"
            timestamp = dt.datetime.fromtimestamp(message["created_at"], tz=dt.UTC)
            rendered_messages.append(
                f'<div class="{css}">'
                f'<div class="message-head"><strong>{html.escape(author)}</strong>'
                f'<time datetime="{html.escape(timestamp.isoformat())}">'
                f'{html.escape(self.format_received(message["created_at"]))}</time></div>'
                f'<div class="message-body">{html.escape(message["body"])}</div>'
                "</div>"
            )
        thread_html = (
            "".join(rendered_messages)
            if rendered_messages
            else '<p class="muted">No messages yet.</p>'
        )
        status_options_html = "".join(
            f'<option value="{html.escape(status)}"'
            f'{" selected" if status == row["status"] else ""}>'
            f'{html.escape(REPORT_STATUS_LABELS[status])}</option>'
            for status in REPORT_STATUSES
        )
        members = self.github_org_members()
        include_me = (
            self.identity.get("login", "")
            if self.identity.get("via") == "github"
            else ""
        )
        triage_html = (
            "<h2>Triage</h2>"
            '<div class="card">'
            f'<form class="triage-form" method="post" '
            f'action="{html.escape(report_link + "/status")}">'
            f'<label>Status <select name="status">{status_options_html}</select></label>'
            '<button type="submit">Save status</button></form>'
            f'<form class="triage-form" method="post" '
            f'action="{html.escape(report_link + "/assignee")}">'
            + self.render_member_menu(
                row["assignee"], members, "Unassigned", include_me
            )
            + "</form>"
            "</div>"
        )
        notes_meta = ""
        if row["notes_updated_at"]:
            notes_meta = (
                '<p class="muted">Last updated '
                f'{html.escape(self.format_received(row["notes_updated_at"]))}'
                + (
                    f' by {html.escape(row["notes_updated_by"])}'
                    if row["notes_updated_by"]
                    else ""
                )
                + "</p>"
            )
        notes_html = (
            "<h2>Internal notes</h2>"
            '<div class="card">'
            '<p class="muted">Maintainer and agent memory for this report. Not shown to the '
            "sender and never sent to Discord.</p>"
            f"{notes_meta}"
            f'<form method="post" action="{html.escape(report_link + "/notes")}">'
            '<label class="muted" for="report-notes">Notes</label>'
            f'<textarea id="report-notes" name="notes" maxlength="{MAX_NOTES_CHARS}">'
            f'{html.escape(row["notes"])}</textarea>'
            '<p><button type="submit">Save notes</button></p></form>'
            "</div>"
        )
        messages_html = (
            f'<h2>Messages <span class="muted">({len(messages)})</span></h2>'
            '<div class="card">'
            '<p class="muted">Private conversation with the report sender. Only maintainers and '
            "the sender with their deletion key can read these messages; they are never sent to "
            "Discord.</p>"
            f"{thread_html}"
            f'<form method="post" action="{html.escape(report_link + "/messages")}">'
            '<label class="muted" for="message-body">Message to sender</label>'
            '<textarea id="message-body" name="body" maxlength="4000" required></textarea>'
            '<p><button type="submit">Send message</button></p></form>'
            "</div>"
        )
        delete_link = self.admin_url("/delete/" + urllib.parse.quote(report_id))
        content = (
            '<div class="detail-top">'
            f'<a href="{html.escape(self.admin_url("/"))}">← All reports</a>'
            f'<span class="delete-zone"><a class="button danger" '
            f'href="{html.escape(delete_link)}">Delete report</a></span>'
            "</div>"
            f"<h2>{html.escape(report_id)}</h2>"
            f"{system_html}"
            f'<div class="card meta">'
            f'<span>Kind: {kind_badge}</span>'
            f'<span>Status: {status_badge}</span>'
            f'<span class="assignee-cell">Assignee: '
            + (self.render_avatar(row["assignee"]) if row["assignee"] else "")
            + f'<strong>{html.escape(row["assignee"] or "—")}</strong></span>'
            f'<span>Build: <strong>{html.escape(row["build_tag"])}</strong></span>'
            f'<span>Received: <strong>{html.escape(received)}</strong></span>'
            f'<span>Outcome: <strong>{html.escape(row["outcome"] or "—")}</strong></span>'
            f'<span>Messages: <strong>{len(messages)}</strong></span>'
            "</div>"
            f"{triage_html}{notes_html}{messages_html}"
            f"{notice}{build_html}{session_html}{first_failure_html}{failure_html}"
            f"{stack_html}{failed_api_html}{ipc_html}{breadcrumb_html}{graphics_html}"
            f"{description_html}{attachment_html}{log_html}"
            "<h2>Report fields</h2>"
            f"<details><summary>Show JSON</summary><pre>{html.escape(raw)}</pre></details>"
        )
        self.send_html(200, self.page_shell("Report " + report_id, content, "reports"))


    def handle_report_status(self, report_id, form):
        try:
            status = normalize_status(form.get("status", ""))
        except ValidationError as error:
            self.send_text(400, str(error) + "\n")
            return
        if not self.app.store.update_triage(report_id, status=status):
            self.send_text(404, "Report not found.\n")
            return
        report_link = self.admin_url("/report/" + urllib.parse.quote(report_id))
        self.send_redirect(report_link, status=303)


    def handle_report_assignee(self, report_id, form):
        try:
            assignee = resolve_assignee(form.get("assignee", ""), self.identity)
        except ValidationError as error:
            self.send_text(400, str(error) + "\n")
            return
        if not self.app.store.update_triage(report_id, assignee=assignee):
            self.send_text(404, "Report not found.\n")
            return
        report_link = self.admin_url("/report/" + urllib.parse.quote(report_id))
        self.send_redirect(report_link, status=303)


    def handle_report_notes(self, report_id, form):
        try:
            notes = validate_notes(form.get("notes", ""))
        except ValidationError as error:
            self.send_text(400, str(error) + "\n")
            return
        if not self.app.store.update_report(
            report_id,
            notes=notes,
            editor=self.identity.get("login", ""),
        ):
            self.send_text(404, "Report not found.\n")
            return
        report_link = self.admin_url("/report/" + urllib.parse.quote(report_id))
        self.send_redirect(report_link, status=303)


    def handle_report_message(self, report_id, form):
        try:
            text = validate_message_body(form.get("body", ""))
        except ValidationError as error:
            self.send_text(400, str(error) + "\n")
            return
        message = self.app.store.add_message(
            report_id,
            "maintainer",
            self.identity.get("login", ""),
            text,
        )
        if message is None:
            self.send_text(404, "Report not found.\n")
            return
        report_link = self.admin_url("/report/" + urllib.parse.quote(report_id))
        self.send_redirect(report_link, status=303)
