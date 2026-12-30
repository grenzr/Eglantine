#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

import argparse
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from output import write_if_changed
from sexp import Sym, plist, read_file

MENU_CONTEXT = "GameList"
SORT_CONTEXT = "GameListSearchField"
ACTION_KEYS = {"text", "glyph", "when", "alt-text", "alt-glyph", "alt-when", "enabled-if",
               "checked-if", "tooltip"}
MENU_KEYS = {"text", "glyph", "when", "enabled-if", "inline-unless"}
COLUMN_KEYS = {"model", "stretch", "width", "chars", "shown-if"}
GLYPHS = {"StarOutline", "StarFilled", "Play", "Configure", "Folder", "SaveData", "ModData",
          "PipelineCache", "Sparkles", "Trash", "Clock", "Dump", "Verify", "Copy", "Convert",
          "Shortcut", "Pencil", "Info", "Archive", "More"}


def cxx_string(text):
    if text is None:
        return "nullptr"
    escaped = text.replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n")
    return f'"{escaped}"'


def tr(context, text):
    if text is None:
        return "nullptr"
    return f"QT_TRANSLATE_NOOP({cxx_string(context)}, {cxx_string(text)})"


def camel(name):
    return "".join(part.capitalize() for part in name.split("-"))


def glyph(name, where):
    if name is None:
        return "MenuIcons::Glyph::None"
    if name not in GLYPHS:
        raise ValueError(f"{where}: unknown glyph {name!r}")
    return f"MenuIcons::Glyph::{name}"


class Menus:
    def __init__(self):
        self.entries = []
        self.commands = []
        self.conditions = ["always"]

    def condition(self, name):
        if name is None:
            return "GameMenuCondition::Always"
        if name not in self.conditions:
            self.conditions.append(name)
        return f"GameMenuCondition::{camel(name)}"

    def command(self, name):
        if name not in self.commands:
            self.commands.append(name)
        return f"GameMenuCommand::{camel(name)}"

    def add(self, menu, parent, item):
        if item == Sym("separator"):
            self.entries.append({"menu": menu, "parent": parent, "kind": "Separator"})
            return
        if not isinstance(item, list) or not item:
            raise ValueError(f"menu {menu}: malformed entry {item!r}")
        head = item[0]
        if head == Sym("action"):
            if len(item) < 2 or not isinstance(item[1], str) or isinstance(item[1], Sym):
                raise ValueError(f"menu {menu}: action needs a command name")
            options, rest = plist(item[2:])
            unknown = set(options) - ACTION_KEYS
            if rest or unknown or "text" not in options:
                raise ValueError(f"menu {menu}: action {item[1]}: malformed options "
                                 f"{sorted(unknown) or rest}")
            where = f"menu {menu}: action {item[1]}"
            self.entries.append({
                "menu": menu, "parent": parent, "kind": "Action",
                "text": options["text"], "alt_text": options.get("alt-text"),
                "tooltip": options.get("tooltip"),
                "glyph": glyph(options.get("glyph"), where),
                "alt_glyph": glyph(options.get("alt-glyph"), where),
                "when": self.condition(options.get("when")),
                "alt_when": self.condition(options.get("alt-when")),
                "enabled_if": self.condition(options.get("enabled-if")),
                "checked_if": self.condition(options.get("checked-if")),
                "inline_unless": self.condition(None),
                "command": self.command(item[1]),
            })
            return
        if head == Sym("menu"):
            options, children = plist(item[1:])
            unknown = set(options) - MENU_KEYS
            if unknown or "text" not in options:
                raise ValueError(f"menu {menu}: submenu: malformed options {sorted(unknown)}")
            index = len(self.entries)
            self.entries.append({
                "menu": menu, "parent": parent, "kind": "Menu",
                "text": options["text"], "alt_text": None, "tooltip": None,
                "glyph": glyph(options.get("glyph"), f"menu {menu}"),
                "alt_glyph": glyph(None, ""),
                "when": self.condition(options.get("when")),
                "alt_when": self.condition(None),
                "enabled_if": self.condition(options.get("enabled-if")),
                "checked_if": self.condition(None),
                "inline_unless": self.condition(options.get("inline-unless")),
                "command": None,
            })
            for child in children:
                self.add(menu, index, child)
            return
        raise ValueError(f"menu {menu}: unknown entry {head!r}")


