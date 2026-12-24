#include "autopilot/route.h"
#include "core/from_chars.h"

#include <algorithm>
#include <array>
#include <fstream>
#include <iterator>
#include <sstream>
#include <utility>

#include "core/strings.h"
#include "core/utf8.h"
#include "game/input.h"
#include "re/filesystem.h"
#include "re/optional.h"
#include "re/string_view.h"
#include "scene/actors.h"

namespace evermore {
namespace autopilot {
namespace {

constexpr std::array<std::pair<re::string_view, menu::RingCommand>, 5> kEntries = {{
    {"player-status", menu::RingCommand::BoyStatus},
    {"weapon-skill", menu::RingCommand::WeaponSkill},
    {"targeting", menu::RingCommand::Targeting},
    {"window-prefs", menu::RingCommand::WindowPrefs},
    {"control-prefs", menu::RingCommand::ControlPrefs},
}};

constexpr re::string_view kLimit = "limit=";

using Words = std::vector<std::string>;

bool number(const std::string& text, int& out, int base = 10) {
    const char* end = text.data() + text.size();
    const FromCharsResult parsed = from_chars(text.data(), end, out, base);
    return parsed.ec == std::errc{} && parsed.ptr == end && !text.empty() && out >= 0;
}

// Bedingung ab words[at]; sie muss die Zeile beenden.
bool condition(const Words& words, std::size_t at, Condition& c) {
    if (at >= words.size()) return false;
    const std::string& kind = words[at];
    const std::size_t rest = words.size() - at - 1;
    using Kind = Condition::Kind;
    if (rest == 0) {
        if (kind == "press-start") return c.kind = Kind::PressStart, true;
        if (kind == "name-entry") return c.kind = Kind::NameEntry, true;
        if (kind == "control") return c.kind = Kind::Control, true;
        if (kind == "no-enemies") return c.kind = Kind::NoEnemies, true;
        return false;
    }
    if (rest == 1) {
        if (kind == "map")
            c.kind = Kind::Map;
        else if (kind == "song")
            c.kind = Kind::Song;
        else if (kind == "frames")
            c.kind = Kind::Frames;
        else
            return false;
        return number(words[at + 1], c.value);
    }
    int address = 0;
    if (rest != 2 || kind != "word" || !number(words[at + 1], address, 16) || address > 0xFFFF) return false;
    c.kind = Kind::Word;
    c.address = static_cast<std::uint16_t>(address);
    return number(words[at + 2], c.value);
}

bool walk(const Words& w, Goal& g) {
    if (w.size() < 3 || !number(w[1], g.x) || !number(w[2], g.y)) return false;
    std::size_t at = 3;
    if (at < w.size() && (w[at] == "x" || w[at] == "y")) g.x_first = w[at++] == "x";
    if (at == w.size()) return true;
    g.until = true;
    return w[at] == "until" && condition(w, at + 1, g.condition);
}

// goto: zwei Zahlen oder der Name eines Wegpunkts, dann wie bei walk ein optionales until.
bool go(const Words& w, Goal& g, const Points& points) {
    if (w.size() < 2) return false;
    std::size_t at = 3;
    if (w.size() >= 3 && (w[1] == "exit" || w[1] == "object")) {
        g.object = w[1] == "object";
        if (!number(w[2], g.trigger) || g.trigger < 0) return false;
    } else if (w.size() >= 3 && w[1] == "figure") {
        if (!number(w[2], g.figure) || g.figure < 0 || g.figure >= actors::kNpcCount) return false;
    } else if (w.size() >= 3 && number(w[1], g.x) && number(w[2], g.y)) {
    } else {
        const auto found = points.find(w[1]);
        if (found == points.end()) return false;
        g.x = found->second.first;
        g.y = found->second.second;
        at = 2;
    }
    if (at == w.size()) return true;
    g.until = true;
    return w[at] == "until" && condition(w, at + 1, g.condition);
}

bool ring_entry(const Words& w, Goal& g) {
    if (w.size() != 2) return false;
    for (const auto& kv : kEntries) {
        const auto& name = kv.first;
        const auto& command = kv.second;
        if (w[1] == name) return g.entry = command, g.name = w[1], true;
    }
    return false;
}

bool press(const Words& w, Goal& g) {
    if (w.size() < 4 || w[2] != "until") return false;
    const auto button = game::pad_from_name(w[1]);
    if (!button) return false;
    g.button = *button;
    return condition(w, 3, g.condition);
}

bool goal(const Words& w, Goal& g, const Points& points) {
    const std::string& verb = w.front();
    if (verb == "wait") return g.verb = Verb::Wait, condition(w, 1, g.condition);
    if (verb == "expect") return g.verb = Verb::Expect, condition(w, 1, g.condition);
    if (verb == "only") return g.verb = Verb::Only, condition(w, 1, g.condition);
    if (verb == "press") return g.verb = Verb::Press, press(w, g);
    if (verb == "walk") return g.verb = Verb::Walk, walk(w, g);
    if (verb == "goto") return g.verb = Verb::Goto, go(w, g, points);
    if (verb == "ring") return g.verb = Verb::Ring, ring_entry(w, g);
    if (verb == "weapon") return g.verb = Verb::Weapon, w.size() == 2 && w[1] == "bazooka";
    if (verb == "fight") return g.verb = Verb::Fight, w.size() > 2 && w[1] == "until" && condition(w, 2, g.condition);
    if (verb == "step") return g.verb = Verb::Step, w.size() == 2 && number(w[1], g.value);
    if (verb == "name" || verb == "shot" || verb == "mapshot") {
        g.verb = verb == "name" ? Verb::Name : (verb == "shot" ? Verb::Shot : Verb::MapShot);
        if (w.size() != 2) return false;
        g.name = w[1];
        return true;
    }
    return false;
}

}  // namespace

re::optional<Section> parse_section(const std::string& name, re::string_view text, std::string& error, Points* shared) {
    Points own;
    Points& points = shared ? *shared : own;
    Section section{name, {}, {}};
    std::istringstream in{std::string(text)};
    int number_of_line = 0;
    for (std::string line; std::getline(in, line);) {
        ++number_of_line;
        std::istringstream cells(line.substr(0, line.find('#')));
        Words words{std::istream_iterator<std::string>(cells), std::istream_iterator<std::string>()};
        if (words.empty()) continue;
        if (words.front() == "gap" && words.size() > 1) {
            std::string message = words[1];
            for (std::size_t i = 2; i < words.size(); ++i) message += " " + words[i];
            section.known_gaps.push_back(message);
            continue;
        }
        if (words.front() == "point") {
            Goal at;
            if (words.size() != 4 || !number(words[2], at.x) || !number(words[3], at.y)) {
                error = "Route: unverständliche Zeile " + name + ":" + std::to_string(number_of_line) + ": " + line;
                return re::nullopt;
            }
            points[words[1]] = {at.x, at.y};
            continue;
        }
        Goal g;
        g.line = name + ":" + std::to_string(number_of_line) + ":";
        for (const std::string& word : words) g.line += " " + word;
        bool ok = true;
        if (starts_with(words.back(), kLimit)) {
            ok = number(words.back().substr(kLimit.size()), g.limit) && g.limit > 0;
            words.pop_back();
        }
        if (!ok || words.empty() || !goal(words, g, points)) {
            error = "Route: unverständliche Zeile " + g.line;
            return re::nullopt;
        }
        section.goals.push_back(std::move(g));
    }
    return section;
}

re::optional<std::vector<Section>> load_route(const re::fs::path& folder, std::string& error) {
    std::vector<re::fs::path> files;
    std::error_code ec;
    for (const auto& entry : re::fs::directory_iterator(folder, ec))
        if (entry.path().extension() == ".route") files.push_back(entry.path());
    if (ec || files.empty()) {
        error = "Route: keine .route-Datei in " + narrow(folder.wstring());
        return re::nullopt;
    }
    std::sort(files.begin(), files.end());
    std::vector<Section> route;
    Points points;
    for (const re::fs::path& file : files) {
        std::ifstream in(file, std::ios::binary);
        std::ostringstream text;
        text << in.rdbuf();
        if (!in) {
            error = "Route: nicht lesbar: " + narrow(file.wstring());
            return re::nullopt;
        }
        auto section = parse_section(narrow(file.stem().wstring()), text.str(), error, &points);
        if (!section) return re::nullopt;
        route.push_back(std::move(*section));
    }
    return route;
}

}  // namespace autopilot
}  // namespace evermore
