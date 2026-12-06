#include "core/sha1.h"

#include <windows.h>

#include <bcrypt.h>

namespace evermore {

std::string sha1_hex(const std::uint8_t* data, std::size_t size) {
    unsigned char digest[20] = {};
    // BCryptHash (ab Windows 10) rechnet in einem Aufruf; der Pseudo-Handle erspart Öffnen und Schließen.
    if (!BCRYPT_SUCCESS(BCryptHash(BCRYPT_SHA1_ALG_HANDLE, nullptr, 0, const_cast<PUCHAR>(data),
                                   static_cast<ULONG>(size), digest, sizeof(digest))))
        return {};
    static const char hex[] = "0123456789abcdef";
    std::string out;
    out.reserve(40);
    for (unsigned char b : digest) {
        out += hex[b >> 4];
        out += hex[b & 15];
    }
    return out;
}

}  // namespace evermore
