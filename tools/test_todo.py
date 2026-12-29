#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

import importlib.util
import json
import os
from pathlib import Path
import stat
import subprocess
import sys
import tempfile
import time
import unittest

SCRIPT = Path(__file__).resolve().parent / "todo.py"
SPEC = importlib.util.spec_from_file_location("todo_tool", SCRIPT)
MODULE = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(MODULE)


class TodoTestBase(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name).resolve()
        subprocess.run(["git", "init", "-q", str(self.root)], check=True)
        (self.root / "src").mkdir()
        self.old_clock = MODULE._clock
        MODULE.set_clock(lambda: "2026-12-27")

    def tearDown(self):
        MODULE.set_clock(self.old_clock)

    def module_dir(self, relative):
        path = self.root / relative
        path.mkdir(parents=True, exist_ok=True)
        return path

    def write(self, relative, data):
        path = self.root / relative
        path.parent.mkdir(parents=True, exist_ok=True)
        if isinstance(data, str):
            data = data.encode("utf-8")
        path.write_bytes(data)
        return path

    def read(self, relative):
        return (self.root / relative).read_bytes()

    def read_text(self, relative):
        return self.read(relative).decode("utf-8")

    def cli(self, *arguments, check=False, env=None):
        environment = dict(os.environ)
        environment["EGLANTINE_TODO_TODAY"] = "2026-12-27"
        if env:
            environment.update(env)
        result = subprocess.run(
            [sys.executable, "-I", str(SCRIPT), *arguments],
            cwd=str(self.root), capture_output=True, text=True, env=environment)
        if check and result.returncode != 0:
            self.fail(f"cli failed: {result.returncode}\n{result.stdout}\n{result.stderr}")
        return result

    def state_path(self):
        return self.root / ".git" / "eglantine-todo" / "state.json"

    def backup_dir(self):
        return self.root / ".git" / "eglantine-todo" / "backup"


class PreservationTest(TodoTestBase):
    def test_messy_root_preserves_root_only_lines_byte_for_byte(self):
        original = (
            b"(A) 2026-12-01 Existing A +P @C\r\n"
            b"\r\n"
            b"xylophone lesson\r\n"
            b"(B) 2026-12-02 Dup line\r\n"
            b"(B) 2026-12-02 Dup line\r\n"
            b"\n"
            b"Plain no priority no newline")
        self.write("todo.txt", original)
        self.module_dir("src/mod")
        MODULE.command_add(self.root, "src/mod", "New item", priority="A")
        expected = (
            b"(A) 2026-12-01 Existing A +P @C\r\n"
            b"(A) 2026-12-27 New item id:mod-1 mod:src/mod\r\n"
            b"\r\n"
            b"xylophone lesson\r\n"
            b"(B) 2026-12-02 Dup line\r\n"
            b"(B) 2026-12-02 Dup line\r\n"
            b"\n"
            b"Plain no priority no newline")
        self.assertEqual(self.read("todo.txt"), expected)

    def test_messy_root_preserved_when_updating_mirror_in_place(self):
        self.module_dir("src/mod")
        MODULE.command_add(self.root, "src/mod", "First", priority="A")
        messy_prefix = b"root line one\r\n\r\nxylophone\r\n"
        messy_suffix = b"x not done either\r\nlast no newline"
        root_before = self.read_text("todo.txt")
        self.write("todo.txt", messy_prefix + root_before.encode("utf-8") + messy_suffix)
        module_path = self.root / "src" / "mod" / "todo.txt"
        module_text = module_path.read_text(encoding="utf-8")
        module_path.write_text(module_text.replace("First", "Changed"), encoding="utf-8")
        report = MODULE.sync_command(self.root)
        self.assertEqual(report.conflicts, {})
        root_after = self.read("todo.txt")
        expected_mirror = b"(A) 2026-12-27 Changed id:mod-1 mod:src/mod\n"
        self.assertEqual(
            root_after,
            messy_prefix + expected_mirror + messy_suffix)
        self.assertNotIn(b"\n", root_after[-1:])

    def test_new_mirror_goes_after_last_open_line_of_same_priority(self):
        self.module_dir("src/a")
        self.module_dir("src/b")
        self.module_dir("src/c")
        MODULE.command_add(self.root, "src/a", "A one", priority="A")
        MODULE.command_add(self.root, "src/b", "B one", priority="B")
        MODULE.command_add(self.root, "src/c", "C one", priority="C")
        MODULE.command_add(self.root, "src/a", "A two", priority="A")
        lines = self.read_text("todo.txt").splitlines()
        self.assertTrue(lines[0].endswith("A one id:a-1 mod:src/a"))
        self.assertTrue(lines[1].endswith("A two id:a-2 mod:src/a"))
        self.assertTrue(lines[2].endswith("B one id:b-1 mod:src/b"))
        self.assertTrue(lines[3].endswith("C one id:c-1 mod:src/c"))
        MODULE.command_add(self.root, "src/b", "None one")
        lines = self.read_text("todo.txt").splitlines()
        self.assertTrue(lines[-1].endswith("None one id:b-2 mod:src/b"))


