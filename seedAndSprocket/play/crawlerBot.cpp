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

prkos::crawler::Rig machineRig(const Dimensions& dimensions) {
    prkos::crawler::Tuning motion;
    // Leave most of a climbing swing for the transfer, especially round a corner.
    motion.gait.liftOff = 0.04;
    motion.gait.plant = 0.06;
    motion.gait.turn = 1.1;
    motion.drive.adaptiveGait = true;
    motion.body.rollOmega = 13;
    motion.body.inertOmega = 11;
    return prkos::crawler::build(dimensions, motion);
}

const std::array<Slider<CrawlerTuning>, 7> crawlerSliderTable = {{
    slider(&CrawlerTuning::speed, "speed", "Run speed", 0.2, 12, 0.05, unitsPerMetre, "m/s"),
    slider(&CrawlerTuning::slowSpeed, "slowSpeed", "Slow (walk)", 0.1, 2, 0.05, unitsPerMetre, "m/s"),
    slider(&CrawlerTuning::jumpHeight, "jumpHeight", "Running jump", 0, 5, 0.1, unitsPerMetre, "m"),
    slider(&CrawlerTuning::acceleration, "acceleration", "Accel. at 195 kg", 0.5, 60, 0.1, unitsPerMetre,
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

CrawlerBot::CrawlerBot(const Dimensions& d) : dimensions_(d), rig_(machineRig(d)) {}

void CrawlerBot::rebuild(const Dimensions& d) {
    dimensions_ = d;
    rig_ = machineRig(d);
}

void CrawlerBot::place(const Arena& arena, Vec2 at) {
    depth = {};
    const double crW = rig_.widthCm * 0.25;
    const double crRide = rig_.rideHeightCm * 0.25;
    const double x = prkos::math::clamp(at.x, crW / 2, arena.width - crW / 2);
    double yy = prkos::math::clamp(at.y, 1, arena.height - 1);
    while (yy > 1 && arena.solid(x, yy)) {
        yy -= 1;
    }
    const std::optional<double> g = prkos::animator::SurfaceProbe{arena.solid, 0, arena.height}(x, yy);
    state.hasPose = false;
    prkos::crawler::place(state, x, g ? *g - crRide : yy, 0);
}

void CrawlerBot::fixedStep(double dt, const CharacterButtons& k, const Arena& arena, const CrawlerTuning& P,
                           const prkos::platformer::Model& movement,
                           const prkos::math::ObliqueProjection& projection) {
    prkos::crawler::StepInput in{.level = arena.solid};
    in.steerX = (k.right ? 1 : 0) - (k.left ? 1 : 0);
    in.steerY = (k.down ? 1 : 0) - (k.up ? 1 : 0);
    in.letGo = k.letGo;
    const double walk = std::min(P.slowSpeed, P.speed);
    in.speed = k.walk ? walk : P.speed;
    in.acceleration = P.acceleration;
    in.clingDeg = P.clingDeg;
    in.swingSeconds = P.swingSeconds;
    in.stepShare = P.stepShare;
    in.projection = projection;
    in.gravity = movement.params.gravity;
    in.maxFallSpeed = movement.params.maxFallSpeed;
    if (!state.hasPose) {
        prkos::crawler::step(rig_, state, in);
    }
    previous_ = state.pose;
    if (dt > 0) {
        // Use the batter's acceleration and stop profiles, including crossing zero
        // before reversing. A heavier build traverses the curves more slowly.
        const double response = P.acceleration / CrawlerTuning::referenceAcceleration *
                                rig_.tuning.body.referenceMassKg / rig_.massKg;
        // A unit tangent can round a cruise speed a few ulps above its
        // profile, which would select overspeed braking on the next tick.
        const double magnitude = prkos::math::length(state.driveVelocity);
        const double current = std::abs(magnitude - P.speed) < 1e-6 ? P.speed : magnitude;
        // A run-up takes actual travel. This also admits a shortened stride near a ledge.
        if (k.jumpPressed && !k.walk && std::abs(state.driveVelocity.x) > walk) {
            in.jumpHeight = P.jumpHeight;
        }
        const auto nextSpeed = [&](double target) {
            prkos::platformer::SpeedPoint point;
            return movement.speedCurves.step(current, target, dt * response, {P.speed, walk}, k.walk, point);
        };
        in.profile = prkos::crawler::StepInput::SpeedProfile{nextSpeed(in.speed), nextSpeed(0), P.speed};
        in.dtSeconds = dt;
        prkos::crawler::step(rig_, state, in);
    }
    const auto& p = state.pose.position;
    if (p.y > arena.height + 60 || p.y < -200 || p.x < -40 || p.x > arena.width + 40) {
        place(arena, spawn);
        in.dtSeconds = 0;
        previous_ = prkos::crawler::step(rig_, state, in);
    }
}

void CrawlerBot::interpolate(double alpha) {
    using prkos::math::lerp;
    const auto& a = previous_;
    const auto& b = state.pose;
    drawnDepthM_ = depth.drawn(alpha);
    drawn_ = b;
    drawn_.position = lerp(a.position, b.position, alpha);
    drawn_.seat = lerp(a.seat, b.seat, alpha);
    drawn_.rotation = prkos::math::slerp(a.rotation, b.rotation, alpha);
    drawn_.pitchRad = lerp(a.pitchRad, b.pitchRad, alpha);
    drawn_.gearTurns = lerp(a.gearTurns, b.gearTurns, alpha);
    drawn_.facingDeg = lerp(a.facingDeg, b.facingDeg, alpha);
    drawn_.timeSeconds = lerp(a.timeSeconds, b.timeSeconds, alpha);
    drawn_.gaze.turnOffset = lerp(a.gaze.turnOffset, b.gaze.turnOffset, alpha);
    drawn_.gaze.tap = lerp(a.gaze.tap, b.gaze.tap, alpha);
    for (std::size_t i = 0; i < drawn_.gaze.eyes.size(); ++i) {
        const auto& from = a.gaze.eyes[i];
        const auto& to = b.gaze.eyes[i];
        drawn_.gaze.eyes[i] = {lerp(from.lean, to.lean, alpha),   lerp(from.yaw, to.yaw, alpha),
                               lerp(from.pitch, to.pitch, alpha), lerp(from.shoulder, to.shoulder, alpha),
                               lerp(from.elbow, to.elbow, alpha), lerp(from.extension, to.extension, alpha),
                               lerp(from.pupil, to.pupil, alpha)};
    }
    for (std::size_t i = 0; i < drawn_.legs.size(); ++i) {
        const auto& from = a.legs[i];
        const auto& to = b.legs[i];
        auto& leg = drawn_.legs[i];
        leg.hip = lerp(from.hip, to.hip, alpha);
        leg.base = lerp(from.base, to.base, alpha);
        leg.knee = lerp(from.knee, to.knee, alpha);
        leg.ankle = lerp(from.ankle, to.ankle, alpha);
        leg.foot = lerp(from.foot, to.foot, alpha);
        leg.grip = lerp(from.grip, to.grip, alpha);
        const double start = std::atan2(from.contactNormal.y, from.contactNormal.x);
        const double end = std::atan2(to.contactNormal.y, to.contactNormal.x);
        const double angle = start + alpha * prkos::math::wrapPi(end - start);
        leg.contactNormal = {std::cos(angle), std::sin(angle)};
    }
    if (depth.stepping() && !drawn_.air) {
        poseForPass(alpha);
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
