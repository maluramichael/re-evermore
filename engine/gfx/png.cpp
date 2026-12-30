#include "gfx/png.h"

#include <windows.h>

#include <wincodec.h>

#include <climits>
#include <cstdint>
#include <vector>

#include "re/com_ptr.h"

namespace evermore {
namespace {

// COM für die Dauer eines Aufrufs. Nur ein eigener erfolgreicher CoInitializeEx (S_OK oder S_FALSE) wird mit
// CoUninitialize ausgeglichen; RPC_E_CHANGED_MODE heißt, jemand hat COM in diesem Thread schon anders eingerichtet,
// das reicht für WIC und gehört nicht uns. Muss vor den ComPtr angelegt werden, damit es nach ihnen endet.
class ComScope {
public:
    ComScope() : hr_(CoInitializeEx(nullptr, COINIT_MULTITHREADED)) {}
    ~ComScope() {
        if (SUCCEEDED(hr_)) CoUninitialize();
    }
    ComScope(const ComScope&) = delete;
    ComScope& operator=(const ComScope&) = delete;
    bool ready() const { return SUCCEEDED(hr_) || hr_ == RPC_E_CHANGED_MODE; }

private:
    HRESULT hr_;
};

}  // namespace

bool load_png(const std::wstring& path, Image& out, std::string& error) {
    const ComScope com;
    if (!com.ready()) return error = "COM nicht verfügbar", false;
    re::ComPtr<IWICImagingFactory> factory;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(factory.put()))))
        return error = "WIC nicht verfügbar", false;
    re::ComPtr<IWICBitmapDecoder> decoder;
    if (FAILED(factory->CreateDecoderFromFilename(path.c_str(), nullptr, GENERIC_READ, WICDecodeMetadataCacheOnDemand,
                                                  decoder.put())))
        return error = "Bild nicht lesbar", false;
    re::ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(decoder->GetFrame(0, frame.put()))) return error = "kein Bild in der Datei", false;
    re::ComPtr<IWICFormatConverter> conv;
    if (FAILED(factory->CreateFormatConverter(conv.put())) ||
        FAILED(conv->Initialize(frame.get(), GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0.0,
                                WICBitmapPaletteTypeCustom)))
        return error = "Umwandlung nach BGRA fehlgeschlagen", false;
    UINT w = 0, h = 0;
    if (FAILED(conv->GetSize(&w, &h))) return error = "Bildgröße nicht lesbar", false;
    // CopyPixels nimmt die Puffergröße als UINT: größere Bilder sind hier kein Prüfbild.
    if (static_cast<std::uint64_t>(w) * h * 4 > UINT_MAX) return error = "Bild zu groß", false;
    Image img(static_cast<int>(w), static_cast<int>(h));
    if (FAILED(conv->CopyPixels(nullptr, w * 4, w * h * 4, reinterpret_cast<BYTE*>(img.pixels.data()))))
        return error = "Pixel nicht lesbar", false;
    for (auto& p : img.pixels) p |= 0xFF000000u;  // BGRA im Speicher ist 0xAARRGGBB; Alpha immer voll
    out = std::move(img);
    return true;
}

bool save_png(const Image& img, const std::wstring& path) {
    const ComScope com;
    if (!com.ready()) return false;
    re::ComPtr<IWICImagingFactory> factory;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(factory.put()))))
        return false;
    re::ComPtr<IWICStream> stream;
    if (FAILED(factory->CreateStream(stream.put())) ||
        FAILED(stream->InitializeFromFilename(path.c_str(), GENERIC_WRITE)))
        return false;
    re::ComPtr<IWICBitmapEncoder> encoder;
    if (FAILED(factory->CreateEncoder(GUID_ContainerFormatPng, nullptr, encoder.put())) ||
        FAILED(encoder->Initialize(stream.get(), WICBitmapEncoderNoCache)))
        return false;
    re::ComPtr<IWICBitmapFrameEncode> frame;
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
