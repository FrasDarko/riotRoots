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

/// The pose the layers begin with: the shape of her state, or the generators' own pose.
void Composer::layBase(const Moment& now, Draft& draft) {
    const LayerSettings& layers = animation_->layers;
    draft.shape = shapeOf(now);
    balance_.step(animation_->balance, {.state = now.state,
                                        .risePerJump = now.risePerJump,
                                        .alongPerRun = now.alongPerRun,
                                        .toLeft = draft.stance.toLeft,
                                        .strikes = now.strike.has_value(),
                                        .betweenWalls = now.leap.betweenWalls,
                                        .otherFirst = now.leap.other,
                                        .seconds = now.seconds});
    if (draft.shape) {
        balance_.apply(animation_->balance, layers.weight(Layer::Alive), *draft.shape);
    }
    NeutralPose& pose = draft.pose;
    pose = draft.shape ? posed(*body_, *draft.shape, standingCm_, draft.stance.turn)
                       : neutralOf(*body_, now.generated, now.box);
    if (now.state == State::Roll && now.outOfFall) {
        // A diagonal roll takes her over one shoulder, leaving room for the tucked head.
        pose = facing(pose, -38, 0);
    }
    if (!draft.shape) {
        const math::Quat back = math::rotY(draft.stance.turnedAsideDeg * std::numbers::pi / 180);
        pose.local[biped::Pelvis] = back * pose.local[biped::Pelvis];
        pose.pelvisCm = math::rotate(back, pose.pelvisCm);
    }
    draft.letsGo = letGo(now);
    pose.curl = now.generated.curl;
    pose.breath = now.generated.breath;
    pose.hairBend = now.generated.hairBend;
}

/// Whether the base pose is another one than a moment ago though her state is not: a generator went over to
/// it by itself.
bool Composer::jumped(const NeutralPose& base, bool leapsOn, double seconds) {
    const auto joints = jointsCm(*body_, base);
    // (a limb that goes on as fast as it went is no other pose)
    auto expected = baseWas_;
    for (std::size_t i = 0; i < expected.size(); ++i) {
        expected[i] = expected[i] + baseSpeeds_[i] * seconds;
    }
    const double most = changedCmPerSecond * seconds;
    const bool afresh =
        !leapsOn && farthestCm(joints, baseWas_) > most && farthestCm(joints, expected) > most;
    for (std::size_t i = 0; i < expected.size(); ++i) {
        baseSpeeds_[i] = afresh ? math::Vec3{} : (joints[i] - baseWas_[i]) * (1 / seconds);
    }
    baseWas_ = joints;
    return afresh;
}

/// A new state, strike or base pose is gone over to from the pose drawn last. @param afresh See `jumped`.
void Composer::goOver(const Moment& now, bool leapsOn, bool afresh, Draft& draft) {
    if (last_ && draft.strikes) {
        change_.start(*body_, *last_, draft.pose, secondsInto(swing_.shown()),
                      draft.inTime ? Transition::Pace::InTime : Transition::Pace::Unhurried);
        inertia_.restart();
    } else if (last_ &&
               (now.state != state_ || (now.state == State::Leap && !leapsOn) || afresh || draft.letsGo)) {
        const bool sink = !inAir(now.state) && now.state != State::Wall && now.state != State::Roll;
        change_.start(*body_, *last_, draft.pose, secondsInto(now.state),
                      sink ? Transition::Pace::ArmsAfter
                      : now.state == State::Leap || now.state == State::PushOff
                          ? Transition::Pace::ArmsApart
                          : Transition::Pace::Unhurried);
        inertia_.restart();
    }
    state_ = now.state;
    leapsOther_ = now.leap.other;
    draft.changing = last_ ? animation_->layers.weight(Layer::Transition) : 0;
    if (draft.changing > 0) {
        change_.apply(draft.pose, draft.changing);
    }
}

