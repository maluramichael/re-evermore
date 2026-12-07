#include "audio/sound.h"

#include <algorithm>
#include <cstdio>
#include <string>

#include "audio/driver_ram.h"
#include "core/log.h"

namespace evermore::audio {
namespace {

// Nimmt der Treiber ein Kommando so lange nicht an (zwei Bilder in halben SPC-Takten), geht das nächste trotzdem
// hinaus und das Protokoll vermerkt es: kein Stillstand der Warteschlange.
constexpr std::uint64_t kAckTimeout = 2 * 41006;

constexpr std::uint8_t kCmdUploadMode = 0x0E;
constexpr std::uint8_t kCmdAfterUpload = 0x02;
constexpr std::uint8_t kCmdStartSong = 0x06;
constexpr std::uint8_t kCounterAfterUpload = 2;  // erster Zähler nach jedem Hochladen
constexpr std::uint16_t kBootLoaderVar = 0x43;
constexpr std::uint16_t kBootStackByte = 0xEF;
constexpr std::uint8_t kLoaderControl = 0xB0;  // Lader des Treibers ($FE80 im Abbild): Wert für $F1 am Ende

}  // namespace

void Sound::post_port(double target, int port, std::uint8_t value) {
    spc_pos_ = std::max(spc_pos_, apu_.cycle);
    apu_.post_cpu_write(port_visible_at(spc_pos_, target), port, value);
}

void Sound::write_port(double target, int port, std::uint8_t value) {
    std::scoped_lock lock(mutex_);
    post_port(target, port, value);
}

void Sound::command(std::uint64_t mc, std::uint8_t cmd, std::uint8_t p0, std::uint8_t p1, PortOffsets offsets) {
    std::scoped_lock lock(mutex_);
    queue_command(mc, cmd, p0, p1, offsets);
}

void Sound::queue_command(std::uint64_t mc, std::uint8_t cmd, std::uint8_t p0, std::uint8_t p1, PortOffsets offsets) {
    counter_ = cmd == kCmdAfterUpload ? kCounterAfterUpload : static_cast<std::uint8_t>(counter_ + 1);
    commands_.push_back(Command{mc, {p0, p1, counter_, cmd}, offsets});
}

// Kommandos an die Ports geben. Pünktliche wie die SNES-CPU sofort zu ihrem Takt, ohne auf die Annahme des vorigen zu
// warten: mit Warten weicht die Ausgabe des Titelbilds vom Original ab (audio_title_sound_matches_original). Ein
// verspätetes Kommando (Takt schon vorbei, die Ausgabe lief der Spiellogik voraus) geht erst hinaus, wenn der Treiber
// das vorige angenommen hat und nicht im Lader steht, dann als Ganzes auf den aktuellen Takt gerückt: verspätete
// Kommandos überschreiben einander nicht.
void Sound::release_commands() {
    while (!commands_.empty()) {
        const Command c = commands_.front();
        const double own = static_cast<double>(c.mc) * kClockRatio;
        const double now = static_cast<double>(apu_.cycle);
        if (own < now) {
            if (driver_.in_loader()) return;
            if (awaited_ && apu_.ram[ram::kCounter] != *awaited_) {
                if (apu_.cycle < awaited_since_ + kAckTimeout) return;
                char b[80];
                std::snprintf(b, sizeof(b), "Ton: Treiber hat Kommando mit Zähler %u nicht angenommen", *awaited_);
                log_line(b);
            }
        }
        commands_.pop_front();
        const double shift = std::max(0.0, now - own);
        for (int p = 0; p < 4; ++p)
            post_port(static_cast<double>(c.mc + c.offsets[p]) * kClockRatio + shift, p, c.values[p]);
        awaited_ = c.values[2];
        awaited_since_ = static_cast<std::uint64_t>(own + shift);
    }
}

void Sound::upload_done(std::uint64_t cycle, int song) {
    std::scoped_lock lock(mutex_);
    queue_upload(cycle, song);
}

void Sound::queue_upload(std::uint64_t cycle, int song) {
    // Treiber beim Einschalten: der Boot-Lader liegt schon vorher in der Nullseite (im Original ab etwa Bild 311;
    // für das Echo zählen nur die letzten acht Samples vor dem Einsprung).
    if (song < 0) {
        driver_queued_ = true;
        if (apu_.cycle < cycle) boot_loader_copy();
    }
    const auto it = std::upper_bound(entries_.begin(), entries_.end(), cycle,
                                     [](std::uint64_t c, const Entry& e) { return c < e.cycle; });
    entries_.insert(it, Entry{cycle, song});
}

std::uint64_t Sound::upload_master(int song) const {
    std::uint64_t bytes = 0;
    if (song >= 0 && song < static_cast<int>(songs_.songs.size()))
        for (const SongBank::Block& b : songs_.songs[static_cast<std::size_t>(song)]) bytes += b.data.size();
    return kUploadMasterBase + kUploadMasterPerByte * bytes;
}

bool Sound::play_song(std::uint64_t mc, int song) {
    std::scoped_lock lock(mutex_);  // alle drei Teile unter einer Sperre: render sieht nie nur einen davon
    if (!driver_queued_) {
        log_line("Ton: play_song ohne geladenen Treiber (upload_done(…, -1) fehlt)");
        return false;
    }
    queue_command(mc, kCmdUploadMode, 0, 0, kPortOffsets);
    const auto entry = static_cast<std::uint64_t>(static_cast<double>(mc + upload_master(song)) * kClockRatio);
    queue_upload(entry, song);
    const auto cmd02 = static_cast<std::uint64_t>(static_cast<double>(entry + kCommand02Delay) / kClockRatio);
    queue_command(cmd02, kCmdAfterUpload, 0, 0, kPortOffsets);  // $0C79 liest keine Parameter
    if (song >= 1)
        queue_command(cmd02 + kCommand06Delay, kCmdStartSong, static_cast<std::uint8_t>(song - 1), 0, kPortOffsets);
    return true;
}

// Ende des Hochladens: bis dahin lief der Lader (er schreibt weder DSP noch Timer), die Daten kommen aus der ROM wie
// beim Original über die Ladeskripte (bei der Extraktion geholt), dann startet der Treiber neu.
void Sound::enter(const Entry& e) {
    while (apu_.cycle < e.cycle) apu_.tick();
    if (e.song < 0) {
        songs_.load_driver(apu_.ram);
        boot_leftovers();
    } else
        songs_.load_song(e.song, apu_.ram);
    // Letzter Schritt des Laders vor JMP $0700: MOV $F1,#$B0 (Timer aus, Eingangsports gelöscht, IPL-ROM an).
    apu_.io_write(0xF1, kLoaderControl);
    awaited_.reset();  // der Treiber beginnt neu, $ED ist gelöscht
    if (on_enter) on_enter();
    driver_.enter();
}

// Beim Einschalten lädt die SNES-CPU über das IPL-ROM zuerst den Lader ($81:8014) nach $0000 und mit ihm den
// Treiber. Was davon in der Nullseite bleibt, liest der Treiber vor Lied 0 als Tabelle (Zeiger vom Echo
// überschrieben), und das Echo des DSP (ESA = 0, Länge 0) liest laufend $0000-$0003. Gemessen am Mesen2-Abzug bei
// Einsprung 2: Laderkopie mit $43 = 0, Stapelbyte $EF = $E3, Port-Schatten $F4/$F5 = $E3.
void Sound::boot_loader_copy() {
    std::copy(songs_.loader.begin(), songs_.loader.end(), apu_.ram);
}

void Sound::boot_leftovers() {
    apu_.ram[kBootLoaderVar] = 0x00;
    apu_.ram[kBootStackByte] = 0xE3;
    apu_.ram[io::kPort0] = 0xE3;
    apu_.ram[io::kPort1] = 0xE3;
}

void Sound::step_until(std::uint64_t cycle) {
    while (apu_.cycle < cycle && !driver_.unsupported_pc()) {
        if (!entries_.empty() && driver_.in_loader() && apu_.cycle + 64 >= entries_.front().cycle) {
            enter(entries_.front());
            entries_.erase(entries_.begin());
            continue;
        }
        release_commands();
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

}  // namespace evermore::audio
