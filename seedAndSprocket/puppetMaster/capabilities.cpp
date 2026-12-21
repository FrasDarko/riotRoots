#include "puppetMaster/capabilities.hpp"

namespace seedAndSprocket::puppetMaster {

Capabilities capabilitiesOf(const play::SessionTuning& tuning, play::CharacterKind kind) {
    constexpr double perMetre = play::unitsPerMetre;
    Capabilities out;
    if (kind == play::CharacterKind::Batter) {
        const auto& params = tuning.batter.model.params;
        const auto jumps = prkos::platformer::jumpSummary(tuning.batter.model);
        out.heightM = params.height / perMetre;
        out.widthM = params.width / perMetre;
        out.speed = params.runSpeed / perMetre;
        out.slowSpeed = params.walkSpeed / perMetre;
        out.jumpHeightM = jumps.heldApexMetres;
        out.secondJumpHeightM = jumps.doubleApexMetres;
        out.wallJump = params.wallJumpUpSpeed > 0;
        out.clingDeg = params.climbMaxDeg;
        return out;
    }
    const auto rig = prkos::crawler::build(tuning.crawlerDimensions);
    out.heightM = rig.heightCm / 100;
    out.widthM = rig.widthCm / 100;
    out.speed = tuning.crawler.speed / perMetre;
    out.slowSpeed = tuning.crawler.slowSpeed / perMetre;
    if (out.speed > out.slowSpeed && tuning.crawler.jumpHeight > 0 &&
        tuning.batter.model.params.gravity > 0) {
        out.jumpHeightM = tuning.crawler.jumpHeight / perMetre;
    }
    out.clingDeg = tuning.crawler.clingDeg;
    return out;
}

} // namespace seedAndSprocket::puppetMaster
