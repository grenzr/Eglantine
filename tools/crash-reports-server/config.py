# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

import os
import secrets
from pathlib import Path


class ConfigError(ValueError):
    pass


def normalize_admin_path(value):
    value = (value or "").strip()
    if not value or value == "/":
        return ""
    if not value.startswith("/"):
        value = "/" + value
    return value.rstrip("/")


def load_dotenv(path):
    if not path.exists():
        return {}
    values = {}
    for raw in path.read_text(encoding="utf-8").splitlines():
        line = raw.strip()
        if not line or line.startswith("#") or "=" not in line:
            continue
        name, value = line.split("=", 1)
        values[name.strip()] = value.strip()
    return values


def env_value(name, default=None, environ=None):
    environ = os.environ if environ is None else environ
    if name in environ:
        return environ[name]
    return default


def env_int(environ, name, default, minimum=0, maximum=1_000_000_000):
    raw = env_value(name, None, environ)
    if raw is None or raw == "":
        return default
    try:
        value = int(raw)
    except ValueError as error:
        raise ConfigError(f"{name} must be an integer") from error
    if value < minimum or value > maximum:
        raise ConfigError(f"{name} must be between {minimum} and {maximum}")
    return value


class Config:
    def __init__(self, environ=None):
        environ = os.environ if environ is None else environ
        dotenv = load_dotenv(Path(env_value("CRASH_REPORTS_ENV_FILE", ".env.server", environ)))
        merged = dict(dotenv)
        merged.update({k: v for k, v in environ.items() if k.startswith("CRASH_REPORTS_")})
        self.data_dir = Path(env_value("CRASH_REPORTS_DATA_DIR", "./data", merged))
        self.max_bytes = env_int(merged, "CRASH_REPORTS_MAX_BYTES", 16_777_216, 1024, 67_108_864)
        self.max_log_bytes = min(
            self.max_bytes,
            env_int(merged, "CRASH_REPORTS_MAX_LOG_BYTES", 524_288, 0, 4_194_304),
        )
        self.max_attachment_bytes = min(
            self.max_bytes,
            env_int(merged, "CRASH_REPORTS_MAX_ATTACHMENT_BYTES", 2_097_152, 1024, 16_777_216),
        )
        self.retention_days = env_int(merged, "CRASH_REPORTS_RETENTION_DAYS", 90, 1, 3650)
        self.daily_limit = env_int(merged, "CRASH_REPORTS_AUTOMATIC_PER_DAY", 2000, 0, 10_000_000)
        self.hourly_per_ip = env_int(merged, "CRASH_REPORTS_HOURLY_PER_IP", 30, 0, 10_000)
        self.message_hourly_per_ip = env_int(
            merged, "CRASH_REPORTS_MESSAGE_HOURLY_PER_IP", 60, 0, 100_000
        )
        self.min_free_bytes = env_int(merged, "CRASH_REPORTS_MIN_FREE_MIB", 1024, 0, 1_000_000) * 1024 * 1024
        self.paused = env_value("CRASH_REPORTS_PAUSED", "0", merged) in {"1", "true", "yes"}
        self.message = env_value("CRASH_REPORTS_MESSAGE", "", merged)
        self.trust_proxy = env_value("CRASH_REPORTS_TRUST_PROXY", "0", merged) in {"1", "true", "yes"}
        self.public_url = env_value("CRASH_REPORTS_PUBLIC_URL", "https://reports.eglantine-emu.org", merged).rstrip("/")
        self.discord_webhook = env_value("CRASH_REPORTS_DISCORD_WEBHOOK", "", merged).strip()
        self.contact_url = env_value(
            "CRASH_REPORTS_CONTACT",
            "https://github.com/Eglantine-Community/Eglantine/issues",
            merged,
        )
        self.admin_token = env_value("CRASH_REPORTS_ADMIN_TOKEN", "", merged)
        self.upload_host = env_value("CRASH_REPORTS_HOST", "127.0.0.1", merged)
        self.upload_port = env_int(merged, "CRASH_REPORTS_PORT", 8770, 0, 65535)
        self.admin_host = env_value("CRASH_REPORTS_ADMIN_HOST", "127.0.0.1", merged)
        self.admin_port = env_int(merged, "CRASH_REPORTS_ADMIN_PORT", 8780, 0, 65535)
        self.admin_path = normalize_admin_path(env_value("CRASH_REPORTS_ADMIN_PATH", "", merged))
        self.github_client_id = env_value("CRASH_REPORTS_GITHUB_CLIENT_ID", "", merged)
        self.github_client_secret = env_value("CRASH_REPORTS_GITHUB_CLIENT_SECRET", "", merged)
        self.github_orgs = [
            org.strip()
            for org in env_value(
                "CRASH_REPORTS_GITHUB_ORGS", "Eglantine-Community", merged
            ).split(",")
            if org.strip()
        ]
        self.github_api = env_value(
            "CRASH_REPORTS_GITHUB_API", "https://api.github.com", merged
        ).rstrip("/")
        self.github_oauth = env_value(
            "CRASH_REPORTS_GITHUB_OAUTH",
            "https://github.com/login/oauth/access_token",
            merged,
        )
        self.github_authorize = env_value(
            "CRASH_REPORTS_GITHUB_AUTHORIZE",
            "https://github.com/login/oauth/authorize",
            merged,
        )
        self.session_secret = (
            env_value("CRASH_REPORTS_SESSION_SECRET", "", merged)
            or self.admin_token
            or secrets.token_urlsafe(32)
        )
        self.github_enabled = bool(
            self.github_client_id and self.github_client_secret and self.github_orgs
        )
        self.local_login = env_value("CRASH_REPORTS_LOCAL_LOGIN", "0", merged) in {"1", "true", "yes"}
        self.privacy_file = Path(env_value(
            "CRASH_REPORTS_PRIVACY_FILE",
            str(Path(__file__).resolve().parent / "privacy.html"),
            merged,
        ))
        self.game_titles_file = Path(env_value(
            "CRASH_REPORTS_GAME_TITLES",
            str(Path(__file__).resolve().parent / "game_titles.json"),
            merged,
        ))
        self.symbol_dir = Path(env_value(
            "CRASH_REPORTS_SYMBOL_DIR",
            str(self.data_dir / "symbols"),
            merged,
        ))
        self.symbolizer = env_value(
            "CRASH_REPORTS_SYMBOLIZER", "llvm-symbolizer", merged
        ).strip()