class SyncTest(TodoTestBase):
    def test_both_directions_and_priority_done_travel(self):
        self.module_dir("src/mod")
        MODULE.command_add(self.root, "src/mod", "Task one", priority="B")
        module_path = "src/mod/todo.txt"
        self.write(module_path, self.read_text(module_path).replace("Task one", "Task one edited"))
        report = MODULE.sync_command(self.root)
        self.assertEqual(report.conflicts, {})
        self.assertIn("Task one edited", self.read_text("todo.txt"))
        root_text = self.read_text("todo.txt").replace("(B)", "(A)", 1)
        self.write("todo.txt", root_text)
        report = MODULE.sync_command(self.root)
        self.assertEqual(report.conflicts, {})
        self.assertTrue(self.read_text(module_path).startswith("(A) "))
        module_text = self.read_text(module_path).replace("Task one edited", "Task done")
        module_text = "x 2026-12-20 2026-12-27 " + module_text.split(" 2026-12-27 ", 1)[1]
        module_text = module_text.replace(" id:mod-1", " id:mod-1 pri:A")
        self.write(module_path, module_text)
        report = MODULE.sync_command(self.root)
        self.assertEqual(report.conflicts, {})
        self.assertTrue(self.read_text("todo.txt").startswith("x 2026-12-20 2026-12-27 "))
        root_text = self.read_text("todo.txt")
        self.assertIn("pri:A", root_text)
        root_undone = root_text.replace("x 2026-12-20 ", "").replace(" pri:A", "")
        root_undone = "(A) " + root_undone
        self.write("todo.txt", root_undone)
        report = MODULE.sync_command(self.root)
        self.assertEqual(report.conflicts, {})
        self.assertTrue(self.read_text(module_path).startswith("(A) "))

    def test_conflict_writes_nothing_for_item_names_both_and_exits_one(self):
        self.module_dir("src/mod")
        MODULE.command_add(self.root, "src/mod", "Base", priority="A")
        module_path = self.root / "src" / "mod" / "todo.txt"
        module_line = "(A) 2026-12-27 Module change id:mod-1\n"
        root_line = "(A) 2026-12-27 Root change id:mod-1 mod:src/mod\n"
        module_path.write_text(module_line, encoding="utf-8")
        self.write("todo.txt", root_line)
        result = self.cli("sync")
        self.assertEqual(result.returncode, 1)
        combined = result.stdout + result.stderr
        self.assertIn("mod-1", combined)
        self.assertIn("Module change", combined)
        self.assertIn("Root change", combined)
        self.assertEqual(module_path.read_text(encoding="utf-8"), module_line)
        self.assertEqual(self.read_text("todo.txt"), root_line)
        check = self.cli("check")
        self.assertEqual(check.returncode, 1)
        self.assertIn("mod-1", check.stdout + check.stderr)

    def test_same_change_both_sides_is_fine_and_first_sync_conflicts_differing_items(self):
        self.module_dir("src/mod")
        self.write("todo.txt", "(A) 2026-12-27 Same id:mod-1 mod:src/mod\n")
        self.write("src/mod/todo.txt", "(A) 2026-12-27 Same id:mod-1\n")
        first = MODULE.sync_command(self.root)
        self.assertEqual(first.conflicts, {})
        self.write("todo.txt", "(A) 2026-12-27 New text id:mod-1 mod:src/mod\n")
        self.write("src/mod/todo.txt", "(A) 2026-12-27 New text id:mod-1\n")
        second = MODULE.sync_command(self.root)
        self.assertEqual(second.conflicts, {})
        first_sync_root = "(B) 2026-12-27 One id:mod-1 mod:src/mod\n"
        first_sync_module = "(B) 2026-12-27 Two id:mod-1\n"
        self.write("todo.txt", first_sync_root)
        self.write("src/mod/todo.txt", first_sync_module)
        self.state_path().unlink()
        conflict = MODULE.sync_command(self.root)
        self.assertIn("mod-1", conflict.conflicts)
        self.assertEqual(self.read_text("todo.txt"), first_sync_root)
        self.assertEqual(self.read_text("src/mod/todo.txt"), first_sync_module)

    def test_new_hand_lines_get_ids_and_mirrors(self):
        self.module_dir("src/mod")
        self.write("src/mod/todo.txt", "(C) 2026-12-21 Hand module line\n")
        report = MODULE.sync_command(self.root)
        self.assertEqual(report.conflicts, {})
        module_line = self.read_text("src/mod/todo.txt")
        self.assertEqual(module_line, "(C) 2026-12-21 Hand module line id:mod-1\n")
        self.assertEqual(self.read_text("todo.txt"),
                         "(C) 2026-12-21 Hand module line id:mod-1 mod:src/mod\n")
        self.write("todo.txt", self.read_text("todo.txt") +
                   "(B) 2026-12-20 Hand root line mod:src/mod\n")
        report = MODULE.sync_command(self.root)
        self.assertEqual(report.conflicts, {})
        self.assertIn("Hand root line id:mod-2 mod:src/mod", self.read_text("todo.txt"))
        self.assertIn("Hand root line id:mod-2\n", self.read_text("src/mod/todo.txt"))
        self.assertEqual(MODULE.check_repo(self.root), [])

    def test_new_root_mod_line_missing_directory_errors(self):
        self.write("todo.txt", "(A) 2026-12-27 Orphan mod:src/missing\n")
        before = self.read("todo.txt")
        with self.assertRaises(MODULE.TodoError):
            MODULE.sync_command(self.root)
        self.assertEqual(self.read("todo.txt"), before)
        self.assertFalse((self.root / "src" / "missing").exists())

    def test_removed_side_is_reported_and_kept_not_deleted(self):
        self.module_dir("src/mod")
        MODULE.command_add(self.root, "src/mod", "Keep me", priority="A")
        module_line = self.read_text("src/mod/todo.txt")
        self.write("todo.txt", "")
        report = MODULE.sync_command(self.root)
        self.assertTrue(any("removed from root, still in module" in message
                            and "mod-1" in message for message in report.missing))
        self.assertEqual(self.read_text("src/mod/todo.txt"), module_line)
        self.assertEqual(self.read_text("todo.txt"), "")
        MODULE.sync_command(self.root)
        self.write("todo.txt", module_line.replace(" id:mod-1", "") +
                   " id:mod-1 mod:src/mod\n")
        MODULE.sync_command(self.root)
        shutil_remove = self.root / "src" / "mod" / "todo.txt"
        shutil_remove.write_text("", encoding="utf-8")
        report = MODULE.sync_command(self.root)
        self.assertTrue(any("removed from module, still in root" in message
                            for message in report.missing))
        self.assertIn("Keep me", self.read_text("todo.txt"))

    def test_remove_deletes_both_and_only_remove_does(self):
        self.module_dir("src/mod")
        MODULE.command_add(self.root, "src/mod", "Delete me", priority="A")
        MODULE.command_remove(self.root, "mod-1")
        self.assertEqual(self.read_text("todo.txt"), "")
        self.assertEqual(self.read_text("src/mod/todo.txt"), "")
        state = json.loads(self.state_path().read_text(encoding="utf-8"))
        self.assertTrue(state["items"]["mod-1"]["removed"])
        self.assertEqual(MODULE.check_repo(self.root), [])

    def test_mutating_command_syncs_first_and_refuses_only_conflicted_item(self):
        self.module_dir("src/mod")
        MODULE.command_add(self.root, "src/mod", "First item", priority="A")
        MODULE.command_add(self.root, "src/mod", "Second item", priority="B")
        module_path = self.root / "src" / "mod" / "todo.txt"
        lines = module_path.read_text(encoding="utf-8").splitlines()
        module_path.write_text("\n".join([
            lines[0].replace("First item", "Conflict module"),
            lines[1],
        ]) + "\n", encoding="utf-8")
        root_path = self.root / "todo.txt"
        root_lines = root_path.read_text(encoding="utf-8").splitlines()
        root_path.write_text("\n".join([
            root_lines[0].replace("First item", "Conflict root"),
            root_lines[1],
        ]) + "\n", encoding="utf-8")
        MODULE.command_done(self.root, "mod-2")
        self.assertIn("x 2026-12-27", self.read_text("todo.txt"))
        self.assertIn("Conflict module", module_path.read_text(encoding="utf-8"))
        self.assertIn("Conflict root", root_path.read_text(encoding="utf-8"))
        before = (module_path.read_bytes(), root_path.read_bytes())
        with self.assertRaises(MODULE.TodoError):
            MODULE.command_done(self.root, "mod-1")
        self.assertEqual((module_path.read_bytes(), root_path.read_bytes()), before)

    def test_invalid_utf8_refuses_all_writes(self):
        self.module_dir("src/mod")
        original = b"(A) 2026-12-27 Bad \xff\xfe\n"
        self.write("todo.txt", original)
        with self.assertRaises(MODULE.TodoError):
            MODULE.command_add(self.root, "src/mod", "New")
        self.assertEqual(self.read("todo.txt"), original)
        self.assertFalse((self.root / "src" / "mod" / "todo.txt").exists())
        self.assertTrue(MODULE.check_repo(self.root))


