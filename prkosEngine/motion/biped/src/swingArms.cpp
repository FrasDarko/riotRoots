// The arms' solve of the swing: one arm holding the handle. Ported from the prototype's src/actor/swing.js
// (handFrame, holdArm).
#include "swingInternal.hpp"

#include "prkos/motion/rig/ik.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace prkos::biped::detail {

using math::Quat;
using math::Vec3;

namespace {
double clampTo(double v, double lo, double hi) {
    return std::max(lo, std::min(hi, v));
}
} // namespace

Quat handFrame(Vec3 handleAxis, Vec3 palmNormal, Vec3 d, Vec3 ref, double phiDeg) {
    const Vec3 e1 = math::normalized(handleAxis);
    const Vec3 e2 = math::normalized(palmNormal - e1 * math::dot(palmNormal, e1));
    const Vec3 e3 = math::cross(e1, e2);
    Vec3 r2 = ref - d * math::dot(ref, d);
    if (math::length(r2) < 1e-6) {
        r2 = std::abs(d.y) < 0.9 ? math::cross(d, Vec3{0, 1, 0}) : math::cross(d, Vec3{1, 0, 0});
    }
    r2 = math::normalized(r2);
    const Vec3 r3 = math::cross(d, r2);
    const double c = std::cos(phiDeg * swingDegToRad);
    const double s = std::sin(phiDeg * swingDegToRad);
    const Vec3 f2 = r2 * c + r3 * s;
    return math::fromBasis(d, f2, math::cross(d, f2)) * math::conjugate(math::fromBasis(e1, e2, e3));
}

