#include "prkos/motion/layers/composer.hpp"

#include "limbs.hpp"
#include "overGround.hpp"
#include "prkos/math/easing.hpp"
#include "prkos/math/quaternion.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace prkos::layers {
namespace {
// How fast a joint goes against the middle of the box. The feet of a sprint stay well below both.
constexpr double changedCmPerSecond = 1700; ///< Faster: a generator went over to another pose by itself.
constexpr double fastestCmPerSecond = 2150; ///< No joint is drawn faster than this.
constexpr double shortestFrame = 1. / 240;
/// A limb that came behind is there again within a few of these; nearer than `hardlyCm` it is there.
constexpr double catchesUpSeconds = .03, hardlyCm = .3;
/// How long it takes her to come down on the ground for a roll, and to leave it again.
constexpr double settleSeconds = .08;

/// The end of every bone from the point she turns over about, as she is placed, cm.
std::array<math::Vec3, biped::boneCount> aboutCentre(const biped::Body& body, const NeutralPose& pose,
                                                     const Placement& at) {
    const math::Quat turned = frameOf(at);
    auto joints = jointsCm(body, pose);
    for (math::Vec3& joint : joints) {
        joint = math::rotate(turned, joint - pose.centreCm);
    }
    return joints;
}
/// The way off the wall she is on, in the level.
double awayFromWall(const Moment& now) {
    const double facing = now.turnsToDeg.value_or(now.yawDeg); // (it is behind her)
    return std::cos(facing * std::numbers::pi / 180) > 0 ? 1 : -1;
}
double approach(double value, double target, double by) {
    return value < target ? std::min(target, value + by) : std::max(target, value - by);
}

// During a half turn the position of a hand changes both with the yaw and with its sweep
// around the shoulder. Follow the sweep in the level, so the two speeds do not add up.
void followArms(const biped::Body& body, const NeutralPose& last, double yawBefore, double yaw,
                double seconds, double weight, NeutralPose& pose) {
    constexpr double followSeconds = .018;
    const double behind = weight * std::exp(-seconds / followSeconds);
    const auto back = math::rotY((yawBefore - yaw) * std::numbers::pi / 180);
    const detail::Turned was(body, last.local);
    detail::Turned now(body, pose.local);
    for (const auto side : biped::sides) {
        const auto upper = biped::sided(biped::UpperarmR, side);
        now.set(upper, math::slerp(now[upper], back * was[upper], behind));
        for (auto part : {biped::ForearmR, biped::HandR}) {
            const auto bone = biped::sided(part, side);
            now.local[bone] = math::slerp(now.local[bone], last.local[bone], behind);
        }
    }
    pose.local = now.local;
}
} // namespace

Composer::Composer(const biped::Body& body, const Animation& animation)
    : body_(&body), animation_(&animation), standingCm_(standingCentreCm(body)) {}

std::optional<Shape> Composer::shapeOf(const Moment& now) const {
    const auto shape = [&](ShapeName name, ShapeName next) {
        const double drift = animation_->air.drift * through(animation_->air, now.state, now.risePerJump);
        return between(animation_->shapes[name], animation_->shapes[next], drift);
    };
    switch (now.state) {
    case State::PushOff:
        return now.leap.other ? otherArmFirst(otherLegFirst(shape(ShapeName::PushOff, ShapeName::Rise)))
                              : shape(ShapeName::PushOff, ShapeName::Rise);
    case State::Leap:
        return leapShape(animation_->shapes, now.leap);
    case State::Rise:
        return shape(ShapeName::Rise, ShapeName::Middle);
    case State::Middle:
        return shape(ShapeName::Middle, ShapeName::Reach);
    case State::Reach: {
        const auto& reach = animation_->shapes[ShapeName::Reach];
        // Gather the legs before a hard landing. Keep the arms out until the feet touch.
        constexpr double gatherSeconds = .105;
        if (!now.landsIn || *now.landsIn >= gatherSeconds || now.risePerJump >= -1) {
            return reach;
        }
        const double gather = math::smoothstep(1 - *now.landsIn / gatherSeconds) *
                              math::smoothstep((-now.risePerJump - 1) / .4);
        return between(reach, animation_->shapes[ShapeName::Landing], gather);
    }
    case State::Cartwheel:
        return animation_->shapes[ShapeName::Cartwheel];
    case State::Tuck:
        return animation_->shapes[ShapeName::Tuck];
    case State::Roll:
        return animation_->shapes[ShapeName::Roll];
    case State::Landing:
        return animation_->shapes[ShapeName::Landing];
    default:
        return std::nullopt;
    }
}

