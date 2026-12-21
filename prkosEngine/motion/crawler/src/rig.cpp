#include "prkos/motion/crawler/rig.hpp"

#include "prkos/motion/crawler/pose.hpp"

#include "frames.hpp"

#include "prkos/math/easing.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace prkos::crawler {

using namespace detail;

namespace {
struct LegPlace {
    int forward;
    int side;
};
// LF, RF, LH, RH: the order of every array of four.
constexpr std::array<LegPlace, legCount> legPlaces{{{1, -1}, {1, 1}, {-1, -1}, {-1, 1}}};
} // namespace

const char* legName(std::size_t leg) {
    constexpr std::array<const char*, legCount> names{"LF", "RF", "LH", "RH"};
    return leg < legCount ? names[leg] : "";
}

Rig build(const Dimensions& dimensions, const Tuning& tuning) {
    const Dimensions& d = dimensions;
    const double s = d.size;
    const double af = tuning.stance.femurDeg * degToRad;
    const double at = tuning.stance.tibiaDeg * degToRad;
    const double sp = tuning.stance.splayDeg * degToRad;

    // The tibia's length is the knee to the sole along the neutral stance: its shank ends at a passive
    // ankle above the claws' contact, so the foot does not change the legs' heights.
    const double ankle = d.ankleCm * s;
    const double f = d.femurCm * s;
    const double t = d.tibiaCm * s - ankle / std::sin(at);
    const double c = d.coxaCm * s;
    const double L = d.bodyLengthCm * s;
    const double W = d.bodyWidthCm * s;
    const double Hb = d.bodyHeightCm * s;
    const double hx = 0.4 * L;
    const double hz = 0.45 * W;
    const double hy = 0.15 * Hb;

    // The neutral foot: from the hip out along the splay by the coxa, the femur and the tibia; below it
    // the ground.
    const double reachH = c + f * std::cos(af) + t * std::cos(at);
    const double footY = hy + f * std::sin(af) - t * std::sin(at) - ankle;

    Rig rig;
    rig.dimensions = dimensions;
    rig.tuning = tuning;
    for (std::size_t i = 0; i < legCount; ++i) {
        const LegPlace& l = legPlaces[i];
        const Vec3 dir{l.forward * std::cos(sp), 0, l.side * std::sin(sp)};
        const Vec3 hip{l.forward * hx, hy, l.side * hz};
        rig.legs[i] = {l.forward, l.side, hip, dir, {hip.x + dir.x * reachH, footY, hip.z + dir.z * reachH}};
    }
    const double footX = std::abs(rig.legs[0].neutral.x);
    const double kneeH = t * std::sin(at) + ankle;
    const double rideH = -footY;

    rig.size = s;
    rig.femurCm = f;
    rig.tibiaCm = t;
    rig.coxaCm = c;
    rig.ankleCm = ankle;
    rig.bodyLengthCm = L;
    rig.bodyWidthCm = W;
    rig.bodyHeightCm = Hb;
    rig.hipOffsetCm = hy;
    rig.reachCm = reachH;
    rig.rideHeightCm = rideH;
    rig.hipHeightCm = hy - footY;
    rig.kneeHeightCm = kneeH;
    // The machine's height: the knees' tops or the body's. Its width: the feet's span with a step's room.
    rig.heightCm = std::max(kneeH, rideH + Hb / 2);
    rig.widthCm = 2 * (footX + 0.12 * reachH);
    rig.massKg = d.massKg;
    rig.stepMaxCm = tuning.gait.stepMax * reachH;
    rig.cradle = {tuning.cradle.centreCm * s, tuning.cradle.halfLengthCm * s, tuning.cradle.halfWidthCm * s};
    rig.radii = {6.4 * s, {5.6 * s, 4.4 * s}, 6.6 * s, 2.8 * s, {4.6 * s, 4 * s}, {3.2 * s, 2.4 * s},
                 3.4 * s, {1.7 * s, 0.8 * s}, 8 * s};
    return rig;
}