ArmSolution holdArm(const Body& body, const SwingTuning& swing, const Solved& r, Side s, Vec3 G, Vec3 d,
                    Vec3 ref, Vec3 handleAxis, Vec3 gripOffset, Vec3 pole0, SwingArmAngles previous,
                    double box) {
    const double unitsPerCm = body.unitsPerCm();
    const Bone upperId = sided(UpperarmR, s);
    const Bone foreId = sided(ForearmR, s);
    const Bone handId = sided(HandR, s);
    const rig::Bone& ub = body.bone(upperId);
    const rig::Bone& fb = body.bone(foreId);
    const rig::Bone& hb = body.bone(handId);
    const Vec3 sh = r.bones[static_cast<std::size_t>(upperId)].start;
    const Quat Rc = r.bones[static_cast<std::size_t>(sided(ClavicleR, s))].rotation;
    const Vec3 palmNormal = s == Side::Left ? Vec3{0, 0, 1} : Vec3{0, 0, -1};
    const double reach = (math::length(fb.at) + math::length(fb.to)) * unitsPerCm * 0.995;
    // The excess over a joint's range: its sum (reported) and its squares (the cost - least squares: its
    // minimum moves smoothly with the target where the sum's sat on a corner and slid along it, 6000 deg/s
    // of roll at 1/10 x [D]).
    const auto over = [](const rig::Bone& b, Vec3 p, double& squares) {
        const Vec3 c = rig::clampParams(b, p);
        const double x = p.x - c.x;
        const double y = p.y - c.y;
        const double z = p.z - c.z;
        squares += x * x + y * y + z * z;
        return std::abs(x) + std::abs(y) + std::abs(z);
    };
    const auto at = [&](double phi, double sig) {
        const Quat Rh = handFrame(handleAxis, palmNormal, d, ref, phi);
        const Vec3 W = math::madd(G, math::rotate(Rh, gripOffset), -unitsPerCm);
        const Vec3 ax = W - sh;
        const double axl = math::length(ax);
        const Vec3 u = axl > 1e-9 ? ax * (1 / axl) : Vec3{0, -1, 0};
        const Vec3 pole = math::rotate(math::axisAngle(u, sig * swingDegToRad), pole0);
        const rig::LimbRotations ik = rig::twoBone(body.skeleton(), r, upperId, foreId, W, pole, -1);
        const Quat Rf = Rc * ik.upper * ik.lower;
        const Quat X = math::conjugate(Rf) * Rh;
        const math::SwingTwist st = math::swingTwist(math::conjugate(X), Vec3{0, 1, 0});
        ArmSolution a;
        a.phi = phi;
        a.sig = sig;
        a.upper = ik.upper;
        a.fore = ik.lower * math::conjugate(st.twist);
        a.hand = math::conjugate(st.swing);
        double squares = 0;
        const double rc = 4 * std::max(0.0, axl - reach) / unitsPerCm;
        const double v1 = over(ub, rig::quatToParams(ub, a.upper), squares);
        const double v2 = over(fb, rig::quatToParams(fb, a.fore), squares);
        const double v3 = over(hb, rig::quatToParams(hb, a.hand), squares);
        a.excess = v1 + v2 + v3 + rc;
        const double dPhi = phi - previous.phi;
        const double dSig = sig - previous.sig;
        a.cost = squares + rc * rc + 0.002 * (dPhi * dPhi + dSig * dSig) + 0.0004 * sig * sig;
        return a;
    };
    ArmSolution best = at(previous.phi, previous.sig);
    if (box > 60) {
        for (double p = -180; p < 180; p += 30) {
            for (const double sg : {-60.0, -30.0, 0.0, 30.0, 60.0}) {
                const ArmSolution c = at(p, sg);
                if (c.cost < best.cost) {
                    best = c;
                }
            }
        }
    }
    std::vector<double> steps;
    if (box > 60) {
        steps = {16, 8, 4, 2, 1};
    } else if (box > 24) {
        steps = {16, 8, 3, 1};
    } else if (box > 10) {
        steps = {8, 3, 1};
    } else {
        steps = {2, 0.7};
    }
    for (const double stp : steps) {
        for (int rep = 0; rep < 3; ++rep) {
            bool moved = false;
            for (int k = 0; k < 2; ++k) {
                for (const double sg : {1.0, -1.0}) {
                    double phi = best.phi;
                    double sig = best.sig;
                    if (k == 0) {
                        phi = clampTo(phi + sg * stp, previous.phi - box, previous.phi + box);
                    } else {
                        sig = clampTo(sig + sg * stp, previous.sig - box, previous.sig + box);
                        sig = clampTo(sig, -swing.sigMax, swing.sigMax);
                    }
                    const ArmSolution c = at(phi, sig);
                    if (c.cost < best.cost - 1e-9) {
                        best = c;
                        moved = true;
                    }
                }
            }
            if (!moved) {
                break;
            }
        }
    }
    // A Newton polish (finite differences, at most 2 deg a step): the answer continuous in the target, not
    // on the search's grid - slowed down, the grid's 0.7 deg steps showed where the joints' ranges bend the
    // bat.
    for (int it = 0; it < 3; ++it) {
        const double h = 0.3;
        const double c0 = best.cost;
        const auto f = [&](double dp, double ds) { return at(best.phi + dp, best.sig + ds).cost; };
        const double pp = f(h, 0);
        const double pm = f(-h, 0);
        const double sp = f(0, h);
        const double sm = f(0, -h);
        const double ps = f(h, h);
        const double gP = (pp - pm) / (2 * h);
        const double gS = (sp - sm) / (2 * h);
        const double hPP = (pp - 2 * c0 + pm) / (h * h);
        const double hSS = (sp - 2 * c0 + sm) / (h * h);
        const double hPS = (ps - pp - sp + c0) / (h * h);
        const double det = hPP * hSS - hPS * hPS;
        if (!(hPP > 0) || !(det > 0)) {
            break;
        }
        const double dP = clampTo(-(hSS * gP - hPS * gS) / det, -2, 2);
        const double dS = clampTo(-(hPP * gS - hPS * gP) / det, -2, 2);
        if (std::abs(dP) + std::abs(dS) < 1e-4) {
            break;
        }
        const ArmSolution c = at(best.phi + dP, clampTo(best.sig + dS, -swing.sigMax, swing.sigMax));
        if (c.cost < best.cost - 1e-12) {
            best = c;
        } else {
            break;
        }
    }
    return best;
}

} // namespace prkos::biped::detail
