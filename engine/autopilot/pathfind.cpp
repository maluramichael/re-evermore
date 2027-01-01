#include "autopilot/pathfind.h"

#include <algorithm>
#include <cstdlib>
#include <deque>
#include <utility>

namespace evermore::autopilot {
namespace {

constexpr int kNoParent = -1;
constexpr int kDirections = 4;
constexpr int kDx[kDirections] = {1, 0, -1, 0}, kDy[kDirections] = {0, 1, 0, -1};

// Lattice points (i, j) lie at from + (i, j) * step; the area covers indices i0 .. i0 + cols - 1.
struct Lattice {
    Point from;
    int step = 1;
    int i0 = 0, j0 = 0, cols = 0, rows = 0;

    // Smallest index whose point is not below min.
    static int first(int min, int origin, int step) {
        const int d = min - origin;
        return d >= 0 ? (d + step - 1) / step : -((-d) / step);
    }
    static int last(int max, int origin, int step) {  // largest index with point < max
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

// Whether the stretch between two points is free, checked in steps of step and at the end.
struct Walker {
    const Free& free;
    int step = 1;

    // Straight line a to b (same x or same y).
    bool straight(Point a, Point b) const {
        const int dx = (b.x > a.x) - (b.x < a.x), dy = (b.y > a.y) - (b.y < a.y);
        const int length = std::abs(b.x - a.x) + std::abs(b.y - a.y);
        for (int at = step; at - step < length; at += step) {
            const int s = std::min(at, length);
            if (!free(a.x + dx * s, a.y + dy * s)) return false;
        }
        return true;
    }

    // The corner over which to get from a to b with at most one bend (none if a and b are on one line).
    std::optional<Point> bend(Point a, Point b) const {
        for (const Point c : {Point{b.x, a.y}, Point{a.x, b.y}})
            if (straight(a, c) && straight(c, b)) return c;
        return std::nullopt;
    }
};

// The lattice points from the start (excluded, it has no predecessor) to the cell goal.
std::vector<Point> trail(const Lattice& lat, const std::vector<int>& parent, int goal) {
    std::vector<Point> nodes;
    for (int at = goal; parent[static_cast<std::size_t>(at)] != kNoParent; at = parent[static_cast<std::size_t>(at)])
        nodes.push_back(lat.point(lat.i0 + at % lat.cols, lat.j0 + at / lat.cols));
    std::reverse(nodes.begin(), nodes.end());
    return nodes;
}

// A hut door is a slot one or two pixels wide that the lattice can miss: without a way on the lattice,
// a free way with one corner from this near to the goal counts too, checked pixel by pixel.
constexpr int kDoorSteps = 3;

// Shortened to few corners: from every anchor the farthest point reachable with a single corner.
std::vector<Point> corners(const std::vector<Point>& nodes, Point from, Point to, const Walker& walker) {
    std::vector<Point> out;
    Point anchor = from;
    for (std::size_t next = 0; next < nodes.size();) {
        std::size_t k = nodes.size() - 1;
        std::optional<Point> corner;
        while (k > next && !(corner = walker.bend(anchor, nodes[k]))) --k;
        // A single lattice step is free, otherwise the search would not have made it.
        if (corner && *corner != anchor && *corner != nodes[k]) out.push_back(*corner);
        anchor = nodes[k];
        next = k + 1;
        if (next < nodes.size()) out.push_back(anchor);
    }
    if (out.empty() || out.back() != to) out.push_back(to);
    return out;
}

bool within(Point a, Point b, int distance) {
    return std::abs(a.x - b.x) < distance && std::abs(a.y - b.y) < distance;
}

// The way to the goal through a door: the lattice point in front of it and the corner between the two.
struct DoorWay {
    int cell = 0;
    Point before, corner;
};

std::vector<Point> through_door(std::vector<Point> path, const DoorWay& door, Point to) {
    if (door.corner != door.before && door.corner != to) path.push_back(door.corner);
    path.push_back(to);
    return path;
}

}  // namespace

std::optional<std::vector<Point>> find_path(const std::function<bool(int x, int y)>& free, Point from, Point to,
                                            const Raster& raster) {
    const int step = raster.step;
    if (step <= 0) return std::nullopt;
    if (from == to) return std::vector<Point>{};
    const Lattice lat(from, raster);
    if (!lat.inside(0, 0)) return std::nullopt;
    std::vector<int> parent(static_cast<std::size_t>(lat.cols) * static_cast<std::size_t>(lat.rows), -2);
    const int start = lat.index(0, 0);
    parent[static_cast<std::size_t>(start)] = kNoParent;
    std::deque<std::pair<int, int>> open{{0, 0}};
    std::optional<DoorWay> door;
    while (!open.empty()) {
        const auto [i, j] = open.front();
        open.pop_front();
        const Point here = lat.point(i, j);
        if (within(here, to, step)) return corners(trail(lat, parent, lat.index(i, j)), from, to, {free, step});
        if (!door && within(here, to, kDoorSteps * step))
            if (const auto corner = Walker{free, 1}.bend(here, to)) door = DoorWay{lat.index(i, j), here, *corner};
        for (int d = 0; d < kDirections; ++d) {
            const int ni = i + kDx[d], nj = j + kDy[d];
            if (!lat.inside(ni, nj) || parent[static_cast<std::size_t>(lat.index(ni, nj))] != -2) continue;
            const Point p = lat.point(ni, nj);
            if (!free(p.x, p.y)) continue;
            parent[static_cast<std::size_t>(lat.index(ni, nj))] = lat.index(i, j);
            open.emplace_back(ni, nj);
        }
    }
    if (!door) return std::nullopt;
    std::vector<Point> path;
    if (door->before != from) path = corners(trail(lat, parent, door->cell), from, door->before, {free, step});
    return through_door(std::move(path), *door, to);
}

}  // namespace evermore::autopilot
