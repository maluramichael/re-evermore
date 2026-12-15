// Jeder Startschalter und jeder ini-Schlüssel der Engine hat ein Bedienelement im Launcher (// HANDBUCH.md Abschnitt
// 11; Vorbild re-nfsu tests/test_launcher.cpp). Der Test liest die Quellen neben dem Testprogramm: ein neuer Schalter
// in app/options.cpp ohne Eintrag in launcher/settings.h macht den Lauf rot. Dass die Kommandozeile des Launchers bei
// der Engine ankommt und die Bedienelemente im Dialog stehen, prüft tests/test_app.cpp.
#include <windows.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <regex>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "check.h"
#include "core/utf8.h"
#include "options.h"
#include "settings.h"

using namespace evermore;
using evermore::test::check;

namespace {

struct Exempt {
    const char* name;
    const char* reason;
};

// Schalter ohne eigenes Bedienelement, je mit Begründung.
constexpr Exempt kSwitchExempt[] = {
    {"-check", "prüft nur die ROM und endet; der Launcher prüft sie selbst mit demselben Code und zeigt das Ergebnis"},
    {"-version", "schreibt die Version ins Protokoll; der Launcher zeigt sie im Fenstertitel"},
    {"-help", "listet die Schalter im Protokoll; im Launcher hat jeder Schalter ein Feld"},
    {"-autopilot-shift", "Testlauf über viele Startverschiebungen (tools/autopilot_sweep.py), nichts für Spieler"},
};

// Lesestellen der Engine in ihrer ini (Abschnitt und Ausdruck für den Schlüssel, wie im Quelltext).
constexpr Exempt kIniCovered[] = {
    {"display L\"mode\"", "Reiter Graphics, Display mode (-mode)"},
    {"game L\"language\"", "Reiter Language, Game language (-lang)"},
    {"keys key.c_str()", "Tastenbelegung: noch ohne Bedienelement, der Reiter Controls zeigt sie nur (offen)"},
    {"keys L\"menu\"", "Reiter Controls, Key of the internal menu (-menukey)"},
    {"launcher L\"rom\"", "ROM-Feld des Launchers: ohne -rom startet evermore.exe mit der ROM aus launcher.ini"},
};

std::filesystem::path repo() {
    return std::filesystem::path(__FILE__).parent_path().parent_path();
}

std::string source(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

// Alle Schalter, die der Parser vergleicht: a == L"-name".
std::vector<std::string> switches_in(const std::string& code) {
    const std::regex pattern("a == L\"(-[a-z-]+)\"");
    std::vector<std::string> names;
    for (std::sregex_iterator it(code.begin(), code.end(), pattern), end; it != end; ++it)
        names.push_back((*it)[1].str());
    return names;
}

std::set<std::string> known_switches() {
    std::set<std::string> known;
    for (const launcher::SwitchControl& c : launcher::kSwitchControls) known.insert(narrow(c.name));
    for (const Exempt& e : kSwitchExempt) known.insert(e.name);
    return known;
}

// Schalter ohne Bedienelement und ohne Ausnahme, leer wenn keiner.
std::string uncovered(const std::vector<std::string>& found) {
    const std::set<std::string> known = known_switches();
    std::string missing;
    for (const std::string& name : found)
        if (known.count(name) == 0) missing += " " + name;
    return missing;
}

std::set<std::string> ini_reads() {
    // ini_read(<Datei>, L"abschnitt", <Schlüssel>[, ...]) aus platform/ini.h; die Datei darf Klammern enthalten.
    const std::regex pattern("ini_read(?:_int)?\\((?:[^,()]|\\([^()]*\\))+, L\"([a-z_]+)\", ((?:[^,()]|\\(\\))+)[,)]");
    std::set<std::string> reads;
    for (const char* dir : {"app", "engine"})
        for (const auto& entry : std::filesystem::recursive_directory_iterator(repo() / dir)) {
            if (entry.path().extension() != ".cpp") continue;
            const std::string code = source(entry.path());
            for (std::sregex_iterator it(code.begin(), code.end(), pattern), end; it != end; ++it)
                reads.insert((*it)[1].str() + " " + (*it)[2].str());
        }
    return reads;
}

std::set<std::wstring> section_keys(const std::wstring& ini) {
    std::vector<wchar_t> buf(8192);
    GetPrivateProfileSectionW(L"launcher", buf.data(), static_cast<DWORD>(buf.size()), ini.c_str());
    std::set<std::wstring> keys;
    for (const wchar_t* p = buf.data(); *p; p += std::wcslen(p) + 1) {
        const std::wstring line = p;
        keys.insert(line.substr(0, line.find(L'=')));
    }
    return keys;
}

}  // namespace

EVERMORE_TEST(launcher_covers_every_switch) {
    const std::string code = source(repo() / "app" / "options.cpp");
    const std::vector<std::string> found = switches_in(code);
    check(found.size() >= 20, "Schalter in app/options.cpp gefunden: " + std::to_string(found.size()));
    check(uncovered(found).empty(), "jeder Schalter hat ein Bedienelement oder eine Ausnahme" + uncovered(found));
    const std::set<std::string> unique(found.begin(), found.end());
    check(
        unique == known_switches() && unique.size() == std::size(launcher::kSwitchControls) + std::size(kSwitchExempt),
        "Tabelle und Ausnahmen nennen keinen Schalter zu viel und keinen doppelt");
    const std::string usage = usage_text();
    std::string unlisted;
    for (const std::string& name : unique)
        if (usage.find(name) == std::string::npos) unlisted += " " + name;
    check(unlisted.empty(), "jeder Schalter steht in -help" + unlisted);
    // Gegenprobe: ein erfundener Schalter im Parser fällt auf.
    const std::string with_new = code + "\n} else if (a == L\"-brandneu\") {\n";
    check(uncovered(switches_in(with_new)) == " -brandneu", "Gegenprobe: -brandneu ohne Bedienelement wird gemeldet");
}

EVERMORE_TEST(launcher_covers_every_ini_key) {
    std::set<std::string> known;
    for (const Exempt& e : kIniCovered) known.insert(e.name);
    const std::set<std::string> reads = ini_reads();
    std::string found;
    for (const std::string& r : reads) found += " [" + r + "]";
    check(reads == known, "die Engine liest genau die bekannten ini-Schlüssel:" + found);
}

EVERMORE_TEST(launcher_ini_has_every_control) {
    // launcher.ini: je Bedienelement genau ein Schlüssel und alle Werte überstehen Speichern und Lesen. Ausgenommen
    // sind die Schalter, die nur für einen Start gelten.
    const auto file = std::filesystem::temp_directory_path() /
                      ("re-evermore-test-launcher-" + std::to_string(GetCurrentProcessId()) + ".ini");
    std::error_code ec;
    std::filesystem::remove(file, ec);
    launcher::Settings st;
    st.skip_intro = false;
    st.hz = 1;
    st.mode = 3;
    st.borders = 1;
    st.integer = false;
    st.menu_key = L"F11";
    st.wide = false;
    st.hud = 1;
    st.ui_scale = 3;
    st.renderer = 1;
    st.room = 5;
    st.start = L"72-erste-spielbare-karte";
    st.goto_frame = 70;
    st.keys_file = L"C:\\k eys.txt";
    st.speed = 4;
    st.load = 2;
    st.sram = L"C:\\a.srm";
    st.shot = L"C:\\a.bmp";
    st.shot_at = 12;
    st.shots = L"1,2,3";
    st.quit = L"1.5";
    st.background = true;
    st.autopilot = L"C:\\route";
    st.god_mode = true;
    st.showcase = true;
    st.showcase_window = L"0,0,800,600";
    st.showcase_speed = L"4";
    st.showcase_sound = true;
    st.showcase_hold = true;
    st.showcase_record = L"C:\\video.mp4";
    launcher::save_settings(file.wstring(), L"C:\\rom.sfc", st);
    std::set<std::wstring> expected, once;
    for (const launcher::SwitchControl& c : launcher::kSwitchControls)
        c.ini_key ? expected.insert(c.ini_key) : once.insert(c.name);
    check(once == std::set<std::wstring>{L"-shot", L"-shot-at", L"-shots", L"-quit", L"-background", L"-autopilot",
                                         L"-showcase", L"-showcase-window", L"-showcase-speed", L"-showcase-sound",
                                         L"-showcase-hold", L"-showcase-record", L"-godmode"},
          "nur für einen Start: Aufnahmen, -quit, -background, -godmode, -autopilot und das Schaufenster");
    check(section_keys(file.wstring()) == expected, "Schlüssel in launcher.ini wie in der Schaltertabelle");
    const launcher::Settings back = launcher::read_settings(file.wstring());
    check(back.shot.empty() && back.shot_at < 0 && back.shots.empty() && back.quit.empty() && !back.background &&
              back.autopilot.empty() && !back.showcase && back.showcase_window.empty() && back.showcase_speed.empty() &&
              !back.showcase_sound && !back.showcase_hold && !back.god_mode && back.showcase_record.empty(),
          "Einmal-Felder sind beim nächsten Start leer");
    st.shot.clear();
    st.shot_at = -1;
    st.shots.clear();
    st.quit.clear();
    st.background = false;
    st.autopilot.clear();
    st.showcase = false;
    st.showcase_window.clear();
    st.showcase_speed.clear();
    st.showcase_sound = false;
    st.showcase_hold = false;
    st.showcase_record.clear();
    st.god_mode = false;
    check(launcher::engine_args(L"x", back) == launcher::engine_args(L"x", st),
          "alles andere gelesen wie gespeichert: gleiche Kommandozeile");
    std::filesystem::remove(file, ec);
}

EVERMORE_TEST(launcher_rc_numbers_match_the_constants) {
    // Die Ressourcendatei kennt diese Bedienelemente nur als Zahl (launcher_resource.h, Begründung dort).
    const std::string rc = source(repo() / "launcher" / "launcher.rc");
    for (const int id : {kMenuKeyControl, kMenuKeyLabel, kWideControl, kHudControl, kHudLabel, kUiScaleControl,
                         kUiScaleLabel, kLanguageControl, kLanguageLabel}) {
        const std::string token = " " + std::to_string(id) + ",";
        const bool once =
            rc.find(token) != std::string::npos && rc.find(token, rc.find(token) + 1) == std::string::npos;
        check(once, "launcher.rc nennt " + std::to_string(id) + " genau einmal");
    }
}