class CommandTest(TodoTestBase):
    def test_add_accepts_file_path_module_and_priority_projects_contexts(self):
        source = self.write("src/mod/source.cpp", "int main() {}\n")
        identifier = MODULE.command_add(
            self.root, str(source), "Fix thing", priority="B",
            projects=["Game"], contexts=["@ctx"])
        self.assertEqual(identifier, "mod-1")
        self.assertEqual(
            self.read_text("src/mod/todo.txt"),
            "(B) 2026-12-27 Fix thing +Game @ctx id:mod-1\n")
        self.assertEqual(
            self.read_text("todo.txt"),
            "(B) 2026-12-27 Fix thing +Game @ctx id:mod-1 mod:src/mod\n")

    def test_done_reopen_keeps_priority_as_pri_and_dates_use_clock(self):
        self.module_dir("src/mod")
        MODULE.set_clock(lambda: "2026-01-02")
        MODULE.command_add(self.root, "src/mod", "Task", priority="A")
        MODULE.set_clock(lambda: "2026-03-04")
        done_line = MODULE.command_done(self.root, "mod-1")
        self.assertEqual(
            done_line,
            "x 2026-03-04 2026-01-02 Task id:mod-1 pri:A")
        self.assertEqual(
            self.read_text("src/mod/todo.txt"),
            "x 2026-03-04 2026-01-02 Task id:mod-1 pri:A\n")
        self.assertEqual(
            self.read_text("todo.txt"),
            "x 2026-03-04 2026-01-02 Task id:mod-1 pri:A mod:src/mod\n")
        reopened = MODULE.command_reopen(self.root, "mod-1")
        self.assertEqual(reopened, "(A) 2026-01-02 Task id:mod-1")
        self.assertNotIn("pri:", self.read_text("src/mod/todo.txt"))

    def test_done_without_priority_works(self):
        self.module_dir("src/mod")
        MODULE.command_add(self.root, "src/mod", "Plain")
        done_line = MODULE.command_done(self.root, "mod-1")
        self.assertEqual(done_line, "x 2026-12-27 2026-12-27 Plain id:mod-1")
        MODULE.command_reopen(self.root, "mod-1")
        self.assertEqual(self.read_text("src/mod/todo.txt"),
                         "2026-12-27 Plain id:mod-1\n")

    def test_edit_and_move_keep_id(self):
        self.module_dir("src/one")
        self.module_dir("src/two")
        MODULE.command_add(self.root, "src/one", "First", priority="A")
        edited = MODULE.command_edit(self.root, "one-1", "Edited text +P")
        self.assertEqual(edited, "(A) 2026-12-27 Edited text +P id:one-1")
        moved = MODULE.command_move(self.root, "one-1", "src/two")
        self.assertIn("id:one-1", moved)
        self.assertEqual(self.read_text("src/one/todo.txt"), "")
        self.assertEqual(
            self.read_text("src/two/todo.txt"),
            "(A) 2026-12-27 Edited text +P id:one-1\n")
        self.assertEqual(
            self.read_text("todo.txt"),
            "(A) 2026-12-27 Edited text +P id:one-1 mod:src/two\n")
        MODULE.command_move(self.root, "one-1", "root")
        self.assertEqual(
            self.read_text("src/two/todo.txt"), "")
        self.assertEqual(
            self.read_text("todo.txt"),
            "(A) 2026-12-27 Edited text +P id:one-1\n")
        MODULE.command_move(self.root, "one-1", "src/one")
        self.assertIn("mod:src/one", self.read_text("todo.txt"))
        self.assertEqual(MODULE.check_repo(self.root), [])

    def test_assign_keeps_wording_and_adds_id_and_mod(self):
        self.module_dir("src/mod")
        original = "(B) 2026-12-01 Fix the  weird   spacing +Proj @ctx"
        self.write("todo.txt", original + "\n")
        identifier = MODULE.command_assign(self.root, original, "src/mod")
        self.assertEqual(identifier, "mod-1")
        module_line = self.read_text("src/mod/todo.txt")
        root_line = self.read_text("todo.txt")
        self.assertEqual(module_line, original + " id:mod-1\n")
        self.assertEqual(root_line, original + " id:mod-1 mod:src/mod\n")
        self.assertTrue(module_line.startswith(original))
        self.assertTrue(root_line.startswith(original))
        self.assertEqual(MODULE.sync_command(self.root).conflicts, {})

    def test_ids_never_reused_across_remove_done_state_and_same_basename(self):
        self.module_dir("src/a/mod")
        self.module_dir("src/b/mod")
        self.assertEqual(MODULE.command_add(self.root, "src/a/mod", "One"), "mod-1")
        MODULE.command_remove(self.root, "mod-1")
        self.assertEqual(MODULE.command_add(self.root, "src/a/mod", "Two"), "mod-2")
        MODULE.command_done(self.root, "mod-2")
        self.assertEqual(MODULE.command_add(self.root, "src/a/mod", "Three"), "mod-3")
        self.assertEqual(MODULE.command_add(self.root, "src/b/mod", "Four"), "mod-4")
        self.write("src/b/mod/hand.txt", "not todo")
        self.write("src/b/mod/todo.txt",
                   self.read_text("src/b/mod/todo.txt") + "2026-12-27 Five id:mod-5\n")
        self.assertEqual(MODULE.command_add(self.root, "src/a/mod", "Six"), "mod-6")
        state = json.loads(self.state_path().read_text(encoding="utf-8"))
        self.assertIn("mod-1", state["items"])
        self.assertTrue(state["items"]["mod-1"]["removed"])

    def test_tags_a_todo_app_adds_after_mod_reach_the_module_file(self):
        self.module_dir("src/a")
        identifier = MODULE.command_add(self.root, "src/a", "Fix it", "A")
        line = self.read_text("todo.txt").rstrip("\n")
        self.write("todo.txt", "x 2026-12-28 " + line.removeprefix("(A) ")
                   + " pri:A status:done\n")
        self.assertEqual(self.cli("sync").returncode, 0)
        self.assertEqual(self.cli("sync").returncode, 0)
        self.assertEqual(self.cli("check").stdout, "")
        expected = f"x 2026-12-28 2026-12-27 Fix it id:{identifier} pri:A status:done"
        self.assertEqual(self.read_text("src/a/todo.txt"), expected + "\n")
        self.assertEqual(self.read_text("todo.txt"), expected + " mod:src/a\n")

    def test_prose_mod_colon_is_not_a_module(self):
        self.module_dir("src/a")
        self.write("todo.txt", "Fix the mod: loader crash\n")
        MODULE.command_add(self.root, "src/a", "Other")
        self.assertEqual(self.cli("sync").returncode, 0)
        self.assertTrue(self.read_text("todo.txt").startswith("Fix the mod: loader crash\n"))

    def test_module_path_with_spaces(self):
        self.module_dir("src/with space/my mod")
        identifier = MODULE.command_add(self.root, "src/with space/my mod", "Spaced",
                                        priority="A")
        self.assertEqual(identifier, "my-mod-1")
        self.assertEqual(
            self.read_text("todo.txt"),
            "(A) 2026-12-27 Spaced id:my-mod-1 mod:src/with space/my mod\n")
        self.assertEqual(MODULE.check_repo(self.root), [])
        report = MODULE.sync_command(self.root)
        self.assertEqual(report.conflicts, {})
        MODULE.command_done(self.root, "my-mod-1")
        self.assertIn("pri:A mod:src/with space/my mod", self.read_text("todo.txt"))
        items = MODULE.find_for(self.root, self.root / "src/with space/my mod/file.cpp")
        self.assertEqual(items, [])


