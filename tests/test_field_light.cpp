#include <array>
#include <filesystem>
#include <string>

#include "check.h"
#include "gfx/field_light.h"
#include "gfx/ppu_render.h"
#include "picture_file.h"
#include "platform/win32_util.h"
#include "scene/wide_view.h"

using namespace evermore;
using evermore::test::check;

namespace {

Room tiled_room() {
    Room room;
    room.width = 40;
    room.height = 20;
    room.header[4] = 1;
    const auto cells = static_cast<std::uint16_t>(room.width * room.height);
    room.grid.assign(cells, static_cast<std::uint16_t>(2 * cells));
    room.stamps.push_back({0x0401, 0, 0});
    room.cgram[1][1] = 0x6E34;
    room.cgram[1][2] = 0x498C;
    room.chars.resize(0x8000);
    for (const int tile : {1, 2, 17, 18}) {
        for (int row = 0; row < 8; ++row) {
            const auto offset = static_cast<std::size_t>(tile) * 32 + 2 * static_cast<std::size_t>(row);
            const auto edge = static_cast<std::uint8_t>(tile < 16 && row == 0 ? 0xFF : (tile % 2 ? 0x80 : 0));
            room.chars[offset] = static_cast<std::uint8_t>(~edge);
            room.chars[offset + 1] = edge;
        }
    }
    return room;
}

bool shaded_center_matches(const Image& narrow, const Image& wide, int offset) {
    for (int y = 0; y < narrow.height; ++y)
        for (int x = 0; x < narrow.width; ++x)
            if (narrow.at(x, y) != wide.at(x + offset, y)) return false;
    return true;
}

void save_evidence(const Image& image, const std::wstring& name) {
    const auto out = environment_variable(L"EVERMORE_E2E_OUT");
    if (!out.empty()) check(save_png(image, (std::filesystem::path(out) / name).wstring()), "save lighting proof");
}

}  // namespace

EVERMORE_TEST(field_light_follows_movement_and_dims_widescreen_extensions) {
    const Room room = tiled_room();
    Field field(room);
    const std::array<FieldLight, 2> lights = {{{84, 96}, {172, 128}}};
    for (std::size_t step = 0; step < lights.size(); ++step) {
        field.set_camera(step == 0 ? 128 : 160, 32);
        FieldSnes snes(field);
        snes.fill(field);
        PpuState ppu;
        snes.write_view(field, ppu);
        const WideLayout layout = wide_layout(kWide16By9, field.camera_x(), room.width * 16);
        const FieldLight light = lights[step];
        const FieldLight other = lights[1 - step];
        Image narrow = render(ppu);
        Image wide = render_wide({ppu, snes, field, layout});
        const Image unlit = wide;
        const std::wstring moment = step == 0 ? L"entry" : L"walking";
        save_evidence(narrow, L"before-4x3-" + moment + L".png");
        const std::uint32_t lit_pixel = narrow.at(light.x, light.y);
        const std::uint32_t other_pixel = narrow.at(other.x, other.y);
        shade_field(narrow, light);
        shade_field(wide, light);

        check(lit_pixel != 0xFF000000u && narrow.at(light.x, light.y) == lit_pixel, "light center stays bright");
        check(narrow.at(other.x, other.y) < other_pixel, "the light moves with the figure");
        check(shaded_center_matches(narrow, wide, layout.center_x()), "widescreen preserves the shaded center");
        for (const int x : {0, wide.width - 1}) {
            const auto source = unlit.at(x, light.y);
            const auto shaded = wide.at(x, light.y);
            check(shaded > 0xFF000000u && shaded < source, "added map columns are visible in ambient light");
        }

        save_evidence(unlit, L"before-wide-" + moment + L".png");
        save_evidence(narrow, L"after-4x3-" + moment + L".png");
        save_evidence(wide, L"after-wide-" + moment + L".png");
    }
}
