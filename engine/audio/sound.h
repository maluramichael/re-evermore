#pragma once
// Ton der Engine: der Tonchip (audio/apu) mit dem Nachbau des Soundtreibers (audio/driver), gesteuert wie im Spiel
// über die vier Ports und das Hochladen über den Lader des Treibers. Die Spiellogik meldet, was die SNES-CPU wann
// schickt; die Tonausgabe holt Samples mit render(). Beide Seiten dürfen in verschiedenen Threads laufen.
//
// Zeitbasis ist der Master-Takt der SNES seit dem Einschalten (PAL 21,28 MHz, 425568 je Bild). Der Tonchip läuft mit
// eigenem Quarz; Zeitpunkte werden wie in Mesen2 mit kClockRatio in seine Takte umgerechnet. Lieder spielen damit im
// Tempo des Originals, unabhängig davon, wie schnell die Spiellogik läuft (docs/audio.md, 50/60 Hz).
#include <array>
#include <cstdint>
#include <functional>
#include <mutex>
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
// Zeile 225. Geprüft an den Port-Protokollen des Slice-Laufs ab dem Einschalten: jeder Schreibzugriff von Bild F
// liegt in [frame_master(F), frame_master(F + 1)) (tests/test_audio_slice.cpp).
constexpr std::uint64_t kVblankMaster = 225 * 1364;

constexpr std::uint64_t frame_master(int frame) {
    return static_cast<std::uint64_t>(frame - 1) * kMasterPerFrame + kVblankMaster;
}

class Sound {
public:
    // Tonchip im Zustand nach dem Einschalten (Ton-RAM 0, DSP zurückgesetzt: FLG wirkt wie $E0).
    explicit Sound(SongBank songs) : songs_(std::move(songs)) { apu_.dsp.reset(); }

    // Ein Kommando der SNES-CPU wie $8C8527: Parameter auf Port 0 und 1, der laufende Zähler auf Port 2, das
    // Kommando auf Port 3, beginnend zum Master-Takt mc. Der Zähler beginnt nach jedem Hochladen bei 2.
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

    // Lied song wie das Spiel ($8C8581) zum Master-Takt mc: Kommando $0E, Hochladen, danach Kommando $02. Die Dauer
    // des Hochladens hängt am Programm der SNES-CPU und ist hier geschätzt (song_upload_master()); mit genauen Zeiten
    // aus der Spiellogik upload_done() und command() einzeln verwenden.
    void play_song(std::uint64_t mc, int song);

    // Für Szenen: Kommando bzw. Lied im Bild F (offset: Master-Takte nach Bildanfang, wo die Spiellogik sendet).
    void send(int frame, std::uint8_t cmd, std::uint8_t p0 = 0, std::uint8_t p1 = 0, std::uint64_t offset = 0) {
        command(frame_master(frame) + offset, cmd, p0, p1);
    }
    void play_song_at(int frame, int song) { play_song(frame_master(frame), song); }

    // frames Stereo-Samples (L, R) erzeugen.
    void render(std::int16_t* lr, std::size_t frames);

    // Erste Originaladresse eines nicht nachgebauten Treiberpfades (0 = keiner).
    std::uint16_t unsupported_pc() const { return driver_.unsupported_pc(); }

    // Für Tests: Zustand des Tonchips und Lauf bis zu einem Taktzählerstand.
    Apu& apu() { return apu_; }
    Driver& driver() { return driver_; }
    void run_until(std::uint64_t cycle);
    // Für Tests: nach dem Hochladen, unmittelbar vor dem Einsprung des Treibers (Ton-RAM komplett, Takt = Ende).
    std::function<void()> on_enter;

private:
    struct Entry {
        std::uint64_t cycle;
        int song;
    };

    void enter(const Entry& e);
    void boot_loader_copy();
    void boot_leftovers();
    void step_until(std::uint64_t cycle);
    std::uint64_t song_upload_master(int song) const;

    const SongBank songs_;
    Apu apu_;
    Driver driver_{apu_};
    std::vector<Entry> entries_;  // ausstehende Enden des Hochladens, nach Takt sortiert
    std::uint64_t spc_pos_ = 0;   // Aufholstand der SPC für die Port-Zeitpunkte (port_visible_at)
    std::uint8_t counter_ = 1;    // zuletzt gesendeter Zähler
    std::size_t read_ = 0;        // schon abgeholte Samples in apu_.samples
    bool reported_ = false;       // nicht nachgebauter Pfad schon protokolliert
    std::mutex mutex_;
};

}  // namespace evermore::audio
