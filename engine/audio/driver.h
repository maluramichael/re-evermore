#pragma once
// Nachbau des Soundtreibers von Secret of Evermore (Squares SPC700-Treiber, Familie "AKAO") als eigener C++-Code.
//
// Der Treiber läuft nicht als SPC700-Code: jede Routine ist hier als C++-Funktion mit derselben Ablaufstruktur
// nachgebildet, rechnet auf den Variablen an ihren Originaladressen im Ton-RAM (Apu::ram) und verbraucht dabei
// genau so viele SPC700-Takte wie das Original, Takt für Takt (Apu::ticks). DSP-Register, Timer und Ports werden im
// selben Takt des Befehls gelesen bzw. geschrieben wie vom echten Treiber. Nur so wird die Ausgabe bit-genau gleich:
// der S-DSP liest seine Register in festen Schritten innerhalb jedes Samples, eine Lautstärke- oder KON-Änderung einen
// Takt später kann ein anderes Sample ergeben. Die Taktzahlen je Befehl und die Lage der Zugriffe sind am Original
// gemessen (Referenz-APU in tests/audio_oracle, gleich Mesen2).
//
// Daten (Liedsequenzen, Instrumente, BRR-Samples, Tabellen des Treibers) kommen zur Laufzeit aus dem Ton-RAM, das
// audio/song_data aus der ROM des Spielers füllt, genau wie es das Spiel über den IPL-Lader tut.
//
// Abgedeckt ist, was die Lieder und Klänge des Slice vom Einschalten bis in den Dschungel samt Lied 37 des Vorspanns
// brauchen (Liste in docs/audio.md von secret-of-evermore-re). Ein Pfad, der noch nicht nachgebaut ist, wird nicht
// geraten: unsupported() merkt sich die Originaladresse, der Test schlägt fehl, die Engine protokolliert es.
//
// Länge (docs/conventions.md, Richtwerte 60 und 800 Zeilen): eine Funktion je Routine des Originals, geteilt nur an
// Unterprogrammen und Sprungzielen des Originals. Davon abgespalten sind bisher seq_loop_check, seq_instrument,
// seq_loop_start, seq_note_voice, voice_setup_echo, voice_setup_sound und die dsp_voice_*-Schritte. Noch zu lang und
// nicht weiter geteilt sind seq_track (154 Zeilen), seq_note_voice, voice_setup, dsp_tick, dsp_voice_envelope,
// lfo_setup und env_tail; das ist offen. Deshalb liegen auch driver.cpp, driver_voice.cpp und driver_seq.cpp über 800
// Zeilen.
#include <algorithm>
#include <cstdint>
#include <functional>

#include "audio/apu.h"

namespace evermore::audio {

// MUL YA und DIV YA,X wie die Hardware (DIV mit dem 9-Schritt-Verfahren, auch bei Überlauf).
inline void mul_ya(std::uint8_t& a, std::uint8_t& y) {
    const std::uint16_t r = static_cast<std::uint16_t>(a * y);
    a = static_cast<std::uint8_t>(r);
    y = static_cast<std::uint8_t>(r >> 8);
}

inline void div_ya(std::uint8_t& a, std::uint8_t& y, std::uint8_t xv) {
    std::uint32_t yva = static_cast<std::uint32_t>(y << 8 | a);
    const std::uint32_t xs = static_cast<std::uint32_t>(xv) << 9;
    for (int i = 0; i < 9; ++i) {
        yva <<= 1;
        yva |= (yva & 0x20000) ? 1 : 0;
        yva &= 0x1FFFF;
        if (yva >= xs) yva ^= 1;
        if (yva & 1) yva -= xs;
        yva &= 0x1FFFF;
    }
    y = static_cast<std::uint8_t>(yva >> 9);
    a = static_cast<std::uint8_t>(yva);
}

class Driver {
public:
    explicit Driver(Apu& apu) : apu_(apu) {}

    // Einsprung des Treibers ($0700) mit dem Ton-RAM, wie es nach dem Hochladen vorliegt: Timer, Variablen,
    // Echopuffer und DSP werden initialisiert wie im Original, danach steht der Treiber in der Hauptschleife.
    void enter();

    // Ein Durchlauf der Hauptschleife ($071E): Kommandos holen, 2-kHz-Lautstärkerampe, Sequenzer-Tick (Timer 1,
    // Tempo), DSP-Tick (Timer 0, 50 Hz). Dauert je nach Arbeit wenige bis einige tausend Takte.
    void step();

    // Den Stand eines anderen Treibers übernehmen (Schnappschuss): Register des SPC700 und Lader; die Variablen liegen
    // im Ton-RAM (Apu::load_state).
    void load_state(const Driver& from) {
        A = from.A;
        X = from.X;
        Y = from.Y;
        unsupported_ = from.unsupported_;
        loader_ = from.loader_;
        effect_voices_ = from.effect_voices_;
    }

    // Läuft, bis mindestens n Stereo-Samples erzeugt sind.
    void run_samples(std::size_t n);

