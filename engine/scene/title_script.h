#pragma once
// Befehle des Startskripts von Karte 97 (Titelszene, $93:E48C): die gemeinsamen Befehle (script/ops.h) mit der Karte
// als Wirt für die Kartenobjekte. Das Titelskript wartet nirgends selbst auf Bilder; die Wartestellen laufen daher
// sofort weiter.
//
// Figurenbefehle ($2A, $43, $78, $97, $9B, $B5, $BA, $C0): Figuren und Blitz zeichnet die Titelszene noch nicht. Bis
// dahin lesen sie ihre Operanden wie das Original, damit Ablauf und Zufallsfolge stimmen, und tun sonst nichts.
#include "scene/field.h"
#include "script/host.h"
#include "script/vm.h"

namespace evermore {

class TitleHost final : public script::ScriptHost {
public:
    TitleHost(Field& field, script::Vm& vm) : field_(field), vm_(vm) {}
    void set_object(int index, std::uint16_t target, bool immediate) override;
    int object_count() const override;
    bool object_at_target(int index) const override;
    // Was das Titelskript nicht braucht, hält die VM an (Vm::error), statt still weiterzulaufen. Was es braucht,
    // bleibt bei den Vorgaben: Ebenen ($82/$83) und Bild abschalten (Übergabe an die Namenseingabe, $93:E77A) baut
    // die Titelszene selbst (boot.cpp), dort laufen sie sofort weiter.
    void wait_frame(std::function<void()> then) override;
    void clear_window(int width, int height, std::function<void()> then) override;
    void text_box() override;
    void show_text(int id) override;
    void clear_text() override;
    void change_map(int map, std::uint16_t x, std::uint16_t y, std::function<void()> then) override;

private:
    void unsupported(const char* what) const;
    Field& field_;
    script::Vm& vm_;
};

// host muss länger leben als die VM-Handler.
void install_title_ops(script::Vm& vm, TitleHost& host);

}  // namespace evermore