Composer::Stance Composer::stanceAt(const Moment& now) const {
    const FacingRules& rules = animation_->facing;
    const double weight = animation_->layers.weight(Layer::Facing);
    const double facing = now.generated.yawDeg + (now.yawDeg - now.generated.yawDeg) * weight;
    // (toward the viewer from either side, and not at all while she faces the viewer in the middle of a turn)
    const double toViewer = -weight * std::cos(facing * std::numbers::pi / 180);
    Stance out{.planeDeg = facing,
               .yawDeg = facing + toViewer * now.asideDeg,
               .toLeft = now.turnsToDeg.value_or(facing) < -90};
    // Her chest to the viewer she is the same whichever way she goes: the plane is the picture's.
    constexpr double chestToViewer = 45;
    if (now.state == State::Cartwheel && rules.cartwheel > chestToViewer) {
        out.planeDeg = 0;
        out.toLeft = false;
    }
    out.turn = {.bodyDeg = out.yawDeg - out.planeDeg,
                .headDeg = facing + toViewer * std::min(now.asideDeg, rules.head) - out.planeDeg};
    out.turnedAsideDeg =
        weight * std::cos(now.generated.yawDeg * std::numbers::pi / 180) * now.generatedAsideDeg;
    return out;
}

double Composer::secondsInto(State state) const {
    const TransitionTimes& t = animation_->transitions;
    switch (state) {
    case State::Idle:
        return inAir(state_) ? t.landing : t.idle;
    case State::Run:
    case State::Slope:
        return inAir(state_) ? t.landing : t.run;
    case State::Wall:
        return t.wall;
    case State::Roll:
        return t.roll;
    case State::Landing:
        return t.landing;
    case State::PushOff:
        return t.pushOff;
    case State::Leap:
        return t.leap;
    case State::Cartwheel:
        return t.cartwheel;
    case State::Tuck:
    case State::Ledge:
    case State::Over:
        return t.tuck;
    case State::Rise:
        return t.rise;
    case State::Middle:
    case State::Reach:
        return t.fall;
    }
    return 0;
}

double Composer::secondsInto(const std::optional<SwingBody::Shown>& swing) const {
    const TransitionTimes& t = animation_->transitions;
    if (!swing) {
        return t.afterSwing;
    }
    return swing->phase == SwingPhase::WindUp    ? t.windUp
           : swing->phase == SwingPhase::Contact ? t.contact
                                                 : t.followThrough;
}

/// The body's part in a strike. @return Whether it changed its shape for it.
bool Composer::layStrike(const Moment& now, const Stance& stance, const std::optional<Shape>& shape,
                         NeutralPose& pose) {
    const double weight = animation_->layers.weight(Layer::SwingBody);
    const auto before = swing_.shown();
    constexpr double d2r = std::numbers::pi / 180;
    const bool faces = now.strike && stance.toLeft == (now.strike->side < 0);
    const double left = now.strike ? -now.strike->seconds : 0;
    const double turned =
        (now.spinDeg + left * now.spinDegPerSecond) * d2r * animation_->layers.weight(Layer::Spin);
    swing_.follow(animation_->swingBody, weight > 0 ? now.strike : std::nullopt,
                  now.strike ? turned * now.strike->side : 0, faces, now.seconds);
    swing_.apply(*body_, animation_->swings, animation_->swingBody,
                 {.state = now.state,
                  .shape = shape ? &*shape : nullptr,
                  .open = &animation_->shapes[ShapeName::Cartwheel],
                  .centreCm = standingCm_,
                  .feetHeld = footHolds(now.state) && animation_->layers.weight(Layer::Contacts) > 0,
                  .turn = stance.turn,
                  .batArm = animation_->layers.weight(Layer::Bat) < 1,
                  .weight = weight},
                 pose);
    return swing_.shown() != before;
}

