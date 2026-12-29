#include "platform/presenter_d3d9.h"

#include <d3d9.h>

#include <cstdio>
#include <cstring>
#include <stdexcept>

#include "core/background.h"
#include "platform/presenter_gdi.h"

namespace evermore {
namespace {

template <class T>
void release(T*& p) {
    if (p) p->Release();
    p = nullptr;
}

std::string hr_text(HRESULT hr) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "0x%08lX", static_cast<unsigned long>(hr));
    return buf;
}

}  // namespace

struct PresenterD3D9::Impl {
    HMODULE dll = nullptr;
    IDirect3D9* d3d = nullptr;
    IDirect3DDevice9* dev = nullptr;
    HWND hwnd = nullptr;
    HWND own = nullptr;  // verstecktes Fenster, wenn kein hwnd gegeben ist (Tests)
    D3DPRESENT_PARAMETERS pp = {};
    IDirect3DSurface9* upload = nullptr;  // Systemspeicher, Größe des Ziels: hier landet das fertige Bild
    IDirect3DSurface9* gpu = nullptr;     // Grafikspeicher, gleiche Größe: UpdateSurface-Ziel, dann StretchRect 1:1
    int w = 0, h = 0;                     // Größe von upload und gpu
    bool vsync = true;
    bool exclusive = false;
    bool lost = false;
    std::string adapter;

    Impl() = default;
    Impl(const Impl&) = delete;
    Impl& operator=(const Impl&) = delete;
    Impl(Impl&&) = delete;
    Impl& operator=(Impl&&) = delete;
    ~Impl() {
        release(upload);
        release(gpu);
        release(dev);
        release(d3d);
        if (own) DestroyWindow(own);
        if (dll) FreeLibrary(dll);
    }

    void drop_surfaces() {
        release(upload);
        release(gpu);
        w = h = 0;
    }

    void apply_interval() {
        pp.PresentationInterval = background_mode() || !vsync ? D3DPRESENT_INTERVAL_IMMEDIATE : D3DPRESENT_INTERVAL_ONE;
    }

    // Gerät zurücksetzen (Größe, Vollbild, Bildwechsel geändert oder nach Verlust); die Flächen im Grafikspeicher
    // müssen dafür vorher weg.
    bool reset() {
        drop_surfaces();
        apply_interval();
        const HRESULT hr = dev->Reset(&pp);
        if (FAILED(hr) && hr != D3DERR_DEVICELOST) lost = true;  // nicht nur gerade nicht erreichbar: neu anlegen
        return SUCCEEDED(hr);
    }

    // Nach Alt+Tab im Vollbild oder gesperrtem Bildschirm: ein verlorenes Gerät bleibt erst unzugänglich und will
    // dann ein Reset.
    bool usable() {
        const HRESULT hr = dev->TestCooperativeLevel();
        if (hr == D3D_OK) return true;
        if (hr == D3DERR_DEVICENOTRESET) return reset();
        return false;  // D3DERR_DEVICELOST: warten, bis der Treiber es zurückgibt
    }

    bool ensure_size(int tw, int th) {
        if (gpu && w == tw && h == th) return true;
        drop_surfaces();
        if (!exclusive && (static_cast<int>(pp.BackBufferWidth) != tw || static_cast<int>(pp.BackBufferHeight) != th)) {
            pp.BackBufferWidth = static_cast<UINT>(tw);
            pp.BackBufferHeight = static_cast<UINT>(th);
            if (!reset()) return false;
        }
        const UINT uw = static_cast<UINT>(tw), uh = static_cast<UINT>(th);
        if (FAILED(dev->CreateOffscreenPlainSurface(uw, uh, D3DFMT_X8R8G8B8, D3DPOOL_SYSTEMMEM, &upload, nullptr)) ||
            FAILED(dev->CreateOffscreenPlainSurface(uw, uh, D3DFMT_X8R8G8B8, D3DPOOL_DEFAULT, &gpu, nullptr))) {
            drop_surfaces();
            return false;
        }
        w = tw;
        h = th;
        return true;
    }
};

