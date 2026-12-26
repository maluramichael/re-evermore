#pragma once
// Die neun Plätze der Entwicklerwerkzeuge (F5/F9, Menü mit Esc oder F10): je Platz ein Schnappschuss im Speicher dieses
// Laufs und, wenn ein Ordner gesetzt ist, die Platzdatei mit Metadaten und Vorschaubild daneben (game/devstate.h). Beim
// Programmstart liest DevSlots nur die Köpfe und Vorschaubilder; die Eingaben liest erst das Laden (read_inputs).
// Zustand der Entwicklerwerkzeuge, nicht des Spiels: nichts davon gelangt in Szenen oder PpuState.
#include <array>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "debug/debug_keys.h"
#include "game/devstate.h"
#include "game/flow.h"
#include "gfx/image.h"

namespace evermore::game {

struct SlotRecord {
    std::optional<Snapshot> memory;  // im Speicher dieses Laufs: lädt sofort
    bool file = false;               // Platzdatei vorhanden (Kopf lesbar)
    std::string start;               // Start des Ablaufs, zu dem der Platz gehört
    std::string rom;                 // SHA1 der ROM, mit der gespielt wurde
    DevStateMeta meta;
    std::size_t ticks = 0;  // Logikbilder seit dem Start
    Image preview;          // halbe Bildgröße; leer: keins

    bool used() const { return memory.has_value() || file; }
};

enum class SlotFile : std::uint8_t { Ok, Missing, Broken, OtherStart, OtherRom };
enum class SlotSave : std::uint8_t { Saved, NoFile, TooLong };
enum class SlotErase : std::uint8_t { Erased, Empty, Failed };

// Öffnet eine Platzdatei zum Nachspielen und prüft Kopf, ROM und Start (Plätze und -load, game/startup.h); die
// Eingaben liest reader danach in Portionen (Broken kann dann noch beim Lesen der Läufe kommen).
SlotFile open_devstate(const std::filesystem::path& file, const std::string& rom, const std::string& start,
                       DevStateReader& reader);

class DevSlots {
public:
    // dir leer: Plätze nur im Speicher. start: Start dieses Laufs (boot, room 49, checkpoint ...). rom: SHA1 der
    // geladenen ROM; Plätze einer anderen ROM sind sichtbar, aber nicht ladbar.
    DevSlots(std::filesystem::path dir, std::string start, std::string rom);

    const SlotRecord& at(int slot) const;
    const std::string& start() const { return start_; }
    const std::string& rom() const { return rom_; }
    // Der Platz passt zu diesem Lauf (gleicher Start, gleiche ROM).
    bool loadable(int slot) const;

    // Sichert in Speicher und Datei. NoFile: die Datei war nicht schreibbar (der Platz im Speicher gilt trotzdem).
    // TooLong: mehr als kMaxDevStateInputs Logikbilder, nichts gesichert.
    // Without to_file (a teleported run, whose inputs cannot be replayed) the snapshot stays in memory and the slot's
    // file of an earlier run is kept.
    SlotSave save(int slot, Snapshot snap, const DevStateMeta& meta, Image preview);
    // Löscht Speicher, Datei und Vorschaubild. Failed: die Datei ließ sich nicht löschen, der Platz bleibt belegt.
    SlotErase remove(int slot);
    // open_devstate für die Datei des Platzes mit ROM und Start dieses Laufs.
    SlotFile open_file(int slot, DevStateReader& reader) const;
    // Dasselbe am Stück.
    SlotFile read_inputs(int slot, std::vector<std::uint16_t>& inputs) const;
    // Nach dem Nachspielen: der Stand liegt jetzt auch im Speicher, das nächste Laden ist sofort.
    void keep(int slot, Snapshot snap);

private:
    SlotRecord& rec(int slot);
    void scan(int slot);

    std::filesystem::path dir_;
    std::string start_;
    std::string rom_;
    std::array<SlotRecord, debug::kDevSlots> slots_;
};

// Ortszeit wie in der Platzdatei: "2026-12-06 14:03:12".
std::string local_time_text();
// Spielzeit aus Logikbildern und Takt: "0:42", "1:02:03"; "?" ohne Takt.
std::string play_time_text(std::size_t ticks, int logic_hz);
// Zeile des Platzes im Menü (höchstens kSlotLabelChars Zeichen): "3 FIELD", "4 EMPTY".
constexpr std::size_t kSlotLabelChars = 14;
std::string slot_label(int slot, const SlotRecord& r);
// Angaben zum gewählten Platz im Menü; start und rom: die dieses Laufs (fremde werden genannt).
std::vector<std::string> slot_details(const SlotRecord& r, const std::string& start, const std::string& rom);

}  // namespace evermore::game
