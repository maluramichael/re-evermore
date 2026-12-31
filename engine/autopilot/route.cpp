#include "autopilot/route.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <fstream>
#include <iterator>
#include <sstream>
#include <utility>

#include "core/strings.h"
#include "core/utf8.h"
#include "game/input.h"
#include "scene/actors.h"

namespace evermore::autopilot {
namespace {

constexpr std::array<std::pair<std::string_view, menu::RingCommand>, 5> kEntries = {{
    {"player-status", menu::RingCommand::BoyStatus},
    {"weapon-skill", menu::RingCommand::WeaponSkill},
    {"targeting", menu::RingCommand::Targeting},
    {"window-prefs", menu::RingCommand::WindowPrefs},
    {"control-prefs", menu::RingCommand::ControlPrefs},
}};

// Numbers of the items as in the inventory from $2315 on.
constexpr std::array<std::pair<std::string_view, int>, 2> kItems = {{{"petals", 0}, {"nectar", 1}}};

constexpr std::string_view kLimit = "limit=";

using Words = std::vector<std::string>;

bool number(const std::string& text, int& out, int base = 10) {
    const char* end = text.data() + text.size();
    const auto [stop, ec] = std::from_chars(text.data(), end, out, base);
    return ec == std::errc{} && stop == end && !text.empty() && out >= 0;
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
        if (kind == "choice") return c.kind = Kind::Choice, true;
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

bool cross(const Words& w, Goal& g) {
    return w.size() == 5 && number(w[1], g.edge.x) && number(w[2], g.edge.y) && number(w[3], g.x) && number(w[4], g.y);
}

bool figure_number(const std::string& text, int& out) {
    return number(text, out) && out < actors::kNpcCount;
}

bool talk(const Words& w, Goal& g) {
    return w.size() == 2 && figure_number(w[1], g.figure);
}

// goto: zwei Zahlen oder der Name eines Wegpunkts, dann wie bei walk ein optionales until.
bool go(const Words& w, Goal& g, const Points& points) {
    if (w.size() < 2) return false;
    std::size_t at = 3;
    if (w.size() >= 3 && (w[1] == "exit" || w[1] == "object")) {
        g.object = w[1] == "object";
        if (!number(w[2], g.trigger) || g.trigger < 0) return false;
    } else if (w.size() >= 3 && w[1] == "figure") {
        if (!figure_number(w[2], g.figure)) return false;
    } else if (w.size() >= 3 && number(w[1], g.x) && number(w[2], g.y)) {
    } else if (const auto found = points.find(w[1]); found != points.end()) {
        g.x = found->second.first;
        g.y = found->second.second;
        at = 2;
    } else {
        return false;
    }
    if (at == w.size()) return true;
    g.until = true;
    return w[at] == "until" && condition(w, at + 1, g.condition);
}

bool ring_entry(const Words& w, Goal& g) {
    if (w.size() != 2) return false;
    for (const auto& [name, command] : kEntries)
        if (w[1] == name) return g.entry = command, g.name = w[1], true;
    return false;
}

bool item(const Words& w, Goal& g) {
    const bool counted = w.size() == 3 && g.verb != Verb::Use;
    if (counted ? !number(w[2], g.count) || g.count == 0 : w.size() != 2 || g.verb == Verb::Heal) return false;
    for (const auto& [name, number] : kItems)
        if (w[1] == name) return g.value = number, g.name = w[1], true;
    return false;
}

bool press(const Words& w, Goal& g) {
    if (w.size() < 4 || w[2] != "until") return false;
    const auto button = game::pad_from_name(w[1]);
    if (!button) return false;
    g.button = *button;
    return condition(w, 3, g.condition);
}

bool lone_condition(const Words& w, Goal& g) {
    return condition(w, 1, g.condition);
}

bool is_direction(Pad p) {
    return p == Pad::Up || p == Pad::Down || p == Pad::Left || p == Pad::Right;
}

bool fight(const Words& w, Goal& g) {
    if (w.size() > 6 && w[1] == "from") {
        const auto direction = game::pad_from_name(w[4]);
        if (!number(w[2], g.x) || !number(w[3], g.y) || !direction || !is_direction(*direction)) return false;
        g.stand = true;
        g.button = *direction;
        return w[5] == "until" && condition(w, 6, g.condition);
    }
    return w.size() > 2 && w[1] == "until" && condition(w, 2, g.condition);
}

bool weapon(const Words& w, Goal& /*g*/) {
    return w.size() == 2 && w[1] == "bazooka";
}

bool avoid(const Words& w, Goal& /*g*/) {
    return w.size() == 2 && w[1] == "triggers";
}

bool step(const Words& w, Goal& g) {
    return w.size() == 2 && number(w[1], g.value);
}

bool named(const Words& w, Goal& g) {
    if (w.size() != 2) return false;
    g.name = w[1];
    return true;
}

struct Grammar {
    std::string_view verb;
    Verb goal;
    bool (*rest)(const Words&, Goal&);  // reads the words behind the verb, false for a bad line
};

constexpr Grammar kGrammar[] = {
    {"wait", Verb::Wait, lone_condition},
    {"expect", Verb::Expect, lone_condition},
    {"only", Verb::Only, lone_condition},
    {"press", Verb::Press, press},
    {"walk", Verb::Walk, walk},
    {"cross", Verb::Cross, cross},
    {"talk", Verb::Talk, talk},
    {"ring", Verb::Ring, ring_entry},
    {"weapon", Verb::Weapon, weapon},
    {"trade", Verb::Trade, item},
    {"use", Verb::Use, item},
    {"heal", Verb::Heal, item},
    {"avoid", Verb::Avoid, avoid},
    {"fight", Verb::Fight, fight},
    {"step", Verb::Step, step},
    {"name", Verb::Name, named},
    {"shot", Verb::Shot, named},
    {"mapshot", Verb::MapShot, named},
};

bool goal(const Words& w, Goal& g, const Points& points) {
    if (w.front() == "goto") return g.verb = Verb::Goto, go(w, g, points);
    for (const Grammar& line : kGrammar)
        if (line.verb == w.front()) return g.verb = line.goal, line.rest(w, g);
    return false;
}

}  // namespace

std::optional<Section> parse_section(const std::string& name, std::string_view text, std::string& error,
                                     Points* shared) {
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
                return std::nullopt;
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
            return std::nullopt;
        }
        section.goals.push_back(std::move(g));
    }
    return section;
}

std::optional<std::vector<Section>> load_route(const std::filesystem::path& folder, std::string& error) {
    std::vector<std::filesystem::path> files;
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator(folder, ec))
        if (entry.path().extension() == ".route") files.push_back(entry.path());
    if (ec || files.empty()) {
        error = "Route: keine .route-Datei in " + narrow(folder.wstring());
        return std::nullopt;
    }
    std::sort(files.begin(), files.end());
    std::vector<Section> route;
    Points points;
    for (const std::filesystem::path& file : files) {
        std::ifstream in(file, std::ios::binary);
        std::ostringstream text;
        text << in.rdbuf();
        if (!in) {
            error = "Route: nicht lesbar: " + narrow(file.wstring());
            return std::nullopt;
        }
        auto section = parse_section(narrow(file.stem().wstring()), text.str(), error, &points);
        if (!section) return std::nullopt;
        route.push_back(std::move(*section));
    }
    return route;
}

}  // namespace evermore::autopilot
