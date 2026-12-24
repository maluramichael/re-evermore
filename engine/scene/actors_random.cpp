// Die Zufallszüge, die jeder Figurendurchlauf vor den Figuren macht: Zeitgeber $0E9A ($8FDBDE), der Zähler der
// Durchläufe mit Verzug ($8FDBFD) und der Zug $8FDC7A, der dem Hund einen Schnüffelpunkt sucht. Reihenfolge und
// Überträge zählen: sie verschieben die Würfe aller Figuren danach. Deshalb läuft hier auch der Ring der Brutplätze
// ($8FDD65) mit: aus ihm kommt der Übertrag in den Zeitgeber. Am Ende prüft jeder Durchlauf sechs Nebenfiguren auf
// Sicht ($8FDC4F).
#include "scene/actors.h"
#include "scene/figure_ram.h"

#include "core/bytes.h"
#include "script/memory.h"
#include "script/vm.h"

namespace evermore {

using script::u16;
using script::Vm;
using namespace actors;
using namespace figure_ram;

namespace {

constexpr std::uint16_t kTimerWait = 0x0E9A, kTimerValue = 0x0E98;
constexpr std::uint16_t kPointReach = 0x80;  // weiter weg als das gibt der Hund den Punkt auf
constexpr std::uint16_t kScent = 0x8000;     // Kollisionswort ohne Bits 8-11: Bit 15
constexpr std::uint16_t kScentCross = 0x0200;
constexpr int kSpawnersPerPass = 10;            // $8FDD68
constexpr std::uint16_t kSpawnerActive = 0x0C;  // Wort eines Brutplatzes: nicht 0 = belegt
constexpr int kSightsPerPass = 6;               // $8FDC4F
// +$10: in der Zeichenkette, in der wartenden Liste, bleibt auch außer Sicht
constexpr std::uint16_t kListActive = 0x0100, kListWaiting = 0x0200, kStayActive = 0x0030;

// $8FDC82, $8FDD0D: hier gibt es etwas zu schnüffeln.
bool sniffable(std::uint16_t attr) {
    if (!(attr & kAttrCross)) return (attr & kScent) != 0;
    return ((attr ^ kScentCross) & kAttrCross) == 0;
}

// $8FDC7A bis $8FDCCC: einen gesetzten Punkt, an dem nichts mehr zu schnüffeln ist oder der zu weit weg liegt, gibt
// der Hund auf. true: er ist auf dem Weg zum Punkt, dann gibt es keinen Zug. Sonst steht in carry der Übertrag in den
// Zug.
bool on_the_way(Vm& vm, const CollisionGrid& map, bool& carry) {
    if (vm.r16(kSniffSet) == 0) return false;
    if (!sniffable(map.attribute(vm.r16(kSniffCell) / 2))) {
        vm.w16(kSniffSet, 0);
        return false;
    }
    for (const auto& kv : {std::make_pair(ActorWord::X, kSniffX), std::make_pair(ActorWord::Y, kSniffY)}) {
        const auto& word = kv.first;
        const auto& point = kv.second;
        const std::uint16_t gap = abs16(u16(vm.r16(kDog + w(word)) - vm.r16(point)));
        carry = gap >= kPointReach;
        if (!cmp_negative(gap, kPointReach)) {
            vm.w16(kSniffSet, 0);
            return false;
        }
    }
    const std::uint16_t behaviour = vm.r16(kDog + w(ActorWord::Behaviour));
    carry = behaviour >= kDogToSniff;
    return behaviour == kDogToSniff;
}

// $8FDCD3: eine Zelle höchstens 8 Zellen waagerecht und senkrecht vom Hund; taugt sie, wird sie der Punkt.
void pick_point(Vm& vm, const CollisionGrid& map, std::uint16_t roll, bool carry) {
    const std::uint16_t cell = vm.r16(kDog + w(ActorWord::CellPos));
    // 8-Bit-Additionen mit den Überträgen des Zugs, von LSR und der ersten Addition.
    const auto offset = [](unsigned at, unsigned add, bool c) {
        const unsigned sum = at + add + (c ? 1u : 0u);
        return (sum & 0xFF) + 0xF8 + (sum > 0xFF ? 1u : 0u);
    };
    const unsigned first = offset(cell & 0xFF, roll & 0x0F, carry);
    const unsigned x = first & 0xFF;
    if (x >= static_cast<unsigned>(map.width & 0xFF)) return;
    const unsigned high = (roll >> 8) & 0x1F;
    const unsigned y = offset(cell >> 8, high >> 1, (high & 1) != 0) & 0xFF;
    if (y >= static_cast<unsigned>(map.height & 0xFF)) return;
    const unsigned index = y * (map.width & 0xFF) + x;
    const std::uint16_t attr = map.attribute(static_cast<int>(index));
    if (!sniffable(attr)) return;
    const std::uint16_t px = u16(x * 16 + 8), py = u16(y * 16 + 8);
    vm.w16(kSniffCell, u16(index * 2));
    vm.w16(kSniffX, px);
    vm.w16(kSniffY, py);
    // Das Original liest die Ebene hier an dem Punkt, der noch in DP $46/$48 steht; die Engine nimmt die des Punkts.
    vm.w16(kSniffLevel, cell_level(attr));
    vm.w16(kSniffSet, 1);
}

}  // namespace

bool ActorEngine::lag_carry(Vm& vm, int frames) {
    // $8FDBFD: Durchläufe ohne und mit Verzug zählen; der Übertrag der letzten Prüfung geht in den Zufallszug
    // $8FDCCF ($8FDC7A). Beim dritten Durchlauf mit Verzug in Folge setzt das Spiel die Grenze $1078 auf die Zahl
    // der aktiven Figuren, sobald es mindestens fünf sind (in der Titelszene Pass $4D0, Bild 1750).
    bool carry = false;
    if (frames == 1) {
        vm.w16(kLagPasses, 0);
        vm.w16(kSmoothPasses, u16(vm.r16(kSmoothPasses) + 1));
        if (vm.r16(kSmoothPasses) >= 0x0708) {
            carry = vm.r16(kActiveLimit) >= 6;
            if (!carry) vm.w16(kActiveLimit, u16(vm.r16(kActiveLimit) + 1));
        }
    } else {
        vm.w16(kLagPasses, u16(vm.r16(kLagPasses) + 1));
        if (vm.r16(kLagPasses) >= 3) {
            vm.w16(kSmoothPasses, 0);
            vm.w16(kLagPasses, 0);
            const std::uint16_t active = vm.r16(kActiveCount);
            carry = active >= vm.r16(kActiveLimit) || active >= 5;
            if (active < vm.r16(kActiveLimit) && active >= 5) vm.w16(kActiveLimit, active);
        }
    }
    return carry;
}

bool ActorEngine::spawner_ring(Vm& vm) {
    // $8FDD65: je Durchlauf zehn der 60 Plätze ab $5DC3, Zeiger $0EC0; am Ende der Liste merkt sich $6183 die Zahl der
    // Durchläufe einer Runde. Der Übertrag am Ende ist der des letzten Vergleichs mit dem Listenende. Belegte Plätze
    // (Gegner, die nachwachsen) sind nicht nachgebaut.
    constexpr std::uint16_t kEnd = kListBFirst + kListBCount * kListBSize;
    vm.w16(kListBCountB, u16(vm.r16(kListBCountB) + 1));
    std::uint16_t at = vm.r16(kListBRingA);
    if (at < kListBFirst || at >= kEnd) return false;  // Liste nie angelegt
    bool wrapped = false;
    for (int i = 0; i < kSpawnersPerPass; ++i) {
        at = u16(at + kListBSize);
        wrapped = at >= kEnd;
        if (wrapped) {
            vm.w16(kListBCountA, vm.r16(kListBCountB));
            vm.w16(kListBCountB, 0);
            at = kListBFirst;
        }
        if (vm.r16(at + kSpawnerActive) != 0) pass_.note("Brutplatz belegt ($8FDD8D)");
    }
    vm.w16(kListBRingA, at);
    return wrapped;
}

void ActorEngine::timer_random(Vm& vm) {
    // $8FDBDE: Zeitgeber $0E9A; läuft er ab, zwei Züge für seine neue Dauer und $0E98 (Bedeutung offen). Beide
    // Additionen nehmen den Übertrag ihres Zugs mit; in den ersten geht der Übertrag aus dem Ring davor.
    bool carry = spawner_ring(vm);
    const std::uint16_t left = u16(vm.r16(kTimerWait) - 1);
    vm.w16(kTimerWait, left);
    if (!negative16(left)) return;
    const std::uint16_t first = script::random_step(vm.mem, carry);
    vm.w16(kTimerWait, u16((first & 0x00FF) + 0x003C + (carry ? 1 : 0)));
    carry = false;
    const std::uint16_t second = script::random_step(vm.mem, carry);
    vm.w16(kTimerValue, u16((second & 0x01F0) + 0x0100 + (carry ? 1 : 0)));
}

void ActorEngine::sniff_random(Vm& vm, int frames) {
    bool carry = lag_carry(vm, frames);
    const CollisionGrid map = grid ? grid() : CollisionGrid{};
    if (on_the_way(vm, map, carry)) return;
    const std::uint16_t roll = script::random_step(vm.mem, carry);  // $8FDCCF
    pick_point(vm, map, roll, carry);
}

void ActorEngine::pass_random(Vm& vm, int frames) {
    sniff_random(vm, frames);
    sight_ring(vm);
}

// $8FDC4F-$8FDC76: je Durchlauf sechs Nebenfiguren ab dem Zeiger $0EBE auf Sicht prüfen ($8FC3A4).
void ActorEngine::sight_ring(Vm& vm) {
    std::uint16_t e = vm.r16(kSightCursor);
    if (e < kNpcFirst || e >= kBoy) return;  // Liste nie angelegt
    for (int i = 0; i < kSightsPerPass; ++i) {
        if (vm.r16(e + w(ActorWord::State)) & (kListActive | kListWaiting)) check_sight(vm, e);
        e = u16(e + kNpcSize);
        if (e >= kBoy) e = kNpcFirst;
    }
    vm.w16(kSightCursor, e);
}

// $8FC3A4: eine wartende Figur kommt in den Ausschnitt in die Zeichenkette (eine tote ohne Halter wird frei); eine
// aktive geht, wenn die Grenze $1078 erreicht ist und sie weiter als 48 Pixel außerhalb steht, zurück in die wartende
// Liste.
void ActorEngine::check_sight(Vm& vm, std::uint16_t e) {
    const std::uint16_t state = vm.r16(e + w(ActorWord::State));
    const std::uint16_t hp = vm.r16(e + w(ActorWord::Hp));
    if (!(state & kListActive)) {
        if (hp != 0) return show(vm, e);
        if (vm.r16(e + w(ActorWord::Refs)) == 0) free_npc(vm, e);
        return;
    }
    if ((state & kStayActive) || hp == 0 || vm.r16(kActiveCount) < vm.r16(kActiveLimit)) return;
    if (!negative16(vm.r16(e + w(ActorWord::Attached2)))) return;
    const auto inside = [](std::uint16_t d) { return !cmp_negative(d, 0xFFD0) && cmp_negative(d, 0x0130); };
    if (inside(u16(vm.r16(e + w(ActorWord::X)) - vm.r16(script::kScrollX))) &&
        inside(u16(vm.r16(e + w(ActorWord::Y)) - vm.r16(script::kScrollY))))
        return;
    if (vm.r16(e + w(ActorWord::Field8C)) != 0) return pass_.note("Figur mit +$8C außer Sicht ($8FDEEB)");
    deactivate(vm, e);
}

}  // namespace evermore
