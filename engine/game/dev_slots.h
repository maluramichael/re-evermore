#pragma once
// Die neun Plätze der Entwicklerwerkzeuge (F5/F10, Menü mit Esc): je Platz ein Schnappschuss im Speicher dieses Laufs
// und, wenn ein Ordner gesetzt ist, die Platzdatei mit Metadaten und Vorschaubild daneben (game/devstate.h). Beim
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
    DevStateMeta meta;
    std::size_t ticks = 0;  // Logikbilder seit dem Start
    Image preview;          // halbe Bildgröße; leer: keins

    bool used() const { return memory.has_value() || file; }
};

enum class SlotFile : std::uint8_t { Ok, Missing, Broken, OtherStart };

class DevSlots {
public:
    // dir leer: Plätze nur im Speicher. start: Start dieses Laufs (boot, room 49, checkpoint ...).
    DevSlots(std::filesystem::path dir, std::string start);

    const SlotRecord& at(int slot) const;
    const std::string& start() const { return start_; }
    // Der Platz passt zu diesem Lauf (gleicher Start).
    bool loadable(int slot) const;

    // Sichert in Speicher und Datei. false, wenn die Datei nicht geschrieben werden konnte (der Platz im Speicher
    // gilt trotzdem).
    bool save(int slot, Snapshot snap, const DevStateMeta& meta, Image preview);
    // Löscht Speicher, Datei und Vorschaubild. false, wenn der Platz leer war.
    bool remove(int slot);
    // Eingaben aus der Platzdatei zum Nachspielen.
    SlotFile read_inputs(int slot, std::vector<std::uint16_t>& inputs) const;
    // Nach dem Nachspielen: der Stand liegt jetzt auch im Speicher, das nächste Laden ist sofort.
    void keep(int slot, Snapshot snap);

private:
    SlotRecord& rec(int slot);
    void scan(int slot);

    std::filesystem::path dir_;
    std::string start_;
    std::array<SlotRecord, debug::kDevSlots> slots_;
};

// Ortszeit wie in der Platzdatei: "2026-12-06 14:03:12".
std::string local_time_text();
// Spielzeit aus Logikbildern und Takt: "0:42", "1:02:03"; "?" ohne Takt.
std::string play_time_text(std::size_t ticks, int logic_hz);
// Zeile des Platzes im Menü (höchstens kSlotLabelChars Zeichen): "3 FIELD", "4 EMPTY".
constexpr std::size_t kSlotLabelChars = 14;
std::string slot_label(int slot, const SlotRecord& r);
// Angaben zum gewählten Platz im Menü.
std::vector<std::string> slot_details(const SlotRecord& r, const std::string& current_start);

}  // namespace evermore::game
