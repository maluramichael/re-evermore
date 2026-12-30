// Grundbausteine: SHA1 über CNG, Hintergrundmodus.
#include <cstring>
#include <vector>

#include "check.h"
#include "core/background.h"
#include "core/sha1.h"
#include "os_compat.h"
#include "re/background.h"

using namespace evermore;
using evermore::test::check;

EVERMORE_TEST(core_sha1_vectors) {
    // Prüfwerte aus FIPS 180-2, Anhang A.
    const char* abc = "abc";
    check(sha1_hex(reinterpret_cast<const std::uint8_t*>(abc), 3) == "a9993e364706816aba3e25717850c26c9cd0d89d",
          "SHA1(\"abc\")");
    check(sha1_hex(nullptr, 0) == "da39a3ee5e6b4b0d3255bfef95601890afd80709", "SHA1 der leeren Eingabe");
    const char* two = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    check(sha1_hex(reinterpret_cast<const std::uint8_t*>(two), std::strlen(two)) ==
              "84983e441c3bd26ebaae4aa1f95129e5e54670f1",
          "SHA1 über zwei Blöcke");
    // Eine Million 'a' (FIPS 180-2, Anhang A.3) und die Längen um die Grenze, an der die Länge in einen zweiten Block
    // rutscht (55 und 56 Byte); die Prüfwerte der kurzen Längen aus sha1sum.
    const std::vector<std::uint8_t> million(1000000, 'a');
    check(sha1_hex(million.data(), million.size()) == "34aa973cd4c4daa4f61eeb2bdbad27316534016f",
          "SHA1 von einer Million a");
    check(sha1_hex(million.data(), 55) == "c1c8bbdc22796e28c0e15163d20899b65621d65a", "SHA1 von 55 mal a");
    check(sha1_hex(million.data(), 56) == "c2db330f6083854c99d4b5bfb6e8f29f201be699", "SHA1 von 56 mal a");
    check(sha1_hex(million.data(), 64) == "0098ba824b5c16427bd7a1122a5a442a25ec644d", "SHA1 von 64 mal a");
}

EVERMORE_TEST(core_background_env) {
    // Der Test läuft selbst im Hintergrundmodus (tools/build.py); Zustand merken und am Ende zurücksetzen.
    const bool before = background_mode();
    set_background_mode(false);
    check(!background_mode(), "aus nach set_background_mode(false)");
    check(!re::background_mode(kBackgroundEnv), "anvil sees it switched off");
    SetEnvironmentVariableA("EVERMORE_BACKGROUND", "0");
    check(!background_mode(), "\"0\" heißt aus");
    SetEnvironmentVariableA("EVERMORE_BACKGROUND", "");
    check(!background_mode(), "leer heißt aus");
    SetEnvironmentVariableA("EVERMORE_BACKGROUND", "yes");
    check(background_mode(), "jeder andere Wert heißt an");
    set_background_mode(true);
    check(background_mode(), "an nach set_background_mode(true)");
    check(re::background_mode(kBackgroundEnv), "anvil sees it switched on");
    set_background_mode(before);
}
