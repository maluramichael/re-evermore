#include "audio/sound.h"

#include <algorithm>
#include <cstdio>
#include <string>

#include "core/log.h"

namespace evermore::audio {
namespace {

// Abstände der vier Port-Schreibzugriffe eines Kommandos in Master-Takten ($8C8527, aus den Port-Protokollen des
// Orakels: Port 0, 1, 2, 3 nach 0, 42, 96 und 102 Takten).
constexpr std::uint64_t kPortOffset[4] = {0, 42, 96, 102};

// Dauer des Hochladens eines Liedes (Kommando $0E bis Einsprung $0700) in Master-Takten, lineare Näherung über die
// elf Lieder des Slice-Laufs: 1022 je Byte plus 7539048 (17,7 Bilder). Abweichung bis 0,4 Bilder, weil die SNES-CPU
// dabei von NMI und Bildaufbau unterbrochen wird; die Pause ist still, sie verschiebt nur den Liedanfang.
constexpr std::uint64_t kUploadMasterPerByte = 1022;
constexpr std::uint64_t kUploadMasterBase = 7539048;
// Kommando $02 nach dem Einsprung: 41616 halbe SPC-Takte (Titelbild, Mesen2-Abzug s1).
constexpr std::uint64_t kCommand02Delay = 41616;

constexpr std::uint8_t kCmdUploadMode = 0x0E;
constexpr std::uint8_t kCmdAfterUpload = 0x02;
constexpr std::uint8_t kCounterAfterUpload = 2;  // erster Zähler nach jedem Hochladen
constexpr std::uint8_t kLoaderControl = 0xB0;    // Lader des Treibers ($FE80 im Abbild): Wert für $F1 am Ende

}  // namespace

void Sound::write_port(double target, int port, std::uint8_t value) {
    std::scoped_lock lock(mutex_);
    spc_pos_ = std::max(spc_pos_, apu_.cycle);
    apu_.post_cpu_write(port_visible_at(spc_pos_, target), port, value);
}

void Sound::command(std::uint64_t mc, std::uint8_t cmd, std::uint8_t p0, std::uint8_t p1) {
    counter_ = cmd == kCmdAfterUpload ? kCounterAfterUpload : static_cast<std::uint8_t>(counter_ + 1);
    const std::uint8_t values[4] = {p0, p1, counter_, cmd};
    for (int p = 0; p < 4; ++p) write_port(static_cast<double>(mc + kPortOffset[p]) * kClockRatio, p, values[p]);
}

void Sound::upload_done(std::uint64_t cycle, int song) {
    std::scoped_lock lock(mutex_);
    const auto it = std::upper_bound(entries_.begin(), entries_.end(), cycle,
                                     [](std::uint64_t c, const Entry& e) { return c < e.cycle; });
    entries_.insert(it, Entry{cycle, song});
}

std::uint64_t Sound::song_upload_master(int song) const {
    std::uint64_t bytes = 0;
    if (song >= 0 && song < static_cast<int>(songs_.songs.size()))
        for (const SongBank::Block& b : songs_.songs[static_cast<std::size_t>(song)]) bytes += b.data.size();
    return kUploadMasterBase + kUploadMasterPerByte * bytes;
}

void Sound::play_song(std::uint64_t mc, int song) {
    command(mc, kCmdUploadMode);
    const auto entry = static_cast<std::uint64_t>(static_cast<double>(mc + song_upload_master(song)) * kClockRatio);
    upload_done(entry, song);
    command(static_cast<std::uint64_t>(static_cast<double>(entry + kCommand02Delay) / kClockRatio), kCmdAfterUpload);
}

// Ende des Hochladens: bis dahin lief der Lader (er schreibt weder DSP noch Timer), die Daten kommen aus der ROM wie
// beim Original über die Ladeskripte (bei der Extraktion geholt), dann startet der Treiber neu.
void Sound::enter(const Entry& e) {
    while (apu_.cycle < e.cycle) apu_.tick();
    if (e.song < 0)
        songs_.load_driver(apu_.ram);
    else
        songs_.load_song(e.song, apu_.ram);
    // Letzter Schritt des Laders vor JMP $0700: MOV $F1,#$B0 (Timer aus, Eingangsports gelöscht, IPL-ROM an).
    apu_.io_write(0xF1, kLoaderControl);
    if (on_enter) on_enter();
    driver_.enter();
}

void Sound::step_until(std::uint64_t cycle) {
    while (apu_.cycle < cycle && !driver_.unsupported_pc()) {
        if (!entries_.empty() && driver_.in_loader() && apu_.cycle + 64 >= entries_.front().cycle) {
            enter(entries_.front());
            entries_.erase(entries_.begin());
            continue;
        }
        driver_.step();
    }
}

void Sound::run_until(std::uint64_t cycle) {
    std::scoped_lock lock(mutex_);
    step_until(cycle);
}

void Sound::render(std::int16_t* lr, std::size_t frames) {
    std::scoped_lock lock(mutex_);
    std::vector<std::int16_t>& s = apu_.samples;
    while (s.size() - read_ < frames * 2 && !driver_.unsupported_pc()) step_until(apu_.cycle + 64);
    if (driver_.unsupported_pc() && !reported_) {
        reported_ = true;
        char b[96];
        std::snprintf(b, sizeof(b), "Ton: Treiberpfad $%04X ist noch nicht nachgebaut, Ton schweigt",
                      driver_.unsupported_pc());
        log_line(b);
    }
    const std::size_t have = std::min(frames * 2, s.size() - read_);
    std::copy_n(s.begin() + static_cast<std::ptrdiff_t>(read_), have, lr);
    std::fill(lr + have, lr + frames * 2, std::int16_t{0});
    read_ += have;
    if (read_ > 1 << 16) {  // verbrauchte Samples abwerfen
        s.erase(s.begin(), s.begin() + static_cast<std::ptrdiff_t>(read_));
        read_ = 0;
    }
}

void send_title_sound(Sound& sound) {
    sound.upload_done(static_cast<std::uint64_t>(static_cast<double>(frame_master(325)) * kClockRatio), -1);
    sound.play_song_at(326, 0);
    sound.play_song_at(423, 1);
    sound.send(505, 0x06);
    sound.send(505, 0x28, 0xFF, 0x00, 5000);
    for (const int frame : {1635, 1698}) {
        sound.send(frame, 0x30);
        sound.send(frame, 0x04, 0x0A, 0x00, 4000);
    }
}

}  // namespace evermore::audio
