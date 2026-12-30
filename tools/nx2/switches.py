# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

import re
from pathlib import Path

SETTINGS = Path(__file__).resolve().parents[2] / "src/common/settings.lisp"


def declared():
    text = SETTINGS.read_text(encoding="utf-8")
    return set(re.findall(r'^\(defswitch "([^"]+)"', text, re.MULTILINE))


def split(environment):
    names = declared()
    rest, arguments = {}, []
    for name, value in environment.items():
        if name in names:
            arguments += ["--set", f"{name}={value}"]
        else:
            rest[name] = value
    return rest, arguments
