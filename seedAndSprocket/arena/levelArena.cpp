#include "arena/levelArena.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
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

namespace {
const prkos::Bounds& checked(const prkos::Bounds& b) {
    if (!(b.right > b.left && b.bottom > b.top) || !std::isfinite(b.left) || !std::isfinite(b.right) ||
        !std::isfinite(b.top) || !std::isfinite(b.bottom)) {
        throw std::invalid_argument("LevelArena: the rectangle must have a size");
    }
    return b;
}
} // namespace

LevelArena::LevelArena(const prkos::GroundSurvey& ground, const prkos::Bounds& boundsM,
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

void LevelArena::fill(const prkos::GroundSurvey& ground) {
    std::vector<double> crossings;
    for (const auto& [id, region] : ground.solids) {
        if (!region || region->exterior.size() < 3) {
            continue;
        }
        // Rows whose centre line can meet the region.
        const int firstRow =
            std::max(0, static_cast<int>(std::floor((region->bounds.top - origin_.y) * cellsPerMetre)));
        const int lastRow = std::min(
            rows_ - 1, static_cast<int>(std::ceil((region->bounds.bottom - origin_.y) * cellsPerMetre)));
        const int firstColumn =
            static_cast<int>(std::floor((region->bounds.left - origin_.x) * cellsPerMetre)) - 1;
        const int lastColumn =
            static_cast<int>(std::ceil((region->bounds.right - origin_.x) * cellsPerMetre)) + 1;
        for (int row = firstRow; row <= lastRow; ++row) {
            const double y = origin_.y + (row + 0.5) / cellsPerMetre;
            crossings.clear();
            // The exterior and every hole together: between an odd and the next even crossing it is
            // inside the region (even-odd), so a hole is empty whichever way it winds.
            const auto cross = [&](const prkos::Ring& ring) {
                for (std::size_t i = 0; i < ring.size(); ++i) {
                    const prkos::WorldPoint a = ring[i];
                    const prkos::WorldPoint b = ring[(i + 1) % ring.size()];
                    // Half-open in y: a vertex on the line belongs to one of its two edges only.
                    if ((a.y <= y) != (b.y <= y)) {
                        crossings.push_back(a.x + (y - a.y) * (b.x - a.x) / (b.y - a.y));
                    }
                }
            };
            cross(region->exterior);
            for (const prkos::Ring& hole : region->holes) {
                cross(hole);
            }
            std::sort(crossings.begin(), crossings.end());
            const std::size_t rowStart = static_cast<std::size_t>(row) * static_cast<std::size_t>(columns_);
            for (std::size_t i = 0; i + 1 < crossings.size(); i += 2) {
                // Cells whose centre lies in [x0, x1).
                const int from =
                    std::max({0, firstColumn,
                              static_cast<int>(std::ceil((crossings[i] - origin_.x) * cellsPerMetre - 0.5))});
                const int to = std::min(
                    {columns_ - 1, lastColumn,
                     static_cast<int>(std::ceil((crossings[i + 1] - origin_.x) * cellsPerMetre - 0.5)) - 1});
                for (int column = from; column <= to; ++column) {
                    const std::size_t cell = rowStart + static_cast<std::size_t>(column);
                    bits_[cell >> 3] = static_cast<std::uint8_t>(bits_[cell >> 3] | (1u << (cell & 7)));
                }
            }
        }
    }
}

bool LevelArena::solid(double x, double y) const {
    if (x < 0) {
        return true; // a wall left of the arena
    }
    if (x >= arena_.width) {
        return true;
    }
    if (y < 0 || y >= arena_.height) {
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

void LevelArena::chooseSpawns(const prkos::GroundSurvey& ground, const StartOptions& start) {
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
