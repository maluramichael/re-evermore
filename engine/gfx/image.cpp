#include "gfx/image.h"

#include <cstdio>
#include <utility>

#include "core/bytes.h"

namespace evermore {

bool save_bmp(const Image& img, const std::wstring& path) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"wb") != 0 || !f) return false;
    const int row = (img.width * 3 + 3) & ~3;
    const std::uint32_t data_size = static_cast<std::uint32_t>(row * img.height);
    auto put16 = [&](std::uint16_t v) {
        std::fputc(v & 0xFF, f);
        std::fputc(v >> 8, f);
    };
    auto put32 = [&](std::uint32_t v) {
        put16(static_cast<std::uint16_t>(v));
        put16(static_cast<std::uint16_t>(v >> 16));
    };
    std::fputc('B', f);
    std::fputc('M', f);
    put32(54 + data_size);
    put32(0);
    put32(54);
    put32(40);
    put32(static_cast<std::uint32_t>(img.width));
    put32(static_cast<std::uint32_t>(img.height));
    put16(1);
    put16(24);
    put32(0);
    put32(data_size);
    put32(2835);
    put32(2835);
    put32(0);
    put32(0);
    std::vector<std::uint8_t> line(static_cast<std::size_t>(row), 0);
    for (int y = img.height - 1; y >= 0; --y) {
        for (int x = 0; x < img.width; ++x) {
            const std::uint32_t p = img.at(x, y);
            // x < Bildbreite eines Bilds im Speicher.
            // NOLINTBEGIN(bugprone-misplaced-widening-cast)
            line[static_cast<std::size_t>(3 * x)] = static_cast<std::uint8_t>(p);
            line[static_cast<std::size_t>(3 * x + 1)] = static_cast<std::uint8_t>(p >> 8);
            line[static_cast<std::size_t>(3 * x + 2)] = static_cast<std::uint8_t>(p >> 16);
            // NOLINTEND(bugprone-misplaced-widening-cast)
        }
        std::fwrite(line.data(), 1, line.size(), f);
    }
    const bool ok = std::ferror(f) == 0;
    std::fclose(f);
    return ok;
}

namespace {

// Kopf eines BMP (BITMAPFILEHEADER, 14 Byte, dann BITMAPINFOHEADER ab Byte 14).
constexpr std::size_t kBmpInfoAt = 14;
constexpr std::size_t kBmpHeaderMin = kBmpInfoAt + 40;
constexpr std::uint32_t kBmpUncompressed = 0;  // BI_RGB

bool read_all(const std::wstring& path, std::vector<std::uint8_t>& out) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"rb") != 0 || !f) return false;
    constexpr long kMaxBytes = static_cast<long>(kBmpHeaderMin) + 4L * kMaxBmpSide * kMaxBmpSide;
    std::fseek(f, 0, SEEK_END);
    const long size = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    bool ok = size > 0 && size <= kMaxBytes;
    if (ok) {
        out.resize(static_cast<std::size_t>(size));
        ok = std::fread(out.data(), 1, out.size(), f) == out.size();
    }
    std::fclose(f);
    return ok;
}

}  // namespace

bool load_bmp(const std::wstring& path, Image& img) {
    std::vector<std::uint8_t> b;
    // Kopf ab hier ungeprüft gelesen (peek): die Länge ist mit kBmpHeaderMin geprüft.
    if (!read_all(path, b) || b.size() < kBmpHeaderMin || b[0] != 'B' || b[1] != 'M') return false;
    const Bytes h(b);
    const std::uint32_t data_at = peek_u32(h, 10);
    const auto width = static_cast<std::int32_t>(peek_u32(h, kBmpInfoAt + 4));
    const auto raw_height = static_cast<std::int32_t>(peek_u32(h, kBmpInfoAt + 8));
    const std::uint16_t bpp = peek_u16(h, kBmpInfoAt + 14);
    // Bereich vor dem Vorzeichenwechsel prüfen: -INT32_MIN liefe über.
    if (raw_height < -kMaxBmpSide || raw_height > kMaxBmpSide || raw_height == 0) return false;
    const bool top_down = raw_height < 0;
    const std::int32_t height = top_down ? -raw_height : raw_height;
    if (peek_u32(h, kBmpInfoAt) < 40 || peek_u16(h, kBmpInfoAt + 12) != 1 || (bpp != 24 && bpp != 32) ||
        peek_u32(h, kBmpInfoAt + 16) != kBmpUncompressed || width <= 0 || width > kMaxBmpSide)
        return false;
    const std::size_t bytes = bpp / 8u;
    const std::size_t row = (static_cast<std::size_t>(width) * bytes + 3) & ~std::size_t{3};
    if (data_at > b.size() || (b.size() - data_at) / row < static_cast<std::size_t>(height)) return false;
    Image out(width, height);
    for (int y = 0; y < height; ++y) {
        const std::size_t line = data_at + row * static_cast<std::size_t>(top_down ? y : height - 1 - y);
        for (int x = 0; x < width; ++x) {
            const std::size_t p = line + bytes * static_cast<std::size_t>(x);
            out.at(x, y) = 0xFF000000u | static_cast<std::uint32_t>(b[p + 2]) << 16 |
                           static_cast<std::uint32_t>(b[p + 1]) << 8 | b[p];
        }
    }
    img = std::move(out);
    return true;
}

Image half_size(const Image& img) {
    Image out(img.width / 2, img.height / 2);
    for (int y = 0; y < out.height; ++y)
        for (int x = 0; x < out.width; ++x) {
            std::uint32_t sum[3] = {};
            for (int k = 0; k < 4; ++k) {
                const std::uint32_t p = img.at(2 * x + (k & 1), 2 * y + (k >> 1));
                for (int c = 0; c < 3; ++c) sum[c] += p >> (8 * c) & 0xFF;
            }
            out.at(x, y) = 0xFF000000u | (sum[2] / 4) << 16 | (sum[1] / 4) << 8 | sum[0] / 4;
        }
    return out;
}

}  // namespace evermore
