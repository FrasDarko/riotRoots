#include "arena/levelArena.hpp"

#include "arena/outline.hpp"
#include "prkos/motion/platformer/step.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

namespace seedAndSprocket::arena {
namespace {
constexpr int cellsPerUnit = 2;
constexpr double cellsPerMetre = cellsPerUnit * play::unitsPerMetre;
/// How far from the start of a walkable line she starts, metres: not on the very edge of a cliff.
constexpr double walkInsetM = 1;
/// How far beside the batter the Crawler stands, metres, and how far apart further characters are.
constexpr double crawlerOffsetM = 3;
constexpr double spacingM = 1.5;

} // namespace

prkos::Bounds levelExtent(const prkos::LevelDocument& document,
                          std::span<const prkos::buildings::Building> built) {
    constexpr double inf = std::numeric_limits<double>::infinity();
    prkos::Bounds box{inf, -inf, inf, -inf};
    const auto include = [&](const prkos::Bounds& b) {
        box = {std::min(box.left, b.left), std::max(box.right, b.right), std::min(box.top, b.top),
               std::max(box.bottom, b.bottom)};
    };
    const auto content = document.contentBounds();
    if (content) {
        include(*content);
    }
    if (document.terrain) {
        include(prkos::terrainExtent(*document.terrain, content));
    }
    for (const auto& building : built) {
        auto reach = building.bounds;
        reach.top -= prkos::terrainHeadroomM; // room to stand and jump on its roof
        include(reach);
    }
    return box.left <= box.right ? box : prkos::Bounds{-8, 8, -5, 5};
}

namespace {
const prkos::Bounds& checked(const prkos::Bounds& b) {
    if (!(b.right > b.left && b.bottom > b.top) || !std::isfinite(b.left) || !std::isfinite(b.right) ||
        !std::isfinite(b.top) || !std::isfinite(b.bottom)) {
        throw std::invalid_argument("LevelArena: the rectangle must have a size");
    }
    return b;
}
} // namespace

LevelArena::LevelArena(const prkos::BuiltGround& ground, const prkos::Bounds& boundsM,
                       const StartOptions& start)
    : origin_{checked(boundsM).left, boundsM.top},
      columns_(std::max(1, static_cast<int>(std::lround((boundsM.right - boundsM.left) * cellsPerMetre)))),
      rows_(std::max(1, static_cast<int>(std::lround((boundsM.bottom - boundsM.top) * cellsPerMetre)))),
      bits_((static_cast<std::size_t>(columns_) * static_cast<std::size_t>(rows_) + 7) / 8, 0),
      arena_{prkos::collision::SolidQuery(*this),
             (boundsM.right - boundsM.left) * play::unitsPerMetre,
             (boundsM.bottom - boundsM.top) * play::unitsPerMetre,
             cellsPerUnit,
             {}} {
    const auto began = std::chrono::steady_clock::now();
    fill(ground);
    buildMs_ = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count();
    chooseSpawns(ground, start);
}

void LevelArena::fill(const prkos::BuiltGround& ground) {
    // The rock, its outline made plain: each region with its holes, even-odd, so that a hole is empty
    // whichever way it winds.
    std::vector<const prkos::Ring*> rings;
    std::vector<prkos::Ring> plain;
    for (const auto& region : ground.rock) {
        if (!region || region->exterior.size() < 3) {
            continue;
        }
        plain.assign({playOutline(region->exterior, Encloses::Rock)});
        for (const prkos::Ring& hole : region->holes) {
            plain.push_back(playOutline(hole, Encloses::Air));
        }
        rings.clear();
        for (const prkos::Ring& ring : plain) {
            rings.push_back(&ring);
        }
        paint(rings, Rule::EvenOdd, true);
    }
    // Less what the buildings take of it; then the buildings' own solid, whatever lies there.
    rings.clear();
    for (const prkos::Ring& ring : ground.taken) {
        rings.push_back(&ring);
    }
    paint(rings, Rule::NonZero, false);
    for (const auto& structure : ground.structures) {
        rings.clear();
        for (const prkos::Ring& ring : structure) {
            rings.push_back(&ring);
        }
        paint(rings, Rule::NonZero, true);
    }
}

void LevelArena::paint(std::span<const prkos::Ring* const> rings, Rule rule, bool solid) {
    double top = std::numeric_limits<double>::infinity(), bottom = -top, left = top, right = -top;
    for (const prkos::Ring* ring : rings) {
        for (const prkos::WorldPoint p : *ring) {
            top = std::min(top, p.y);
            bottom = std::max(bottom, p.y);
            left = std::min(left, p.x);
            right = std::max(right, p.x);
        }
    }
    if (!(top <= bottom)) {
        return;
    }
    // Rows whose centre line can meet the rings.
    const int firstRow = std::max(0, static_cast<int>(std::floor((top - origin_.y) * cellsPerMetre)));
    const int lastRow =
        std::min(rows_ - 1, static_cast<int>(std::ceil((bottom - origin_.y) * cellsPerMetre)));
    const int firstColumn = static_cast<int>(std::floor((left - origin_.x) * cellsPerMetre)) - 1;
    const int lastColumn = static_cast<int>(std::ceil((right - origin_.x) * cellsPerMetre)) + 1;
    struct Crossing {
        double x;
        int winding; ///< +1 where the edge runs down the screen, -1 up.
    };
    std::vector<Crossing> crossings;
    for (int row = firstRow; row <= lastRow; ++row) {
        const double y = origin_.y + (row + 0.5) / cellsPerMetre;
        crossings.clear();
        for (const prkos::Ring* ring : rings) {
            for (std::size_t i = 0; i < ring->size(); ++i) {
                const prkos::WorldPoint a = (*ring)[i];
                const prkos::WorldPoint b = (*ring)[(i + 1) % ring->size()];
                // Half-open in y: a vertex on the line belongs to one of its two edges only.
                if ((a.y <= y) != (b.y <= y)) {
                    crossings.push_back({a.x + (y - a.y) * (b.x - a.x) / (b.y - a.y), b.y > a.y ? 1 : -1});
                }
            }
        }
        std::sort(crossings.begin(), crossings.end(),
                  [](const Crossing& p, const Crossing& q) { return p.x < q.x; });
        const std::size_t rowStart = static_cast<std::size_t>(row) * static_cast<std::size_t>(columns_);
        int winding = 0;
        for (std::size_t i = 0; i + 1 < crossings.size(); ++i) {
            winding += rule == Rule::EvenOdd ? 1 : crossings[i].winding;
            if (rule == Rule::EvenOdd ? (winding & 1) == 0 : winding == 0) {
                continue;
            }
            // Cells whose centre lies in [x0, x1).
            const int from =
                std::max({0, firstColumn,
                          static_cast<int>(std::ceil((crossings[i].x - origin_.x) * cellsPerMetre - 0.5))});
            const int to = std::min(
                {columns_ - 1, lastColumn,
                 static_cast<int>(std::ceil((crossings[i + 1].x - origin_.x) * cellsPerMetre - 0.5)) - 1});
            for (int column = from; column <= to; ++column) {
                const std::size_t cell = rowStart + static_cast<std::size_t>(column);
                const auto bit = static_cast<std::uint8_t>(1u << (cell & 7));
                bits_[cell >> 3] =
                    static_cast<std::uint8_t>(solid ? bits_[cell >> 3] | bit : bits_[cell >> 3] & ~bit);
            }
        }
    }
}

bool LevelArena::solid(double x, double y) const {
    // (written so that a coordinate that is not a number falls outside as well)
    if (!(x >= 0 && x < arena_.width)) {
        return true; // a wall left and right of the arena
    }
    if (!(y >= 0 && y < arena_.height)) {
        return false; // open sky above, an open pit below
    }
    const int row = std::min(rows_ - 1, static_cast<int>(std::floor(y * cellsPerUnit)));
    const int column = std::min(columns_ - 1, static_cast<int>(std::floor(x * cellsPerUnit)));
    const std::size_t cell =
        static_cast<std::size_t>(row) * static_cast<std::size_t>(columns_) + static_cast<std::size_t>(column);
    return (bits_[cell >> 3] >> (cell & 7)) & 1u;
}

std::optional<double> LevelArena::dropOnto(double x, double fromY, double liftUnits) const {
    constexpr double step = 1.0 / cellsPerUnit;
    double y = std::clamp(fromY, 0.0, arena_.height - step);
    for (double lifted = 0; solid(x, y); lifted += step) {
        if (lifted > liftUnits || y <= 0) {
            return std::nullopt;
        }
        y -= step;
    }
    while (y < arena_.height) {
        if (solid(x, y + step)) {
            return y + step;
        }
        y += step;
    }
    return std::nullopt;
}

std::optional<prkos::math::Vec2> LevelArena::spawnAt(prkos::WorldPoint pointM,
                                                     prkos::math::Vec2 boxUnits) const {
    constexpr double step = 2; // 8 cm
    constexpr int reach = 50;  // steps: 4 m
    const double half = boxUnits.x / 2;
    const auto room = [&](prkos::math::Vec2 at) {
        return at.x >= half && at.x <= arena_.width - half && at.y > boxUnits.y && at.y < arena_.height &&
               !prkos::platformer::boxHits(arena_.solid, at, boxUnits.x, boxUnits.y);
    };
    const auto nearestRoom = [&](prkos::math::Vec2 wanted) {
        std::optional<prkos::math::Vec2> found;
        int nearest = reach * reach + 1; // steps, squared
        for (int row = -reach; row <= reach; ++row) {
            for (int column = -reach; column <= reach; ++column) {
                const int distance = row * row + column * column;
                const prkos::math::Vec2 at{wanted.x + step * column, wanted.y + step * row};
                if (distance < nearest && room(at)) {
                    nearest = distance;
                    found = at;
                }
            }
        }
        return found;
    };
    const prkos::math::Vec2 wanted = toUnits(pointM);
    auto found = nearestRoom(wanted);
    if (!found) {
        if (const auto above = dropOnto(wanted.x, wanted.y, arena_.height)) {
            found = nearestRoom({wanted.x, *above - 1});
        }
    }
    if (!found) {
        return std::nullopt;
    }
    for (const double x : {found->x, found->x - half, found->x + half - 0.5}) {
        if (dropOnto(x, found->y - 1)) {
            return found;
        }
    }
    return std::nullopt;
}

void LevelArena::chooseSpawns(const prkos::BuiltGround& ground, const StartOptions& start) {
    // A batter's spawn is the bottom centre of her box, one unit above the floor (the courses' FLOOR - 1).
    const auto standing = [](double floorY) { return floorY - 1; };
    prkos::math::Vec2 first{arena_.width / 2, 0};
    bool found = false;
    if (start.spawnM) {
        first = toUnits(*start.spawnM);
        found = true;
    } else if (!ground.walks.empty() && ground.walks.front().points.size() >= 2) {
        const prkos::Ring& line = ground.walks.front().points;
        // Along the line, `walkInsetM` from its start (or the middle of a shorter line).
        const double inset = std::min(walkInsetM, std::abs(line.back().x - line.front().x) / 2);
        const double x = line.front().x + inset;
        double y = line.front().y;
        for (std::size_t i = 0; i + 1 < line.size(); ++i) {
            if (x >= line[i].x && x <= line[i + 1].x && line[i + 1].x > line[i].x) {
                y = line[i].y + (line[i + 1].y - line[i].y) * (x - line[i].x) / (line[i + 1].x - line[i].x);
                break;
            }
        }
        first = toUnits({x, y});
        found = true;
    }
    // Dropped from a little above the point, so a point on the surface itself finds that surface; the
    // centre top of the rectangle is dropped from the top.
    const double above = found ? 2.0 : 0.0;
    const auto floor = dropOnto(first.x, first.y - above);
    first.y = standing(floor ? *floor : arena_.height / 2);

    // The same ground: its surface within three metres of hers (a slope falls that much in four), and room to
    // stand.
    const auto beside = [&](double offsetM) -> std::optional<prkos::math::Vec2> {
        const double x = first.x + offsetM * play::unitsPerMetre;
        const auto top = dropOnto(x, first.y - 2, 1);
        if (top && std::abs(*top - (first.y + 1)) <= 3 * play::unitsPerMetre) {
            return prkos::math::Vec2{x, standing(*top)};
        }
        return std::nullopt;
    };
    // Where there is no such ground at all, a little to the side of her.
    const prkos::math::Vec2 crowded{first.x + 0.2 * play::unitsPerMetre, first.y};
    arena_.spawns.batters.clear();
    arena_.spawns.crawlers.clear();
    arena_.spawns.seeds.clear();
    for (int i = 0; i < std::max(1, start.batters); ++i) {
        const double offset = spacingM * i;
        arena_.spawns.batters.push_back(i == 0 ? first
                                               : beside(-offset).value_or(beside(offset).value_or(crowded)));
    }
    for (int i = 0; i < std::max(1, start.crawlers); ++i) {
        // To the right of the batter, or to the left where the ground there is not the same ground.
        const double offset = crawlerOffsetM + spacingM * i;
        arena_.spawns.crawlers.push_back(beside(offset).value_or(beside(-offset).value_or(crowded)));
    }
}

} // namespace seedAndSprocket::arena
