#include "autopilot/pathfind.h"

#include <algorithm>
#include <cstdlib>
#include <deque>

namespace evermore::autopilot {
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
    Lattice(Point origin, int spacing, const Area& area) : from(origin), step(spacing) {
        i0 = first(area.x_min, origin.x, spacing);
        j0 = first(area.y_min, origin.y, spacing);
        cols = std::max(0, last(area.x_max, origin.x, spacing) - i0 + 1);
        rows = std::max(0, last(area.y_max, origin.y, spacing) - j0 + 1);
    }
    bool inside(int i, int j) const { return i >= i0 && i < i0 + cols && j >= j0 && j < j0 + rows; }
    int index(int i, int j) const { return (j - j0) * cols + (i - i0); }
    Point point(int i, int j) const { return {from.x + i * step, from.y + j * step}; }
};

using Free = std::function<bool(int x, int y)>;

// Gerade Strecke a nach b (gleiche x oder gleiche y), frei in Schritten von step und am Ende.
bool straight_free(const Free& free, Point a, Point b, int step) {
    const int dx = (b.x > a.x) - (b.x < a.x), dy = (b.y > a.y) - (b.y < a.y);
    const int length = std::abs(b.x - a.x) + std::abs(b.y - a.y);
    for (int at = step; at - step < length; at += step) {
        const int s = std::min(at, length);
        if (!free(a.x + dx * s, a.y + dy * s)) return false;
    }
    return true;
}

// Mit einer Ecke (oder ohne, wenn a und b auf einer Linie liegen) von a nach b? corner bekommt die Ecke.
bool bend_free(const Free& free, Point a, Point b, int step, Point& corner) {
    for (const Point c : {Point{b.x, a.y}, Point{a.x, b.y}}) {
        if (!straight_free(free, a, c, step) || !straight_free(free, c, b, step)) continue;
        corner = c;
        return true;
    }
    return false;
}

// Die Rasterpunkte von der Zelle goal rückwärts bis zum Start, dann auf wenige Ecken gekürzt: von jedem Anker aus der
// fernste Punkt, der mit einer einzigen Ecke frei erreichbar ist.
std::vector<Point> corners(const Lattice& lat, const std::vector<int>& parent, int goal, int start, Point to,
                           const Free& free) {
    std::vector<Point> nodes;
    for (int at = goal; at != start; at = parent[static_cast<std::size_t>(at)])
        nodes.push_back(lat.point(lat.i0 + at % lat.cols, lat.j0 + at / lat.cols));
    std::reverse(nodes.begin(), nodes.end());
    std::vector<Point> out;
    Point anchor = lat.from;
    std::size_t next = 0;
    while (next < nodes.size()) {
        for (std::size_t k = nodes.size(); k-- > next;) {
            Point corner;
            if (k != next && !bend_free(free, anchor, nodes[k], lat.step, corner)) continue;
            if (k == next) corner = nodes[k];  // ein Rasterschritt ist frei, sonst hätte die Suche ihn nicht gemacht
            if (corner != anchor && corner != nodes[k]) out.push_back(corner);
            anchor = nodes[k];
            next = k + 1;
            if (next < nodes.size()) out.push_back(anchor);
            break;
        }
    }
    if (out.empty() || out.back() != to) out.push_back(to);
    return out;
}

}  // namespace

std::optional<std::vector<Point>> find_path(const std::function<bool(int x, int y)>& free, Point from, Point to,
                                            int step, const Area& area) {
    if (step <= 0) return std::nullopt;
    if (from == to) return std::vector<Point>{};
    const Lattice lat(from, step, area);
    if (!lat.inside(0, 0)) return std::nullopt;
    std::vector<int> parent(static_cast<std::size_t>(lat.cols) * static_cast<std::size_t>(lat.rows), -2);
    const int start = lat.index(0, 0);
    parent[static_cast<std::size_t>(start)] = kNoParent;
    std::deque<std::pair<int, int>> open{{0, 0}};
    while (!open.empty()) {
        const auto [i, j] = open.front();
        open.pop_front();
        const Point here = lat.point(i, j);
        if (std::abs(here.x - to.x) < step && std::abs(here.y - to.y) < step)
            return corners(lat, parent, lat.index(i, j), start, to, free);
        for (int d = 0; d < kDirections; ++d) {
            const int ni = i + kDx[d], nj = j + kDy[d];
            if (!lat.inside(ni, nj) || parent[static_cast<std::size_t>(lat.index(ni, nj))] != -2) continue;
            const Point p = lat.point(ni, nj);
            if (!free(p.x, p.y)) continue;
            parent[static_cast<std::size_t>(lat.index(ni, nj))] = lat.index(i, j);
            open.emplace_back(ni, nj);
        }
    }
    return std::nullopt;
}

}  // namespace evermore::autopilot
