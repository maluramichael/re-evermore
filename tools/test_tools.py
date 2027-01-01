"""Tests of the logic in the tools:

    uv run --no-project python -I tools/test_tools.py               (with "--with pillow" also the icon)
"""
from __future__ import annotations

import contextlib
import importlib
import io
import json
import os
import re
import struct
import subprocess
import sys
import tarfile
import tempfile
import time
import unittest
import zipfile
from pathlib import Path
from unittest import mock

TOOLS = Path(__file__).resolve().parent
sys.path.insert(0, str(TOOLS))
import build
import build_setup
import check
import check_names
import desktop_link
import linux_package
import machine
import release
import test_parallel

try_tool = importlib.import_module("try")  # "try" is a keyword

try:
    import make_icon
except ImportError:  # no pillow
    make_icon = None


class Machine(unittest.TestCase):
    @unittest.skipUnless(machine.WINDOWS, "named mutexes")
    def test_a_taken_mutex_stops_after_the_limit_and_a_killed_holder_frees_it(self):
        name = f"re-test-slot-{os.getpid()}"
        hold = (f"import sys, time; sys.path.insert(0, {str(TOOLS)!r}); import machine\n"
                f"with machine.mutex(({name!r},), 10, 'busy'): print('held', flush=True); time.sleep(60)")
        with subprocess.Popen([sys.executable, "-c", hold], stdout=subprocess.PIPE, encoding="utf-8") as holder:
            self.assertEqual(holder.stdout.readline().strip(), "held")
            begin = time.monotonic()
            with self.assertRaisesRegex(SystemExit, "busy"), machine.mutex((name,), 1.5, "busy"):
                pass
            self.assertLess(time.monotonic() - begin, 5)
            holder.kill()
            holder.wait()
        with machine.mutex((name,), 5, "busy"):  # abandoned: ours
            pass


class Check(unittest.TestCase):
    def test_steps(self):
        self.assertEqual(check.options([]).steps, ["format", "tidy", "xp", "asan", "linux"])
        self.assertEqual(check.options(["--full"]).steps, ["format", "tidy", "asan", "leak", "linux"])
        self.assertEqual(check.options(["--only", "format,tidy"]).steps, ["format", "tidy"])
        self.assertEqual(check.options(["--fix"]).steps, ["format"])
        with contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit):
            check.options(["--only", "test"])

    def test_leaks(self):
        self.assertEqual(check.leak_problem("leaks: 0 bytes in 3 measurements\n"), "")
        self.assertIn("5 bytes", check.leak_problem("leaks: 5 bytes in 3 measurements\n"))
        self.assertIn("nothing", check.leak_problem("all tests passed\n"))

    def test_check_sh_and_sauber_can_read_the_settings(self):
        text = (TOOLS / "check.py").read_text(encoding="utf-8")
        for name in ("ARCH", "FOLDERS", "EXTENSIONS", "TEST_EXE", "BACKGROUND_ENV", "TIDY_SKIP"):
            self.assertRegex(text, rf'(?m)^{name} = "', name)

    def test_one_build_lock_for_build_and_check(self):
        self.assertEqual(build.BUILD_LOCK, check.BUILD_LOCK)


class Names(unittest.TestCase):
    def test_the_same_name_in_two_headers_stops(self):
        with tempfile.TemporaryDirectory() as folder, contextlib.redirect_stdout(io.StringIO()) as out:
            (Path(folder) / "engine").mkdir()
            (Path(folder) / "engine/a.h").write_text("namespace a {\nstruct Vertex {\n}  // namespace a\n", encoding="utf-8")
            check_names.main(Path(folder))
            (Path(folder) / "engine/b.h").write_text("namespace a {\nclass Vertex : Base {\n", encoding="utf-8")
            with self.assertRaises(SystemExit):
                check_names.main(Path(folder))
        self.assertIn("a::Vertex: engine/a.h, engine/b.h", out.getvalue())


class Release(unittest.TestCase):
    def test_release_notes_match_current_version_and_previous_tag(self):
        notes = (TOOLS / "release-notes.md").read_text(encoding="utf-8")
        previous = release.previous_version(["v0.9.0", "v0.10.0", "v0.11.0"], "0.11.0")
        self.assertEqual(previous, "0.10.0")
        self.assertEqual(release.notes_problems(notes, "0.11.0", previous), [])

    def test_release_refuses_missing_artifacts(self):
        uploaded = ["re-evermore-setup", "re-evermore-portable"]
        self.assertEqual(release.missing_release_files(uploaded, release.RELEASE_FILES), ["re-evermore-linux"])


class Portable(unittest.TestCase):
    def test_exactly_the_two_programs_the_licences_and_a_readme(self):
        with tempfile.TemporaryDirectory() as folder:
            repo = Path(folder)
            for source, _ in build_setup.PORTABLE:
                (repo / source).parent.mkdir(parents=True, exist_ok=True)
                (repo / source).write_text(source, encoding="utf-8")
            archive = build_setup.portable("0.0.0", repo)
            with zipfile.ZipFile(archive) as zipped:
                names = zipped.namelist()
        self.assertEqual(sorted(names), [f"re-evermore/{name}" for name in sorted((
            "re-evermore.exe", "re-evermore-launcher.exe", "LICENSE.txt", "NOTICE.txt", "LICENSE-third-party.txt",
            "LICENSE-font.txt", "README.txt"))])


