// Grundbausteine: SHA1 über CNG, Hintergrundmodus.
#include <cstring>

#include "check.h"
#include "core/background.h"
#include "core/sha1.h"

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
}

EVERMORE_TEST(core_background_env) {
    // Der Test läuft selbst im Hintergrundmodus (tools/build.ps1); Zustand merken und am Ende zurücksetzen.
    const bool before = background_mode();
    set_background_mode(false);
    check(!background_mode(), "aus nach set_background_mode(false)");
    SetEnvironmentVariableA("EVERMORE_BACKGROUND", "0");
    check(!background_mode(), "\"0\" heißt aus");
    SetEnvironmentVariableA("EVERMORE_BACKGROUND", "");
    check(!background_mode(), "leer heißt aus");
    SetEnvironmentVariableA("EVERMORE_BACKGROUND", "yes");
    check(background_mode(), "jeder andere Wert heißt an");
    set_background_mode(true);
    check(background_mode(), "an nach set_background_mode(true)");
    set_background_mode(before);
}