class CheckAndListTest(TodoTestBase):
    def test_check_reports_duplicates_unsynced_missing_dir_and_conflict(self):
        self.module_dir("src/mod")
        self.write("todo.txt",
                   "(A) 2026-12-27 One id:mod-1 mod:src/mod\n"
                   "(A) 2026-12-27 Dup id:mod-1 mod:src/mod\n"
                   "(A) 2026-12-27 Orphan mod:src/nope\n")
        self.write("src/mod/todo.txt",
                   "(A) 2026-12-27 One id:mod-1\n"
                   "(A) 2026-12-27 Uns id:mod-9\n")
        problems = "\n".join(MODULE.check_repo(self.root))
        self.assertIn("duplicate id: mod-1", problems)
        self.assertIn("missing directory", problems)
        self.assertIn("unsynced", problems)

    def test_check_reports_conflict_and_unsynced_after_edit(self):
        self.module_dir("src/mod")
        MODULE.command_add(self.root, "src/mod", "Task", priority="A")
        self.assertEqual(MODULE.check_repo(self.root), [])
        module_path = self.root / "src" / "mod" / "todo.txt"
        module_path.write_text("(A) 2026-12-27 Changed id:mod-1\n", encoding="utf-8")
        problems = "\n".join(MODULE.check_repo(self.root))
        self.assertIn("unsynced", problems)
        self.assertIn("mod-1", problems)
        self.write("todo.txt", "(A) 2026-12-27 Other id:mod-1 mod:src/mod\n")
        problems = "\n".join(MODULE.check_repo(self.root))
        self.assertIn("conflict: mod-1", problems)

    def test_list_filters_and_json(self):
        self.module_dir("src/a")
        self.module_dir("src/b")
        MODULE.command_add(self.root, "src/a", "A high", priority="A")
        MODULE.command_add(self.root, "src/a", "A low", priority="C")
        MODULE.command_add(self.root, "src/b", "B high", priority="A")
        MODULE.command_done(self.root, "a-2")
        all_records = MODULE.list_items(self.root)
        self.assertEqual([record["line"] for record in all_records],
                         ["(A) 2026-12-27 A high id:a-1",
                          "(A) 2026-12-27 B high id:b-1"])
        with_done = MODULE.list_items(self.root, include_all=True)
        self.assertEqual(len(with_done), 3)
        priority = MODULE.list_items(self.root, priority_filter="A")
        self.assertEqual(len(priority), 2)
        by_module = MODULE.list_items(self.root, module_filter="src/a")
        self.assertEqual([record["id"] for record in by_module], ["a-1"])
        result = self.cli("list", "--all", "--json", check=True)
        data = json.loads(result.stdout)
        self.assertEqual(len(data), 3)
        self.assertEqual({record["id"] for record in data}, {"a-1", "a-2", "b-1"})
        self.assertIn("module", data[0])
        self.assertIn("done", data[0])

    def test_list_root_only_lines(self):
        self.module_dir("src/mod")
        MODULE.command_add(self.root, "root", "Root only", priority="B")
        MODULE.command_add(self.root, "src/mod", "Module item", priority="A")
        root_records = MODULE.list_items(self.root, module_filter="root")
        self.assertEqual([record["line"] for record in root_records],
                         ["(B) 2026-12-27 Root only"])
        all_lines = [record["line"] for record in MODULE.list_items(self.root)]
        self.assertIn("(B) 2026-12-27 Root only", all_lines)

    def test_for_nearest_and_below_priority_order_and_json(self):
        self.module_dir("src/a")
        self.module_dir("src/a/sub")
        self.module_dir("src/b")
        MODULE.command_add(self.root, "src/a", "A C", priority="C")
        MODULE.command_add(self.root, "src/a", "A A", priority="A")
        MODULE.command_add(self.root, "src/a/sub", "Sub B", priority="B")
        MODULE.command_add(self.root, "src/b", "B A", priority="A")
        MODULE.command_done(self.root, "a-1")
        file_items = MODULE.find_for(self.root, self.root / "src" / "a" / "deep" / "file.cpp")
        self.assertEqual([line.split(" id:")[0] for line in file_items],
                         ["(A) 2026-12-27 A A"])
        directory_items = MODULE.find_for(self.root, self.root / "src" / "a")
        self.assertEqual([line.split(" id:")[0] for line in directory_items],
                         ["(A) 2026-12-27 A A", "(B) 2026-12-27 Sub B"])
        result = self.cli("for", "src/a", "--json", check=True)
        records = json.loads(result.stdout)
        self.assertEqual([record["priority"] for record in records], ["A", "B"])
        nothing = self.cli("for", "src/none/file.cpp", check=True)
        self.assertEqual(nothing.stdout, "")

    def test_for_file_path_uses_nearest_only_not_subdirectories(self):
        self.module_dir("src/a")
        self.module_dir("src/a/sub")
        MODULE.command_add(self.root, "src/a", "Top", priority="A")
        MODULE.command_add(self.root, "src/a/sub", "Sub", priority="A")
        items = MODULE.find_for(self.root, self.root / "src" / "a" / "file.cpp")
        self.assertEqual(len(items), 1)
        self.assertIn("Top", items[0])

    def test_for_returned_by_find_for_in_hook_time(self):
        self.module_dir("src/a")
        MODULE.command_add(self.root, "src/a", "One", priority="A")
        start = time.perf_counter()
        for _ in range(50):
            items = MODULE.find_for(self.root, self.root / "src" / "a" / "file.cpp")
        elapsed = time.perf_counter() - start
        self.assertEqual(len(items), 1)
        self.assertLess(elapsed, 0.5)