    // Der Treiber ist mit Kommando $0E in den Lader gesprungen ($0000) und wartet auf das Hochladen. step() lässt
    // dann nur die APU weiterlaufen (der Lader schreibt weder DSP noch Timer), bis enter() den Treiber neu startet.
    bool in_loader() const { return loader_; }

    // The player's volumes in percent, 0 to 100 (values outside are clamped): song voices read $61 times the one,
    // effects $62 times the other. A change is heard from the next DSP tick (50 Hz) on, also while a song plays. At 100
    // the port reads the original's values. Below that the volume ramp of a voice takes other cycles than the
    // original's, so never compare such a run with the oracle. Not part of a snapshot.
    void set_music_volume(int percent) { music_percent_ = std::clamp(percent, 0, 100); }
    void set_effects_volume(int percent) { effects_percent_ = std::clamp(percent, 0, 100); }
    // Music volume 0 or 100 (-showcase-nomusic).
    void mute_music(bool muted) { set_music_volume(muted ? 0 : 100); }

    // Erste Originaladresse eines nicht nachgebauten Pfades (0 = keiner).
    std::uint16_t unsupported_pc() const { return unsupported_; }

    // Zum Vergleich mit dem Original: wird an jeder markierten Originaladresse mit dem Taktzähler aufgerufen.
    std::function<void(std::uint16_t, std::uint64_t)> on_mark;

private:
    Apu& apu_;
    // Register des SPC700 (Akkumulator, Index X, Index Y). Bewusst mit den Namen des Originals, damit jede Routine
    // Zeile für Zeile neben der Disassemblierung lesbar bleibt (Kommentare nennen die Befehle).
    std::uint8_t A = 0, X = 0, Y = 0;
    std::uint16_t unsupported_ = 0;
    int music_percent_ = 100;
    int effects_percent_ = 100;
    std::uint8_t effect_voices_ = 0;  // one bit per voice: it played an effect last
    bool loader_ = true;              // vor dem ersten Einsprung läuft kein Treibercode (IPL-Lader des Tonchips)

    // t(n): n SPC700-Takte vergehen lassen (DSP und Timer laufen mit). Die Zahlen hinter den Schritten sind die
    // Taktzahlen der Originalbefehle in Programmreihenfolge, z. B. t(5 + 4) für MOV A,!abs; MOV dp,A.
    // m(a): Byte a im Ton-RAM (Variablen des Treibers, Namen in audio/driver_ram.h).
    void t(int n) { apu_.ticks(n); }
    std::uint8_t& m(std::uint16_t a) { return apu_.ram[a]; }
    // Lesen über den Bus des SPC700, wo der Zeiger überallhin zeigen kann: bei eingeblendetem IPL-ROM liefern
    // $FFC0-$FFFF dessen Bytes (Kopf vor Sample 0, wenn dessen Eintrag 0 ist), $F0-$FF die Register (vor Lied 0 zeigt
    // der vom Echo überschriebene Tabellenzeiger in $00/$01 auf die Nullseite).
    std::uint8_t rd(std::uint16_t a) { return apu_.read(a); }
    std::uint8_t ior(int at, int len, std::uint16_t a) {
        t(at);
        const std::uint8_t v = apu_.io_read(a);
        t(len - at);
        return v;
    }
    void iow(int at, int len, std::uint16_t a, std::uint8_t v) {
        t(at);
        apu_.io_write(a, v);
        t(len - at);
    }
    // MOV A,[dp]+Y (6 Takte) mit den Buszugriffen auf ihrem Takt: Zeiger in Takt 3 und 4, Daten in Takt 6. Nur nötig,
    // wo der DSP den Zeiger während des Befehls überschreiben kann (Echo bei ESA = 0).
    std::uint8_t load_ind_y(std::uint8_t dp) {
        t(3);
        const std::uint8_t lo = m(dp);
        t(1);
        const std::uint8_t hi = m(static_cast<std::uint8_t>(dp + 1));
        t(2);
        return rd(static_cast<std::uint16_t>((hi << 8 | lo) + Y));
    }
    // Verzweigung: kostet nt Takte, wenn nicht genommen, sonst tk.
    bool br(bool cond, int nt = 2, int tk = 4) {
        t(cond ? tk : nt);
        return cond;
    }
    void mark(std::uint16_t pc) {
        if (on_mark) on_mark(pc, apu_.cycle);
    }
    void unsupported(std::uint16_t pc) {
        if (!unsupported_) unsupported_ = pc;
    }
    std::uint16_t w16(std::uint16_t a) {
        return static_cast<std::uint16_t>(m(a) | (m(static_cast<std::uint16_t>(a + 1)) << 8));
    }
    void s16(std::uint16_t a, std::uint16_t v) {
        m(a) = static_cast<std::uint8_t>(v);
        m(static_cast<std::uint16_t>(a + 1)) = static_cast<std::uint8_t>(v >> 8);
    }
    std::uint16_t ya() const { return static_cast<std::uint16_t>(Y << 8 | A); }
    void set_ya(std::uint16_t v) {
        A = static_cast<std::uint8_t>(v);
        Y = static_cast<std::uint8_t>(v >> 8);
    }

