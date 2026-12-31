// Kartenlader der Karte mit Skripten (scene/script_map.h): was $908E95 in den Spielzustand schreibt, und der
// Kartenwechsel $8CDF5A.
#include <algorithm>
#include <string>
#include <utility>

#include "core/bytes.h"
#include "scene/effect_script.h"
#include "scene/hud.h"
#include "scene/party.h"
#include "scene/script_map.h"
#include "script/main_loop.h"
#include "script/ops.h"
#include "script/text_box.h"

namespace evermore {

using script::kPaletteBuffer;
using script::u16;
using script::Vm;

namespace {

// Die Schreibzugriffe des Laders $908E95 in den Spielzustand, nach Themen.
// Größe der Karte in Zellen ($08EE/$08F0), Kartengrenzen und der Raum der Figuren; die Zuschläge der Parallaxe auf 0.
void write_map_extent(Vm& vm, const Room& room) {
    vm.w16(script::kMapCells, static_cast<std::uint16_t>(room.width));
    vm.w16(script::kMapCells + 2u, static_cast<std::uint16_t>(room.height));
    script::set_map_bounds(
        vm, {0, 0, static_cast<std::uint16_t>(room.width * 16), static_cast<std::uint16_t>(room.height * 16)});
    // $908FDA: Figuren bleiben 14 Pixel vom linken und rechten, 7 vom oberen und unteren Kartenrand.
    constexpr std::uint16_t kMarginX = 0x0E, kMarginY = 0x07;
    vm.w16(script::kMoveBounds, kMarginX);
    vm.w16(script::kMoveBounds + 2u, kMarginY);
    vm.w16(script::kMoveBounds + 4u, u16(room.width * 16 - kMarginX));
    vm.w16(script::kMoveBounds + 6u, u16(room.height * 16 - kMarginY));
    for (const std::uint16_t a :
         {script::kParallaxSubX, script::kParallaxSubY, script::kParallaxAddX, script::kParallaxAddY})
        vm.w16(a, 0);  // $908FFB
}

// Auslöserlisten und ihr Versatz (Bytes 0 und 1 des Raum-Blobs).
void write_map_triggers(Vm& vm, const Room& room) {
    vm.w16(script::kTriggerOffsetX, room.header[0]);
    vm.w16(script::kTriggerOffsetY, room.header[1]);
    vm.w16(script::kStepTriggerBytes, u16(room.step_triggers.bytes));
    write_u24(vm.mem, script::kStepTriggerList, room.step_triggers.address);
    vm.w16(script::kButtonTriggerBytes, u16(room.button_triggers.bytes));
    write_u24(vm.mem, script::kButtonTriggerList, room.button_triggers.address);
}

// Feste Werte jeder Karte: Kamera folgt (Ziel $FFFF) mit ihrem toten Bereich ($908ECB), Vorgaben der nächsten Figur.
void write_map_defaults(Vm& vm) {
    vm.w16(script::kCamTargetX, 0xFFFF);
    vm.w16(script::kCamTargetY, 0xFFFF);
    vm.w16(script::kCamSpeed, 0x0080);
    for (std::uint16_t i = 0; i < 4; ++i) vm.w16(u16(script::kCamNear + 2 * i), script::kCamNearDefault[i]);
    // $908EEE-$908EFE: ab der Höhe $23C5 steht ein Körper vor allem (sprite/actor_snes.cpp); ohne den Wert hatte jede
    // schwebende Figur Priorität 3. Dazu $23C1 (Figuren vorn), $23C3 und $23BF auf 0.
    vm.w16(0x23C5, 0x2000);
    for (const int a : {0x23C1, 0x23C3, 0x23BF}) vm.w16(u16(a), 0);
    vm.w16(actors::kSpawnLevel, 0xFFFF);  // $908F24: Ebene und Feld +$40 der nächsten Figur wieder aus der Karte
    vm.w16(actors::kSpawnField40, 0xFFFF);
    vm.w16(script::kFamiliesSkipped, 0);  // $909083
    vm.w16(script::kFamiliesLoaded, 0);
    for (std::uint16_t n = 1; n < actors::kNpcSlots; ++n)  // $908F2C: Zweitskripte der NPCs 2-5 leer
        vm.w16(u16(actors::kNpcScriptB + 2 * n), 0xFFFF);
}

// Parallaxe ($22FA/$22FB, Field::Parallax): der Lader setzt 0, dann die Anfangsroutine der Scrollart (Kopfbyte 8,
// Tabelle $908E77: $909A86, $909AAF, $909B40, $909B5D) vor dem ersten Durchlauf. Skripte ändern sie danach. false:
// Scrollart ohne Nachbau.
bool write_parallax_start(Vm& vm, const Room& room) {
    constexpr std::array<std::uint8_t, 4> kParallaxStart = {0x10, 0x10, 0x14, 0x0C};
    const int mode = room.header[8];
    if (mode >= static_cast<int>(kParallaxStart.size())) return false;
    vm.mem[script::kParallaxX] = kParallaxStart[static_cast<std::size_t>(mode)];
    vm.mem[script::kParallaxY] = kParallaxStart[static_cast<std::size_t>(mode)];
    vm.w16(script::kCamFraction, 0);  // $0F3A: im Mitschnitt nach jedem Laden 0
    return true;
}

}  // namespace

void ScriptMap::load_map(int map, FieldCarry carry, evermore::span<const std::uint8_t> vram_before) {
    room_ = rooms_(map);
    if (!room_) return vm_.fail("Karte " + std::to_string(map) + " nicht geladen");
    field_.emplace(*room_);
    // Der Lader füllt im Palettenpuffer nur die Zeilen der Palettenfamilien der Karte; die übrigen behalten, was
    // vorher dort stand (Abzug Prüfpunkt 32: Zeile 7 noch vom Titel), die Farben im CGRAM nicht.
    for (std::size_t i = 16 * (1 + std::min(room_->families.size(), kRoomBgFamilies)); i < ObjPaletteSnes::kFirstColor;
         ++i)
        field_->palette[i] = vm_.r16(kPaletteBuffer + 2 * static_cast<std::uint32_t>(i));
    out_.load_map(*field_, std::move(carry), vram_before);
    // Der Lader legt Raster und Kartensätze nach $7F:0000; die Lenkung ohne Steuerblock liest dort ($8F9BC6).
    const FieldCarry carried = out_.map().carry();  // Kopie: begin und end aus demselben Objekt
    std::copy(carried.bank7f.begin(), carried.bank7f.end(), vm_.mem.begin() + 0x10000);
    vm_.w16(script::kMap, static_cast<std::uint16_t>(map));
    write_map_extent(vm_, *room_);
    for (unsigned i = 0; i < 4; ++i) {
        vm_.mem[script::kMapLayers + i] = room_->header[4 + i];
        out_.layers[i] = room_->header[4 + i];  // der Lader schreibt sie auch in die Register ($90901E)
    }
    write_map_triggers(vm_, *room_);
    write_map_defaults(vm_);
    vm_.mem[script::kBrightness] = script::kForcedBlank | script::kFullBrightness;  // Lader in der Zwangsaustastung
    if (!write_parallax_start(vm_, *room_)) return vm_.fail("Scrollart ohne Nachbau");
    script::clear_map_variables(vm_);
    script::reset_text_windows(vm_);
    clear_effect_scripts(vm_.mem);  // $908E9C
    vm_.w16(kParticlePasses, 0);    // $908EA7
    actors_.reset_map(vm_);
    vm_.w16(actors::kActiveLimit, 6);  // $908EB8
    vm_.w16(actors::kNpcLimit, 21);    // $908EE7
    request_gear_again(vm_);           // $908F3E
    // $90CBCD (aus $908F64): Merker der OBJ-Paletten leer. CGRAM-Füllung ($90CBCD), Palettenladen ($90D043) und
    // Sprite-Tabellen ($808E99 aus $9092A5) macht die SNES-Ausgabe, bevor sie das nächste Mal Figuren oder Farben
    // schreibt (MapSnes::apply_loader_output). Den Puffer liest sie jetzt, vor den Paletten der Gruppe.
    actors_.reset_palettes(vm_);
    request_loader_output();
    load_party_palettes(vm_, actors_);  // $90CC1F aus $9092A9 am Ende des Laders
}

void ScriptMap::request_loader_output() {
    std::vector<std::uint16_t> colors(ObjPaletteSnes::map_load_colors(room_->families.size()));
    for (std::size_t i = 0; i < colors.size(); ++i)
        colors[i] = vm_.r16(kPaletteBuffer + 2 * static_cast<std::uint32_t>(ObjPaletteSnes::kFirstColor + i));
    out_.request_loader_output(std::move(colors));
}

void ScriptMap::change_map(int map, std::uint16_t x, std::uint16_t y, std::function<void()> then) {
    // Gibt es die Karte nicht, bleibt die alte stehen, wieder sichtbar, und die VM hält an: nichts wird abgebaut.
    if (!rooms_(map)) {
        vm_.w16(script::kMap, static_cast<std::uint16_t>(room_->index));
        vm_.mem[script::kBrightness] = script::kFullBrightness;
        return vm_.fail("Karte " + std::to_string(map) + " nicht geladen");
    }
    // $8FB33F vor dem Lader $908E95; der Lader rechnet im Original 20-29 Bilder ohne Durchlauf, verlorene Takte baut
    // die Engine nicht nach.
    actors_.reset_figures(vm_);
    if (!vm_.error.empty()) return;
    const FieldCarry carry = out_.map().carry();
    const std::vector<std::uint8_t> vram = out_.map().vram;
    // BG-Farben 0-127 der Karte zurück in den Palettenpuffer; die OBJ-Zeilen dort führt die Figuren-Engine.
    for (std::size_t i = 0; i < ObjPaletteSnes::kFirstColor; ++i)
        // NOLINTNEXTLINE(bugprone-unchecked-optional-access): field_ ab load_map gesetzt, change_map prüft vorher.
        vm_.w16(kPaletteBuffer + 2 * static_cast<std::uint32_t>(i), field_->palette[i]);
    out_.drop_map();
    field_.reset();
    load_map(map, carry, vram);
    out_.text().reset_map(out_.before().vram);
    loader_hud();
    actors_.teleport_party(vm_, x, y);  // $8FB3E5 aus $8CDF91
    then();
}

void ScriptMap::teleport(int map, std::uint16_t x, std::uint16_t y) {
    vm_.clear_slots();  // the old map's scripts must not run while the screen goes off
    vm_.w16(kGameOverRequest, 0);
    script::change_to_map(vm_, *this, {map, x, y});
}

// $9092B1-$9092B7: der Lader nimmt dem HUD sein "gezeichnet" und ruft es ($8F8979), das die Kästen neu aufbaut. Das
// Bild ist dabei abgeschaltet; die Bilder, die das Original darin wartet, baut die Engine nicht nach.
void ScriptMap::loader_hud() {
    forget_hud(vm_.mem);
    if (hud_pass(vm_.mem) != HudDraw::Draw) return;
    out_.clear_hud_area();
    for (const Field::Hud& box : {boy_hud(vm_.mem), dog_hud(vm_.mem)})
        if (box.on) out_.put_hud_frame(box);
    redraw_hp(script::kBoyEntity);
    redraw_hp(script::kDogEntity);
    charge_rows();
}

}  // namespace evermore
