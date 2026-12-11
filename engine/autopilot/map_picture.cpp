#include "autopilot/map_picture.h"

#include "core/bytes.h"
#include "scene/actors.h"
#include "script/memory.h"
#include "sprite/actor_word.h"

namespace evermore::autopilot {
namespace {

constexpr std::uint32_t kFree = 0xFFFFFFFFu, kBlocked = 0xFF303030u, kFine = 0xFFD8E8FFu, kStrong = 0xFF6090E0u,
                        kPlayer = 0xFF00C000u, kOther = 0xFFE00000u, kStep = 0xFFFF9000u, kButton = 0xFFC000C0u;
constexpr int kFineGrid = 64, kStrongGrid = 256, kMark = 2;

std::uint32_t blend_half(std::uint32_t a, std::uint32_t b) {
    return 0xFF000000u | (((a & 0xFEFEFEu) >> 1) + ((b & 0xFEFEFEu) >> 1));
}

void mark(Image& img, int map_x, int map_y, std::uint32_t color) {
    const int cx = map_x / kMapScale, cy = map_y / kMapScale;
    for (int y = cy - kMark; y <= cy + kMark; ++y)
        for (int x = cx - kMark; x <= cx + kMark; ++x)
            if (x >= 0 && y >= 0 && x < img.width && y < img.height) img.at(x, y) = color;
}

// Eine Auslöserliste im Speicher ({y0, x0, y1, x1, Skript} je 6 Byte, Zellen plus Versatz der Karte als Byte).
struct TriggerList {
    std::size_t list_at = 0, bytes_at = 0;
    std::uint32_t color = 0;
};

bool in_trigger(evermore::span<const std::uint8_t> entries, std::uint8_t bx, std::uint8_t by) {
    for (std::size_t i = 0; i + 6 <= entries.size(); i += 6)
        if (by >= entries[i] && bx >= entries[i + 1] && by < entries[i + 2] && bx < entries[i + 3]) return true;
    return false;
}

void tint_cell(Image& img, int cx, int cy, std::uint32_t color) {
    for (int y = cy * 16 / kMapScale; y < (cy + 1) * 16 / kMapScale; ++y)
        for (int x = cx * 16 / kMapScale; x < (cx + 1) * 16 / kMapScale; ++x)
            img.at(x, y) = blend_half(img.at(x, y), color);
}

void mark_triggers(Image& img, evermore::span<const std::uint8_t> mem, evermore::span<const std::uint8_t> rom,
                   const TriggerList& triggers) {
    const auto entries = rom.subspan(hirom_to_file(peek_u24(mem, triggers.list_at)), peek_u16(mem, triggers.bytes_at));
    const int dx = peek_u16(mem, script::kTriggerOffsetX), dy = peek_u16(mem, script::kTriggerOffsetY);
    for (int cy = 0; cy < img.height * kMapScale / 16; ++cy)
        for (int cx = 0; cx < img.width * kMapScale / 16; ++cx)
            if (in_trigger(entries, static_cast<std::uint8_t>(cx + dx), static_cast<std::uint8_t>(cy + dy)))
                tint_cell(img, cx, cy, triggers.color);
}

}  // namespace

Image map_picture(const ScriptMap& map, const MovementTables& tables, evermore::span<const std::uint8_t> rom) {
    const evermore::span<const std::uint8_t> mem = map.script().mem;
    const MoveBounds bounds{peek_u16(mem, script::kMoveBounds), peek_u16(mem, script::kMoveBounds + 2),
                            peek_u16(mem, script::kMoveBounds + 4), peek_u16(mem, script::kMoveBounds + 6)};
    const CollisionGrid grid = map.grid();
    const MoveContext ctx{grid, tables, bounds, {}};
    const std::uint16_t player = peek_u16(mem, script::kPlayer);
    const auto word = [&](std::uint16_t figure, ActorWord field) {
        return static_cast<int>(peek_u16(mem, static_cast<std::size_t>(figure) + static_cast<std::size_t>(field)));
    };
    const std::uint16_t level = static_cast<std::uint16_t>(word(player, ActorWord::Level));
    const MoverKind kind = player == actors::kBoy ? MoverKind::Boy : MoverKind::Dog;
    Image img(grid.width * 16 / kMapScale, grid.height * 16 / kMapScale, kBlocked);
    for (int y = 0; y < img.height; ++y)
        for (int x = 0; x < img.width; ++x) {
            const int mx = x * kMapScale, my = y * kMapScale;
            std::uint32_t color = shape_free(mx, my, level, kind, ctx) ? kFree : kBlocked;
            if (mx % kStrongGrid == 0 || my % kStrongGrid == 0)
                color = kStrong;
            else if (color == kFree && (mx % kFineGrid == 0 || my % kFineGrid == 0))
                color = kFine;
            img.at(x, y) = color;
        }
    mark_triggers(img, mem, rom, {script::kStepTriggerList, script::kStepTriggerBytes, kStep});
    mark_triggers(img, mem, rom, {script::kButtonTriggerList, script::kButtonTriggerBytes, kButton});
    for (const std::uint16_t figure : map.figures())
        mark(img, word(figure, ActorWord::X), word(figure, ActorWord::Y), figure == player ? kPlayer : kOther);
    return img;
}

}  // namespace evermore::autopilot
