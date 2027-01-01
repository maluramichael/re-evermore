#pragma once
// Minimaler Testrahmen nach re-sacredgold tests/check.h: Jede tests/test_*.cpp registriert Fälle mit
// EVERMORE_TEST(name) { ... } und prüft mit check(bedingung, text). Fälle bekommen den ROM-Ordner als Argument.
// EVERMORE_TEST_DATA(name) für Fälle, die die ROM brauchen: ohne <rom-ordner>/Secret of Evermore (Europe).sfc
// (GitHub-Build, tools/build_setup.py) werden sie übersprungen und als "skipped" gemeldet, nicht als bestanden.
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

// Der laufende Fall kann nicht prüfen, was er prüfen soll (z. B. lokale Emulator-Abzüge fehlen). Er zählt dann als
// übersprungen statt als bestanden, außer eine Prüfung im selben Fall ist fehlgeschlagen. Aufruf: return skip(...).
void skip(const std::string& why);

// Fortschrittszahl für tools/progress.py: done von total unter einem festen Schlüssel. Nur aufrufen, wenn der Fall
// die Zahl selbst nachgewiesen hat.
void progress(const std::string& key, long long done, long long total);

// Ordner, in dem evermore_test.exe liegt (dort liegt nach tools/build.py auch evermore.exe).
std::string exe_dir();

// Folder for the files a person or a tool reads after the run (opcodes.txt, autopilot pictures): EVERMORE_TEST_OUT,
// else exe_dir(). tools/test_parallel.py runs each case from a copy of the exe and sets it to .local/bin.
std::string out_dir();

}  // namespace evermore::test

// name ist ein Bezeichner, kein Ausdruck.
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
