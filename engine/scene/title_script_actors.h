#pragma once
// Title scene actors on the shared actor engine (scene/actors.h): NPCs loaded by the map 97 startup script
// (lightning head, copyright and "Press START"), their palettes and color fades, and title-only lightning bolts
// ($B5, effect list in scene/effects.h). The boy and dog are offscreen in the original's actor chain and have no
// visible effect on the title scene.
#include <cstdint>
#include <vector>
#include "core/span.h"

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

    // Lists as after the map loader ($8FB15D), effects free ($90DC44). cgram: colors 128-255 as palette buffer.
    void reset(script::Vm& vm, evermore::span<const std::uint16_t> obj_cgram);
    // Engine actor commands, including lightning $B5. $C0 has no effect because the boy and dog are offscreen.
    void install(script::Vm& vm);
    void color_fade(script::Vm& vm, const script::ScriptHost::ColorFade& f) { engine_.color_fade(vm, f); }
    // Actor pass $8FAF5F after scripts, then lightning ($90DE81). First clears bolt_draws.
    void tick(script::Vm& vm, int frames = 1);
    std::vector<Actor> actors(const script::Vm& vm) const { return engine_.actors(vm); }

    // Lightning segments from the last pass (passed directly to sprite_compose).
    const std::vector<SpriteDraw>& bolt_draws() const { return engine_.bolt_draws(); }
    std::vector<ObjColorUpload> take_uploads() { return engine_.take_uploads(); }

private:
    ActorEngine engine_;
};

}  // namespace evermore
