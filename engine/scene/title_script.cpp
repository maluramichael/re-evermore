#include "scene/title_script.h"

#include <string>
#include <string_view>

#include "script/ops.h"

namespace evermore {

using script::Vm;

namespace {
// Operanden nach Vorlage lesen: B Byte, W Wort, S Ausdruck (soe/script.py, Vorlagen geprüft an allen Skripten).
void read_operands(Vm& vm, std::string_view pattern) {
    for (const char c : pattern) {
        if (c == 'B')
            vm.fetch8();
        else if (c == 'W')
            vm.fetch16();
        else
            vm.expr();
    }
}

// Befehl, der (noch) nur seine Operanden liest und weiterläuft (alle mit SEC im Original).
void install_operand_reader(Vm& vm, std::uint8_t op, std::string_view pattern) {
    vm.set_op(op, [pattern](Vm& v) {
        read_operands(v, pattern);
        return true;
    });
}
}  // namespace

void TitleHost::set_object(int index, std::uint16_t target, bool immediate) {
    field_.set_object(index, target, immediate);
}

int TitleHost::object_count() const {
    return static_cast<int>(field_.objects.size());
}

bool TitleHost::object_at_target(int index) const {
    const auto& o = field_.objects[static_cast<std::size_t>(index)];
    return o.state == o.target;
}

void TitleHost::unsupported(const char* what) const {
    vm_.fail(std::string(what) + " in der Titelszene ohne Nachbau");
}
void TitleHost::wait_frame(std::function<void()>) {
    unsupported("Bildwarten");
}
void TitleHost::clear_window(int, int, std::function<void()>) {
    unsupported("Textfenster leeren");
}
void TitleHost::text_box() {
    unsupported("Textfenster");
}
void TitleHost::show_text(int) {
    unsupported("Text");
}
void TitleHost::clear_text() {
    unsupported("Text schließen");
}
void TitleHost::change_map(int, std::uint16_t, std::uint16_t, std::function<void()>) {
    unsupported("Kartenwechsel");
}

void install_title_ops(Vm& vm, TitleHost& host) {
    script::install_common_ops(vm, host);
    install_operand_reader(vm, 0xC0, "");          // Junge und Hund anhalten ($8CDF0E)
    install_operand_reader(vm, 0x2A, "S");         // Figur anhalten ($8CDF50)
    install_operand_reader(vm, 0x43, "SSS");       // TP_ENT_SUB ($8CE40E)
    install_operand_reader(vm, 0x78, "SWS");       // SET_SPRITE ($8CE4B1)
    install_operand_reader(vm, 0x97, "SSSSSSS");   // Farbblende ($8CE8B2)
    install_operand_reader(vm, 0x9B, "S");         // ?DEALLOC ($8CE134)
    install_operand_reader(vm, 0xB5, "SSSSSSSS");  // Blitz ($8CEC1C)
    install_operand_reader(vm, 0xBA, "BBB");       // LOAD_NPC_B ($8CE0DA)
}

}  // namespace evermore
