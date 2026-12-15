// PNG lesen und schreiben auf macOS über ImageIO (Bordmittel), das Gegenstück zu png.cpp (WIC). Nur für Bildtests.
#include <CoreFoundation/CoreFoundation.h>
#include <CoreGraphics/CoreGraphics.h>
#include <ImageIO/ImageIO.h>

#include <memory>

#include "core/utf8.h"
#include "gfx/png.h"

namespace evermore {
namespace {

// Freigabe für CoreFoundation-Objekte (Create-Regel).
struct CfRelease {
    void operator()(const void* p) const {
        if (p) CFRelease(p);
    }
};
template <class T>
using Cf = std::unique_ptr<std::remove_pointer_t<T>, CfRelease>;

Cf<CFURLRef> file_url(const std::wstring& path) {
    const std::string utf8 = narrow(path);
    return Cf<CFURLRef>(CFURLCreateFromFileSystemRepresentation(
        nullptr, reinterpret_cast<const UInt8*>(utf8.c_str()), static_cast<CFIndex>(utf8.size()), false));
}

}  // namespace

bool load_png(const std::wstring& path, Image& out, std::string& error) {
    const Cf<CFURLRef> url = file_url(path);
    if (!url) return error = "Pfad ungültig", false;
    const Cf<CGImageSourceRef> source(CGImageSourceCreateWithURL(url.get(), nullptr));
    if (!source || CGImageSourceGetCount(source.get()) < 1) return error = "Bild nicht lesbar", false;
    const Cf<CGImageRef> image(CGImageSourceCreateImageAtIndex(source.get(), 0, nullptr));
    if (!image) return error = "kein Bild in der Datei", false;
    const std::size_t w = CGImageGetWidth(image.get()), h = CGImageGetHeight(image.get());
    if (w == 0 || h == 0 || w * h * 4 > 0xFFFFFFFFu) return error = "Bildgröße nicht lesbar", false;
    Image img(static_cast<int>(w), static_cast<int>(h));
    // Das Bild in seinem eigenen Farbraum in einen BGRA-Puffer zeichnen: ohne Umrechnung der Farben.
    Cf<CGColorSpaceRef> space(CGColorSpaceRetain(CGImageGetColorSpace(image.get())));
    if (!space || CGColorSpaceGetModel(space.get()) != kCGColorSpaceModelRGB) space.reset(CGColorSpaceCreateWithName(kCGColorSpaceSRGB));
    const Cf<CGContextRef> ctx(CGBitmapContextCreate(img.pixels.data(), w, h, 8, w * 4, space.get(),
                                                     kCGImageAlphaNoneSkipFirst | kCGBitmapByteOrder32Little));
    if (!ctx) return error = "Umwandlung nach BGRA fehlgeschlagen", false;
    CGContextDrawImage(ctx.get(), CGRectMake(0, 0, static_cast<CGFloat>(w), static_cast<CGFloat>(h)), image.get());
    for (auto& p : img.pixels) p |= 0xFF000000u;  // Alpha immer voll
    out = std::move(img);
    return true;
}

bool save_png(const Image& img, const std::wstring& path) {
    if (img.width <= 0 || img.height <= 0) return false;
    const Cf<CFURLRef> url = file_url(path);
    if (!url) return false;
    const Cf<CGColorSpaceRef> space(CGColorSpaceCreateWithName(kCGColorSpaceSRGB));
    std::vector<std::uint32_t> pixels = img.pixels;
    for (auto& p : pixels) p |= 0xFF000000u;
    const Cf<CGContextRef> ctx(CGBitmapContextCreate(pixels.data(), static_cast<std::size_t>(img.width),
                                                     static_cast<std::size_t>(img.height), 8,
                                                     static_cast<std::size_t>(img.width) * 4, space.get(),
                                                     kCGImageAlphaNoneSkipFirst | kCGBitmapByteOrder32Little));
    if (!ctx) return false;
    const Cf<CGImageRef> image(CGBitmapContextCreateImage(ctx.get()));
    if (!image) return false;
    const Cf<CGImageDestinationRef> dest(CGImageDestinationCreateWithURL(url.get(), CFSTR("public.png"), 1, nullptr));
    if (!dest) return false;
    CGImageDestinationAddImage(dest.get(), image.get(), nullptr);
    return CGImageDestinationFinalize(dest.get());
}

}  // namespace evermore
