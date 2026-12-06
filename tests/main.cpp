// evermore_test.exe <rom-ordner> [filter]: führt alle registrierten Fälle aus (optional nur Namen mit filter).
// Ohne Filter schreibt der Lauf test-results.json neben die Exe: Ergebnis je Fall und die Fortschrittszahlen
// (progress), Grundlage für tools/progress.py.
#include <windows.h>

#include <cstdio>
#include <exception>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "check.h"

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

std::string exe_dir() {
    char buf[MAX_PATH] = {};
    DWORD n = GetModuleFileNameA(nullptr, buf, MAX_PATH);
    std::string p(buf, n);
    size_t cut = p.find_last_of("\\/");
    return cut == std::string::npos ? std::string(".") : p.substr(0, cut);
}

namespace {

void write_results(const std::vector<std::pair<std::string, bool>>& cases, const std::vector<std::string>& skipped) {
    const std::string path = exe_dir() + "\\test-results.json";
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

int main(int argc, char** argv) {
    using namespace evermore::test;
    const std::string game = argc > 1 ? argv[1] : ".local/roms";
    const std::string filter = argc > 2 ? argv[2] : "";
    // ROM vorhanden? Ohne sie laufen nur die Fälle, die keine brauchen (EVERMORE_TEST_DATA, check.h).
    const DWORD attr = GetFileAttributesA((game + "/Secret of Evermore (Europe).sfc").c_str());
    const bool have_data = attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY);
    if (!have_data) std::printf("Keine ROM in %s: Fälle mit ROM-Daten werden übersprungen\n", game.c_str());
    std::vector<std::pair<std::string, bool>> cases;
    std::vector<std::string> skipped;
    for (const Registry::Entry& e : Registry::all()) {
        if (!filter.empty() && std::string(e.name).find(filter) == std::string::npos) continue;
        if (e.needs_data && !have_data) {
            std::printf("== %s (übersprungen, braucht die ROM)\n", e.name);
            skipped.push_back(e.name);
            continue;
        }
        std::printf("== %s\n", e.name);
        const int before = g_failures;
        g_skip = false;
        try {
            e.fn(game);
        } catch (const std::exception& ex) {
            check(false, std::string(e.name) + ": Ausnahme: " + ex.what());
        }
        if (g_skip && g_failures == before) {
            skipped.push_back(e.name);
            continue;
        }
        cases.emplace_back(e.name, g_failures == before);
    }
    std::printf("%s (%d Fehler, %zu übersprungen)\n", g_failures ? "FEHLGESCHLAGEN" : "BESTANDEN", g_failures,
                skipped.size());
    if (filter.empty()) write_results(cases, skipped);
    return g_failures ? 1 : 0;
}
