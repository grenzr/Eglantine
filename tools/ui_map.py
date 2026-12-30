#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

import argparse
import ast
from collections import Counter
import hashlib
import html
from io import BytesIO
import json
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parent.parent
MANIFEST = Path("tools/ui-map.json")
FILE_INDEX = Path("docs/developer/ui-file-index.mdx")
QML_BINDING = re.compile(
    r"(?<![\w.])((?:Accessible\.(?:name|description|role|checkable|checked|selected|ignored))|"
    r"(?:objectName|text|title|"
    r"placeholderText|toolTip|accessibleName|accessibleDescription|sourceComponent)|"
    r"(?:\w+\.)?on[A-Z]\w*)"
    r"[ \t]*:")
QML_SIGNAL = re.compile(r"(?m)^[ \t]*signal\s+\w+\s*\([^\n]*\)")
QML_TRANSLATION = re.compile(r"\b(?:qsTr|qsTranslate)\s*\([^\n]*?\)")
QML_SOURCE = re.compile(r"\bsource[ \t]*:[^;\n]*\.qml[^;\n]*")
QML_CONTROL = re.compile(
    r"(?<![\w.])(?:\w+\.)?((?:\w+)?(?:Button|CheckBox|RadioButton|ComboBox|TextField|"
    r"TextArea|Slider|SpinBox|MenuItem|Switch|TapHandler|Shortcut)|SettingRow|"
    r"PerformanceFeatureRow|SettingsSearchField|MouseArea|Action)\s*\{")
CPP_BINDING = re.compile(
    r"(?m)^[ \t]*(?:Q_PROPERTY\s*\(|Q_INVOKABLE\b|connect\s*\()")
CPP_CALL = re.compile(
    r"\b(?:LoadQml|setSource|setAccessibleName|setWindowTitle|Expose|setContextProperty|"
    r"addImageProvider|qmlRegisterType|qmlRegisterSingletonType)"
    r"(?:<[^;>{}]+>)?\s*\(")
CPP_CASE = re.compile(r"\bcase\s+SettingsPage::(\w+)\s*:")
PATTERNS = ("src/yuzu/qml/*.qml", "src/yuzu/configuration/*.cpp",
            "src/yuzu/configuration/*.h", "src/yuzu/game/*.cpp", "src/yuzu/game/*.h",
            "src/yuzu/multiplayer/*.cpp", "src/yuzu/multiplayer/*.h",
            "src/yuzu/util/qml_*.cpp", "src/yuzu/util/qml_*.h",
            "src/yuzu/quick_start*.cpp", "src/yuzu/quick_start*.h",
            "src/yuzu/main_window.cpp", "src/yuzu/main_window.h")
TABLES = ("src/yuzu/configuration/settings_pages.lisp", "src/yuzu/main_window.lisp")
MAP_DOC = Path("docs/developer/ui-map.mdx")
FILE_PATTERNS = tuple(
    f"{directory}/*.{extension}"
    for directory in ("src/yuzu", "src/yuzu/qml", "src/yuzu/configuration", "src/yuzu/game",
                      "src/yuzu/multiplayer", "src/yuzu/util", "src/yuzu/applets",
                      "src/yuzu/updater", "src/yuzu/debugger", "src/yuzu/render", "src/yuzu/tests",
                      "src/qt_common", "src/qt_common/config", "src/qt_common/game_list",
                      "src/qt_common/util", "src/qt_common/render", "src/qt_common/abstract",
                      "src/qt_common/discord")
    for extension in ("qml", "cpp", "h", "ui", "lisp", "qrc")
) + ("src/common/settings.lisp", "src/common/settings*.cpp", "src/common/settings*.h",
     "dist/qt_themes/*/*.qss", "dist/qt_themes/*/*.qrc", "dist/icons/*/*.qrc")
QUOTED = r'"(?:\\.|[^"\\])*"'
UI_TEXT = re.compile(
    rf'\b(?:qsTr|tr|QT_TR_NOOP)\s*\(\s*({QUOTED}(?:\s*{QUOTED})*)'
    rf'|\b(?:qsTranslate|translate|QT_TRANSLATE_NOOP)\s*\(\s*{QUOTED}\s*,\s*({QUOTED}(?:\s*{QUOTED})*)'
    rf'|(?:\b(?:text|title|toolTip|placeholderText|accessibleName)|Accessible\.(?:name|description))'
    rf'\s*:\s*({QUOTED})'
    rf'|\bset(?:Text|ToolTip|AccessibleName|AccessibleDescription|PlaceholderText|WindowTitle)'
    rf'\s*\(\s*(?:QStringLiteral\s*\(\s*)?({QUOTED})'
    rf'|:(?:(?:alt-)?text|tooltip|label|name|title)\s+({QUOTED})', re.DOTALL)
