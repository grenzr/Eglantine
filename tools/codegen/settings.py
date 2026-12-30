#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

import argparse
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from output import write_if_changed
from sexp import Sym, plist, read_file

SETTING_KEYS = {
    "type", "ranged", "default", "min", "max", "label", "category",
    "specialization", "save", "runtime-modifiable", "paired", "restart", "text", "tooltip",
}
TRAILING = ["specialization", "save", "runtime-modifiable", "paired", "restart"]


class SettingsEmitter:
    def __init__(self, namespace):
        self.namespace = namespace

    def value(self, value, cxx_type):
        if isinstance(value, list) and value and value[0] == "cpp-cond":
            return self.conditional(value, cxx_type)
        if isinstance(value, Sym) and value in ("t", "nil"):
            return "true" if value == "t" else "false"
        if isinstance(value, int):
            return str(value)
        if isinstance(value, str) and not isinstance(value, Sym):
            escaped = value.replace("\\", "\\\\").replace('"', '\\"')
            return f'"{escaped}"'
        if isinstance(value, list) and value:
            if value[0] == "enum":
                return f"{cxx_type}::{value[1]}"
            if value[0] == "cxx":
                return value[1]
        raise ValueError(f"bad value {value!r}")

    def conditional(self, value, cxx_type):
        lines = []
        for index, (condition, branch) in enumerate(value[1:]):
            if condition == Sym("t"):
                lines.append("#else")
            else:
                lines.append(f"#{'if' if index == 0 else 'elif'} {condition}")
            lines.append(self.value(branch, cxx_type))
        lines.append("#endif")
        return "\n" + "\n".join(lines) + "\n"

    def trailing(self, key, options):
        if key == "specialization":
            flags = options.get(key, ["Default"])
            return " | ".join(
                f"{self.namespace}Specialization::{flag}" for flag in flags
            )
        if key == "save":
            return self.value(options.get(key, Sym("t")), None)
        if key == "runtime-modifiable":
            return self.value(options.get(key, Sym("nil")), None)
        if key == "paired":
            paired = options.get(key, Sym("nil"))
            if paired == Sym("nil"):
                return f"static_cast<{self.namespace}BasicSetting*>(nullptr)"
            return f"&{paired}"
        return f"{self.namespace}RestartRequirement::{options[key]}"

    def setting(self, form):
        head, name = form[0], form[1]
        options, rest = plist(form[2:])
        unknown = set(options) - SETTING_KEYS
        if rest or unknown:
            raise ValueError(f"{name}: unknown or malformed options {sorted(unknown) or rest}")
        cxx_type = options["type"]
        template = cxx_type
        if "ranged" in options:
            template += ", " + self.value(options["ranged"], None)
        arguments = ["linkage", self.value(options["default"], cxx_type)]
        if ("min" in options) != ("max" in options):
            raise ValueError(f"{name}: :min and :max go together")
        if "min" in options:
            arguments.append(self.value(options["min"], cxx_type))
            arguments.append(self.value(options["max"], cxx_type))
        arguments.append(self.value(options.get("label", name), None))
        arguments.append(f"{self.namespace}Category::{options['category']}")
        given = [index for index, key in enumerate(TRAILING) if key in options]
        for key in TRAILING[: max(given) + 1 if given else 0]:
            arguments.append(self.trailing(key, options))
        kind = "SwitchableSetting" if head == "defswitchable" else "Setting"
        return f"{self.namespace}{kind}<{template}> {name}{{{', '.join(arguments)}}};"

    def form(self, form):
        head = form[0]
        if head in ("defsetting", "defswitchable"):
            return self.setting(form)
        if head == "defmember":
            return form[1] + ";"
        if head == "cpp-when":
            body = "\n".join(self.form(inner) for inner in form[2:])
            return f"#if {form[1]}\n{body}\n#endif"
        raise ValueError(f"unknown form {head}")


def enumerator(member):
    if isinstance(member, str):
        return member, {}
    options, rest = plist(member[1:])
    if rest or set(options) - {"value", "name"}:
        raise ValueError(f"bad enumerator {member!r}")
    return member[0], options


def enumerator_text(name, options):
    if "value" not in options:
        return name
    value = options["value"]
    return f"{name} = {value if isinstance(value, int) else value[1]}"


def enum_definition(form, index):
    name, members = form[1], [enumerator(member) for member in form[2:]]
    listed = ",\n".join(f"    {enumerator_text(*member)}" for member in members)
    pairs = ",\n".join(
        f'        {{"{options.get("name", member)}", {name}::{member}}}'
        for member, options in members
    )
    lines = [
        f"enum class {name} : u32 {{\n{listed},\n}};",
        "template <>",
        "inline std::vector<std::pair<std::string_view, "
        f"{name}>> EnumMetadata<{name}>::Canonicalizations() {{",
        f"    return {{\n{pairs},\n    }};",
        "}",
    ]
    for kind, function, body in (
        ("u32", "Index", str(index)),
        (name, "GetFirst", f"{name}::{members[0][0]}"),
        (name, "GetLast", f"{name}::{members[-1][0]}"),
    ):
        lines += [
            "template <>",
            f"inline {kind} EnumMetadata<{name}>::{function}() {{",
            f"    return {body};",
            "}",
        ]
    return "\n".join(lines)


