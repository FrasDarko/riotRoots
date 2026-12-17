/// @file
/// @brief Secondary spatial diagnostics for the industrial inspection report.
#pragma once
#include "prkos/level/spatialSurvey.hpp"
namespace prkos {
/// @brief Append conflict, group and architectural attachment evidence to a completed physical sweep.
/// @pre Inputs describe the same authored revision. All bounds and probes use world metres, Y down.
void addSpatialEvidence(SpatialSurvey& survey, const LevelDocument& document,
                        const ConstructionIslands& islands);
} // namespace prkos
