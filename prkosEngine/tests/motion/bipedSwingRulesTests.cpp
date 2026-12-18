// engine.biped.swing.rules: the prototype's own rules for the swing (swing.js selfTest), run on the engine: a
// swing from the stand pose (in the air for an aim straight down), the aim held before the key, released
// after a while - at contact the bat on its plan (the arms' solve) and its centre of percussion's speed; the
// solve's worst over the strike at full weight; the hands' top speed; the head clear of the bat; the pose
// back to the base's after it; the centre of percussion's largest acceleration - at 120, 60 and 600 frames a
// second.
#include "bipedReference.hpp"
#include "prkos/math/easing.hpp"
#include "prkos/motion/biped/swing.hpp"
#include "prkos/motion/biped/tuning.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <optional>
#include <string>

using namespace prkos;
using biped::SwingEvent;

namespace {

struct Contact {
    double speedMs = 0;
    double errorDeg = 0;
    bool two = false;
    double contactBatDeg = 0;
};

struct Outcome {
    std::optional<Contact> contact;
    double worst = 0;    ///< deg: the bat's direction off the arms' plan, at full weight.
    double head = 1e300; ///< cm: the bat's least distance from the head's centre.
    double back = 0;     ///< deg: what is left of the swing in the joints after it.
    double hands = 0;    ///< m/s: the hands' top speed in the strike.
    double acc = 0;      ///< m/s^2: the centre of percussion's largest acceleration.
    double excess = 0;   ///< deg: the most the arms went past their ranges.
};

double angleDeg(math::Vec3 a, math::Vec3 b) {
    return std::acos(math::clamp(math::dot(a, b), -1, 1)) * 180 / 3.14159265358979323846;
}

Outcome run(const biped::Body& body, double hold, double aim, bool air, double hz) {
    const biped::Tuning tuning;
    const biped::SwingTuning swing;
    const biped::SolveOptions fo{.cheat = biped::Cheat{10, 20, 25}};
    const double dt = 1 / hz;
    const double S = body.unitsPerCm();
    biped::Pose stand;
    stand.joints = biped::namedPose("stand");
    const biped::Pose base = biped::grounded(body, stand, 0, 0, fo);
    biped::SwingState st(swing);
    st.aim = st.frame = aim;
    Outcome o;
    std::optional<math::Vec3> prevC, prevC2, prevG;
    biped::Pose last;
    for (int i = 0; i < std::lround(2 / dt); ++i) {
        const biped::SwingInput input{.held = i * dt < hold,
                                      .aim = aim,
                                      .allowed = true,
                                      .mode = biped::SwingTuning::Mode::Hold,
                                      .chargeSeconds = 0.6,
                                      .speed = 1};
        const biped::SwingEvents ev = biped::swingUpdate(swing, st, input, dt);
        const biped::Pose p = biped::swingPose(
            body, tuning, swing, st, base,
            {.solve = fo, .air = air, .groundY = air ? std::nullopt : std::optional(0.0), .dtSeconds = dt});
        const biped::Solved r = biped::solve(body, p, fo);
        const biped::SwingBat b = *biped::swingBat(body, swing, r);
        if (st.w > 0.99 && st.drawn) {
            o.worst = std::max(o.worst, angleDeg(b.dir, st.drawn->d));
            o.excess = std::max({o.excess, st.drawn->vR, st.tw > 0.5 && st.drawn->vL ? *st.drawn->vL : 0.0});
        }
        bool contact = false;
        for (const SwingEvent& e : ev) {
            contact = contact || e.kind == SwingEvent::Kind::Contact;
        }
        if (prevC && contact) {
            o.contact = Contact{math::length(b.cop - *prevC) / dt / S / 100, angleDeg(b.dir, st.drawn->d),
                                st.strike.two, st.strike.C.b};
        }
        if (prevG && st.phase == biped::SwingPhase::Strike) {
            o.hands = std::max(o.hands, math::length(b.grip - *prevG) / dt / S / 100);
        }
        if (prevC2) {
            o.acc = std::max(o.acc, math::length((b.cop - *prevC * 2) + *prevC2) / dt / dt / S / 100);
        }
        prevC2 = prevC;
        prevC = b.cop;
        prevG = b.grip;
        const math::Vec3 hc = r.points[biped::HeadCentre];
        const math::Vec3 ab = b.tip - b.knob;
        const double tt = math::clamp(math::dot(hc - b.knob, ab) / math::dot(ab, ab), 0, 1);
        if (st.w > 0.5) {
            o.head = std::min(o.head, math::length(hc - math::madd(b.knob, ab, tt)) / S);
        }
        last = p;
    }
    for (int i = 0; i < biped::boneCount; ++i) {
        if (!last.hasRotation(i)) {
            const math::Vec3 a = last.joints[static_cast<std::size_t>(i)];
            const math::Vec3 b0 = base.joints[static_cast<std::size_t>(i)];
            o.back = std::max({o.back, std::abs(a.x - b0.x), std::abs(a.y - b0.y), std::abs(a.z - b0.z)});
        }
    }
    return o;
}

std::string describe(const Outcome& o) {
    char buf[160];
    if (!o.contact) {
        return "no contact";
    }
    std::snprintf(buf, sizeof buf, "%.1f m/s, %.1f deg off its plan, %s-handed; worst %.1f deg",
                  o.contact->speedMs, o.contact->errorDeg, o.contact->two ? "two" : "one", o.worst);
    return buf;
}

} // namespace

