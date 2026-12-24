// Ein Durchlauf der Flugschleife $80C284 mit Art 4 (scene/flight.h), in ihrer Reihenfolge: Lage und Höhe, Kurs, Ton,
// Helligkeit, Fortschritt, Drehung der Karte, Schaukeln, Farbzyklen, Jet. Ein Wechsel der Reihenfolge verschiebt das
// Bild: Drehung und Maßstab der Karte hinken einen Durchlauf nach.
#include "scene/flight.h"
#include "re/optional.h"

namespace evermore {
namespace {

constexpr int kPathEnd = 0x100;  // $0E74 = $200 beendet den Flug ($80C507)
// Kurs je Durchlauf: zweimal und einmal $147A = $100 ($80C51C, $80C52C).
constexpr std::uint16_t kTurn = 0x300;
// Bit des Bildzählers, bei dem der Weg stehen bleibt ($80C559: Art & $0100).
constexpr std::uint16_t kRestBit = 0x0004;
constexpr std::uint16_t kQuarter = 0x40;  // ein Viertelkreis
constexpr std::uint16_t kScrollMask = 0x3FF, kMapMask = 0x7FF;
// Eine Farbe der Radaranzeige, die beim Aufbau nach dem Bildzähler blinkt ($80D81F).
constexpr std::size_t kRadarColor = 0xC1;
// Farbzyklen des Flugs ($80C075-$80C0AF -> $90D532): erste Farbe, Takte je Schritt, Länge 3.
struct Cycle {
    std::uint8_t first;
    std::int8_t speed;
};
constexpr std::array<Cycle, 3> kCycles = {{{0x6D, 8}, {0x68, 10}, {0x65, 15}}};
constexpr std::uint8_t kCycleLength = 3;
// Die zwei Teile des Jets: Aktion ($C4:5A76, $C4:5A7E) und Platz im WRAM ($80C737-$80C747, $80C831).
constexpr std::array<std::uint16_t, Flight::kJetParts> kJetActions = {0x5A76, 0x5A7E};
constexpr std::array<std::uint16_t, Flight::kJetParts> kJetObjects = {0x681D, 0x682D};

std::uint16_t radar_color(std::uint16_t nmi_count) {
    int v = nmi_count & 0x3F;
    if (v & 0x20) v ^= 0x3F;
    return wrap16(v << 5 | v);
}

// $80C40A: Musiklautstärke blendet am Anfang und am Ende des Wegs.
std::uint16_t music_volume(int low) {
    if (low >= 0x0F && low < 0xF0) return 0xFF;
    const int nibble = (low < 0x0F ? low : low ^ 0xFF) & 0x0F;
    return wrap16(nibble * 0x11);
}

// $80D919: Betrag mal Maßstab, Bits 8 bis 23, mit dem Vorzeichen des Tabellenwerts.
std::int16_t scaled(std::int16_t value, std::uint16_t zoom) {
    const std::uint32_t magnitude = abs16(static_cast<std::uint16_t>(value));
    const std::uint16_t part = wrap16(static_cast<int>((magnitude * zoom) >> 8));
    return static_cast<std::int16_t>(value < 0 ? wrap16(-part) : part);
}

}  // namespace

Flight::Flight(const FlightData& data, Bytes rom, const FlightPath& path, std::uint16_t nmi_count)
    : data_(&data), rom_(rom), path_(path), heading_(path.heading), palette_(data.colors) {
    palette_[kRadarColor] = radar_color(nmi_count);
    colors_ = palette_;
    for (const Cycle& c : kCycles) register_cycle(cycles_, c.first, c.speed, kCycleLength);
    // Der Aufbau ($80C1F7) rechnet die Karte einmal ohne Maßstab und stellt Drehung und Maßstab für den ersten
    // Durchlauf: Kurs vom Anfang, Höhe $7F.
    angle_ = static_cast<std::uint8_t>(((heading_ + 0x80) >> 8) - kQuarter);
    zoom_ = data.zoom[static_cast<std::size_t>(height_)];
    for (std::size_t i = 0; i < jet_.size(); ++i) jet_[i].start_script(action_script(rom_, kJetActions[i]));  // $9080CE
    tick_jet();
}

re::optional<FlightSounds> Flight::step(std::uint16_t nmi_count) {
    if (progress_ >= kPathEnd) return re::nullopt;
    place();
    // $80C3E2: Höhe als Parabel über dem Weg.
    int parabola = progress_ >> 1;
    if (parabola != 0) --parabola;
    height_ = ((2 * parabola * parabola) >> 8) & 0x7F;
    heading_ = wrap16(heading_ - kTurn);
    const auto direction = static_cast<std::uint8_t>((heading_ + 0x80) >> 8);  // $BB
    const FlightSounds sounds{music_volume(progress_ & 0xFF), wrap16((0x96 - height_) * 4)};
    fade(parabola);
    if (!(nmi_count & kRestBit)) ++progress_;
    turn_map();
    sway_map(direction);
    angle_ = static_cast<std::uint8_t>(direction - kQuarter);  // $80DF33
    zoom_ = data_->zoom[static_cast<std::size_t>(height_)];
    tick_cycles(cycles_, palette_, colors_);
    tick_jet();
    return sounds;
}

void Flight::place() {
    // $80C35E: gerade Linie vom Anfang zum Ende in 256 Schritten.
    const auto at = [this](int from, int to) {
        const int sum = progress_ == 0 ? from * 256 : progress_ * to + (256 - progress_) * from;
        return wrap16(((sum >> 4) + 8) & kMapMask);
    };
    x_ = at(path_.from_x, path_.to_x);
    y_ = at(path_.from_y, path_.to_y);
}

void Flight::fade(int parabola) {
    // $80C450: Helligkeit aus dem Weg, dann ein Schritt auf ein Ziel zu ($80DF05). Das Ziel ist das obere Ende der
    // Parabel; am Anfang und am Ende hat $80C40A den Wert mit einem Halbbyte überschrieben, das Ziel ist dann 0.
    const int low = progress_ & 0xFF;
    int level = 0x0F;
    if (low < 0x1F)
        level = (low >> 1) & 0x0F;
    else if (low >= 0xE0)
        level = ((low ^ 0xFF) >> 1) & 0x0F;
    const int target = low >= 0x0F && low < 0xF0 ? parabola >> 5 : 0;
    if (level < target)
        ++level;
    else if (level > target)
        --level;
    brightness_ = static_cast<std::uint8_t>(level);
}

void Flight::turn_map() {
    view_.a = scaled(data_->sine[static_cast<std::size_t>(angle_) + kQuarter], zoom_);
    view_.b = scaled(data_->sine[angle_], zoom_);
}

void Flight::sway_map(std::uint8_t direction) {
    // $80DC22: die Lage wandert in halben Pixeln; die ungeraden Hälften gleicht ein Versatz in Flugrichtung aus, der
    // mit der Höhe kleiner wird. Beide Koordinaten ungerade: 11/8 so weit und um ein Achtel gedreht.
    const bool odd_x = x_ & 1, odd_y = y_ & 1;
    std::uint8_t angle = direction;
    if (odd_x) angle = static_cast<std::uint8_t>(direction - (odd_y ? 0x20 : kQuarter));
    const bool diagonal = odd_x && odd_y;
    const int divisor = data_->divisor[static_cast<std::size_t>(height_)];
    const auto offset = [&](std::uint8_t index) -> std::uint16_t {
        if ((!odd_x && !odd_y) || divisor == 0) return 0;
        auto v = static_cast<std::uint16_t>(data_->sine[index]);
        if (diagonal) {
            v = wrap16(wrap16(v * 11) >> 3);
            if (v & 0x1000) v |= 0xE000;
        }
        const std::uint16_t part = wrap16(abs16(v) / divisor);
        return negative16(v) ? wrap16(-part) : part;
    };
    const std::uint16_t dx = offset(static_cast<std::uint8_t>(angle - kQuarter));
    const std::uint16_t dy = offset(angle);
    view_.center_x = wrap16((x_ >> 1) + 0x80);
    view_.center_y = wrap16((y_ >> 1) + 0xE0);
    view_.scroll_x = wrap16(((x_ >> 1) - dx) & kScrollMask);
    view_.scroll_y = wrap16(((y_ >> 1) + 0x80 + dy) & kScrollMask);
}

void Flight::tick_jet() {
    // Die Skripte des Jets setzen nur Bilder und Wartezeiten; ein Takt ohne Nachbau ließe das Bild stehen.
    for (std::size_t i = 0; i < jet_.size(); ++i) anim_tick(rom_, jet_[i], kJetObjects[i]);
}

}  // namespace evermore