QML_REFERENCE = re.compile(r'\b([A-Za-z_][A-Za-z_0-9]*\.qml)\b')
QML_COMPONENT = re.compile(r'\b([A-Z][A-Za-z_0-9]*)\s*\{')
ROOT_QML_TYPE = re.compile(r'(?m)^([A-Za-z_][A-Za-z_0-9.]*)\s*\{')


def normalize(text):
    result = []
    quote = None
    escaped = False
    space = False
    for char in text.strip():
        if quote:
            result.append(char)
            if escaped:
                escaped = False
            elif char == "\\":
                escaped = True
            elif char == quote:
                quote = None
        elif char in "\"'`":
            if space and result:
                result.append(" ")
            space = False
            quote = char
            result.append(char)
        elif char.isspace():
            space = True
        else:
            if space and result:
                result.append(" ")
            space = False
            result.append(char)
    return "".join(result)


def expression(text, start):
    depth = 0
    quote = None
    escaped = False
    begin = start
    while start < len(text):
        char = text[start]
        if quote:
            if escaped:
                escaped = False
            elif char == "\\":
                escaped = True
            elif char == quote:
                quote = None
        elif char in "\"'`":
            quote = char
        elif char in "([{":
            depth += 1
        elif char in ")]}":
            depth -= 1
            if depth < 0:
                break
        elif char in ";\n" and depth == 0:
            break
        start += 1
    return normalize(text[begin:start].strip().rstrip(";"))


def qml_entries(text):
    entries = []
    for match in QML_BINDING.finditer(text):
        entries.append(f"{match.group(1)}: {expression(text, match.end())}")
    for pattern in (QML_SIGNAL, QML_TRANSLATION, QML_SOURCE):
        entries.extend(normalize(match.group()) for match in pattern.finditer(text))
    entries.extend(f"control: {match.group(1)}" for match in QML_CONTROL.finditer(text))
    return sorted(entries)


def cpp_entries(text, dispatch=False):
    entries = []
    for match in CPP_BINDING.finditer(text):
        entries.append(expression(text, match.start()))
    for match in CPP_CALL.finditer(text):
        entries.append(expression(text, match.start()))
    if dispatch:
        matches = list(CPP_CASE.finditer(text))
        for index, match in enumerate(matches):
            end = matches[index + 1].start() if index + 1 < len(matches) else len(text)
            body = text[match.end():end]
            route = re.search(r"\b(?:return|if)\s*[^;]*;", body)
            if route:
                entries.append(f"SettingsPage::{match.group(1)}: {normalize(route.group())}")
    return sorted(entries)


def lisp_entries(path):
    sys.path.insert(0, str(ROOT / "tools/codegen"))
    from sexp import read_file

    if path.name == "settings_pages.lisp":
        from settings_pages import read_table

        global_categories, game_categories = read_table(path)
        return sorted(json.dumps([scope, label, pages], ensure_ascii=False, separators=(",", ":"))
                      for scope, categories in (("Global", global_categories),
                                                ("Per-game", game_categories))
                      for label, _, _, pages in categories)
    result = []
    for form in read_file(path):
        if form and form[0] in ("defcategory", "defgamecategory", "defmenu", "defmenubar",
                                "defaction", "defstatus"):
            result.append(json.dumps(form, ensure_ascii=False, separators=(",", ":")))
    return sorted(result)


def visible_text(text, suffix=""):
    labels = set()
    for match in UI_TEXT.finditer(text):
        value = next(group for group in match.groups() if group is not None)
        try:
            label = ast.literal_eval(value)
        except (ValueError, SyntaxError):
            continue
        if isinstance(label, str):
            label = " ".join(label.split())
            if label:
                labels.add(label)
    if suffix == ".ui":
        for element in ET.fromstring(text).iter("string"):
            label = " ".join("".join(element.itertext()).split())
            if label:
                labels.add(label)
    if suffix == ".qrc":
        for element in ET.fromstring(text).iter("file"):
            for value in (element.text, element.get("alias")):
                if value and value.strip():
                    labels.add(value.strip())
    return sorted(labels, key=lambda label: (label.casefold(), label))


