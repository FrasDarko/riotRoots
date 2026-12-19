#include "play/crawlerBot.hpp"

#include "prkos/math/easing.hpp"
#include "prkos/motion/animator/levelProbes.hpp"
#include "prkos/motion/ballistics/ball.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace seedAndSprocket::play {
namespace {
using prkos::crawler::Dimensions;
using prkos::math::Vec2;

const std::array<Slider<CrawlerTuning>, 6> crawlerSliderTable = {{
    slider(&CrawlerTuning::speed, "speed", "Walk speed", 0.2, 4, 0.05, unitsPerMetre, "m/s"),
    slider(&CrawlerTuning::slowSpeed, "slowSpeed", "Slow (walk)", 0.1, 2, 0.05, unitsPerMetre, "m/s"),
    slider(&CrawlerTuning::acceleration, "acceleration", "Accel. at 195 kg", 0.5, 15, 0.1, unitsPerMetre,
           "m/s²"),
    slider(&CrawlerTuning::clingDeg, "clingDeg", "Clings up to", 10, 180, 5, 1, "°"),
    slider(&CrawlerTuning::swingSeconds, "swingSeconds", "Leg swing", 0.06, 0.4, 0.01, 1, "s"),
    slider(&CrawlerTuning::stepShare, "stepShare", "Step length", 0.3, 0.8, 0.05, 1, "× reach"),
}};

const std::array<Slider<Dimensions>, 6> dimensionSliderTable = {{
    slider(&Dimensions::size, "size", "Size", 0.5, 2, 0.05, 1, "×"),
    slider(&Dimensions::femurCm, "femurCm", "Upper leg", 20, 120, 1, 1, "cm"),
    slider(&Dimensions::tibiaCm, "tibiaCm", "Lower leg", 40, 200, 1, 1, "cm"),
    slider(&Dimensions::bodyLengthCm, "bodyLengthCm", "Body length", 30, 160, 1, 1, "cm"),
    slider(&Dimensions::bodyWidthCm, "bodyWidthCm", "Body width", 20, 100, 1, 1, "cm"),
    slider(&Dimensions::massKg, "massKg", "Mass", 30, 800, 5, 1, "kg"),
}};

const std::array<Slider<ThrowTuning>, 4> throwSliderTable = {{
    slider(&ThrowTuning::maxDistanceUnits, "maxDistanceUnits", "Max distance", 2, 40, 0.5, unitsPerMetre,
           "m"),
    slider(&ThrowTuning::flightSeconds, "flightSeconds", "Flight time", 0.4, 2.5, 0.05, 1, "s"),
    slider(&ThrowTuning::aheadUnits, "aheadUnits", "Ahead of her", 0.3, 2, 0.05, unitsPerMetre, "m"),
    slider(&ThrowTuning::highUnits, "highUnits", "At the height", 0.3, 2.2, 0.05, unitsPerMetre, "m"),
}};
} // namespace

std::span<const Slider<CrawlerTuning>> crawlerSliders() {
    return crawlerSliderTable;
}
std::span<const Slider<Dimensions>> crawlerDimensionSliders() {
    return dimensionSliderTable;
}
std::span<const Slider<ThrowTuning>> throwSliders() {
    return throwSliderTable;
}

CrawlerBot::CrawlerBot(const Dimensions& d) : dimensions_(d), rig_(prkos::crawler::build(d)) {}

void CrawlerBot::rebuild(const Dimensions& d) {
    dimensions_ = d;
    rig_ = prkos::crawler::build(d);
}

void CrawlerBot::place(const Arena& arena, Vec2 at) {
    const double crW = rig_.widthCm * 0.25;
    const double crRide = rig_.rideHeightCm * 0.25;
    const double x = prkos::math::clamp(at.x, crW / 2, arena.width - crW / 2);
    double yy = prkos::math::clamp(at.y, 1, arena.height - 1);
    while (yy > 1 && arena.solid(x, yy)) {
        yy -= 1;
    }
    const std::optional<double> g = prkos::animator::SurfaceProbe{arena.solid, 0, arena.height}(x, yy);
    prkos::crawler::place(state, x, g ? *g - crRide : yy, 0);
}

void CrawlerBot::animate(double dt, const CharacterButtons& k, const Arena& arena, const CrawlerTuning& P,
                         double gravity, double maxFall, const prkos::math::ObliqueProjection& projection,
                         double STEP) {
    prkos::crawler::StepInput in{.level = arena.solid};
    in.steerX = (k.right ? 1 : 0) - (k.left ? 1 : 0);
    in.steerY = (k.down ? 1 : 0) - (k.up ? 1 : 0);
    in.letGo = k.letGo;
    in.speed = k.walk ? P.slowSpeed : P.speed;
    in.acceleration = P.acceleration;
    in.clingDeg = P.clingDeg;
    in.swingSeconds = P.swingSeconds;
    in.stepShare = P.stepShare;
    in.projection = projection;
    in.gravity = gravity;
    in.maxFallSpeed = maxFall;
    if (!state.hasPose || dt <= 0) {
        in.dtSeconds = 0;
        prkos::crawler::step(rig_, state, in);
    }
    // (a frame: its steps of at most the fixed step - smooth slowed down too)
    for (double rem = dt; rem > 1e-9; rem -= STEP) {
        in.dtSeconds = std::min(STEP, rem);
        prkos::crawler::step(rig_, state, in);
    }
    const auto& p = state.pose.position;
    if (p.y > arena.height + 60 || p.y < -200 || p.x < -40 || p.x > arena.width + 40) {
        place(arena, spawn);
        in.dtSeconds = 0;
        prkos::crawler::step(rig_, state, in);
    }
}

ThrowAim CrawlerBot::aimThrow(const ThrowTuning& T, const prkos::platformer::Body& her,
                              double gravity) const {
    // (from the top of its body to a point ahead of her at the height set, where she will be T s later)
    const auto& cp = state.pose;
    const double a = -cp.pitchRad;
    const double oy = rig_.rideHeightCm * 0.25 - rig_.heightCm * 0.25 - 2;
    ThrowAim aim;
    aim.from = {cp.position.x - std::sin(a) * oy, cp.position.y + std::cos(a) * oy};
    const double face = her.facing < 0 ? -1 : 1;
    aim.to = {her.position.x + face * T.aheadUnits + her.velocity.x * T.flightSeconds,
              her.position.y - T.highUnits};
    aim.distanceMetres = std::hypot(aim.to.x - aim.from.x, aim.to.y - aim.from.y) / unitsPerMetre;
    aim.inReach = !(aim.distanceMetres > T.maxDistanceUnits / unitsPerMetre);
    if (aim.inReach) {
        aim.velocity = prkos::ballistics::pitchVelocity(aim.from, aim.to, T.flightSeconds, gravity);
    }
    return aim;
}

} // namespace seedAndSprocket::play
