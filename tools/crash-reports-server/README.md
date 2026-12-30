# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

# Eglantine crash report server

The opt-in crash reporter in Eglantine sends reports to
`https://reports.eglantine-emu.org`. This directory contains the small Python
standard-library server, its SQLite store, the privacy notice, and tests.

## Files

- `server.py` — entrypoint, HTTP server runner and public re-exports; uploads on
  `127.0.0.1:8770`, authenticated admin frontend and agent API on `127.0.0.1:8780`.
- `config.py` — environment/configuration parser.
- `schema.py` — constants, report schema validation, log analysis and triage/notes/message
  validation.
- `store.py` — SQLite store, migrations, retention cleanup and rate limiters.
- `github_auth.py` — GitHub OAuth/token membership verification, organization member listing
  and avatar fetching.
- `notifications.py` — Discord new-report notification embed.
- `symbols.py` — private symbol lookup and optional frame symbolization for admin/agent views.
- `app.py` — shared state, game title loading, privacy HTML and security headers.
- `upload_handler.py` — public upload/retrieve/delete and sender message endpoints.
- `admin_core.py` — admin sessions, authentication, body parsing, assignee member dropdowns,
  avatar proxy and Origin checks.
- `admin_ui.py` — admin layout, report list, status and agent reference pages.
- `admin_report_ui.py` — report detail, triage/notes forms and sender message thread.
- `admin_api.py` — agent API endpoints.
- `admin_handler.py` — admin HTTP routing.
- `privacy.html` — public GDPR privacy notice served at `/privacy`.
- `game_titles.json` — program ID to game title mapping loaded by the server and admin UI.
- `test_server.py` — unit tests covering validation, upload, access, deletion, rate limiting,
  retention cleanup, GitHub organization auth, agent API, admin auth, triage, internal notes,
  sender messages, symbolization, CSRF/origin checks and client/server setting allowlist parity.
- `eglantine-reports.service` — systemd unit for `/opt/eglantine-reports`.
- `deploy-eglantine-reports.py` — root-side deploy helper installed on the reports host; reinstall
  it after changing its `FILES` allowlist.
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
| `CRASH_REPORTS_HOURLY_PER_IP` | `30` | Hourly per-address report upload limit; only a salted hash in memory. |
| `CRASH_REPORTS_MESSAGE_HOURLY_PER_IP` | `60` | Hourly per-address sender message limit; only a salted hash in memory. |
| `CRASH_REPORTS_MIN_FREE_MIB` | `1024` | Refuse uploads below this free disk space. |
| `CRASH_REPORTS_PAUSED` | `0` | `1` refuses new reports while keeping status and admin up. |
| `CRASH_REPORTS_MESSAGE` | empty | Short message shown in `/v1/status`. |
| `CRASH_REPORTS_TRUST_PROXY` | `0` | `1` trusts `X-Real-IP` from nginx for in-memory rate limits. |
| `CRASH_REPORTS_PUBLIC_URL` | `https://reports.eglantine-emu.org` | Base URL used in privacy notice links. |
| `CRASH_REPORTS_DISCORD_WEBHOOK` | empty | Discord webhook for a short new-report notification (ID, kind, build, system, GPU, game, failure code and image count; no logs, descriptions or images). |
| `CRASH_REPORTS_GAME_TITLES` | `game_titles.json` next to `server.py` | Program ID to display title mapping. |
| `CRASH_REPORTS_SYMBOL_DIR` | `<CRASH_REPORTS_DATA_DIR>/symbols` | Private symbol directory, laid out as `<build commit or tag>/` with `eglantine.exe` and `eglantine.pdb` on Windows, or `eglantine.debug` on Linux. |
| `CRASH_REPORTS_SYMBOLIZER` | `llvm-symbolizer` | Symbolizer executable used for PDB/ELF frames; `addr2line` is also supported for ELF files. |
| `CRASH_REPORTS_CONTACT` | Eglantine GitHub issues URL | Contact link shown in the privacy notice. |
| `CRASH_REPORTS_LOCAL_LOGIN` | `0` | Development-only loopback access when no token is configured. |

## Privacy and GDPR design

- Consent is required in the schema (`consent.granted = true`, `consent.version` between the
  oldest supported policy and the current policy version); the client only sends after the
  player presses **Send report**. Older `v1.2.x` report shapes (missing newer optional fields)
  are still accepted. The optional `log` field is the
  last 256 KiB of the affected session's log (the saved failing-run snapshot for automatic
  reports), redacted by the client for home paths, user name and IP addresses and
  previewable/toggleable in the dialog.
