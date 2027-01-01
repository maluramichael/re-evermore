#pragma once
// -showcase-record <file.mp4>: the same run as autopilot::play as a video, 1920x1080 with the engine's sound,
// without window and sound device. The picture is that of the window in 16:9: widescreen where the engine has it,
// otherwise centred with a blurred border; top right step and help as in the showcase. One video frame per logic
// frame, so the rate is that of the logic. Needs ffmpeg in the search path; its messages are in <file>.ffmpeg.log.
#include <filesystem>
#include <string>

#include "autopilot/autopilot.h"
#include "gfx/wide_layout.h"

namespace evermore::autopilot {

// One video frame before upscaling, kWide16By9 x 224: picture (at most that wide) centred as in the window, beside
// it the blurred border, the overlay top right in the video frame.
Image record_picture(const Image& picture, const std::string& caption);

// options.picture and options.log as with play; options.shown and options.audio are set by the run itself. wide:
// widescreen as in the window (width 0: picture of the original). If recording fails, see Result::failure.
Result record(const game::GameData& data, Options options, const std::filesystem::path& file, const WideSpec& wide);

}  // namespace evermore::autopilot