/// Neither the trunk nor the bat's arm is drawn faster than it may go: what the turn over leaves is shared
/// by the pose and the facing. In a strike the arm goes its own way, and only what turns all of her counts.
/// (Head and limbs come after the trunk, see `hold`.)
void Composer::limitWay(NeutralPose& pose, Placement& at, double weight, double seconds, bool strikes) {
    const NeutralPose wanted = pose;
    const double yaw = at.yawDeg, most = fastestCmPerSecond * seconds / weight;
    const bool turnsArm = strikes && final_;
    const auto armWas = turnsArm ? aboutCentre(*body_, *final_, finalAt_) : lastWas_;
    double share = 1;
    for (int tries = 0; tries < 6; ++tries) { // (a joint goes round, not straight: each share is a guess)
        const auto joints = aboutCentre(*body_, pose, at);
        const auto arm = turnsArm ? aboutCentre(*body_, *final_, at) : joints;
        double way = 0;
        for (const biped::Bone bone : {biped::Pelvis, biped::Spine1, biped::Spine2, biped::Spine3}) {
            way = std::max(way, math::length(joints[bone] - lastWas_[bone]));
        }
        for (const biped::Bone bone : {biped::ClavicleR, biped::UpperarmR, biped::ForearmR, biped::HandR}) {
            way = std::max(way, math::length(arm[bone] - armWas[bone]));
        }
        if (way <= most) {
            return;
        }
        share *= std::min(.9, .98 * most / way);
        pose = between(*last_, wanted, share);
        at.yawDeg = lastYawDeg_ + (yaw - lastYawDeg_) * share;
    }
}

/// How deep a pose is in the ground, world units. In the air a roll goes with the box; and the arms of
/// one out of a fall, which give way, do not lift her.
double Composer::depthOf(const Moment& now, const biped::Solved& her) const {
    return biped::depthInGround(*body_, her, now.landsIn == 0. ? now.ground : std::nullopt, now.box.y,
                                !(now.state == State::Roll && now.outOfFall));
}

/// How far she is raised for the ground: a roll and a landing rest on it; coming down, with
/// something left of a turn and between two poses she is kept out of it.
double Composer::raisedUnits(const NeutralPose& pose, const Placement& at, const Moment& now) {
    const double by = animation_->layers.weight(Layer::Transition) > 0 ? now.seconds / settleSeconds : 1;
    rests_ = approach(rests_, now.state == State::Roll || now.state == State::Landing ? 1 : 0, by);
    // (coming down the legs reach further than the ground is, and between two poses a foot can too)
    const bool turns = now.turning && animation_->layers.weight(Layer::Spin) > 0;
    const bool changes =
        animation_->layers.weight(Layer::Transition) > 0 && (change_.left() > 0 || settling());
    // (on steep ground the generators know best how near she lies to it)
    // With the legs already gathering, lifting the whole body too early makes it hover on the way down.
    constexpr double reachSeconds = .055;
    const double lead = now.state == State::Reach ? reachSeconds : settleSeconds;
    const bool near = now.landsIn && *now.landsIn < lead && now.state != State::Slope;
    stands_ = approach(stands_, near && (turns || changes || inAir(now.state)) ? 1 : 0, 2 * by);
    if (rests_ <= 0 && stands_ <= 0) {
        return 0;
    }
    const auto depth = [&](const biped::Solved& her) { return depthOf(now, her); };
    const double rests = math::smoothstep(rests_), stands = math::smoothstep(stands_);
    const double deep = depth(placed(*body_, pose, at));
    double inGround = deep;
    if (stands > 0 && footHolds(now.state)) { // (feet that are held are out of it, however low the body is)
        // (the generators' own feet are a little in it where it is rough)
        const double usual = std::max(0., depth(now.generated));
        inGround = 0;
        for (int round = 0; round < 2; ++round) { // (raised, she still reaches down for her feet's places)
            NeutralPose held = pose;
            Contacts tried = contacts_;
            Placement raised = at;
            raised.box.y -= inGround;
            holdContacts(now, raised, tried, held);
            hold(now, raised, held);
            inGround += std::max(0., depth(placed(*body_, held, raised)) - usual);
        }
    }
    return rests * deep + (1 - rests) * stands * std::max(0., inGround);
}

