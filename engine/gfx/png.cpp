#include "gfx/png.h"

#include <windows.h>
#include <wincodec.h>

#include <vector>

namespace evermore {
namespace {

// COM für diesen Thread; RPC_E_CHANGED_MODE heißt, jemand hat COM schon anders eingerichtet, das reicht für WIC.
bool com_ready() {
    const HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    return SUCCEEDED(hr) || hr == RPC_E_CHANGED_MODE;
}

template <class T>
struct Com {
    T* p = nullptr;
    ~Com() {
        if (p) p->Release();
    }
    T** put() { return &p; }
    T* operator->() const { return p; }
};

}  // namespace

bool load_png(const std::wstring& path, Image& out, std::string& error) {
    if (!com_ready()) return error = "COM nicht verfügbar", false;
    Com<IWICImagingFactory> factory;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(factory.put()))))
        return error = "WIC nicht verfügbar", false;
    Com<IWICBitmapDecoder> decoder;
    if (FAILED(factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand,
                                                  decoder.put())))
        return error = "Bild nicht lesbar", false;
    Com<IWICBitmapFrameDecode> frame;
    if (FAILED(decoder->GetFrame(0, frame.put()))) return error = "kein Bild in der Datei", false;
    Com<IWICFormatConverter> conv;
    if (FAILED(factory->CreateFormatConverter(conv.put())) ||
        FAILED(conv->Initialize(frame.p, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0.0,
                                WICBitmapPaletteTypeCustom)))
        return error = "Umwandlung nach BGRA fehlgeschlagen", false;
    UINT w = 0, h = 0;
    conv->GetSize(&w, &h);
    Image img(static_cast<int>(w), static_cast<int>(h));
    if (FAILED(conv->CopyPixels(nullptr, w * 4, w * h * 4, reinterpret_cast<BYTE*>(img.pixels.data()))))
        return error = "Pixel nicht lesbar", false;
    for (auto& p : img.pixels) p |= 0xFF000000u;  // BGRA im Speicher ist 0xAARRGGBB; Alpha immer voll
    out = std::move(img);
    return true;
}

bool save_png(const Image& img, const std::wstring& path) {
    if (!com_ready()) return false;
    Com<IWICImagingFactory> factory;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(factory.put()))))
        return false;
    Com<IWICStream> stream;
    if (FAILED(factory->CreateStream(stream.put())) || FAILED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE)))
        return false;
    Com<IWICBitmapEncoder> encoder;
    if (FAILED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, encoder.put())) ||
        FAILED(encoder->Initialize(stream.p, WICBitmapEncoderNoCache)))
        return false;
    Com<IWICBitmapFrameEncode> frame;
    if (FAILED(encoder->CreateNewFrame(frame.put(), nullptr)) || FAILED(frame->Initialize(nullptr))) return false;
    if (FAILED(frame->SetSize(static_cast<UINT>(img.width), static_cast<UINT>(img.height)))) return false;
    WICPixelFormatGUID fmt = GUID_WICPixelFormat24bppBGR;
    if (FAILED(frame->SetPixelFormat(&fmt))) return false;
    std::vector<BYTE> all;
    all.reserve(static_cast<std::size_t>(img.width) * 3 * static_cast<std::size_t>(img.height));
    for (int y = 0; y < img.height; ++y) {
        for (int x = 0; x < img.width; ++x) {
            const std::uint32_t p = img.at(x, y);
            all.push_back(static_cast<BYTE>(p));
            all.push_back(static_cast<BYTE>(p >> 8));
            all.push_back(static_cast<BYTE>(p >> 16));
        }
    }
    const UINT stride = static_cast<UINT>(img.width) * 3;
    if (fmt != GUID_WICPixelFormat24bppBGR) return false;  // Encoder hätte ein anderes Format verlangt
    if (FAILED(frame->WritePixels(static_cast<UINT>(img.height), stride, static_cast<UINT>(all.size()), all.data())))
        return false;
    return SUCCEEDED(frame->Commit()) && SUCCEEDED(encoder->Commit());
}

}  // namespace evermore