void Composer::limitJoints(NeutralPose& pose) const {
    limitLimbs(*body_, animation_->limits, animation_->layers.weight(Layer::Limits), pose);
}

/// What her joints were doing goes on for a moment, and nothing goes faster than a body can.
void Composer::carryOn(const Moment& now, Draft& draft) {
    if (draft.changing > 0) {
        InertiaRules rules = animation_->inertia;
        rules.settleSeconds *= draft.inTime ? .3 : 1;
        inertia_.apply(*body_, rules, draft.at.yawDeg, now.seconds, draft.changing, draft.pose);
        if (now.state == State::Leap && !now.strike) {
            followArms(*body_, *last_, lastYawDeg_, draft.at.yawDeg, draft.seconds, draft.changing,
                       draft.pose);
        }
        lowerHips(now, draft.at, true, draft.pose);
        limitJoints(draft.pose); // (what is carried on stops where the joint does)
        limitWay(draft.pose, draft.at, draft.changing, draft.seconds, now.strike.has_value());
    }
    last_ = draft.pose;
    lastYawDeg_ = draft.at.yawDeg;
    lastAt_ = draft.at;
    lastWas_ = aboutCentre(*body_, draft.pose, draft.at);
    inertia_.drawn(draft.pose, draft.at.yawDeg, now.seconds);
}

/// Out of the ground, or down on it: see `raisedUnits`.
void Composer::raise(const Moment& now, Draft& draft) {
    const double unit = body_->unitsPerCm();
    const double least = draft.rolls ? depthOf(now, placed(*body_, draft.pose, draft.at)) / unit : -1e9;
    InertiaRules lifts = animation_->inertia;
    lifts.settleSeconds *= draft.rolls ? .3 : 1; // (a quick roll has no time to float over the ground)
    draft.at.box.y -= inertia_.lifted(lifts, raisedUnits(draft.pose, draft.at, now) / unit, now.seconds,
                                      draft.changing, least) *
                      unit;
}

/// The arm with the bat, on its arc in a strike.
void Composer::layBat(const Moment& now, Draft& draft) {
    const LayerSettings& layers = animation_->layers;
    bat_.apply(*body_, animation_->arcs, animation_->strike,
               {.at = draft.at,
                .box = now.box,
                .strike = now.strike,
                .spinDegPerSecond = now.spinDegPerSecond * layers.weight(Layer::Spin),
                .batSide = batSide_,
                .turnDeg = draft.stance.turn.bodyDeg,
                .shoulderDeg = swing_.shoulderDeg(),
                .legsFree = inAir(now.state),
                .ground = now.ground,
                .weight = layers.weight(Layer::Bat),
                .seconds = now.seconds},
               draft.pose);
}

/// A roll out of a fall lies on the ground as it is drawn, limbs that come behind and all.
void Composer::lieOnGround(const Moment& now, Draft& draft) {
    leans_ = draft.rolls && !now.strike ? std::min(1., leans_ + now.seconds / settleSeconds) : 0;
    if (!draft.rolls) {
        return;
    }
    // (a limb that comes behind lifts her less, or more: what is drawn lies on the ground)
    if (!now.strike) { // (in a strike the bat has its place against the box)
        const double unit = body_->unitsPerCm();
        const double deep = depthOf(now, placed(*body_, draft.pose, draft.at)) / unit;
        const double lies = deep > 0 ? deep : deep * math::smoothstep(rests_) * draft.changing;
        draft.at.box.y -= lies * unit;
        inertia_.lift(lies);
    }
    detail::armsOverGround(*body_, now.landsIn == 0. ? now.ground : std::nullopt, now.box.y, draft.at,
                           {math::smoothstep(leans_), 1}, draft.pose);
}

