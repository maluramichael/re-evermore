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
    explicit TitleHost(Field& field) : field_(field) {}
    void set_object(int index, std::uint16_t target, bool immediate) override;
    int object_count() const override;
    bool object_at_target(int index) const override;

private:
    Field& field_;
};

// host muss länger leben als die VM-Handler.
void install_title_ops(script::Vm& vm, TitleHost& host);

}  // namespace evermore
