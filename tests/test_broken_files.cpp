// Broken files must end in an error (an exception with a message, or false), never in a crash, a read out of bounds or
// a giant allocation. The cases change bytes at random places, always the same ones (seeded), and find most under the
// sanitizers (job sanitizers in .github/workflows/platforms.yml, docs/cpp-rules.md of anvil).
// EVERMORE_TEST_BROKEN_ROUNDS sets how often each input is changed.
#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <new>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

#include "audio/song_data.h"
#include "autopilot/route.h"
#include "check.h"
#include "codec/codecs.h"
#include "game/checkpoint.h"
#include "game/devstate.h"
#include "game/flow.h"
#include "game/game.h"
#include "game/game_data.h"
#include "game/input.h"
#include "game/menu_stages.h"
#include "gfx/image.h"
#include "gfx/ppu_dump.h"
#include "os_compat.h"
#include "save/sram.h"
#include "script/memory.h"
#include "sprite/sprite_rom.h"
#include "support.h"
#include "text/dialogue.h"
#include "world/room.h"

using namespace evermore;
using evermore::test::check;

namespace {

namespace fs = std::filesystem;
using Buffer = std::vector<std::uint8_t>;
using Random = std::mt19937;

int rounds(int normal) {
    const char* text = std::getenv("EVERMORE_TEST_BROKEN_ROUNDS");
    return text ? std::atoi(text) : normal;
}

std::size_t below(Random& random, std::size_t limit) {
    return limit == 0 ? 0 : random() % limit;
}

Buffer noise(Random& random, std::size_t size) {
    Buffer out(size);
    std::generate(out.begin(), out.end(), [&] { return static_cast<std::uint8_t>(random()); });
    return out;
}

// Overwrites 1, 2 or 4 bytes with a value that is likely to hurt: a limit, a random number, a neighbour of the old.
void change_value(Buffer& bytes, std::size_t at, Random& random) {
    static constexpr std::uint32_t kNasty[] = {0,      1,       2,          0x7f,       0xff,      0x7fff,
                                               0xffff, 0x10000, 0x7fffffff, 0x80000000, 0xffffffff};
    static constexpr std::size_t kWidths[] = {1, 2, 4};
    if (at >= bytes.size()) return;
    const std::size_t width = (std::min)(kWidths[below(random, std::size(kWidths))], bytes.size() - at);
    std::uint32_t value = 0;
    std::memcpy(&value, bytes.data() + at, width);
    switch (below(random, 3)) {
        case 0:
            value = kNasty[below(random, std::size(kNasty))];
            break;
        case 1:
            value = static_cast<std::uint32_t>(random());
            break;
        default:
            value += static_cast<std::uint32_t>(below(random, 9)) - 4u;
            break;
    }
    std::memcpy(bytes.data() + at, &value, width);
}

// One to four values in [from, from + reach) changed.
void damage(Buffer& bytes, std::size_t from, std::size_t reach, Random& random) {
    for (std::size_t n = below(random, 4) + 1; n > 0; --n) change_value(bytes, from + below(random, reach), random);
}

// A damaged copy of a whole file, one in eight also cut off.
Buffer damaged_file(const Buffer& original, Random& random) {
    Buffer bytes = original;
    damage(bytes, 0, bytes.size(), random);
    if (below(random, 8) == 0) bytes.resize(below(random, bytes.size()));
    return bytes;
}

// For text formats: changed bytes mostly make a number unreadable, so two in three replace one with a number that is
// likely to hurt.
Buffer damaged_text(const Buffer& original, Random& random) {
    static constexpr const char* kNumbers[] = {"0",          "-1",         "65536",      "1000000000",
                                               "2147483647", "2147483648", "4294967295", "99999999999999999999"};
    std::string text(original.begin(), original.end());
    std::vector<std::size_t> numbers;
    for (std::size_t i = 0; i < text.size(); ++i)
        if (std::isdigit(static_cast<unsigned char>(text[i])) != 0 &&
            (i == 0 || std::isdigit(static_cast<unsigned char>(text[i - 1])) == 0))
            numbers.push_back(i);
    if (numbers.empty() || below(random, 3) == 0) return damaged_file(original, random);
    const std::size_t at = numbers[below(random, numbers.size())];
    std::size_t end = at;
    while (end < text.size() && std::isdigit(static_cast<unsigned char>(text[end])) != 0) ++end;
    text.replace(at, end - at, kNumbers[below(random, std::size(kNumbers))]);
    return Buffer(text.begin(), text.end());
}

// An exception with a message is the right answer to broken input. Running out of memory is not: then a size from the
// file was believed.
void must_not_hurt(const std::string& what, const std::function<void()>& read) {
    try {
        read();
    } catch (const std::bad_alloc&) {
        check(false, what + ": a size from the file was allocated unchecked");
    } catch (const std::length_error&) {
        check(false, what + ": a size from the file was allocated unchecked");
    } catch (const std::exception& e) {
        if (std::string(e.what()).empty()) check(false, what + ": exception without a message");
    }
}

struct TempFolder {
    fs::path path = fs::temp_directory_path() / ("evermore-broken-" + std::to_string(GetCurrentProcessId()));
    TempFolder() { fs::create_directories(path); }
    TempFolder(const TempFolder&) = delete;
    TempFolder(TempFolder&&) = delete;
    TempFolder& operator=(const TempFolder&) = delete;
    TempFolder& operator=(TempFolder&&) = delete;
    ~TempFolder() {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

void write(const fs::path& file, const Buffer& bytes) {
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

Buffer contents(const fs::path& file) {
    Buffer out;
    evermore::test::read_file(file, out);
    return out;
}

Buffer bytes_of(const std::string& text) {
    return Buffer(text.begin(), text.end());
}

std::string string_of(const Buffer& bytes) {
    return std::string(bytes.begin(), bytes.end());
}

void use_save(const Sram& sram) {
    std::vector<std::uint8_t> wram(script::kWramSize);
    for (int k = 0; k < kSaveSlots; ++k) {
        const SaveSlot slot = sram.slot(k);
        slot.location();
        slot.boy();
        slot.dog();
        restore_slot(slot, wram);
    }
}

// START in the title, B on the slot, B on "Yes", then walk and press in the map. Returns the map it ended in, -1 if the
// game is not in a map.
int play_save(const Buffer& rom, const Sram& sram) {
    const game::GameData game_data(rom, sram);
    game::Flow flow(game_data, std::make_unique<game::BootStage>(game_data));
    for (int i = 0; i < 6000 && flow.scene().frame() < 3600; ++i) {
        const int f = flow.scene().frame();
        Pad pad{};
        if (f >= evermore::test::kSceneRunStartStep && f < evermore::test::kSceneRunStartStep + 2)
            pad = Pad::Start;
        else if (f == 2300 || f == 2400)
            pad = Pad::B;
        else if (f > 2700)
            pad = f / 60 % 4 == 0 ? Pad::Right : f / 60 % 4 == 1 ? Pad::Down : f % 20 == 0 ? Pad::B : Pad{};
        flow.step(static_cast<std::uint16_t>(pad));
    }
    return flow.scene().info().map;
}

}  // namespace

EVERMORE_TEST(broken_save_file) {
    const TempFolder folder;
    const fs::path file = folder.path / "evermore.srm";
    Random random(1);
    for (int round = 0; round < rounds(100); ++round) {
        const std::size_t size = round % 4 == 0 ? below(random, 3 * kSramSize) : kSramSize;
        write(file, noise(random, size));
        must_not_hurt("save file, round " + std::to_string(round), [&] { use_save(load_sram(file)); });
    }
}

EVERMORE_TEST(broken_developer_slot) {
    const TempFolder folder;
    const fs::path file = folder.path / "slot1.txt";
    game::DevState state;
    state.start = "boot";
    state.rom = std::string(40, 'a');
    state.meta.scene = "FIELD";
    state.inputs = {0, 0, 0x8000, 0x8000, 1, 0};
    check(game::save_devstate(file, state), "developer slot written");
    const Buffer original = contents(file);
    Random random(2);
    for (int round = 0; round < rounds(400); ++round) {
        write(file, round % 8 == 0 ? noise(random, below(random, 2000)) : damaged_text(original, random));
        must_not_hurt("developer slot, round " + std::to_string(round), [&] {
            game::DevState out;
            game::load_devstate_header(file, out);
            if (game::load_devstate(file, out))
                check(out.inputs.size() <= game::kMaxDevStateInputs, "developer slot: inputs within the limit");
        });
    }
}

EVERMORE_TEST(broken_preview_picture) {
    const TempFolder folder;
    const fs::path file = folder.path / "slot1.bmp";
    check(save_bmp(Image(13, 7), file.wstring()), "picture written");
    const Buffer original = contents(file);
    Random random(3);
    for (int round = 0; round < rounds(400); ++round) {
        Buffer bytes = original;
        damage(bytes, 0, 54, random);  // the header
        if (below(random, 4) == 0) bytes.resize(below(random, bytes.size()));
        write(file, bytes);
        must_not_hurt("picture, round " + std::to_string(round), [&] {
            Image img;
            if (load_bmp(file.wstring(), img))
                check(img.pixels.size() == static_cast<std::size_t>(img.width) * static_cast<std::size_t>(img.height),
                      "picture: as many pixels as it says");
        });
    }
}

EVERMORE_TEST(broken_checkpoint_folder) {
    const TempFolder folder;
    const Buffer json = bytes_of(
        "{\"frame\": 2400, \"hdmaen_frame\": 0, \"midframe_writes\": [], \"ppu_regs\": {\"inidisp\": 15, "
        "\"hofs\": [1, 2, 3, 4]}, \"ppu_regs_extra\": {\"oamaddl\": 0}}");
    Random random(4);
    write(folder.path / "vram.bin", noise(random, 0x10000));
    write(folder.path / "cgram.bin", noise(random, 512));
    write(folder.path / "oam.bin", noise(random, 544));
    for (int round = 0; round < rounds(400); ++round) {
        write(folder.path / "state.json", damaged_text(json, random));
        must_not_hurt("checkpoint, round " + std::to_string(round), [&] {
            PpuState ppu;
            bool static_frame = false;
            std::string error;
            load_oracle_checkpoint(folder.path.wstring(), ppu, static_frame, error);
            check(game::checkpoint_frame(folder.path) <= static_cast<int>(game::kMaxDevStateInputs),
                  "checkpoint: a frame the replay can reach");
            const Buffer text = noise(random, below(random, 200));
            parse_ppu_regs(string_of(text), ppu.regs, error);
        });
    }
}

EVERMORE_TEST(broken_route_and_key_files) {
    const TempFolder folder;
    const Buffer route = bytes_of(
        "point door 100 200\nstep 3\ngoto door until map 12 limit=900\nwalk 5 6 x\npress a until control\n"
        "ring player-status\nfight until no-enemies\nexpect word 0adb 5\ngoto exit 2\nshot a\n# end\n");
    const Buffer keys = bytes_of("2121:Enter,2300:Right:20,2400:S\n2500:Up");
    const Buffer ini = bytes_of("[keys]\nUp=Up,W\nB=S\nmenu=F10\n");
    Random random(5);
    for (int round = 0; round < rounds(400); ++round) {
        const std::string what = "text file, round " + std::to_string(round);
        must_not_hurt(what, [&] {
            std::string error;
            autopilot::parse_section("broken", string_of(damaged_text(route, random)), error);
            game::KeyScript::parse(string_of(damaged_text(keys, random)), error);
            write(folder.path / "01_broken.route", damaged_text(route, random));
            autopilot::load_route(folder.path, error);
            write(folder.path / "keys.txt", damaged_text(keys, random));
            game::read_key_list(folder.path / "keys.txt", error);
            write(folder.path / "evermore.ini", damaged_text(ini, random));
            std::vector<std::string> errors;
            game::load_key_map((folder.path / "evermore.ini").wstring(), errors);
        });
    }
}

// Needs no game data: blocks of zeros, ones and noise for everything that unpacks bytes of the ROM.
EVERMORE_TEST(broken_packed_blocks) {
    Random random(6);
    for (int round = 0; round < rounds(600); ++round) {
        const std::size_t size = below(random, 600);
        const Buffer block = round % 16 == 0 ? Buffer(size, round % 32 == 0 ? 0 : 0xff) : noise(random, size);
        const std::string what = "block, round " + std::to_string(round);
        must_not_hurt(what + ", lzss", [&] { lzss_decompress(block, below(random, 4)); });
        must_not_hurt(what + ", grid", [&] {
            grid_decompress(block, 0, static_cast<int>(below(random, 256)), static_cast<int>(below(random, 256)),
                            static_cast<unsigned>(random()));
        });
        must_not_hurt(what + ", tile", [&] { tile_decompress(block, below(random, 4)); });
        must_not_hurt(what + ", tokens", [&] { text_readable(block); });
        must_not_hurt(what + ", room", [&] { read_room(block, static_cast<int>(below(random, kRoomCount))); });
        must_not_hurt(what + ", songs", [&] { audio::extract_songs(block); });
        must_not_hurt(what + ", sprites", [&] {
            const SpriteRom sprites(block);
            sprites.small_block(static_cast<std::uint16_t>(random()));
            sprites.large_block(static_cast<std::uint16_t>(random()));
            sprites.obj_palette(static_cast<std::uint16_t>(random()));
            read_large_slot_tables(block);
        });
    }
}

EVERMORE_TEST_DATA(broken_rom_maps) {
    const Buffer good = evermore::test::load_europe_rom(rom_dir);
    if (good.empty()) return check(false, "Europe ROM loaded");
    Buffer rom = good;
    Random random(7);
    for (int index = 0; index < kRoomCount; ++index) {
        const std::size_t start = room_offset(good, index);
        const std::size_t length = (std::min)(std::size_t(0x4000), good.size() - start);
        for (int round = 0; round < rounds(8); ++round) {
            // Mostly the head of the room, where the counts and sizes are; now and then its pointer.
            const bool pointer = round % 8 == 7;
            const std::size_t from = pointer ? kRoomPointerTable + 4 * static_cast<std::size_t>(index) : start;
            const std::size_t reach = pointer ? 4 : round % 2 ? length : (std::min)(length, std::size_t(0x80));
            damage(rom, from, reach, random);
            must_not_hurt("map " + std::to_string(index) + ", round " + std::to_string(round),
                          [&] { read_room(rom, index); });
            std::copy_n(good.begin() + static_cast<std::ptrdiff_t>(from), (std::min)(reach + 4, rom.size() - from),
                        rom.begin() + static_cast<std::ptrdiff_t>(from));
        }
    }
}

EVERMORE_TEST_DATA(broken_rom_texts_and_songs) {
    const Buffer good = evermore::test::load_europe_rom(rom_dir);
    if (good.empty()) return check(false, "Europe ROM loaded");
    Buffer rom = good;
    Random random(8);
    for (int round = 0; round < rounds(400); ++round) {
        const int id = static_cast<int>(below(random, kTextCount));
        const std::size_t entry = kTextPointerTable + 3 * static_cast<std::size_t>(id);
        const std::size_t text = text_pointer(good, id).offset;
        damage(rom, entry, 3, random);
        damage(rom, text, 32, random);
        damage(rom, kTextFollowTable, 14 * 256, random);
        must_not_hurt("text " + std::to_string(id), [&] { text_readable(text_raw(rom, id)); });
        rom = good;
    }
    for (int round = 0; round < rounds(40); ++round) {
        damage(rom, audio::kSongTable, 3 * audio::kSongCount, random);
        damage(rom, hirom_to_file(read_u24(good, audio::kSongTable + 3 * below(random, audio::kSongCount))), 64,
               random);
        must_not_hurt("songs, round " + std::to_string(round), [&] {
            const audio::SongBank bank = audio::extract_songs(rom);
            std::vector<std::uint8_t> aram(0x10000);
            bank.load_driver(aram.data());
            for (int song = 0; song < audio::kSongCount; ++song) bank.load_song(song, aram.data());
        });
        rom = good;
    }
}

// A save with a right checksum and wrong values inside: the load menu shows it, the game loads it and runs on.
EVERMORE_TEST_DATA(broken_save_in_game) {
    const Buffer rom = evermore::test::load_europe_rom(rom_dir);
    if (rom.empty()) return check(false, "Europe ROM loaded");
    Sram good;
    try {
        good = load_sram(evermore::test::rom_file(rom_dir, "../save/menu_a.srm"));
    } catch (const std::runtime_error&) {
        return evermore::test::skip(rom_dir + "/../save/menu_a.srm is missing");
    }
    int slot = 0;
    while (slot + 1 < kSaveSlots && !good.slot_valid(slot)) ++slot;
    good.set_last_slot(slot);
    const int map = play_save(rom, good);
    check(map >= 0, "the unchanged save loads into a map (map " + std::to_string(map) + ")");
    Random random(9);
    for (int round = 0; round < rounds(60); ++round) {
        SaveSlot damaged = good.slot(slot);
        Buffer data(damaged.data.begin(), damaged.data.end());
        damage(data, 0, data.size(), random);
        std::copy(data.begin(), data.end(), damaged.data.begin());
        Sram sram = good;
        sram.put_slot(slot, damaged);
        must_not_hurt("loaded save, round " + std::to_string(round), [&] { play_save(rom, sram); });
    }
}