    void entry();      // Rumpf von enter()
    void main_loop();  // Rumpf von step()

    // Routinen, benannt nach ihrer Originaladresse
    void poll();                                               // $0BF3 Kommando-Port abfragen
    void cmd_dispatch();                                       // $0C38 Kommando nach Nummer
    void cmd_enqueue();                                        // $0C40 Kommando in die Warteschlange
    void cmd_enqueue_tail();                                   // $0C4B
    void cmd_02();                                             // $0C79
    void cmd_upload();                                         // $078C Kommando 0E
    void cmd_fade(std::uint16_t target);                       // $0CF5, $0DA4, $0DA9
    bool cmd_store(std::uint16_t target);                      // Kommandos, die nur Parameter ablegen
    void queue_run();                                          // $0B63 Warteschlange abarbeiten
    void queued(std::uint8_t cmd);                             // $0BA4 Sprungtabelle $1DFC
    std::uint8_t ramp();                                       // $074A Lautstärkerampe (Timer 2)
    void dsp_tick();                                           // $0830 DSP-Tick (Timer 0)
    void volume_target();                                      // $08EC
    void dsp_voice_sample_switch();                            // $084A
    void dsp_voice_pitch();                                    // $0962
    std::uint8_t player_volume(std::uint8_t volume);           // $61 or $62 with the factor
    void dsp_voice_envelope();                                 // $09D0
    void dsp_voice_hold();                                     // $0ACB
    bool hold_expired();                                       // $0ADF
    void fade_step();                                          // $0B09
    bool fade_limit();                                         // $0B18
    void init();                                               // $109F
    void ramp_reset();                                         // $10ED
    void ramp_settle();                                        // $10F7
    void echo_clear();                                         // $1112
    void dsp_table(std::uint16_t table);                       // $113A
    void voice_keyoff_music();                                 // $0D50
    void voice_keyoff_all(std::uint8_t y);                     // $0D52
    void song_start();                                         // $0D1B
    void song_tracks();                                        // $1C91
    void track_init();                                         // $1CC5
    void track_slot_find(std::uint8_t a, std::uint8_t y);      // $1D7D
    void sfx_start(std::uint8_t a);                            // $0DAE
    void sfx_voice(std::uint16_t p);                           // $0DDA
    std::uint8_t voice_alloc_entry();                          // $0E89
    std::uint8_t voice_alloc();                                // $0E92
    bool voice_alloc_check();                                  // $0EB1
    void voice_alloc_next();                                   // $0ED0
    std::uint8_t voice_take();                                 // $0EF6
    std::uint8_t voice_none();                                 // $0EEF
    void voice_setup(std::uint8_t a);                          // $0F04
    void voice_setup_echo(bool carry);                         // $0F6E
    void voice_setup_envelopes();                              // $0FC1
    void voice_setup_sound();                                  // $0FFF
    void table_ptr(std::uint8_t a, std::uint8_t y);            // $1063
    void lfo_setup();                                          // $11AC
    void env_step();                                           // $127C
    void env_hold();                                           // $12CC
    void env_advance();                                        // $12B3
    void env_release();                                        // $12E4
    void env_loop();                                           // $1348
    void env_tail();                                           // $134E
    void env_finish();                                         // $13FF
    void div16(std::uint8_t x);                                // $140A
    void voice_sample(std::uint8_t x);                         // $143A
    void pitch_calc();                                         // $14BC
    void seq_tick();                                           // $16F0 Sequenzer (Timer 1)
    bool seq_next();                                           // $1713
    void seq_priority();                                       // $176A
    void seq_release(std::uint8_t x);                          // $17B0
    void seq_reduce(std::uint8_t a, std::uint8_t y);           // $171B
    std::uint8_t seq_idx5(std::uint8_t a);                     // $17D3
    bool seq_command(std::uint16_t target);                    // Sequenzbefehle ohne Wartezeit
    void seq_track(std::uint8_t x);                            // $1856 und folgende: Ereignisse einer Spur
    bool seq_loop_check();                                     // $1858
    bool seq_instrument();                                     // $1AC6
    bool seq_loop_start();                                     // $1B01
    std::uint8_t seq_byte();                                   // $1A27
    std::uint8_t seq_byte_x();                                 // $1A2C
    void seq_note(std::uint8_t dur);                           // $18CB
    void seq_note_on(std::uint8_t a);                          // $18E9
    void seq_sound();                                          // $18EE
    bool seq_keep_voice();                                     // $18FF
    void seq_note_voice();                                     // $195B
    void seq_voice_pitch(std::uint8_t pitch_hi);               // $19BA, $1DB4
    void seq_sound_end();                                      // $1A22
    bool seq_slide_start();                                    // $1762
    bool seq_slide_wait();                                     // $173B
    bool seq_slide();                                          // $17E8
    void seq_slide_by(std::uint8_t step);                      // $1808
    void seq_slide_hold(std::uint8_t ticks);                   // $1825
    std::uint16_t seq_mul_ya(std::uint8_t a, std::uint8_t y);  // $1A7F
};

}  // namespace evermore::audio
