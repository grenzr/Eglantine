# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

# Eglantine crash report server

The opt-in crash reporter in Eglantine sends anonymous reports to
`https://reports.eglantine-emu.org`. This directory contains the small Python
standard-library server, its SQLite store, the privacy notice, and tests.

## Files

- `server.py` — upload API on `127.0.0.1:8770`, authenticated admin frontend and agent API on
  `127.0.0.1:8780`, SQLite retention cleanup and strict schema validation for automatic and
  manual reports.
- `privacy.html` — public GDPR privacy notice served at `/privacy`.
- `test_server.py` — unit tests covering validation, upload, access, deletion, rate limiting,
  retention cleanup, GitHub organization auth, agent API, admin auth, and client/server setting
  allowlist parity.
- `eglantine-reports.service` — systemd unit for `/opt/eglantine-reports`.
- `nginx-reports.conf` — nginx server block for `reports.eglantine-emu.org`.

## Local run

```sh
CRASH_REPORTS_DATA_DIR=/tmp/eglantine-reports \
CRASH_REPORTS_LOCAL_LOGIN=1 \
CRASH_REPORTS_MIN_FREE_MIB=0 \
python3 -I server.py
```

The admin interface requires either GitHub OAuth organization login, the direct-loopback admin
token, or `CRASH_REPORTS_LOCAL_LOGIN=1` on loopback for development. Reports are never public.
Agents authenticate to `/admin/api/` with a GitHub bearer token belonging to an active member of
an allowed organization. Never publish port 8780 directly; expose it only through the
authenticated `/admin/` nginx location.

## Tests

```sh
python3 -I -m unittest discover -s tools/crash-reports-server -p 'test_*.py' -v
```

## Configuration

All settings are `CRASH_REPORTS_*` environment variables (or `.env.server` in the working
directory):

| Name | Default | Meaning |
| --- | --- | --- |
| `CRASH_REPORTS_DATA_DIR` | `./data` | SQLite database directory, owner-only. |
| `CRASH_REPORTS_HOST` / `CRASH_REPORTS_PORT` | `127.0.0.1` / `8770` | Public upload bind address. Keep loopback behind nginx. |
| `CRASH_REPORTS_ADMIN_HOST` / `CRASH_REPORTS_ADMIN_PORT` | `127.0.0.1` / `8780` | Admin bind address. Keep loopback. |
| `CRASH_REPORTS_ADMIN_TOKEN` | empty | Direct-loopback admin token using Basic `admin:<token>` or Bearer. Rejected through nginx. |
| `CRASH_REPORTS_ADMIN_PATH` | empty | Public URL prefix for admin links and cookies, e.g. `/admin`. |
| `CRASH_REPORTS_GITHUB_CLIENT_ID` / `CRASH_REPORTS_GITHUB_CLIENT_SECRET` | empty | GitHub OAuth App credentials; both enable browser and organization login. |
| `CRASH_REPORTS_GITHUB_ORGS` | `Eglantine-Community` | Comma-separated GitHub organizations allowed to browse reports and use the agent API. |
| `CRASH_REPORTS_GITHUB_API` / `CRASH_REPORTS_GITHUB_OAUTH` / `CRASH_REPORTS_GITHUB_AUTHORIZE` | GitHub URLs | Overridable GitHub endpoints for tests. |
| `CRASH_REPORTS_SESSION_SECRET` | admin token or random | HMAC key for authenticated browser session cookies. |
| `CRASH_REPORTS_RETENTION_DAYS` | `90` | Automatic report deletion age. |
| `CRASH_REPORTS_MAX_BYTES` | `16777216` | Largest accepted JSON report. |
| `CRASH_REPORTS_MAX_LOG_BYTES` | `524288` | Largest accepted redacted log field. |
| `CRASH_REPORTS_MAX_ATTACHMENT_BYTES` | `2097152` | Largest accepted attachment image. |
| `CRASH_REPORTS_AUTOMATIC_PER_DAY` | `2000` | Global daily report limit; `0` disables uploads. |
| `CRASH_REPORTS_HOURLY_PER_IP` | `30` | Hourly per-address limit; only a salted hash in memory. |
| `CRASH_REPORTS_MIN_FREE_MIB` | `1024` | Refuse uploads below this free disk space. |
| `CRASH_REPORTS_PAUSED` | `0` | `1` refuses new reports while keeping status and admin up. |
| `CRASH_REPORTS_MESSAGE` | empty | Short message shown in `/v1/status`. |
| `CRASH_REPORTS_TRUST_PROXY` | `0` | `1` trusts `X-Real-IP` from nginx for in-memory rate limits. |
| `CRASH_REPORTS_PUBLIC_URL` | `https://reports.eglantine-emu.org` | Base URL used in privacy notice links. |
| `CRASH_REPORTS_CONTACT` | Eglantine GitHub issues URL | Contact link shown in the privacy notice. |
| `CRASH_REPORTS_LOCAL_LOGIN` | `0` | Development-only loopback access when no token is configured. |

## Privacy and GDPR design

- Consent is required in the schema (`consent.granted = true`, current `consent.version`); the
  client only sends after the player presses **Send report**. The optional `log` field is the
  last 256 KiB of the session log, redacted by the client for home paths, user name and IP
  addresses and previewable/toggleable in the dialog.
- Manual bug reports (`kind: manual`) can also include an optional `description` (up to 4,000
  characters) and up to 64 PNG/JPEG `attachments` (each at most 2 MiB, 8 MiB total) tagged as
  `screenshot`, `color_attachment` or `present`. Automatic report kinds reject those fields.
- Validation is allowlisted at every level: top-level fields, game, build, platform, hardware,
  failure, thread names, module names, setting keys, attachment kinds/MIME types/names, and
  stack frame counts. Automatic reports reject free text; attachment data must be valid base64.
- Reports have no stable player or installation identifier. The server generates a random
  `ER-XXXX-XXXX` ID and deletion key per report and stores only a SHA-256 hash of the key.
- Sender addresses are never logged or stored. Rate limits keep salted hashes in memory with a
  fresh random seed per process.
- Reports are deleted after the configured retention period; players can delete immediately with
  their key from the desktop app or `DELETE /v1/reports/<id>`.
- nginx must have `access_log off` for the reports hostname (see `nginx-reports.conf`).
- The frontend and agent API are restricted to members of the configured GitHub organizations.
  GitHub sees OAuth sign-ins and token verification requests; report contents are not sent to
  GitHub. The server verifies tokens in memory and does not log them or store them.
- Admin responses disable caching, disallow framing and scripts with CSP, and validate the
  `Origin` of cookie-authenticated browser deletions. Use short-lived or fine-grained GitHub
  tokens for agents because Cloudflare is in front of the public host and can see request
  headers; configure a Cloudflare rate limit for `/admin/` as an extra layer.