def words(name):
    name = re.sub(r"([a-z0-9])([A-Z])", r"\1 \2", name.replace("_", " "))
    return " ".join(name.split())


def file_summary(path, text):
    name = words(path.stem)
    if path.as_posix().startswith("src/common/settings"):
        return f"Shared {name} definitions and settings metadata."
    if path.suffix == ".qml":
        match = ROOT_QML_TYPE.search(text)
        root = f" ({match.group(1)})" if match else ""
        controls = sorted({match.group(1) for match in QML_CONTROL.finditer(text)})
        detail = f" Controls: {', '.join(controls[:6])}." if controls else ""
        return f"{name} Qt Quick UI component{root}.{detail}"
    if path.suffix == ".lisp":
        return f"{name} frontend definitions and metadata."
    if path.suffix == ".qss":
        return f"{name} Qt widget styling and palette rules."
    if path.suffix == ".qrc":
        return f"{name} Qt resource manifest."
    if path.suffix == ".ui":
        return f"{name} Qt Designer UI layout."
    if "/tests/" in path.as_posix():
        return f"{name} desktop UI test {'declarations' if path.suffix == '.h' else 'implementation'}."
    part = "declarations" if path.suffix == ".h" else "implementation"
    if path.suffix == ".h":
        classes = re.findall(r"\b(?:class|struct)\s+([A-Z][A-Za-z_0-9]*)\s*(?:final\s*)?[:{]", text)
    else:
        classes = re.findall(r"(?m)^\s*(?:[\w:<>*&]+\s+)+([A-Z][A-Za-z_0-9]*)::[~\w]+\s*\(", text)
        classes += re.findall(r"(?m)^\s*([A-Z][A-Za-z_0-9]*)::\1\s*\(", text)
    classes = sorted({class_name for class_name in classes if not class_name.startswith("Q")})[:4]
    detail = f" Types: {', '.join(classes)}." if classes else ""
    scope = "shared Qt frontend" if path.as_posix().startswith("src/qt_common/") else "desktop frontend"
    return f"{name} {scope} {part}.{detail}"


def file_catalog(root):
    sources = {}
    for pattern in FILE_PATTERNS:
        for path in root.glob(pattern):
            if path.is_file():
                sources[path.relative_to(root).as_posix()] = path.read_bytes().decode("utf-8")
    qml = {Path(path).name: path for path in sources if path.endswith(".qml")}
    stems = {Path(path).stem: path for path in qml.values()}
    related = {path: set() for path in sources}
    parents = {path: set() for path in qml.values()}
    for name, text in sources.items():
        path = Path(name)
        for suffix in (".cpp", ".h"):
            other = path.with_suffix(suffix).as_posix()
            if other != name and other in sources:
                related[name].add(other)
        references = set(QML_REFERENCE.findall(text))
        if path.suffix == ".qml":
            references.update(f"{component}.qml" for component in QML_COMPONENT.findall(text)
                              if component in stems)
        for reference in references:
            other = qml.get(reference)
            if other and other != name:
                related[name].add(other)
                related[other].add(name)
                if path.suffix == ".qml":
                    parents[other].add(name)
    owners = {}
    for name in qml.values():
        candidates = related[name].copy()
        for parent in parents[name]:
            candidates.update(related[parent])
        owners[name] = sorted(path for path in candidates if path.endswith((".cpp", ".h"))
                              and "/tests/" not in path)
    return {name: {"summary": file_summary(Path(name), text),
                   "keywords": visible_text(text, Path(name).suffix),
                   "related": sorted(related[name]), "owners": owners.get(name, []),
                   "source_hash": hashlib.sha256(text.encode("utf-8")).hexdigest()}
            for name, text in sorted(sources.items())}


def markdown_text(value):
    value = html.escape(value, quote=False)
    for old, new in (("{", "&#123;"), ("}", "&#125;"), ("[", "&#91;"), ("]", "&#93;"),
                     ("|", "&#124;"), ("`", "&#96;"), ("*", "&#42;"), ("_", "&#95;"),
                     ("\\", "&#92;")):
        value = value.replace(old, new)
    return value


