// What is laid on the generator's pose: the turn left of a salto, the bat's grip, the hand-over blend,
// the turn's lead, the bat kept clear, the fingers; then (after the style) the swing, the look and the
// striker's track.
#include "prkos/math/easing.hpp"
#include "prkos/motion/biped/bat.hpp"
#include "prkos/motion/rig/ik.hpp"
#include "state.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace prkos::animator::detail {
namespace {

using biped::Side;
constexpr biped::Bone batHand = biped::HandR;
constexpr biped::Bone batForearm = biped::ForearmR;

// Out of the air in the middle of a salto: the turn left goes on to the upright over 0.08-0.3 s, on top of
// the next generator's pose.
void spinCarry(Context& c, biped::Pose& pose) {
    State& S = c.S;
    const bool fromAir = S.prevMode && (*S.prevMode == Move::Air || *S.prevMode == Move::Cartwheel);
    if (fromAir && S.mode != *S.prevMode && S.mode != Move::Wall && S.lastPose &&
        biped::spinOf(*S.lastPose) != 0) {
        const double sp = residualSpin(*S.lastPose);
        if (std::abs(sp) > 0.01) {
            S.spinC = SpinCarry{sp, 0, 0.08 + 0.12 * std::abs(sp) / std::numbers::pi};
        }
    }
    S.prevMode = S.mode;
    if (S.spinC) {
        SpinCarry& k = *S.spinC;
        k.t += c.dt;
        const double u = std::min(1.0, k.t / k.T);
        const double e = 1 - u * u * (3 - 2 * u);
        pose.spin += k.d * e;
        if (e <= 0) {
            S.spinC.reset();
        }
    }
}

// The bat turned in the fingers at a sprint (the gait's gripK): another generator's pose turns it back the
// way it came over 0.25 s, the wrist and the forearm with it from where the aim left them.
void gripStep(Context& c, biped::Pose& pose) {
    State& S = c.S;
    if (pose.gripK) {
        S.gripK = *pose.gripK;
        S.gripAim.reset();
        if (*pose.gripK > 0.001) {
            S.gripAim = GripAim{*pose.gripK, pose.joints[batHand], pose.joints[batForearm]};
        }
        return;
    }
    if (S.gripK == 0) {
        return;
    }
    S.gripK = biped::gripStep(S.gripK, 0, c.dt);
    if (S.gripK > 0) {
        const double w = S.gripAim ? std::min(1.0, S.gripK / S.gripAim->k) : 0;
        for (const biped::Bone id : {batHand, batForearm}) {
            if (pose.hasRotation(id)) {
                pose.joints[id] = rig::quatToParams(c.body.bone(id), pose.rotations[id]);
                pose.clearRotation(id);
            }
            if (w > 0) {
                const rig::JointParams b = pose.joints[id];
                const rig::JointParams& aim = id == batHand ? S.gripAim->hand : S.gripAim->forearm;
                pose.joints[id] = b + (aim - b) * w;
            }
        }
        if (c.S.batIndex >= 0) {
            pose.attachmentDirection[static_cast<std::size_t>(c.S.batIndex)] =
                biped::batGrip(c.body, c.tu(), S.gripK);
        }
        if (!S.gripFree) {
            S.gripFree = GripFree{};
        }
    } else {
        S.gripAim.reset();
    }
}

// A hand-over blend: the upper body (and legs off the ground) from the last pose into the new generator's
// over B.T s; the feet on the ground stay where the generator plants them.
void blendUpper(Context& c, biped::Pose& pose) {
    State& S = c.S;
    if (!S.ubBlend) {
        return;
    }
    UpperBlend& B = *S.ubBlend;
    B.t += c.dt;
    const double w = std::min(1.0, B.t / B.T);
    const double k = w * w * (3 - 2 * w);
    if (k >= 1 || S.mode != B.mode) {
        S.ubBlend.reset();
        return;
    }
    // (the last pose has the turn's lead in it: taken out, added again below)
    if (!B.leadSet) {
        B.lead = S.leadAdd;
        B.leadSet = true;
    }
    if (B.live) {
        biped::IdleInput in;
        in.timeSeconds = S.simT;
        in.yawDeg = S.yaw;
        in.x = c.x;
        in.y = c.y;
        in.exertion = S.exertion;
        in.cheat = c.in.overlay.cheat;
        in.base = c.stand;
        in.crouch = S.crouchK;
        in.anchors = {B.live->anchors[0], B.live->anchors[1]};
        B.from = biped::idle(c.body, c.tu(), B.live->idle, in);
        B.lead = {};
    }
    const biped::Pose pN = pose;
    for (int id = 0; id < biped::boneCount; ++id) {
        if (!((B.ids >> id) & 1U)) {
            continue;
        }
        rig::JointParams a = paramOf(c.body, B.from, id);
        const rig::JointParams b = paramOf(c.body, pose, id);
        if (B.lead[static_cast<std::size_t>(id)] != 0 && !B.from.hasRotation(id)) {
            a.z -= B.lead[static_cast<std::size_t>(id)];
        }
        pose.joints[static_cast<std::size_t>(id)] = a + (b - a) * k;
        pose.clearRotation(id);
    }
    if (B.live) {
        pose.root = math::lerp(B.from.root, pose.root, k);
    }
    if (!B.feet) {
        return;
    }
    // The crouch's hand-overs: the blended legs reach again for the ankles blended in space; the knee's side
    // kept from the blend, the foot turned in space from the one's to the other's.
    const biped::Solved rB = biped::solve(c.body, pose, c.opts);
    const biped::Solved rN = biped::solve(c.body, pN, c.opts);
    if (B.live || !B.fromSolved) {
        B.fromSolved = biped::solve(c.body, B.from, c.opts);
    }
    const biped::Solved& rF = *B.fromSolved;
    for (const Side s : biped::sides) {
        const biped::Bone thigh = biped::sided(biped::ThighR, s);
        const biped::Bone shank = biped::sided(biped::ShankR, s);
        const biped::Bone foot = biped::sided(biped::FootR, s);
        const math::Vec3 tg = math::lerp(rF.bones[shank].end, rN.bones[shank].end, k);
        const math::Vec3 H = rB.bones[thigh].start;
        const rig::LimbRotations ik =
            rig::twoBone(c.body.skeleton(), rB, thigh, shank, tg, rB.bones[shank].start - H, 1);
        pose.setRotation(thigh, ik.upper);
        pose.setRotation(shank, ik.lower);
        pose.joints[thigh] = {};
        pose.joints[shank] = {};
        pose.joints[foot] = {};
        const math::Quat chain = rB.bones[biped::Pelvis].rotation * ik.upper * ik.lower;
        pose.setRotation(foot, math::conjugate(chain) *
                                   math::slerp(rF.bones[foot].rotation, rN.bones[foot].rotation, k));
    }
}

// The turn: head, neck and chest lead (Khobkhun 2023), filtered because the target flips in one frame.
void turnLead(Context& c, biped::Pose& pose) {
    State& S = c.S;
    const double target = S.yawTarget;
    S.lead = S.mode == Move::Roll || S.mode == Move::Cartwheel
                 ? 0
                 : S.lead + (target - S.yaw - S.lead) * (1 - std::exp(-c.dt / 0.04));
    const double diff = S.lead;
    S.leadAdd = {};
    if (std::abs(diff) > 0.5) {
        const auto add = [&](biped::Bone id, double k, double lim) {
            const double v = std::clamp(k * diff, -lim, lim);
            pose.joints[id].z += v;
            S.leadAdd[static_cast<std::size_t>(id)] = v;
        };
        add(biped::Head, 0.35, 40);
        add(biped::Neck, 0.3, 18);
        add(biped::Spine3, 0.15, 14);
        add(biped::Spine2, 0.1, 11);
    }
}

// A generator that does not know the bat is turning: the barrel kept out of the walls and the ground in the
// picture by the wrist, the change let go at the clearance's rate once clear.
void keepBatClear(Context& c, biped::Pose& pose) {
    State& S = c.S;
    if (!S.gripFree) {
        return;
    }
    GripFree& g = *S.gripFree;
    if (!g.hasSmoothed) {
        g.smoothed = g.kept;
        g.hasSmoothed = true;
    }
    for (const biped::Bone id : {batHand, batForearm}) {
        if (pose.hasRotation(id)) {
            pose.joints[id] = rig::quatToParams(c.body.bone(id), pose.rotations[id]);
            pose.clearRotation(id);
        }
    }
    const rig::JointParams h = pose.joints[batHand];
    const rig::JointParams f = pose.joints[batForearm];
    if (!pose.gripK) {
        const auto& solid = c.in.solid;
        const auto& proj = c.in.overlay.projection;
        const double unit = c.unit;
        const auto sv = [&](double xx, double yy) { return solid(xx, yy) ? 1.0 : 0.0; };
        const auto penAt = [&](math::Vec3 centre, double radiusCm) {
            const math::Vec2 xy = proj.project(centre);
            const double r = (radiusCm + 4) * unit;
            const double n = sv(xy.x, xy.y) * 2 + sv(xy.x - r, xy.y) + sv(xy.x + r, xy.y) +
                             sv(xy.x, xy.y - r) + sv(xy.x, xy.y + r);
            return n != 0 ? n : -1.0;
        };
        biped::propFree(c.body, c.tu(), pose, S.batIndex, g.kept, c.dt, biped::PenetrationQuery(penAt),
                        c.opts);
    } else {
        const double lim = 450 * c.dt;
        g.kept.f -= std::clamp(g.kept.f, -lim, lim);
        g.kept.d -= std::clamp(g.kept.d, -lim, lim);
        g.kept.w -= std::clamp(g.kept.w, -lim, lim);
    }
    const double e = 1 - std::exp(-c.dt / 0.03);
    g.smoothed.f += (g.kept.f - g.smoothed.f) * e;
    g.smoothed.d += (g.kept.d - g.smoothed.d) * e;
    g.smoothed.w += (g.kept.w - g.smoothed.w) * e;
    pose.joints[batHand] = {h.x + g.smoothed.f, h.y + g.smoothed.d, h.z};
    pose.joints[batForearm] = {f.x, f.y, f.z + g.smoothed.w};
    const auto still = [](double kept, double smoothed) { return kept == 0 && std::abs(smoothed) < 0.05; };
    if (!(S.gripK > 0) && still(g.kept.f, g.smoothed.f) && still(g.kept.d, g.smoothed.d) &&
        still(g.kept.w, g.smoothed.w)) {
        S.gripFree.reset();
    }
}

// An empty hand's fingers: the curl each generator asks for (1 at rest) followed over ~0.08 s.
void fingers(Context& c, biped::Pose& pose) {
    const double e = c.dt > 0 ? 1 - std::exp(-c.dt / 0.08) : 1;
    for (const Side s : biped::sides) {
        const std::size_t i = biped::index(s);
        c.S.curl[i] += (pose.curl[i].value_or(1) - c.S.curl[i]) * e;
        pose.curl[i] = c.S.curl[i];
    }
}

void swingTrack(Context& c, const biped::Solved& r, const biped::SwingEvents& events) {
    State& S = c.S;
    const auto bat = biped::swingBat(c.body, c.tn.swing, r);
    if (!bat) {
        return;
    }
    const std::optional<math::Vec3> prev = S.copPrev;
    const double v = prev && c.dt > 0 ? math::length(bat->cop - *prev) / c.dt / 25 : S.copV;
    S.copPrev = bat->cop;
    S.copV = v;
    if (S.swing.phase == biped::SwingPhase::Strike && c.dt > 0) {
        S.trail[0] = S.trail[1];
        S.trail[1] = TrailPoint{S.simT, bat->hit0, bat->tip, S.swing.active};
        S.trailCount = std::min(2, S.trailCount + 1);
    }
    // (older than 0.14 s: dropped, oldest first)
    if (S.trailCount == 2 && S.simT - S.trail[0].t > 0.14) {
        S.trailCount = 1;
    }
    if (S.trailCount >= 1 && S.simT - S.trail[2 - S.trailCount].t > 0.14) {
        S.trailCount = 0;
    }
    for (const biped::SwingEvent& e : events) {
        if (e.kind != biped::SwingEvent::Kind::Contact) {
            continue;
        }
        const math::Vec3 dir =
            S.swing.drawn ? math::rotate(r.worldRotation, S.swing.drawn->P.a) : math::Vec3{1, 0, 0};
        const double f = std::clamp(e.f, 0.0, 1.0);
        c.out.swingContact =
            SwingContact{prev ? math::lerp(*prev, bat->cop, f) : bat->cop, dir, v, e.c, e.two, f};
    }
}

} // namespace

