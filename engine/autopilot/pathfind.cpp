#include "autopilot/pathfind.h"
#include "re/optional.h"

#include <algorithm>
#include <cstdlib>
#include <deque>

namespace evermore {
namespace autopilot {
namespace {

constexpr int kNoParent = -1;
constexpr int kDirections = 4;
constexpr int kDx[kDirections] = {1, 0, -1, 0}, kDy[kDirections] = {0, 1, 0, -1};

// Rasterpunkte (i, j) liegen bei from + (i, j) * step; die Fläche deckt Indizes i0 .. i0 + cols - 1 ab.
struct Lattice {
    Point from;
    int step = 1;
    int i0 = 0, j0 = 0, cols = 0, rows = 0;

    // Kleinster Index, dessen Punkt nicht unter min liegt.
    static int first(int min, int origin, int step) {
        const int d = min - origin;
        return d >= 0 ? (d + step - 1) / step : -((-d) / step);
    }
    static int last(int max, int origin, int step) {  // größter Index mit Punkt < max
        const int d = max - 1 - origin;
        return d >= 0 ? d / step : -((-d + step - 1) / step);
    }
    Lattice(Point origin, const Raster& raster)
        : from(origin),
          step(raster.step),
          i0(first(raster.area.x_min, origin.x, raster.step)),
          j0(first(raster.area.y_min, origin.y, raster.step)),
          cols(std::max(0, last(raster.area.x_max, origin.x, raster.step) - i0 + 1)),
          rows(std::max(0, last(raster.area.y_max, origin.y, raster.step) - j0 + 1)) {}
    bool inside(int i, int j) const { return i >= i0 && i < i0 + cols && j >= j0 && j < j0 + rows; }
    int index(int i, int j) const { return (j - j0) * cols + (i - i0); }
    Point point(int i, int j) const { return {from.x + i * step, from.y + j * step}; }
};

using Free = std::function<bool(int x, int y)>;

// Was zwischen zwei Punkten frei ist, geprüft in Schritten von step und am Ende.
struct Walker {
    const Free& free;
    int step = 1;

    // Gerade Strecke a nach b (gleiche x oder gleiche y).
    bool straight(Point a, Point b) const {
        const int dx = (b.x > a.x) - (b.x < a.x), dy = (b.y > a.y) - (b.y < a.y);
        const int length = std::abs(b.x - a.x) + std::abs(b.y - a.y);
        for (int at = step; at - step < length; at += step) {
            const int s = std::min(at, length);
            if (!free(a.x + dx * s, a.y + dy * s)) return false;
        }
        return true;
    }

    // Die Ecke, über die es mit höchstens einem Knick (keinem, wenn a und b auf einer Linie liegen) von a nach b geht.
    re::optional<Point> bend(Point a, Point b) const {
        for (const Point c : {Point{b.x, a.y}, Point{a.x, b.y}})
            if (straight(a, c) && straight(c, b)) return c;
        return re::nullopt;
    }
};

// Die Rasterpunkte vom Start (ausschließlich, er hat keinen Vorgänger) bis zur Zelle goal.
std::vector<Point> trail(const Lattice& lat, const std::vector<int>& parent, int goal) {
    std::vector<Point> nodes;
    for (int at = goal; parent[static_cast<std::size_t>(at)] != kNoParent; at = parent[static_cast<std::size_t>(at)])
        nodes.push_back(lat.point(lat.i0 + at % lat.cols, lat.j0 + at / lat.cols));
    std::reverse(nodes.begin(), nodes.end());
    return nodes;
}

// Auf wenige Ecken gekürzt: von jedem Anker aus der fernste Punkt, der mit einer einzigen Ecke frei erreichbar ist.
std::vector<Point> corners(const std::vector<Point>& nodes, Point from, Point to, const Walker& walker) {
    std::vector<Point> out;
    Point anchor = from;
    for (std::size_t next = 0; next < nodes.size();) {
        std::size_t k = nodes.size() - 1;
        re::optional<Point> corner;
        while (k > next && !(corner = walker.bend(anchor, nodes[k]))) --k;
        // Ein einzelner Rasterschritt ist frei, sonst hätte die Suche ihn nicht gemacht.
        if (corner && *corner != anchor && *corner != nodes[k]) out.push_back(*corner);
        anchor = nodes[k];
        next = k + 1;
        if (next < nodes.size()) out.push_back(anchor);
    }
    if (out.empty() || out.back() != to) out.push_back(to);
    return out;
}

}  // namespace

re::optional<std::vector<Point>> find_path(const std::function<bool(int x, int y)>& free, Point from, Point to,
                                           const Raster& raster) {
    const int step = raster.step;
    if (step <= 0) return re::nullopt;
    if (from == to) return std::vector<Point>{};
    const Lattice lat(from, raster);
    if (!lat.inside(0, 0)) return re::nullopt;
    std::vector<int> parent(static_cast<std::size_t>(lat.cols) * static_cast<std::size_t>(lat.rows), -2);
    const int start = lat.index(0, 0);
    parent[static_cast<std::size_t>(start)] = kNoParent;
    std::deque<std::pair<int, int>> open{{0, 0}};
    while (!open.empty()) {
        const auto cell = open.front();
        const auto i = cell.first;
        const auto j = cell.second;
        open.pop_front();
        const Point here = lat.point(i, j);
        if (std::abs(here.x - to.x) < step && std::abs(here.y - to.y) < step)
            return corners(trail(lat, parent, lat.index(i, j)), from, to, {free, step});
        for (int d = 0; d < kDirections; ++d) {
            const int ni = i + kDx[d], nj = j + kDy[d];
            if (!lat.inside(ni, nj) || parent[static_cast<std::size_t>(lat.index(ni, nj))] != -2) continue;
            const Point p = lat.point(ni, nj);
            if (!free(p.x, p.y)) continue;
            parent[static_cast<std::size_t>(lat.index(ni, nj))] = lat.index(i, j);
            open.emplace_back(ni, nj);
        }
    }
    return re::nullopt;
}

}  // namespace autopilot
}  // namespace evermore
