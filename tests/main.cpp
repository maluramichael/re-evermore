// evermore_test.exe <rom-ordner> [filter]: führt alle registrierten Fälle aus (optional nur Namen mit filter).
// Ohne Filter schreibt der Lauf test-results.json neben die Exe: Ergebnis je Fall und die Fortschrittszahlen
// (progress), Grundlage für tools/progress.py. Läuft kein Fall (Filter ohne Treffer, nichts gelinkt), ist das ein
// Fehler; die Schlusszeile nennt die Zahl der gelaufenen Fälle. Hängt ein Fall länger als EVERMORE_TEST_TIMEOUT_S
// Sekunden (Vorgabe 1800, 0 aus), endet der Prozess mit 124.
#include <windows.h>

#ifdef _DEBUG
#include <crtdbg.h>
#endif
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <exception>
#include <filesystem>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "check.h"
#include "platform/win32_util.h"
#include "re/leak_check.h"
#include "support.h"

namespace evermore::test {
namespace {
int g_failures = 0;
bool g_skip = false;
std::map<std::string, std::pair<long long, long long>> g_progress;

std::string json_escape(const std::string& s) {
    std::string o;
    for (char c : s) {
        if (c == '"' || c == '\\') o += '\\';
        if (static_cast<unsigned char>(c) < 0x20) continue;
        o += c;
    }
    return o;
}

}  // namespace

// Im ANSI-Zeichensatz wie rom_dir (tests/support.h), damit Tests beides zusammensetzen können.
std::string exe_dir() {
    return std::filesystem::path(evermore::exe_dir()).string();
}

std::string results_file() {
    return exe_dir() + "\\test-results.json";
}

namespace {

void write_results(const std::vector<std::pair<std::string, bool>>& cases, const std::vector<std::string>& skipped) {
    const std::string path = results_file();
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return;
    std::fprintf(f, "{\n  \"failures\": %d,\n  \"cases\": {", g_failures);
    for (size_t i = 0; i < cases.size(); ++i)
        std::fprintf(f, "%s\n    \"%s\": %s", i ? "," : "", json_escape(cases[i].first).c_str(),
                     cases[i].second ? "true" : "false");
    std::fprintf(f, "\n  },\n  \"skipped\": [");
    for (size_t i = 0; i < skipped.size(); ++i)
        std::fprintf(f, "%s\n    \"%s\"", i ? "," : "", json_escape(skipped[i]).c_str());
    std::fprintf(f, "\n  ],\n  \"progress\": {");
    size_t i = 0;
    for (const auto& kv : g_progress)
        std::fprintf(f, "%s\n    \"%s\": [%lld, %lld]", i++ ? "," : "", json_escape(kv.first).c_str(), kv.second.first,
                     kv.second.second);
    std::fprintf(f, "\n  }\n}\n");
    std::fclose(f);
    std::printf("Ergebnisse: %s\n", path.c_str());
}

}  // namespace

void check(bool ok, const std::string& what) {
    std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
    if (!ok) ++g_failures;
}

void skip(const std::string& why) {
    std::printf("skip %s\n", why.c_str());
    g_skip = true;
}

void progress(const std::string& key, long long done, long long total) {
    g_progress[key] = {done, total};
    std::printf("     Fortschritt %s: %lld von %lld\n", key.c_str(), done, total);
}

}  // namespace evermore::test

// Harte Speichergrenze für den Testlauf (Job Object, gilt auch für gestartete Kindprozesse): Ein Test hat einmal
// 105 GB belegt, während der Auftraggeber auf dem Rechner spielte. Vorgabe 4 GB, mit EVERMORE_TEST_MEM_MB änderbar. Der
// Job lebt bis zum Prozessende, der Griff wird absichtlich nicht geschlossen.
void limit_test_memory() {
    std::size_t mb = 4096;
    if (const std::wstring v = evermore::environment_variable(L"EVERMORE_TEST_MEM_MB"); !v.empty())
        mb = static_cast<std::size_t>(std::wcstoull(v.c_str(), nullptr, 10));
    HANDLE job = CreateJobObjectW(nullptr, nullptr);
    if (!job || mb == 0) return;
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION info{};
    info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_PROCESS_MEMORY;
    info.ProcessMemoryLimit = mb * 1024 * 1024;
    if (!SetInformationJobObject(job, JobObjectExtendedLimitInformation, &info, sizeof(info)) ||
        !AssignProcessToJobObject(job, GetCurrentProcess()))
        std::printf("     Hinweis: Speichergrenze nicht gesetzt (Fehler %lu)\n", GetLastError());
}