class RobustnessTest(TodoTestBase):
    def test_backups_created_and_only_newest_thirty_kept(self):
        self.module_dir("src/mod")
        self.write("todo.txt", "(A) 2026-12-27 Original\n")
        MODULE.command_add(self.root, "src/mod", "First", priority="A")
        backups = sorted(self.backup_dir().glob("todo.txt.*.bak"))
        self.assertEqual(len(backups), 1)
        self.assertEqual(backups[0].read_bytes(), b"(A) 2026-12-27 Original\n")
        for index in range(35):
            MODULE.command_add(self.root, "src/mod", f"Item {index}", priority="B")
        backups = list(self.backup_dir().glob("todo.txt.*.bak"))
        self.assertEqual(len(backups), 30)

    def test_file_mode_preserved(self):
        self.module_dir("src/mod")
        root_path = self.write("todo.txt", "")
        os.chmod(root_path, 0o640)
        MODULE.command_add(self.root, "src/mod", "One", priority="A")
        module_path = self.root / "src" / "mod" / "todo.txt"
        os.chmod(module_path, 0o600)
        MODULE.command_done(self.root, "mod-1")
        self.assertEqual(stat.S_IMODE(root_path.stat().st_mode), 0o640)
        self.assertEqual(stat.S_IMODE(module_path.stat().st_mode), 0o600)

    def test_file_changed_mid_write_retries_and_keeps_external_edit(self):
        self.module_dir("src/mod")
        self.write("todo.txt", "(A) 2026-12-27 Existing\n")
        original_backup = MODULE.create_backup
        changed = {"done": False}

        def racing_backup(path, root, backup_dir):
            original_backup(path, root, backup_dir)
            if not changed["done"] and Path(path).name == "todo.txt" and Path(path).parent == self.root:
                changed["done"] = True
                with open(self.root / "todo.txt", "ab") as handle:
                    handle.write(b"(C) 2026-12-27 External edit\n")

        MODULE.create_backup = racing_backup
        try:
            MODULE.command_add(self.root, "src/mod", "Added", priority="A")
        finally:
            MODULE.create_backup = original_backup
        text = self.read_text("todo.txt")
        self.assertIn("External edit", text)
        self.assertIn("Added id:mod-1 mod:src/mod", text)
        self.assertEqual(MODULE.check_repo(self.root), [])

    def test_file_changed_on_every_attempt_stops(self):
        self.module_dir("src/mod")
        self.write("todo.txt", "(A) 2026-12-27 Existing\n")
        original_backup = MODULE.create_backup
        counter = {"value": 0}

        def racing_backup(path, root, backup_dir):
            original_backup(path, root, backup_dir)
            if Path(path).parent == self.root:
                counter["value"] += 1
                with open(self.root / "todo.txt", "ab") as handle:
                    handle.write(f"(C) 2026-12-27 Race {counter['value']}\n".encode())

        MODULE.create_backup = racing_backup
        try:
            with self.assertRaises(MODULE.TodoError):
                MODULE.command_add(self.root, "src/mod", "Never added", priority="A")
        finally:
            MODULE.create_backup = original_backup
        self.assertNotIn("Never added", self.read_text("todo.txt"))
        self.assertFalse((self.root / "src" / "mod" / "todo.txt").exists())

    def test_concurrent_cli_adds_are_all_kept(self):
        self.module_dir("src/mod")
        processes = []
        for index in range(8):
            environment = dict(os.environ)
            environment["EGLANTINE_TODO_TODAY"] = "2026-12-27"
            processes.append(subprocess.Popen(
                [sys.executable, "-I", str(SCRIPT), "add", "--module", "src/mod",
                 f"Concurrent {index}"],
                cwd=str(self.root), stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                text=True, env=environment))
        for process in processes:
            output, error = process.communicate(timeout=60)
            self.assertEqual(process.returncode, 0, output + error)
        module_lines = self.read_text("src/mod/todo.txt").splitlines()
        root_lines = self.read_text("todo.txt").splitlines()
        self.assertEqual(len(module_lines), 8)
        self.assertEqual(len(root_lines), 8)
        ids = sorted(line.split(" id:")[1].split()[0] for line in module_lines)
        self.assertEqual(ids, [f"mod-{index}" for index in range(1, 9)])
        self.assertEqual(MODULE.check_repo(self.root), [])

    def test_module_discovery_ignores_excluded_trees_and_gitignore(self):
        self.module_dir("src/mod")
        self.module_dir("externals/mod")
        self.module_dir("build-debug/mod")
        self.module_dir(".cache/mod")
        self.module_dir("node_modules/mod")
        self.module_dir("other/mod")
        for relative in ("src/mod", "externals/mod", "build-debug/mod",
                         ".cache/mod", "node_modules/mod", "other/mod"):
            self.write(f"{relative}/todo.txt", "(A) 2026-12-27 Hidden\n")
        self.write(".gitignore", "**/todo.txt\n")
        self.write("src/mod/todo.txt", "(A) 2026-12-27 Visible\n")
        dirs = [path.relative_to(self.root).as_posix()
                for path in MODULE.discover_module_dirs(self.root)]
        self.assertEqual(dirs, ["src/mod"])

    def test_cli_sync_and_add_end_to_end(self):
        self.module_dir("src/mod")
        added = self.cli("add", "--module", "src/mod", "--priority", "A", "From CLI",
                         check=True)
        self.assertEqual(added.stdout.strip(), "mod-1")
        listed = self.cli("list", check=True)
        self.assertEqual(listed.stdout.strip(),
                         "(A) 2026-12-27 From CLI id:mod-1")
        self.assertEqual(self.cli("check", check=True).stdout, "")
        self.write("src/mod/todo.txt", "(A) 2026-12-27 Edited from CLI id:mod-1\n")
        self.assertEqual(self.cli("check").returncode, 1)
        self.cli("sync", check=True)
        self.assertEqual(self.cli("check", check=True).stdout, "")
        self.assertIn("Edited from CLI", self.read_text("todo.txt"))



