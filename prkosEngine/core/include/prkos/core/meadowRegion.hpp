/// @file
/// @brief Authored Meadow distribution on one walk, independent of temporary contact and view state.
/// @code prkos::grass::MeadowRegion region; region.tall = .4; @endcode
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <vector>

namespace prkos::grass {
struct MeadowRegion {
    double ground = 1, shortGrass = .95, tall = .75, visibility = .20, clustering = .70;
    double front = .35, back = .65, clearance = .35, edge = .90, overhang = .30, irregularity = .35;
    double rosettes = .65, scale = 1, flowers = .08, heads = .06, colorVariation = .09;
    double height = .55, maximum = 1.05, strength = .65, softness = .15;
    std::uint32_t seed = 41027, tint = 0x31552b;
    bool interaction = true, receive = true;
    /// -1 selects a threshold on the first fill. Locks remain in authored arc coordinates.
    int threshold = -1;
    std::vector<double> landings;
    std::vector<std::array<double, 2>> outline;
    double target() const {
        return std::min(tall, 1 - visibility);
    }
    double frontWeight() const {
        return front + back > 0 ? front / (front + back) : .35;
    }
    bool operator==(const MeadowRegion&) const = default;
};
struct RegionField {
    const char* name;
    double MeadowRegion::* field;
    double lo = 0, hi = 1;
};
inline constexpr RegionField regionFields[] = {{"ground", &MeadowRegion::ground},
                                               {"shortGrass", &MeadowRegion::shortGrass},
                                               {"tall", &MeadowRegion::tall},
                                               {"visibility", &MeadowRegion::visibility},
                                               {"clustering", &MeadowRegion::clustering},
                                               {"front", &MeadowRegion::front},
                                               {"back", &MeadowRegion::back},
                                               {"clearance", &MeadowRegion::clearance, 0, 8},
                                               {"edge", &MeadowRegion::edge},
                                               {"overhang", &MeadowRegion::overhang, .05, .30},
                                               {"irregularity", &MeadowRegion::irregularity},
                                               {"rosettes", &MeadowRegion::rosettes},
                                               {"scale", &MeadowRegion::scale, .5, 1.5},
                                               {"flowers", &MeadowRegion::flowers},
                                               {"heads", &MeadowRegion::heads, 0, .2},
                                               {"colorVariation", &MeadowRegion::colorVariation, 0, .25},
                                               {"height", &MeadowRegion::height, .15, 1.10},
                                               {"maximum", &MeadowRegion::maximum, .30, 1.40},
                                               {"strength", &MeadowRegion::strength},
                                               {"softness", &MeadowRegion::softness}};
inline bool valid(const MeadowRegion& m) {
    for (auto f : regionFields) {
        if (!(m.*f.field >= f.lo && m.*f.field <= f.hi))
            return false;
    }
    for (auto s : m.landings)
        if (!(s >= 0 && s < 1e6))
            return false;
    for (auto p : m.outline)
        for (double v : p)
            if (!(v >= -1e6 && v <= 1e6))
                return false;
    return m.tint <= 0xffffff && m.height <= m.maximum && m.threshold >= -1 && m.threshold <= 256 &&
           (m.outline.empty() || m.outline.size() >= 3);
}
/// Shared by the level and the vegetation serializers without pulling JSON into core.
template <class Json> Json regionRecord(const MeadowRegion& m) {
    Json j = {{"seed", m.seed},       {"tint", m.tint},           {"interaction", m.interaction},
              {"receive", m.receive}, {"threshold", m.threshold}, {"landings", m.landings},
              {"outline", m.outline}};
    for (auto f : regionFields)
        j[f.name] = m.*f.field;
    return j;
}
template <class Json> bool readRegion(const Json& j, MeadowRegion& m) {
    for (auto f : regionFields)
        j.at(f.name).get_to(m.*f.field);
    for (auto key : {"seed", "tint"})
        if (!j.at(key).is_number_unsigned() || j.at(key) > UINT32_MAX)
            return false;
    if (!j.at("threshold").is_number_integer() || j.at("threshold") < -1 || j.at("threshold") > 256)
        return false;
    j.at("seed").get_to(m.seed);
    j.at("tint").get_to(m.tint);
    j.at("threshold").get_to(m.threshold);
    j.at("landings").get_to(m.landings);
    j.at("outline").get_to(m.outline);
    j.at("receive").get_to(m.receive);
    j.at("interaction").get_to(m.interaction);
    return valid(m);
}
} // namespace prkos::grass