/// The pose as it is drawn, turned over and put where she is; the next one goes on from it.
void Composer::finish(const Moment& now, const Draft& draft) {
    for (std::size_t i = 0; i < finalSpeeds_.size() && final_ && now.seconds > 0; ++i) {
        finalSpeeds_[i] = Inertia::speedOf(final_->local[i], draft.pose.local[i], now.seconds);
    }
    final_ = draft.pose;
    finalAt_ = draft.at;
    armStretch_ = draft.pose.batArmStretch;
    drawn_ = placed(*body_, draft.pose, draft.at);
    const double unit = body_->unitsPerCm();
    centre_ = {draft.at.box.x + draft.pose.centreCm.x * unit, draft.at.box.y - draft.pose.centreCm.y * unit,
               -draft.pose.centreCm.z * unit};
}

void Composer::layHair(const Moment& now) {
    const double weight = animation_->layers.weight(Layer::Secondary);
    if (weight <= 0) {
        return;
    }
    const rig::BoneState& head = drawn_.bones[biped::Head];
    const double bend = hair_.follow(animation_->hair, head.end * (.01 / body_->unitsPerCm()),
                                     math::rotate(head.rotation, {1, 0, 0}), now.seconds);
    drawn_.hairBend = math::lerp(drawn_.hairBend, bend, weight);
}

// The layers in their order. `time` is told after each which one the time since the last call was for.
const biped::Solved& Composer::compose(const Moment& now) {
    CostLaps time(costs_);
    const LayerSettings& layers = animation_->layers;
    Draft draft{.stance = stanceAt(now), .seconds = std::max(now.seconds, shortestFrame)};
    draft.at = {.box = now.box,
                .yawDeg = draft.stance.yawDeg,
                .spinRad = now.spinDeg * layers.weight(Layer::Spin) * std::numbers::pi / 180};
    batSide_ = draft.stance.toLeft ? 1 : -1;
    time.went(Layer::Facing);

    layBase(now, draft);
    change_.advance(now.seconds);
    // (nor is a leap another pose, whose shape goes with her half turn: see `hold`)
    const bool leapsOn = now.state == State::Leap && state_ == State::Leap && now.leap.other == leapsOther_;
    const bool afresh = jumped(draft.pose, leapsOn, draft.seconds);
    time.went(Layer::Base);

    draft.strikes = layStrike(now, draft.stance, draft.shape, draft.pose);
    // (the wind-up and the contact cannot be late: the contact is when it is)
    draft.inTime = swing_.shown() && swing_.shown()->phase != SwingPhase::FollowThrough;
    time.went(Layer::SwingBody);

    alive_.step(animation_->alive,
                {.state = now.state, .strikes = now.strike.has_value(), .seconds = now.seconds});
    alive_.apply(animation_->alive, layers.weight(Layer::Alive), draft.pose);
    shifts_ = alive_.shifts(animation_->alive, awayFromWall(now), layers.weight(Layer::Alive));
    time.went(Layer::Alive);

    contacts_.place(*body_, contactsAt(now));
    lowerHips(now, draft.at, false, draft.pose);
    time.went(Layer::Contacts);

    goOver(now, leapsOn, afresh, draft);
    time.went(Layer::Transition);
    limitJoints(draft.pose);
    time.went(Layer::Limits);
    carryOn(now, draft);
    time.went(Layer::Transition);

    draft.rolls = now.state == State::Roll && now.outOfFall && layers.weight(Layer::Contacts) > 0;
    raise(now, draft);
    time.went(Layer::Contacts);
    layBat(now, draft);
    time.went(Layer::Bat);
    limitTrunk(*body_, animation_->limits, layers.weight(Layer::Limits), draft.pose);
    limitLook(*body_, animation_->limits, layers.weight(Layer::Limits), draft.pose);
    time.went(Layer::Limits);
    holdContacts(now, draft.at, contacts_, draft.pose);
    time.went(Layer::Contacts);
    late_ = hold(now, draft.at, draft.pose);
    lieOnGround(now, draft);
    time.went(Layer::Transition);

    finish(now, draft);
    time.went(Layer::Spin);
    layHair(now);
    time.went(Layer::Secondary);
    return drawn_;
}
} // namespace prkos::layers