class TodoModulesBase(TodoTestBase):
    def setUp(self):
        super().setUp()
        for relative in ("src/gpu", "src/gpu/texture_cache", "src/audio", "src/common",
                         "tools", "docs"):
            self.module_dir(relative)
        self.write("tools/modules.json", json.dumps([
            {"name": "gpu", "title": "GPU stuff", "home": "src/gpu",
             "paths": ["src/gpu", "src/tests/gpu"]},
            {"name": "audio", "title": "Audio stuff", "home": "src/audio",
             "paths": ["src/audio"]},
            {"name": "tools", "title": "Tooling", "home": "tools", "paths": ["tools"]},
        ], indent=2) + "\n")


class TodoModulesAddTest(TodoModulesBase):
    def test_add_accepts_module_name_and_path_with_auto_at(self):
        self.write("src/gpu/texture_cache/file.cpp", "x\n")
        first = MODULE.command_add(self.root, "gpu", "By name", priority="A")
        self.assertEqual(first, "gpu-1")
        self.assertEqual(
            self.read_text("src/gpu/todo.txt"),
            "(A) 2026-12-27 By name id:gpu-1\n")
        second = MODULE.command_add(self.root, "src/gpu/texture_cache/file.cpp",
                                    "By file", priority="B")
        self.assertEqual(second, "gpu-2")
        self.assertEqual(
            self.read_text("src/gpu/todo.txt").splitlines()[1],
            "(B) 2026-12-27 By file at:src/gpu/texture_cache/file.cpp id:gpu-2")
        third = MODULE.command_add(self.root, "src/gpu/texture_cache", "By folder")
        self.assertEqual(third, "gpu-3")
        self.assertIn("at:src/gpu/texture_cache ", self.read_text("src/gpu/todo.txt"))

    def test_add_explicit_at_is_repeatable_and_deduplicated(self):
        self.write("src/gpu/a.cpp", "")
        self.write("src/gpu/b.cpp", "")
        identifier = MODULE.command_add(
            self.root, "gpu", "Many", priority="A",
            at_paths=["src/gpu/a.cpp", "src/gpu/b.cpp", "src/gpu/a.cpp"])
        self.assertEqual(identifier, "gpu-1")
        line = self.read_text("src/gpu/todo.txt")
        self.assertIn("at:src/gpu/a.cpp at:src/gpu/b.cpp", line)
        self.assertEqual(line.count("at:src/gpu/a.cpp"), 1)
        cli = self.cli("add", "--module", "gpu", "--priority", "B",
                       "--at", "src/gpu/a.cpp", "--at", "src/gpu/b.cpp", "From CLI",
                       check=True)
        self.assertEqual(cli.stdout.strip(), "gpu-2")
        self.assertIn("From CLI at:src/gpu/a.cpp at:src/gpu/b.cpp id:gpu-2",
                      self.read_text("src/gpu/todo.txt"))

    def test_add_path_outside_modules_goes_root_only_with_root_id_and_at(self):
        self.write("src/common/other.cpp", "")
        identifier = MODULE.command_add(self.root, "src/common/other.cpp", "Root path",
                                        priority="A")
        self.assertEqual(identifier, "root-1")
        self.assertEqual(
            self.read_text("todo.txt"),
            "(A) 2026-12-27 Root path at:src/common/other.cpp id:root-1\n")
        self.assertFalse((self.root / "src/common/todo.txt").exists())
        self.assertEqual(self.cli("check", check=True).stdout, "")

    def test_existing_root_lines_without_ids_stay_byte_for_byte(self):
        original = b"Plain root line\r\n\r\n(A) 2026-12-27 Keep  me\n"
        self.write("todo.txt", original)
        MODULE.command_add(self.root, "root", "Root item", priority="B")
        data = self.read("todo.txt")
        self.assertIn(original, data)
        self.assertIn(b"(B) 2026-12-27 Root item id:root-1\r\n", data)


