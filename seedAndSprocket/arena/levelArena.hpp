/// @file
/// @brief A Foundry level as the arena characters play in: its ground rasterised once into a bitmap in game
/// units, and where the characters start.
/// @details A level's ground (`prkos::BuiltGround`: the rock's solid regions, with holes where the earlier
/// rooms are dug in, less what buildings set into the rock take of it, the buildings as they are cast, and
/// the walkable lines) is exact but slow to ask: collision probes are made many times in every step.
/// `LevelArena` therefore fills a bitmap of 2 cm cells (two to a game unit of 4 cm, as the play library's
/// courses are) once, by scanlines, and answers `play::Arena`'s solid query from it: a cell is solid when its
/// centre is inside a region and outside that region's holes and what the buildings take, or inside a
/// building as it is cast. The rock's rings are made plain first (`playOutline`, outline.hpp): floors stay
/// within 4 cm of the drawn rock, walls and ceilings within 20 cm. Beyond the left and right edges are walls,
/// above is open sky and below an open pit, as on a course.
///
/// Units. The level is in metres, y down, from anywhere; the arena is in game units (25 to a metre), x to the
/// right, y down, from the top left of the rectangle it was made for. `originM` is where unit (0, 0) lies in
/// the level, so `metres = originM + units / 25`.
///
/// Where characters start (the level document has no spawn points yet): the point given (`StartOptions::
/// spawnM`) dropped onto the ground, else the start of the first walkable line, else the centre of the top
/// edge dropped onto the ground. Further batters and the Crawlers stand beside, a metre or more apart, on
/// the same ground.
///
/// @code
///   const prkos::Bounds bounds = seedAndSprocket::arena::levelExtent(document, built);   // castBuildings()
///   seedAndSprocket::arena::LevelArena level(ground, bounds, {.batters = 1, .crawlers = 1});
///   // without buildings: LevelArena(prkos::BuiltGround(survey, {}), bounds)
///   play::Session session(level.arena(), tuning, kinds, behaviours, {.batters = 1, .crawlers = 1});
///   prkos::WorldPoint feet = level.toMetres(session.batter(0).drawnPosition);   // for drawing
/// @endcode
#pragma once
#include "play/course.hpp"
#include "prkos/geometry/shapes.hpp"
#include "prkos/level/builtGround.hpp"
#include "prkos/level/levelDocument.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace seedAndSprocket::arena {

/// @brief Who plays and where, for `LevelArena`'s spawns.
struct StartOptions {
    /// Start here (level metres): dropped onto the ground below it, or lifted out of the rock it is in.
    std::optional<prkos::WorldPoint> spawnM = std::nullopt;
    int batters = 1;
    int crawlers = 1;
};

/// @return The rectangle a level plays in, metres: what the designer drew, the terrain, and the buildings as
/// they are cast, whose walls and floors reach beyond the rooms drawn (without a terrain the lowest floor
/// would lie on the rectangle's edge, over the pit), with terrainHeadroomM over their roofs: nobody gets
/// above the rectangle. The working area round the origin for an empty level.
prkos::Bounds levelExtent(const prkos::LevelDocument& document,
                          std::span<const prkos::buildings::Building> built);

/// @brief The ground of a level as a solid bitmap and the `play::Arena` on it. Not copyable or movable:
/// the arena borrows the bitmap.
class LevelArena {
public:
    static constexpr int cellsPerUnit = 2;
    static constexpr double cellsPerMetre = cellsPerUnit * play::unitsPerMetre;
    /// Sample the same bitmap as the characters, from level coordinates.
    bool solidAt(prkos::WorldPoint pointM) const {
        const auto p = toUnits(pointM);
        return solid(p.x, p.y);
    }
    /// @param ground The rock with the rooms dug in and the buildings set into it, and the walkable lines.
    /// Borrowed for this call.
    /// @param boundsM The rectangle the arena covers, level metres: batters are kept inside it.
    /// @throws std::invalid_argument for an empty or non-finite rectangle.
    LevelArena(const prkos::BuiltGround& ground, const prkos::Bounds& boundsM,
               const StartOptions& start = {});
    LevelArena(const LevelArena&) = delete;
    LevelArena& operator=(const LevelArena&) = delete;

    /// @return The arena to give a session; valid for this object's lifetime.
    const play::Arena& arena() const {
        return arena_;
    }
    /// @brief Is the point inside the ground? Units, as `play::Arena::solid`.
    bool solid(double x, double y) const;
    bool operator()(double x, double y) const {
        return solid(x, y);
    }
    /// @brief The top of the ground below (x, fromY), units: lifted first out of the ground when it is in it.
    /// @param liftUnits The most it is lifted. @return Empty when there is no ground below, or the point is
    /// buried deeper than `liftUnits`.
    std::optional<double> dropOnto(double x, double fromY, double liftUnits = 400) const;
    /// @brief Where a character starts that is put at a point of the level while it is played: with its feet
    /// there (in the air too: it falls), or at the nearest place within 4 m that has room for it, beside a
    /// wall or under a ceiling. From deeper in the rock it is lifted onto the ground above.
    /// @param boxUnits The character's width and height.
    /// @return The bottom centre of its box, units; empty where there is no ground below to land on.
    /// @code
    ///   if (const auto at = level.spawnAt(camera.unproject(pointer, view), {params.width, params.height})) {
    ///       session.moveSpawn(*session.controls().driven(0), *at);
    ///   }
    /// @endcode
    std::optional<prkos::math::Vec2> spawnAt(prkos::WorldPoint pointM, prkos::math::Vec2 boxUnits) const;

    /// @return Level metres of unit (0, 0).
    prkos::WorldPoint originM() const {
        return origin_;
    }
    prkos::WorldPoint toMetres(prkos::math::Vec2 units) const {
        return {origin_.x + units.x / play::unitsPerMetre, origin_.y + units.y / play::unitsPerMetre};
    }
    prkos::math::Vec2 toUnits(prkos::WorldPoint metres) const {
        return {(metres.x - origin_.x) * play::unitsPerMetre, (metres.y - origin_.y) * play::unitsPerMetre};
    }

    /// @return Milliseconds the rasterisation took.
    double buildMs() const {
        return buildMs_;
    }
    /// @return Bytes the bitmap holds.
    std::size_t bytes() const {
        return bits_.size();
    }
    int columns() const {
        return columns_;
    }
    int rows() const {
        return rows_;
    }

private:
    enum class Rule { EvenOdd, NonZero };
    void fill(const prkos::BuiltGround& ground);
    /// Sets (or clears) every cell whose centre the rings enclose by `rule`.
    void paint(std::span<const prkos::Ring* const> rings, Rule rule, bool solid);
    void chooseSpawns(const prkos::BuiltGround& ground, const StartOptions& start);

    prkos::WorldPoint origin_{};
    int columns_ = 0;
    int rows_ = 0;
    std::vector<std::uint8_t> bits_; ///< One bit a cell, row after row.
    double buildMs_ = 0;
    play::Arena arena_;
};

} // namespace seedAndSprocket::arena
