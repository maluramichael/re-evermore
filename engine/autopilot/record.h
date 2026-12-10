#pragma once
// -showcase-record <datei.mp4>: derselbe Lauf wie autopilot::play als Video, 1920x1080 (4:3 in der Mitte, Rest
// schwarz) mit dem Ton der Engine, ohne Fenster, Tongerät und Einblendung. Je Logikbild ein Videobild, der Takt ist
// also der der Logik. Braucht ffmpeg im Suchpfad; dessen Meldungen stehen in <datei>.ffmpeg.log.
#include <filesystem>

#include "autopilot/autopilot.h"

namespace evermore::autopilot {

// options.picture und options.log wie bei play; options.shown und options.audio setzt der Lauf selbst. Scheitert die
// Aufnahme, steht der Grund in Result::failure.
Result record(const game::GameData& data, Options options, const std::filesystem::path& file);

}  // namespace evermore::autopilot