void layers(Context& c, biped::Pose& pose) {
    spinCarry(c, pose);
    gripStep(c, pose);
    blendUpper(c, pose);
    turnLead(c, pose);
    keepBatClear(c, pose);
    fingers(c, pose);
}

// Push off the slope during the downhill turn. Apply this clearance to the drawn
// pose after the springs so the correction does not drive the hair's acceleration.
static void clearSlideTurn(Context& c, biped::Pose& pose) {
    const State& s = c.S;
    if (s.mode != Move::Slide || !s.ubBlend || !s.slide.angleRad) {
        return;
    }
    const double angle = *s.slide.angleRad;
    const double side = s.slideSide != 0 ? s.slideSide : c.p.facing;
    const math::Vec3 normal{side * std::sin(angle), -std::cos(angle), 0};
    const auto solved = biped::solve(c.body, pose, c.opts);
    const double w = s.ubBlend->t / s.ubBlend->T;
    double clearance = (10 + 5 * c.gin.styleLevel) * c.unit * math::bell(w);
    for (const auto id : {biped::TipL, biped::TipR, biped::HeelL, biped::HeelR}) {
        const auto pt = solved.points[id];
        if (const auto groundY = c.smooth(pt.x, pt.y)) {
            clearance = std::max(clearance, (pt.y - *groundY) * std::cos(angle));
        }
    }
    // A separate ledge above a shoe must not pull the body off its slide.
    pose.root = pose.root + normal * std::min(clearance, 25 * c.unit);
}

