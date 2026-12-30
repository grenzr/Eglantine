#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

import importlib.util
import json
import os
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest.mock import patch

SPEC = importlib.util.spec_from_file_location("ui_map", Path(__file__).parent / "ui_map.py")
ui_map = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(ui_map)


class UiMapTest(unittest.TestCase):
    def test_inline_control_and_multiline_handler_are_indexed(self):
        source = '''Button { text: qsTr("Open"); onClicked: {
            if (ready) { page.openFile(); }
        } }
        Accessible.name: "File"
        '''
        entries = ui_map.qml_entries(source)
        self.assertIn('text: qsTr("Open")', entries)
        self.assertIn('onClicked: { if (ready) { page.openFile(); } }', entries)
        self.assertIn('Accessible.name: "File"', entries)
        self.assertNotEqual(ui_map.qml_entries('Accessible.role: Accessible.Button'),
                            ui_map.qml_entries('Accessible.role: Accessible.StaticText'))

    def test_cosmetic_color_and_layout_do_not_change_inventory(self):
        before = 'Button { color: "red"; width: 30; text: qsTr("Open"); onClicked: page.open() }'
        after = 'Button { color: "blue"; width: 50; text: qsTr("Open"); onClicked: page.open() }'
        self.assertEqual(ui_map.qml_entries(before), ui_map.qml_entries(after))

    def test_text_whitespace_is_not_normalized_inside_strings(self):
        self.assertNotEqual(ui_map.qml_entries('Text { text: "One  two" }'),
                            ui_map.qml_entries('Text { text: "One two" }'))

    def test_added_duplicate_control_and_handler_change_are_reported(self):
        before = ui_map.qml_entries('Button { text: "Open"; onClicked: page.open() }')
        after = ui_map.qml_entries('Button { text: "Open"; onClicked: page.close() }\n'
                                   'Button { text: "Open"; onClicked: page.open() }')
        changes = ui_map.differences({"version": 1, "files": {"page.qml": before}},
                                     {"version": 1, "files": {"page.qml": after}})
        self.assertTrue(any('added (1) text: "Open"' in item for item in changes))
        self.assertTrue(any('page.close()' in item for item in changes))

    def test_new_unlabelled_interactive_control_is_reported(self):
        before = ui_map.qml_entries('Item { Rectangle { color: "red" } }')
        after = ui_map.qml_entries('Item { Rectangle { color: "red" } Button { enabled: false } }')
        changes = ui_map.differences({"version": 1, "files": {"page.qml": before}},
                                     {"version": 1, "files": {"page.qml": after}})
        self.assertTrue(any('control: Button' in item for item in changes))

    def test_added_and_deleted_qml_files_are_reported(self):
        changes = ui_map.differences({"version": 1, "files": {"old.qml": []}, "catalog": {}},
                                     {"version": 1, "files": {"new.qml": []}, "catalog": {}})
        self.assertEqual(len(changes), 2)
        self.assertTrue(any("old.qml: mapped UI file removed" in item for item in changes))
        self.assertTrue(any("new.qml: UI file added" in item for item in changes))

    def test_page_binding_and_dispatch_change_are_reported(self):
        before = 'LoadQml(QUrl("qrc:/qml/Old.qml"));\ncase SettingsPage::Gpu: return {old_tab.get()};'
        after = 'LoadQml(QUrl("qrc:/qml/New.qml"));\ncase SettingsPage::Gpu: return {new_tab.get()};'
        old = ui_map.cpp_entries(before, True)
        new = ui_map.cpp_entries(after, True)
        self.assertNotEqual(old, new)
        self.assertTrue(any('New.qml' in item for item in new))
        self.assertTrue(any('new_tab.get()' in item for item in new))
        self.assertNotEqual(ui_map.cpp_entries('view->rootContext()->setContextProperty("page", a);'),
                            ui_map.cpp_entries('view->rootContext()->setContextProperty("page", b);'))
        self.assertNotEqual(ui_map.cpp_entries('qmlRegisterType<Old>("App", 1, 0, "View");'),
                            ui_map.cpp_entries('qmlRegisterType<New>("App", 1, 0, "View");'))

    def test_qml_loader_routes_are_indexed(self):
        before = ui_map.qml_entries('Loader { source: "First.qml" }')
        after = ui_map.qml_entries('Loader { source: "Second.qml" }')
        self.assertNotEqual(before, after)
        self.assertTrue(any('Second.qml' in item for item in after))
        self.assertNotEqual(ui_map.qml_entries('Loader { sourceComponent: first }'),
                            ui_map.qml_entries('Loader { sourceComponent: second }'))

    def test_category_table_detects_page_move_and_rename(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            source = root / ui_map.TABLES[0]
            source.parent.mkdir(parents=True)
            source.write_text('(defcategory "General" :pages (general ui))\n'
                              '(defgamecategory "Game" :pages (addons))\n')
            doc = root / ui_map.MAP_DOC
            doc.parent.mkdir(parents=True)
            doc.write_text('## Checked category routing\n'
                           '| Global | General | General, Ui |\n'
                           '| Per-game | Game | Addons |\n')
            self.assertEqual(ui_map.category_differences(root), [])
            source.write_text('(defcategory "General" :pages (general))\n'
                              '(defgamecategory "Game" :pages (addons ui))\n')
            self.assertTrue(ui_map.category_differences(root))
            source.write_text('(defcategory "New name" :pages (general ui))\n'
                              '(defgamecategory "Game" :pages (addons))\n')
            self.assertTrue(ui_map.category_differences(root))

    def test_category_icon_change_does_not_change_routing_inventory(self):
        with tempfile.TemporaryDirectory() as tmp:
            source = Path(tmp) / 'settings_pages.lisp'
            source.write_text('(defcategory "General" :icon "settings" :pages (general))')
            before = ui_map.lisp_entries(source)
            source.write_text('(defcategory "General" :icon "gear" :pages (general))')
            self.assertEqual(ui_map.lisp_entries(source), before)

    def test_staged_inventory_uses_index_not_worktree(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            excluded = ('GIT_DIR', 'GIT_WORK_TREE', 'GIT_INDEX_FILE', 'GIT_COMMON_DIR')
            with patch.dict(os.environ, {key: value for key, value in os.environ.items()
                                         if key not in excluded}, clear=True):
                subprocess.run(['git', 'init', '-q', str(root)], check=True)
                source = root / 'src/yuzu/qml/Example.qml'
                source.parent.mkdir(parents=True)
                source.write_text('Text { text: "staged" }')
                subprocess.run(['git', 'add', 'src/yuzu/qml/Example.qml'], cwd=root, check=True)
                source.write_text('Text { text: "unstaged" }')
                staged = ui_map.staged_files(root)
            self.assertEqual(staged['src/yuzu/qml/Example.qml'], b'Text { text: "staged" }')

    def test_partial_staging_requires_matching_staged_inventory(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            excluded = ('GIT_DIR', 'GIT_WORK_TREE', 'GIT_INDEX_FILE', 'GIT_COMMON_DIR')
            with patch.dict(os.environ, {key: value for key, value in os.environ.items()
                                         if key not in excluded}, clear=True):
                subprocess.run(['git', 'init', '-q', str(root)], check=True)
                for name, text in {
                    'src/yuzu/qml/Example.qml': 'Button { text: "Old" }',
                    ui_map.TABLES[0]: '(defcategory "General" :pages (general))\n',
                    ui_map.TABLES[1]: '(defaction "open" :text "Open")\n',
                    str(ui_map.MAP_DOC): '## Checked category routing\n'
                                         '| Global | General | General |\n',
                }.items():
                    path = root / name
                    path.parent.mkdir(parents=True, exist_ok=True)
                    path.write_text(text)
                manifest = root / ui_map.MANIFEST
                manifest.parent.mkdir(parents=True, exist_ok=True)
                initial = ui_map.inventory(root)
                manifest.write_text(json.dumps(initial))
                (root / ui_map.FILE_INDEX).write_text(ui_map.render_file_index(initial['catalog']))
                subprocess.run(['git', 'add', '.'], cwd=root, check=True)
                (root / 'src/yuzu/qml/Example.qml').write_text('Button { text: "New" }')
                with tempfile.TemporaryDirectory() as stage_tmp:
                    staged = Path(stage_tmp)
                    ui_map.materialize(ui_map.staged_files(root), staged)
                    self.assertEqual(ui_map.check(staged), [])
                subprocess.run(['git', 'add', 'src/yuzu/qml/Example.qml'], cwd=root, check=True)
                manifest.write_text(json.dumps(ui_map.inventory(root)))
                (root / ui_map.FILE_INDEX).write_text(
                    ui_map.render_file_index(ui_map.inventory(root)['catalog']))
                with tempfile.TemporaryDirectory() as stage_tmp:
                    staged = Path(stage_tmp)
                    ui_map.materialize(ui_map.staged_files(root), staged)
                    self.assertTrue(any('text: "New"' in item for item in ui_map.check(staged)))
                subprocess.run(['git', 'add', str(ui_map.MANIFEST), str(ui_map.FILE_INDEX)], cwd=root, check=True)
                with tempfile.TemporaryDirectory() as stage_tmp:
                    staged = Path(stage_tmp)
                    ui_map.materialize(ui_map.staged_files(root), staged)
                    self.assertEqual(ui_map.check(staged), [])

    def test_invalid_inventory_version_is_reported(self):
        self.assertEqual(ui_map.differences({"version": 2, "files": {}},
                                            {"version": 1, "files": {}}),
                         ["inventory has an unsupported format"])

    def test_old_expression_only_map_fails_file_inventory_guard(self):
        old = {"version": 1, "files": {"src/yuzu/qml/Example.qml": []}}
        current = {"version": 1, "files": old["files"], "catalog": {}}
        self.assertIn("UI file inventory is missing per-file summaries, keywords and related files",
                      ui_map.differences(old, current))

    def test_file_catalog_includes_unbound_files_labels_and_page_owners(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            files = {
                'src/yuzu/qml/Child.qml': 'Item { Button { text: qsTr("Open file") } }',
                'src/yuzu/qml/Page.qml': 'Item { Child {} }',
                'src/yuzu/configuration/page.cpp': 'LoadQml("qrc:/qml/Page.qml");',
                'src/yuzu/configuration/plain.cpp': 'void apply() {}',
                'src/common/settings.lisp': '(defsetting "x" :text "Use GPU" :tooltip "Choose GPU")',
            }
            for name, content in files.items():
                path = root / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text(content)
            catalog = ui_map.file_catalog(root)
            child = catalog['src/yuzu/qml/Child.qml']
            self.assertIn('Open file', child['keywords'])
            self.assertIn('Qt Quick UI component', child['summary'])
            self.assertIn('Controls: Button', child['summary'])
            self.assertIn('src/yuzu/configuration/page.cpp', child['owners'])
            self.assertIn('src/yuzu/configuration/plain.cpp', catalog)
            self.assertIn('Use GPU', catalog['src/common/settings.lisp']['keywords'])
            self.assertIn('Choose GPU', catalog['src/common/settings.lisp']['keywords'])
            self.assertIn('src/yuzu/configuration/plain.cpp', ui_map.render_file_index(catalog))

    def test_visible_text_orders_case_variants_deterministically(self):
        self.assertEqual(ui_map.visible_text('Text { text: "gpu" } Text { text: "GPU" }'),
                         ['GPU', 'gpu'])
        self.assertEqual(ui_map.visible_text('QT_TRANSLATE_NOOP("Page", "Open GPU")'),
                         ['Open GPU'])
        self.assertEqual(ui_map.visible_text('label->setText(QStringLiteral("GPU label"));'),
                         ['GPU label'])
        self.assertEqual(ui_map.visible_text('<ui><property><string>GPU &amp; CPU</string>'
                                             '</property></ui>', '.ui'), ['GPU & CPU'])
        self.assertEqual(ui_map.visible_text('(action :text "Compile" :alt-text "Compile again")'),
                         ['Compile', 'Compile again'])
        self.assertEqual(ui_map.visible_text('<RCC><qresource><file alias="open">open.png</file>'
                                             '</qresource></RCC>', '.qrc'), ['open', 'open.png'])

    def test_file_catalog_detects_a_non_text_ui_source_change(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            path = root / 'src/yuzu/qml/Example.qml'
            path.parent.mkdir(parents=True)
            path.write_text('Button { text: "Open"; color: "red" }')
            old = ui_map.file_catalog(root)
            path.write_text('Button { text: "Open"; color: "blue" }')
            new = ui_map.file_catalog(root)
            problems = ui_map.differences({'version': 1, 'files': {}, 'catalog': old},
                                          {'version': 1, 'files': {}, 'catalog': new})
            self.assertTrue(any('src/yuzu/qml/Example.qml: UI source' in p for p in problems))

    def test_missing_or_changed_generated_file_index_fails(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            entries = {
                ui_map.TABLES[0]: '(defcategory "General" :pages (general))',
                ui_map.TABLES[1]: '(defaction "open" :text "Open")',
                str(ui_map.MAP_DOC): '## Checked category routing\n| Global | General | General |\n',
                'src/yuzu/qml/Example.qml': 'Button { text: "Open" }',
            }
            for name, content in entries.items():
                path = root / name
                path.parent.mkdir(parents=True, exist_ok=True)
                path.write_text(content)
            data = ui_map.inventory(root)
            (root / ui_map.MANIFEST).parent.mkdir(parents=True, exist_ok=True)
            (root / ui_map.MANIFEST).write_text(json.dumps(data))
            self.assertTrue(any('generated per-file index is missing' in problem
                                for problem in ui_map.check(root)))
            (root / ui_map.FILE_INDEX).write_text(ui_map.render_file_index(data['catalog']))
            self.assertEqual(ui_map.check(root), [])
            (root / ui_map.FILE_INDEX).write_text('outdated')
            self.assertTrue(any('generated per-file index is missing' in problem
                                for problem in ui_map.check(root)))


if __name__ == '__main__':
    unittest.main()
