#include "audio/sound.h"

#include <algorithm>
#include <cstdio>
#include <string>

#include "audio/driver_ram.h"
#include "core/log.h"

namespace evermore {
namespace audio {

// C++14 wants a definition for a constant that is used by reference.
constexpr Sound::PortOffsets Sound::kPortOffsets;
namespace {

// Nimmt der Treiber ein Kommando so lange nicht an (zwei Bilder in halben SPC-Takten), geht das nächste trotzdem
// hinaus und das Protokoll vermerkt es: kein Stillstand der Warteschlange.
constexpr std::uint64_t kAckTimeout = 2 * 41006;
// Länger nach dem Start eines Liedes: der Treiber löscht dann noch den Echopuffer am Stück (bis 30 KiB, etwa 20 Bilder)
// und fragt die Ports erst danach ab.
constexpr std::uint64_t kSongStartTimeout = 50 * 41006;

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
    std::lock_guard<std::mutex> lock(mutex_);
    post_port(target, port, value);
}

void Sound::command(std::uint64_t mc, std::uint8_t cmd, std::uint8_t p0, std::uint8_t p1, PortOffsets offsets) {
    std::lock_guard<std::mutex> lock(mutex_);
    queue_command(mc, cmd, p0, p1, offsets);
}

void Sound::queue_command(std::uint64_t mc, std::uint8_t cmd, std::uint8_t p0, std::uint8_t p1, PortOffsets offsets,
                          bool starts_song) {
    if (driver_.unsupported_pc()) return;  // der Ton steht und schweigt, die Warteschlange wüchse nur
    counter_ = cmd == kCmdAfterUpload ? kCounterAfterUpload : static_cast<std::uint8_t>(counter_ + 1);
    commands_.push_back(Command{mc, {p0, p1, counter_, cmd}, offsets, starts_song});
}

// Kommandos an die Ports geben. Pünktliche wie die SNES-CPU sofort zu ihrem Takt, ohne auf die Annahme des vorigen zu
// warten: mit Warten weicht die Ausgabe des Titelbilds vom Original ab (audio_title_sound_matches_original). Ein
// verspätetes Kommando (Takt schon vorbei) geht erst hinaus, wenn der Treiber das vorige angenommen hat und nicht im
// Lader steht, dann als Ganzes auf den aktuellen Takt gerückt. Ebenso eins, dessen Takt nicht nach den Zugriffen des
// vorigen liegt: pünktlich geschickt überschriebe es dessen Ports. Es wartet, bis sein Takt und der des vorigen vorbei
// sind, und zählt dann als verspätet. Nach dem Start eines Liedes geht auch ein pünktliches erst hinaus, wenn der
// Treiber den Start angenommen hat, sonst bliebe das Lied stumm; ist sein Takt dann noch nicht da, geht es zu ihm.
void Sound::release_commands() {
    while (!commands_.empty()) {
        const Command c = commands_.front();
        const double own = static_cast<double>(c.mc) * kClockRatio;
        const double now = static_cast<double>(apu_.cycle);
        if (written_until_ > 0 && own <= written_until_ && (own >= now || now < written_until_)) return;
        if (own < now || after_song_start_) {
            if (now < written_until_ || driver_.in_loader() || !previous_accepted()) return;
        }
        commands_.pop_front();
        after_song_start_ = c.starts_song;
        const double shift = std::max(0.0, now - own);
        for (int p = 0; p < 4; ++p)
            post_port(static_cast<double>(c.mc + c.offsets[p]) * kClockRatio + shift, p, c.values[p]);
        awaited_ = c.values[2];
        awaited_since_ = static_cast<std::uint64_t>(own + shift);
        written_until_ = static_cast<double>(c.mc + c.offsets[3]) * kClockRatio + shift;
    }
}

bool Sound::previous_accepted() {
    if (!awaited_ || apu_.ram[ram::kCounter] == *awaited_) return true;
    if (apu_.cycle < awaited_since_ + (after_song_start_ ? kSongStartTimeout : kAckTimeout)) return false;
    char b[80];
    std::snprintf(b, sizeof(b), "Ton: Treiber hat Kommando mit Zähler %u nicht angenommen", *awaited_);
    log_line(b);
    return true;
}

void Sound::upload_done(std::uint64_t cycle, int song) {
    std::lock_guard<std::mutex> lock(mutex_);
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
    std::lock_guard<std::mutex> lock(mutex_);  // alle drei Teile unter einer Sperre: render sieht nie nur einen davon
    if (!driver_queued_) {
        log_line("Ton: play_song ohne geladenen Treiber (upload_done(…, -1) fehlt)");
        return false;
    }
    mc = std::max(mc, loader_free_);
    queue_command(mc, kCmdUploadMode, 0, 0, kPortOffsets);
    const std::uint64_t entry = apu_cycle(mc + upload_master(song));
    queue_upload(entry, song);
    const auto cmd02 = static_cast<std::uint64_t>(static_cast<double>(entry + kCommand02Delay) / kClockRatio);
    // Mit $06 (bei Lied 0 schon mit $02) ist das Lied gestartet. $0C79 liest keine Parameter.
    queue_command(cmd02, kCmdAfterUpload, 0, 0, kPortOffsets, song < 1);
    if (song >= 1)
        queue_command(cmd02 + kCommand06Delay, kCmdStartSong, static_cast<std::uint8_t>(song - 1), 0, kPortOffsets,
                      true);
    loader_free_ = cmd02 + (song >= 1 ? kCommand06Delay : 0) + kPortOffsets[3];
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
    // Der Treiber beginnt neu, $ED ist gelöscht. Ein schon geplantes Kommando nach dem Hochladen ($02, $06) steht noch
    // aus: darauf wartet das nächste weiterhin.
    if (written_until_ <= static_cast<double>(apu_.cycle)) awaited_.reset();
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
    std::lock_guard<std::mutex> lock(mutex_);
    step_until(cycle);
}

void Sound::render(std::int16_t* lr, std::size_t frames) {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<std::int16_t>& s = apu_.samples;
    while (s.size() - read_ < frames * 2 && !driver_.unsupported_pc()) step_until(apu_.cycle + 64);
    report_unsupported();
    const std::size_t have = std::min(frames * 2, s.size() - read_);
    std::copy_n(s.begin() + static_cast<std::ptrdiff_t>(read_), have, lr);
    std::fill(lr + have, lr + frames * 2, std::int16_t{0});
    read_ += have;
    if (read_ > 1 << 16) {  // verbrauchte Samples abwerfen
        s.erase(s.begin(), s.begin() + static_cast<std::ptrdiff_t>(read_));
        read_ = 0;
    }
}

void Sound::take_samples(std::vector<std::int16_t>& out, std::uint64_t until) {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<std::int16_t>& s = apu_.samples;
    // Ein Stereo-Sample je 64 halbe Takte.
    const std::uint64_t ahead = apu_.cycle > until ? apu_.cycle / 64 - until / 64 : 0;
    const std::size_t open = s.size() - read_;
    const std::size_t give = open - std::min(open, static_cast<std::size_t>(ahead * 2));
    const auto from = s.begin() + static_cast<std::ptrdiff_t>(read_);
    out.assign(from, from + static_cast<std::ptrdiff_t>(give));
    s.erase(s.begin(), from + static_cast<std::ptrdiff_t>(give));
    read_ = 0;
    report_unsupported();
}

void Sound::report_unsupported() {
    if (!driver_.unsupported_pc() || reported_) return;
    reported_ = true;
    char b[96];
    std::snprintf(b, sizeof(b), "Ton: Treiberpfad $%04X ist noch nicht nachgebaut, Ton schweigt",
                  driver_.unsupported_pc());
    log_line(b);
}

void Sound::load_state(const Sound& from) {
    std::lock(mutex_, from.mutex_);
    std::lock_guard<std::mutex> lock(mutex_, std::adopt_lock), lock_from(from.mutex_, std::adopt_lock);
    apu_.load_state(from.apu_);
    driver_.load_state(from.driver_);
    entries_ = from.entries_;
    commands_ = from.commands_;
    awaited_ = from.awaited_;
    awaited_since_ = from.awaited_since_;
    after_song_start_ = from.after_song_start_;
    written_until_ = from.written_until_;
    loader_free_ = from.loader_free_;
    driver_queued_ = from.driver_queued_;
    spc_pos_ = from.spc_pos_;
    counter_ = from.counter_;
    read_ = 0;
}

}  // namespace audio
}  // namespace evermore