class TodoModulesCommandTest(TodoModulesBase):
    def test_move_assign_accept_module_name_or_path(self):
        self.write("src/audio/audio.cpp", "")
        identifier = MODULE.command_add(self.root, "gpu", "Mover", priority="A")
        self.assertEqual(identifier, "gpu-1")
        MODULE.command_move(self.root, "gpu-1", "audio")
        self.assertEqual(self.read_text("src/gpu/todo.txt"), "")
        self.assertIn("id:gpu-1\n", self.read_text("src/audio/todo.txt"))
        self.assertIn("mod:src/audio", self.read_text("todo.txt"))
        MODULE.command_move(self.root, "gpu-1", "src/gpu/texture_cache")
        self.assertIn("mod:src/gpu", self.read_text("todo.txt"))
        self.assertEqual(self.read_text("src/audio/todo.txt"), "")
        self.write("todo.txt", "(A) 2026-12-27 Hand root +P\n")
        assigned = MODULE.command_assign(
            self.root, "(A) 2026-12-27 Hand root +P", "src/audio/audio.cpp")
        self.assertEqual(assigned, "audio-1")
        self.assertIn("mod:src/audio", self.read_text("todo.txt"))
        self.assertIn("id:audio-1", self.read_text("src/audio/todo.txt"))

    def test_at_command_replaces_tags_and_checks_existence(self):
        self.write("src/gpu/a.cpp", "")
        self.write("src/gpu/b.cpp", "")
        identifier = MODULE.command_add(self.root, "gpu", "Tagged", priority="A",
                                        at_paths=["src/gpu/a.cpp"])
        updated = MODULE.command_at(self.root, identifier, ["src/gpu/b.cpp"])
        self.assertEqual(
            updated, "(A) 2026-12-27 Tagged at:src/gpu/b.cpp id:gpu-1")
        self.assertNotIn("at:src/gpu/a.cpp", self.read_text("src/gpu/todo.txt"))
        self.assertIn("at:src/gpu/b.cpp id:gpu-1 mod:src/gpu", self.read_text("todo.txt"))
        before = (self.read("src/gpu/todo.txt"), self.read("todo.txt"))
        with self.assertRaises(MODULE.TodoError):
            MODULE.command_at(self.root, identifier, ["src/gpu/missing.cpp"])
        self.assertEqual((self.read("src/gpu/todo.txt"), self.read("todo.txt")), before)
        result = self.cli("at", identifier, "src/gpu/a.cpp", "src/gpu/b.cpp", check=True)
        self.assertIn("at:src/gpu/a.cpp at:src/gpu/b.cpp", result.stdout)
        self.assertEqual(self.read_text("src/gpu/todo.txt").count("at:"), 2)

    def test_edit_keeps_existing_at_tags_unless_new_text_has_some(self):
        self.write("src/gpu/a.cpp", "")
        self.write("src/gpu/b.cpp", "")
        identifier = MODULE.command_add(self.root, "gpu", "Old", at_paths=["src/gpu/a.cpp"])
        edited = MODULE.command_edit(self.root, identifier, "New wording +P")
        self.assertEqual(
            edited, "2026-12-27 New wording +P at:src/gpu/a.cpp id:gpu-1")
        self.assertIn("at:src/gpu/a.cpp", edited)
        self.assertIn("at:src/gpu/a.cpp", self.read_text("src/gpu/todo.txt"))
        replaced = MODULE.command_edit(
            self.root, identifier, "Has tag at:src/gpu/b.cpp")
        self.assertIn("at:src/gpu/b.cpp", replaced)
        self.assertNotIn("at:src/gpu/a.cpp", replaced)

    def test_root_only_id_can_be_done_edited_and_reopened(self):
        identifier = MODULE.command_add(self.root, "root", "Root task", priority="A")
        self.assertEqual(identifier, "root-1")
        MODULE.command_edit(self.root, identifier, "Root task edited")
        self.assertIn("Root task edited id:root-1", self.read_text("todo.txt"))
        done = MODULE.command_done(self.root, identifier)
        self.assertTrue(done.startswith("x 2026-12-27"))
        self.assertIn("id:root-1", done)
        self.assertEqual(MODULE.check_repo(self.root), [])
        MODULE.command_reopen(self.root, identifier)
        self.assertIn("(A) 2026-12-27 Root task edited id:root-1",
                      self.read_text("todo.txt"))

    def test_check_and_sync_accept_hand_root_only_line_with_id(self):
        self.write("todo.txt", "(A) 2026-12-27 Hand root id:root-9\n")
        self.assertEqual(MODULE.check_repo(self.root), [])
        self.assertEqual(self.cli("sync", check=True).returncode, 0)
        self.assertEqual(MODULE.check_repo(self.root), [])
        self.assertEqual(self.read_text("todo.txt"),
                         "(A) 2026-12-27 Hand root id:root-9\n")


class TodoModulesQueryTest(TodoModulesBase):
    def setUp(self):
        super().setUp()
        self.write("src/gpu/texture_cache/file.cpp", "")
        self.write("src/gpu/texture_cache/deep.cpp", "")
        self.write("src/gpu/frame.cpp", "")

    def add_module_line(self, body, priority):
        path = self.root / "src/gpu/todo.txt"
        existing = path.read_text(encoding="utf-8") if path.exists() else ""
        parsed_id = None
        module_lines = [line for line in existing.splitlines() if line.strip()]
        number = len(module_lines) + 1
        parsed_id = f"gpu-{number}"
        line = f"({priority}) 2026-12-27 {body} id:{parsed_id}"
        path.write_text(existing + line + "\n", encoding="utf-8")
        mirror = f"({priority}) 2026-12-27 {body} id:{parsed_id} mod:src/gpu\n"
        root_path = self.root / "todo.txt"
        root_text = root_path.read_text(encoding="utf-8") if root_path.exists() else ""
        root_path.write_text(root_text + mirror, encoding="utf-8")
        return parsed_id

    def test_for_ranking_at_specificity_mention_then_priority(self):
        self.add_module_line("exact at:src/gpu/texture_cache/deep.cpp", "C")
        self.add_module_line("folder at:src/gpu/texture_cache", "B")
        self.add_module_line("wide at:src/gpu", "A")
        self.add_module_line("mentions src/gpu/texture_cache/deep.cpp:42", "A")
        self.add_module_line("plain high", "A")
        self.add_module_line("plain low", "C")
        self.add_module_line("sibling at:src/gpu/frame.cpp", "A")
        items = MODULE.find_for(self.root, self.root / "src/gpu/texture_cache/deep.cpp")
        bodies = [line.split(" id:")[0].split("2026-12-27 ", 1)[1] for line in items]
        self.assertEqual(bodies, [
            "exact at:src/gpu/texture_cache/deep.cpp",
            "folder at:src/gpu/texture_cache",
            "wide at:src/gpu",
            "mentions src/gpu/texture_cache/deep.cpp:42",
            "plain high",
            "sibling at:src/gpu/frame.cpp",
            "plain low",
        ])

    def test_for_directory_query_and_root_path(self):
        self.add_module_line("exact dir at:src/gpu/texture_cache", "C")
        self.add_module_line("below file at:src/gpu/texture_cache/deep.cpp", "B")
        self.add_module_line("ancestor at:src/gpu", "A")
        items = MODULE.find_for(self.root, self.root / "src/gpu/texture_cache")
        bodies = [line.split(" id:")[0].split("2026-12-27 ", 1)[1] for line in items]
        self.assertEqual(bodies, [
            "exact dir at:src/gpu/texture_cache",
            "below file at:src/gpu/texture_cache/deep.cpp",
            "ancestor at:src/gpu",
        ])
        root_identifier = MODULE.command_add(self.root, "src/common/file.cpp", "Root path")
        root_other = MODULE.command_add(self.root, "root", "Root generic", priority="A")
        root_items = MODULE.find_for(self.root, self.root / "src/common/file.cpp")
        self.assertEqual(len(root_items), 2)
        self.assertIn("Root path", root_items[0])
        self.assertIn("id:" + root_identifier, root_items[0])
        self.assertIn("id:" + root_other, root_items[1])

    def test_for_cli_json_includes_module_and_rank(self):
        self.write("src/gpu/texture_cache/file.cpp", "")
        identifier = MODULE.command_add(
            self.root, "src/gpu/texture_cache/file.cpp", "Target", priority="B")
        result = self.cli("for", "src/gpu/texture_cache/file.cpp", "--json", check=True)
        records = json.loads(result.stdout)
        self.assertEqual(records[0]["id"], identifier)
        self.assertEqual(records[0]["module"], "src/gpu")
        self.assertIn("at:src/gpu/texture_cache/file.cpp", records[0]["text"])

    def test_items_touching_matches_at_and_text_for_open_items_only(self):
        exact = MODULE.command_add(
            self.root, "gpu", "Exact", priority="A",
            at_paths=["src/gpu/texture_cache/file.cpp"])
        folder = MODULE.command_add(
            self.root, "gpu", "Folder", priority="B",
            at_paths=["src/gpu/texture_cache"])
        broad = MODULE.command_add(
            self.root, "gpu", "Broad", priority="A", at_paths=["src/gpu"])
        mention = MODULE.command_add(
            self.root, "gpu", "Mentioned in src/gpu/frame.cpp:17", priority="A")
        done = MODULE.command_add(
            self.root, "gpu", "Done", at_paths=["src/gpu/texture_cache/file.cpp"])
        MODULE.command_done(self.root, done)
        root_item = MODULE.command_add(
            self.root, "src/common/other.cpp", "Root touched", priority="C")
        unrelated = MODULE.command_add(
            self.root, "gpu", "Other", priority="A", at_paths=["src/gpu/other.cpp"])
        before = {
            "root": self.read("todo.txt"),
            "gpu": self.read("src/gpu/todo.txt"),
            "state": self.state_path().read_bytes() if self.state_path().exists() else None,
        }
        touched = MODULE.items_touching(
            self.root,
            ["src/gpu/texture_cache/file.cpp", "src/gpu/frame.cpp", "src/common/other.cpp"])
        by_id = {item["id"]: item for item in touched}
        self.assertEqual(set(by_id), {exact, folder, mention, root_item})
        self.assertEqual(by_id[exact]["matched"], ["src/gpu/texture_cache/file.cpp"])
        self.assertEqual(by_id[folder]["matched"], ["src/gpu/texture_cache/file.cpp"])
        self.assertEqual(by_id[mention]["matched"], ["src/gpu/frame.cpp"])
        self.assertEqual(by_id[root_item]["matched"], ["src/common/other.cpp"])
        self.assertEqual(by_id[exact]["module"], "gpu")
        self.assertEqual(by_id[root_item]["module"], None)
        self.assertIn("Exact", by_id[exact]["text"])
        self.assertNotIn(broad, by_id)
        self.assertNotIn(done, by_id)
        self.assertNotIn(unrelated, by_id)
        self.assertEqual(set(by_id[exact]), {"id", "text", "module", "matched"})
        self.assertEqual({
            "root": self.read("todo.txt"),
            "gpu": self.read("src/gpu/todo.txt"),
            "state": self.state_path().read_bytes() if self.state_path().exists() else None,
        }, before)

    def test_items_touching_never_raises_and_matches_multiple_paths(self):
        identifier = MODULE.command_add(
            self.root, "gpu", "Two files", at_paths=["src/gpu/texture_cache"])
        touched = MODULE.items_touching(
            self.root, ["src/gpu/texture_cache/file.cpp", "src/gpu/texture_cache/deep.cpp"])
        self.assertEqual(touched[0]["matched"], [
            "src/gpu/texture_cache/file.cpp", "src/gpu/texture_cache/deep.cpp"])
        self.assertEqual(touched[0]["id"], identifier)
        self.assertEqual(MODULE.items_touching(self.root, ["../outside", "C:/nope"]), [])
        self.assertEqual(MODULE.items_touching("/nonexistent-root", ["src/gpu/x.cpp"]), [])


