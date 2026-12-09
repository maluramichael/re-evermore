#include "platform/presenter_d3d11.h"

#include <d3d11.h>
#include <d3dcompiler.h>
#include <dxgi1_2.h>
#include <wrl/client.h>

#include <cstdio>
#include <cstring>
#include <stdexcept>

#include "core/background.h"

using Microsoft::WRL::ComPtr;

namespace evermore {
namespace {

// Ein Dreieck über das ganze Ziel; das Bild liest der Pixel-Shader ganzzahlig (Load), die Ränder bilinear.
const char kShader[] = R"(
cbuffer Params : register(b0) { int4 rc; int4 fr; float4 tg; };
Texture2D<float4> frame_tex : register(t0);
Texture2D<float4> blur_tex : register(t1);
Texture2D<float4> overlay_tex : register(t2);
SamplerState lin : register(s0);
float4 vs_main(uint id : SV_VertexID) : SV_Position {
    float2 p = float2((id << 1) & 2, id & 2);
    return float4(p * float2(2, -2) + float2(-1, 1), 0, 1);
}
float3 scene(int2 ip, float2 pos) {
    int2 d = ip - rc.xy;
    if (d.x >= 0 && d.y >= 0 && d.x < rc.z && d.y < rc.w) {
        int2 s = (d * fr.xy) / rc.zw;
        return frame_tex.Load(int3(s, 0)).rgb;
    }
    if (fr.z == 0) return float3(0, 0, 0);
    return blur_tex.SampleLevel(lin, pos / tg.xy, 0).rgb * tg.z;
}
float4 ps_main(float4 pos : SV_Position) : SV_Target {
    int2 ip = int2(pos.xy);
    float3 c = scene(ip, pos.xy);
    if (fr.w != 0) {
        float4 o = overlay_tex.Load(int3(ip, 0));
        c = lerp(c, o.rgb, o.a);
    }
    return float4(c, 1);
}
)";

struct Params {
    int rc[4];
    int fr[4];
    float tg[4];
};

std::string hr_text(HRESULT hr) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "0x%08lX", static_cast<unsigned long>(hr));
    return buf;
}

// Nur beim Anlegen (Konstruktor, aufgerufen aus make_presenter): dort darf geworfen werden, das Fenster fängt es und
// zeichnet dann mit GDI. Im Zeichenpfad (draw) wird nicht geworfen.
void check_hr(HRESULT hr, const char* what) {
    if (FAILED(hr)) throw std::runtime_error(std::string(what) + " failed (" + hr_text(hr) + ")");
}

ComPtr<ID3DBlob> compile(const char* entry, const char* target) {
    ComPtr<ID3DBlob> code, errors;
    const HRESULT hr = D3DCompile(kShader, sizeof(kShader) - 1, "presenter", nullptr, nullptr, entry, target,
                                  D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors);
    if (FAILED(hr)) {
        std::string msg = "D3DCompile failed";
        if (errors) msg += std::string(": ") + static_cast<const char*>(errors->GetBufferPointer());
        throw std::runtime_error(msg);
    }
    return code;
}

}  // namespace

struct PresenterD3D11::Impl {
    HWND hwnd = nullptr;
    bool warp = false;
    std::string why;
    ComPtr<ID3D11Device> dev;
    ComPtr<ID3D11DeviceContext> ctx;
    ComPtr<IDXGISwapChain1> swap;
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11Buffer> params;
    ComPtr<ID3D11SamplerState> sampler;
    ComPtr<ID3D11Texture2D> frame_tex, blur_tex, overlay_tex, target, staging;
    ComPtr<ID3D11ShaderResourceView> frame_srv, blur_srv, overlay_srv;
    ComPtr<ID3D11RenderTargetView> target_rtv;
    int frame_w = 0, frame_h = 0, overlay_w = 0, overlay_h = 0, target_w = 0, target_h = 0, swap_w = 0, swap_h = 0;
    bool exclusive = false;
    bool lost = false;
    bool vsync = true;

