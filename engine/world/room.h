#pragma once
// A map (room) of Secret of Evermore, converted from the Europe ROM into own data (extraction).
// Format: room blob after r-bin/everscript-vscode docs/map-format/room-reference.md (MIT, US ROM), checked against
// the Europe ROM and Mesen2 dumps (secret-of-evermore-re soe/room.py). After read_room nothing needs the ROM
// any more: characters, palettes, grid and stamps lie decoded in Room.
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "codec/codecs.h"

namespace evermore {

// Europe addresses (file offsets), found via the same reading routines as in the US ROM.
constexpr std::size_t kRoomPointerTable = 0x20FDE4;  // $E0FDE4, 4 bytes per room: 00 lo mid bank
constexpr int kRoomCount = 127;
constexpr int kCathedralRoom = 16;                   // cathedral: default map of Engine (-room) and launcher
constexpr std::size_t kTilePointerTable = 0x2F0000;  // $EF0000 (US $EE0000), 3 bytes per graphic
constexpr int kTileCount = 6708;
constexpr std::size_t kPaletteBase = 0x1DC323;  // $9D:C323 + 32 * family (US $9C:C322), loader $90D070
// BG palettes 1-7 come from the first seven families; the loader also uploads the others ($90D043).
constexpr std::size_t kRoomBgFamilies = 7;

struct Stamp {
    std::uint16_t bg1 = 0;        // tile word of the front layer (treetops, roof edges)
    std::uint16_t bg2 = 0;        // tile word of the floor
    std::uint16_t collision = 0;  // collision word
};

// Section 2, tile animation: per channel a frame sequence that the game code ($90A1B9) loads into the graphics slot
// anim_first_slot + channel. A frame lasts ticks game frames; the game copies the graphic raw (128 bytes
// from table entry + 1, four 8x8 characters in quadrant order).
struct AnimFrame {
    std::uint8_t ticks = 0;
    std::uint16_t graphic = 0;
    std::array<std::uint8_t, 128> chars{};
};
struct AnimChannel {
    std::uint8_t group = 0;  // byte 0 of the entry: scripts switch channels via this number
    std::vector<AnimFrame> frames;
};

// Colour cycle from the room (3 bytes, loader $9090A2, registration $90D532): palette row row (bits 4-6 of byte 0),
// first colour row*16 + (byte 0 & 15) + 1, length colours, one colour further every |speed| frames, direction after
// the sign.
struct PaletteCycle {
    std::uint8_t b0 = 0, length = 0;
    std::int8_t speed = 0;
};

// Section 3, objects (doors and other cells that scripts switch; loader $909125, docs/maps.md in
// secret-of-evermore-re). An object has the states 0 to steps.size(); step s switches between state s and
// s+1 by XORing the pointers of the affected cells with the values from cells.
struct ObjectStep {
    std::uint8_t delay = 0;     // frames until the next step of a running switch ($90A421)
    int col = 0, row = 0;       // cell top left
    int width = 0, height = 0;  // rectangle in cells; the stamp goes through it row by row
    struct Cell {
        int dx = 0, dy = 0;
        std::uint16_t xor_value = 0;
    };
    std::vector<Cell> cells;  // only cells with a set mask bit, row by row
};
struct RoomObject {
    std::vector<ObjectStep> steps;
};

// List of triggers in the room blob (rectangle y0, x0, y1, x1 and script number, 6 bytes per entry): SNES address of
// the first entry (as the loader puts it at $1066/$106B) and length in bytes.
struct TriggerList {
    std::uint32_t address = 0;
    int bytes = 0;
};

struct Room {
    int index = 0;
    std::array<std::uint8_t, 13> header{};  // +4 TM, +5 TS, +6 CGADSUB, +7 CGWSEL, +8 scroll kind ($7E241F)
    std::vector<PaletteCycle> cycles;
    std::vector<AnimChannel> anims;
    int anim_first_slot = 0;  // slot of the first animation channel (= number of graphics from block 1)
    int width = 0;            // in 16x16 cells
    int height = 0;
    TriggerList step_triggers;                                 // step triggers ($1064/$1066)
    TriggerList button_triggers;                               // button triggers: B before it ($1069/$106B)
    std::vector<std::uint16_t> families;                       // palette families, BG palettes 1-7 are the first seven
    std::vector<std::array<std::uint16_t, 16>> family_colors;  // of every family, also those after the seventh
    std::vector<std::uint16_t> graphics;  // graphic IDs per slot: block 1, then frame 0 of every animation channel
    std::vector<std::uint16_t> grid;      // w*h stamp IDs (base + 8 * index)
    std::vector<Stamp> stamps;
    std::vector<RoomObject> objects;
    std::vector<std::uint8_t> chars;  // BG characters as in VRAM from $4000: 1024 tiles of 32 bytes (4bpp)
    // Block 3 unpacked (stamp slices BG1, BG2, collision). The loader unpacks it via the LZSS ring $7FA000
    // and puts it into VRAM from $4000 as a buffer, before the characters of the slots go over it ($9091E2).
    std::vector<std::uint8_t> planar;
    std::array<std::array<std::uint16_t, 16>, 8> cgram{};  // row 0 (HUD) stays 0, rows 1-7 from the families

    const Stamp& stamp_at(int cell) const;
};

std::size_t room_offset(Bytes rom, int index);
// Reads and decodes room index (0 to 126). Exception on broken data.
Room read_room(Bytes rom, int index);
// CHR index of the top left 8x8 tile of a graphics slot (room-reference.md section 5).
int slot_chr(int slot);

}  // namespace evermore