def render_file_index(catalog):
    lines = ["---", "title: Desktop UI file index", "sidebar_label: Desktop UI file index", "---",
             "", "# Desktop UI file index", "",
             "Generated from the desktop UI sources by `python3 -I tools/ui_map.py update`. "
             "Summaries describe file roles; keywords are extracted UI text, not a complete "
             "description of dynamic behavior. Long text is shortened here; "
             "`python3 -I tools/ui_map.py find <text>` searches the full extracted text.", "",
             "| File | Role | UI text and keywords | Related files |", "| --- | --- | --- | --- |"]
    for name, record in catalog.items():
        labels = record["keywords"]
        shown = "; ".join(markdown_text(label[:160] + ("..." if len(label) > 160 else ""))
                          for label in labels) or "-"
        links = list(dict.fromkeys(record["owners"] + record["related"]))
        related = ", ".join(f"`{path}`" for path in links[:5]) or "-"
        if len(links) > 5:
            related += f", +{len(links) - 5} more"
        lines.append(f"| `{name}` | {markdown_text(record['summary'])} | {shown} | {related} |")
    return "\n".join(lines) + "\n"


def inventory(root):
    files = {}
    qml = root / "src/yuzu/qml"
    for path in sorted(qml.glob("*.qml")):
        files[path.relative_to(root).as_posix()] = qml_entries(path.read_text(encoding="utf-8"))
    for pattern in PATTERNS[1:]:
        for path in sorted(root.glob(pattern)):
            relative = path.relative_to(root).as_posix()
            dispatch = path.name in ("configure_dialog.cpp", "configure_per_game.cpp")
            entries = cpp_entries(path.read_text(encoding="utf-8"), dispatch)
            if entries:
                files[relative] = entries
    for name in TABLES:
        files[name] = lisp_entries(root / name)
    return {"version": 1, "files": dict(sorted(files.items())), "catalog": file_catalog(root)}


def differences(expected, actual):
    if expected.get("version") != 1 or not isinstance(expected.get("files"), dict):
        return ["inventory has an unsupported format"]
    old = expected["files"]
    new = actual["files"]
    result = []
    for path in sorted(old.keys() - new.keys()):
        result.append(f"{path}: mapped UI file removed")
    for path in sorted(new.keys() - old.keys()):
        result.append(f"{path}: UI file added; add it to the overview if applicable")
    for path in sorted(old.keys() & new.keys()):
        before = Counter(old[path])
        after = Counter(new[path])
        for value, count in sorted((before - after).items()):
            result.append(f"{path}: removed ({count}) {value}")
        for value, count in sorted((after - before).items()):
            result.append(f"{path}: added ({count}) {value}")
    if not isinstance(expected.get("catalog"), dict):
        result.append("UI file inventory is missing per-file summaries, keywords and related files")
    else:
        previous = expected["catalog"]
        current = actual.get("catalog", {})
        for path in sorted(previous.keys() - current.keys()):
            result.append(f"{path}: UI file inventory entry removed")
        for path in sorted(current.keys() - previous.keys()):
            result.append(f"{path}: UI file inventory entry added")
        for path in sorted(previous.keys() & current.keys()):
            if previous[path] != current[path]:
                result.append(f"{path}: UI source, summary, keywords or related files changed")
    return result


def category_differences(root):
    sys.path.insert(0, str(ROOT / "tools/codegen"))
    from settings_pages import read_table

    global_categories, game_categories = read_table(root / TABLES[0])
    expected = [(scope, label, pages)
                for scope, categories in (("Global", global_categories),
                                          ("Per-game", game_categories))
                for label, _, _, pages in categories]
    text = (root / MAP_DOC).read_text(encoding="utf-8")
    section = text.split("## Checked category routing\n", 1)
    if len(section) != 2:
        return [f"{MAP_DOC}: checked category routing table is missing"]
    section = section[1].split("\n## ", 1)[0]
    rows = re.findall(r"(?m)^\| (Global|Per-game) \| ([^|]+) \| ([^|]+) \|$", section)
    actual = [(scope, label.strip(), [page.strip() for page in pages.split(",")])
              for scope, label, pages in rows]
    if expected == actual:
        return []
    return [f"{MAP_DOC}: category routing differs from {TABLES[0]}; "
            f"expected {expected!r}, documented {actual!r}"]