    bool make_device(D3D_DRIVER_TYPE type) {
        static const D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0,
                                                   D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0};
        HRESULT hr = D3D11CreateDevice(nullptr, type, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels, 4,
                                       D3D11_SDK_VERSION, &dev, nullptr, &ctx);
        if (hr == E_INVALIDARG)  // Windows ohne 11_1-Laufzeit
            hr = D3D11CreateDevice(nullptr, type, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels + 1, 3,
                                   D3D11_SDK_VERSION, &dev, nullptr, &ctx);
        if (FAILED(hr)) {
            why += std::string(type == D3D_DRIVER_TYPE_WARP ? "WARP" : "Hardware") + " fehlgeschlagen (" + hr_text(hr) +
                   "); ";
            return false;
        }
        return true;
    }

    enum class TexUse { Sampled, Target };

    HRESULT make_texture(int w, int h, TexUse use, ComPtr<ID3D11Texture2D>& tex) {
        D3D11_TEXTURE2D_DESC td = {};
        td.Width = static_cast<UINT>(w);
        td.Height = static_cast<UINT>(h);
        td.MipLevels = 1;
        td.ArraySize = 1;
        td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        td.SampleDesc.Count = 1;
        td.Usage = D3D11_USAGE_DEFAULT;
        td.BindFlags = use == TexUse::Target ? D3D11_BIND_RENDER_TARGET : D3D11_BIND_SHADER_RESOURCE;
        return dev->CreateTexture2D(&td, nullptr, &tex);
    }

    // Bildtextur in der Größe des Bildes; false, wenn Direct3D sie nicht anlegt (dann bleibt sie leer).
    bool ensure_frame(int w, int h) {
        if (frame_tex && frame_w == w && frame_h == h) return true;
        frame_srv.Reset();
        frame_tex.Reset();
        frame_w = frame_h = 0;
        if (FAILED(make_texture(w, h, TexUse::Sampled, frame_tex)) ||
            FAILED(dev->CreateShaderResourceView(frame_tex.Get(), nullptr, &frame_srv))) {
            frame_tex.Reset();
            return false;
        }
        frame_w = w;
        frame_h = h;
        return true;
    }

    // Überlagerung in der Größe des Ziels; false wie bei ensure_frame.
    bool ensure_overlay(int w, int h) {
        if (overlay_tex && overlay_w == w && overlay_h == h) return true;
        overlay_srv.Reset();
        overlay_tex.Reset();
        overlay_w = overlay_h = 0;
        if (FAILED(make_texture(w, h, TexUse::Sampled, overlay_tex)) ||
            FAILED(dev->CreateShaderResourceView(overlay_tex.Get(), nullptr, &overlay_srv))) {
            overlay_tex.Reset();
            return false;
        }
        overlay_w = w;
        overlay_h = h;
        return true;
    }

    // Zeichenziel in der Größe der Zeichenfläche; false wie bei ensure_frame.
    bool ensure_target(int w, int h) {
        if (target && target_w == w && target_h == h) return true;
        target_rtv.Reset();
        target.Reset();
        staging.Reset();
        target_w = target_h = 0;
        if (FAILED(make_texture(w, h, TexUse::Target, target)) ||
            FAILED(dev->CreateRenderTargetView(target.Get(), nullptr, &target_rtv))) {
            target.Reset();
            return false;
        }
        target_w = w;
        target_h = h;
        return true;
    }
};

