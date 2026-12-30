# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

import datetime as dt
import html
import urllib.parse

from schema import (
    DEFAULT_REPORT_STATUS,
    LOG_TYPES,
    MAX_NOTES_CHARS,
    REPORT_BOOL_FILTERS,
    REPORT_KINDS,
    REPORT_MAX_FILTERS,
    REPORT_MIN_FILTERS,
    REPORT_SORT_FIELDS,
    REPORT_STATUS_LABELS,
    REPORT_STATUS_ORDER,
    REPORT_STATUSES,
    REPORT_STRING_FILTERS,
    REPORT_SUMMARY_FIELDS,
    normalize_status,
    parse_time_bound,
    query_optional_bool,
)


class AdminUiMixin:
    def report_summaries(self, query):
        q = query.get("q", [""])[0].strip().casefold()
        sort = query.get("sort", ["received"])[0].strip()
        if sort not in REPORT_SORT_FIELDS:
            sort = "received"
        direction = query.get("dir", [""])[0].strip().lower()
        if direction not in ("asc", "desc"):
            direction = "desc" if sort == "received" else "asc"
        string_filters = {}
        for query_name, field in REPORT_STRING_FILTERS.items():
            raw = query.get(query_name, [""])[0].strip()
            if not raw:
                continue
            if query_name == "status":
                value = normalize_status(raw, strict=False) or raw.casefold()
            else:
                value = raw.casefold()
            string_filters[field] = value
        min_filters = {}
        for query_name, field in REPORT_MIN_FILTERS.items():
            raw = query.get(query_name, [""])[0].strip()
            if raw:
                try:
                    min_filters[field] = int(raw)
                except ValueError:
                    pass
        max_filters = {}
        for query_name, field in REPORT_MAX_FILTERS.items():
            raw = query.get(query_name, [""])[0].strip()
            if raw:
                try:
                    max_filters[field] = int(raw)
                except ValueError:
                    pass
        bool_filters = {}
        for query_name, field in REPORT_BOOL_FILTERS.items():
            flag = query_optional_bool(query, query_name)
            if flag is not None:
                bool_filters[field] = flag
        since = parse_time_bound(query.get("since", [""])[0])
        until = parse_time_bound(query.get("until", [""])[0], end_of_day=True)
        rows = self.app.store.list_reports()
        items = []
        for row in rows:
            received_ts = row[1]
            if since is not None and received_ts < since:
                continue
            if until is not None and received_ts >= until:
                continue
            status = row[24] or DEFAULT_REPORT_STATUS
            summary = {
                "id": row[0],
                "received_at": dt.datetime.fromtimestamp(row[1], tz=dt.UTC).isoformat(),
                "kind": row[2],
                "build_tag": row[3],
                "program_id": row[4],
                "game_title": self.app.game_title(row[4]),
                "outcome": row[5],
                "status": status,
                "status_label": REPORT_STATUS_LABELS.get(status, status),
                "assignee": row[25] or "",
                "message_count": row[26] or 0,
                "unread_messages": row[27] or 0,
                "notes": row[28] or "",
                "notes_updated_at": (
                    dt.datetime.fromtimestamp(row[29], tz=dt.UTC).isoformat()
                    if row[29]
                    else ""
                ),
                "notes_updated_by": row[30] or "",
                "description": row[6] or "",
                "attachment_count": row[7] or 0,
                "size_bytes": row[8] or 0,
                "os": row[9] or "",
                "os_version": row[10] or "",
                "arch": row[11] or "",
                "gpu": row[12] or "",
                "gpu_driver": row[13] or "",
                "gpu_api": row[14] or "",
                "cpu": row[15] or "",
                "memory_gib": row[16],
                "available_gib": row[31],
                "pagefile_gib": row[32],
                "fault_access": row[33] or "",
                "fault_error": row[34] or "",
                "gpu_fault": row[35] or "",
                "thread_count": row[36] or 0,
                "force_stopped": bool(row[37]),
                "after_shutdown": bool(row[38]),
                "first_failure_kind": row[39] or "",
                "first_failure_code": row[40] or "",
                "ipc_count": row[41] or 0,
                "gpu_breadcrumb_count": row[42] or 0,
                "gpu_last_kind": row[43] or "",
                "gpu_last_api": row[44] or "",
                "gpu_last_result": row[45] or "",
                "commit_used_gib": row[46] or 0,
                "commit_limit_gib": row[47] or 0,
                "failed_api": row[48] or "",
                "failed_result": row[49] or "",
                "allocation_bytes": row[50] or 0,
                "state": row[17] or "",
                "build_channel": row[18] or "",
                "log_bytes": row[19] or 0,
                "log_warnings": row[20] or 0,
                "log_errors": row[21] or 0,
                "log_criticals": row[22] or 0,
                "log_nvn_lines": row[23] or 0,
            }
            if any(
                summary[field].casefold() != expected
                for field, expected in string_filters.items()
            ):
                continue
            if any(
                (summary[field] is None or summary[field] < minimum)
                for field, minimum in min_filters.items()
            ):
                continue
            if any(
                summary[field] is not None and summary[field] > maximum
                for field, maximum in max_filters.items()
            ):
                continue
            if any(
                bool(summary[field]) != wanted
                for field, wanted in bool_filters.items()
            ):
                continue
            if q:
                haystack = " ".join(
                    str(summary[key])
                    for key in (
                        "id", "kind", "build_tag", "program_id", "game_title", "outcome",
                        "status", "status_label", "assignee", "notes", "notes_updated_by",
                        "description", "fault_access", "fault_error", "gpu_fault",
                        "first_failure_kind", "first_failure_code", "gpu_last_kind",
                        "gpu_last_api", "gpu_last_result", "failed_api", "failed_result",
                        "os", "os_version", "arch", "gpu", "gpu_driver", "gpu_api",
                        "cpu", "state", "build_channel",
                    )
                ).casefold()
                if q not in haystack:
                    continue
            items.append(summary)
        field = REPORT_SORT_FIELDS[sort]

        def sort_key(item):
            if field == "game_title":
                value = item["game_title"] or item["program_id"]
            elif field == "status":
                return REPORT_STATUS_ORDER.get(item["status"], len(REPORT_STATUSES))
            else:
                value = item[field]
            if isinstance(value, str):
                return value.casefold()
            return 0 if value is None else value

        items.sort(key=sort_key, reverse=direction == "desc")
        return items


    def format_received(self, value):
        if isinstance(value, (int, float)):
            moment = dt.datetime.fromtimestamp(value, tz=dt.UTC)
        else:
            try:
                moment = dt.datetime.fromisoformat(str(value))
            except ValueError:
                return str(value)
        return moment.astimezone(dt.UTC).strftime("%Y-%m-%d %H:%M:%S UTC")


    def page_shell(self, title, content, active=""):
        login = self.identity.get("login", "")
        via = self.identity.get("via", "")
        account = ""
        if via == "github":
            account = (
                f'<span class="account">Signed in as {html.escape(login)} · '
                f'<a href="{html.escape(self.admin_url("/auth/logout"))}">Sign out</a></span>'
            )
        nav_items = [
            ("reports", "Reports", self.admin_url("/")),
            ("status", "Status", self.admin_url("/status")),
            ("agent", "Agent API", self.admin_url("/agent")),
        ]
        view_items = [
            ("view-crash", "Crashes", self.admin_url("/?kind=crash")),
            ("view-freeze", "Freezes", self.admin_url("/?kind=freeze")),
            ("view-manual", "Bug reports", self.admin_url("/?kind=manual")),
            ("view-errors", "With errors", self.admin_url("/?min_errors=1")),
            ("view-critical", "With critical", self.admin_url("/?min_criticals=1")),
            ("view-nvn", "With NVN log", self.admin_url("/?min_nvn=1")),
        ]
        status_items = [
            (
                "view-status-" + status,
                REPORT_STATUS_LABELS[status],
                self.admin_url("/?status=" + status),
            )
            for status in REPORT_STATUSES
        ]

        def side_button(key, label, url):
            css = "side-button active" if active == key else "side-button"
            return (
                f'<a class="{css}" href="{html.escape(url)}">{html.escape(label)}</a>'
            )

        sidebar = (
            '<nav class="sidebar" aria-label="Admin pages">'
            + "".join(side_button(key, label, url) for key, label, url in nav_items)
            + '<div class="sidebar-title">Report views</div>'
            + "".join(side_button(key, label, url) for key, label, url in view_items)
            + '<div class="sidebar-title">Status</div>'
            + "".join(side_button(key, label, url) for key, label, url in status_items)
            + '<div class="sidebar-title">Links</div>'
            + side_button("privacy", "Privacy notice", self.config.public_url + "/privacy")
            + "</nav>"
        )
        return (
            "<!DOCTYPE html><html lang=\"en\"><head><meta charset=\"utf-8\">"
            "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">"
            f"<title>{html.escape(title)}</title><style>"
            "*{box-sizing:border-box;}"
            "body{font-family:system-ui,-apple-system,'Segoe UI',sans-serif;margin:0;"
            "background:#f3f4f7;color:#1b1b1f;line-height:1.45;}"
            "main{max-width:96rem;margin:0 auto;padding:1.25rem 1.5rem 3rem;}"
            "header{display:flex;justify-content:space-between;align-items:baseline;gap:1rem;"
            "flex-wrap:wrap;margin-bottom:1rem;}"
            ".layout{display:grid;grid-template-columns:12.5rem minmax(0,1fr);gap:1.5rem;"
            "align-items:start;}"
            ".sidebar{position:sticky;top:1rem;display:flex;flex-direction:column;gap:.3rem;"
            "background:#fff;border:1px solid #e0e1e8;border-radius:10px;padding:.55rem;"
            "box-shadow:0 1px 2px rgba(0,0,0,.04);}"
            ".sidebar-title{font-size:.7rem;text-transform:uppercase;letter-spacing:.05em;"
            "color:#777;padding:.55rem .5rem .15rem;}"
            ".side-button{display:block;padding:.42rem .55rem;border-radius:6px;color:#1b1b1f;"
            "font-size:.88rem;font-weight:600;}"
            ".side-button:hover{text-decoration:none;background:#f3f4f7;}"
            ".side-button.active{background:#9f2d5a;color:#fff;}"
            ".page{min-width:0;}"
            "@media(max-width:52rem){.layout{grid-template-columns:1fr;}.sidebar{position:static;"
            "flex-direction:row;flex-wrap:wrap;align-items:center;}"
            ".sidebar-title{width:100%;padding:.25rem .4rem 0;}}"
            "h1{font-size:1.4rem;margin:0;letter-spacing:-.01em;}"
            "h2{font-size:1.05rem;margin:1.5rem 0 .55rem;}"
            "a{color:#9f2d5a;text-decoration:none;}a:hover{text-decoration:underline;}"
            "table{border-collapse:separate;border-spacing:0;width:100%;background:#fff;font-size:.88rem;}"
            "th,td{padding:.5rem .6rem;text-align:left;vertical-align:top;border-bottom:1px solid #e7e7ec;}"
            "th{background:#eceef3;font-size:.78rem;text-transform:uppercase;letter-spacing:.03em;"
            "color:#444;white-space:nowrap;position:sticky;top:0;z-index:1;}"
            "th a{color:inherit;}tr:hover td{background:#faf7fa;}tr:last-child td{border-bottom:0;}"
            ".table-wrap{overflow:auto;max-height:calc(100vh - 15rem);border:1px solid #e0e1e8;"
            "border-radius:10px;background:#fff;box-shadow:0 1px 2px rgba(0,0,0,.04);}"
            ".muted{color:#666;}"
            ".sub{display:block;color:#777;font-size:.78rem;line-height:1.25;margin-top:.15rem;}"
            ".mono{font-family:ui-monospace,SFMono-Regular,Menlo,Consolas,monospace;font-size:.85em;}"
            ".nowrap{white-space:nowrap;}.account{font-size:.9rem;color:#555;}"
            ".bar{display:flex;flex-wrap:wrap;gap:.6rem;align-items:center;margin:1rem 0;}"
            ".bar form{display:flex;flex-wrap:wrap;gap:.5rem;align-items:center;flex:1;}"
            "input[type=search],input[type=text],select,textarea{padding:.42rem .55rem;"
            "border:1px solid #bbb;border-radius:6px;background:#fff;font:inherit;font-size:.9rem;}"
            "input[type=search]{min-width:16rem;flex:1 1 16rem;max-width:26rem;}"
            "input[type=text]{min-width:12rem;}"
            "textarea{width:100%;min-height:5rem;resize:vertical;}"
            ".triage-form{display:flex;flex-wrap:wrap;gap:.7rem 1.2rem;align-items:center;"
            "margin:.6rem 0;}"
            ".member-menu{position:relative;display:inline-block;}"
            ".member-menu>summary{display:inline-flex;align-items:center;gap:.4rem;"
            "padding:.38rem .6rem;border:1px solid #bbb;border-radius:6px;background:#fff;"
            "cursor:pointer;list-style:none;font-size:.9rem;white-space:nowrap;}"
            ".member-menu>summary::-webkit-details-marker{display:none;}"
            ".member-menu[open]>summary{border-color:#9f2d5a;box-shadow:0 0 0 2px rgba(159,45,90,.14);}"
            ".caret{font-size:.7rem;color:#666;margin-left:.1rem;}"
            ".member-list{position:absolute;z-index:30;left:0;top:calc(100% + .25rem);"
            "min-width:15rem;max-height:22rem;overflow:auto;background:#fff;"
            "border:1px solid #d5d6de;border-radius:8px;box-shadow:0 8px 24px rgba(0,0,0,.14);"
            "padding:.3rem;}"
            ".member-option{display:flex;width:100%;align-items:center;gap:.55rem;"
            "padding:.36rem .45rem;border:0;border-radius:5px;background:#fff;text-align:left;"
            "font-size:.88rem;white-space:nowrap;cursor:pointer;}"
            ".member-option:hover,.member-option:focus{background:#f3f4f7;}"
            ".member-option.selected{font-weight:700;background:#faf7fa;}"
            ".member-option .muted{font-weight:400;}"
            ".member-empty{padding:.35rem .45rem;font-size:.85rem;margin:0;}"
            ".avatar{width:20px;height:20px;border-radius:50%;overflow:hidden;flex:0 0 20px;"
            "background:#e3e4ec;display:inline-flex;align-items:center;justify-content:center;}"
            ".avatar img{width:100%;height:100%;display:block;object-fit:cover;}"
            ".assignee-cell{display:inline-flex;align-items:center;gap:.4rem;}"
            ".message{border:1px solid #e0e1e8;border-radius:8px;padding:.65rem .8rem;margin:.6rem 0;"
            "background:#fafafc;}"
            ".message-maintainer{border-left:4px solid #9f2d5a;}"
            ".message-sender{border-left:4px solid #174a7c;}"
            ".message-head{display:flex;flex-wrap:wrap;gap:.5rem;align-items:baseline;"
            "font-size:.82rem;color:#555;margin-bottom:.3rem;}"
            ".message-body{white-space:pre-wrap;overflow-wrap:anywhere;}"
            "button{padding:.42rem .8rem;border:1px solid #aaa;border-radius:6px;background:#fff;"
            "cursor:pointer;font:inherit;font-size:.9rem;}"
            "button:hover{background:#f7f7f9;}button.danger{border-color:#c33;color:#a11;}"
            ".button{display:inline-block;padding:.45rem .9rem;border:1px solid #aaa;border-radius:6px;"
            "background:#fff;color:#1b1b1f;font-size:.9rem;font-weight:600;}"
            ".button:hover{text-decoration:none;background:#f7f7f9;}"
            ".button.danger{border-color:#c33;color:#a11;background:#fff5f5;}"
            ".button.danger:hover{background:#fdecec;}"
            ".detail-top{display:flex;justify-content:space-between;align-items:center;gap:2rem;"
            "margin:0 0 .75rem;}"
            ".delete-zone{margin-left:auto;padding-left:2rem;border-left:1px solid #e0e1e8;}"
            ".badge{display:inline-block;padding:.12rem .45rem;border-radius:999px;font-size:.75rem;"
            "font-weight:600;background:#e8e8ef;color:#333;white-space:nowrap;}"
            ".badge.crash{background:#fde4e4;color:#8b1d1d;}"
            ".badge.freeze{background:#e0ecfb;color:#174a7c;}"
            ".badge.manual{background:#e3f5e8;color:#1c6633;}"
            ".badge.device_lost,.badge.out_of_memory,.badge.launch_failed{background:#fdf0d5;color:#7a5200;}"
            ".badge.warning{background:#fdf0d5;color:#7a5200;}"
            ".badge.error{background:#fde4e4;color:#8b1d1d;}"
            ".badge.critical{background:#f3d6ee;color:#7a1464;}"
            ".badge.nvn{background:#e0ecfb;color:#174a7c;}"
            ".badge.status-unreviewed{background:#e8e8ef;color:#333;}"
            ".badge.status-not_fixed{background:#fde4e4;color:#8b1d1d;}"
            ".badge.status-fixed_untested{background:#fdf0d5;color:#7a5200;}"
            ".badge.status-fixed{background:#e3f5e8;color:#1c6633;}"
            ".badge.status-finished{background:#e0ecfb;color:#174a7c;}"
            ".badge.unread{background:#9f2d5a;color:#fff;}"
            ".arrow{font-size:.7rem;opacity:.75;}"
            ".log-line{display:block;min-height:1.2em;padding:0 .2rem;border-radius:3px;}"
            ".log-warning{background:#fff8e6;color:#6d4c00;}"
            ".log-error{background:#fdecec;color:#8b1d1d;font-weight:600;}"
            ".log-critical{background:#f8d7f0;color:#7a1464;font-weight:600;}"
            ".log-issues ul{margin:.4rem 0 0;padding-left:1.2rem;}"
            ".log-issues li{margin:.25rem 0;overflow-wrap:anywhere;"
            "font-family:ui-monospace,SFMono-Regular,Menlo,Consolas,monospace;"
            "font-size:.8rem;white-space:pre-wrap;}"
            ".log-counts{display:inline-flex;gap:.35rem;flex-wrap:wrap;margin-left:.4rem;"
            "vertical-align:middle;}"
            ".log-controls{display:flex;flex-wrap:wrap;gap:.6rem 1.2rem;align-items:center;"
            "margin:.45rem 0 .8rem;}"
            ".log-tabs,.log-sort{display:inline-flex;flex-wrap:wrap;gap:.35rem;align-items:center;}"
            ".pill{display:inline-block;padding:.25rem .6rem;border:1px solid #ccc;border-radius:999px;"
            "background:#fff;color:#333;font-size:.8rem;}"
            ".pill:hover{text-decoration:none;background:#f7f7f9;}"
            ".pill.active{background:#1b1b1f;color:#fff;border-color:#1b1b1f;}"
            ".pill-count{opacity:.75;margin-left:.15rem;}"
            ".card{background:#fff;border:1px solid #e0e1e8;border-radius:10px;padding:1rem 1.1rem;"
            "margin:.8rem 0;box-shadow:0 1px 2px rgba(0,0,0,.04);}"
            ".meta{display:flex;flex-wrap:wrap;gap:.4rem 1.2rem;font-size:.9rem;align-items:center;}"
            ".facts{display:grid;grid-template-columns:repeat(auto-fit,minmax(13rem,1fr));gap:.75rem 1.5rem;}"
            ".fact .label{display:block;font-size:.72rem;text-transform:uppercase;letter-spacing:.04em;"
            "color:#777;margin-bottom:.1rem;}"
            ".fact .value{font-weight:600;overflow-wrap:anywhere;}"
            ".notice{background:#fff8e6;border:1px solid #f0dca6;border-radius:8px;padding:.65rem .8rem;"
            "margin:.8rem 0;color:#5f4a13;font-size:.9rem;}"
            "pre{background:#f0f1f5;padding:.8rem;border-radius:6px;overflow:auto;"
            "white-space:pre-wrap;overflow-wrap:anywhere;font-size:.85rem;}"
            ".attachments{display:grid;grid-template-columns:repeat(auto-fit,minmax(18rem,1fr));gap:1rem;}"
            "figure{margin:0;background:#fff;border:1px solid #e0e0e6;border-radius:8px;padding:.6rem;}"
            "figure img{display:block;max-width:100%;max-height:28rem;margin:0 auto;border-radius:4px;"
            "background:#222;}"
            "figcaption{font-size:.85rem;margin-top:.4rem;color:#555;}"
            "</style></head><body><main><header><h1>"
            f"{html.escape(title)}</h1>{account}</header>"
            f'<div class="layout">{sidebar}<div class="page">{content}</div></div>'
            "</main></body></html>"
        )


    def handle_index(self, query):
        summaries = self.report_summaries(query)
        q = query.get("q", [""])[0]
        kind = query.get("kind", [""])[0]
        os_filter = query.get("os", [""])[0]
        status_filter = query.get("status", [""])[0]
        assignee_filter = query.get("assignee", [""])[0]
        members = self.github_org_members()
        include_me = (
            self.identity.get("login", "")
            if self.identity.get("via") == "github"
            else ""
        )
        sort = query.get("sort", ["received"])[0]
        if sort not in REPORT_SORT_FIELDS:
            sort = "received"
        direction = query.get("dir", [""])[0].strip().lower()
        if direction not in ("asc", "desc"):
            direction = "desc" if sort == "received" else "asc"
        active = "reports"
        if kind in REPORT_KINDS:
            active = "view-" + kind
        elif query.get("min_errors", [""])[0].strip() in ("1", "true", "yes"):
            active = "view-errors"
        elif query.get("min_criticals", [""])[0].strip() in ("1", "true", "yes"):
            active = "view-critical"
        elif query.get("min_nvn", [""])[0].strip() in ("1", "true", "yes"):
            active = "view-nvn"
        elif status_filter.strip():
            status_key = normalize_status(status_filter, strict=False)
            if status_key:
                active = "view-status-" + status_key
        base = {}
        for key, values in query.items():
            if key in ("sort", "dir"):
                continue
            value = values[0].strip() if values else ""
            if value:
                base[key] = value

        def sort_header(label, key):
            params = dict(base)
            params["sort"] = key
            if sort == key:
                params["dir"] = "asc" if direction == "desc" else "desc"
            else:
                params["dir"] = "desc" if key == "received" else "asc"
            url = self.admin_url("/") + "?" + urllib.parse.urlencode(params)
            indicator = ""
            if sort == key:
                arrow = "▼" if direction == "desc" else "▲"
                indicator = f' <span class="arrow">{arrow}</span>'
            return (
                f'<th><a href="{html.escape(url)}">{html.escape(label)}{indicator}</a></th>'
            )

        def select(name, label, current, options):
            rendered = "".join(
                f'<option value="{html.escape(value)}"'
                f'{" selected" if value == current else ""}>{html.escape(text)}</option>'
                for value, text in options
            )
            return (
                f'<label class="muted">{html.escape(label)} '
                f'<select name="{html.escape(name)}">{rendered}</select></label>'
            )

        def log_count(value, css):
            if value:
                return f'<span class="badge {css}">{value}</span>'
            return '<span class="muted">0</span>'

        rows = []
        for item in summaries:
            link = self.admin_url("/report/" + urllib.parse.quote(item["id"]))
            os_detail = " · ".join(
                part for part in (item["os_version"], item["arch"]) if part
            )
            gpu_detail = " · ".join(
                part for part in (item["gpu_driver"], item["gpu_api"]) if part
            )
            outcome = (
                html.escape(item["outcome"])
                if item["outcome"]
                else '<span class="muted">—</span>'
            )
            if item["game_title"]:
                game = (
                    f'<span title="{html.escape(item["program_id"])}">'
                    f'{html.escape(item["game_title"])}</span>'
                )
            elif item["program_id"]:
                game = f'<span class="mono">{html.escape(item["program_id"])}</span>'
            else:
                game = '<span class="muted">—</span>'
            status_html = (
                f'<span class="badge status-{html.escape(item["status"])}">'
                f'{html.escape(item["status_label"])}</span>'
            )
            assignee = (
                f'<span class="assignee-cell">{self.render_avatar(item["assignee"])}'
                f'<span>{html.escape(item["assignee"])}</span></span>'
                if item["assignee"]
                else '<span class="muted">—</span>'
            )
            messages = str(item["message_count"])
            if item["unread_messages"]:
                messages += (
                    f' <span class="badge unread" title="Unread messages from sender">'
                    f'{item["unread_messages"]} new</span>'
                )
            rows.append(
                f'<tr><td class="nowrap"><a class="mono" href="{html.escape(link)}">'
                f'{html.escape(item["id"])}</a></td>'
                f'<td class="nowrap"><time datetime="{html.escape(item["received_at"])}">'
                f'{html.escape(self.format_received(item["received_at"]))}</time></td>'
                f'<td><span class="badge {html.escape(item["kind"])}">'
                f'{html.escape(item["kind"])}</span></td>'
                f'<td>{status_html}</td>'
                f'<td>{assignee}</td>'
                f'<td>{html.escape(item["build_tag"])}</td>'
                f'<td>{html.escape(item["os"] or "—")}'
                + (f'<span class="sub">{html.escape(os_detail)}</span>' if os_detail else "")
                + "</td>"
                f'<td>{html.escape(item["gpu"] or "—")}'
                + (f'<span class="sub">{html.escape(gpu_detail)}</span>' if gpu_detail else "")
                + "</td>"
                f'<td>{game}</td>'
                f'<td>{item["attachment_count"]}</td>'
                f'<td>{log_count(item["log_warnings"], "warning")}</td>'
                f'<td>{log_count(item["log_errors"], "error")}</td>'
                f'<td>{log_count(item["log_criticals"], "critical")}</td>'
                f'<td>{log_count(item["log_nvn_lines"], "nvn")}</td>'
                f'<td>{outcome}</td>'
                f'<td>{messages}</td></tr>'
            )
        kind_options = [("", "Any kind")] + [(value, value) for value in REPORT_KINDS]
        status_options = [("", "Any status")] + [
            (value, REPORT_STATUS_LABELS[value]) for value in REPORT_STATUSES
        ]
        os_options = [("", "Any OS"), ("linux", "linux"), ("windows", "windows"),
                      ("macos", "macos"), ("android", "android")]
        hidden_sort = (
            f'<input type="hidden" name="sort" value="{html.escape(sort)}">'
            f'<input type="hidden" name="dir" value="{html.escape(direction)}">'
        )
        extra_hidden = "".join(
            f'<input type="hidden" name="{html.escape(key)}" '
            f'value="{html.escape(value)}">'
            for key, value in base.items()
            if key not in ("q", "kind", "os", "status", "assignee")
        )
        reset = (
            f'<a href="{html.escape(self.admin_url("/"))}">Clear filters</a>' if base else ""
        )
        status_current = normalize_status(status_filter, strict=False) or status_filter
        headers = (
            sort_header("ID", "id")
            + sort_header("Received", "received")
            + sort_header("Kind", "kind")
            + sort_header("Status", "status")
            + sort_header("Assignee", "assignee")
            + sort_header("Build", "build")
            + sort_header("OS", "os")
            + sort_header("GPU", "gpu")
            + sort_header("Game", "game")
            + sort_header("Images", "images")
            + sort_header("Warn", "warnings")
            + sort_header("Errors", "errors")
            + sort_header("Critical", "criticals")
            + sort_header("NVN log", "nvn")
            + sort_header("Outcome", "outcome")
            + sort_header("Messages", "messages")
        )
        total = self.app.store.count()
        content = (
            f'<p class="muted">Stored reports: {total} · Showing: {len(summaries)} · Retention: '
            f'{self.config.retention_days} days. These reports are private to maintainers.</p>'
            f'<div class="bar"><form method="get" action="{html.escape(self.admin_url("/"))}">'
            f'<input type="search" name="q" value="{html.escape(q)}" '
            'placeholder="Search ID, OS, GPU, game, status, assignee, description...">'
            + select("kind", "Kind", kind, kind_options)
            + select("status", "Status", status_current, status_options)
            + self.render_member_menu(
                assignee_filter, members, "Any assignee", include_me
            )
            + select("os", "OS", os_filter, os_options)
            + extra_hidden
            + hidden_sort
            + '<button type="submit">Apply</button></form>'
            + reset
            + "</div>"
            '<p class="muted">Images appear only on manual bug reports (Help → Report a Bug...); '
            "automatic crash and freeze reports never include screenshots.</p>"
            '<div class="table-wrap"><table><thead><tr>'
            + headers
            + "</tr></thead><tbody>"
            + "".join(rows)
            + "</tbody></table></div>"
        )
        self.send_html(200, self.page_shell("Eglantine crash reports", content, active))


    def handle_status_page(self):
        accepting, reason = self.app.accepting()
        total = self.app.store.count()
        facts = [
            ("Stored reports", str(total)),
            ("Retention", f"{self.config.retention_days} days"),
            ("Accepting reports", "yes" if accepting else f"no ({reason})"),
            ("Report webhook", "configured" if self.config.discord_webhook else "disabled"),
            ("GitHub login", "configured" if self.config.github_enabled else "disabled"),
            ("Game titles loaded", str(len(self.app.game_titles))),
            ("Symbol directory", str(self.config.symbol_dir)),
            ("Symbolizer", self.config.symbolizer or "auto"),
            ("Public URL", self.config.public_url),
            ("Admin path", self.config.admin_path or "/"),
        ]
        fact_html = "".join(
            f'<div class="fact"><span class="label">{html.escape(label)}</span>'
            f'<span class="value">{html.escape(value)}</span></div>'
            for label, value in facts
        )
        content = (
            "<h2>Status</h2>"
            f'<div class="card facts">{fact_html}</div>'
            f'<p><a href="{html.escape(self.config.public_url)}/v1/status">Public /v1/status JSON</a></p>'
        )
        self.send_html(200, self.page_shell("Status", content, "status"))


    def handle_agent_page(self):
        base = f"{self.config.public_url}{self.config.admin_path}/api"
        string_filters = ", ".join(f"<code>{html.escape(name)}</code>" for name in REPORT_STRING_FILTERS)
        min_filters = ", ".join(f"<code>{html.escape(name)}</code>" for name in REPORT_MIN_FILTERS)
        max_filters = ", ".join(f"<code>{html.escape(name)}</code>" for name in REPORT_MAX_FILTERS)
        bool_filters = ", ".join(f"<code>{html.escape(name)}</code>" for name in REPORT_BOOL_FILTERS)
        sort_fields = ", ".join(f"<code>{html.escape(name)}</code>" for name in REPORT_SORT_FIELDS)
        summary_fields = ", ".join(f"<code>{html.escape(name)}</code>" for name in REPORT_SUMMARY_FIELDS)
        kinds = ", ".join(f"<code>{html.escape(name)}</code>" for name in REPORT_KINDS)
        log_types = ", ".join(f"<code>{html.escape(name)}</code>" for name in LOG_TYPES)
        log_sorts = ", ".join(
            f"<code>{html.escape(name)}</code>" for name in ("time", "newest", "type")
        )
        statuses = ", ".join(
            f"<code>{html.escape(key)}</code> ({html.escape(REPORT_STATUS_LABELS[key])})"
            for key in REPORT_STATUSES
        )
        content = (
            "<h2>Agent API</h2>"
            f"<p>Base URL: <code>{html.escape(base)}</code>. Authenticate with "
            "<code>Authorization: Bearer &lt;github-token&gt;</code>. Agents use the same JSON "
            "API as maintainers; state-changing calls require PATCH, POST or DELETE.</p>"
            "<h3>Endpoints</h3>"
            '<div class="table-wrap"><table><thead><tr>'
            "<th>Method</th><th>Path</th><th>Purpose</th></tr></thead><tbody>"
            "<tr><td><code>GET</code></td><td><code>/api/me</code></td>"
            "<td>Authenticated login and organizations.</td></tr>"
            "<tr><td><code>GET</code></td><td><code>/api/capabilities</code></td>"
            "<td>Available filters, sort keys, summary fields, statuses, log modes and kinds.</td></tr>"
            "<tr><td><code>GET</code></td><td><code>/api/reports</code></td>"
            "<td>List summaries with filters, sorting, field selection and pagination.</td></tr>"
            "<tr><td><code>GET</code></td><td><code>/api/reports/&lt;id&gt;</code></td>"
            "<td>Full report; supports <code>include_log</code>, "
            "<code>include_attachments</code>, <code>log_type</code> and <code>log_sort</code>.</td></tr>"
            "<tr><td><code>PATCH</code></td><td><code>/api/reports/&lt;id&gt;</code></td>"
            "<td>Update <code>status</code>, <code>assignee</code> and/or <code>notes</code> with a JSON body.</td></tr>"
            "<tr><td><code>GET</code></td><td><code>/api/reports/&lt;id&gt;/messages</code></td>"
            "<td>Conversation with the sender; <code>mark_read=1</code> marks sender messages read.</td></tr>"
            "<tr><td><code>POST</code></td><td><code>/api/reports/&lt;id&gt;/messages</code></td>"
            "<td>Send a maintainer message to the report sender (JSON <code>body</code>).</td></tr>"
            "<tr><td><code>GET</code></td><td><code>/api/reports/&lt;id&gt;/log</code></td>"
            "<td>Log lines with severity, line numbers, counts, filtering, sorting and "
            "<code>limit</code>/<code>offset</code>.</td></tr>"
            "<tr><td><code>GET</code></td><td><code>/api/reports/&lt;id&gt;/attachments/&lt;n&gt;</code></td>"
            "<td>Raw PNG/JPEG attachment bytes.</td></tr>"
            "<tr><td><code>DELETE</code></td><td><code>/api/reports/&lt;id&gt;</code></td>"
            "<td>Delete a report, its messages and attachments.</td></tr>"
            "</tbody></table></div>"
            "<h3>List filters</h3>"
            f"<p><code>q</code> (free-text search); kinds: {kinds}.</p>"
            f"<p>String filters: {string_filters}. Date filters: <code>since</code>, "
            "<code>until</code> (ISO date or timestamp; <code>until</code> is exclusive, a "
            "date-only value covers that whole UTC day).</p>"
            f"<p>Minimum counts: {min_filters}. Maximum counts: {max_filters}.</p>"
            f"<p>Boolean filters (<code>1</code>/<code>0</code>): {bool_filters}.</p>"
            f"<p>Sort keys: {sort_fields}; <code>dir=asc|desc</code>; "
            "<code>limit</code> (1-500, default 100); <code>offset</code>.</p>"
            f"<p><code>fields</code>: comma-separated subset of {summary_fields}.</p>"
            "<h3>Status, assignee and notes</h3>"
            f"<p>Statuses: {statuses}. The default is <code>unreviewed</code>. "
            "<code>assignee</code> is a GitHub login, empty to unassign, or <code>me</code> to "
            "assign to the authenticated account.</p>"
            f"<p><code>notes</code> is internal maintainer/agent memory (up to "
            f"{MAX_NOTES_CHARS} characters). It is searchable with <code>q</code>, filterable "
            "with <code>has_notes=1</code>, and never shown to the sender.</p>"
            "<h3>Detail and log options</h3>"
            "<p><code>include_log=0</code> omits the log text; "
            "<code>include_attachments=0</code> replaces base64 image data with metadata "
            "including decoded <code>bytes</code>.</p>"
            f"<p>Log types: {log_types}. Log sorts: {log_sorts} "
            "(aliases <code>oldest</code> and <code>latest</code> are accepted).</p>"
            "<h3>Sender messages</h3>"
            "<p>The report sender can read and answer maintainer messages with the report ID "
            "and deletion key via <code>GET|POST " + html.escape(self.config.public_url) +
            "/v1/reports/&lt;id&gt;/messages</code>. Messages are private and never sent to Discord.</p>"
            "<h3>Example</h3>"
            "<pre>curl -H \"Authorization: Bearer $GITHUB_TOKEN\" \\\n"
            f"  '{html.escape(base)}/reports?kind=crash&amp;os=windows&amp;min_errors=1"
            "&amp;fields=id,received_at,status,assignee,os,gpu,log_errors,log_criticals&amp;sort=errors&amp;dir=desc'\n"
            f"curl -X PATCH -H \"Authorization: Bearer $GITHUB_TOKEN\" \\\n"
            f"  -H 'Content-Type: application/json' -d '{{\"status\":\"fixed_untested\",\"assignee\":\"me\"}}' \\\n"
            f"  '{html.escape(base)}/reports/ER-ABCD-EFGH'</pre>"
        )
        self.send_html(200, self.page_shell("Agent API", content, "agent"))


    def handle_delete_confirm(self, report_id):
        row = self.app.store.get(report_id)
        if row is None:
            self.send_text(404, "Report not found.\n")
            return
        report_link = self.admin_url("/report/" + urllib.parse.quote(report_id))
        attachments = row["body"].get("attachments")
        attachment_count = len(attachments) if isinstance(attachments, list) else 0
        received = self.format_received(row["received_at"])
        content = (
            f'<p><a href="{html.escape(report_link)}">← Cancel and return to report</a></p>'
            f"<h2>Delete report {html.escape(report_id)}?</h2>"
            '<div class="card">'
            "<p><strong>This permanently deletes the report, its log, description and attachments. "
            "It cannot be undone.</strong></p>"
            f'<p class="muted">Kind: {html.escape(row["kind"])} · '
            f'Build: {html.escape(row["build_tag"])} · Received: {html.escape(received)} · '
            f'Images: {attachment_count}</p>'
            f'<form method="post" action="{html.escape(self.admin_url("/delete/" + report_id))}">'
            '<button class="danger" type="submit">Yes, delete report permanently</button> '
            f'<a class="button" href="{html.escape(report_link)}">Cancel</a>'
            "</form></div>"
        )
        self.send_html(200, self.page_shell("Delete report " + report_id, content, "reports"))
