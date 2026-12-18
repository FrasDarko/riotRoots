#include "workbench/rigChecks.hpp"

#include "prkos/motion/biped/quality.hpp"
#include "prkos/motion/biped/selfTest.hpp"

#include <array>
#include <cstdio>
#include <utility>

namespace puppetworks {
namespace biped = prkos::biped;

std::vector<Check> bodyChecks() {
    std::vector<Check> out;
    for (biped::SelfTestResult& r : biped::selfTest()) {
        out.push_back({std::move(r.name), r.ok, std::move(r.info)});
    }
    return out;
}

std::vector<Check> qualityChecks(const biped::Body& body, const biped::Tuning& tuning) {
    const std::array<std::pair<biped::Terrain, const char*>, 5> terrains{{{biped::Terrain::Flat, "flat"},
                                                                          {biped::Terrain::Steps, "steps"},
                                                                          {biped::Terrain::Slopes, "slopes"},
                                                                          {biped::Terrain::Bumps, "bumps"},
                                                                          {biped::Terrain::Gaps, "gaps"}}};
    std::vector<Check> out;
    for (const auto& [terrain, name] : terrains) {
        const auto ground = [terrain](double xCm) { return biped::terrainHeightCm(terrain, xCm); };
        biped::QualityScenario scenario;
        scenario.ground = ground;
        const biped::QualityReport r = biped::gaitScenario(body, tuning, scenario);
        char info[256];
        std::snprintf(info, sizeof info,
                      "pivot drift %.2f cm, soles in the ground %.2f cm, pivot above it %.2f cm, pop %.2f cm "
                      "(at %.2f s), IK miss %.2f cm; pelvis LDLJ %.1f, SPARC %.2f (%d frames)",
                      r.drift, r.penetration, r.hover, r.pop, r.popAt, r.ikMiss, r.pelvisLdlj, r.pelvisSparc,
                      r.frames);
        out.push_back({std::string("quality: gait 0.3 -> 8 m/s and back, ") + name, true, info, true});
    }
    return out;
}

} // namespace puppetworks