PresenterD3D11::PresenterD3D11(HWND hwnd, Driver driver) : d_(std::make_unique<Impl>()) {
    d_->hwnd = hwnd;
    bool ok = false;
    if (driver != Driver::Warp) ok = d_->make_device(D3D_DRIVER_TYPE_HARDWARE);
    if (!ok && driver != Driver::Hardware) {
        ok = d_->make_device(D3D_DRIVER_TYPE_WARP);
        d_->warp = ok;
    }
    if (!ok) throw std::runtime_error("Direct3D 11: " + d_->why);

    const ComPtr<ID3DBlob> vs = compile("vs_main", "vs_4_0"), ps = compile("ps_main", "ps_4_0");
    check_hr(d_->dev->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, &d_->vs),
             "CreateVertexShader");
    check_hr(d_->dev->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, &d_->ps),
             "CreatePixelShader");
    D3D11_BUFFER_DESC bd = {};
    bd.ByteWidth = sizeof(Params);
    bd.Usage = D3D11_USAGE_DEFAULT;
    bd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    check_hr(d_->dev->CreateBuffer(&bd, nullptr, &d_->params), "CreateBuffer");
    D3D11_SAMPLER_DESC sd = {};
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    check_hr(d_->dev->CreateSamplerState(&sd, &d_->sampler), "CreateSamplerState");
    check_hr(d_->make_texture(kBorderW, kBorderH, Impl::TexUse::Sampled, d_->blur_tex), "CreateTexture2D");
    check_hr(d_->dev->CreateShaderResourceView(d_->blur_tex.Get(), nullptr, &d_->blur_srv), "CreateShaderResourceView");

    if (hwnd) {
        ComPtr<IDXGIDevice> dxgi_dev;
        ComPtr<IDXGIAdapter> adapter;
        ComPtr<IDXGIFactory2> factory;
        if (FAILED(d_->dev.As(&dxgi_dev)) || FAILED(dxgi_dev->GetAdapter(&adapter)) ||
            FAILED(adapter->GetParent(IID_PPV_ARGS(&factory))))
            throw std::runtime_error("DXGI factory not available");
        DXGI_SWAP_CHAIN_DESC1 sc = {};
        sc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        sc.SampleDesc.Count = 1;
        sc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        sc.BufferCount = 2;
        sc.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        sc.Scaling = DXGI_SCALING_STRETCH;
        sc.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;
        if (FAILED(factory->CreateSwapChainForHwnd(d_->dev.Get(), hwnd, &sc, nullptr, nullptr, &d_->swap)))
            throw std::runtime_error("CreateSwapChainForHwnd failed");
        // Kein Alt+Enter von DXGI: das Fenster schaltet selbst und nie im Hintergrundmodus (Abschnitt 7 und 18).
        factory->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER | DXGI_MWA_NO_WINDOW_CHANGES);
        DXGI_SWAP_CHAIN_DESC1 got = {};
        d_->swap->GetDesc1(&got);
        d_->swap_w = static_cast<int>(got.Width);
        d_->swap_h = static_cast<int>(got.Height);
    }
}

PresenterD3D11::~PresenterD3D11() {
    if (d_ && d_->swap && d_->exclusive) d_->swap->SetFullscreenState(FALSE, nullptr);
}

std::string PresenterD3D11::name() const {
    return d_->warp ? "Direct3D 11 WARP (Software)" : "Direct3D 11 Hardware";
}

std::string PresenterD3D11::describe() const {
    std::string s = d_->warp ? "Direct3D 11 WARP (Software)" : "Direct3D 11 Hardware";
    if (!d_->why.empty()) s += ", " + d_->why;
    return s;
}

bool PresenterD3D11::draw(const Image& frame, int target_w, int target_h, const Rect& r, BorderMode border,
                          const Image* overlay) {
    if (target_w <= 0 || target_h <= 0 || frame.width <= 0 || frame.height <= 0) return false;
    Impl& d = *d_;
    // Fehlschlag: verloren ist das Gerät nur, wenn es einen Entfernungsgrund meldet (Treiberwechsel, -absturz, TDR).
    // Sonst (z. B. zu wenig Speicher für eine Textur) bleibt es; das Fenster legt es dann nicht bei jedem WM_PAINT neu
    // an. Geworfen wird hier nie: draw läuft aus der WndProc.
    auto fail = [&]() {
        d.lost = d.dev->GetDeviceRemovedReason() != S_OK;
        return false;
    };
    if (!d.ensure_frame(frame.width, frame.height) || !d.ensure_target(target_w, target_h)) return fail();
    d.ctx->UpdateSubresource(d.frame_tex.Get(), 0, nullptr, frame.pixels.data(), static_cast<UINT>(frame.width * 4), 0);
    const bool with_overlay = overlay && overlay->width == target_w && overlay->height == target_h;
    if (with_overlay) {
        if (!d.ensure_overlay(target_w, target_h)) return fail();
        d.ctx->UpdateSubresource(d.overlay_tex.Get(), 0, nullptr, overlay->pixels.data(),
                                 static_cast<UINT>(target_w * 4), 0);
    }
    if (border == BorderMode::Blur) {
        const Image src = border_source(frame);
        d.ctx->UpdateSubresource(d.blur_tex.Get(), 0, nullptr, src.pixels.data(), kBorderW * 4, 0);
    }
    const Params p = {{r.x, r.y, r.w, r.h},
                      {frame.width, frame.height, border == BorderMode::Blur ? 1 : 0, with_overlay ? 1 : 0},
                      {static_cast<float>(target_w), static_cast<float>(target_h), kBorderDim, 0}};
    d.ctx->UpdateSubresource(d.params.Get(), 0, nullptr, &p, 0, 0);

    ID3D11RenderTargetView* rtv = d.target_rtv.Get();
    d.ctx->OMSetRenderTargets(1, &rtv, nullptr);
    D3D11_VIEWPORT vp = {0, 0, static_cast<float>(target_w), static_cast<float>(target_h), 0, 1};
    d.ctx->RSSetViewports(1, &vp);
    d.ctx->IASetInputLayout(nullptr);
    d.ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    d.ctx->VSSetShader(d.vs.Get(), nullptr, 0);
    d.ctx->PSSetShader(d.ps.Get(), nullptr, 0);
    ID3D11Buffer* cb = d.params.Get();
    d.ctx->PSSetConstantBuffers(0, 1, &cb);
    ID3D11ShaderResourceView* srv[3] = {d.frame_srv.Get(), d.blur_srv.Get(),
                                        with_overlay ? d.overlay_srv.Get() : nullptr};
    d.ctx->PSSetShaderResources(0, 3, srv);
    ID3D11SamplerState* smp = d.sampler.Get();
    d.ctx->PSSetSamplers(0, 1, &smp);
    d.ctx->Draw(3, 0);

    if (!d.swap) return true;
    if (d.swap_w != target_w || d.swap_h != target_h) {
        d.ctx->OMSetRenderTargets(0, nullptr, nullptr);
        if (FAILED(d.swap->ResizeBuffers(0, static_cast<UINT>(target_w), static_cast<UINT>(target_h),
                                         DXGI_FORMAT_UNKNOWN, DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH)))
            return fail();
        d.swap_w = target_w;
        d.swap_h = target_h;
    }
    ComPtr<ID3D11Texture2D> back;
    if (FAILED(d.swap->GetBuffer(0, IID_PPV_ARGS(&back)))) return fail();
    d.ctx->CopyResource(back.Get(), d.target.Get());
    // Im Hintergrundmodus ohne Warten auf den Bildwechsel, damit Tests nicht am Monitor hängen.
    if (FAILED(d.swap->Present(background_mode() || !d.vsync ? 0 : 1, 0))) return fail();
    return true;
}