def staged_files(root):
    result = subprocess.run(["git", "ls-files", "--stage", "-z"], cwd=root,
                            capture_output=True, check=True).stdout
    records = []
    needed = set(TABLES) | {MANIFEST.as_posix(), MAP_DOC.as_posix(), FILE_INDEX.as_posix()}
    for record in result.split(b"\0"):
        if not record:
            continue
        metadata, raw_path = record.split(b"\t", 1)
        _, oid, stage = metadata.split()
        name = raw_path.decode("utf-8", "surrogateescape")
        path = Path(name)
        if name not in needed and not any(path.match(pattern) for pattern in PATTERNS + FILE_PATTERNS):
            continue
        if stage != b"0":
            raise ValueError(f"{name}: resolve the staged conflict before checking the UI map")
        records.append((name, oid))
    result = subprocess.run(["git", "cat-file", "--batch"], cwd=root,
                            input=b"".join(oid + b"\n" for _, oid in records),
                            capture_output=True, check=True)
    stream = BytesIO(result.stdout)
    files = {}
    for name, _ in records:
        header = stream.readline().split()
        if len(header) != 3 or header[1] != b"blob":
            raise ValueError(f"{name}: could not read staged file")
        files[name] = stream.read(int(header[2]))
        if stream.read(1) != b"\n":
            raise ValueError(f"{name}: incomplete staged file")
    return files


def materialize(files, root):
    for name, data in files.items():
        path = root / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_bytes(data)


def check(root):
    path = root / MANIFEST
    if not path.is_file():
        return [f"{MANIFEST}: UI inventory is missing"]
    try:
        expected = json.loads(path.read_text(encoding="utf-8"))
        actual = inventory(root)
        problems = differences(expected, actual) + category_differences(root)
        page = root / FILE_INDEX
        if not page.is_file() or page.read_text(encoding="utf-8") != render_file_index(actual["catalog"]):
            problems.append(f"{FILE_INDEX}: generated per-file index is missing or out of date")
        return problems
    except (OSError, ValueError, TypeError, AttributeError, ET.ParseError) as error:
        return [f"{MANIFEST}: cannot check UI inventory: {error}"]


def main():
    parser = argparse.ArgumentParser(description="Check or update the desktop UI source inventory")
    subcommands = parser.add_subparsers(dest="command", required=True)
    check_command = subcommands.add_parser("check")
    check_command.add_argument("--staged", action="store_true")
    update = subcommands.add_parser("update")
    update.add_argument("--staged", action="store_true")
    find = subcommands.add_parser("find")
    find.add_argument("query")
    args = parser.parse_args()
    if args.command == "find":
        query = args.query.casefold().strip()
        if not query:
            parser.error("find requires a non-empty query")
        data = inventory(ROOT)
        terms = query.split()
        for path, record in data["catalog"].items():
            entries = data["files"].get(path, [])
            values = record["keywords"] + entries
            matches = sorted({value for value in values if query in value.casefold()
                              or all(term in value.casefold() for term in terms)},
                             key=lambda value: (value.casefold(), value))
            if query in path.casefold() or query in record["summary"].casefold() or matches:
                print(path)
                print(f"  {record['summary']}")
                for match in matches:
                    print(f"  {match}")
                if record["owners"]:
                    print(f"  Page owners: {', '.join(record['owners'])}")
                if record["related"]:
                    print(f"  Related: {', '.join(record['related'])}")
        return 0
    try:
        if args.staged:
            with tempfile.TemporaryDirectory(prefix="eglantine-ui-map-") as directory:
                staged = Path(directory)
                materialize(staged_files(ROOT), staged)
                if args.command == "update":
                    data = inventory(staged)
                    problems = category_differences(staged)
                else:
                    problems = check(staged)
        elif args.command == "update":
            data = inventory(ROOT)
            problems = category_differences(ROOT)
        else:
            problems = check(ROOT)
    except (OSError, ValueError, ET.ParseError, subprocess.CalledProcessError) as error:
        print(f"UI map: {error}", file=sys.stderr)
        return 1
    if problems:
        print("\n".join(problems), file=sys.stderr)
        command = "python3 -I tools/ui_map.py update" + (" --staged" if args.staged else "")
        print(f"Review the UI map, then run {command}.", file=sys.stderr)
        return 1
    if args.command == "update":
        (ROOT / MANIFEST).write_text(json.dumps(data, ensure_ascii=False, indent=2) + "\n",
                                     encoding="utf-8")
        (ROOT / FILE_INDEX).parent.mkdir(parents=True, exist_ok=True)
        (ROOT / FILE_INDEX).write_text(render_file_index(data["catalog"]), encoding="utf-8")
        print(f"Updated {MANIFEST} and {FILE_INDEX}; review the generated index and UI source map.")
        return 0
    print("UI source inventory is current")
    return 0


if __name__ == "__main__":
    sys.exit(main())
