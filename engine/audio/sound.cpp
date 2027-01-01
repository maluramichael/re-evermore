#include "audio/sound.h"

#include <algorithm>
#include <cstdio>
#include <iterator>
#include <string>

#include "audio/driver_ram.h"
#include "core/log_line.h"

namespace evermore::audio {
namespace {

// If the driver does not accept a command for that long (two frames in half SPC cycles), the next one still
// goes out and the log records it: no stalling of the queue.
constexpr std::uint64_t kAckTimeout = 2 * 41006;
// If the driver takes longer after a song starts: it still clears the echo buffer in one go (up to 30 KiB, about 20
// frames) and only polls the ports afterwards.
constexpr std::uint64_t kSongStartTimeout = 50 * 41006;

constexpr std::uint8_t kCmdUploadMode = 0x0E;
constexpr std::uint8_t kCmdAfterUpload = 0x02;
constexpr std::uint8_t kCmdStartSong = 0x06;
// Commands that start effect number port 0: $0DAE looks it up in the table that $1EEE points to.
constexpr std::uint8_t kEffectCommands[] = {0x04, 0x08, 0x26};
constexpr std::uint8_t kCounterAfterUpload = 2;  // first counter after each upload
constexpr std::uint16_t kBootLoaderVar = 0x43;
constexpr std::uint16_t kBootStackByte = 0xEF;
constexpr std::uint8_t kLoaderControl = 0xB0;  // loader of the driver ($FE80 in the image): value for $F1 at the end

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

void Sound::queue_command(std::uint64_t mc, std::uint8_t cmd, std::uint8_t p0, std::uint8_t p1, PortOffsets offsets,
                          bool starts_song) {
    if (driver_.unsupported_pc()) return;  // the sound halts and is silent, the queue would only grow
    counter_ = cmd == kCmdAfterUpload ? kCounterAfterUpload : static_cast<std::uint8_t>(counter_ + 1);
    commands_.push_back(Command{mc, {p0, p1, counter_, cmd}, offsets, starts_song});
}

// Commands to the ports. On-time ones, like the SNES CPU, immediately at their cycle, without waiting for the
// acceptance of the previous one; waiting would make the title screen audio differ from the original
// (audio_title_sound_matches_original). A late command (its cycle has already passed) goes out only once the driver has
// accepted the previous one and is not in the loader, then shifted as a whole to the current cycle. Likewise one whose
// cycle does not follow the accesses of the previous one: if sent on time it would overwrite that one's ports. It waits
// until its own cycle and the previous one's have passed, and then counts as delayed. After the start of a song, even
// an on-time one goes out only once the driver has accepted the start, otherwise the song would remain mute; if its
// cycle has not yet arrived, it is sent at that cycle.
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
        if (const int song = song_at(std::max(own, now)); effect_missing(c, song)) {
            log_line("Sound: effect " + std::to_string(c.values[0]) + " left out, song " + std::to_string(song) +
                     " does not bring it");
            continue;
        }
        after_song_start_ = c.starts_song;
        const double shift = std::max(0.0, now - own);
        for (int p = 0; p < 4; ++p)
            post_port(static_cast<double>(c.mc + c.offsets[p]) * kClockRatio + shift, p, c.values[p]);
        awaited_ = c.values[2];
        awaited_since_ = static_cast<std::uint64_t>(own + shift);
        written_until_ = static_cast<double>(c.mc + c.offsets[3]) * kClockRatio + shift;
    }
}

// Song 0 brings effects $00 to $3D, every song some of its own above that. The table entry of any other effect is 0 or
// points into data that a later upload has overwritten. The original plays it all the same: it reads the number of
// parts from $0000, takes any bytes as instrument and echo length, and the echo then overwrites the variables of the
// driver, which jumps into data ($01CE in page 1, for example) or stays silent. That is no behaviour to rebuild.
bool Sound::effect_missing(const Command& c, int song) const {
    if (song < 0 ||
        std::find(std::begin(kEffectCommands), std::end(kEffectCommands), c.values[3]) == std::end(kEffectCommands))
        return false;
    const auto entry = static_cast<std::uint16_t>(kEffectTable + 2 * c.values[0]);
    return !songs_.writes(0, entry) && !songs_.writes(song, entry);
}