void PresenterD3D11::set_vsync(bool on) {
    d_->vsync = on;
}

bool PresenterD3D11::lost() const {
    return d_->lost;
}

bool PresenterD3D11::read_back(Image& out) {
    Impl& d = *d_;
    if (!d.target) return false;
    if (!d.staging) {
        D3D11_TEXTURE2D_DESC td = {};
        d.target->GetDesc(&td);
        td.Usage = D3D11_USAGE_STAGING;
        td.BindFlags = 0;
        td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        if (FAILED(d.dev->CreateTexture2D(&td, nullptr, &d.staging))) return false;
    }
    d.ctx->CopyResource(d.staging.Get(), d.target.Get());
    D3D11_MAPPED_SUBRESOURCE m = {};
    if (FAILED(d.ctx->Map(d.staging.Get(), 0, D3D11_MAP_READ, 0, &m))) return false;
    Image img(d.target_w, d.target_h);
    for (int y = 0; y < d.target_h; ++y)
        std::memcpy(&img.pixels[static_cast<std::size_t>(y) * static_cast<std::size_t>(d.target_w)],
                    static_cast<const std::uint8_t*>(m.pData) + static_cast<std::size_t>(y) * m.RowPitch,
                    static_cast<std::size_t>(d.target_w) * 4);
    d.ctx->Unmap(d.staging.Get(), 0);
    out = std::move(img);
    return true;
}

bool PresenterD3D11::set_exclusive(bool on) {
    if (!d_->swap || background_mode()) return false;
    if (FAILED(d_->swap->SetFullscreenState(on ? TRUE : FALSE, nullptr))) return false;
    d_->exclusive = on;
    return true;
}

std::unique_ptr<Presenter> make_presenter(const std::string& name, HWND hwnd) {
    if (name == "d3d11") return std::make_unique<PresenterD3D11>(hwnd, PresenterD3D11::Driver::Auto);
    if (name == "warp") return std::make_unique<PresenterD3D11>(hwnd, PresenterD3D11::Driver::Warp);
    if (name == "hardware") return std::make_unique<PresenterD3D11>(hwnd, PresenterD3D11::Driver::Hardware);
    throw std::runtime_error("unknown renderer: " + name);
}

bool known_presenter(const std::string& name) {
    return name == "d3d11" || name == "warp" || name == "hardware";
}

}  // namespace evermore
