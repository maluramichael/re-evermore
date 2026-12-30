#pragma once
// Ton der Engine: der Tonchip (audio/apu) mit dem Nachbau des Soundtreibers (audio/driver), gesteuert wie im Spiel
// über die vier Ports und das Hochladen über den Lader des Treibers. Die Spiellogik meldet, was die SNES-CPU wann
// schickt. Der Tonchip läuft nur, soweit ihn jemand treibt: run_until() mit take_samples() (so die Engine, ein
// Logikschritt nach dem anderen, game/game_audio.h) oder render() (so viele Samples, wie verlangt). Die Methoden
// sperren sich selbst.
//
// Zeitbasis ist der Master-Takt der SNES seit dem Einschalten (PAL 21,28 MHz, 425568 je Bild). Der Tonchip läuft mit
// eigenem Quarz; Zeitpunkte werden wie in Mesen2 mit kClockRatio in seine Takte umgerechnet. Lieder spielen damit im
// Tempo des Originals, unabhängig davon, wie viele Logikschritte je Sekunde laufen (steps_master).
#include <array>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <optional>
#include <utility>
#include <vector>

#include "audio/apu.h"
#include "audio/driver.h"
#include "audio/song_data.h"

namespace evermore::audio {

// Ausgaberate des Tonchips: 24,607 MHz / 768 (Mesen2 und die meisten Konsolen, Sollwert 32000 Hz).
constexpr int kSampleRate = 32040;
// PAL-Bild: 312 Zeilen zu 1364 Master-Takten.
constexpr std::uint64_t kMasterPerFrame = 425568;
// Bild F beginnt mit dem Ende von Bild F - 1, wie das Orakel zählt (docs/slice.md): Beginn der Austastlücke in
// Zeile 225. Geprüft an den Port-Protokollen des Slice-Laufs bis Einsprung 8: jeder Schreibzugriff von Bild F liegt
// in [frame_master(F), frame_master(F + 1)) (tests/test_audio_slice.cpp). Bild 0 beginnt beim Einschalten.
constexpr std::uint64_t kVblankMaster = 225 * 1364;

constexpr std::uint64_t frame_master(int frame) {
    return frame < 1 ? 0 : static_cast<std::uint64_t>(frame - 1) * kMasterPerFrame + kVblankMaster;
}

// Master-Takt der PAL-SNES je Sekunde.
constexpr std::uint64_t kMasterHz = 21281370;

// Master-Takte von steps Logikschritten bei hz Schritten je Sekunde. 50 Hz ist die Europa-Fassung: ein Schritt ist
// genau ein PAL-Bild (kMasterPerFrame, nicht kMasterHz / 50), nur so trifft der Ton das Original. Andere Takte laufen
// in Echtzeit: die Musik behält ihr Tempo und die Klänge sitzen auf dem Bild.
constexpr std::uint64_t steps_master(int hz, std::uint64_t steps) {
    return hz == 50 ? steps * kMasterPerFrame : steps * kMasterHz / static_cast<std::uint64_t>(hz);
}

// Taktzählerstand des Tonchips (halbe SPC700-Takte) zum Master-Takt mc.
inline std::uint64_t apu_cycle(std::uint64_t mc) {
    return static_cast<std::uint64_t>(static_cast<double>(mc) * kClockRatio);
}

// Dauer des Hochladens eines Liedes (Kommando $0E bis Einsprung $0700) in Master-Takten, lineare Näherung über die
// 16 Liedwechsel des Slice-Laufs (Einsprung 4 bis 19): 1003 je Byte plus 8530447 (20 Bilder). Abweichung bis 0,34
// Bilder, weil die SNES-CPU dabei von NMI und Bildaufbau unterbrochen wird; die Pause ist still, sie verschiebt nur
// den Liedanfang (audio_play_song_estimate).
constexpr std::uint64_t kUploadMasterPerByte = 1003;
constexpr std::uint64_t kUploadMasterBase = 8530447;
// Kommando $02 nach dem Einsprung, in halben SPC-Takten (Titelbild, Mesen2-Abzug s1). Im Slice-Lauf kommt es 0 bis 12
// halbe Takte später, nach Lied 23 (Einsprung 9) 511.
// Kommando $06 (Lied starten, Parameter Lied - 1) nach dem Kommando $02, in Master-Takten: im Slice-Lauf 3071270 bis
// 3072654 (7,2 Bilder), hier der Wert des Titelbilds.
constexpr std::uint64_t kCommand06Delay = 3072572;
constexpr std::uint64_t kCommand02Delay = 41616;

// Feldreihenfolge nach Zusammenhang statt nach Größe, die paar Füllbytes eines einzelnen Objekts sind egal.
// NOLINTNEXTLINE(clang-analyzer-optin.performance.Padding)
class Sound {
public:
    // Tonchip im Zustand nach dem Einschalten (Ton-RAM 0, DSP zurückgesetzt: FLG wirkt wie $E0).
    explicit Sound(SongBank songs) : songs_(std::move(songs)) { apu_.dsp.reset(); }