Pose neutralPose(const Rig& rig) {
    const double af = rig.tuning.stance.femurDeg * degToRad;
    const double at = rig.tuning.stance.tibiaDeg * degToRad;
    const Vec3 up{0, 1, 0};
    Pose pose;
    pose.rotation = bodyRotation(0);
    pose.seat = toWorld(pose.position, pose.rotation, rig.cradle.centreCm);
    for (std::size_t i = 0; i < legCount; ++i) {
        // Out along the splay by the coxa, up the femur to the knee, down the tibia to the ankle; the
        // contact below it (as `build` puts the neutral foot).
        const LegRig& leg = rig.legs[i];
        const Vec3 base = math::madd(leg.hip, leg.direction, rig.coxaCm);
        const Vec3 knee =
            base + leg.direction * (rig.femurCm * std::cos(af)) + up * (rig.femurCm * std::sin(af));
        const Vec3 ankle =
            knee + leg.direction * (rig.tibiaCm * std::cos(at)) - up * (rig.tibiaCm * std::sin(at));
        LegPose& out = pose.legs[i];
        out.hip = toWorld(pose.position, pose.rotation, leg.hip);
        out.base = toWorld(pose.position, pose.rotation, base);
        out.knee = toWorld(pose.position, pose.rotation, knee);
        out.ankle = toWorld(pose.position, pose.rotation, ankle);
        out.foot = toWorld(pose.position, pose.rotation, leg.neutral);
        out.grip = 1;
        out.contactNormal = {0, -1};
        out.mode = FootMode::Stance;
    }
    return pose;
}

GaitParams gaitParams(const Rig& rig, double speedMps, const GaitOptions& options) {
    const GaitTuning& gait = rig.tuning.gait;
    const double v = speedMps;
    const double h = rig.hipHeightCm / 100;
    const double Fr = v * v / (earthGravity * h);
    const double swingAtSizeOne = options.swingSeconds != 0 ? options.swingSeconds : gait.swingSeconds;
    const double Tsw0 = std::max(gait.minSwingSeconds, swingAtSizeOne * std::sqrt(rig.size));
    const double stepMax = options.stepShare != 0 ? options.stepShare * rig.reachCm : rig.stepMaxCm;

    // The slowest cycle is that of the slowest Froude number: slower, the steps shorten at that cycle.
    const double Tmax = std::max(gait.strideFactor * std::pow(gait.slowestFroude, gait.strideExponent) * h /
                                     std::sqrt(gait.slowestFroude * earthGravity * h),
                                 Tsw0 / (1 - gait.dutyWalk));
    // The stride by Alexander's law (cm); the stance's part of it no longer than the legs' room.
    const double lamA = gait.strideFactor * std::pow(std::max(Fr, 1e-9), gait.strideExponent) * h * 100;
    double Tst = v > 1e-4 ? std::min(stepMax, std::max(0.0, lamA - 100 * v * Tsw0)) / (100 * v)
                          : std::numeric_limits<double>::infinity();
    double Tsw = std::min(Tsw0, Tst);
    double T = Tst + Tsw;
    if (T > Tmax) {
        T = Tmax;
        Tst = T - Tsw;
    }

    // On continuous ground the legs may leave in pairs. Give the swinging leg time to
    // fold and reach forward as the stance shortens. At full speed one cycle is about
    // 0.25 s at size one, with 0.075 s of purchase and a short suspension.
    if (options.openGround && v > 1e-4) {
        const double purchase = std::min(0.97 * rig.reachCm, 1.62 * stepMax);
        const double period = std::max(0.25 * std::sqrt(rig.size), 1.6 * Tsw0);
        Tst = std::min(std::max(Tst, Tsw0), purchase / (100 * v));
        Tsw = std::max(Tsw0, period - Tst);
        T = Tst + Tsw;
    }

    // The lag is no less than the swing's share: two legs are up at once only when they are diagonal
    // ones, from the regular crawl at duty 0.75 to 0.8 to the trot's 0.5.
    const double duty = Tst / T;
    GaitParams out;
    out.froude = Fr;
    out.trotBlend = math::smoothstep((gait.dutyWalk - duty) / (gait.dutyWalk - gait.dutyTrot));
    out.gallopBlend = options.openGround ? math::smoothstep((0.5 - duty) / 0.12) : 0;
    out.dutyFactor = duty;
    out.lag = math::clamp(1 - duty, gait.lagWalk, gait.lagTrot);
    out.strideCm = 100 * v * T;
    out.cycleSeconds = T;
    out.longestCycleSeconds = Tmax;
    out.stanceSeconds = Tst;
    out.swingSeconds = Tsw;
    // Standing, its feet are put back under it one at a time, each its swing and a pause after it.
    out.restCycleSeconds = Tsw0 / (1 - gait.dutyWalk);
    out.kind = duty >= 0.745 ? GaitKind::Crawl : duty > 0.6 ? GaitKind::Walk : GaitKind::Trot;
    if (out.gallopBlend > 0) {
        out.kind = GaitKind::Gallop;
    }
    return out;
}

} // namespace prkos::crawler
