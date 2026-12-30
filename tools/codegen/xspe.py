# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

import re
from dataclasses import dataclass, field
from pathlib import Path

from sexp import plist, read_file


@dataclass
class Interface:
    name: str
    services: list = field(default_factory=list)
    commands: dict = field(default_factory=dict)


def collect(directories):
    interfaces = {}
    aliases = []
    commands = []
    for directory in directories:
        sources = sorted(Path(directory).rglob("*.lisp"))
        if not sources:
            raise ValueError(f"no Lisp sources under {directory}")
        for source in sources:
            for form in read_file(source):
                if not isinstance(form, list) or not form:
                    continue
                if form[0] == "defipc-interface":
                    options, _ = plist(form[2:])
                    interface = interfaces.setdefault(form[1], Interface(form[1]))
                    for service in options.get("services", []):
                        interface.services.append(service if isinstance(service, str) else service[0])
                elif form[0] == "defipc-alias":
                    aliases.append((form[1], form[2], source))
                elif form[0] == "defipc-command":
                    options, _ = plist(form[4:])
                    commands.append((form[1], form[2], form[3], options.get("unserved") == "t", source))
    for service, name, source in aliases:
        if name not in interfaces:
            raise ValueError(f"{source}: alias {service} names unknown interface {name}")
        interfaces[name].services.append(service)
    served = set()
    for name, number, command, unserved, source in commands:
        if name not in interfaces:
            raise ValueError(f"{source}: command {command} names unknown interface {name}")
        if unserved and (name, number) in served:
            continue
        if not unserved:
            served.add((name, number))
        elif number in interfaces[name].commands:
            continue
        interfaces[name].commands[number] = command
    return interfaces


def collect_types(directories):
    types = {}
    for directory in directories:
        for source in sorted(Path(directory).rglob("*.lisp")):
            for form in read_file(source):
                if isinstance(form, list) and form and form[0] == "defipc-type":
                    if types.setdefault(form[1], form[2]) != form[2]:
                        raise ValueError(f"{source}: {form[1]} is declared twice with two layouts")
    return types
