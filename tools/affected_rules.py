"""Table and settings of tools/affected.py for re-evermore (the engine is a copy of re-playbook templates/tools)."""

from pathlib import Path

EVERYTHING = "*"
ROOT = Path(__file__).resolve().parent.parent

SOURCES = r"(engine|app|launcher|setup|tests|third_party)/.+\.(c|cpp|h)$"  # C++ read for the include graph
# After the folder of the including file (target_include_directories of engine, tests and lakesnes_spc).
INCLUDE_DIRS = ("engine", "app", "launcher", "third_party/snes_dsp", "third_party/lakesnes", "")
TESTS = r"tests/test_[^/]+\.cpp$"  # the test sources, each with its cases; support.cpp and the like implement
CASE = r"^(?:EVERMORE_TEST|EVERMORE_TEST_DATA)\((\w+)\)"
# Tests that start a program beside the test program need all its code. The setup carries engine and launcher.
STARTS = {
    r"tests/test_(app|launcher|reports)\.cpp$": ("app/main.cpp", "launcher/main.cpp"),
    r"tests/test_launcher_program\.cpp$": ("launcher/main.cpp", "app/main.cpp"),
    r"tests/test_setup\.cpp$": ("setup/setup.cpp", "app/main.cpp", "launcher/main.cpp"),
}
SMOKE = ()  # every case without the ROM runs anyway, in one process
# Cases that share a file beside the test program run one after another: the setup cases all install into
# "setup-test Größe" (tests/test_setup.cpp), which each of them empties first.
SERIAL = (r"^setup_(rejects_|round_trip|takes_rom)",)

# The normal build of the project, so --run finds what the work before it has built. The tests start the programs
# beside them: .local/bin, where tools/build.py copies all four.
PROGRAM = {"win32": ".local/bin/evermore_test.exe", "darwin": ".local/bin-mac/evermore_test",
           "linux": ".local/bin-linux/evermore_test"}
BUILD = {"win32": [["uv", "run", "--no-project", "python", "-I", "tools/build.py", "--no-test"]],
         "darwin": [["sh", "tools/build-mac.sh"]], "linux": [["sh", "tools/build-linux.sh"]]}
# --record, Windows only: a Release build of its own with a linker map, which tells what each case ran.
RECORD_DIR = ".local/build-record"
RECORD_PROGRAM = f"{RECORD_DIR}/bin/Release/evermore_test.exe"
RECORD_BUILD = [["cmake", "-S", ".", "-B", RECORD_DIR, "-G", "Visual Studio 17 2022", "-A", "Win32", "-T", "v141_xp",
                 "-DCMAKE_EXE_LINKER_FLAGS_RELEASE=/INCREMENTAL:NO /MAP /OPT:REF /OPT:NOICF",
                 f"-DCMAKE_RUNTIME_OUTPUT_DIRECTORY={ROOT.as_posix()}/{RECORD_DIR}/bin"],
                ["cmake", "--build", RECORD_DIR, "--config", "Release", "--target", "evermore_test", "--", "/nologo",
                 "/v:minimal", "/m:4", "/p:XPDeprecationWarning=false"]]
CACHE = {"win32": ".local/build-xp/CMakeCache.txt", "darwin": ".local/build-mac/CMakeCache.txt",
         "linux": ".local/build-linux/CMakeCache.txt"}
GAME = ".local/roms"  # in the main work tree, read only
GAME_FILE = "Secret of Evermore (Europe).sfc"
# Pictures of failed comparisons into this tree, not beside the ROM of the main one (as tools/test_parallel.py does).
# The results of a run go to a file of their own: .local/bin/test-results.json stays the last full run for progress.py.
ENV = {"EVERMORE_BACKGROUND": "1", "EVERMORE_E2E_OUT": str(ROOT / ".local/e2e"),
       "EVERMORE_TEST_RESULTS": str(ROOT / ".local/affected/test-results.json")}
CASE_TIMEOUT_S = 1900  # the test program ends a case itself after 1800 s (EVERMORE_TEST_TIMEOUT_S)

LAUNCHER_TESTS = ("tests/test_launcher.cpp", "tests/test_launcher_program.cpp", "tests/test_app.cpp",
                  "tests/test_setup.cpp")
PROGRAM_TESTS = (*LAUNCHER_TESTS, "tests/test_reports.cpp")

# (pattern at the start of the path, tests, reason); the first that matches wins. Tests: EVERYTHING, or a tuple of
# test sources and patterns of case names. A C++ source also selects what the record or the include graph gives.
RULES = (
    (r"docs/images/icon\.png$", LAUNCHER_TESTS, "picture built into the launcher"),
    (r"(docs|progress)/|\.github/|\.githooks/|[^/]+\.md$|(.*/)?LICENSE$|NOTICE$|\.clang-format$|(.*/)?\.clang-tidy$|"
     r"\.clang-tidy-befund$|\.editorconfig$|\.gitignore$|\.recomp\.json$|\.decompbuddy\.json$|\.re-allow$|"
     r"\.sauber-basis(-posix)?\.json$|tools/release-notes\.md$", (), "documentation and settings of the checks"),
    (r"(.*/)?CMakeLists\.txt$|cmake/|\.gitattributes$|tests/lsan\.supp$", EVERYTHING, "build system"),
    (r"tests/(main\.cpp|check\.h)$", EVERYTHING, "the test frame"),
    (r"tools/(affected|affected_rules|build|machine|check_names)\.py$|tools/build-(mac|linux)\.sh$", EVERYTHING,
     "builds or runs the tests"),
    (r"tools/", (), "tool, its own tests are tools/test_*.py"),
    (r"tests/playthrough/", ("tests/test_autopilot.cpp", "tests/test_victory_audio.cpp",
                             "^text_language_in_game$"), "route read by the autopilot"),
    # Read as text by the tests (tests/test_launcher.cpp, tests/test_reports.cpp), besides what they run.
    (r"app/options\.cpp$", ("^launcher_covers_every_switch$", "^launcher_covers_every_ini_key$",
                            "^report_portable_without_registry$"), "read as text by the test"),
    (r"(app|engine)/.+\.cpp$", ("^launcher_covers_every_ini_key$", "^report_portable_without_registry$"),
     "read as text by the test"),
    (r"(app|engine|launcher)/.+\.(cpp|h)$", ("^report_portable_without_registry$",), "read as text by the test"),
    (r"launcher/art/", LAUNCHER_TESTS, "picture built into the launcher"),
    (r"(app|launcher)/[^/]+\.(rc|manifest|ico)$", PROGRAM_TESTS, "resource of a program the tests start"),
    (r"setup/portable-readme\.txt$", (), "packed by tools/build_setup.py, no test reads it"),
)
