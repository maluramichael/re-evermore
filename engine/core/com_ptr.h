#pragma once
// Schlanker Zeiger für COM-Objekte (Release im Destruktor). Ersatz für Microsoft::WRL::ComPtr: das Windows SDK 7.1A,
// mit dem v141_xp baut (Windows XP), hat <wrl/client.h> nicht.
#include <windows.h>

namespace evermore {

template <class T>
class ComPtr {
public:
    ComPtr() = default;
    ~ComPtr() { reset(); }
    ComPtr(const ComPtr&) = delete;
    ComPtr& operator=(const ComPtr&) = delete;
    ComPtr(ComPtr&&) = delete;
    ComPtr& operator=(ComPtr&&) = delete;

    T* get() const { return p_; }
    T* operator->() const { return p_; }
    T& operator*() const { return *p_; }
    explicit operator bool() const { return p_ != nullptr; }
    // Für Ausgabeparameter (CoCreateInstance, IID_PPV_ARGS): gibt das bisherige Objekt frei.
    T** operator&() {
        reset();
        return &p_;
    }
    // Schnittstelle U desselben Objekts holen.
    template <class U>
    HRESULT as(U** out) const {
        return p_->QueryInterface(__uuidof(U), reinterpret_cast<void**>(out));
    }
    void reset() {
        if (p_) p_->Release();
        p_ = nullptr;
    }

private:
    T* p_ = nullptr;
};

}  // namespace evermore
