#pragma once
// Wegfindung des Autopiloten: Breitensuche auf einem Raster, dessen Punkte die Frage "steht die Figur hier frei?"
// beantwortet (im Spiel die Formprüfung der Bewegung, world/movement.h shape_free). Die Suche kennt weder Karte noch
// ROM, deshalb lässt sie sich mit einer erfundenen Karte prüfen.
#include <functional>
#include <optional>
#include <vector>

namespace evermore::autopilot {

struct Point {
    int x = 0, y = 0;
    bool operator==(const Point& o) const { return x == o.x && y == o.y; }
    bool operator!=(const Point& o) const { return !(*this == o); }
};

// Gültig sind Punkte mit min <= v < max, wie MoveBounds.
struct Area {
    int x_min = 0, y_min = 0, x_max = 0, y_max = 0;
};

// Abstand der Rasterpunkte und die Fläche, in der gesucht wird.
struct Raster {
    int step = 1;
    Area area;
};

// Weg von from zu to über das Raster, das auf from liegt, in vier Richtungen. Das Ziel gilt als erreicht, sobald ein
// freier Rasterpunkt auf beiden Achsen weniger als step davon entfernt ist (if none is, a little further away with a
// free way of one corner, for doors narrower than the lattice); der Weg endet dann genau auf to. Rückgabe: nur die
// Ecken des Wegs (ohne from), leer bei from == to; kein Wert, wenn keiner da ist.
std::optional<std::vector<Point>> find_path(const std::function<bool(int x, int y)>& free, Point from, Point to,
                                            const Raster& raster);

}  // namespace evermore::autopilot