// The bat swing, an overlay on the generator's pose after the style layer (its springs would drag a 0.2 s
// swing behind them): where a generator can swing - standing, walking, in the air - a swing under way
// goes on; elsewhere it fades out, unless it runs on the caller's clock, which no move stops. Then the head
// on the target, and the striker's track.
biped::Pose overlays(Context& c, const biped::Pose& styled) {
    State& S = c.S;
    const Overlay& ov = c.in.overlay;
    const bool swingOk = S.mode == Move::Idle || S.mode == Move::Gait || S.mode == Move::Air;
    biped::SwingInput si = ov.swing;
    si.allowed = swingOk || si.cue.has_value();
    if (ov.swingAimHelp) {
        // (the game's aim help: from the swing as the last frame left it and this frame's move)
        const SwingAim aim = (*ov.swingAimHelp)(S.swing, si, c.dt);
        si.aim = aim.aimDeg;
        si.delaySeconds = aim.delaySeconds;
    }
    c.out.swingEvents = biped::swingUpdate(c.tn.swing, S.swing, si, c.dt);
    biped::SwingPoseInput pi;
    pi.solve = c.opts;
    pi.air = !c.p.onGround;
    pi.moving = S.mode == Move::Gait;
    pi.gripK = S.gripK;
    if (c.p.onGround) {
        pi.groundY = c.y;
    }
    pi.projection = ov.projection;
    pi.wantFrame = ov.strikeFrameWanted;
    pi.dtSeconds = c.dt;
    pi.styleLevel = c.gin.styleLevel;
    biped::Pose swung = biped::swingPose(c.body, c.tu(), c.tn.swing, S.swing, styled, pi);
    clearSlideTurn(c, swung);
    // Her head on the target, followed in and out over ~0.15 s.
    S.lookK += ((swingOk && ov.lookTarget ? 1 : 0) - S.lookK) * (c.dt > 0 ? 1 - std::exp(-c.dt / 0.15) : 0);
    const biped::Pose shown = biped::lookAt(c.body, c.tn.look, swung, swingOk ? ov.lookTarget : std::nullopt,
                                            S.lookK, c.opts, S.lookSt, c.dt);
    const biped::Solved r = biped::solve(c.body, shown, c.opts);
    if (ov.unswungWanted) {
        biped::Pose plain = styled;
        clearSlideTurn(c, plain);
        biped::LookState followed = S.lookSt; // (the look's own memory is that of the pose drawn)
        c.out.unswung = biped::lookAt(c.body, c.tn.look, plain, swingOk ? ov.lookTarget : std::nullopt,
                                      S.lookK, c.opts, followed, 0);
        c.out.unswungSolved = biped::solve(c.body, c.out.unswung, c.opts);
    }
    swingTrack(c, r, c.out.swingEvents);
    StrikerSweep& sw = c.out.sweep;
    sw = {};
    sw.active = biped::swingActive(S.swing);
    sw.valid = sw.active && S.trailCount == 2;
    sw.speed = S.copV;
    if (S.trailCount == 2) {
        sw.previous = {S.trail[0].a, S.trail[0].b};
        sw.current = {S.trail[1].a, S.trail[1].b};
    }
    return shown;
}

} // namespace prkos::animator::detail
