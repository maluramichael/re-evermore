#pragma once
// Figuren-Engine aller Szenen mit Karte (Titel, Vorspann, Spielerszene): Figurenblöcke im WRAM-Abbild der Szene
// (Speicher ihrer Skript-VM, $7E0000 bei 0), Nebenfiguren zu $8E Byte ab $7E3DE5 mit Freiliste $3DE3, wartender
// Liste $3DE1 und Zeichenkette $3DDF, Junge $4E89 und Hund $4F37 zu $AE Byte; Palettenzeilen $127A, Palettenpuffer
// $7E6187. Nachgebaut aus dem Spielcode (Adressen an den Funktionen); Zweige ohne Nachbau gehen an fail (die Szene
// hält ihre VM damit an), statt zu raten. Herleitung: secret-of-evermore-re docs/sprites.md, docs/movement.md.
//
// Zustand mit Bedeutung liegt im WRAM-Abbild (eine Wahrheit für Skripte, Figurendurchlauf und Anzeige). Hier stehen
// nur die Aufträge an die SNES-Ausgabe (CGRAM-Uploads) und der Zugang zur Karte (Kollisionswörter).
#include <cstdint>
#include <functional>
#include <string>
#include <vector>
#include "core/span.h"

#include "codec/codecs.h"
#include "scene/effects.h"
#include "scene/player.h"
#include "scene/steering.h"
#include "script/host.h"
#include "script/memory.h"
#include "script/vm.h"
#include "sprite/actor.h"
#include "sprite/actor_word.h"
#include "sprite/sprite_rom.h"
#include "world/movement.h"

