#pragma once
/// @file
/// @brief Authored, normalized geological preferences. World distances remain in metres.
#include <array>
#include <cstdint>

namespace riot {
/// @brief Preferences inherited by a geological walk. Interpretation zero uses its ordinary seed.
struct TerrainMorphology {
    double complexity = .6, elegance = .7, roundness = .65, massiveness = .5;
    double perforation = .5, asymmetry = .5, connectionFreedom = .5, guideAdherence = 1.;
    std::uint32_t interpretation{};
    bool operator==(const TerrainMorphology&) const = default;
};
/// @brief Stable file keys and corresponding normalized values, in inspector order.
struct MorphologyAxis {
    const char* key;
    double TerrainMorphology::*value;
};
inline constexpr std::array<MorphologyAxis, 8> morphologyAxes{
    {{"complexity", &TerrainMorphology::complexity},
     {"elegance", &TerrainMorphology::elegance},
     {"roundness", &TerrainMorphology::roundness},
     {"massiveness", &TerrainMorphology::massiveness},
     {"perforation", &TerrainMorphology::perforation},
     {"asymmetry", &TerrainMorphology::asymmetry},
     {"connectionFreedom", &TerrainMorphology::connectionFreedom},
     {"guideAdherence", &TerrainMorphology::guideAdherence}}};
} // namespace riot
