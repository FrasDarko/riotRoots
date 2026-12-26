#include "workbench/sharedTuning.hpp"

#include "play/defaultMovement.hpp"
#include "play/tuningFile.hpp"

namespace puppetworks {
namespace sp = seedAndSprocket::play;

SharedTuning::SharedTuning(const std::filesystem::path& seedKinds)
    : kinds(seedKinds.empty() ? sp::SeedKinds(behaviours) : sp::loadSeedKinds(seedKinds, behaviours)),
      kindsDefaults(kinds) {
    session.batter.model = buildModel(movement);
    sessionDefaults.batter.model = buildModel(movementDefaults);
}

void SharedTuning::open(const std::filesystem::path& path) {
    sp::loadTuning(session, path);
    takeModel();
}

void SharedTuning::openMovement(const std::filesystem::path& folder) {
    sp::loadMovement(session, folder);
    takeModel();
}

void SharedTuning::takeModel() {
    movement = {.params = model().params,
                .speed = model().speedCurves.profiles(),
                .jump = model().jumpCurves.profiles(),
                .climb = model().climbRhythm.params()};
    ++movementRevision;
}

} // namespace puppetworks