namespace evermore {

// Farben für die CGRAM-Warteschlange ($8085FA): Palette laden ($90CF5D) oder Farbblende ($97), in der Reihenfolge
// des Spiels.
struct ObjColorUpload {
    int first = 0;
    std::vector<std::uint16_t> colors;
};

namespace actors {
constexpr std::uint16_t kNpcFirst = 0x3DE5, kNpcSize = 0x8E, kNpcCount = 30;
constexpr std::uint16_t kBoy = script::kBoyEntity, kDog = script::kDogEntity;
constexpr std::uint16_t kAnchorActive = 0x3D81;   // +$5E = $3DDF: Zeichenkette
constexpr std::uint16_t kAnchorWaiting = 0x3D83;  // +$5E = $3DE1: angelegt, noch nicht eingeblendet
constexpr std::uint16_t kAnchorFree = 0x3D85;     // +$5E = $3DE3: frei
constexpr std::uint16_t kChain = 0x3DDF, kWaiting = 0x3DE1, kFree = 0x3DE3;
constexpr std::uint16_t kLastNpc = 0x0341;
constexpr std::uint32_t kNpcRecords = 0x8EB55A;  // ROM: Zeiger je Figurennummer in Bank $8E
constexpr std::uint16_t w(ActorWord f) {
    return static_cast<std::uint16_t>(f);
}

// Spielvariablen
constexpr std::uint16_t kActiveCount = 0x1072, kWaitingCount = 0x1074, kNpcCount2 = 0x1076, kActiveLimit = 0x1078;
constexpr std::uint16_t kNpcLimit = 0x2435;  // spawners make no figure once $1076 reaches it
constexpr std::uint16_t kLagPasses = 0x107C, kSmoothPasses = 0x107E;
constexpr std::uint16_t kPalCache = 0x127A, kPalKeep = 0x1434;
constexpr std::uint16_t kPaletteOverrideBase = 0xA7D0;  // the palettes scripts name in $23CB, $23CD and $23CF
constexpr std::uint16_t kPalBuffer = script::kPaletteBuffer,
                        kFadeBuffer = 0x65F1;  // $7E6187: Farbe 0; $7E65F1: Blendziel
constexpr std::uint16_t kSpawnLevel = 0x23DB, kSpawnHomeX = 0x23DF, kSpawnHomeY = 0x23E1, kSpawnField40 = 0x23DD;
constexpr std::uint16_t kSpawnField24 = 0x2533, kActionGate = 0x23D9;
constexpr std::uint16_t kPrioFlag = 0x23C1;
constexpr std::uint16_t kSpawnClearA = 0x15D4, kSpawnClearB = 0x08EA;  // $8FB0F4/$8FB0F7: beim Anlegen 0
constexpr std::uint16_t kNpcScriptA = 0x0EA4, kNpcScriptB = 0x0EAE, kNpcSlots = 5;
constexpr std::uint16_t kSightCursor = 0x0EBE;  // $8FDC4F: Zeiger der Sichtprüfung, anfangs $3DE5
constexpr std::uint16_t kIdleTimer = 0x1466;    // Zeitgeber, $8FB23E aus dem Zufall
// Listen, die $8FB15D leert: $90D7EE (vier Wörter ab $0ECC im Abstand $1B, $0F36), $90DC44 (Effektliste,
// scene/effects), $8FDEBE (the spawners below).
constexpr std::uint16_t kFxStop = 0x0F36, kFxClear = 0x0ECC;
constexpr int kFxClearLast = 0x51, kFxClearStep = 0x1B;
// Spawners (actors_spawner.cpp, docs/slice/treibsand.md): 60 entries of $10 bytes, the one looked at last and the next
// free one; passes of the last and of the running lap through the list; what a new entry gets: how many figures it
// makes and the base of its waiting time.
constexpr std::uint16_t kSpawnCount = 0x2433, kSpawnWait = 0x2431, kSpawnerLap = 0x6183, kSpawnerLapNow = 0x6185;
constexpr std::uint16_t kSpawnerCursor = 0x0EC0, kSpawnerNext = 0x0EC2, kSpawnerFirst = 0x5DC3, kSpawnerSize = 0x10;
constexpr int kSpawnerTotal = 60;
constexpr std::uint16_t kLastBlockNext = kNpcFirst + (kNpcCount - 1) * kNpcSize + w(ActorWord::Next);    // $4E59
constexpr std::uint16_t kLastBlockState = kNpcFirst + (kNpcCount - 1) * kNpcSize + w(ActorWord::State);  // $4E0B

// Steuerblöcke ($3BC9 + X) und die Spur des Hundes
constexpr std::uint16_t kControlFree = 0x3BC7, kControlLink = 0x3BC9, kControlUsed = 0x3C14, kControlStep = 0x59;
constexpr std::uint16_t kMotionWaitSlot = 0x3C18, kMotionWaitBits = 0x3C1A;
constexpr std::uint16_t kFollowRead = 0x3BFF, kFollowWrite = 0x3C01, kFollowLast = 0x3BFC, kFollowCount = 0x3C10;
constexpr std::uint16_t kFollowFlags = 0x3C12, kFollowAt = 0x3BF9, kTrailPrev = 0x3BC6, kTrailLevel = 0x3BCA;
constexpr std::uint16_t kTargetX = 0x3C1C, kTargetY = 0x3C1E, kMotionStep = 0x3C16;  // Ziel der Skriptlenkung
constexpr std::uint16_t kControlBlocksEnd = 6 * kControlStep;                        // $8F989E: sechs Blöcke
}  // namespace actors

// What the script commands name for a figure or its spawner: type record in bank $8E, place in pixels, bits for +$10.
struct NewFigure {
    std::uint16_t record = 0, x = 0, y = 0, flags = 0;
};

class ActorEngine {
public:
    explicit ActorEngine(Bytes rom);
    // Der Figurendurchlauf zeigt auf den eigenen Steuerer (steering_): nicht kopierbar.
    ActorEngine(const ActorEngine&) = delete;
    ActorEngine& operator=(const ActorEngine&) = delete;

    // Karte der Szene für Kollisionswörter ($90981A); die Szene setzt es, sobald ihre Karte steht.
    std::function<CollisionGrid()> grid;

    // $8FB15D (neues Spiel, Titel): Effektlisten leer, Freiliste aller Blöcke in Reihenfolge, Zeichenkette $3DDF leer
    // (die wartende Liste $3DE1 bleibt), Zähler 0, Steuerblöcke frei; ein Zufallszug für den Zeitgeber $1466.
    void reset_new(script::Vm& vm);
    // $8FB33F (CHANGE_MAP vor dem Lader): Junge und Hund stehen, Nebenfiguren frei, Effektlisten leer.
    void reset_figures(script::Vm& vm);
    // $8FB1DA (Kartenlader $908E95): Zeichenkette Hund, Junge; benutzte Liste leer; Blöcke frei; Steuerblöcke frei.
    void reset_map(script::Vm& vm);
    // $90CBF4 (Kartenlader über $90CBCD): Merker der acht OBJ-Palettenzeilen ($127A) und die CGRAM-Warteschlange leer,
    // $13D4-$13F3 = 0 (Bedeutung offen).
    void reset_palettes(script::Vm& vm);

