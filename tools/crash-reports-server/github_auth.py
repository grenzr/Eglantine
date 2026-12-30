# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

import hashlib
import json
import re
import threading
import time
import urllib.error
import urllib.parse
import urllib.request

from schema import GITHUB_LOGIN_RE


class GitHubAuthError(Exception):
    def __init__(self, status, message):
        super().__init__(message)
        self.status = status
        self.message = message


class GitHubAuth:
    def __init__(self, config):
        self.config = config
        self.lock = threading.Lock()
        self.cache = {}
        self.member_cache = {}
        self.avatar_urls = {}
        self.avatar_cache = {}
        self.session_tokens = {}

    def request(self, method, url, data=None, headers=None):
        all_headers = {
            "Accept": "application/vnd.github+json",
            "User-Agent": "EglantineCrashReports",
        }
        all_headers.update(headers or {})
        request = urllib.request.Request(url, data=data, headers=all_headers, method=method)
        try:
            with urllib.request.urlopen(request, timeout=8) as response:
                return response.status, response.read(2_000_000)
        except urllib.error.HTTPError as error:
            try:
                return error.code, error.read(2_000_000)
            except Exception:
                return error.code, b""
            finally:
                error.close()
        except Exception:
            return 0, b""

    def json_request(self, method, url, data=None, headers=None):
        status, raw = self.request(method, url, data=data, headers=headers)
        try:
            value = json.loads(raw.decode("utf-8"))
        except Exception:
            value = None
        return status, value

    def remember_session(self, session, token, ttl=12 * 3600):
        if not isinstance(session, str) or not session or not isinstance(token, str) or not token:
            return
        key = hashlib.sha256(session.encode("utf-8")).hexdigest()
        now = time.time()
        with self.lock:
            self.session_tokens = {
                name: value
                for name, value in self.session_tokens.items()
                if value[0] > now
            }
            self.session_tokens[key] = (now + ttl, token)

    def session_token(self, session):
        if not isinstance(session, str) or not session:
            return ""
        key = hashlib.sha256(session.encode("utf-8")).hexdigest()
        now = time.time()
        with self.lock:
            cached = self.session_tokens.get(key)
            if not cached:
                return ""
            if cached[0] <= now:
                self.session_tokens.pop(key, None)
                return ""
            return cached[1]

    def forget_session(self, session):
        if not isinstance(session, str) or not session:
            return
        key = hashlib.sha256(session.encode("utf-8")).hexdigest()
        with self.lock:
            self.session_tokens.pop(key, None)

    def org_members(self, orgs, token=""):
        names = [org for org in orgs if isinstance(org, str) and org]
        if not names:
            return []
        token = token if isinstance(token, str) else ""
        cache_key = ",".join(org.casefold() for org in names) + (
            "|authenticated" if token else "|public"
        )
        now = time.time()
        with self.lock:
            cached = self.member_cache.get(cache_key)
            if cached and cached[0] > now:
                return [dict(item) for item in cached[1]]
        use_token = bool(token)
        found = {}
        for org in names:
            for page in range(1, 11):
                query = urllib.parse.urlencode({"per_page": 100, "page": page})
                url = (
                    self.config.github_api
                    + "/orgs/"
                    + urllib.parse.quote(org, safe="")
                    + "/members?"
                    + query
                )
                headers = {"Authorization": f"Bearer {token}"} if use_token else {}
                status, listed = self.json_request("GET", url, headers=headers)
                if status == 401 and use_token:
                    use_token = False
                    status, listed = self.json_request("GET", url)
                if status != 200 or not isinstance(listed, list):
                    break
                for item in listed:
                    if not isinstance(item, dict):
                        continue
                    login = item.get("login")
                    if not isinstance(login, str) or not GITHUB_LOGIN_RE.fullmatch(login):
                        continue
                    avatar = item.get("avatar_url")
                    if (
                        not isinstance(avatar, str)
                        or len(avatar) > 500
                        or not avatar.startswith(("https://", "http://"))
                    ):
                        avatar = ""
                    entry = found.setdefault(
                        login.casefold(), {"login": login, "avatar_url": avatar}
                    )
                    if avatar and not entry["avatar_url"]:
                        entry["avatar_url"] = avatar
                if len(listed) < 100:
                    break
        members = sorted(found.values(), key=lambda item: item["login"].casefold())
        with self.lock:
            self.member_cache[cache_key] = (now + 300, tuple(members))
            for member in members:
                if member["avatar_url"]:
                    self.avatar_urls[member["login"].casefold()] = member["avatar_url"]
        return [dict(item) for item in members]

    def fetch_avatar(self, url):
        request = urllib.request.Request(
            url,
            headers={
                "Accept": "image/png,image/jpeg,image/webp,image/gif",
                "User-Agent": "EglantineCrashReports",
            },
        )
        try:
            with urllib.request.urlopen(request, timeout=5) as response:
                content_type = response.headers.get("Content-Type", "")
                mime = content_type.split(";", 1)[0].strip().lower()
                if response.status != 200 or mime not in (
                    "image/png",
                    "image/jpeg",
                    "image/webp",
                    "image/gif",
                ):
                    return None, ""
                raw = response.read(524_289)
                if len(raw) > 524_288:
                    return None, ""
                return raw, mime
        except Exception:
            return None, ""

    def avatar(self, login):
        if not isinstance(login, str) or not GITHUB_LOGIN_RE.fullmatch(login):
            return None, ""
        normalized = login.casefold()
        now = time.time()
        with self.lock:
            cached = self.avatar_cache.get(normalized)
            if cached and cached[0] > now:
                return cached[1], cached[2]
            url = self.avatar_urls.get(normalized, "")
        if not url:
            url = "https://github.com/" + urllib.parse.quote(login, safe="") + ".png?size=64"
        raw, mime = self.fetch_avatar(url)
        with self.lock:
            self.avatar_cache[normalized] = (now + (3600 if raw is not None else 60), raw, mime)
        return raw, mime

    def exchange_code(self, code, redirect_uri):
        body = urllib.parse.urlencode(
            {
                "client_id": self.config.github_client_id,
                "client_secret": self.config.github_client_secret,
                "code": code,
                "redirect_uri": redirect_uri,
            }
        ).encode("utf-8")
        status, value = self.json_request(
            "POST",
            self.config.github_oauth,
            data=body,
            headers={
                "Accept": "application/json",
                "Content-Type": "application/x-www-form-urlencoded",
            },
        )
        if status != 200 or not isinstance(value, dict):
            raise GitHubAuthError(502, "GitHub login could not be completed.")
        if value.get("error"):
            raise GitHubAuthError(401, "GitHub refused the login request.")
        token = value.get("access_token")
        if not isinstance(token, str) or not token or len(token) > 512:
            raise GitHubAuthError(401, "GitHub returned no access token.")
        return token

    def verify_token(self, token):
        if not isinstance(token, str) or not token or len(token) > 512:
            raise GitHubAuthError(401, "GitHub token is missing or invalid.")
        if not re.fullmatch(r"(gh[pousr]_[A-Za-z0-9_]+|github_pat_[A-Za-z0-9_]+)", token):
            raise GitHubAuthError(401, "GitHub token is missing or invalid.")
        key = hashlib.sha256(token.encode("utf-8")).hexdigest()
        now = time.time()
        with self.lock:
            cached = self.cache.get(key)
            if cached and cached[0] > now:
                if isinstance(cached[1], GitHubAuthError):
                    raise cached[1]
                return dict(cached[1])
        headers = {"Authorization": f"Bearer {token}"}
        try:
            status, user = self.json_request(
                "GET", self.config.github_api + "/user", headers=headers
            )
            if status in (401, 403):
                raise GitHubAuthError(401, "GitHub token is invalid.")
            if status != 200 or not isinstance(user, dict):
                raise GitHubAuthError(502, "GitHub could not verify the account.")
            login = user.get("login")
            if not isinstance(login, str) or not login or len(login) > 100:
                raise GitHubAuthError(502, "GitHub returned an invalid account.")
            matched = []
            for org in self.config.github_orgs:
                status, membership = self.json_request(
                    "GET",
                    self.config.github_api
                    + "/user/memberships/orgs/"
                    + urllib.parse.quote(org, safe=""),
                    headers=headers,
                )
                if status == 200 and isinstance(membership, dict) and membership.get("state") == "active":
                    matched.append(org)
            if not matched:
                status, listed = self.json_request(
                    "GET",
                    self.config.github_api + "/user/orgs?per_page=100",
                    headers=headers,
                )
                if status == 200 and isinstance(listed, list):
                    names = {
                        item.get("login", "").casefold()
                        for item in listed
                        if isinstance(item, dict) and isinstance(item.get("login"), str)
                    }
                    for org in self.config.github_orgs:
                        if org.casefold() in names and org not in matched:
                            matched.append(org)
            if not matched:
                raise GitHubAuthError(
                    403,
                    f"GitHub account {login} is not a member of an allowed organization.",
                )
            identity = {"via": "github", "login": login, "orgs": matched}
            with self.lock:
                self.cache[key] = (now + 120, identity)
            return dict(identity)
        except GitHubAuthError as error:
            with self.lock:
                self.cache[key] = (now + 60, error)
            raise
