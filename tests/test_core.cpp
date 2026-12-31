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
    // Test vectors from FIPS 180-2, Appendix A.
    const char* abc = "abc";
    check(sha1_hex(reinterpret_cast<const std::uint8_t*>(abc), 3) == "a9993e364706816aba3e25717850c26c9cd0d89d",
          "SHA1(\"abc\")");
    check(sha1_hex(nullptr, 0) == "da39a3ee5e6b4b0d3255bfef95601890afd80709", "SHA1 of empty input");
    const char* two = "abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq";
    check(sha1_hex(reinterpret_cast<const std::uint8_t*>(two), std::strlen(two)) ==
              "84983e441c3bd26ebaae4aa1f95129e5e54670f1",
          "SHA1 over two blocks");
    // One million 'a' bytes (FIPS 180-2, Appendix A.3) and sizes on either side of the boundary where the length moves
    // into a second block (55 and 56 bytes). The expected hashes for the short inputs come from sha1sum.
    const std::vector<std::uint8_t> million(1000000, 'a');
    check(sha1_hex(million.data(), million.size()) == "34aa973cd4c4daa4f61eeb2bdbad27316534016f",
          "SHA1 of one million a bytes");
    check(sha1_hex(million.data(), 55) == "c1c8bbdc22796e28c0e15163d20899b65621d65a", "SHA1 of 55 a bytes");
    check(sha1_hex(million.data(), 56) == "c2db330f6083854c99d4b5bfb6e8f29f201be699", "SHA1 of 56 a bytes");
    check(sha1_hex(million.data(), 64) == "0098ba824b5c16427bd7a1122a5a442a25ec644d", "SHA1 of 64 a bytes");
}

EVERMORE_TEST(core_background_env) {
    // The test itself runs in background mode (tools/build.py), so save and restore the setting.
    const bool before = background_mode();
    set_background_mode(false);
    check(!background_mode(), "off after set_background_mode(false)");
    check(!re::background_mode(kBackgroundEnv), "anvil sees it switched off");
    SetEnvironmentVariableA("EVERMORE_BACKGROUND", "0");
    check(!background_mode(), "\"0\" means off");
    SetEnvironmentVariableA("EVERMORE_BACKGROUND", "");
    check(!background_mode(), "empty means off");
    SetEnvironmentVariableA("EVERMORE_BACKGROUND", "yes");
    check(background_mode(), "any other value means on");
    set_background_mode(true);
    check(background_mode(), "on after set_background_mode(true)");
    check(re::background_mode(kBackgroundEnv), "anvil sees it switched on");
    set_background_mode(before);
}
