// engine.math.reference: prkos::math against values recorded from the animation prototype.
#include "prkos/math/easing.hpp"
#include "prkos/math/oblique.hpp"
#include "prkos/math/quaternion.hpp"
#include "prkos/math/rigidFit.hpp"
#include "prkos/math/spring.hpp"
#include "prkos/math/twoBone.hpp"
#include "prkos/math/unitCurve.hpp"
#include "reference.hpp"

#include <vector>

using namespace prkos::math;
using reference::number;
using reference::quat;
using reference::vec2;
using reference::vec3;

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: math_reference_tests <math-reference.json>\n");
        return 2;
    }
    reference::Check check(argv[1], 1e-12);
    const auto& doc = check.doc();

    for (const auto& c : doc["cases"]) {
        const Quat a = quat(c["a"]);
        const Quat b = quat(c["b"]);
        const Vec3 axis = vec3(c["ax"]);
        const double t = number(c["t"]);
        check.near(a * b, c["mul"], "mul");
        check.near(rotate(a, vec3(c["v"])), c["rotate"], "rotate");
        check.near(nlerp(a, b, t), c["nlerp"], "nlerp");
        check.near(slerp(a, b, t), c["slerp"], "slerp");
        check.near(expMap(vec3(c["rv"])), c["exp"], "exp");
        check.near(logMap(a), c["log"], "log");
        check.near(twistAngle(a, axis), c["twistAngle"], "twistAngle");
        const SwingTwist parts = swingTwist(a, axis);
        check.near(parts.swing, c["swing"], "swing");
        check.near(parts.twist, c["twist"], "twist");
        check.near(axisAngle(axis, t * 5 - 2), c["axisAngle"], "axisAngle");
        check.near(fromBasis(rotate(a, {1, 0, 0}), rotate(a, {0, 1, 0}), rotate(a, {0, 0, 1})), c["basis"],
                   "basis");
    }
    for (const auto& s : doc["scal"]) {
        const double x = number(s["x"]);
        check.near(smoothstep(x), s["smooth"], "smoothstep");
        check.near(minimumJerk(x), s["mj"], "minimumJerk");
        check.near(bell(x), s["bell"], "bell");
        check.near(carry(x, 0.1, 0.15), s["carry"], "carry");
        check.near(hump(x, 0.3, 0.4), s["hump"], "hump");
        check.near(wrapPi(x * 9), s["wrapPi"], "wrapPi");
    }
    for (const auto& s : doc["springs"]) {
        const Spring out = springStep({number(s["x"]), number(s["v"])}, number(s["target"]), number(s["w"]),
                                      number(s["z"]), number(s["dt"]), number(s["vRef"]), number(s["aff"]));
        check.near(out.x, s["out"][0], "spring.x");
        check.near(out.v, s["out"][1], "spring.v");
    }
    for (const auto& f : doc["fits"]) {
        std::vector<Vec2> source;
        std::vector<Vec2> destination;
        std::vector<double> weights;
        for (std::size_t i = 0; i < f["src"].size(); ++i) {
            source.push_back(vec2(f["src"][i]));
            destination.push_back(vec2(f["dst"][i]));
            weights.push_back(number(f["w"][i]));
        }
        const auto fit = fitRigid2(source, destination, weights);
        check.equal(fit.has_value(), !f["fit"].is_null(), "fit exists");
        if (fit && !f["fit"].is_null()) {
            check.near(fit->angleRad, f["fit"]["a"], "fit.angle");
            check.near(fit->offset, f["fit"]["c"], "fit.offset");
            check.near(fit->strength, f["fit"]["k"], "fit.strength");
            check.near(fit->sourceCentroid, f["fit"]["cs"], "fit.sourceCentroid");
            check.near(fit->destinationCentroid, f["fit"]["cd"], "fit.destinationCentroid");
        }
    }
    for (const auto& r : doc["reaches"]) {
        const TwoBoneLimits limits{number(r["dmin"]), number(r["dmax"]), number(r["soft"]), {}, {}};
        const TwoBoneReach g = reachTwoBone(vec3(r["H"]), vec3(r["target"]), number(r["T"]), number(r["L"]),
                                            vec3(r["pole"]), limits);
        check.near(g.middle, r["knee"], "reach.middle");
        check.near(g.end, r["end"], "reach.end");
        check.near(g.direction, r["u"], "reach.direction");
        check.near(g.pole, r["pp"], "reach.pole");
        check.near(g.distance, r["dist"], "reach.distance");
    }
    for (const auto& p : doc["projections"]) {
        const ObliqueProjection view{number(p["px"]), number(p["py"]), number(p["z0"])};
        check.near(view.project(vec3(p["v"])), p["P"], "project");
        check.near(view.lift(vec2(p["q"]), number(p["z"])), p["lift"], "lift");
        check.near(view.toViewer(), p["toViewer"], "toViewer");
        const ProjectedSphere s = view.sphere(vec3(p["v"]), 4);
        check.near(s.centre, p["sphere"], "sphere.centre");
        check.near(s.semiMajor, p["sphere"][2], "sphere.semiMajor");
        check.near(s.semiMinor, p["sphere"][3], "sphere.semiMinor");
        check.near(s.angleRad, p["sphere"][4], "sphere.angle");
    }
    for (const auto& c : doc["curves"]) {
        const auto& h = c["handles"];
        const UnitCurve curve({number(h[0]), number(h[1]), number(h[2]), number(h[3])},
                              c["falling"].get<bool>());
        for (const auto& sample : c["at"]) {
            check.near(curve.at(number(sample[0])), sample[1], "curve.at");
        }
        for (const auto& sample : c["inv"]) {
            check.near(curve.inverse(number(sample[0])), sample[1], "curve.inverse");
        }
    }
    return check.finish("engine.math.reference");
}
