#include "game/checkpoint.h"

#include <windows.h>

#include <cstdlib>
#include <fstream>
#include <iterator>
#include <vector>

#include "core/log.h"
#include "game/field_stage.h"
#include "game/flow.h"
#include "game/menu_stages.h"
#include "gfx/ppu_dump.h"
#include "scene/pad.h"

namespace evermore::game {
namespace {

constexpr std::size_t kWramSize = 0x20000;
constexpr std::size_t kWramMap = 0x0ADB;  // aktuelle Karte
constexpr int kLogoMap = 0;
constexpr int kTitleMap = 97;
// START des Orakels (slice_oracle.lua, wie tests/test_name_entry.cpp): in den Bildern 2153 und 2154 gedrückt.
constexpr int kOracleStartFrame = 2153;
constexpr int kOracleStartHeld = 2;
// Karten, deren Prüfpunkte tests/test_field.cpp mit der Kartenszene vergleicht (01 bis 73); andere gehen auch,
// sind aber nicht geprüft.
constexpr int kCheckedFieldMaps[] = {49, 2, 50, 3, 70};

std::vector<std::uint8_t> read_file(const std::filesystem::path& p) {
    std::ifstream f(p, std::ios::binary);
    return std::vector<std::uint8_t>(std::istreambuf_iterator<char>(f), {});
}

// "frame" aus state.json (erstes Vorkommen, Bildnummer wie die Szenen sie zählen), -1 wenn es fehlt.
int checkpoint_frame(const std::filesystem::path& dir) {
    const std::vector<std::uint8_t> bytes = read_file(dir / "state.json");
    const std::string text(bytes.begin(), bytes.end());
    const std::string key = "\"frame\":";
    const std::size_t at = text.find(key);
    return at == std::string::npos ? -1 : std::atoi(text.c_str() + at + key.size());
}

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
    wchar_t buf[MAX_PATH] = {};
    const DWORD n = GetEnvironmentVariableW(L"EVERMORE_ORACLE", buf, MAX_PATH);
    if (n > 0 && n < MAX_PATH) return std::filesystem::path(buf);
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
    const std::vector<std::uint8_t> wram = read_file(dir / "wram.bin");
    const int frame = checkpoint_frame(dir);
    if (wram.size() < kWramSize || frame < 0) {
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