int main() {
    const bipedReference::Bodies bodies;
    const biped::Body& body = bodies.bat;
    const biped::SwingTuning::Aim A;
    int checked = 0;
    int failed = 0;
    const auto ok = [&](const std::string& name, bool condition, const std::string& info) {
        ++checked;
        if (!condition) {
            ++failed;
            std::fprintf(stderr, "FAILED %s (%s)\n", name.c_str(), info.c_str());
        }
    };
    const Outcome full = run(body, 0.7, A.fwd, false, 120);
    const Outcome tap = run(body, 0.05, A.fwd, false, 120);
    ok("a full charge forward - two-handed, the bat on its plan at contact (< 4 deg), the centre of "
       "percussion 15-26 m/s "
       "(M&N 19.7)",
       full.contact && full.contact->two && full.contact->errorDeg < 4 && full.contact->speedMs > 15 &&
           full.contact->speedMs < 26,
       describe(full));
    ok("a tap - one-handed and slower (< 0.75 of the full)",
       tap.contact && !tap.contact->two && full.contact &&
           tap.contact->speedMs < 0.75 * full.contact->speedMs,
       describe(tap));
    ok("the hands' top speed in a full charge 4-9 m/s (M&N 6.2)", full.hands > 4 && full.hands < 9,
       std::to_string(full.hands));
    {
        const Outcome f60 = run(body, 0.7, A.fwd, false, 60);
        const Outcome f600 = run(body, 0.7, A.fwd, false, 600);
        ok("the same at 60 frames a second and at 600 - the arms' solve within 4 deg of the plan, the bat's "
           "largest "
           "acceleration under 2x the 120 Hz one",
           f60.worst < 4 && f600.worst < 4 && f60.acc < 2 * full.acc && f600.acc < 2 * full.acc,
           std::to_string(f60.worst) + " " + std::to_string(f600.worst) + " " + std::to_string(f60.acc) +
               " " + std::to_string(f600.acc) + " " + std::to_string(full.acc));
        const Outcome u60 = run(body, 0.7, A.up, false, 60);
        ok("at 60 frames a second the arms near their ranges as at 120 (forward, straight up; < 5 deg past)",
           f60.excess < 5 && u60.excess < 5, std::to_string(f60.excess) + " " + std::to_string(u60.excess));
    }
    ok("the bat clear of the head (> 9 cm), back to the base pose", full.head > 9 && full.back < 0.5,
       std::to_string(full.head) + " " + std::to_string(full.back));
    struct Aim {
        const char* name;
        double aim;
        bool air;
    };
    for (const Aim& a : {Aim{"forward-up", A.fwdUp, false},
                         {"up", A.up, false},
                         {"up (air)", A.up, true},
                         {"forward-down", A.fwdDown, false},
                         {"down (ground)", A.groundDown, false},
                         {"down (air)", A.down, true},
                         {"forward (air)", A.fwd, true}}) {
        const Outcome o = run(body, 0.7, a.aim, a.air, 120);
        ok(std::string("swing ") + a.name +
               ": on its plan at contact (< 4 deg), within 15 deg of it all through, > 12 m/s",
           o.contact && o.contact->errorDeg < 4 && o.worst < 15 && o.contact->speedMs > 12, describe(o));
    }
    std::printf("engine.biped.swing.rules: %d rules checked, %d failed\n", checked, failed);
    return failed == 0 ? 0 : 1;
}
