#include "game/checkpoint.h"

#include <charconv>
#include <string_view>
#include <vector>

#include "core/log_line.h"
#include "game/devstate.h"
#include "game/field_stage.h"
#include "game/flow.h"
#include "game/menu_stages.h"
#include "gfx/ppu_dump.h"
#include "platform/win32_util.h"
#include "re/file.h"
#include "scene/pad.h"
#include "script/memory.h"

namespace evermore::game {
namespace {

constexpr std::size_t kWramMap = 0x0ADB;  // aktuelle Karte
constexpr int kLogoMap = 0;
constexpr int kTitleMap = 97;
// START des Orakels (slice_oracle.lua): trace.csv zeigt ihn in den Bildern 2153 und 2154; das Spiel liest ihn jeweils
// in der Austastlücke davor, also in den Schritten ab Bild 2152 und 2153 (Regel in tests/support.h, kSliceStartStep).
// So blendet der Titel wie im Orakel ab Bild 2157 aus.
constexpr int kOracleStartFrame = 2152;
constexpr int kOracleStartHeld = 2;
// Karten, deren Prüfpunkte tests/test_field.cpp mit der Kartenszene vergleicht (01 bis 73); andere gehen auch,
// sind aber nicht geprüft.
constexpr int kCheckedFieldMaps[] = {49, 2, 50, 3, 70};

}  // namespace

int checkpoint_frame(const std::filesystem::path& dir) {
    std::string bytes;
    if (!re::read_file((dir / "state.json").u8string(), &bytes)) return -1;
    const std::string_view text = bytes;
    constexpr std::string_view kKey = "\"frame\":";
    std::size_t at = text.find(kKey);
    if (at == std::string_view::npos) return -1;
    at += kKey.size();
    while (at < text.size() && text[at] == ' ') ++at;
    int frame = -1;
    const auto [end, ec] = std::from_chars(text.data() + at, text.data() + text.size(), frame);
    // The start replays the frames one by one: a number from a broken file must not keep it busy for hours.
    const bool usable = frame >= 0 && static_cast<std::size_t>(frame) <= kMaxDevStateInputs;
    return ec == std::errc() && end != text.data() + at && usable ? frame : -1;
}

namespace {

bool checked_field_map(int map) {
    for (const int m : kCheckedFieldMaps)
        if (m == map) return true;
    return false;
}

// Ablauf ab dem Einschalten mit dem START des Orakels bis Bild frame.
std::unique_ptr<Scene> replay_boot(const GameData& data, int frame) {
    Flow flow(data, std::make_unique<BootStage>(data));
    while (flow.scene().frame() < frame) {
        const int f = flow.scene().frame();
        const bool start = f >= kOracleStartFrame && f < kOracleStartFrame + kOracleStartHeld;
        flow.step(start ? static_cast<std::uint16_t>(Pad::Start) : std::uint16_t{0});
        if (flow.ticks() > static_cast<std::size_t>(frame)) break;  // Bildzahl bleibt stehen (Ende von BootScene)
    }
    return flow.scene().clone();
}

}  // namespace

std::filesystem::path oracle_root(const std::filesystem::path& rom_file) {
    const std::wstring env = environment_variable(L"EVERMORE_ORACLE");
    if (!env.empty()) return std::filesystem::path(env);
    return rom_file.parent_path().parent_path() / "oracle";
}

std::filesystem::path find_checkpoint(const std::filesystem::path& root, const std::string& name) {
    std::error_code ec;
    if (name.empty() || !std::filesystem::is_directory(root, ec)) return {};
    if (std::filesystem::is_directory(root / name, ec)) return root / name;
    for (auto it = std::filesystem::directory_iterator(root, ec); !ec && it != std::filesystem::directory_iterator();
         it.increment(ec)) {
        const std::string dir = it->path().filename().string();
        const std::size_t dash = dir.find('-');
        if (it->is_directory() && dash != std::string::npos && dir.substr(dash + 1) == name) return it->path();
    }
    return {};
}

std::unique_ptr<Scene> scene_from_checkpoint(GameData& data, const std::filesystem::path& dir, std::string& error) {
    const std::string name = dir.filename().string();
    std::string bytes;
    const int frame = checkpoint_frame(dir);
    const bool found = re::read_file((dir / "wram.bin").u8string(), &bytes);
    const std::vector<std::uint8_t> wram(bytes.begin(), bytes.end());
    if (!found || wram.size() < script::kWramSize || frame < 0) {
        error = "checkpoint " + name + ": wram.bin or state.json missing";
        return nullptr;
    }
    const int map = wram[kWramMap];
    if (map == kLogoMap || map == kTitleMap) return replay_boot(data, frame);
    PpuState base;
    bool static_frame = false;
    if (!load_oracle_checkpoint(dir.wstring(), base, static_frame, error)) {
        error = "checkpoint " + name + ": " + error;
        return nullptr;
    }
    data.load_room(map);
    if (!checked_field_map(map)) log_line("Prüfpunkt " + name + ": Karte " + std::to_string(map) + " ungeprüft");
    return std::make_unique<FieldStage>(data, *data.room(map), frame, wram, base);
}

}  // namespace evermore::game
