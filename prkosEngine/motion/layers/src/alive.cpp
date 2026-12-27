#include "prkos/motion/layers/alive.hpp"

#include "prkos/math/quaternion.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace prkos::layers {
namespace {
using math::Vec3;
constexpr double d2r = std::numbers::pi / 180, whole = 2 * std::numbers::pi;
constexpr double takesSeconds = .25; ///< From one kind of moving to another.

/// One joint's way: how far it turns about its parent's axes (forward, up, to her right), degrees.
struct Way {
    biped::Bone bone;
    Vec3 ground, air, wall;
    double pace;  ///< Against the whole: near one and no simple share of another's.
    double after; ///< Whole turns it comes behind the hips.
};
/// A knee and an elbow only bend; legs that stand are bent by their feet's places.
constexpr std::array<Way, biped::boneCount> ways{{
    {biped::Pelvis, {.7, .9, .5}, {1.5, 2.5, 1.5}, {1, 1.5, 1.4}, 1, 0},
    {biped::Spine1, {.6, .6, .8}, {1.2, 1.5, 1.2}, {.8, 1.2, 1}, 1, .12},
    {biped::Spine2, {.6, .6, .8}, {1.2, 1.5, 1.2}, {.8, 1.2, 1}, 1, .2},
    {biped::Spine3, {.5, .8, 1.1}, {1.2, 1.5, 1.4}, {1, 1.5, 1.3}, 1, .28},
    {biped::Neck, {.5, 1.2, 1}, {1, 1.5, 1}, {2, 2, 2}, .83, .45},
    {biped::Head, {.8, 2.2, 1.5}, {1.5, 2.4, 1.8}, {3, 3, 3}, .83, .5},
    {biped::ClavicleR, {1.4, .8, .9}, {2, 1.5, 1.5}, {4, 3, 4}, 1.13, .1},
    {biped::UpperarmR, {1.6, 1, 2.6}, {6, 3, 7}, {14, 8, 16}, 1.13, .2},
    {biped::ForearmR, {0, 0, 4}, {0, 0, 8}, {0, 0, 16}, 1.31, .34},
    {biped::HandR, {2, 1, 3.4}, {4, 2, 6}, {7, 3, 10}, 1.31, .5},
    {biped::ThighR, {.4, .3, .5}, {2.4, 1.5, 5}, {2, 1.5, 3}, .91, .3},
    {biped::ShankR, {0, 0, .8}, {0, 0, 7}, {0, 0, 3}, 1.07, .45},
    {biped::FootR, {.6, .4, .8}, {2, 1.5, 6}, {2, 1, 3}, 1.21, .6},
    {biped::ToesR, {0, 0, 1.2}, {0, 0, 4}, {0, 0, 4}, 1.21, .75},
    {biped::ClavicleL, {1.4, .8, .9}, {2, 1.5, 1.5}, {4, 3, 4}, 1.19, .6},
    {biped::UpperarmL, {1.6, 1, 2.6}, {6, 3, 7}, {14, 8, 16}, 1.19, .7},
    {biped::ForearmL, {0, 0, 4}, {0, 0, 8}, {0, 0, 16}, 1.27, .84},
    {biped::HandL, {2, 1, 3.4}, {4, 2, 6}, {7, 3, 10}, 1.27, 0},
    {biped::ThighL, {.4, .3, .5}, {2.4, 1.5, 5}, {2, 1.5, 3}, .97, .8},
    {biped::ShankL, {0, 0, .8}, {0, 0, 7}, {0, 0, 3}, 1.03, .95},
    {biped::FootL, {.6, .4, .8}, {2, 1.5, 6}, {2, 1, 3}, 1.17, .1},
    {biped::ToesL, {0, 0, 1.2}, {0, 0, 4}, {0, 0, 4}, 1.17, .25},
}};
/// Where the hips go: forward, up and to her right, cm. (In the air her centre of mass stays.)
constexpr Vec3 hipsOnGround{1.3, .5, 1.2}, hipsOnWall{.8, 3, 1};

double approach(double value, double target, double by) {
    return value < target ? std::min(target, value + by) : std::max(target, value - by);
}
} // namespace

