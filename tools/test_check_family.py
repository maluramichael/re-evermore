"""Tests of check_family with made up repos:

    uv run --no-project python -I templates/tools/test_check_family.py
"""
from __future__ import annotations

import contextlib
import io
import re
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

TOOLS = Path(__file__).resolve().parent
TEMPLATES = TOOLS.parent
sys.path.insert(0, str(TOOLS))
import check_family

LICENSE = "                  Apache License\n            Version 2.0, January 2004\n"
README = ("<div>\n\n# re-game\n\n</div>\n\n> [!WARNING]\n> new\n\n" + "".join(f"## {h}\n\n" for h in check_family.README)
          + "<!-- status:start -->\n<!-- status:end -->\n\n```\n## not a heading\n```\n")
SUPPORT = "64 bit Windows 10 and 11 work. Linux runs it with Proton. macOS does not. The log is game.log.\n"
TESTED = "".join(f"void {n}_case();\n" for n in check_family.REPORTS if n != "report_readme")


def good() -> dict[str, str]:
    """A repo of the game "game" without a finding."""
    files = {name: "x\n" for name in (*check_family.ROOT_FILES, *check_family.TOOLS, *check_family.GITHUB,
                                      "engine/a.h", "docs/a.md", "tools/sauber.py", "setup/setup.cpp")}
    files["tests/a.cpp"] = TESTED
    for name, fields in check_family.FORMS.items():
        files[f".github/ISSUE_TEMPLATE/{name}"] = "body:\n" + "".join(f"  - type: input\n    id: {f}\n" for f in fields)
    files.update({
        "README.md": README + SUPPORT, "LICENSE": LICENSE,
        "AGENTS.md": "\n".join(check_family.AGENTS),
        "CONTRIBUTING.md": "<!-- game:start -->\nx\n<!-- game:end -->\n" + "\n".join(check_family.CONTRIBUTING),
        "launcher/CMakeLists.txt": "set_target_properties(l PROPERTIES OUTPUT_NAME re-game-launcher)\n",
        "setup/CMakeLists.txt": "add_executable(re-game-setup WIN32 setup.cpp)\n",
        "tools/release-notes.md": "> [!WARNING]\n> new\n\n## New since 1.2.0\n",
    })
    return files


