#include "e2e_trace.h"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>

#include "core/bytes.h"
#include "game/checkpoint.h"
#include "script/memory.h"
#include "support.h"

namespace evermore::test {
namespace {

int column(const std::string& header, std::string_view name) {
    std::istringstream h(header);
    std::string cell;
    for (int i = 0; std::getline(h, cell, ','); ++i)
        if (cell == name) return i;
    return -1;
}

std::uint16_t pad_bits(int held) {
    std::uint16_t pad = 0;
    for (std::size_t b = 0; b < std::size(kOracleButtons); ++b)
        if (held & (1 << b)) pad |= static_cast<std::uint16_t>(kOracleButtons[b]);
    return pad;
}

}  // namespace

bool read_trace(const std::filesystem::path& path, Trace& out) {
    std::ifstream in(path);
    std::string line;
    if (!std::getline(in, line)) return false;
    const int held_col = column(line, "held"), inidisp_col = column(line, "inidisp");
    const int boy_x_col = column(line, "boy_x"), boy_y_col = column(line, "boy_y");
    const int cam_x_col = column(line, "cam_x"), cam_y_col = column(line, "cam_y"), rng_col = column(line, "rng");
    if (held_col <= 0 || inidisp_col <= 0 || boy_x_col <= 0 || boy_y_col <= 0 || cam_x_col <= 0 || cam_y_col <= 0)
        return false;
    while (std::getline(in, line)) {
        std::istringstream s(line);
        std::string cell;
        int frame = -1, held = 0;
        Trace::Row row;
        for (int i = 0; std::getline(s, cell, ','); ++i) {
            if (i == 0) frame = std::stoi(cell);
            if (i == held_col) held = std::stoi(cell);
            if (i == inidisp_col) row.inidisp = std::stoi(cell);
            if (i == boy_x_col) row.boy_x = std::stoi(cell);
            if (i == boy_y_col) row.boy_y = std::stoi(cell);
            if (i == cam_x_col) row.cam_x = std::stoi(cell);
            if (i == cam_y_col) row.cam_y = std::stoi(cell);
            if (i == rng_col) row.rng = std::stoull(cell, nullptr, 16);
            if (i >= std::max({held_col, inidisp_col, boy_x_col, boy_y_col, cam_x_col, cam_y_col, rng_col})) break;
        }
        if (frame < 0) continue;
        if (static_cast<std::size_t>(frame) >= out.rows.size()) out.rows.resize(frame + 1u);
        out.rows[static_cast<std::size_t>(frame)] = row;
        if (held != 0) out.held[frame] = pad_bits(held);
    }
    return true;
}

void set_trace_rng(script::Vm& vm, std::uint64_t rng) {
    // slice_oracle.lua schreibt die vier Wörter hintereinander, $0133 zuerst.
    for (unsigned i = 0; i < 4; ++i)
        vm.w16(static_cast<std::uint16_t>(script::kRng + 2 * i), static_cast<std::uint16_t>(rng >> (48 - 16 * i)));
}

void set_recorded_robots(script::Vm& vm, std::span<const std::uint8_t> wram) {
    constexpr std::size_t kBlock = 0x8E, kAttributes = 0x0C;
    for (const std::size_t robot : {std::size_t{0x3F01}, std::size_t{0x3F8F}}) {
        if (robot + kBlock > wram.size()) return;
        const auto attributes = static_cast<std::uint16_t>(robot + kAttributes);
        const std::uint16_t own = vm.r16(attributes);
        std::copy_n(wram.begin() + static_cast<std::ptrdiff_t>(robot), kBlock,
                    vm.mem.begin() + static_cast<std::ptrdiff_t>(robot));
        vm.w16(attributes, own);
    }
}

std::vector<Checkpoint> list_checkpoints(const std::filesystem::path& root) {
    std::vector<Checkpoint> out;
    std::error_code ec;
    for (auto it = std::filesystem::directory_iterator(root, ec); !ec && it != std::filesystem::directory_iterator();
         it.increment(ec)) {
        const std::string dir = it->path().filename().string();
        const std::size_t dash = dir.find('-');
        if (!it->is_directory() || dash == std::string::npos || dash == 0) continue;
        Checkpoint c{std::atoi(dir.c_str()), evermore::game::checkpoint_frame(it->path()), it->path(),
                     dir.substr(dash + 1)};
        if (c.frame >= 0) out.push_back(std::move(c));
    }
    std::sort(out.begin(), out.end(), [](const Checkpoint& a, const Checkpoint& b) { return a.number < b.number; });
    return out;
}

std::uint32_t checkpoint_tick(const Checkpoint& c) {
    std::vector<std::uint8_t> wram;
    if (!read_file(c.dir / "wram.bin", wram) || wram.size() < evermore::script::kWramSize) return 0;
    return peek_u32(wram, evermore::script::kTick);
}

}  // namespace evermore::test