    // $8FB045: Block aus der Freiliste ($8FB26F), Felder aus dem Typ ($8FB055), Lage ($8FC279), eingeblendet
    // ($8FC3A4), Paletten ($90CD19). flags: DP $08 ($3C: Operand, $BA: 0).
    std::uint16_t make_figure(script::Vm& vm, const NewFigure& figure);
    // LOAD_NPC_B ($8CE0DA): make_figure, dann $0341 = Block.
    std::uint16_t create(script::Vm& vm, std::uint16_t record, std::uint16_t x, std::uint16_t y,
                         std::uint16_t flags = 0);
    // $8FDE42: the next free entry of the spawner list. No figure yet, spawner_ring makes it (actors_spawner.cpp).
    void add_spawner(script::Vm& vm, const NewFigure& figure);
    // $8FB055 für einen Block, der schon in der wartenden Liste steht: Ebene aus dem Kollisionswort am Ziel,
    // init_fields, Lage, show, npc_palette.
    void spawn(script::Vm& vm, std::uint16_t e, std::uint16_t record, std::uint16_t x, std::uint16_t y,
               std::uint16_t flags);
    // $8FB055: Felder eines Blocks aus dem Typ (record in Bank $8E), Heimat aus $23DF/$23E1 oder (x, y).
    void init_fields(script::Vm& vm, std::uint16_t e, std::uint16_t record, std::uint16_t x, std::uint16_t y,
                     std::uint16_t flags);
    // $8FB3E5 (TELEPORT_BOTH, Kartenwechsel): Junge und Hund an (x, y), Ebene aus dem Ziel, Animation ihres Typs neu
    // mit einem Takt ($9080CE).
    void teleport_party(script::Vm& vm, std::uint16_t x, std::uint16_t y);
    // $8FC266: Ebene aus der alten und dem Kollisionswort am Ziel ($8FA8C5), dann set_position.
    void place(script::Vm& vm, std::uint16_t e, std::uint16_t x, std::uint16_t y);
    // $8FC279: Ebene, Lage und Zellfelder (+$62, +$3A, +$3C), dann die Steuerblöcke der Figur ($8FA784).
    void set_position(script::Vm& vm, std::uint16_t e, std::uint16_t level, std::uint16_t x, std::uint16_t y);
    // $8FC3A4 für eine neue Figur: in die Zeichenkette und Animation aus Typ + $32.
    void show(script::Vm& vm, std::uint16_t e);
    // SET_SPRITE ($8CE4B1): Aktion action mit Art kind.
    void set_sprite(script::Vm& vm, std::uint16_t e, std::uint16_t action, std::uint16_t kind);
    // $908124: Eintrag der Aktionstabelle $C4:0000 mit Richtungsvariante; läuft das Skript schon, bleibt es.
    void set_animation(script::Vm& vm, std::uint16_t e, std::uint16_t entry);
    // $90817B: Animationsskript des Eintrags starten.
    void start_animation(script::Vm& vm, std::uint16_t e, std::uint16_t entry);
    // Game Over ($8EE2B9-$8EE2EA): Steuerung ruht (+$10 Bit 6), die Animation wiederholt sich (+$12 Bit 8), Eintrag
    // entry wie set_animation und gleich ein Takt ($9080D2).
    void pose(script::Vm& vm, std::uint16_t e, std::uint16_t entry);
    // $90CD19: Paletten aus dem Typ; $90CD7F eine Effektzeile für die Figur.
    void npc_palette(script::Vm& vm, std::uint16_t e);
    void entity_palette(script::Vm& vm, std::uint16_t e, std::uint16_t ptr);
    // $90CDA3: Palettenzeile für ptr (vorhanden oder frei geladen), -1 bei voller Tabelle.
    int fx_palette(script::Vm& vm, std::uint16_t ptr);
    // $90CF5D: Farben 1-15 der Palette ptr in Zeile row (Palettenpuffer und CGRAM-Auftrag); den Merker $127A + 2 * row
    // setzt der Aufrufer.
    void load_palette(script::Vm& vm, int row, std::uint16_t ptr);
    // $90CEB5: palette ptr into the shared row (2 or 3) unless it is there already. Figures that use row 2 go back to
    // their own row, except keeper.
    void share_palette_row(script::Vm& vm, int row, std::uint16_t ptr, std::uint16_t keeper = 0);
    // Eine Farbe über die CGRAM-Warteschlange ($8085FA), index 0-255.
    void queue_color(int index, std::uint16_t color) { uploads_.push_back({index, {color}}); }
    void queue_colors(ObjColorUpload upload) { uploads_.push_back(std::move(upload)); }
    // $8F9828: Steuerblock der Figur (+$6A, sonst einer aus der Freiliste $3BC7 mit Halter e), Folge zurückgesetzt
    // ($8F98E8); $FFFF, wenn keiner frei ist.
    std::uint16_t take_control(script::Vm& vm, std::uint16_t e);
    // $8FB28F: Figur weg. Mit Haltern (+$3E) verlässt sie nur die Zeichenkette. Nach ?DEALLOC $9B ($8CE134, Halter
    // herunter) und wenn ein besiegtes Monster seine Todesanimation beendet.
    void release(script::Vm& vm, std::uint16_t e);
    // The script commands $92, $93 and $B9 with their operands (actors_fight.cpp).
    void damage_figure(script::Vm& vm);
    void kill_figure(script::Vm& vm);
    void push_figure(script::Vm& vm);
    // Farbblende $97 für die OBJ-Farben: Ergebnis nach $7E65F1 und in die CGRAM-Aufträge.
    void color_fade(script::Vm& vm, const script::ScriptHost::ColorFade& f);