/// Turned against the generators' pose her hips are elsewhere, and a leg that was just long enough no longer
/// is: the hips come down until both feet can stay where they stand. Carried on they lag behind as well, and
/// a leg about straight snaps: `bent`, a knee keeps the bend the generators give it.
void Composer::lowerHips(const Moment& now, const Placement& at, bool bent, NeutralPose& pose) const {
    const double weight = animation_->layers.weight(Layer::Contacts);
    if (!footHolds(now.state) || now.state == State::Wall || weight <= 0) {
        return;
    }
    constexpr double mostCm = 12, byTheHeel = 1.5; // (the rest the heel does)
    constexpr double straight = .96, sways = 1;
    const biped::Solved own = placed(*body_, pose, at);
    const double unit = body_->unitsPerCm();
    double down = 0;
    for (const biped::Side side : biped::sides) {
        const biped::Bone thigh = biped::sided(biped::ThighR, side),
                          shank = biped::sided(biped::ShankR, side);
        const double most = math::length(body_->bone(thigh).to) + math::length(body_->bone(shank).to);
        const double usual =
            math::length(now.generated.bones[shank].end - now.generated.bones[thigh].start) / unit;
        const double leg = bent ? std::min(most, std::max(usual + sways, straight * most)) : most + byTheHeel;
        const math::Vec3 way = (contacts_.ankleAt(*body_, side) - own.bones[thigh].start) * (1 / unit);
        down = std::max(down, way.y - std::sqrt(std::max(0., leg * leg - way.x * way.x - way.z * way.z)));
    }
    // (coming to the ground the way down is the change's)
    pose.pelvisCm.y -= std::min(down, mostCm) * weight * (bent ? 1 - change_.left() : 1);
}

Contacts::Moment Composer::contactsAt(const Moment& now) const {
    return {.generated = now.generated,
            .state = now.state,
            .box = now.box,
            .support = now.support,
            .strikes = now.strike.has_value(),
            .ground = now.ground,
            .shifts = shifts_,
            .weight = animation_->layers.weight(Layer::Contacts),
            .seconds = now.seconds};
}

/// What stands or holds, back at its place.
void Composer::holdContacts(const Moment& now, const Placement& at, Contacts& contacts,
                            NeutralPose& pose) const {
    contacts.apply(*body_, animation_->contacts, contactsAt(now), at, pose);
}