class LinuxArchive(unittest.TestCase):
    def test_exactly_the_two_programs_the_licences_and_a_readme(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            made = [f"stage/{name}" for name in (*linux_package.PROGRAMS.values(), linux_package.SDL_LICENSE)]
            made += [f"repo/{file[0] if isinstance(file, tuple) else file}" for file in linux_package.FILES]
            for path in made:
                (root / path).parent.mkdir(parents=True, exist_ok=True)
                (root / path).write_text(path, encoding="utf-8")
            linux_package.pack(root / "stage", root / "repo", root / "out.tar.gz")
            with tarfile.open(root / "out.tar.gz") as packed:
                names = packed.getnames()
        self.assertEqual(sorted(names), ["re-evermore", *(f"re-evermore/{name}" for name in sorted((
            "evermore", "re-evermore-launcher", "LICENSE.txt", "NOTICE.txt", "LICENSE-third-party.txt",
            "LICENSE-font.txt", "SDL2-LICENSE.txt", "README.txt")))])


class Try(unittest.TestCase):
    def test_every_spot_of_the_list(self):
        known = try_tool.spots((TOOLS / "try.txt").read_text(encoding="utf-8-sig"))
        self.assertTrue(known)
        for name, (description, switches) in known.items():
            self.assertTrue(re.fullmatch(r"\S+", name) and description, name)  # a spot may have no switches
        self.assertEqual(try_tool.spots("# c\n\na | text | -room 1  -wide off\n"), {"a": ("text", ["-room", "1", "-wide", "off"])})


class Parallel(unittest.TestCase):
    def test_new_cases_first_then_quick_ones_shortest_first_then_slow_ones_longest_first(self):
        with tempfile.TemporaryDirectory() as folder:
            times = Path(folder) / "test-times.json"
            times.write_text('{"quick": 0.5, "quicker": 0.1, "slow": 5, "slower": 30}', encoding="utf-8")
            order = test_parallel.schedule(["slow", "quick", "new", "slower", "quicker"], times)
            self.assertEqual(order, ["new", "quicker", "quick", "slower", "slow"])
            self.assertEqual(test_parallel.schedule(["b", "a"], Path(folder) / "missing.json"), ["b", "a"])

    def test_a_case_without_result_or_with_a_bad_exit_and_no_failure_is_broken(self):
        passed, failed = {"failures": 0}, {"failures": 2}
        self.assertEqual(test_parallel.broken(0, passed), "")
        self.assertEqual(test_parallel.broken(1, failed), "")  # the result counts its failures itself
        self.assertEqual(test_parallel.broken(0, None), "no result")
        self.assertEqual(test_parallel.broken(124, None), "no result")
        self.assertEqual(test_parallel.broken(3, passed), "no failure in the result")

    def test_the_results_of_one_process_per_case_read_like_a_serial_run(self):
        results = {
            "b": {"failures": 0, "cases": {"b": True}, "skipped": [], "progress": {"x": [1, 2]}},
            "a": {"failures": 1, "cases": {"a": False}, "skipped": [], "progress": {}},
            "c": {"failures": 0, "cases": {}, "skipped": ["c"], "progress": {"y": [3, 3]}},
        }
        with tempfile.TemporaryDirectory() as folder, contextlib.redirect_stdout(io.StringIO()):
            file = Path(folder) / "test-results.json"
            test_parallel.write_results(file, ["a", "b", "c"], results)
            merged = json.loads(file.read_text(encoding="utf-8"))
        self.assertEqual(merged, {"failures": 1, "cases": {"a": False, "b": True}, "skipped": ["c"],
                                  "progress": {"x": [1, 2], "y": [3, 3]}})
        self.assertEqual(list(merged["cases"]), ["a", "b"])


class Windows(unittest.TestCase):
    def test_elsewhere_the_windows_tools_say_so(self):
        with mock.patch.object(machine, "WINDOWS", False):
            for tool in (build.main, build_setup.main, desktop_link.main, try_tool.main):
                with self.assertRaisesRegex(SystemExit, "(?i)windows"):
                    tool([])


@unittest.skipUnless(make_icon, "needs pillow")
class Icon(unittest.TestCase):
    def test_ico_has_all_sizes_as_bmp(self):
        from PIL import Image
        frames = [Image.new("RGBA", (size, size), (1, 2, 3, 255)) for size in make_icon.SIZES]
        data = make_icon.ico(frames)
        self.assertEqual(struct.unpack_from("<HHH", data), (0, 1, 5))
        for i, size in enumerate(make_icon.SIZES):
            width, *_, length, offset = struct.unpack_from("<BBBBHHII", data, 6 + 16 * i)
            self.assertEqual(width, size % 256)
            self.assertEqual(struct.unpack_from("<Iii", data, offset), (40, size, 2 * size))
            self.assertEqual(length, 40 + size * size * 4 + (size + 31) // 32 * 4 * size)


if __name__ == "__main__":
    unittest.main()