void Alive::step(const AliveRules& rules, const Moment& now) {
    const bool wall = now.state == State::Wall, air = inAir(now.state);
    const bool turns = now.state == State::Cartwheel || now.state == State::Tuck ||
                       now.state == State::Roll || now.state == State::PushOff || now.state == State::Over;
    const bool runs = now.state == State::Run || now.state == State::Slope;
    const double share = (turns  ? rules.turning
                          : runs ? rules.running
                                 : 1) *
                         (now.strikes ? rules.striking : 1);
    const double by = seen_ ? now.seconds / takesSeconds : 1;
    seen_ = true;
    shares_ = {.ground = approach(shares_.ground, wall || air ? 0 : share, by),
               .air = approach(shares_.air, air ? share : 0, by),
               .wall = approach(shares_.wall, wall ? share : 0, by)};
    // (a strike does not move what holds)
    heels_ = approach(heels_, now.state == State::Idle ? 1 : 0, by);
    slips_ = approach(slips_, wall ? 1 : 0, by);
    phases_.ground += now.seconds / rules.groundSeconds;
    phases_.air += now.seconds / rules.airSeconds;
    phases_.wall += now.seconds / rules.wallSeconds;
}

void Alive::apply(const AliveRules& rules, double weight, NeutralPose& pose) const {
    struct Kind {
        Vec3 Way::* way;
        Vec3 hips;
        double share, phase;
    };
    const double swells = .75 + .25 * std::sin(phases_.wall * .37 * whole); // (a wall is not even)
    for (const Kind& kind :
         {Kind{&Way::ground, hipsOnGround, shares_.ground * rules.ground, phases_.ground},
          Kind{&Way::air, {}, shares_.air * rules.air, phases_.air},
          Kind{&Way::wall, hipsOnWall, shares_.wall * rules.wall * swells, phases_.wall}}) {
        const double share = kind.share * weight;
        if (share <= 0) {
            continue;
        }
        for (const Way& way : ways) {
            const double at = (kind.phase * way.pace - way.after) * whole;
            const Vec3 most = way.*kind.way * (share * d2r);
            // (forward and across a quarter apart: it goes round and never stops)
            const Vec3 turn{most.x * std::cos(at), most.y * std::sin(at * .71), most.z * std::sin(at)};
            math::Quat& local = pose.local[std::size_t(way.bone)];
            local = math::normalized(math::expMap(turn) * local);
        }
        const double at = kind.phase * whole;
        const Vec3 round{std::cos(at * .71), std::sin(at * 2), std::sin(at)};
        pose.pelvisCm =
            pose.pelvisCm + Vec3{kind.hips.x * round.x, kind.hips.y * round.y, kind.hips.z * round.z} * share;
    }
}

std::array<Contacts::Shift, Contacts::limbCount> Alive::shifts(const AliveRules& rules, double awayFromWall,
                                                               double weight) const {
    constexpr double rollDeg = 1.4, toesDeg = 2, mostLift = .1;
    constexpr std::array<double, Contacts::limbCount> behind{0, .5, .28}, pace{1, 1, .77},
        reach{1, 1, .8}; // (the bat's arm: none)
    std::array<Contacts::Shift, Contacts::limbCount> out{};
    const double heels = heels_ * rules.ground * weight, wall = slips_ * rules.wall * weight;
    for (std::size_t limb = 0; limb < out.size(); ++limb) {
        // Down a wall what holds comes behind her slowly, lets go and takes hold again further down. (Never
        // lower than the generators have it: a leg may be stretched there.)
        const double down = (phases_.wall * pace[limb] - behind[limb]) * whole,
                     hold = down - .6 * std::cos(down), off = std::max(0., std::sin(hold)),
                     slip = rules.slipCm * reach[limb] * wall;
        out[limb].cm = {awayFromWall * mostLift * slip * off * off, -slip * (.5 + .5 * std::cos(hold)), 0};
        if (limb < Contacts::FreeArm) {
            // (twice while the hips go once: never do both turn back at the same time, and no shank rests)
            const double at = (phases_.ground * 2 - behind[limb]) * whole;
            out[limb].heelDeg = rules.heelDeg * heels * (.5 + .5 * std::sin(at));
            out[limb].rollDeg = rollDeg * heels * std::cos(at);
            out[limb].toesDeg = toesDeg * heels * std::sin(at);
        }
    }
    return out;
}
} // namespace prkos::layers
