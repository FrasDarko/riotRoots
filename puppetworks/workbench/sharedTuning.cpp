#include "workbench/sharedTuning.hpp"

namespace puppetworks {
namespace sp = seedAndSprocket::play;

SharedTuning::SharedTuning(const std::filesystem::path& seedKinds)
    : kinds(seedKinds.empty() ? sp::SeedKinds(behaviours) : sp::loadSeedKinds(seedKinds, behaviours)),
      kindsDefaults(kinds) {
    session.batter.model = buildModel(movement);
    sessionDefaults.batter.model = buildModel(movementDefaults);
}

} // namespace puppetworks
