#include "autopilot/record.h"

#include <re/video_recorder.h>

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "autopilot/showcase.h"
#include "game/game.h"
#include "game/game_audio.h"
#include "platform/display.h"
#include "re/filesystem.h"

namespace evermore {
namespace autopilot {

Image record_picture(const Image& picture, const std::string& caption) {
    const Rect middle = display_rect(kWide16By9, kSnesHeight, picture.width, picture.height, 1.0f);
    Image img = compose(picture, kWide16By9, kSnesHeight, middle, BorderMode::Blur);
    draw_caption(img, caption);
    return img;
}

Result record(const game::GameData& data, Options options, const re::fs::path& file, const WideSpec& wide) {
    const int hz = options.logic_hz;
    re::VideoFormat format;
    format.width = kWide16By9;
    format.height = kSnesHeight;
    format.fps = hz;
    format.audio_rate = game::output_rate(hz);
    // Ganzzahlig hoch, dann flächig herunter: scharfe Kanten ohne Flimmern. BT.709 setzt der Rekorder selbst.
    format.filter = "scale=iw*5:ih*5:flags=neighbor,scale=1920:1080:flags=area";
    re::VideoRecorder recorder;
    if (!recorder.open(file.u8string(), format)) {
        Result r;
        r.failure = "Aufnahme: " + recorder.error();
        return r;
    }

    std::vector<std::int16_t> heard;  // Ton, der noch in kein Bild gegangen ist
    bool written = true;
    options.audio = [&](evermore::span<const std::int16_t> lr) { heard.insert(heard.end(), lr.begin(), lr.end()); };
    options.shown = [&](const game::Game& game, int step) {
        const Image img = record_picture(game.picture(wide), step_caption(step, game.flow().report().spared));
        const std::size_t need = recorder.samples_due() * 2;
        // Pause und Laden machen keinen Tonschritt: dort Stille, sonst läge der Ton danach zu früh.
        const bool quiet = heard.empty();
        if (!quiet) heard.resize(std::max(heard.size(), need));
        written = recorder.frame(img.pixels.data(), img.pixels.size() * sizeof(img.pixels[0]),
                                 quiet ? nullptr : heard.data());
        if (!quiet) heard.erase(heard.begin(), heard.begin() + static_cast<std::ptrdiff_t>(need));
        return written;
    };
    Result result = play(data, options);
    if (!recorder.finish() || !written) {
        result.failure = "Aufnahme: " + recorder.error();
        result.stopped = false;
    }
    return result;
}

}  // namespace autopilot
}  // namespace evermore
