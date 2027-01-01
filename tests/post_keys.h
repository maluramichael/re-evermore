#pragma once
// Target for KeyScript::send in the window tests. Header of its own: platform/window.h pulls windows.h on Windows,
// whose macros (far, near) disturb other test files.
#include <functional>

#include "platform/window.h"

namespace evermore::test {

// The keys go to the (invisible) window as a message.
inline std::function<void(int, bool)> post_to(Window& window) {
    return [&window](int vk, bool down) { window.post_key(vk, down); };
}

}  // namespace evermore::test