    // Steuerblöcke ($3BC9 + X, scene/steering): $8F98AF, $8FA893, $8F98E8/$8FA6D4 für eine Figur im Abbild.
    void release_control(script::Vm& vm, std::uint16_t e);
    void stop_motion(script::Vm& vm, std::uint16_t e);
    void reset_follow(script::Vm& vm, std::uint16_t e, std::uint16_t x);
    // e geht nach (x, y), geradewegs ($8FAA84) oder auf dem gesuchten Weg ($8FAA33); das laufende Skript kann darauf
    // warten.
    void walk_to(script::Vm& vm, std::uint16_t e, std::uint16_t x, std::uint16_t y, bool direct);
    // WAIT_DEST auf die Figur e ($8CD636): Bits, auf die der laufende Slot wartet, 0 = keine.
    std::uint16_t wait_bits(script::Vm& vm, std::uint16_t e);

    // Figurendurchlauf ohne Spielerfigur (Titel, Vorspann): Verzugszähler und Zufallszug ($8FDBFD, $8FDC7A), dann
    // $8FAF5F aus FieldActors (dieselbe Schleife wie in der Spielerszene) auf dem Speicher der VM, an dessen Ende die
    // Blitze ($90DE81, bolt_draws). frames: Bilder seit dem vorigen Durchlauf (Zähler $0100).
    void tick_standing(script::Vm& vm, int frames = 1);
    // Derselbe Durchlauf mit Spielerfigur (Karte): dazu die Tasten held und die Trittauslöser; die Ereignisse stehen in
    // figure_pass().events(). Zweige ohne Nachbau zählen nur (FieldActors::unsupported), die Figur bleibt dort stehen.
    void tick_player(script::Vm& vm, std::uint16_t held, int frames = 1);
    // Kamera $909E98 mit Spielerfigur.
    void follow_camera(script::Vm& vm) { pass_.camera(vm.mem); }
    FieldActors& figure_pass() { return pass_; }
    const FieldActors& figure_pass() const { return pass_; }

    // Prüfnaht: gerufen unmittelbar vor dem Takt der Effektliste $90DE81 (IntroScene::set_bolt_rng).
    std::function<void(script::Vm&)> before_bolts;

    // Blitz $B5 ($8CEC1C): acht Ausdrücke (Typ, Figur, Start x/y/Höhe, Ziel x/y, Lebensdauer); nur Typ $1A.
    void spawn_bolt(script::Vm& vm);
    // Blitze am Ende des letzten Figurendurchlaufs ($90DE81) als Zeichenaufträge, vor der Anzeigeliste zu zeichnen.
    const std::vector<SpriteDraw>& bolt_draws() const { return bolt_draws_; }

    // Figuren der Zeichenkette in ihrer Reihenfolge, für die Anzeigeliste.
    std::vector<Actor> actors(const script::Vm& vm) const;
    std::vector<ObjColorUpload> take_uploads();
    const std::vector<ObjColorUpload>& pending_uploads() const { return uploads_; }