/// Head and limbs no faster than they may go. @return How far each comes behind.
Late Composer::hold(const Moment& now, const Placement& at, NeutralPose& pose) const {
    const double weight = animation_->layers.weight(Layer::Transition);
    if (!final_ || weight <= 0) {
        return {};
    }
    // Let the limbs lag a fast change of direction, especially as the hand leaves the wall.
    // Once upright, ease that drag away before touchdown so the feet can meet the ground.
    const double seconds = std::max(now.seconds, shortestFrame);
    constexpr double freeCmPerSecond = 1100, fastYawDegPerSecond = 360, tiltedDeg = 15, plantSeconds = .12;
    double brake = 0;
    if (!now.strike) {
        if (now.state == State::PushOff) {
            brake = change_.left();
        } else if (now.state == State::Middle || now.state == State::Reach) {
            const double yawSpeed = std::abs(std::remainder(at.yawDeg - finalAt_.yawDeg, 360.)) / seconds;
            const double tilt = std::abs(std::remainder(now.spinDeg, 360.));
            const double free = std::max(math::smoothstep(tilt / tiltedDeg),
                                         math::smoothstep(now.landsIn.value_or(1.) / plantSeconds));
            brake = math::smoothstep(yawSpeed / fastYawDegPerSecond) * free;
        }
    }
    const double most = math::lerp(fastestCmPerSecond, freeCmPerSecond, brake) * seconds;
    Late still{};
    if (inAir(now.state)) { // (on the ground a foot has to be there when it stands)
        for (std::size_t i = 0; i < still.size(); ++i) {
            const double left = late_[i] * std::exp(-now.seconds / catchesUpSeconds);
            still[i] = left > hardlyCm ? left : 0;
        }
    }
    return holdBack(*body_, *final_, finalAt_, at, most / weight, still, pose);
}

/// The change of shape in which a limb is let go begins from where it was held. @return Whether one is.
bool Composer::letGo(const Moment& now) {
    const auto freed = contacts_.letGo(now.state, now.support, now.strike.has_value());
    if (freed.none() || !final_ || !last_) {
        return false;
    }
    const detail::Turned drawn(*body_, final_->local);
    const auto asDrawn = [&](NeutralPose& pose) {
        detail::Turned kept(*body_, pose.local);
        for (int bone = 0; bone < biped::boneCount; ++bone) { // (a bone comes after its parent)
            if (freed.test(std::size_t(bone))) {
                kept.set(bone, drawn[bone]);
            }
        }
        pose.local = kept.local;
    };
    asDrawn(*last_);
    if (bat_.lastPose()) {
        asDrawn(*bat_.lastPose());
    }
    lastWas_ = aboutCentre(*body_, *last_, lastAt_);
    for (int bone = 0; bone < biped::boneCount; ++bone) {
        if (freed.test(std::size_t(bone))) {
            inertia_.drawn(biped::Bone(bone), last_->local[std::size_t(bone)],
                           finalSpeeds_[std::size_t(bone)]);
        }
    }
    return true;
}