PresenterD3D9::PresenterD3D9(HWND hwnd) : d_(std::make_unique<Impl>()) {
    Impl& d = *d_;
    d.dll = LoadLibraryW(L"d3d9.dll");
    if (!d.dll) throw std::runtime_error("d3d9.dll fehlt (DirectX 9 nicht installiert)");
    using CreateFn = IDirect3D9*(WINAPI*)(UINT);
    const auto create = reinterpret_cast<CreateFn>(GetProcAddress(d.dll, "Direct3DCreate9"));
    d.d3d = create ? create(D3D_SDK_VERSION) : nullptr;
    if (!d.d3d) throw std::runtime_error("Direct3DCreate9 liefert nichts");
    d.hwnd = hwnd;
    if (!hwnd) {
        d.own = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 16, 16, nullptr, nullptr, GetModuleHandleW(nullptr),
                                nullptr);
        d.hwnd = d.own;
        if (!d.hwnd) throw std::runtime_error("Hilfsfenster fehlt");
    }
    RECT rc = {};
    GetClientRect(d.hwnd, &rc);
    d.pp.Windowed = TRUE;
    d.pp.SwapEffect = D3DSWAPEFFECT_COPY;    // der Inhalt bleibt nach Present stehen: read_back liest ihn
    d.pp.BackBufferFormat = D3DFMT_UNKNOWN;  // Format des Desktops
    d.pp.BackBufferCount = 1;
    d.pp.BackBufferWidth = static_cast<UINT>(rc.right > 0 ? rc.right : 16);
    d.pp.BackBufferHeight = static_cast<UINT>(rc.bottom > 0 ? rc.bottom : 16);
    d.pp.hDeviceWindow = d.hwnd;
    d.apply_interval();
    // D3DCREATE_FPU_PRESERVE: Direct3D stellt sonst die FPU auf einfache Genauigkeit um und verfälscht float im Spiel.
    const DWORD flags = D3DCREATE_SOFTWARE_VERTEXPROCESSING | D3DCREATE_FPU_PRESERVE;
    const HRESULT hr = d.d3d->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, d.hwnd, flags, &d.pp, &d.dev);
    if (FAILED(hr)) throw std::runtime_error("Direct3D 9 ohne Gerät (" + hr_text(hr) + ")");
    D3DADAPTER_IDENTIFIER9 id = {};
    if (SUCCEEDED(d.d3d->GetAdapterIdentifier(D3DADAPTER_DEFAULT, 0, &id))) d.adapter = id.Description;
    // Nur 32 Bit je Pixel: StretchRect vom X8R8G8B8-Bild und der Auslesepfad setzen es voraus. Ein 16-Bit-Desktop geht
    // über GDI.
    IDirect3DSurface9* back = nullptr;
    D3DSURFACE_DESC desc = {};
    if (SUCCEEDED(d.dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back))) {
        back->GetDesc(&desc);
        back->Release();
    }
    if (desc.Format != D3DFMT_X8R8G8B8) throw std::runtime_error("Direct3D 9 braucht einen 32-Bit-Desktop");
}

PresenterD3D9::~PresenterD3D9() = default;

std::string PresenterD3D9::describe() const {
    return "Direct3D 9, " + d_->adapter;
}

bool PresenterD3D9::lost() const {
    return d_->lost;
}

void PresenterD3D9::set_vsync(bool on) {
    if (d_->vsync == on) return;
    d_->vsync = on;
    d_->apply_interval();
    if (d_->dev) d_->reset();  // der Bildwechsel steht in den Präsentationsparametern
}

bool PresenterD3D9::set_exclusive(bool on) {
    Impl& d = *d_;
    if (d.exclusive == on) return true;
    if (on && background_mode()) return false;
    const D3DPRESENT_PARAMETERS before = d.pp;
    if (on) {
        D3DDISPLAYMODE mode = {};
        if (FAILED(d.d3d->GetAdapterDisplayMode(D3DADAPTER_DEFAULT, &mode)) || mode.Format != D3DFMT_X8R8G8B8)
            return false;
        d.pp.Windowed = FALSE;
        d.pp.BackBufferFormat = mode.Format;
        d.pp.BackBufferWidth = mode.Width;
        d.pp.BackBufferHeight = mode.Height;
        d.pp.FullScreen_RefreshRateInHz = mode.RefreshRate;  // Desktopmodus: keine Umschaltung der Auflösung
    } else {
        d.pp.Windowed = TRUE;
        d.pp.BackBufferFormat = D3DFMT_UNKNOWN;
        d.pp.FullScreen_RefreshRateInHz = 0;
    }
    d.exclusive = on;
    if (d.reset()) return true;
    d.pp = before;
    d.exclusive = !on;
    d.reset();
    return false;
}