class TodoModulesCheckOverviewTest(TodoModulesBase):
    def test_check_reports_missing_at_path_and_todo_outside_module_home(self):
        self.write("src/gpu/a.cpp", "")
        good = MODULE.command_add(self.root, "gpu", "Good",
                                  at_paths=["src/gpu/a.cpp"])
        self.assertEqual(MODULE.check_repo(self.root), [])
        self.addCleanup(lambda: None)
        path = self.root / "src/gpu/todo.txt"
        path.write_text(path.read_text(encoding="utf-8") +
                        "(A) 2026-12-27 Missing at:src/gpu/missing.cpp id:gpu-9\n",
                        encoding="utf-8")
        self.write("todo.txt", self.read_text("todo.txt") +
                   "(A) 2026-12-27 Missing at:src/gpu/missing.cpp id:gpu-9 mod:src/gpu\n")
        problems = "\n".join(MODULE.check_repo(self.root))
        self.assertIn("at:src/gpu/missing.cpp", problems)
        self.assertIn("missing path", problems)
        path.write_text(path.read_text(encoding="utf-8").replace(
            "(A) 2026-12-27 Missing at:src/gpu/missing.cpp id:gpu-9\n", ""),
            encoding="utf-8")
        self.write("todo.txt", self.read_text("todo.txt").replace(
            "(A) 2026-12-27 Missing at:src/gpu/missing.cpp id:gpu-9 mod:src/gpu\n", ""))
        self.write("src/gpu/old/todo.txt", "(A) 2026-12-27 Outside id:old-1\n")
        self.write("todo.txt", self.read_text("todo.txt") +
                   "(A) 2026-12-27 Outside id:old-1 mod:src/gpu/old\n")
        problems = "\n".join(MODULE.check_repo(self.root))
        self.assertIn("src/gpu/old/todo.txt", problems)
        self.assertIn("outside a module home", problems)
        result = self.cli("check")
        self.assertEqual(result.returncode, 1)
        self.assertIn("outside a module home", result.stdout + result.stderr)

    def test_overview_lists_modules_and_root_with_open_counts(self):
        MODULE.command_add(self.root, "gpu", "G1", priority="A")
        MODULE.command_add(self.root, "gpu", "G2", priority="A")
        MODULE.command_add(self.root, "gpu", "G3", priority="C")
        done = MODULE.command_add(self.root, "audio", "A1", priority="B")
        MODULE.command_done(self.root, done)
        MODULE.command_add(self.root, "root", "R1", priority="B")
        result = self.cli("overview", check=True)
        lines = result.stdout.splitlines()
        gpu = next(line for line in lines if "GPU stuff" in line)
        self.assertIn("gpu", gpu)
        self.assertIn("src/gpu/todo.txt", gpu)
        self.assertIn("A:2", gpu)
        self.assertIn("B:0", gpu)
        self.assertIn("C:1", gpu)
        audio = next(line for line in lines if "Audio stuff" in line)
        self.assertIn("A:0", audio)
        self.assertIn("B:0", audio)
        self.assertIn("C:0", audio)
        root_line = next(line for line in lines if line.startswith("root"))
        self.assertIn("todo.txt", root_line)
        self.assertIn("B:1", root_line)

if __name__ == "__main__":
    unittest.main()
