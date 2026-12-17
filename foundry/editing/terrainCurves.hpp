/// @file
/// @brief Editing rules for the walk curves of a level's terrain, in metres.
/// @details The editor's Terrain tool turns pointer gestures into these calls. Every function keeps a
/// prkos::TerrainBrief valid: each curve runs left to right with at least prkos::minimumPointSpacingM
/// between its points and rises at most prkos::terrainMaximumRiseM above the ground line, so the
/// generator never sees a broken curve. The rules follow the terrain prototype's editor
/// (terrainGen `app.js`): the same stroke simplification, the same hit preferences and the same
/// "joined end" test.
///
/// @code
///   prkos::TerrainBrief brief = *session.document().terrain;
///   // a finished freehand stroke becomes a new level of the terrain
///   if (auto curve = foundry::strokeToCurve(trail, brief); !curve.empty()) {
///       brief.curves.push_back({u"walk-4", std::move(curve)});
///       session.setTerrain(brief);
///   }
///   // dragging a point: edit a copy, preview it, commit it on release
///   const double tolerance = 12 / camera.pixelsPerMeter(view); // 12 pixels
///   if (auto hit = foundry::hitCurvePoint(brief, pointer, tolerance)) {
///       foundry::moveCurvePoint(brief, *hit, pointer);
///       session.setTerrain(brief);
///   }
/// @endcode
#pragma once
#include "prkos/level/levelTerrain.hpp"

#include <optional>
#include <vector>

namespace foundry {
/// @brief One point of one terrain curve, by position in TerrainBrief::curves.
struct CurvePoint {
    size_t curve{}, index{};
    bool operator==(const CurvePoint&) const = default;
};

/// @return The point moved into the band a curve may use: not below the ground line and at most
/// prkos::terrainMaximumRiseM above it. X is free: the terrain grows to hold its curves.
prkos::WorldPoint clampToTerrain(const prkos::TerrainBrief& brief, prkos::WorldPoint point);

/// @brief Turn a freehand pointer trail into a walk curve.
/// @details The trail may run in either direction; it is turned to run left to right, reduced to
/// its progress to the right, simplified (Ramer-Douglas-Peucker, at most 24 points) and clamped
/// into the band above the ground line.
/// @return The curve, or an empty ring when the trail covers less than 1.25 m horizontally.
prkos::organic::Ring strokeToCurve(const prkos::organic::Ring& trail, const prkos::TerrainBrief& brief);

/// @return The curve point nearest to `point` within `tolerance` metres, or nullopt. On a tie the
/// point of the `preferred` curve wins (the one being edited).
std::optional<CurvePoint> hitCurvePoint(const prkos::TerrainBrief& brief, prkos::WorldPoint point,
                                        double tolerance, std::optional<size_t> preferred = {});

/// @return The curve that passes within `tolerance` metres vertically of `point`, or nullopt.
std::optional<size_t> hitCurve(const prkos::TerrainBrief& brief, prkos::WorldPoint point, double tolerance);

/// @brief Move one curve point. It stays between its neighbours (so the curve keeps running left
/// to right) and inside the band above the ground line.
void moveCurvePoint(prkos::TerrainBrief& brief, CurvePoint point, prkos::WorldPoint position);

/// @brief Add a point to a curve where its X belongs.
/// @return Its index, or nullopt when another point of the curve is closer than
/// prkos::minimumPointSpacingM horizontally.
std::optional<size_t> addCurvePoint(prkos::TerrainBrief& brief, size_t curve, prkos::WorldPoint position);

/// @brief Remove a point; a curve that would be left with a single point is removed as a whole,
/// with the parameters it set (TerrainBrief::curveParameters).
/// @return Whether the whole curve was removed.
bool removeCurvePoint(prkos::TerrainBrief& brief, CurvePoint point);

/// @return The curve ends that join another curve and so become a ramp between two levels, at the
/// height where they join (the generator's rule, prkos::terrain::layout::JOIN).
std::vector<prkos::WorldPoint> joinedEnds(const prkos::TerrainBrief& brief);

/// @return The collision outline of a generated terrain in metres (even-odd rings), for drawing.
std::vector<prkos::organic::Ring> collisionOutline(const prkos::LevelTerrain& terrain);

/// @return A curve as the generator reads it (monotone cubic through its points), sampled every
/// `step` metres and never below the ground line. For drawing.
prkos::organic::Ring sampleCurve(const prkos::organic::Ring& points, double step, double groundY);
} // namespace foundry