- Any report can include an optional `description` (up to 4,000 characters); free text is not
  redacted and the dialog warns that it can identify the sender. Manual bug reports
  (`kind: manual`) can also include up to 64 PNG/JPEG `attachments` (each at most 2 MiB, 8 MiB
  total) tagged as `screenshot`, `color_attachment` or `present`. Automatic report kinds reject
  attachments.
- Hardware includes rounded total, available and pagefile/swap memory in GiB. Crash failure data
  includes fixed `access` and `error` categories instead of raw fault addresses. Device-loss
  reports include a fixed `gpu_fault` category when Vulkan device fault info is available.
  Freeze reports can include up to 16 other thread stacks, each with a fixed thread category and
  up to 32 module-offset frames. Automatic reports can include a random per-launch session ID,
  `force_stopped` and `after_shutdown` flags, and bounded launch/shutdown events with relative
  seconds since launch. They can also preserve the first failure category and up to 24 recent
  guest IPC calls with service/function names, command, result and relative time (no arguments
  or buffers). They can carry up to 24 bounded GPU breadcrumbs for the latest submission,
  fence, resource allocation, pipeline hash and VRAM pressure, the exact last failed API,
  result and allocation size, and effective graphics settings; Windows reports also include
  rounded commit used and limit.
- Symbol files are kept out of the public release assets. Windows CI uploads `*.pdb` files as
  a separate private workflow artifact for each build; Linux CI uploads separate `.debug`
  files made with `objcopy --only-keep-debug`. Copy a build's symbols into
  `<CRASH_REPORTS_SYMBOL_DIR>/<commit>/` (for example `eglantine.exe` plus `eglantine.pdb`
  on Windows, or `eglantine.debug` on Linux) so admin/agent responses can resolve
  `eglantine` frames to function and file:line through `CRASH_REPORTS_SYMBOLIZER` (which
  receives `--obj=<exe> --pdb=<pdb>` for Windows PDBs). Symbols are matched to the report's
  exact commit (tags are used only when the commit is empty), and an optional `manifest.json`
  may pin `commit`, `tag`, `os` and `arch`. Reports never carry raw paths, and only
  basenames/line numbers are returned.
- Validation is allowlisted at every level: top-level fields, game, build, platform, hardware,
  failure, thread names, module names, setting keys, attachment kinds/MIME types/names, and
  stack frame counts. Automatic reports reject attachments; attachment data must be valid base64.
- Reports have no stable player or installation identifier. The server generates a random
  `ER-XXXX-XXXX` ID and deletion key per report and stores only a SHA-256 hash of the key.
- Sender addresses are never logged or stored. Rate limits keep salted hashes in memory with a
  fresh random seed per process.
- Reports are deleted after the configured retention period; players can delete immediately with
  their key from the desktop app or `DELETE /v1/reports/<id>`. Report messages are deleted with
  the report and by retention cleanup.
- Maintainers can set a report status (`unreviewed`, `not_fixed`, `fixed_untested`, `fixed`,
  `finished`), assign it through a dropdown of GitHub organization members with avatars, keep
  internal notes (up to 8,000 characters) as
  agent/maintainer memory, and send private messages to the sender. Internal notes are visible
  only to authenticated maintainers and agents, never to the sender and never sent to Discord.
  Only maintainers and the sender holding the report ID and deletion key can read the
  conversation; messages are never sent to Discord or included in public pages.
- nginx must have `access_log off` for the reports hostname (see `nginx-reports.conf`).
- The frontend and agent API are restricted to members of the configured GitHub organizations.
  GitHub sees OAuth sign-ins, token verification requests, organization member listings and avatar
  fetches; report contents are not sent to
  GitHub. The server verifies tokens in memory, keeps a browser session's OAuth token in memory
  for its session lifetime to list organization members and fetch avatars, and never logs tokens
  or writes them to SQLite.
- Admin responses disable caching, disallow framing and scripts with CSP, HTML-escape all user
  text and validate the `Origin` of every cookie-authenticated mutation (triage, notes,
  messages and deletion) against the public URL or the public request host. Public sender
  message endpoints require the report deletion key and use constant-
  time hash comparison. Use short-lived or fine-grained GitHub tokens for agents because
  Cloudflare is in front of the public host and can see request headers; configure a Cloudflare
  rate limit for `/admin/` as an extra layer.
