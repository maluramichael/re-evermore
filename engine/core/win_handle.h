#pragma once
// RAII für Kernel-Handles (Dateien, Prozesse, Threads): schließt mit CloseHandle, auch wenn dazwischen geworfen wird.
// Liegt in core, weil schon rom (ROM-Datei lesen) es braucht; mit Fenstern hat es nichts zu tun.
#include <windows.h>

#include <utility>

namespace evermore {

class UniqueHandle {
public:
    UniqueHandle() = default;
    // Nimmt h in Besitz. INVALID_HANDLE_VALUE (CreateFileW) und nullptr (CreateProcessW, OpenProcess) gelten als leer.
    explicit UniqueHandle(HANDLE h) : h_(h == INVALID_HANDLE_VALUE ? nullptr : h) {}
    ~UniqueHandle() { reset(); }
    UniqueHandle(const UniqueHandle&) = delete;
    UniqueHandle& operator=(const UniqueHandle&) = delete;
    UniqueHandle(UniqueHandle&& o) noexcept : h_(std::exchange(o.h_, nullptr)) {}
    UniqueHandle& operator=(UniqueHandle&& o) noexcept {
        if (this != &o) {
            reset();
            h_ = std::exchange(o.h_, nullptr);
        }
        return *this;
    }

    HANDLE get() const { return h_; }
    explicit operator bool() const { return h_ != nullptr; }
    void reset() {
        if (h_) CloseHandle(h_);
        h_ = nullptr;
    }

private:
    HANDLE h_ = nullptr;
};

}  // namespace evermore