const biped::Solved& Composer::compose(const Moment& now) {
    CostLaps time(costs_);
    const LayerSettings& layers = animation_->layers;
    const double spin = layers.weight(Layer::Spin);
    const Stance stance = stanceAt(now);
    Placement at{
        .box = now.box, .yawDeg = stance.yawDeg, .spinRad = now.spinDeg * spin * std::numbers::pi / 180};
    batSide_ = stance.toLeft ? 1 : -1;
    time.went(Layer::Facing);
    std::optional<Shape> shape = shapeOf(now);
    balance_.step(animation_->balance, {.state = now.state,
                                        .risePerJump = now.risePerJump,
                                        .alongPerRun = now.alongPerRun,
                                        .toLeft = stance.toLeft,
                                        .strikes = now.strike.has_value(),
                                        .betweenWalls = now.leap.betweenWalls,
                                        .otherFirst = now.leap.other,
                                        .seconds = now.seconds});
    if (shape) {
        balance_.apply(animation_->balance, layers.weight(Layer::Alive), *shape);
    }
    NeutralPose pose =
        shape ? posed(*body_, *shape, standingCm_, stance.turn) : neutralOf(*body_, now.generated, now.box);
    if (now.state == State::Roll && now.outOfFall) {
        // A diagonal roll takes her over one shoulder, leaving room for the tucked head.
        pose = facing(pose, -38, 0);
    }
    if (!shape) {
        const math::Quat back = math::rotY(stance.turnedAsideDeg * std::numbers::pi / 180);
        pose.local[biped::Pelvis] = back * pose.local[biped::Pelvis];
        pose.pelvisCm = math::rotate(back, pose.pelvisCm);
    }
    const bool lets = letGo(now);
    pose.curl = now.generated.curl;
    pose.breath = now.generated.breath;
    pose.hairBend = now.generated.hairBend;
    change_.advance(now.seconds);
    const double seconds = std::max(now.seconds, shortestFrame);
    const auto joints = jointsCm(*body_, pose);
    // (a limb that goes on as fast as it went is no other pose)
    auto expected = baseWas_;
    for (std::size_t i = 0; i < expected.size(); ++i) {
        expected[i] = expected[i] + baseSpeeds_[i] * seconds;
    }
    // (nor is a leap, whose shape goes with her half turn: see `hold`)
    const bool leapsOn = now.state == State::Leap && state_ == State::Leap && now.leap.other == leapsOther_;
    const bool afresh = !leapsOn && farthestCm(joints, baseWas_) > changedCmPerSecond * seconds &&
                        farthestCm(joints, expected) > changedCmPerSecond * seconds;
    for (std::size_t i = 0; i < expected.size(); ++i) {
        baseSpeeds_[i] = afresh ? math::Vec3{} : (joints[i] - baseWas_[i]) * (1 / seconds);
    }
    baseWas_ = joints;
    time.went(Layer::Base);
    const bool strikes = layStrike(now, stance, shape, pose);
    time.went(Layer::SwingBody);
    alive_.step(animation_->alive,
                {.state = now.state, .strikes = now.strike.has_value(), .seconds = now.seconds});
    alive_.apply(animation_->alive, layers.weight(Layer::Alive), pose);
    shifts_ = alive_.shifts(animation_->alive, awayFromWall(now), layers.weight(Layer::Alive));
    time.went(Layer::Alive);
    contacts_.place(*body_, contactsAt(now));
    lowerHips(now, at, false, pose);
    time.went(Layer::Contacts);
    // (the wind-up and the contact cannot be late: the contact is when it is)
    const auto& swing = swing_.shown();
    const bool inTime = swing && swing->phase != SwingPhase::FollowThrough;
    if (last_ && strikes) {
        change_.start(*body_, *last_, pose, secondsInto(swing),
                      inTime ? Transition::Pace::InTime : Transition::Pace::Unhurried);
        inertia_.restart();
    } else if (last_ && (now.state != state_ || (now.state == State::Leap && !leapsOn) || afresh || lets)) {
        const bool sink = !inAir(now.state) && now.state != State::Wall && now.state != State::Roll;
        change_.start(*body_, *last_, pose, secondsInto(now.state),
                      sink ? Transition::Pace::ArmsAfter
                      : now.state == State::Leap || now.state == State::PushOff
                          ? Transition::Pace::ArmsApart
                          : Transition::Pace::Unhurried);
        inertia_.restart();
    }
    state_ = now.state;
    leapsOther_ = now.leap.other;
    const double changing = last_ ? layers.weight(Layer::Transition) : 0;
    if (changing > 0) {
        change_.apply(pose, changing);
    }
    time.went(Layer::Transition);
    const auto limit = [&] { limitLimbs(*body_, animation_->limits, layers.weight(Layer::Limits), pose); };
    limit();
    time.went(Layer::Limits);
    if (changing > 0) {
        InertiaRules rules = animation_->inertia;
        rules.settleSeconds *= inTime ? .3 : 1;
        inertia_.apply(*body_, rules, at.yawDeg, now.seconds, changing, pose);
        if (now.state == State::Leap && !now.strike) {
            followArms(*body_, *last_, lastYawDeg_, at.yawDeg, seconds, changing, pose);
        }
        lowerHips(now, at, true, pose);
        limit(); // (what is carried on stops where the joint does)
        limitWay(pose, at, changing, seconds, now.strike.has_value());
    }
    last_ = pose;
    lastYawDeg_ = at.yawDeg;
    lastAt_ = at;
    lastWas_ = aboutCentre(*body_, pose, at);
    inertia_.drawn(pose, at.yawDeg, now.seconds);
    time.went(Layer::Transition);
    const double unit = body_->unitsPerCm();
    const bool rolls = now.state == State::Roll && now.outOfFall && layers.weight(Layer::Contacts) > 0;
    const double least = rolls ? depthOf(now, placed(*body_, pose, at)) / unit : -1e9;
    InertiaRules lifts = animation_->inertia;
    lifts.settleSeconds *= rolls ? .3 : 1; // (a quick roll has no time to float over the ground)
    at.box.y -=
        inertia_.lifted(lifts, raisedUnits(pose, at, now) / unit, now.seconds, changing, least) * unit;
    time.went(Layer::Contacts);
    bat_.apply(*body_, animation_->arcs, animation_->strike,
               {.at = at,
                .box = now.box,
                .strike = now.strike,
                .spinDegPerSecond = now.spinDegPerSecond * spin,
                .batSide = batSide_,
                .turnDeg = stance.turn.bodyDeg,
                .shoulderDeg = swing_.shoulderDeg(),
                .legsFree = inAir(now.state),
                .ground = now.ground,
                .weight = layers.weight(Layer::Bat),
                .seconds = now.seconds},
               pose);
    time.went(Layer::Bat);
    limitTrunk(*body_, animation_->limits, layers.weight(Layer::Limits), pose);
    limitLook(*body_, animation_->limits, layers.weight(Layer::Limits), pose);
    time.went(Layer::Limits);
    holdContacts(now, at, contacts_, pose);
    time.went(Layer::Contacts);
    late_ = hold(now, at, pose);
    leans_ = rolls && !now.strike ? std::min(1., leans_ + now.seconds / settleSeconds) : 0;
    if (rolls) {
        // (a limb that comes behind lifts her less, or more: what is drawn lies on the ground)
        if (!now.strike) { // (in a strike the bat has its place against the box)
            const double deep = depthOf(now, placed(*body_, pose, at)) / unit;
            const double lies = deep > 0 ? deep : deep * math::smoothstep(rests_) * changing;
            at.box.y -= lies * unit;
            inertia_.lift(lies);
        }
        detail::armsOverGround(*body_, now.landsIn == 0. ? now.ground : std::nullopt, now.box.y, at,
                               {math::smoothstep(leans_), 1}, pose);
    }
    time.went(Layer::Transition);
    for (std::size_t i = 0; i < finalSpeeds_.size() && final_ && now.seconds > 0; ++i) {
        finalSpeeds_[i] = Inertia::speedOf(final_->local[i], pose.local[i], now.seconds);
    }
    final_ = pose;
    finalAt_ = at;
    armStretch_ = pose.batArmStretch;
    drawn_ = placed(*body_, pose, at); // (turned over and put where she is)
    time.went(Layer::Spin);
    if (const double weight = layers.weight(Layer::Secondary); weight > 0) {
        const rig::BoneState& head = drawn_.bones[biped::Head];
        const double bend = hair_.follow(animation_->hair, head.end * (.01 / body_->unitsPerCm()),
                                         math::rotate(head.rotation, {1, 0, 0}), now.seconds);
        drawn_.hairBend = math::lerp(drawn_.hairBend, bend, weight);
    }
    time.went(Layer::Secondary);
    centre_ = {at.box.x + pose.centreCm.x * unit, at.box.y - pose.centreCm.y * unit, -pose.centreCm.z * unit};
    return drawn_;
}
} // namespace prkos::layers