// Commands go to the ports ahead of their time, so an upload between now and cycle still counts.
int Sound::song_at(double cycle) const {
    int song = loaded_song_;
    for (const Entry& e : entries_)
        if (static_cast<double>(e.cycle) <= cycle) song = e.song;
    return song;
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
    std::scoped_lock lock(mutex_);
    queue_upload(cycle, song);
}

void Sound::queue_upload(std::uint64_t cycle, int song) {
    // Driver at power-on: the boot loader already resides in the zero page beforehand (in the original from about frame
    // 311; for the echo, only the last eight samples before the entry point count).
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
    std::scoped_lock lock(mutex_);  // all three parts under a lock: the renderer never sees only one of them
    if (!driver_queued_) {
        log_line("Ton: play_song ohne geladenen Treiber (upload_done(…, -1) fehlt)");
        return false;
    }
    mc = std::max(mc, loader_free_);
    queue_command(mc, kCmdUploadMode, 0, 0, kPortOffsets);
    const std::uint64_t entry = apu_cycle(mc + upload_master(song));
    queue_upload(entry, song);
    const auto cmd02 = static_cast<std::uint64_t>(static_cast<double>(entry + kCommand02Delay) / kClockRatio);
    // With $06 (for song 0, already with $02), the song is started. $0C79 reads no parameters.
    queue_command(cmd02, kCmdAfterUpload, 0, 0, kPortOffsets, song < 1);
    if (song >= 1)
        queue_command(cmd02 + kCommand06Delay, kCmdStartSong, static_cast<std::uint8_t>(song - 1), 0, kPortOffsets,
                      true);
    loader_free_ = cmd02 + (song >= 1 ? kCommand06Delay : 0) + kPortOffsets[3];
    return true;
}

bool Sound::song_loading(std::uint64_t mc) const {
    const std::scoped_lock lock(mutex_);
    return loader_free_ > mc;
}

void Sound::restart_song(std::uint64_t mc, int song) {
    const std::scoped_lock lock(mutex_);
    mc = std::max(mc, loader_free_);
    // $8C85E7 with the same song loaded, captured at PAL frame 28726.
    queue_command(mc, 0x1C, 0x80, 0x80, kPortOffsets);
    queue_command(mc, 0x1A, 0, 0, kPortOffsets);
    queue_command(mc, kCmdStartSong, static_cast<std::uint8_t>(song - 1), 0, kPortOffsets, true);
}

// End of loading: until then the loader has been running (it writes neither to the DSP nor the timers). The data comes
// from ROM as in the original via the load scripts (obtained during extraction), then the driver restarts.
void Sound::enter(const Entry& e) {
    while (apu_.cycle < e.cycle) apu_.tick();
    if (e.song < 0) {
        songs_.load_driver(apu_.ram);
        boot_leftovers();
    } else
        songs_.load_song(e.song, apu_.ram);
    loaded_song_ = e.song;
    // Last step of the loader before JMP $0700: MOV $F1,#$B0 (timer off, input ports cleared, IPL-ROM enabled).
    apu_.io_write(0xF1, kLoaderControl);
    // The driver begins anew, $ED is cleared. A command already scheduled after loading ($02, $06) is still
    // pending: the next one continues to wait for it.
    if (written_until_ <= static_cast<double>(apu_.cycle)) awaited_.reset();
    if (on_enter) on_enter();
    driver_.enter();
}

// At power-on, the SNES CPU first loads the loader ($81:8014) to $0000 via the IPL ROM, along with the
// driver. Before song 0, the driver reads what remains in zero page as a table (the echo overwrites the pointer
//); the DSP echo (ESA = 0, length 0) continuously reads $0000-$0003. Measured in the Mesen2 dump at
// entry point 2: loader copy with $43 = 0, stack byte $EF = $E3, port shadows $F4/$F5 = $E3.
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
    std::scoped_lock lock(mutex_);
    std::vector<std::int16_t>& s = apu_.samples;
    // One stereo sample per 64 half SPC700 ticks.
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
    std::scoped_lock lock(mutex_, from.mutex_);
    apu_.load_state(from.apu_);
    driver_.load_state(from.driver_);
    loaded_song_ = from.loaded_song_;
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

}  // namespace evermore::audio
