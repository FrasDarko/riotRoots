// engine.biped.slope.*: prkos::biped's climb frame after frame, its state carried, against values recorded
// from the animation prototype (.local/player-port/traces/bipedSlope.js): slopes of several angles, both
// ways, straight and curved, the approach from a walk, a run, an idle pose and from nothing, the foot of the
// slope and its top, stopping and holding on the slope, with the bat, a bottle, empty-handed, uneven dt, dt =
// 0 and long runs. Every frame is run and its result compared; the pose and the whole state where the fixture
// recorded them. The fixtures carry the ground as pieces of polynomials and the physics' rhythm as numbers;
// the three functions the rhythm is made of are restated below as the trace has them.
#include "bipedReference.hpp"
#include "prkos/motion/biped/slope.hpp"
#include "prkos/motion/biped/tuning.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <limits>
#include <numbers>
#include <optional>
#include <string>
#include <vector>

using namespace prkos;
using bipedReference::Json;
using bipedReference::number;
using bipedReference::vec3;

namespace {

std::optional<double> optionalNumber(const Json& j) {
    return j.is_null() ? std::nullopt : std::optional(number(j));
}

/// The trace's ground: pieces [u0, u1, y0, s0, k] of y = y0 + s0 d + k d^2 / 2 (d = u - u0, u = side x); a
/// piece whose y0 is null is a hole, "inf" answers infinity; none outside the pieces.
struct Ground {
    struct Piece {
        double a = 0;
        double b = 0;
        bool hole = false;
        bool infinite = false;
        double y0 = 0;
        double s0 = 0;
        double k = 0;
    };
    double side = 1;
    std::vector<Piece> pieces;

