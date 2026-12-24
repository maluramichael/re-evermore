#pragma once
// Ziel für KeyScript::send in den Fenstertests. Eigener Header: platform/window.h zieht unter Windows windows.h, dessen
// Makros (far, near) andere Testdateien stören.
#include <functional>

#include "platform/window.h"

namespace evermore {
namespace test {

// Die Tasten gehen als Nachricht an das (unsichtbare) Fenster.
inline std::function<void(int, bool)> post_to(Window& window) {
    return [&window](int vk, bool down) { window.post_key(vk, down); };
}

}  // namespace test
}  // namespace evermore