def generate(source):
    menus = Menus()
    sorts = []
    columns = []
    for form in read_file(source):
        kind = form[0]
        if kind == Sym("defmenu"):
            for item in form[2:]:
                menus.add(form[1], -1, item)
        elif kind == Sym("defsort"):
            options, rest = plist(form[2:])
            if rest or set(options) != {"label"}:
                raise ValueError(f"defsort {form[1]}: needs exactly :label")
            sorts.append((form[1], options["label"]))
        elif kind == Sym("defcolumn"):
            options, rest = plist(form[2:])
            unknown = set(options) - COLUMN_KEYS
            if rest or unknown or "model" not in options:
                raise ValueError(f"defcolumn {form[1]}: malformed options "
                                 f"{sorted(unknown) or rest}")
            shown = options.get("shown-if", [])
            condition = " || ".join(f"UISettings::values.{name}.GetValue()" for name in shown)
            columns.append({
                "id": form[1], "model": options["model"],
                "stretch": options.get("stretch", Sym("nil")) == Sym("t"),
                "width": options.get("width", 0), "chars": options.get("chars", 0),
                "shown": condition or "true",
            })
        else:
            raise ValueError(f"unknown form {kind}")

    lines = [
        f"// Generated by tools/codegen/game_list_tables.py from {Path(source).name}. Do not edit.",
        "enum class GameMenuCommand {",
        "    None,",
    ]
    lines += [f"    {camel(name)}," for name in menus.commands]
    lines += ["};", "enum class GameMenuCondition {"]
    lines += [f"    {camel(name)}," for name in menus.conditions]
    lines += [
        "};",
        "enum class GameMenuKind { Action, Menu, Separator };",
        "struct GameMenuEntry {",
        "    const char* menu;",
        "    int parent;",
        "    GameMenuKind kind;",
        "    const char* text;",
        "    const char* alt_text;",
        "    const char* tooltip;",
        "    MenuIcons::Glyph glyph;",
        "    MenuIcons::Glyph alt_glyph;",
        "    GameMenuCondition when;",
        "    GameMenuCondition alt_when;",
        "    GameMenuCondition enabled_if;",
        "    GameMenuCondition checked_if;",
        "    GameMenuCondition inline_unless;",
        "    GameMenuCommand command;",
        "};",
        f"inline constexpr std::array<GameMenuEntry, {len(menus.entries)}> game_menu_entries{{{{",
    ]
    for entry in menus.entries:
        if entry["kind"] == "Separator":
            lines.append(
                f"    {{{cxx_string(entry['menu'])}, {entry['parent']}, GameMenuKind::Separator, "
                "nullptr, nullptr, nullptr, MenuIcons::Glyph::None, MenuIcons::Glyph::None, "
                "GameMenuCondition::Always, GameMenuCondition::Always, GameMenuCondition::Always, "
                "GameMenuCondition::Always, GameMenuCondition::Always, GameMenuCommand::None},")
            continue
        command = entry["command"] or "GameMenuCommand::None"
        lines += [
            f"    {{{cxx_string(entry['menu'])}, {entry['parent']}, GameMenuKind::{entry['kind']},",
            f"     {tr(MENU_CONTEXT, entry['text'])},",
            f"     {tr(MENU_CONTEXT, entry['alt_text'])},",
            f"     {tr(MENU_CONTEXT, entry['tooltip'])},",
            f"     {entry['glyph']}, {entry['alt_glyph']},",
            f"     {entry['when']}, {entry['alt_when']}, {entry['enabled_if']},",
            f"     {entry['checked_if']}, {entry['inline_unless']}, {command}}},",
        ]
    lines.append("}};")
    lines += [
        "struct GameSortColumn {",
        "    int column;",
        "    const char* label;",
        "};",
        f"inline constexpr std::array<GameSortColumn, {len(sorts)}> game_sort_columns{{{{",
    ]
    for column, label in sorts:
        lines.append(f"    {{GameListModel::{column}, {tr(SORT_CONTEXT, label)}}},")
    lines.append("}};")
    lines += [
        "struct GameListColumn {",
        "    const char* id;",
        "    int column;",
        "    bool stretch;",
        "    int width;",
        "    int chars;",
        "    bool (*shown)();",
        "};",
        f"inline constexpr std::array<GameListColumn, {len(columns)}> game_list_columns{{{{",
    ]
    for column in columns:
        lines.append(
            f"    {{{cxx_string(column['id'])}, GameListModel::{column['model']}, "
            f"{'true' if column['stretch'] else 'false'}, {column['width']}, {column['chars']}, "
            f"[] {{ return {column['shown']}; }}}},")
    lines.append("}};")
    return "\n".join(lines) + "\n"


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    write_if_changed(args.output, generate(args.source))


if __name__ == "__main__":
    main()
