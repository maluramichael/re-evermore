#include "audio/music.h"

#include <cstdio>

#include "audio/song_data.h"
#include "core/log.h"

namespace evermore::audio {
namespace {

// Zeitpunkte der Kommandos nach dem Einsprung in den Treiber, in halben SPC700-Takten, gemessen beim Titelbild
// (Mesen2-Abzug s1, Europa): Kommando 02 nach 41616, 06 nach 337551 (sieben Bilder später), 28 sobald 06
// bestätigt ist (im Spiel 279 halbe Takte später).
struct Command {
    std::uint64_t after;
    bool wait_ack;
    std::uint8_t p0, p1, counter, cmd;
};
constexpr Command kStartCommands[] = {
    {41616, false, 0xB0, 0xC0, 2, 0x02},
    {337551, true, 0x00, 0x00, 3, 0x06},
    {0, true, 0xFF, 0x00, 4, 0x28},
};

}  // namespace

bool Music::play(int song, std::string& err) {
    apu_ = std::make_unique<Apu>();
    if (!build_song_aram(rom_, song, apu_->ram, err)) return false;
    apu_->dsp.reset();
    // Vor jedem Hochladen setzt der Treiber FLG auf $3F (Kommando $0E, $0798: kein Reset, nicht stumm,
    // Echo-Schreiben aus); die Tabelle beim Einsprung ($1151) lässt FLG unberührt.
    apu_->dsp.write(0x6C, 0x3F);
    drv_ = std::make_unique<Driver>(*apu_);
    read_ = 0;
    reported_ = false;
    queue_.clear();
    last_counter_ = 0;
    const std::uint64_t base = apu_->cycle;
    for (const Command& c : kStartCommands) queue_.push_back({base + c.after, c.wait_ack, c.p0, c.p1, c.counter, c.cmd});
    drv_->enter();
    return true;
}

// Nächstes Kommando auf die Ports legen, wenn seine Zeit gekommen und das vorige bestätigt ist.
void Music::send_ready() {
    while (!queue_.empty()) {
        const Pending& c = queue_.front();
        if (apu_->cycle < c.not_before) return;
        if (c.wait_ack && last_counter_ && apu_->out_regs[2] != last_counter_) return;
        const std::uint64_t at = apu_->cycle;
        apu_->post_cpu_write(at, 0, c.p0);
        apu_->post_cpu_write(at, 1, c.p1);
        apu_->post_cpu_write(at, 2, c.counter);
        apu_->post_cpu_write(at, 3, c.cmd);
        last_counter_ = c.counter;
        queue_.erase(queue_.begin());
    }
}

void Music::render(std::int16_t* lr, std::size_t frames) {
    if (!drv_) {
        std::fill(lr, lr + frames * 2, std::int16_t{0});
        return;
    }
    std::vector<std::int16_t>& s = apu_->samples;
    while (s.size() - read_ < frames * 2 && !drv_->unsupported_pc()) {
        send_ready();
        drv_->step();
    }
    if (drv_->unsupported_pc() && !reported_) {
        reported_ = true;
        char b[96];
        std::snprintf(b, sizeof(b), "Ton: Treiberpfad $%04X ist noch nicht nachgebaut, Musik schweigt",
                      drv_->unsupported_pc());
        log_line(b);
    }
    const std::size_t have = std::min(frames * 2, s.size() - read_);
    std::copy(s.begin() + static_cast<std::ptrdiff_t>(read_), s.begin() + static_cast<std::ptrdiff_t>(read_ + have), lr);
    std::fill(lr + have, lr + frames * 2, std::int16_t{0});
    read_ += have;
    if (read_ > 1 << 16) {  // verbrauchte Samples abwerfen
        s.erase(s.begin(), s.begin() + static_cast<std::ptrdiff_t>(read_));
        read_ = 0;
    }
}

bool write_wav(const std::wstring& path, const std::vector<std::int16_t>& lr, int rate) {
    FILE* f = _wfopen(path.c_str(), L"wb");
    if (!f) return false;
    const std::uint32_t data = static_cast<std::uint32_t>(lr.size() * 2);
    auto u32 = [f](std::uint32_t v) { std::fwrite(&v, 4, 1, f); };
    auto u16 = [f](std::uint16_t v) { std::fwrite(&v, 2, 1, f); };
    std::fwrite("RIFF", 1, 4, f);
    u32(36 + data);
    std::fwrite("WAVEfmt ", 1, 8, f);
    u32(16);
    u16(1);  // PCM
    u16(2);
    u32(static_cast<std::uint32_t>(rate));
    u32(static_cast<std::uint32_t>(rate) * 4);
    u16(4);
    u16(16);
    std::fwrite("data", 1, 4, f);
    u32(data);
    std::fwrite(lr.data(), 2, lr.size(), f);
    return std::fclose(f) == 0;
}

}  // namespace evermore::audio