// CRT-Meldungen (assert, Iteratorprüfung, /RTC1, abort, Absturz) nach stderr statt in ein Fenster: ein Dialog hielte
// den unbeaufsichtigten Lauf an und käme in den Vordergrund (HANDBUCH.md Abschnitte 18 und 26, wie quiet_crt in
// common/src/test_main.cpp).
void quiet_crt() {
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    _set_error_mode(_OUT_TO_STDERR);
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
#ifdef _DEBUG
    for (const int kind : {_CRT_ERROR, _CRT_ASSERT}) {
        _CrtSetReportMode(kind, _CRTDBG_MODE_FILE);
        _CrtSetReportFile(kind, _CRTDBG_FILE_STDERR);
    }
#endif
}

// Zeitgrenze je Fall wie in common/src/test_main.cpp: ein hängender Fall hielte sonst Build und Pre-Push auf. Die
// letzte Zeile "== <fall>" nennt den Schuldigen.
void CALLBACK time_up(void*, BOOLEAN) {
    std::fputs("FAIL Zeitgrenze überschritten\n", stdout);
    std::fflush(stdout);
    TerminateProcess(GetCurrentProcess(), 124);
}

unsigned long timeout_ms() {
    const std::wstring v = evermore::environment_variable(L"EVERMORE_TEST_TIMEOUT_S");
    const unsigned long seconds = v.empty() ? 1800 : std::wcstoul(v.c_str(), nullptr, 10);
    return seconds > 4000000 ? 4000000000UL : seconds * 1000;
}

int main(int argc, char** argv) {
    using namespace evermore::test;
    quiet_crt();
    limit_test_memory();
    const std::string game = argc > 1 ? argv[1] : ".local/roms";
    const std::string filter = argc > 2 ? argv[2] : "";
    // ROM vorhanden? Ohne sie laufen nur die Fälle, die keine brauchen (EVERMORE_TEST_DATA, check.h).
    const DWORD attr = GetFileAttributesW(rom_file(game).c_str());
    const bool have_data = attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY);
    if (!have_data) std::printf("Keine ROM in %s: Fälle mit ROM-Daten werden übersprungen\n", game.c_str());
    std::vector<std::pair<std::string, bool>> cases;
    std::vector<std::string> skipped;
    // Vor einem vollen Lauf das alte Ergebnis löschen: nach einem Abbruch darf kein alter Stand aufgezeichnet werden.
    if (filter.empty()) std::remove(results_file().c_str());
    const unsigned long limit = timeout_ms();
    for (const Registry::Entry& e : Registry::all()) {
        if (!filter.empty() && std::string(e.name).find(filter) == std::string::npos) continue;
        if (e.needs_data && !have_data) {
            std::printf("== %s (übersprungen, braucht die ROM)\n", e.name);
            skipped.push_back(e.name);
            continue;
        }
        std::printf("== %s\n", e.name);
        std::fflush(stdout);
        HANDLE timer = nullptr;
        if (limit) CreateTimerQueueTimer(&timer, nullptr, time_up, nullptr, limit, 0, WT_EXECUTEONLYONCE);
        const int before = g_failures;
        // Im Leck-Build (tools/check.ps1 -Only leak) läuft jeder Fall zweimal: er muss wiederholbar sein.
        const long long leaked = re::leaked_bytes([&] {
            g_skip = false;
            try {
                e.fn(game);
            } catch (const std::exception& ex) {
                check(false, std::string(e.name) + ": Ausnahme: " + ex.what());
            }
        });
        if (leaked > 0) check(false, std::string(e.name) + ": Speicherleck, " + std::to_string(leaked) + " Byte");
        if (timer) DeleteTimerQueueTimer(nullptr, timer, nullptr);
        if (g_skip && g_failures == before) {
            skipped.push_back(e.name);
            continue;
        }
        cases.emplace_back(e.name, g_failures == before);
    }
    // Ein Lauf, in dem nichts lief, ist kein grüner Lauf.
    if (cases.empty() && skipped.empty()) check(false, "kein Testfall lief");
    std::printf("%s (%zu Fälle gelaufen, %d Fehler, %zu übersprungen)\n", g_failures ? "FEHLGESCHLAGEN" : "BESTANDEN",
                cases.size(), g_failures, skipped.size());
    if (filter.empty()) write_results(cases, skipped);
    return g_failures ? 1 : 0;
}
