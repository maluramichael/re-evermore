// A lost Direct3D 9 device behind the game window: the screen is locked and comes back, or the device never does. No
// test can take a real device away, so the calls that tell about it are replaced (anvil, win32/d3d9_calls.h).
#include <windows.h>

#include <string>

#include "check.h"
#include "d3d9_calls.h"
#include "platform/window.h"

using namespace evermore;
using evermore::test::check;
using evermore::test::skip;

namespace {

HRESULT& device_state() {
    static HRESULT state = D3D_OK;
    return state;
}

class ScriptedDevice {
public:
    ScriptedDevice() : before_(re::win32::exchange_d3d9_calls({nullptr, nullptr, nullptr})) {
        device_state() = D3D_OK;
        re::win32::exchange_d3d9_calls(
            {before_.create, [](IDirect3DDevice9*) { return device_state(); }, before_.reset});
    }
    ~ScriptedDevice() { re::win32::exchange_d3d9_calls(before_); }
    ScriptedDevice(const ScriptedDevice&) = delete;
    ScriptedDevice& operator=(const ScriptedDevice&) = delete;
    ScriptedDevice(ScriptedDevice&&) = delete;
    ScriptedDevice& operator=(ScriptedDevice&&) = delete;

private:
    re::win32::D3d9Calls before_;
};

WindowOptions unseen() {
    WindowOptions o;
    o.visible = false;
    o.client_w = 512;
    o.client_h = 448;
    return o;
}

bool shows(Window& w, std::uint32_t color) {
    w.present(Image(kSnesWidth, kSnesHeight, color));
    Image got;
    return w.read_back(got) && got.width == 512 && got.height == 448 && got.at(256, 224) == color;
}

}  // namespace

EVERMORE_TEST(window_shows_the_picture_again_after_a_lost_device) {
    const ScriptedDevice device;
    Window w(unseen());
    check(shows(w, 0xFF204060u), "shown before");
    if (w.renderer() != "Direct3D 9") return skip("no Direct3D 9 device, the window shows with " + w.renderer());
    device_state() = D3DERR_DEVICELOST;
    w.present(Image(kSnesWidth, kSnesHeight, 0xFF604020u));
    w.present(Image(kSnesWidth, kSnesHeight, 0xFF604020u));
    check(w.pump() && w.renderer() == "Direct3D 9", "screen locked: the game goes on and waits for the device");
    device_state() = D3DERR_DEVICENOTRESET;
    w.present(Image(kSnesWidth, kSnesHeight, 0xFF604020u));  // resets the device
    device_state() = D3D_OK;
    check(shows(w, 0xFF608020u) && w.renderer() == "Direct3D 9", "unlocked: the picture is back");
}

EVERMORE_TEST(window_goes_over_to_gdi_when_the_device_fails) {
    const ScriptedDevice device;
    Window w(unseen());
    check(shows(w, 0xFF204060u), "shown before");
    if (w.renderer() != "Direct3D 9") return skip("no Direct3D 9 device, the window shows with " + w.renderer());
    device_state() = D3DERR_DRIVERINTERNALERROR;
    check(shows(w, 0xFF604020u) && w.renderer() == "GDI", "the same picture is shown with GDI");
    device_state() = D3D_OK;
    check(shows(w, 0xFF608020u) && w.renderer() == "GDI", "and the next ones");
}