    // Ein Kommando der SNES-CPU wie $8C8527: Parameter auf Port 0 und 1, der laufende Zähler auf Port 2, das
    // Kommando auf Port 3, beginnend zum Master-Takt mc. Der Zähler beginnt nach jedem Hochladen bei 2. Kommandos
    // gehen in der Reihenfolge der Aufrufe hinaus: pünktliche zu ihrem Takt wie im Original. Verspätete (mc schon
    // vorbei) und solche, deren Takt nicht nach den Zugriffen des vorigen liegt (mehrere im selben Logikschritt, oder
    // während ein Lied lädt), erst wenn der Treiber das vorige angenommen hat (Zähler in $ED), wie die SNES-CPU, die
    // darauf wartet. Siehe release_commands.
    // offsets: Master-Takte der vier Schreibzugriffe nach mc (Standard wie meist beim Spiel, $8C8527: 0, 42, 96, 102;
    // je nach Aufrufer auch 0, 42, 136, 142 oder 0, 82, 136, 142).
    using PortOffsets = std::array<std::uint16_t, 4>;
    static constexpr PortOffsets kPortOffsets = {0, 42, 96, 102};
    void command(std::uint64_t mc, std::uint8_t cmd, std::uint8_t p0 = 0, std::uint8_t p1 = 0,
                 PortOffsets offsets = kPortOffsets);

    // Einzelner Schreibzugriff auf Port 0..3; target = Master-Takt * kClockRatio (für die Prüfung gegen das
    // Orakel, dessen Protokoll target enthält).
    void write_port(double target, int port, std::uint8_t value);

    // Ende eines Hochladens (Kommando $0E hat den Treiber in den Lader geschickt): zum Taktzählerstand cycle steht
    // das Ton-RAM mit den Daten von Lied song (song < 0: nur das Treiber-Abbild), der Treiber beginnt bei $0700.
    void upload_done(std::uint64_t cycle, int song);

    // Lied song wie das Spiel ($8C8581) zum Master-Takt mc: Kommando $0E, Hochladen, danach Kommando $02 und ab Lied 1
    // $06 mit Lied - 1 (in allen 16 Liedwechseln des Slice-Laufs so). Die Musiklautstärke ($61) steht nach dem
    // Hochladen auf $FF (Treiber $109F); ein Kommando $28 danach schickt die Szene selbst. Die Dauer
    // des Hochladens hängt am Programm der SNES-CPU und ist hier geschätzt (upload_master()); mit genauen Zeiten
    // aus der Spiellogik upload_done() und command() einzeln verwenden. Voraussetzung: der Treiber ist geladen
    // (upload_done(cycle, -1) vorher); sonst false und ein Eintrag im Protokoll, nichts geplant. Läuft noch das Laden
    // eines Liedes, beginnt dieses erst nach dessen Start: das Spiel kehrt vorher nicht aus dem Lader zurück.
    bool play_song(std::uint64_t mc, int song);
    // Geschätzte Dauer des Hochladens von Lied song in Master-Takten (kUploadMasterBase, kUploadMasterPerByte).
    std::uint64_t upload_master(int song) const;

    // Für Szenen: Kommando bzw. Lied im Bild F (offset: Master-Takte nach Bildanfang, wo die Spiellogik sendet).
    void send(int frame, std::uint8_t cmd, std::uint8_t p0 = 0, std::uint8_t p1 = 0, std::uint64_t offset = 0) {
        command(frame_master(frame) + offset, cmd, p0, p1);
    }
    bool play_song_at(int frame, int song) { return play_song(frame_master(frame), song); }

