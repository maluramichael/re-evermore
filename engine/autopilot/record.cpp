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

namespace evermore::autopilot {

Image record_picture(const Image& picture, const std::string& caption) {
    const Rect middle = display_rect(kWide16By9, kSnesHeight, picture.width, picture.height, 1.0f);
    Image img = compose(picture, kWide16By9, kSnesHeight, middle, BorderMode::Blur);
    draw_caption(img, caption);
    return img;
}

Result record(const game::GameData& data, Options options, const std::filesystem::path& file, const WideSpec& wide) {
    const int hz = options.logic_hz;
    re::VideoFormat format;
    format.width = kWide16By9;
    format.height = kSnesHeight;
    format.fps = hz;
    format.audio_rate = game::output_rate(hz);
    // Up by whole numbers, then down evenly: sharp edges without flicker. The recorder sets BT.709 itself.
    format.filter = "scale=iw*5:ih*5:flags=neighbor,scale=1920:1080:flags=area";
    re::VideoRecorder recorder;
    if (!recorder.open(file.u8string(), format)) {
        Result r;
        r.failure = "Aufnahme: " + recorder.error();
        return r;
    }

    std::vector<std::int16_t> heard;  // sound that has not yet gone into a frame
    bool written = true;
    options.audio = [&](evermore::span<const std::int16_t> lr) { heard.insert(heard.end(), lr.begin(), lr.end()); };
    options.shown = [&](const game::Game& game, int step) {
        const Image img = record_picture(game.picture(wide), step_caption(step, game.flow().report().spared));
        const std::size_t need = recorder.samples_due() * 2;
        // Pause and loading make no sound step: silence there, else the sound after it would be too early.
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

}  // namespace evermore::autopilot
