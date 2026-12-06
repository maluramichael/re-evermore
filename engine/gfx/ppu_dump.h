#pragma once
// PPU-Abzüge aus Mesen2 laden, für Bildtests des Renderers und den Vergleich einer Szene mit dem Orakel.
//
// Ein Abzug ist ein Ordner (erzeugt von secret-of-evermore-re/tools/mesen/ppu/renderer_dump.lua):
//   vram.bin (64 KB), cgram.bin (512 B), oam.bin (544 B)  Speicher am Bildende
//   regs.txt   rohe Register in den Feldnamen von PpuRegs, je Zeile key=wert (dezimal); bgsc0..3, hofs0..3, vofs0..3
//              stehen für die Felder der Arrays
//   screen.bin Mesens Ausgabepuffer, 256 x 239 Wörter 0xAARRGGBB (little-endian); ohne Overscan liegen die 224
//              sichtbaren Zeilen in den Pufferzeilen 7 bis 230
//   writes.txt Registerschreibzugriffe im Bild: "scanline hclock register wert"; Zugriffe in Scanline 1 bis 224
//              hießen, dass das Bild zeilenweise wechselt (dann reicht regs.txt allein nicht)
#include <string>

#include "gfx/image.h"
#include "gfx/ppu.h"

namespace evermore {

// Liest regs.txt-Text. Unbekannte Schlüssel sind ein Fehler (Tippfehler fallen so auf), fehlende bleiben Vorgabe.
bool parse_ppu_regs(const std::string& text, PpuRegs& out, std::string& error);

// Lädt vram.bin, cgram.bin, oam.bin und regs.txt aus dir. lines bleibt leer.
bool load_ppu_dump(const std::wstring& dir, PpuState& out, std::string& error);

// Nur vram.bin, cgram.bin und oam.bin (gleiches Format in beiden Abzugsarten).
bool load_ppu_memory(const std::wstring& dir, PpuState& out, std::string& error);

// Prüfpunkt des Slice-Orakels (docs/slice.md, .local/oracle/<nn>-<name>/): Speicher wie oben, Register aus
// state.json (ppu_regs am Bildanfang, oamaddl/oamaddh aus ppu_regs_extra). static_frame = false, wenn das Bild
// zeilenweise wechselt (midframe_writes oder hdmaen_frame), dann reicht ppu_regs allein nicht.
bool load_oracle_checkpoint(const std::wstring& dir, PpuState& out, bool& static_frame, std::string& error);

// Lädt screen.bin und schneidet die sichtbaren Zeilen aus (224, mit overscan 239).
bool load_mesen_screen(const std::wstring& path, bool overscan, Image& out, std::string& error);

// Höchste Scanline 1 bis 224, in der writes.txt einen Registerzugriff zeigt; 0 wenn keiner (Bild ohne Wechsel).
int dump_mid_frame_writes(const std::wstring& path);

}  // namespace evermore