    explicit Ground(const Json& seq) : side(number(seq["side"])) {
        for (const Json& p : seq["pieces"]) {
            Piece piece;
            piece.a = number(p[0]);
            piece.b = number(p[1]);
            piece.hole = p[2].is_null();
            piece.infinite = p[2].is_string();
            piece.y0 = piece.hole || piece.infinite ? 0 : number(p[2]);
            piece.s0 = number(p[3]);
            piece.k = number(p[4]);
            pieces.push_back(piece);
        }
    }
    std::optional<double> operator()(double x, double /*yNear*/) const {
        const double u = side * x;
        for (const Piece& p : pieces) {
            if (u >= p.a && u < p.b) {
                if (p.hole) {
                    return std::nullopt;
                }
                if (p.infinite) {
                    return std::numeric_limits<double>::infinity();
                }
                const double d = u - p.a;
                return p.y0 + p.s0 * d + 0.5 * p.k * d * d;
            }
        }
        return std::nullopt;
    }
};

void nearOptional(reference::Check& check, const std::optional<double>& actual, const Json& expected,
                  const std::string& what) {
    check.require(actual.has_value() == !expected.is_null(), what + " given");
    if (actual && !expected.is_null()) {
        check.near(*actual, expected, what);
    }
}

template <typename T>
void nearOptionalVector(reference::Check& check, const std::optional<T>& actual, const Json& expected,
                        const std::string& what) {
    check.require(actual.has_value() == !expected.is_null(), what + " given");
    if (actual && !expected.is_null()) {
        check.near(*actual, expected, what);
    }
}

void compareFoot(reference::Check& check, const biped::SlopeFoot& f, const Json& j, const std::string& at) {
    check.require(f.stance == j["stance"].get<bool>(), at + " stance");
    check.near(f.tip, j["tip"], at + " tip");
    check.near(f.pitch, j["pitch"], at + " pitch");
    nearOptional(check, f.phase, j["p"], at + " p");
    nearOptional(check, f.liftPhase, j["pLo"], at + " pLo");
    check.near(f.u, j["u"], at + " u");
    check.require(f.wrapped == j["wrapped"].get<bool>(), at + " wrapped");
    check.require(f.early == j["early"].get<bool>(), at + " early");
    check.require(f.entry == j["entry"].get<bool>(), at + " entry");
    nearOptionalVector(check, f.from, j["T0"], at + " T0");
    nearOptional(check, f.fromPitch, j["P0"], at + " P0");
    nearOptionalVector(check, f.fromVelocity, j["V0"], at + " V0");
    nearOptional(check, f.drawnU, j["uE"], at + " uE");
    nearOptional(check, f.drawnU0, j["uE0"], at + " uE0");
    check.require((!f.drawnU && f.drawnUCleared) == j["uENull"].get<bool>(), at + " uE cleared");
    check.require(f.aim.has_value() == !j["aim"].is_null(), at + " aim given");
    if (f.aim && !j["aim"].is_null()) {
        const Json& a = j["aim"];
        check.near(f.aim->x, a[0], at + " aim x");
        check.near(f.aim->vx, a[1], at + " aim vx");
        check.near(f.aim->pitch, a[2], at + " aim p");
        check.near(f.aim->vPitch, a[3], at + " aim vp");
        nearOptional(check, f.aim->y, a[4], at + " aim y");
        check.near(f.aim->vy, a[5], at + " aim vy");
    }
    check.require(f.hasTo == !j["T1"].is_null(), at + " T1 given");
    if (f.hasTo && !j["T1"].is_null()) {
        check.near(f.to, j["T1"], at + " T1");
        check.near(f.toPitch, j["P1"], at + " P1");
    }
    nearOptional(check, f.waited, j["wait"], at + " wait");
    nearOptional(check, f.shortCm, j["short"], at + " short");
    nearOptionalVector(check, f.holdOffset, j["hOff"], at + " hOff");
    if (f.holdOffset) {
        check.near(f.holdOffsetV, j["hOffV"], at + " hOffV");
    }
    check.near(f.holdOffsetPitch, j["hOffP"], at + " hOffP");
    check.near(f.holdOffsetPitchV, j["hOffPV"], at + " hOffPV");
    check.require(f.hold.has_value() == !j["hold"].is_null(), at + " hold given");
    if (f.hold && !j["hold"].is_null()) {
        check.near(f.hold->tip, j["hold"][0], at + " hold tip");
        check.near(f.hold->pitch, j["hold"][1], at + " hold pitch");
    }
    nearOptional(check, f.solo, j["solo"], at + " solo");
    nearOptionalVector(check, f.kneeDirection, j["kDir"], at + " kDir");
    check.near(f.toeDeg, j["toe0"], at + " toe0");
    nearOptionalVector(check, f.ankleAtStart, j["ank0"], at + " ank0");
    nearOptionalVector(check, f.ankleOffset, j["aOff"], at + " aOff");
}

void compareHand(reference::Check& check, const std::optional<biped::SlopeHand>& h, const Json& j,
                 const std::string& at) {
    check.require(h.has_value() == !j.is_null(), at + " given");
    if (!h || j.is_null()) {
        return;
    }
    check.require(h->stance == j["stance"].get<bool>(), at + " stance");
    nearOptional(check, h->phase, j["p"], at + " p");
    nearOptional(check, h->liftPhase, j["pLo"], at + " pLo");
    check.near(h->u, j["u"], at + " u");
    check.near(h->from, j["T0"], at + " T0");
    check.require(h->wrapped == j["wrapped"].get<bool>(), at + " wrapped");
    check.require(h->aim.has_value() == !j["aim"].is_null(), at + " aim given");
    if (h->aim && !j["aim"].is_null()) {
        check.near(h->aim->p, j["aim"][0], at + " aim p");
        check.near(h->aim->v, j["aim"][1], at + " aim v");
    }
    if (!j["c"].is_null()) {
        check.near(h->contact, j["c"], at + " c");
    }
    if (!j["knob"].is_null()) {
        check.near(h->knob, j["knob"], at + " knob");
        check.near(h->knobDug, j["knobT"], at + " knobT");
    }
}

void compareElbow(reference::Check& check, const biped::SlopeElbow& e, const Json& j, const std::string& at) {
    nearOptional(check, e.turnOut, j["k"], at + " k");
    check.require(e.free == j["free"].get<bool>(), at + " free");
    nearOptionalVector(check, e.direction, j["e"], at + " e");
}

void compareState(reference::Check& check, const biped::Body& body, const biped::SlopeState& st,
                  const Json& j, const std::string& at) {
    check.near(st.seconds, j["t"], at + " t");
    nearOptional(check, st.speedMs, j["v"], at + " v");
    check.near(st.phase, j["phi"], at + " phi");
    check.near(st.climbShare, j["kA"], at + " kA");
    check.near(st.groundAngleDeg, j["aP"], at + " aP");
    check.near(st.lift, j["lift"], at + " lift");
    check.near(st.liftV, j["liftV"], at + " liftV");
    nearOptional(check, st.drop, j["drop"], at + " drop");
    nearOptional(check, st.armShare, j["kArm"], at + " kArm");
    check.near(st.armShareV, j["kArmV"], at + " kArmV");
    check.require(st.stabOn.has_value() == !j["stabOn"].is_null(), at + " stabOn given");
    if (st.stabOn && !j["stabOn"].is_null()) {
        check.require(*st.stabOn == j["stabOn"].get<bool>(), at + " stabOn");
    }
    nearOptional(check, st.stabShare, j["kStab"], at + " kStab");
    check.near(st.stabShareV, j["kStabV"], at + " kStabV");
    check.near(st.latDeg, j["latDeg"], at + " latDeg");
    check.require(st.room.has_value() == !j["room"].is_null(), at + " room given");
    if (st.room && !j["room"].is_null()) {
        check.near(st.room->lo, j["room"][0], at + " room lo");
        check.near(st.room->hi, j["room"][1], at + " room hi");
    }
    nearOptionalVector(check, st.lastOnSurface, j["B0"], at + " B0");
    nearOptionalVector(check, st.carry, j["carry"], at + " carry");
    check.require(st.entered == j["entered"].get<bool>(), at + " entered");
    check.require(st.wait.has_value() == !j["wait"].is_null(), at + " wait given");
    if (st.wait && !j["wait"].is_null()) {
        const Json& w = j["wait"];
        check.near(st.wait->from, w["p0"], at + " wait p0");
        check.near(st.wait->bob, w["b0"], at + " wait b0");
        check.near(st.wait->velocity, w["v0"], at + " wait v0");
        check.require(st.wait->along == w["ax"].get<bool>(), at + " wait ax");
        check.require(st.wait->up == w["ay"].get<bool>(), at + " wait ay");
        check.near(st.wait->seconds, w["t"], at + " wait t");
        check.require(st.wait->carried.has_value() == !w["res"].is_null(), at + " wait res given");
        if (st.wait->carried && !w["res"].is_null()) {
            check.near((*st.wait->carried)[0], w["res"][0], at + " wait res x");
            check.near((*st.wait->carried)[1], w["res"][1], at + " wait res y");
        }
        check.require(st.wait->carriedDrop == w["resD"].get<bool>(), at + " wait resD");
        check.near(st.wait->drop, w["drop"], at + " wait drop");
    }
    for (const biped::Side s : biped::sides) {
        compareFoot(check, st.feetState[biped::index(s)], j["f"][biped::index(s)],
                    at + (s == biped::Side::Right ? " foot R" : " foot L"));
    }
    compareHand(check, st.knob, j["hand"], at + " hand");
    compareHand(check, st.palm, j["palm"], at + " palm");
    nearOptionalVector(check, st.stabOffset, j["stabOff"], at + " stabOff");
    check.require(st.batAngles.has_value() == !j["batA"].is_null(), at + " batA given");
    if (st.batAngles && !j["batA"].is_null()) {
        check.near(st.batAngles->f, j["batA"][0], at + " batA f");
        check.near(st.batAngles->d, j["batA"][1], at + " batA d");
        check.near(st.batAngles->w, j["batA"][2], at + " batA w");
    }
    check.require(st.palmAngles.has_value() == !j["palmA"].is_null(), at + " palmA given");
    if (st.palmAngles && !j["palmA"].is_null()) {
        check.near(st.palmAngles->f, j["palmA"][0], at + " palmA f");
        check.near(st.palmAngles->d, j["palmA"][1], at + " palmA d");
        check.near(st.palmAngles->w, j["palmA"][2], at + " palmA w");
    }
    check.require(st.leftCarry.has_value() == !j["carryL"].is_null(), at + " carryL given");
    if (st.leftCarry && !j["carryL"].is_null()) {
        check.near(st.leftCarry->x, j["carryL"][0], at + " carryL x");
        check.near(st.leftCarry->v, j["carryL"][1], at + " carryL v");
    }
    check.require(st.armsActive == !j["armQ"].is_null(), at + " armQ given");
    if (st.armsActive && !j["armQ"].is_null()) {
        for (std::size_t n = 0; n < 6; ++n) {
            check.require(st.armRotations[n].has_value() == !j["armQ"][n].is_null(),
                          at + " armQ " + std::to_string(n) + " given");
            if (st.armRotations[n] && !j["armQ"][n].is_null()) {
                check.near(*st.armRotations[n], j["armQ"][n], at + " armQ " + std::to_string(n));
            }
        }
    }
    if (!j["elbowR"].is_null()) {
        compareElbow(check, st.rightElbow, j["elbowR"], at + " elbow R");
    }
    check.require(st.leftElbow.has_value() == !j["elbowL"].is_null(), at + " elbow L given");
    if (st.leftElbow && !j["elbowL"].is_null()) {
        compareElbow(check, *st.leftElbow, j["elbowL"], at + " elbow L");
    }
    for (const biped::Side s : biped::sides) {
        check.near(st.feet[biped::index(s)], j["feet"][biped::index(s)], at + " feet");
    }
    const std::array<const char*, 2> names{"bat", "bottle"};
    for (std::size_t n = 0; n < 2; ++n) {
        const int a = body.attachment(names[n]);
        if (a >= 0 && !j["prop"][n].is_null()) {
            const biped::WristAngles& w = st.propKept[static_cast<std::size_t>(a)];
            check.near(w.f, j["prop"][n][0], at + " prop f");
            check.near(w.d, j["prop"][n][1], at + " prop d");
            check.near(w.w, j["prop"][n][2], at + " prop w");
        }
    }
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: biped_slope_tests <biped-slope-*.json>\n");
        return 2;
    }
    reference::Check check(argv[1]);
    const bipedReference::Bodies bodies;
    const Json& doc = check.doc();
    // The prototype climbs at any speed with the same steps; ours are a run's from `haste` on, which has
    // rules of its own (engine.animator.action, game.layered.*).
    biped::Tuning tuning;
    tuning.slope.haste = {1e6, 2e6};
    constexpr double pi = std::numbers::pi;
    for (const Json& seq : doc["sequences"]) {
        const biped::Body& body = bodies.get(seq["body"]);
        const std::string name = seq["name"].get<std::string>();
        const Ground ground(seq);
        check.setTolerance(number(seq["tolerance"]));
        std::optional<biped::Cheat> cheat;
        if (!seq["cheat"].is_null()) {
            cheat = biped::Cheat{number(seq["cheat"][0]), number(seq["cheat"][1]), number(seq["cheat"][2])};
        }
        std::optional<std::array<rig::JointParams, rig::maxBones>> base;
        if (!seq["base"].is_null()) {
            std::array<rig::JointParams, rig::maxBones> b{};
            for (std::size_t i = 0; i < seq["base"].size(); ++i) {
                if (!seq["base"][i].is_null()) {
                    b[i] = vec3(seq["base"][i]);
                }
            }
            base = b;
        }
        std::optional<math::ObliqueProjection> projection;
        if (!seq["proj"].is_null()) {
            projection = math::ObliqueProjection{number(seq["proj"][0]), number(seq["proj"][1]), 0};
        }
        // the start
        biped::SlopeState state;
        {
            const Json& start = seq["start"];
            biped::SlopeStartInput input;
            input.cheat = cheat;
            input.speedMs = optionalNumber(start.contains("v") ? start["v"] : Json());
            biped::GaitState gait;
            if (start.contains("prevPose")) {
                biped::SlopeBefore before;
                before.pose = bipedReference::readPose(start["prevPose"], body);
                before.x = number(start["prevX"]);
                before.y = number(start["prevY"]);
                input.previous = before;
                if (!start["prev2"].is_null()) {
                    input.beforeThat = biped::SlopeFrameBefore{
                        bipedReference::readPose(start["prev2"]["pose"], body), number(start["prev2"]["dt"])};
                }
                if (!start["gait"].is_null()) {
                    gait.phase = number(start["gait"]["phase"]);
                    for (std::size_t s = 0; s < 2; ++s) {
                        gait.feet[s].stance = start["gait"]["stance"][s].get<bool>();
                    }
                    input.gait = &gait;
                }
            }
            biped::slopeStart(body, tuning, state, input);
        }
        const double side = number(seq["side"]);
        int frame = 0;
        for (const Json& f : seq["frames"]) {
            const std::string at = name + " frame " + std::to_string(frame++);
            const Json& in = f["in"];
            const double kA = number(in[9]);
            const auto ahead = [&](double a, double dp) {
                return dp + 0.12 * (std::sin(4 * pi * (a + dp)) - std::sin(4 * pi * a)) / (4 * pi) * kA;
            };
            const auto phaseAt = [&](double s) {
                double lo = 0;
                double hi = 1;
                for (int i = 0; i < 30; i++) {
                    const double m = (lo + hi) / 2;
                    if (ahead(0, m) < s) {
                        lo = m;
                    } else {
                        hi = m;
                    }
                }
                return (lo + hi) / 2;
            };
            const auto push = [&](double q) { return std::cos(2 * pi * (2 * q - 0.45)) * kA; };
            biped::SlopeInput input;
            input.x = number(in[0]);
            input.y = number(in[1]);
            input.side = side;
            input.surface = biped::GroundQuery(ground);
            input.dtSeconds = number(in[2]);
            input.yawDeg = side > 0 ? 0 : -180;
            input.cheat = cheat;
            input.base = base;
            input.projection = projection;
            input.gripK = optionalNumber(in[10]);
            if (number(in[3]) != 0) {
                input.cycle = biped::SlopeCycle{.phase = number(in[4]),
                                                .lengthCm = number(in[5]),
                                                .frequencyHz = number(in[6]),
                                                .speedMs = number(in[7]),
                                                .duty = number(in[8]),
                                                .ahead = biped::FunctionRef<double(double, double)>(ahead),
                                                .phaseAt = biped::FunctionRef<double(double)>(phaseAt),
                                                .push = biped::FunctionRef<double(double)>(push)};
            }
            const biped::SlopeResult found = biped::slope(body, tuning, state, input);
            const Json& res = f["res"];
            check.near(found.pose.root, Json::array({res[0], res[1], res[2]}), at + " root");
            check.near(found.climbShare, res[3], at + " kA");
            check.near(found.groundAngleDeg, res[4], at + " aP");
            nearOptional(check, found.legRoomCm, res[5], at + " room");
            check.near(found.ankles[0], Json::array({res[6], res[7], res[8]}), at + " ankle R");
            check.near(found.ankles[1], Json::array({res[9], res[10], res[11]}), at + " ankle L");
            if (f.contains("out")) {
                bipedReference::comparePose(check, body, found.pose, f["out"], at + " pose");
                compareState(check, body, state, f["st"], at);
            }
        }
    }
    return check.finish("biped slope");
}