// NOLINTNEXTLINE(readability-function-size): sechs Parameter hat die Schnittstelle Presenter
bool PresenterD3D9::draw(const Image& frame, int target_w, int target_h, const Rect& r, BorderMode border,
                         const Image* overlay) {
    if (target_w <= 0 || target_h <= 0 || frame.width <= 0 || frame.height <= 0) return false;
    Impl& d = *d_;
    if (d.lost || !d.usable() || !d.ensure_size(target_w, target_h)) return false;
    // Das Bild entsteht mit der Software-Referenz (display.h): so ist es pixelgleich zu GDI und zu den Tests, und
    // Direct3D übernimmt nur Anzeige, Bildwechsel und Vollbild.
    Image out = compose(frame, target_w, target_h, r, border,
                        overlay && overlay->width == target_w && overlay->height == target_h ? overlay : nullptr);
    draw_performance(out, performance());
    D3DLOCKED_RECT lr = {};
    if (FAILED(d.upload->LockRect(&lr, nullptr, 0))) return false;
    const std::size_t row = static_cast<std::size_t>(target_w) * 4;
    for (int y = 0; y < target_h; ++y)
        std::memcpy(static_cast<char*>(lr.pBits) + static_cast<std::size_t>(y) * lr.Pitch,
                    &out.pixels[static_cast<std::size_t>(y) * target_w], row);
    d.upload->UnlockRect();
    if (FAILED(d.dev->UpdateSurface(d.upload, nullptr, d.gpu, nullptr))) return false;
    IDirect3DSurface9* back = nullptr;
    if (FAILED(d.dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back))) return false;
    const HRESULT st = d.dev->StretchRect(d.gpu, nullptr, back, nullptr, D3DTEXF_POINT);
    back->Release();
    if (FAILED(st)) return false;
    // Present scheitert mit D3DERR_DEVICELOST, solange der Bildschirm gesperrt ist: nicht gezeichnet, aber nicht
    // kaputt.
    return SUCCEEDED(d.dev->Present(nullptr, nullptr, nullptr, nullptr));
}

bool PresenterD3D9::read_back(Image& out) {
    Impl& d = *d_;
    if (!d.upload || !d.dev) return false;
    IDirect3DSurface9* back = nullptr;
    if (FAILED(d.dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back))) return false;
    const HRESULT hr = d.dev->GetRenderTargetData(back, d.upload);
    back->Release();
    D3DLOCKED_RECT lr = {};
    if (FAILED(hr) || FAILED(d.upload->LockRect(&lr, nullptr, D3DLOCK_READONLY))) return false;
    Image img(d.w, d.h);
    for (int y = 0; y < d.h; ++y) {
        const auto* src = reinterpret_cast<const std::uint32_t*>(static_cast<const char*>(lr.pBits) +
                                                                 static_cast<std::size_t>(y) * lr.Pitch);
        for (int x = 0; x < d.w; ++x) img.pixels[static_cast<std::size_t>(y) * d.w + x] = src[x] | 0xFF000000u;
    }
    d.upload->UnlockRect();
    out = std::move(img);
    return true;
}

std::unique_ptr<Presenter> make_presenter(const std::string& name, HWND hwnd) {
    if (name == "d3d9") return std::make_unique<PresenterD3D9>(hwnd);
    if (name == "gdi") return std::make_unique<PresenterGdi>(hwnd);
    if (name == "auto") {
        try {
            return std::make_unique<PresenterD3D9>(hwnd);
        } catch (const std::exception&) {
            return std::make_unique<PresenterGdi>(hwnd);  // ohne Direct3D 9 (Treiber, Sitzung ohne Grafik)
        }
    }
    throw std::runtime_error("unknown renderer: " + name);
}

bool known_presenter(const std::string& name) {
    return name == "d3d9" || name == "gdi" || name == "auto";
}

}  // namespace evermore
