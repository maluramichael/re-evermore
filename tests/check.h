#pragma once
// Minimal test framework after re-sacredgold tests/check.h: every tests/test_*.cpp registers cases with
// EVERMORE_TEST(name) { ... } and checks with check(condition, text). Cases get the ROM folder as argument.
// EVERMORE_TEST_DATA(name) for cases that need the ROM: without <rom folder>/Secret of Evermore (Europe).sfc
// (GitHub build, tools/build_setup.py) they are skipped and reported as "skipped", not as passed.
#include <string>
#include <vector>

namespace evermore::test {

using TestFn = void (*)(const std::string& rom_dir);

struct Registry {
    struct Entry {
        const char* name;
        TestFn fn;
        bool needs_data;
    };
    static std::vector<Entry>& all() {
        static std::vector<Entry> entries;
        return entries;
    }
};

struct Registrar {
    Registrar(const char* name, TestFn fn, bool needs_data = false) {
        Registry::all().push_back({name, fn, needs_data});
    }
};

void check(bool ok, const std::string& what);

// The running case cannot check what it should (e.g. local emulator dumps are missing). It then counts as
// skipped instead of passed, unless a check of the same case has failed. Call: return skip(...).
void skip(const std::string& why);

// Progress number for tools/progress.py: done of total under a fixed key. Call only when the case
// has proven the number itself.
void progress(const std::string& key, long long done, long long total);

// Folder that holds evermore_test.exe (after tools/build.py evermore.exe is there too).
std::string exe_dir();

// Folder for the files a person or a tool reads after the run (opcodes.txt, autopilot pictures): EVERMORE_TEST_OUT,
// else exe_dir(). tools/test_parallel.py runs each case from a copy of the exe and sets it to .local/bin.
std::string out_dir();

}  // namespace evermore::test

// name is an identifier, not an expression.
// NOLINTBEGIN(bugprone-macro-parentheses)
#define EVERMORE_TEST(name)                                                  \
    static void name(const std::string& rom_dir);                            \
    static const ::evermore::test::Registrar name##_registrar(#name, &name); \
    static void name([[maybe_unused]] const std::string& rom_dir)

#define EVERMORE_TEST_DATA(name)                                                   \
    static void name(const std::string& rom_dir);                                  \
    static const ::evermore::test::Registrar name##_registrar(#name, &name, true); \
    static void name([[maybe_unused]] const std::string& rom_dir)
// NOLINTEND(bugprone-macro-parentheses)
