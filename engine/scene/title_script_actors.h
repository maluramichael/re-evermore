#pragma once
// Figuren der Titelszene auf der gemeinsamen Figuren-Engine (scene/actors.h): die Nebenfiguren, die das Startskript
// von Karte 97 lädt (Blitzkopf, Copyright und "Press START"), ihre Paletten, die Farbblenden und dazu die Blitze
// ($B5, scene/bolts.h), die nur die Titelszene kennt. Junge und Hund stehen im Original außerhalb des
// Bildes in der Kette; sie zeichnen nichts und ändern nichts, was die Titelszene zeigt.
#include <cstdint>
#include <span>
#include <vector>

#include "codec/codecs.h"
#include "scene/actors.h"
#include "scene/field.h"
#include "script/host.h"
#include "script/vm.h"

namespace evermore {

class TitleActors {
public:
    TitleActors(Bytes rom, Field& field);
    TitleActors(const TitleActors&) = delete;
    TitleActors& operator=(const TitleActors&) = delete;

    // Listen wie nach dem Kartenlader ($8FB15D), Effekte frei ($90DC44); cgram: Farben 128-255 als Palettenpuffer.
    void reset(script::Vm& vm, std::span<const std::uint16_t> obj_cgram);
    // Figurenbefehle der Engine (mit Blitz $B5); $C0 bleibt ohne Wirkung (Junge und Hund außerhalb des Bildes).
    void install(script::Vm& vm);
    void color_fade(script::Vm& vm, const script::ScriptHost::ColorFade& f) { engine_.color_fade(vm, f); }
    // Figurendurchlauf $8FAF5F nach den Skripten, danach die Blitze ($90DE81). Leert vorher bolt_draws.
    void tick(script::Vm& vm, int frames = 1);
    std::vector<Actor> actors(const script::Vm& vm) const { return engine_.actors(vm); }

    // Glieder der Blitze des letzten Durchlaufs (direkt an sprite_compose).
    const std::vector<SpriteDraw>& bolt_draws() const { return engine_.bolt_draws(); }
    std::vector<ObjColorUpload> take_uploads() { return engine_.take_uploads(); }
    const Bolts& bolts() const { return engine_.bolts(); }

private:
    ActorEngine engine_;
};

}  // namespace evermore
