#pragma once
// Pathfinding of the autopilot: breadth-first search on a lattice whose points are answered by the question "can
// the figure stand here?" (in the game the shape check of movement, world/movement.h shape_free). The search knows
// neither map nor ROM, so it can be tested with an invented map.
#include <functional>
#include <optional>
#include <vector>

namespace evermore::autopilot {

struct Point {
    int x = 0, y = 0;
    bool operator==(const Point& o) const { return x == o.x && y == o.y; }
    bool operator!=(const Point& o) const { return !(*this == o); }
};

// Points with min <= v < max are valid, as MoveBounds.
struct Area {
    int x_min = 0, y_min = 0, x_max = 0, y_max = 0;
};

// Spacing of the lattice points and the area searched.
struct Raster {
    int step = 1;
    Area area;
};

// Way from from to to over the lattice that lies on from, in four directions. The goal counts as reached as soon
// as a free lattice point is less than step away on both axes (if none is, a little further away with a free way
// of one corner, for doors narrower than the lattice); the way then ends exactly at to. Returns only the corners
// of the way (without from), empty for from == to; no value if there is none.
std::optional<std::vector<Point>> find_path(const std::function<bool(int x, int y)>& free, Point from, Point to,
                                            const Raster& raster);

}  // namespace evermore::autopilot