class Family(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name)
        self.git("init", "-q")

    def git(self, *args: str):
        subprocess.run(["git", *args], cwd=self.root, check=True, capture_output=True)

    def run_check(self, files: dict[str, str], *args: str) -> tuple[int, str]:
        for old in subprocess.run(["git", "ls-files"], cwd=self.root, capture_output=True,
                                  encoding="utf-8").stdout.splitlines():
            (self.root / old).unlink(missing_ok=True)
        for path, text in files.items():
            (self.root / path).parent.mkdir(parents=True, exist_ok=True)
            (self.root / path).write_text(text, encoding="utf-8")
        self.git("add", "-A")
        with contextlib.redirect_stdout(io.StringIO()) as out:
            code = check_family.main(["--repo", str(self.root), "--name", "re-game", *args])
        return code, out.getvalue()

    def findings(self, rule: str, **changes) -> list[str]:
        files = good()
        for path, text in changes.get("files", {}).items():
            if text is None:
                del files[path]
            else:
                files[path] = text
        _, out = self.run_check(files, "--only", rule)
        return [line for line in out.splitlines() if line.startswith(f"{rule}: ")]

    def assert_one(self, rule: str, files: dict, *words: str):
        found = self.findings(rule, files=files)
        self.assertEqual(len(found), 1, found)
        for word in words:
            self.assertIn(word, found[0])

    def test_a_good_repo_has_no_finding(self):
        self.assertEqual(self.run_check(good(), "--gate"), (0, "check_family: 0 findings\n"))

    def test_untracked_files_do_not_count(self):
        self.run_check(good())
        (self.root / "junk.txt").write_text("x", encoding="utf-8")
        with contextlib.redirect_stdout(io.StringIO()):
            self.assertEqual(check_family.main(["--repo", str(self.root), "--name", "re-game", "--gate"]), 0)

    def test_without_gate_exit_0_with_gate_1(self):
        files = good() | {"junk.txt": "x"}
        self.assertEqual(self.run_check(files)[0], 0)
        self.assertEqual(self.run_check(files, "--gate")[0], 1)

    def test_layout(self):
        self.assert_one("layout", {"engine/a.h": None}, "engine", "missing")
        self.assert_one("layout", {"lobby_server/a.cpp": "x"}, "lobby_server")
        self.assert_one("layout", {"junk.txt": "x"}, "junk.txt")
        self.assertEqual(self.findings("layout", files={".editorconfig": "x", "THIRD_PARTY.md": "x"}), [])

    def test_root_files(self):
        self.assert_one("root-files", {".clang-format": None}, ".clang-format")
        self.assert_one("root-files", {"CLAUDE.md": "x"}, "CLAUDE.md")

    def test_license(self):
        self.assert_one("license", {"NOTICE": " \n"}, "NOTICE")
        self.assert_one("license", {"LICENSE": "Apache License\n"}, "January 2004")

    def test_readme(self):
        self.assert_one("readme", {"README.md": README.replace("## Legal", "## Law\n\n## Legal")}, "Law")
        self.assert_one("readme", {"README.md": README.replace("> [!WARNING]", "> new")}, "WARNING")
        self.assert_one("readme", {"README.md": README.replace("<!-- status:end -->", "")}, "status:end")
        swapped = README.replace("## Status", "## X").replace("## Legal", "## Status").replace("## X", "## Legal")
        self.assertTrue(any("out of order" in f for f in self.findings("readme", files={"README.md": swapped})))

    def test_contributing(self):
        text = good()["CONTRIBUTING.md"]
        self.assert_one("contributing", {"CONTRIBUTING.md": text.replace("<!-- game:end -->", "")}, "game:end")
        self.assert_one("contributing", {"CONTRIBUTING.md": text.replace("## AI tools", "")}, "AI tools")

    def test_agents(self):
        self.assert_one("agents", {"AGENTS.md": good()["AGENTS.md"].replace("## Code quality", "")}, "Code quality")

    def test_github(self):
        self.assert_one("github", {".github/workflows/platforms.yml": None}, "platforms.yml")
        form = good()[".github/ISSUE_TEMPLATE/3-bug.yml"].replace("id: log", "id: other")
        self.assert_one("github", {".github/ISSUE_TEMPLATE/3-bug.yml": form}, "3-bug.yml", "id: log")

    def test_release_notes(self):
        path = "tools/release-notes.md"
        self.assert_one("release-notes", {path: "## First release\n"}, "WARNING")
        self.assert_one("release-notes", {path: "> [!WARNING]\n"}, "New since")
        self.assertEqual(self.findings("release-notes", files={path: "> [!WARNING]\n\n## First release\n"}), [])

    def test_names(self):
        launcher = "launcher/CMakeLists.txt"
        self.assert_one("names", {launcher: "add_executable(game-launcher a.cpp)\n# OUTPUT_NAME re-game-launcher\n"},
                        "re-game-launcher")
        self.assert_one("names", {"setup/CMakeLists.txt": "add_executable(re_game_setup a.cpp)\n"}, "re-game-setup")
        self.assertEqual(self.findings("names", files={"setup/CMakeLists.txt": None, "setup/setup.cpp": None}), [])

    def test_tools_and_the_note_on_sauber(self):
        self.assert_one("tools", {"tools/shots.py": None}, "shots.py")
        files = good()
        del files["tools/sauber.py"]
        code, out = self.run_check(files, "--gate")
        self.assertEqual(code, 0, out)
        self.assertIn("note: tools/sauber.py", out)

    def test_exceptions_need_a_reason(self):
        files = good() | {"lobby_server/a.cpp": "x", "README.md": README.replace("## Legal", "## Match report\n## Legal")}
        files["tools/family.txt"] = ("# comment\nlayout lobby_server  the lobby server\n"
                                     "readme Match report  players have to see it\n")
        self.assertEqual(self.run_check(files, "--gate")[0], 0)
        for line in ("layout lobby_server\n", "layout lobby_server the lobby server\n", "nothing x  reason\n"):
            code, out = self.run_check(files | {"tools/family.txt": line}, "--gate")
            self.assertEqual(code, 1)
            self.assertIn("exceptions: tools/family.txt: line 1", out)

    def reports(self, files: dict) -> list[str]:
        return self.findings("reports", files=files)

    def test_reports_wants_a_test_or_a_line_for_every_name(self):
        self.assertEqual(self.reports({}), [])
        wanted = [f"reports: {n}: no test in a tests folder and no line in tools/family.txt"
                  for n in check_family.REPORTS if n != "report_readme"]
        self.assertEqual(len(wanted), 8)
        self.assertEqual(self.reports({"tests/a.cpp": "x"}), wanted)

    def test_reports_finds_a_tests_folder_at_any_depth(self):
        self.assertEqual(self.reports({"tests/a.cpp": None, "engine/tests/deep/a.cpp": TESTED}), [])
        for path in ("third_party/lib/tests/a.cpp", "engine/a.h", "engine/tests.cpp", "docs/a.md"):
            self.assertEqual(len(self.reports({"tests/a.cpp": "x", path: TESTED})), 8, path)

    def test_reports_takes_a_line_with_a_reason_instead_of_a_test(self):
        files = {"tests/a.cpp": TESTED.replace("report_movies", "none"),
                 "tools/family.txt": "reports report_movies  the game has no films\n"}
        self.assertEqual(self.reports(files), [])
        _, out = self.run_check(good() | files | {"tools/family.txt": "reports report_movies\n"}, "--only", "reports")
        self.assertIn("exceptions: tools/family.txt: line 1", out)
        self.assertIn("reports: report_movies: no test", out)

    def test_reports_checks_the_readme_itself(self):
        missing = "reports: report_readme: README.md does not name "
        self.assertEqual(self.reports({"README.md": README}), [missing + "Windows 10, Windows 11, Linux, macOS, the log"])
        for old, word in (("10 and ", "Windows 10"), (" and 11", "Windows 11"), ("Linux", "Linux"), ("macOS", "macOS"),
                          ("The log is game.log.", "the log")):
            self.assertEqual(self.reports({"README.md": README + SUPPORT.replace(old, "")}), [missing + word])
        wrapped = SUPPORT.replace("Windows 10 and 11", "Windows 10\nand 11")
        self.assertEqual(self.reports({"README.md": README + wrapped}), [])
        self.assertEqual(self.reports({"README.md": README + SUPPORT.replace("10 and 11", "10/11")}), [])
        files = {"README.md": README, "tools/family.txt": "reports report_readme  no release yet\n"}
        self.assertEqual(self.reports(files), [])

    def test_reports_gates_only_with_the_gate_line(self):
        files = good() | {"tests/a.cpp": TESTED.replace("report_movies", "none")}
        finding = "reports: report_movies: no test in a tests folder and no line in tools/family.txt\n"
        self.assertEqual(self.run_check(files), (0, finding + "check_family: 1 findings\n"))
        self.assertEqual(self.run_check(files, "--gate"), (0, "note: " + finding + "check_family: 0 findings\n"))
        files["tools/family.txt"] = "gate reports  2027-01-02 ABC-1\n"
        self.assertEqual(self.run_check(files, "--gate"), (1, finding + "check_family: 1 findings\n"))
        self.assertEqual(self.run_check(files), (0, finding + "check_family: 1 findings\n"))
        files["tests/a.cpp"] = TESTED
        self.assertEqual(self.run_check(files, "--gate"), (0, "check_family: 0 findings\n"))

    def test_the_gate_line_needs_a_reason_and_an_opt_in_rule(self):
        for line in ("gate reports\n", "gate readme  2027-01-02\n", "gate nothing  2027-01-02\n"):
            code, out = self.run_check(good() | {"tools/family.txt": line}, "--gate")
            self.assertEqual(code, 1, line)
            self.assertIn("exceptions: tools/family.txt: line 1", out)

    def test_the_name_comes_from_origin(self):
        self.git("remote", "add", "origin", "git@example.org:someone/re-other.git")
        self.assertEqual(check_family.Repo(self.root, "").game, "other")

    def test_the_templates_pass(self):
        files = {name: (TEMPLATES / name).read_text(encoding="utf-8")
                 for name in ("CONTRIBUTING.md", "AGENTS.md", *check_family.GITHUB)}
        self.assertEqual(self.run_check(files, "--gate", "--only", "contributing", "agents", "github"),
                         (0, "check_family: 0 findings\n"))

    def test_the_lists_are_those_of_the_templates(self):
        def read(name):
            return (TEMPLATES / name).read_text(encoding="utf-8")
        self.assertEqual(tuple(h for h in check_family.headings(read("CONTRIBUTING.md")) if h.startswith("## ")),
                         check_family.CONTRIBUTING)
        self.assertEqual(tuple(check_family.headings(read("AGENTS.md"))), check_family.AGENTS)
        for name, fields in check_family.FORMS.items():
            self.assertEqual(tuple(re.findall(r"^\s*id: ([\w-]+)", read(f".github/ISSUE_TEMPLATE/{name}"), re.M)), fields)


if __name__ == "__main__":
    unittest.main()