    // frames Stereo-Samples (L, R) erzeugen.
    void render(std::int16_t* lr, std::size_t frames);
    // Die noch nicht abgeholten Samples (L, R) bis zum Taktzählerstand until nach out, nach run_until(until). Der
    // Tonchip kann weiter sein: manche Schritte des Treibers sind am Stück bis zu 150 ms lang (Echopuffer löschen nach
    // Kommando $02). Was danach liegt, bleibt für das nächste Abholen.
    void take_samples(std::vector<std::int16_t>& out, std::uint64_t until);

    // Den ganzen Stand von Tonchip, Treiber und Warteschlangen übernehmen (Schnappschuss, ohne die Samples). from muss
    // aus denselben Tondaten gebaut sein; on_enter bleibt.
    void load_state(const Sound& from);

    // The player's volumes in percent, at any time (Driver::set_music_volume). load_state keeps them.
    void set_music_volume(int percent) { driver_.set_music_volume(percent); }
    void set_effects_volume(int percent) { driver_.set_effects_volume(percent); }
    // Songs silent, effects stay (Driver::mute_music).
    void mute_music(bool muted) { driver_.mute_music(muted); }

    // Erste Originaladresse eines nicht nachgebauten Treiberpfades (0 = keiner).
    std::uint16_t unsupported_pc() const { return driver_.unsupported_pc(); }

    // Für Tests: Zustand des Tonchips, noch nicht hinausgegebene Kommandos und Lauf bis zu einem Taktzählerstand.
    Apu& apu() { return apu_; }
    std::size_t queued_commands() const { return commands_.size(); }
    Driver& driver() { return driver_; }
    void run_until(std::uint64_t cycle);
    // Für Tests: nach dem Hochladen, unmittelbar vor dem Einsprung des Treibers (Ton-RAM komplett, Takt = Ende).
    std::function<void()> on_enter;

private:
    struct Entry {
        std::uint64_t cycle;
        int song;
    };
    struct Command {
        std::uint64_t mc;
        std::uint8_t values[4];  // Port 0..3
        PortOffsets offsets;
        bool starts_song;  // mit seiner Annahme läuft ein Lied: das nächste wartet darauf
    };

    void queue_command(std::uint64_t mc, std::uint8_t cmd, std::uint8_t p0, std::uint8_t p1, PortOffsets offsets,
                       bool starts_song = false);
    bool previous_accepted();  // der Treiber hat das vorige angenommen (Zähler in $ED) oder schweigt zu lange
    void queue_upload(std::uint64_t cycle, int song);
    void post_port(double target, int port, std::uint8_t value);
    void release_commands();
    bool effect_missing(const Command& c, int song) const;  // plays an effect that song has no data for
    int song_at(double cycle) const;                        // song loaded at that time
    void report_unsupported();
    void enter(const Entry& e);
    void boot_loader_copy();
    void boot_leftovers();
    void step_until(std::uint64_t cycle);

    const SongBank songs_;
    Apu apu_;
    Driver driver_{apu_};
    int loaded_song_ = -1;                 // song of the last upload, -1: none, or a loaded dump
    std::vector<Entry> entries_;           // ausstehende Enden des Hochladens, nach Takt sortiert
    std::deque<Command> commands_;         // noch nicht an die Ports gegebene Kommandos, in Aufrufreihenfolge
    std::optional<std::uint8_t> awaited_;  // Zähler des zuletzt hinausgegebenen Kommandos, bis der Treiber ihn annimmt
    std::uint64_t awaited_since_ = 0;      // Taktzählerstand, ab dem awaited_ gilt
    double written_until_ = 0;             // Takt des letzten Port-Zugriffs des zuletzt hinausgegebenen Kommandos
    bool after_song_start_ = false;        // das zuletzt hinausgegebene startet ein Lied
    std::uint64_t loader_free_ = 0;        // Master-Takt, ab dem das zuletzt verlangte Lied gestartet ist
    bool driver_queued_ = false;           // upload_done(…, -1) schon aufgerufen
    std::uint64_t spc_pos_ = 0;            // Aufholstand der SPC für die Port-Zeitpunkte (port_visible_at)
    std::uint8_t counter_ = 1;             // zuletzt gesendeter Zähler
    std::size_t read_ = 0;                 // schon abgeholte Samples in apu_.samples
    bool reported_ = false;                // nicht nachgebauter Pfad schon protokolliert
    mutable std::mutex mutex_;
};

}  // namespace evermore::audio