    const SpriteRom& rom() const { return rom_; }
    // Stand einer anderen Engine auf derselben ROM (Figurendurchlauf, Blitze, Farbaufträge): für Kopien einer Szene.
    // Die Effektliste steht im Speicher der VM.
    void copy_state(const ActorEngine& from) {
        auto happened = std::move(pass_.happened);  // the one of from belongs to its own scene
        pass_ = from.pass_;
        pass_.happened = std::move(happened);
        pass_.set_steering(&steering_);
        bolt_draws_ = from.bolt_draws_;
        uploads_ = from.uploads_;
    }

private:
    bool lag_carry(script::Vm& vm, int frames);
    // $8FDD65: ten spawners per pass; returns the carry it ends with (actors_spawner.cpp).
    bool spawner_ring(script::Vm& vm);
    void back_to_spawner(script::Vm& vm, std::uint16_t e);
    void spawner_make(script::Vm& vm, std::uint16_t at, bool carry);
    void timer_random(script::Vm& vm);
    void sniff_random(script::Vm& vm, int frames);
    void pass_random(script::Vm& vm, int frames);
    // Sichtprüfung nach den Zufallszügen ($8FDC4F, $8FC3A4).
    void sight_ring(script::Vm& vm);
    void check_sight(script::Vm& vm, std::uint16_t e);
    void apply_palette_requests(script::Vm& vm);
    void leave_row(script::Vm& vm, int row, std::uint16_t keeper);
    void after_figures(script::Vm& vm);
    void move_between(script::Vm& vm, std::uint16_t e, std::uint16_t from, std::uint16_t to);
    void free_npc(script::Vm& vm, std::uint16_t e);
    void reclaim_palettes(script::Vm& vm);
    std::uint16_t attribute_at(std::uint16_t x, std::uint16_t y) const;
    std::uint16_t level_at(std::uint16_t x, std::uint16_t y) const;
    // Wort eines Typsatzes in Bank $8E (rec + offset): unter $2000 aus dem WRAM, sonst aus der ROM.
    std::uint16_t record_word(const script::Vm& vm, std::uint16_t rec, unsigned offset) const;
    // Steuerblöcke für die Figur e im Abbild der VM; Zweige ohne Nachbau halten die VM an.
    template <class F>
    void with_controls(script::Vm& vm, std::uint16_t e, F&& f);
    static bool visible_now(const script::Vm& vm, std::uint16_t e);
    // $8F98C7 auf +$6C ohne Wecken ($8FB2D5, $8FB3D8).
    void drop_motion(script::Vm& vm, std::uint16_t e);
    // $8FC4A9: aus der Zeichenkette in die wartende Liste.
    void deactivate(script::Vm& vm, std::uint16_t e);
    void clear_effects(script::Vm& vm);
    void reset_party_member(script::Vm& vm, std::uint16_t e, std::uint16_t entry);

    SpriteRom rom_;
    ScriptSteering steering_;
    FieldActors pass_;
    std::vector<SpriteDraw> bolt_draws_;
    std::vector<ObjColorUpload> uploads_;
};

// Nur für die Anzeige (Breitbild, #3844): die Figuren der wartenden Liste $3DE1, die nicht versteckt sind. Das
// Original zeigt sie erst am Rand seines Ausschnitts; wer noch nie dabei war, steht in der ersten Pose seines Skripts,
// ein Läufer oder Flieger fehlt dann aber (#3979): er ist noch nicht wach und stünde sonst reglos da. Ändert nichts am
// Zustand.
std::vector<Actor> parked_actors(evermore::span<const std::uint8_t> wram, const SpriteRom& rom);

// Skriptbefehle der Figuren an der Engine: $20, $2A, $2B, $3F, $42, $43, $6C-$6F, $73-$77, $78, $92, $9B,
// $9C, $9D, $A9, $B9, $BA, $C0 und WAIT_DEST auf eine Figur. engine muss länger leben als die Handler.
void install_actor_ops(script::Vm& vm, ActorEngine& engine);
// Davon die Laufbefehle $6C-$6F, $73, $9D ($8CDE11-$8CDEAD) und WAIT_DEST auf eine Figur (actors_walk.cpp).
void install_walk_ops(script::Vm& vm, ActorEngine& engine);
// Anhalten, Freigeben und Zudrehen von Figuren (scene/actors_hold.cpp).
void install_hold_ops(script::Vm& vm, ActorEngine& engine);
// Damage and push (scene/actors_fight.cpp).
void install_fight_ops(script::Vm& vm, ActorEngine& engine);
// Die Freigabe von $2B ($8FCCE2) außerhalb eines Skripts.
void release_figure(script::Vm& vm, ActorEngine& engine, std::uint16_t entity);

}  // namespace evermore
