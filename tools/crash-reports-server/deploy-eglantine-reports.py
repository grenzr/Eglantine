#!/usr/bin/python3 -I
# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

import os
import shutil
import subprocess
import sys
import tarfile
import tempfile
import time
import urllib.error
import urllib.request
from pathlib import Path

TARGET = Path("/opt/eglantine-reports")
FILES = {
    "admin_api.py": 0o644,
    "admin_core.py": 0o644,
    "admin_handler.py": 0o644,
    "admin_report_ui.py": 0o644,
    "admin_ui.py": 0o644,
    "app.py": 0o644,
    "config.py": 0o644,
    "game_titles.json": 0o644,
    "github_auth.py": 0o644,
    "notifications.py": 0o644,
    "privacy.html": 0o644,
    "schema.py": 0o644,
    "server.py": 0o644,
    "store.py": 0o644,
    "symbols.py": 0o644,
    "upload_handler.py": 0o644,
}
SERVICE = "eglantine-reports"
HEALTH_URL = "http://127.0.0.1:8770/healthz"


def fail(message):
    print(message, file=sys.stderr)
    sys.exit(1)


def read_archive(stage):
    try:
        archive = tarfile.open(fileobj=sys.stdin.buffer, mode="r|*")
    except tarfile.TarError as error:
        fail(f"invalid deploy archive: {error}")
    seen = set()
    with archive:
        for member in archive:
            name = member.name
            if name.startswith("./"):
                name = name[2:]
            if name not in FILES or not member.isfile() or name in seen:
                fail(f"unexpected deploy entry: {member.name!r}")
            seen.add(name)
            source = archive.extractfile(member)
            if source is None:
                fail(f"could not read {name}")
            destination = stage / name
            with destination.open("wb") as output:
                shutil.copyfileobj(source, output, 64 * 1024)
            os.chmod(destination, FILES[name])
    missing = set(FILES) - seen
    if missing:
        fail("missing deploy files: " + ", ".join(sorted(missing)))


def restart_with_health_check():
    try:
        subprocess.run(
            ["systemctl", "restart", SERVICE],
            check=True,
            stdout=subprocess.DEVNULL,
            stderr=subprocess.PIPE,
            text=True,
        )
    except subprocess.CalledProcessError as error:
        print(f"restart failed: {error.stderr.strip()}", file=sys.stderr)
        return False
    for _ in range(30):
        try:
            with urllib.request.urlopen(HEALTH_URL, timeout=2) as response:
                if response.status == 200:
                    return True
        except OSError:
            pass
        time.sleep(1)
    return False


def restore(backup):
    for name, mode in FILES.items():
        target = TARGET / name
        saved = backup / name
        if not saved.exists():
            target.unlink(missing_ok=True)
            continue
        temporary = TARGET / f".{name}.restore"
        shutil.copy2(saved, temporary)
        os.chown(temporary, 0, 0)
        os.chmod(temporary, mode)
        os.replace(temporary, target)
    subprocess.run(["systemctl", "restart", SERVICE], check=False)


def main():
    stage = Path(tempfile.mkdtemp(prefix="eglantine-reports-stage-"))
    backup = Path(tempfile.mkdtemp(prefix="eglantine-reports-backup-"))
    try:
        read_archive(stage)
        for name in FILES:
            source = TARGET / name
            if source.exists():
                shutil.copy2(source, backup / name)
        for name, mode in FILES.items():
            temporary = TARGET / f".{name}.new"
            shutil.copyfile(stage / name, temporary)
            os.chown(temporary, 0, 0)
            os.chmod(temporary, mode)
            os.replace(temporary, TARGET / name)
        if not restart_with_health_check():
            restore(backup)
            fail("health check failed; restored previous files")
        print("deployed and healthy")
    finally:
        shutil.rmtree(stage, ignore_errors=True)
        shutil.rmtree(backup, ignore_errors=True)


if __name__ == "__main__":
    main()
