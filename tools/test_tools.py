"""Tests of the logic in the tools:

    uv run --no-project python -I tools/test_tools.py               (with "--with pillow" also the icon)
"""
from __future__ import annotations

import contextlib
import importlib
import io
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
        self.assertEqual(check.options([]).steps, ["format", "tidy", "asan", "linux"])
        self.assertEqual(check.options(["--full"]).steps, list(check.STEPS))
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
    def test_the_github_address_of_origin(self):
        urls = "git@host:me/game.git\nhttps://github.com/me/game.git"
        self.assertEqual(release.github_slug(urls), "me/game")
        self.assertEqual(release.github_slug("git@github.com:me/game"), "me/game")
        self.assertEqual(release.github_slug("git@host:me/game.git"), "")

    def test_a_wrong_version_stops_before_git(self):
        with mock.patch.object(release, "git") as git, self.assertRaisesRegex(SystemExit, "0.3.0"):
            release.main(["--version", "v1"])
        git.assert_not_called()

    def dry_run(self, notes: str, runs: str) -> list:
        """release.main up to the end of its checks, with notes and GitHub's build runs as given."""
        answers = {"rev-parse": "a" * 40, "tag": "", "remote": "https://github.com/me/game.git"}

        def command(args, **_):
            return subprocess.CompletedProcess(args, 0, runs if args[0] == "gh" else "", "")

        with tempfile.TemporaryDirectory() as folder, contextlib.redirect_stdout(io.StringIO()), \
                mock.patch.object(release, "REPO", Path(folder)), mock.patch.object(release, "run"), \
                mock.patch.object(release, "git", side_effect=lambda name, *_: answers[name]), \
                mock.patch.object(release.subprocess, "run", side_effect=command) as calls:
            (Path(folder) / "tools").mkdir()
            (Path(folder) / "tools/release-notes.md").write_text(notes, encoding="utf-8")
            release.main(["--version", "0.9.0", "--dry-run"])
        return [call.args[0] for call in calls.call_args_list]

    def test_notes_that_do_not_name_the_version_are_refused(self):
        with self.assertRaisesRegex(SystemExit, "release-notes.md does not name 0.9.0"):
            self.dry_run("New since v0.7.0", '[{"conclusion": "success"}]')

    def test_a_commit_without_a_green_build_is_refused(self):
        for runs in ("[]", '[{"conclusion": "failure"}]'):
            with self.assertRaisesRegex(SystemExit, "no green build of aaaaaaa .*gh workflow run build.yml"):
                self.dry_run("New in 0.9.0", runs)
        calls = self.dry_run("New in 0.9.0", '[{"conclusion": "failure"}, {"conclusion": "success"}]')
        self.assertIn(["gh", "run", "list", "-R", "me/game", "-c", "a" * 40, "--workflow", "build.yml",
                       "--json", "conclusion"], calls)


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
