#pragma once
// Ablauf einer Statusseite auf dem Feld ($8E92AE und folgende): ausblenden, Seite aufbauen, einblenden, Schleife,
// ausblenden, zurück aufs Feld. Ein Schritt ist ein Videobild, die Hauptschleife steht. Er führt Helligkeit ($0106,
// $0B83) und Tasten ($0104) im Spielzustand und sagt, was die Ausgabe tun soll; ein Bild baut er nicht.
//
// Wie lange das Original im Schwarzen rechnet, baut die Engine nicht nach (docs/plan.md, verlorene Takte): zwischen
// Ausblenden und Aufbau liegen nur die Bilder, die der Code abwartet.
#include <cstdint>
#include <memory>
#include <vector>

#include "scene/page.h"
#include "script/vm.h"

namespace evermore {

// Was die Ausgabe in diesem Bild tun soll.
struct PageFrameStep {
    bool clear_sprites = false;  // leere Anzeigeliste ($808FED)
    bool enter = false;          // Menübild laden ($8CBB0A) und die Seite zeigen
    bool show = false;           // screen() neu zeigen (nach R oder einer Änderung)
    bool draw = false;           // Figuren dieses Durchgangs: sprites
    bool leave = false;          // zurück aufs Feld; derselbe Schritt ist schon ein Durchlauf der Hauptschleife
    std::uint8_t sound = 0;
    std::uint8_t apu_cmd = 0;
    std::uint16_t apu_param = 0;
    std::vector<SpriteDraw> sprites;
};

class FieldPage {
public:
    // Beginnt in dem Bild, in dem B die Seite wählt.
    explicit FieldPage(std::unique_ptr<Page> page) : page_(std::move(page)) {}

    PageFrameStep step(const PageContext& c, script::Vm& vm, std::uint16_t held);
    // Das Menübild steht an Stelle der Karte.
    bool on_menu_screen() const { return on_menu_; }
    const Page& page() const { return *page_; }

private:
    enum class Phase : std::uint8_t { FadeOut, Loop };
    enum class Next : std::uint8_t { Enter, Rebuild, Leave };

    PageFrameStep fade_out(const PageContext& c, script::Vm& vm);
    PageFrameStep loop(const PageContext& c, script::Vm& vm, std::uint16_t held);
    void start_fade_out(Next next);

    std::unique_ptr<Page> page_;
    Phase phase_ = Phase::FadeOut;
    Next next_ = Next::Enter;
    int count_ = 0;
    bool first_pass_ = false;  // erster Durchgang der Schleife: Einblenden anfordern, noch keine Tasten
    bool on_menu_ = false;
};

}  // namespace evermore
