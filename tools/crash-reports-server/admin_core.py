# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

import base64
import hashlib
import hmac
import html
import http.cookies
import json
import secrets
import time
import urllib.parse

from app import security_headers
from github_auth import GitHubAuthError
from schema import GITHUB_LOGIN_RE, MAX_JSON_REQUEST_BYTES, ValidationError


class AdminCoreMixin:
    def log_message(self, format, *args):
        return


    def log_error(self, format, *args):
        return


    @property
    def app(self):
        return self.server.app


    @property
    def config(self):
        return self.app.config


    @property
    def identity(self):
        return getattr(self, "_identity", None) or {"via": "none", "login": "", "orgs": []}


    def admin_url(self, path):
        return self.config.admin_path + path


    def callback_url(self):
        return self.config.public_url + self.config.admin_path + "/auth/github/callback"


    def is_proxied(self):
        return bool(
            self.headers.get("X-Real-IP")
            or self.headers.get("X-Forwarded-For")
            or self.headers.get("X-Eglantine-Admin-Proxy")
        )


    def send_bytes(self, status, body, content_type, extra_headers=None, csp=None, head_only=False):
        self.send_response(status)
        security_headers(self, content_type)
        if csp is not None:
            self.send_header("Content-Security-Policy", csp)
        for name, value in extra_headers or ():
            self.send_header(name, value)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        if not head_only:
            self.wfile.write(body)


    def send_text(self, status, text, content_type="text/plain; charset=utf-8"):
        self.send_bytes(
            status,
            text.encode("utf-8"),
            content_type,
            csp="default-src 'none'; style-src 'unsafe-inline'; base-uri 'none'; form-action 'self'; frame-ancestors 'none'",
        )


    def send_html(self, status, text):
        self.send_bytes(
            status,
            text.encode("utf-8"),
            "text/html; charset=utf-8",
            csp="default-src 'none'; style-src 'unsafe-inline'; img-src 'self' data:; base-uri 'none'; form-action 'self'; frame-ancestors 'none'",
        )


    def send_json(self, status, value, extra_headers=None):
        body = json.dumps(value, ensure_ascii=False).encode("utf-8")
        self.send_bytes(status, body, "application/json; charset=utf-8", extra_headers=extra_headers)


    def send_error_json(self, status, code, message):
        self.send_json(status, {"error": {"code": code, "message": message}})


    def send_redirect(self, location, extra_cookies=None, status=302):
        self.send_response(status)
        security_headers(self, "text/plain; charset=utf-8")
        self.send_header("Location", location)
        for cookie in extra_cookies or ():
            self.send_header("Set-Cookie", cookie)
        self.send_header("Content-Length", "0")
        self.end_headers()


    def cookie_value(self, name):
        raw = self.headers.get("Cookie", "")
        if not raw:
            return ""
        jar = http.cookies.SimpleCookie()
        try:
            jar.load(raw)
        except Exception:
            return ""
        morsel = jar.get(name)
        return morsel.value if morsel is not None else ""


    def cookie_header(self, name, value, max_age):
        path = self.config.admin_path or "/"
        secure = "; Secure" if self.config.public_url.startswith("https://") else ""
        return f"{name}={value}; Path={path}; Max-Age={max_age}; HttpOnly; SameSite=Lax{secure}"


    def session_token(self, identity):
        payload = {
            "login": identity["login"],
            "orgs": identity["orgs"],
            "via": "github",
            "exp": int(time.time()) + 12 * 3600,
        }
        raw = json.dumps(payload, separators=(",", ":"), sort_keys=True).encode("utf-8")
        data = base64.urlsafe_b64encode(raw).decode("ascii").rstrip("=")
        signature = hmac.new(
            self.config.session_secret.encode("utf-8"), data.encode("ascii"), hashlib.sha256
        ).hexdigest()
        return data + "." + signature


    def session_identity(self):
        token = self.cookie_value(self.session_cookie)
        if not token or "." not in token:
            return None
        data, signature = token.rsplit(".", 1)
        expected = hmac.new(
            self.config.session_secret.encode("utf-8"), data.encode("ascii"), hashlib.sha256
        ).hexdigest()
        if not hmac.compare_digest(signature, expected):
            return None
        try:
            padded = data + "=" * (-len(data) % 4)
            payload = json.loads(base64.urlsafe_b64decode(padded).decode("utf-8"))
        except Exception:
            return None
        if not isinstance(payload, dict) or payload.get("via") != "github":
            return None
        if not isinstance(payload.get("login"), str) or not isinstance(payload.get("orgs"), list):
            return None
        expires = payload.get("exp")
        if not isinstance(expires, int) or expires < time.time():
            return None
        return {
            "via": "github",
            "login": payload["login"],
            "orgs": [org for org in payload["orgs"] if isinstance(org, str)],
        }


    def admin_header_token(self):
        if self.is_proxied() or not self.config.admin_token:
            return False
        header = self.headers.get("Authorization", "")
        if header.startswith("Bearer "):
            return hmac.compare_digest(header[7:], self.config.admin_token)
        if header.startswith("Basic "):
            try:
                decoded = base64.b64decode(header[6:]).decode("utf-8")
            except Exception:
                return False
            if ":" in decoded:
                user, password = decoded.split(":", 1)
                return user == "admin" and hmac.compare_digest(password, self.config.admin_token)
        return False


    def auth_identity(self):
        session = self.session_identity()
        if session:
            self._auth_source = "session"
            return session, None
        if self.admin_header_token():
            self._auth_source = "admin_token"
            return {"via": "admin", "login": "admin", "orgs": []}, None
        if (
            not self.is_proxied()
            and self.config.local_login
            and self.client_address[0] in ("127.0.0.1", "::1")
        ):
            self._auth_source = "local"
            return {"via": "local", "login": "local", "orgs": []}, None
        header = self.headers.get("Authorization", "")
        if header.startswith("Bearer ") and self.config.github_enabled:
            token = header[7:].strip()
            if self.config.admin_token and hmac.compare_digest(token, self.config.admin_token):
                return None, (
                    403,
                    "forbidden",
                    "Admin token access is limited to localhost.",
                )
            try:
                self._auth_source = "github_token"
                return self.app.github.verify_token(token), None
            except GitHubAuthError as error:
                code = "invalid_github_token" if error.status == 401 else "github_forbidden"
                return None, (error.status, code, error.message)
        return None, None


    def origin_tuple(self, value):
        try:
            parsed = urllib.parse.urlsplit(value)
            scheme = parsed.scheme.lower()
            host = (parsed.hostname or "").lower()
            port = parsed.port
        except ValueError:
            return None
        if scheme not in ("http", "https") or not host:
            return None
        if port is None:
            port = 443 if scheme == "https" else 80
        return scheme, host, port

    def request_origins(self):
        origins = [self.config.public_url.rstrip("/")]
        host = self.headers.get("Host", "").strip()
        proto = self.headers.get("X-Forwarded-Proto", "").split(",")[0].strip().lower()
        if proto not in ("http", "https"):
            proto = "https" if self.config.public_url.startswith("https://") else "http"
        if host:
            origins.append(f"{proto}://{host}")
        return origins

    def origin_allowed(self, value):
        candidate = self.origin_tuple(value)
        if candidate is None:
            return False
        return any(
            self.origin_tuple(origin) == candidate for origin in self.request_origins()
        )

    def require_mutation_origin(self, json_api=False, browser_form=False):
        require_origin = self._auth_source == "session" or (
            browser_form and self.identity.get("via") == "github"
        )
        if not require_origin:
            return True
        origin = self.headers.get("Origin", "").strip()
        if origin:
            if self.origin_allowed(origin):
                return True
        else:
            site = self.headers.get("Sec-Fetch-Site", "").strip().lower()
            if site == "same-origin":
                return True
            referer = self.headers.get("Referer", "").strip()
            if referer and self.origin_allowed(referer):
                return True
        if json_api:
            self.send_error_json(
                403, "cross_origin", "Cross-origin request is not allowed."
            )
        else:
            self.send_text(403, "Cross-origin form submission is not allowed.\n")
        return False

    def github_org_members(self):
        if not self.config.github_enabled or self.identity.get("via") != "github":
            return []
        token = self.app.github.session_token(self.cookie_value(self.session_cookie))
        return self.app.github.org_members(self.config.github_orgs, token)

    def render_avatar(self, login):
        if not isinstance(login, str) or not GITHUB_LOGIN_RE.fullmatch(login):
            return '<span class="avatar avatar-empty" aria-hidden="true"></span>'
        url = self.admin_url("/avatar/" + urllib.parse.quote(login))
        return (
            f'<span class="avatar"><img src="{html.escape(url)}" alt="" '
            f'width="20" height="20" loading="lazy"></span>'
        )

    def render_member_menu(self, current, members, empty_label, include_me=""):
        current = current.strip() if isinstance(current, str) else ""
        logins = []
        seen = set()
        for member in members or []:
            login = member.get("login", "") if isinstance(member, dict) else ""
            if not isinstance(login, str) or not GITHUB_LOGIN_RE.fullmatch(login):
                continue
            key = login.casefold()
            if key in seen:
                continue
            seen.add(key)
            logins.append(login)
        me = include_me if isinstance(include_me, str) else ""
        if GITHUB_LOGIN_RE.fullmatch(me) and me.casefold() not in seen:
            logins.append(me)
            seen.add(me.casefold())
        if current and GITHUB_LOGIN_RE.fullmatch(current) and current.casefold() not in seen:
            logins.append(current)
            seen.add(current.casefold())
        logins.sort(key=str.casefold)
        options = [
            '<button type="submit" class="member-option'
            + ("" if current else " selected")
            + '" name="assignee" value="">'
            '<span class="avatar avatar-empty" aria-hidden="true"></span>'
            f'<span>{html.escape(empty_label)}</span></button>'
        ]
        for login in logins:
            selected = " selected" if current.casefold() == login.casefold() else ""
            suffix = (
                ' <span class="muted">(you)</span>'
                if GITHUB_LOGIN_RE.fullmatch(me) and me.casefold() == login.casefold()
                else ""
            )
            options.append(
                f'<button type="submit" class="member-option{selected}" '
                f'name="assignee" value="{html.escape(login)}">'
                f'{self.render_avatar(login)}<span>{html.escape(login)}{suffix}</span></button>'
            )
        if not logins:
            options.append(
                '<p class="member-empty muted">No organization members available.</p>'
            )
        summary_login = current if GITHUB_LOGIN_RE.fullmatch(current) else ""
        summary_avatar = (
            self.render_avatar(summary_login)
            if summary_login
            else '<span class="avatar avatar-empty" aria-hidden="true"></span>'
        )
        summary_label = html.escape(current) if current else html.escape(empty_label)
        return (
            '<details class="member-menu">'
            '<summary aria-label="Choose assignee">'
            f'<span class="muted">Assignee</span>{summary_avatar}'
            f'<strong>{summary_label}</strong><span class="caret">▾</span>'
            "</summary>"
            f'<div class="member-list">{"".join(options)}</div>'
            "</details>"
        )

    def avatar_svg(self, login):
        initial = login[0].upper() if login else "?"
        colors = ("#9f2d5a", "#174a7c", "#1c6633", "#7a5200", "#7a1464", "#555")
        color = colors[sum(login.encode("utf-8")) % len(colors)]
        return (
            '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 32 32" '
            'width="32" height="32">'
            f'<rect width="32" height="32" rx="16" fill="{color}"/>'
            '<text x="16" y="21" text-anchor="middle" '
            'font-family="system-ui,sans-serif" font-size="14" font-weight="600" '
            f'fill="#fff">{html.escape(initial)}</text></svg>'
        ).encode("utf-8")

    def handle_avatar(self, login):
        if not GITHUB_LOGIN_RE.fullmatch(login):
            self.send_bytes(404, b"", "image/svg+xml")
            return
        raw, mime = self.app.github.avatar(login)
        if raw is None:
            raw = self.avatar_svg(login)
            mime = "image/svg+xml; charset=utf-8"
        self.send_bytes(200, raw, mime)


    def read_raw_body(self, maximum):
        raw_length = self.headers.get("Content-Length")
        if raw_length is None:
            raise ValidationError("Content-Length is required")
        try:
            length = int(raw_length)
        except ValueError as error:
            raise ValidationError("Content-Length is invalid") from error
        if length < 0 or length > maximum:
            raise ValidationError("request too large")
        return self.rfile.read(length)


    def read_json_body(self, maximum=MAX_JSON_REQUEST_BYTES):
        raw = self.read_raw_body(maximum)
        try:
            value = json.loads(raw.decode("utf-8"))
        except (UnicodeDecodeError, json.JSONDecodeError) as error:
            raise ValidationError("invalid JSON") from error
        if not isinstance(value, dict):
            raise ValidationError("body must be an object")
        return value


    def read_form_body(self, maximum=MAX_JSON_REQUEST_BYTES):
        raw = self.read_raw_body(maximum)
        try:
            text = raw.decode("utf-8")
        except UnicodeDecodeError as error:
            raise ValidationError("invalid form") from error
        parsed = urllib.parse.parse_qs(text, keep_blank_values=True)
        return {key: values[0] if values else "" for key, values in parsed.items()}


    def require_auth(self, json_api=False):
        self._identity = None
        self._auth_source = ""
        if not (self.config.admin_token or self.config.local_login or self.config.github_enabled):
            if json_api:
                self.send_error_json(503, "admin_disabled", "The admin interface is disabled.")
            else:
                self.send_text(503, "admin_disabled\n")
            return False
        identity, failure = self.auth_identity()
        if identity is not None:
            self._identity = identity
            return True
        if failure is not None:
            status, code, message = failure
            if json_api:
                self.send_json(
                    status,
                    {"error": {"code": code, "message": message}},
                    extra_headers=(("WWW-Authenticate", "Bearer"),),
                )
            else:
                self.send_text(status, message + "\n")
            return False
        if self.config.github_enabled:
            if json_api:
                self.send_json(
                    401,
                    {
                        "error": {
                            "code": "auth_required",
                            "message": "A GitHub token for an allowed organization member is required.",
                        }
                    },
                    extra_headers=(("WWW-Authenticate", "Bearer"),),
                )
            elif self.command == "GET":
                self.send_redirect(self.admin_url("/auth/github/login"))
            else:
                self.send_text(401, "GitHub authentication required.\n")
            return False
        if self.is_proxied():
            if not self.config.github_enabled:
                if json_api:
                    self.send_error_json(
                        503, "github_login_disabled", "GitHub login is not configured."
                    )
                else:
                    self.send_text(503, "GitHub login is not configured.\n")
                return False
            if json_api:
                self.send_error_json(403, "forbidden", "Admin token access is limited to localhost.")
            else:
                self.send_text(403, "Admin token access is limited to localhost.\n")
            return False
        if json_api:
            self.send_json(
                401,
                {"error": {"code": "auth_required", "message": "Authentication is required."}},
                extra_headers=(("WWW-Authenticate", 'Basic realm="Eglantine crash reports"'),),
            )
        else:
            self.send_response(401)
            security_headers(self, "text/plain; charset=utf-8")
            self.send_header("WWW-Authenticate", 'Basic realm="Eglantine crash reports"')
            self.send_header("Content-Length", "0")
            self.end_headers()
        return False


    def handle_github_login(self):
        if not self.config.github_enabled:
            self.send_text(503, "GitHub login is not configured.\n")
            return
        state = secrets.token_urlsafe(24)
        query = urllib.parse.urlencode(
            {
                "client_id": self.config.github_client_id,
                "redirect_uri": self.callback_url(),
                "scope": "read:org",
                "state": state,
                "allow_signup": "false",
            }
        )
        self.send_redirect(
            self.config.github_authorize + "?" + query,
            extra_cookies=(self.cookie_header(self.state_cookie, state, 600),),
        )


    def handle_github_callback(self, query):
        if not self.config.github_enabled:
            self.send_text(503, "GitHub login is not configured.\n")
            return
        clear_state = self.cookie_header(self.state_cookie, "", 0)
        state = query.get("state", [""])[0]
        expected = self.cookie_value(self.state_cookie)
        if not state or not expected or not hmac.compare_digest(state, expected):
            self.send_bytes(
                400,
                b"Invalid GitHub login state.\n",
                "text/plain; charset=utf-8",
                extra_headers=(("Set-Cookie", clear_state),),
            )
            return
        if query.get("error"):
            self.send_bytes(
                403,
                b"GitHub login was cancelled.\n",
                "text/plain; charset=utf-8",
                extra_headers=(("Set-Cookie", clear_state),),
            )
            return
        code = query.get("code", [""])[0]
        if not code or len(code) > 256:
            self.send_bytes(
                400,
                b"GitHub login code is missing.\n",
                "text/plain; charset=utf-8",
                extra_headers=(("Set-Cookie", clear_state),),
            )
            return
        try:
            token = self.app.github.exchange_code(code, self.callback_url())
            identity = self.app.github.verify_token(token)
        except GitHubAuthError as error:
            self.send_bytes(
                error.status,
                (error.message + "\n").encode("utf-8"),
                "text/plain; charset=utf-8",
                extra_headers=(("Set-Cookie", clear_state),),
            )
            return
        session = self.session_token(identity)
        self.app.github.remember_session(session, token)
        self.send_redirect(
            self.admin_url("/"),
            extra_cookies=(
                clear_state,
                self.cookie_header(self.session_cookie, session, 12 * 3600),
            ),
        )


    def handle_github_logout(self):
        self.app.github.forget_session(self.cookie_value(self.session_cookie))
        clear_session = self.cookie_header(self.session_cookie, "", 0)
        self.send_redirect(self.admin_url("/"), extra_cookies=(clear_session,))
