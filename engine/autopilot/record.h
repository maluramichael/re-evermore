#pragma once
// -showcase-record <datei.mp4>: derselbe Lauf wie autopilot::play als Video, 1920x1080 mit dem Ton der Engine, ohne
// Fenster und Tongerät. Das Bild ist das des Fensters in 16:9: Breitbild, wo die Engine es hat, sonst mittig mit
// unscharfem Rand; oben rechts Schritt und Hilfen wie im Schaufenster. Je Logikbild ein Videobild, der Takt ist also
// der der Logik. Braucht ffmpeg im Suchpfad; dessen Meldungen stehen in <datei>.ffmpeg.log.
#include <string>
#include "re/filesystem.h"

#include "autopilot/autopilot.h"
#include "gfx/wide_layout.h"

namespace evermore {
namespace autopilot {

// Ein Videobild vor dem Hochskalieren, kWide16By9 x 224: picture (höchstens so breit) mittig wie im Fenster, daneben
// der unscharfe Rand, die Einblendung oben rechts im Videobild.
Image record_picture(const Image& picture, const std::string& caption);

// options.picture und options.log wie bei play; options.shown und options.audio setzt der Lauf selbst. wide: Breitbild
// wie im Fenster (Breite 0: Bild des Originals). Scheitert die Aufnahme, steht der Grund in Result::failure.
Result record(const game::GameData& data, Options options, const re::fs::path& file, const WideSpec& wide);

}  // namespace autopilot
}  // namespace evermore