SWITCH_TYPES = {
    "presence": "presence", "toggle": "toggle", "integer": "integer",
    "float": "float_", "string": "string", "path": "path",
}


def switches(forms):
    rows = {}
    for form in forms:
        if form[0] != "defswitch":
            continue
        name = form[1]
        options, rest = plist(form[2:])
        unknown = set(options) - {"type", "category", "default"}
        if rest or unknown or name in rows or options.get("type") not in SWITCH_TYPES:
            raise ValueError(f"{name}: duplicate or malformed defswitch")
        rows[name] = (
            f'Info{{"{name}", Type::{SWITCH_TYPES[options["type"]]}, '
            f'"{options["category"]}", "{options.get("default", "")}"}},'
        )
    return "".join(rows[name] + "\n" for name in sorted(rows))


def plain_enum(form):
    name, members = form[1], [enumerator(member) for member in form[3:]]
    options, _ = plist(form[2])
    kind = "enum class" if options["scoped"] == "t" else "enum"
    listed = "".join(f"    {enumerator_text(*member)},\n" for member in members)
    return f"{kind} {name} : {options['underlying']} {{\n{listed}}};"


def categories(forms):
    declared = [(form[1], plist(form[2:])[0]["section"]) for form in forms]
    listed = "".join(f"    {name},\n" for name, _ in declared)
    return f"enum class Category : u32 {{\n{listed}    MaxEnum,\n}};", declared


def sections(declared):
    cases = "".join(
        f'    case Category::{name}:\n        return "{section}";\n'
        for name, section in declared
    )
    return (
        "    switch (category) {\n"
        f"{cases}"
        "    case Category::MaxEnum:\n        break;\n    }\n"
        '    return "Miscellaneous";'
    )


DECLARATIONS = ("defenum", "defplainenum", "defcategory", "defswitch")


def cxx_string(text):
    escaped = text.replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n")
    return f'"{escaped}"'


def translated(text):
    if not text:
        return "QString()"
    return f'QCoreApplication::translate("ConfigurationShared", {cxx_string(text)})'


def translation_lines(forms, scope):
    lines = []
    for form in forms:
        head = form[0]
        if head == "cpp-when":
            inner = translation_lines(form[2:], scope)
            if inner:
                lines += [f"#if {form[1]}", *inner, "#endif"]
            continue
        if head not in ("defsetting", "defswitchable"):
            continue
        options, _ = plist(form[2:])
        if "text" not in options and "tooltip" not in options:
            continue
        text = translated(options.get("text", ""))
        tooltip = translated(options.get("tooltip", ""))
        lines.append(f"INSERT({scope}, {form[1]}, {text}, {tooltip});")
    return lines


def translations(source, scope):
    forms = read_file(source)[1:]
    return header(source) + "\n".join(translation_lines(forms, scope)) + "\n"


def header(source):
    return f"// Generated by tools/codegen/settings.py from {Path(source).name}. Do not edit.\n"


def declarations(source):
    forms = read_file(source)
    enums = [form for form in forms if form[0] == "defenum"]
    category, declared = categories([form for form in forms if form[0] == "defcategory"])
    plain = [plain_enum(form) for form in forms if form[0] == "defplainenum"]
    definitions = [enum_definition(form, index) for index, form in enumerate(enums)]
    return {
        "enums": header(source) + "\n".join(definitions) + "\n",
        "categories": header(source) + "\n".join([category, *plain]) + "\n",
        "sections": header(source) + sections(declared) + "\n",
        "switches": header(source) + switches(forms),
    }


def generate(source):
    forms = read_file(source)
    if not forms or forms[0][0] != "defsettings":
        raise ValueError(f"{source}: the first form must be (defsettings ...)")
    options, _ = plist(forms[0][1:])
    emitter = SettingsEmitter(options.get("namespace", ""))
    lines = [f"// Generated by tools/codegen/settings.py from {Path(source).name}. Do not edit."]
    lines += [emitter.form(form) for form in forms[1:] if form[0] not in DECLARATIONS]
    return "\n".join(lines) + "\n"


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--declarations", type=Path, metavar="DIRECTORY")
    parser.add_argument("--translations", type=Path, metavar="FILE")
    parser.add_argument("--scope", default="Settings")
    args = parser.parse_args()
    write_if_changed(args.output, generate(args.source))
    if args.translations:
        write_if_changed(args.translations, translations(args.source, args.scope))
    if args.declarations:
        for name, text in declarations(args.source).items():
            write_if_changed(args.declarations / f"settings_{name}.inc", text)


if __name__ == "__main__":
    main()
