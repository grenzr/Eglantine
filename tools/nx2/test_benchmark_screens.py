#!/usr/bin/env python3
# SPDX-FileCopyrightText: Copyright 2026 Eglantine Emulator Project
# SPDX-License-Identifier: GPL-3.0-or-later

import contextlib
import hashlib
import io
import json
import os
from pathlib import Path
import sys
import tempfile
import unittest
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parent))
import benchmark_screens as screens

HERE = Path(__file__).resolve().parent
REPO = HERE.parents[1]
COURSE = "Acorn Heights"


class ScreensTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.library = self.root / "library"
        self.env = mock.patch.dict(os.environ, {"EGLANTINE_BENCH_SCREENS": str(self.library)})
        self.env.start()
        self.addCleanup(self.env.stop)
        self.menu_lines = mock.patch.object(
            screens.benchmark, "menu_lines", return_value=["singleplayer", "timetrials"]).start()
        self.addCleanup(mock.patch.stopall)
        mock.patch.object(
            screens.benchmark, "menu_matches",
            side_effect=lambda lines, label: screens.mkw.normalize_label(label) in lines).start()
        mock.patch.object(screens.benchmark, "race_timer_running", return_value=True).start()
        mock.patch.object(screens.mkw, "highlighted_row", return_value=117.0).start()
        mock.patch.object(screens.mkw, "selection_screen", return_value="character").start()
        mock.patch.object(screens.mkw, "ocean_margin", return_value=0.9).start()
        mock.patch.object(screens.mkw, "snapped_spot", return_value=(640, 63)).start()
        mock.patch.object(screens.mkw, "card_name", return_value=COURSE).start()

    def image(self, name, content):
        path = self.root / name
        path.write_bytes(content)
        return path

    def write_library(self, entries):
        self.library.mkdir(parents=True, exist_ok=True)
        images = {}
        for entry in entries:
            data = entry.pop("data")
            path = self.library / entry["file"]
            path.write_bytes(data)
            entry["sha256"] = hashlib.sha256(data).hexdigest()
            images[path] = data
        (self.library / "index.json").write_text(json.dumps({"screens": entries}))
        return images

    def run_main(self, argv):
        out, err = io.StringIO(), io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(err):
            code = screens.main(argv)
        return code, out.getvalue(), err.getvalue()

    def test_parse_expect_accepts_valid_values_and_rejects_unknown(self):
        expect = screens.parse_expect([
            "menu=Single Player", "menu=Time Trials", "not_menu=to start",
            "row=grandprix", "select=kart", "timer=false", "map=true", "course=none",
        ])
        self.assertEqual(expect, {
            "menu": ["Single Player", "Time Trials"], "not_menu": ["to start"],
            "row": "grandprix", "select": "kart", "timer": False, "map": True, "course": None,
        })
        self.assertEqual(screens.parse_expect(["row=none", "select=none"]),
                         {"row": None, "select": None})
        for item in ("bogus=true", "not_menu=No Such Label", "course=No Such Course",
                     "row=sideways", "select=character-kart", "timer=yes", "map=none"):
            with self.subTest(item=item), self.assertRaises(ValueError):
                screens.parse_expect([item])
        code, _, err = self.run_main(["add", str(self.image("a.png", b"a")), "--expect", "bogus=true"])
        self.assertEqual(code, 1)
        self.assertIn("unknown reader", err)

    def test_add_merge_and_mismatch_still_adds(self):
        image = self.image("Check Point (1).png", b"screen-one")
        entry = screens.add_screen(image, screens.parse_expect(["row=singleplayer"]))
        digest = hashlib.sha256(b"screen-one").hexdigest()
        self.assertTrue(entry["file"].startswith(digest[:12] + "-check-point-1"))
        self.assertEqual((self.library / entry["file"]).read_bytes(), b"screen-one")
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            screens.add_screen(image, screens.parse_expect(["menu=Single Player", "menu=Time Trials"]))
        index = json.loads((self.library / "index.json").read_text())
        self.assertEqual(len(index["screens"]), 1)
        self.assertEqual(index["screens"][0]["expect"],
                         {"row": "singleplayer", "menu": ["Single Player", "Time Trials"]})
        self.menu_lines.assert_called_once()
        screens.mkw.highlighted_row.return_value = 222.0
        image2 = self.image("mismatch.png", b"screen-two")
        code, stdout, _ = self.run_main(["add", str(image2), "--expect", "row=singleplayer"])
        self.assertEqual(code, 0)
        self.assertIn("mismatch", stdout)
        index = json.loads((self.library / "index.json").read_text())
        self.assertEqual(len(index["screens"]), 2)

    def test_show_prints_all_readers(self):
        image = self.image("show.png", b"show")
        code, out, _ = self.run_main(["show", str(image)])
        self.assertEqual(code, 0)
        for token in ("menu lines:", "row:", "select:", "timer:", "map:", "course:"):
            self.assertIn(token, out)
        self.assertIn("singleplayer", out)
        self.assertIn(COURSE, out)

    def test_check_failure_exit_missing_sha_and_single_menu_lines(self):
        good = self.image("good.png", b"good")
        entry = screens.add_screen(good, screens.parse_expect([
            "menu=Single Player", "menu=Time Trials", "row=singleplayer",
        ]))
        self.menu_lines.reset_mock()
        code, out, _ = self.run_main(["check"])
        self.assertEqual(code, 0, out)
        self.assertIn("0 failed", out)
        self.menu_lines.assert_called_once()
        screens.mkw.highlighted_row.return_value = 222.0
        code, out, _ = self.run_main(["check", "--file", entry["file"][:8]])
        self.assertEqual(code, 1)
        self.assertIn("row", out)
        self.assertIn("singleplayer", out)
        self.assertIn("222", out)
        self.assertIn("failed of", out)
        self.assertIn("s", out)
        screens.mkw.highlighted_row.return_value = 117.0
        (self.library / entry["file"]).write_bytes(b"tampered")
        code, out, _ = self.run_main(["check"])
        self.assertEqual(code, 1)
        self.assertIn("sha256", out)
        (self.library / entry["file"]).unlink()
        code, out, _ = self.run_main(["check"])
        self.assertEqual(code, 1)
        self.assertIn("missing", out)

    def test_require_passing_no_library(self):
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            screens.require_passing()
        self.assertIn("no saved screenshots", out.getvalue())

    def test_require_passing_fails_and_cache_invalidates(self):
        tool = self.root / "tool.py"
        tool.write_text("one")
        image = self.image("cached.png", b"cached")
        digest = hashlib.sha256(b"cached").hexdigest()
        self.write_library([{"file": "cached.png", "expect": {"row": "singleplayer"}, "data": b"cached"}])
        self.assertEqual(digest, hashlib.sha256((self.library / "cached.png").read_bytes()).hexdigest())
        with mock.patch.object(screens, "TOOL_FILES", (tool,)):
            screens.require_passing()
            self.assertTrue((self.library / "passed.json").is_file())
            screens.mkw.highlighted_row.reset_mock()
            screens.require_passing()
            self.assertFalse(screens.mkw.highlighted_row.called)
            tool.write_text("two")
            screens.mkw.highlighted_row.return_value = 222.0
            with self.assertRaises(RuntimeError) as caught:
                screens.require_passing()
            self.assertTrue(screens.mkw.highlighted_row.called)
            self.assertIn("singleplayer", str(caught.exception))
            self.assertIn("benchmark_screens.py check", str(caught.exception))

    def test_import_maps_slugs_and_requires_yes(self):
        run = self.root / "run"
        screens_dir = run / "case" / "screens"
        screens_dir.mkdir(parents=True)
        (screens_dir / "01-menu-single-player.png").write_bytes(b"menu")
        (screens_dir / "02-course-acorn-heights.png").write_bytes(b"course")
        (screens_dir / "03-select-character.png").write_bytes(b"select")
        (screens_dir / "04-timer-running.png").write_bytes(b"timer")
        (screens_dir / "05-menu-no-such-label.png").write_bytes(b"unknown")
        code, out, _ = self.run_main(["import", str(run)])
        self.assertEqual(code, 0)
        self.assertIn("readers themselves", out)
        self.assertIn("look at the pictures", out)
        self.assertIn("Single Player", out)
        self.assertIn(COURSE, out)
        self.assertIn("skip", out)
        self.assertIn("no-such-label", out)
        self.assertFalse((self.library / "index.json").exists())
        code, _, _ = self.run_main(["import", str(run), "--yes"])
        self.assertEqual(code, 0)
        index = json.loads((self.library / "index.json").read_text())
        self.assertEqual(len(index["screens"]), 4)
        expects = [entry["expect"] for entry in index["screens"]]
        self.assertIn({"menu": ["Single Player"]}, expects)
        self.assertIn({"course": COURSE}, expects)
        self.assertIn({"select": "character"}, expects)
        self.assertIn({"timer": True}, expects)
        self.menu_lines.assert_called()

    def test_refuses_library_inside_repo(self):
        image = self.image("refuse.png", b"refuse")
        target = REPO / "screens-should-not-exist"
        with self.assertRaises(ValueError):
            screens.add_screen(image, {"row": "singleplayer"}, library=target)
        self.assertFalse(target.exists())
        with mock.patch.dict(os.environ, {"EGLANTINE_BENCH_SCREENS": str(target)}):
            code, _, err = self.run_main(["add", str(image), "--expect", "row=singleplayer"])
        self.assertEqual(code, 1)
        self.assertIn("inside the repository", err)
        self.assertFalse(target.exists())


if __name__ == "__main__":
    unittest.main()
