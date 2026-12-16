/// @file
/// @brief Editing rules for the walk curves of a level's terrain, in metres.
/// @details The editor's Terrain tool turns pointer gestures into these calls. Every function keeps a
/// riot::TerrainBrief valid: each curve runs left to right with at least riot::minimumPointSpacingM
/// between its points and rises at most riot::terrainMaximumRiseM above the ground line, so the
/// generator never sees a broken curve. The rules follow the terrain prototype's editor
/// (terrainGen `app.js`): the same stroke simplification, the same hit preferences and the same
/// "joined end" test.
///
/// @code
///   riot::TerrainBrief brief = *session.document().terrain;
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
#include "riot/level/levelTerrain.hpp"

#include <optional>
#include <vector>

namespace foundry {
/// @brief One point of one terrain curve, by position in TerrainBrief::curves.
struct CurvePoint {
    size_t curve{}, index{};
    bool operator==(const CurvePoint&) const = default;
};

/// @return The point moved into the band a curve may use: not below the ground line and at most
/// riot::terrainMaximumRiseM above it. X is free: the terrain grows to hold its curves.
riot::WorldPoint clampToTerrain(const riot::TerrainBrief& brief, riot::WorldPoint point);

/// @brief Turn a freehand pointer trail into a walk curve.
/// @details The trail may run in either direction; it is turned to run left to right, reduced to
/// its progress to the right, simplified (Ramer-Douglas-Peucker, at most 24 points) and clamped
/// into the band above the ground line.
/// @return The curve, or an empty ring when the trail covers less than 1.25 m horizontally.
riot::organic::Ring strokeToCurve(const riot::organic::Ring& trail, const riot::TerrainBrief& brief);

/// @return The curve point nearest to `point` within `tolerance` metres, or nullopt. On a tie the
/// point of the `preferred` curve wins (the one being edited).
std::optional<CurvePoint> hitCurvePoint(const riot::TerrainBrief& brief, riot::WorldPoint point,
                                        double tolerance, std::optional<size_t> preferred = {});

/// @return The curve that passes within `tolerance` metres vertically of `point`, or nullopt.
std::optional<size_t> hitCurve(const riot::TerrainBrief& brief, riot::WorldPoint point, double tolerance);

/// @brief Move one curve point. It stays between its neighbours (so the curve keeps running left
/// to right) and inside the band above the ground line.
void moveCurvePoint(riot::TerrainBrief& brief, CurvePoint point, riot::WorldPoint position);

/// @brief Add a point to a curve where its X belongs.
/// @return Its index, or nullopt when another point of the curve is closer than
/// riot::minimumPointSpacingM horizontally.
std::optional<size_t> addCurvePoint(riot::TerrainBrief& brief, size_t curve, riot::WorldPoint position);

/// @brief Remove a point; a curve that would be left with a single point is removed as a whole,
/// with the parameters it set (TerrainBrief::curveParameters).
/// @return Whether the whole curve was removed.
bool removeCurvePoint(riot::TerrainBrief& brief, CurvePoint point);

/// @return The curve ends that join another curve and so become a ramp between two levels, at the
/// height where they join (the generator's rule, riot::terrain::layout::JOIN).
std::vector<riot::WorldPoint> joinedEnds(const riot::TerrainBrief& brief);

/// @return The collision outline of a generated terrain in metres (even-odd rings), for drawing.
std::vector<riot::organic::Ring> collisionOutline(const riot::LevelTerrain& terrain);

/// @return A curve as the generator reads it (monotone cubic through its points), sampled every
/// `step` metres and never below the ground line. For drawing.
riot::organic::Ring sampleCurve(const riot::organic::Ring& points, double step, double groundY);
} // namespace foundry
