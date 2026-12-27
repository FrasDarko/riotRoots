/// @file Tests of Puppetworks' head-less workbench: the movement's numbers and the three charts' editing, the
/// rig bench's pipeline and controls, its self tests, the view's geometry and the playground's run.
///
///     puppetworks_workbench_tests <case>      runs one case (see `cases` below); no argument runs them all
#include "prkos/model/model.hpp"
#include "workbench/arcHandles.hpp"
#include "workbench/curveCharts.hpp"
#include "workbench/layerBench.hpp"
#include "workbench/layerStrip.hpp"
#include "workbench/movementTuning.hpp"
#include "workbench/playback.hpp"
#include "workbench/playground.hpp"
#include "workbench/rigBench.hpp"
#include "workbench/rigChecks.hpp"
#include "workbench/viewing.hpp"

#include <cmath>
#include <cstdio>
#include <functional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {
using namespace puppetworks;
namespace pl = prkos::platformer;
namespace biped = prkos::biped;
using prkos::math::Vec2;
using prkos::math::Vec3;

void require(bool condition, std::string_view message) {
    if (!condition) {
        throw std::runtime_error(std::string(message));
    }
}
bool near(double a, double b, double tolerance = 1e-9) {
    return std::abs(a - b) <= tolerance;
}

// ---- the movement's numbers ---------------------------------------------------------------------

void movementTuning() {
    MovementTuning tuning;
    pl::Model model = buildModel(tuning);
    const pl::Model engine;
    require(model.params.runSpeed == engine.params.runSpeed &&
                model.speedCurves.profiles().run.rise == engine.speedCurves.profiles().run.rise &&
                model.jumpCurves.profiles().jump.heightStatures ==
                    engine.jumpCurves.profiles().jump.heightStatures &&
                model.climbRhythm.params().duty == engine.climbRhythm.params().duty,
            "the defaults are the engine's");
    require(!refreshModel(model, tuning), "nothing to rebuild when nothing changed");
    tuning.params.gravity = 60 * pl::unitsPerMetre;
    require(!refreshModel(model, tuning) && model.params.gravity == tuning.params.gravity,
            "parameters are copied without rebuilding a curve");
    tuning.jump.jump.heightStatures = 1.5;
    require(refreshModel(model, tuning) && model.jumpCurves.profiles().jump.heightStatures == 1.5,
            "a changed jump profile rebuilds the jump curves");
    tuning.climb.duty = 0.6;
    require(refreshModel(model, tuning) && model.climbRhythm.params().duty == 0.6, "and the climb's rhythm");

    std::set<const pl::ParamSlider*> seen;
    std::size_t count = 0;
    for (const ParamGroup& group : paramGroups()) {
        require(!group.sliders.empty() && !group.title.empty(), "no empty group");
        for (const pl::ParamSlider* s : group.sliders) {
            seen.insert(s);
            ++count;
        }
    }
    const auto crouches = std::ranges::count_if(pl::paramSliders(), [](const pl::ParamSlider& s) {
        return std::string_view(s.key).starts_with("crouch");
    });
    require(crouches > 0 && count + std::size_t(crouches) == pl::paramSliders().size() &&
                seen.size() == count,
            "every slider appears once, but the crouch's");
    require(paramGroups().front().title == "Ground and air" &&
                paramGroups().front().sliders.front()->member == &pl::Params::runSpeed,
            "the groups keep the table's order");

    const PhysicsSummary summary = physicsSummary(buildModel(MovementTuning{}), 2);
    require(summary.jumps.starts_with("Jump: tap ") && summary.jumps.find("hold 3.50 m") != std::string::npos,
            "the held jump is 2 statures: " + summary.jumps);
    require(summary.landings.find("rolls from 2 m/s") != std::string::npos,
            "the roll speed: " + summary.landings);
}

// ---- the charts ---------------------------------------------------------------------------------

void speedChart() {
    MovementTuning tuning;
    pl::Model model = buildModel(tuning);
    CurveChart chart(CurveChart::Kind::Speed, tuning);
    require(near(chart.span(), (0.24 + 0.3 + 0.14) * 1.25) && chart.top() == 12, "fitted to the run");
    toolkit::Graph graph;
    chart.describe(tuning, model, std::nullopt, graph);
    require(graph.handles.size() == CurveChart::handleCount && graph.traces.size() == 2,
            "six handles, two curves");
    require(graph.traces[0].colour == toolkit::Rgba::hex(0x3d525e) && graph.traces[1].points.size() == 162,
            "the walk faint first, the run bright on top");
    require(near(graph.handles[CurveChart::Top].at.x, 0.24) && near(graph.handles[CurveChart::Top].at.y, 9.6),
            "the top at Ta and V");
    require(near(graph.traces[1].points[80].y, 9.6) && near(graph.traces[1].points[81].x, 0.24 + 0.3),
            "the speed-up reaches V at Ta, the stop starts after the cruise");

    // The top: Ta in hundredths, V in tenths, and it sets the run speed.
    chart.grab(CurveChart::Top);
    require(chart.drag(CurveChart::Top, {0.3141, 7.04}, tuning), "the top moves");
    require(near(tuning.speed.run.riseSeconds, 0.31) && near(tuning.params.runSpeed, 7.0 * 25, 1e-9),
            "Ta and the run speed follow it");
    // A shape point is held in the unit square.
    chart.grab(CurveChart::FallSecond);
    require(chart.part() == CurveChart::Part::Fall && chart.partName() == "stop", "the stop is grabbed");
    chart.drag(CurveChart::FallSecond, {5, -3}, tuning);
    require(tuning.speed.run.stop[2] == 1 && tuning.speed.run.stop[3] == 0, "held in the square");
    // A preset on the grabbed part.
    chart.applyPreset(0, tuning); // linear
    require(tuning.speed.run.stop == pl::speedCurvePresets()[0].falling, "the preset on the stop");
    chart.selectTab(1);
    chart.grab(CurveChart::End);
    chart.drag(CurveChart::End, {0.15 + 0.3 + 0.2, 0}, tuning);
    require(near(tuning.speed.walk.stopSeconds, 0.2), "the walk's Td");
    chart.defaults(tuning);
    require(tuning.speed.run.riseSeconds == 0.24 && tuning.speed.walk.stopSeconds == 0.1 &&
                near(tuning.params.runSpeed, 7.0 * 25),
            "Defaults restore the curves, not the speeds");

    // The live point: where a running body is on the run's curve.
    refreshModel(model, tuning);
    pl::Body body;
    body.groundSpeedPoint = {pl::Gait::Run, pl::SpeedPoint::Part::SpeedUp, 0.5, 100};
    const std::optional<LivePoint> live = chart.live(body, model);
    require(live && live->tab == 0 && near(live->seconds, 0.12) && near(live->value, 4),
            "halfway up the run");
    chart.describe(tuning, model, live, graph);
    require(graph.marker && near(graph.marker->at.x, 0.12), "the marker is drawn there");
    body.climb = pl::ClimbContact{};
    require(!chart.live(body, model), "none while she climbs");
    body.climb.reset();
    body.groundSpeedPoint = {};
    require(!chart.live(body, model), "no live point at rest");
}

void jumpChart() {
    MovementTuning tuning;
    pl::Model model = buildModel(tuning);
    CurveChart chart(CurveChart::Kind::Jump, tuning);
    require(chart.top() == std::max(2.0, std::ceil(3.5 * 1.25)), "fitted to the jump's height");
    toolkit::Graph graph;
    chart.describe(tuning, model, std::nullopt, graph);
    require(graph.traces.size() == 3 && graph.traces[0].stroke == toolkit::Stroke::Dashed,
            "the tap jump dashed under the curves");
    require(!graph.labels.empty() && graph.labels[0].text.starts_with("tap "), "and labelled");
    chart.grab(CurveChart::Top);
    chart.drag(CurveChart::Top, {0.3, 2.62}, tuning);
    require(near(tuning.jump.jump.heightStatures * tuning.jump.statureMetres, 2.6, 1e-9) &&
                near(tuning.jump.jump.riseSeconds, 0.3),
            "the top sets the height (in 5 cm) and Tu");
    refreshModel(model, tuning);
    pl::Body body;
    body.jump = model.jumpCurves.start(pl::JumpKind::Double);
    model.jumpCurves.verticalSpeed(*body.jump, 0.1);
    const std::optional<LivePoint> live = chart.live(body, model);
    require(live && live->tab == 1 && near(live->seconds, 0.1, 1e-6) && live->value > 0,
            "a double jump under way");
    chart.defaults(tuning);
    require(tuning.jump.jump.heightStatures == 2, "Defaults restore the heights too");
}

void climbChart() {
    MovementTuning tuning;
    pl::Model model = buildModel(tuning);
    ClimbChart chart(tuning);
    toolkit::Graph graph;
    chart.describe(tuning, model, 0.05, std::nullopt, graph);
    require(graph.handles.size() == ClimbChart::handleCount && graph.lanes.size() == 3,
            "five handles, three lanes");
    require(graph.handles[ClimbChart::Duty].shape == toolkit::HandleShape::Bar, "the stance's end is a bar");
    for (const toolkit::GraphLane& lane : graph.lanes) {
        require(lane.areas.size() >= 1 && lane.areas.size() <= 2, "one swing a cycle (split where it wraps)");
    }
    require(
        near(graph.handles[ClimbChart::Peak].at.y, tuning.params.climbSpeed / 25 * model.climbRhythm.peak()),
        "the peak at V times peak");

    chart.drag(ClimbChart::Average, {1, 3.14}, tuning, model);
    require(near(tuning.params.climbSpeed, 3.1 * 25), "the average sets the climb speed, in tenths");
    chart.drag(ClimbChart::Duty, {0.999, 0}, tuning, model);
    require(tuning.climb.duty == 0.92, "the stance is held to 92 %");
    refreshModel(model, tuning);
    const double average = tuning.params.climbSpeed / 25, cycle = tuning.climb.cycleSeconds;
    chart.drag(ClimbChart::Peak, {0.2 * cycle, average * 1.8}, tuning, model);
    refreshModel(model, tuning);
    require(near(model.climbRhythm.peak(), 1.8, 1e-3) && near(tuning.climb.pushPhase, 0.4),
            "the peak's height gives the sharpness, its time the phase");
    chart.drag(ClimbChart::Trough, {0.7 * cycle, average * 0.3}, tuning, model);
    refreshModel(model, tuning);
    require(near(model.climbRhythm.trough(), 0.3, 1e-3),
            "the trough's height gives the share between pushes");
    chart.applyPreset(4, tuning); // even
    require(tuning.climb.betweenShare == 1, "the even preset");
    chart.defaults(tuning);
    require(tuning.climb.duty == 0.58 && tuning.climb.betweenShare == 0.55, "Defaults");

    pl::Body body;
    require(!chart.live(body, tuning), "no live point off a climb");
    body.climb = pl::ClimbContact{1, 60};
    body.climbBaseSpeed = 50;
    body.climbPhase = 3.25;
    body.velocity = {25, -40};
    const std::optional<LivePoint> live = chart.live(body, tuning);
    require(live && near(live->seconds, 0.25 * cycle) && near(live->value, 2, 1e-9),
            "the phase's place, the speed along");
}

// ---- the rig bench ------------------------------------------------------------------------------

void rigBench() {
    RigBench bench;
    require(bench.mode() == RigMode::Idle, "it starts idle");
    const biped::Solved& idle = bench.solved();
    require(std::abs(idle.points[biped::HeelR].y) < 1, "standing on the ground");
    for (int i = 0; i < 120; ++i) {
        bench.frame(1.0 / 60);
    }
    require(near(bench.idleSeconds(), 2, 1e-9), "two seconds of idle");
    require(bench.status().size() == 3, "mode, idle and bat lines");

    bench.setSpeed(6);
    require(bench.mode() == RigMode::Gait, "a speed button starts the walk and run");
    for (int i = 0; i < 60; ++i) {
        bench.frame(1.0 / 60);
    }
    const double perMetre = 100 * bench.body().unitsPerCm();
    require(near(bench.walkedX(), 6 * perMetre, 1e-6), "a second at 6 m/s");
    bench.solved();
    require(bench.status().size() == 4 && bench.status()[1].find("run") != std::string::npos, "running");

    bench.brake();
    for (int i = 0; i < 120 && bench.currentSpeedMs() > 0.3; ++i) {
        bench.frame(1.0 / 60);
    }
    require(near(bench.currentSpeedMs(), 0.3), "braked to 0.3 m/s at 6 m/s^2 within two seconds");
    bench.controls.speedMs = 3;
    bench.accelerate();
    bench.frame(0.25);
    require(near(bench.currentSpeedMs(), 0.3 + 6 * 0.05), "a long frame is held to 1/20 s");

    bench.turn();
    for (int i = 0; i < 30; ++i) {
        bench.frame(1.0 / 60);
    }
    require(!bench.turning() && bench.controls.facingDeg == -180, "a turn ends facing left");
    const double before = bench.walkedX();
    bench.frame(1.0 / 60);
    require(bench.walkedX() < before, "and walks left");

    const double x = bench.walkedX();
    bench.frame(0);
    require(bench.walkedX() == x, "paused: no time passes");

    bench.loadPose("tpose");
    bench.setJoint(biped::UpperarmR, 0, 40);
    require(bench.mode() == RigMode::Pose && bench.joints()[biped::UpperarmR].x == 40,
            "a joint edit poses her");
    const Vec3 hand = bench.solved().bones[biped::HandR].start;
    bench.setJoint(biped::UpperarmR, 0, 80);
    require(bench.solved().bones[biped::HandR].start != hand, "the edit is solved at once");
    bench.resetJoints();
    require(bench.joints()[biped::UpperarmR].x == 0, "reset joints");

    RigBench looking, ahead;
    looking.controls.look = true;
    looking.controls.lookAtM = {1, 2.5};
    for (int i = 0; i < 30; ++i) {
        looking.frame(1.0 / 60);
        ahead.frame(1.0 / 60);
        looking.solved();
        ahead.solved();
    }
    require(looking.solved().bones[biped::Head].rotation != ahead.solved().bones[biped::Head].rotation,
            "the head looks up at the point");
}

void rigChecks() {
    const std::vector<Check> body = bodyChecks();
    require(!body.empty(), "the body's checks");
    for (const Check& c : body) {
        require(c.ok, "body check fails: " + c.name + " " + c.info);
    }
    RigBench bench;
    const std::vector<Check> quality = qualityChecks(bench.body(), bench.tuning());
    require(quality.size() == 5, "one quality measurement per terrain");
    for (const Check& c : quality) {
        std::printf("     %s: %s\n", c.name.c_str(), c.info.c_str());
        require(c.measure && c.info.find("(431 frames)") != std::string::npos, "the whole ramp is measured");
    }
}

// ---- the layers ---------------------------------------------------------------------------------

void layerBench() {
    prkos::layers::Animation animation;
    LayerBench bench(animation);
    const auto headUp = [&] { return -bench.solved().points[biped::HeadCentre].y; };
    for (const prkos::layers::State state : LayerBench::states()) {
        for (const bool left : {false, true}) {
            bench.controls.state = state;
            bench.controls.left = left;
            bench.controls.playing = !LayerBench::turnsOver(state) && state != prkos::layers::State::Leap;
            for (int i = 0; i < 60; ++i) {
                bench.frame(1. / 60);
            }
            require(headUp() > (inAir(state) || !LayerBench::turnsOver(state) ? 25 : 10),
                    "she is upright: " + std::string(prkos::layers::labelOf(state)));
            const auto& bones = bench.solved().bones;
            const Vec3 forward = prkos::math::rotate(bones[biped::Pelvis].rotation, {1, 0, 0});
            require(state == prkos::layers::State::Cartwheel ? forward.z < -.9
                    : left                                   ? forward.x < -.5
                                                             : forward.x > .5,
                    "and faces the way she is told to, in a cartwheel the viewer");
        }
    }
    // Turned over she is on her head, whichever way she faces; played, she goes round.
    for (const bool left : {false, true}) {
        bench.controls = {
            .state = prkos::layers::State::Cartwheel, .spinDeg = 90, .left = left, .playing = false};
        bench.frame(.5);
        const Vec3 up = bench.solved().points[biped::HeadCentre] - bench.solved().bones[biped::Pelvis].start;
        require(left ? up.x < -10 : up.x > 10, "a quarter of a turn lays her forward");
        bench.controls.spinDeg = 180;
        bench.frame(.5);
        require(headUp() < bench.solved().bones[biped::Pelvis].start.y * -1,
                "half a turn puts her on her head");
    }
    bench.controls.playing = true;
    bench.frame(.1);
    require(bench.controls.spinDeg > 200, "a turn that plays goes on");
    // A leap onto a wall is made by its progress: half round before it, and played onto one after the other,
    // each time with the other arm first.
    for (const bool left : {false, true}) {
        const auto facing = [&](double progress) {
            bench.controls = {
                .state = prkos::layers::State::Leap, .leap = progress, .left = left, .playing = false};
            bench.frame(.5);
            const Vec3 to = prkos::math::rotate(bench.solved().bones[biped::Pelvis].rotation, {1, 0, 0});
            return to.x / std::hypot(to.x, to.z) * (left ? -1 : 1); // (however far she leans)
        };
        require(facing(.1) > .8 && facing(.9) < -.8, "off one wall forward, to the next with her back");
        bench.controls.leap = .95;
        bench.controls.playing = true;
        bench.frame(.1 * LayerBench::leapSeconds);
        require(bench.controls.leap < .1 && bench.controls.left != left && bench.controls.leapsOther,
                "and back again");
    }
    // Playing, she works for her balance in the air, and a change of her way throws her off it.
    const auto hands = [&](double alongAfter) { // over half a round of the arms
        bench.controls = {.state = prkos::layers::State::Idle, .alongPerRun = 1};
        bench.frame(1);
        bench.controls.state = prkos::layers::State::Rise;
        bench.controls.risePerJump = 1;
        std::vector<Vec3> places;
        for (int i = 0; i < 94; ++i) {
            bench.controls.alongPerRun = i < 60 ? 1 : alongAfter;
            bench.frame(1. / 120);
            places.push_back(bench.solved().bones[biped::HandL].end);
        }
        places.erase(places.begin(), places.begin() + 60);
        return places;
    };
    const std::vector<Vec3> steady = hands(1), turnedBack = hands(-1);
    double balancing = 0, thrownOff = 0;
    for (std::size_t i = 0; i < steady.size(); ++i) {
        balancing = std::max(balancing, length(steady[i] - steady[0]) * 4);
        thrownOff = std::max(thrownOff, length(turnedBack[i] - steady[i]) * 4);
    }
    std::printf("  the free hand goes %.0f cm in half a round, and %.0f cm elsewhere when she turns back\n",
                balancing, thrownOff);
    require(balancing > 20 && thrownOff > 15, "she balances with her arms");
    // An edit shows at once, and the held shape follows the vertical speed.
    bench.controls = {.state = prkos::layers::State::Rise, .risePerJump = 1, .playing = false};
    bench.frame(.5);
    const Vec3 knee = bench.solved().bones[biped::ThighR].end;
    bench.controls.risePerJump = .5;
    bench.frame(.5);
    require(length(knee - bench.solved().bones[biped::ThighR].end) > .05, "the vertical speed moves her");
    bench.controls.risePerJump = 1;
    animation.shapes[prkos::layers::ShapeName::Rise].nearThigh = 60;
    bench.frame(.5);
    require(bench.solved().bones[biped::ThighR].end.y < knee.y - 3, "a changed number moves her knee");
    // Down a wall her feet and her free hand are on it, whichever side it is on; the bat's hand holds
    // nothing.
    animation = {};
    for (const bool left : {false, true}) {
        bench.controls = {.state = prkos::layers::State::Wall, .left = left};
        for (int i = 0; i < 60; ++i) {
            bench.frame(1. / 60);
        }
        const double wall = bench.wallX().value();
        require(left ? wall > 0 : wall < 0, "the wall is behind her");
        const auto off = [&](int point) { return std::abs(bench.solved().points[point].x - wall) * 4; };
        require(off(biped::HeelR) < 5 && off(biped::HeelL) < 5, "both heels slide on the wall");
        require(off(biped::TipR) > 8 && off(biped::TipL) > 8, "her toes point away from the wall");
        const double wrist = std::abs(bench.solved().bones[biped::HandL].start.x - wall) * 4;
        require(wrist < 5, "her free hand braces against either wall");
    }
    require(!LayerBench(animation).wallX(), "there is no wall in the other states");
    // What the layers took is measured, and is the whole of it.
    require(bench.costs().microseconds() > 0 && bench.costs()[prkos::layers::Layer::Base] > 0,
            "every layer's cost is told");
    // The same phase of a run is the same pose, from wherever it is asked for.
    bench.setRunPhase(.3);
    const Vec3 toe = bench.solved().points[biped::TipR] - bench.solved().bones[biped::Pelvis].start;
    bench.setRunPhase(.8);
    bench.setRunPhase(.3);
    const Vec3 again = bench.solved().points[biped::TipR] - bench.solved().bones[biped::Pelvis].start;
    require(length(toe - again) < 1e-9, "a phase of the stride is a pose");
    // A strike held at its contact puts the bat on the arc's contact in every state; the arc drawn over her
    // is the same one, and a handle dragged there is where the bat goes.
    const auto tipM = [&] { return metresOf(bench.solved(), bench.solved().attachments[0].end); };
    for (const prkos::layers::State state : LayerBench::states()) {
        for (const bool left : {false, true}) {
            bench.controls = {.state = state,
                              .spinDeg = LayerBench::turnsOver(state) ? 130. : 0.,
                              .strikes = true,
                              .left = left,
                              .playing = false};
            bench.frame(1. / 60);
            const double boxM = bench.walkedX() * .04;
            ArcHandles arc = arcHandles(bench.body(), animation, bench.controls.aim, left ? -1 : 1,
                                        bench.batSide(), {boxM, 0});
            const ArcHandle contact{.key = prkos::layers::contactKey, .part = ArcPart::Bat};
            const auto off = [&] {
                const Vec3 apart = tipM() - placeOf(arc, contact);
                return length(apart);
            };
            require(off() < .01,
                    "the bat is on the arc at its contact: " + std::string(prkos::layers::labelOf(state)));
            const prkos::layers::BatArcs before = animation.arcs;
            const Vec3 hand = placeOf(arc, {.key = contact.key, .part = ArcPart::Forearm});
            dragHandle(animation, arc, contact, {hand.x + arc.side * .3, hand.y - .3},
                       [](Vec3 m) { return prkos::math::Vec2{m.x, m.y}; });
            require(animation.arcs[arc.aim][contact.key].angles.bat == 45, "the bat points at the mouse");
            bench.frame(1. / 60);
            arc = arcHandles(bench.body(), animation, bench.controls.aim, left ? -1 : 1, bench.batSide(),
                             {boxM, 0});
            require(off() < .01, "and she strikes where it was dragged to");
            animation.arcs = before;
        }
    }
}

/// A strip is played as the game plays it: its pictures are the poses the bench comes to by itself.
void layerStrip() {
    using prkos::layers::State;
    const prkos::layers::Animation animation;
    for (const State state : LayerBench::states()) {
        for (const bool strikes : {false, true}) {
            const LayerControls shown{.state = state,
                                      .spinDeg = LayerBench::turnsOver(state) ? 100. : 0.,
                                      .strikes = strikes,
                                      .playing = false};
            LayerStrip strip(animation, shown);
            std::vector<prkos::biped::Solved> poses{strip.bench().solved()};
            double contactMs = 1e9, contactSpin = 0;
            while (strip.next()) {
                poses.push_back(strip.bench().solved());
                if (strip.picture() == LayerStrip::contactPicture) {
                    contactMs = strip.bench().controls.strikeMs;
                    contactSpin = strip.bench().controls.spinDeg;
                }
            }
            const std::string where(prkos::layers::labelOf(state));
            require(poses.size() == LayerStrip::pictures && strip.picture() == LayerStrip::pictures - 1,
                    "a strip has twelve pictures: " + where);
            const auto apart = [&](std::size_t a, std::size_t b, int bone) {
                return length(poses[a].bones[bone].end - poses[a].bones[biped::Pelvis].start -
                              poses[b].bones[bone].end + poses[b].bones[biped::Pelvis].start);
            };
            const bool goes = strikes || state == State::Run || state == State::Rise ||
                              state == State::Middle || state == State::Reach || state == State::Leap ||
                              LayerBench::turnsOver(state);
            // (the end of a swing is held, and so is the shape that reaches for the ground)
            const bool flies = inAir(state) && !LayerBench::turnsOver(state);
            const std::size_t last = strikes ? 8 : flies ? 7 : poses.size();
            for (std::size_t i = 1; goes && i < last; ++i) {
                require(apart(i, i - 1, biped::HandR) + apart(i, i - 1, biped::FootR) > .02,
                        "no two pictures after each other are the same: " + where);
            }
            if (strikes) {
                require(std::abs(contactMs) < 1e-9, "one of them is the contact: " + where);
                require(!LayerBench::turnsOver(state) || std::abs(contactSpin - 100) < 1e-6,
                        "with the turn she was asked to be in: " + where);
            }
        }
    }
}

// ---- the view's geometry ------------------------------------------------------------------------

void viewing() {
    ViewSettings view;
    const Vec3 p{1, -1.2, 0.5};
    require(project(view, {}, p) == Vec2{1, -1.2 - 0.4 * 0.5}, "the picture's rise");
    view.obliqueX = 0.2;
    require(near(project(view, {}, p).x, 1 + 0.2 * 0.5), "and its shear");

    // The sheared palette moves a vertex as the projection does.
    prkos::model::JointMatrix m{1, 0, 0, 0.1, 0, 1, 0, -0.5, 0, 0, 1, 0.3};
    std::array<prkos::model::JointMatrix, 1> palette{m};
    shearPalette(palette, view.obliqueX);
    const Vec3 v{0.2, 0.4, 0.1};
    const auto apply = [](const prkos::model::JointMatrix& j, Vec3 a) {
        return Vec3{j[0] * a.x + j[1] * a.y + j[2] * a.z + j[3], j[4] * a.x + j[5] * a.y + j[6] * a.z + j[7],
                    j[8] * a.x + j[9] * a.y + j[10] * a.z + j[11]};
    };
    const Vec3 plain = apply(m, v);
    const Vec3 sheared = apply(palette[0], v);
    require(near(sheared.x, plain.x + 0.2 * plain.z, 1e-6) && near(sheared.y, plain.y, 1e-6),
            "the shear in the palette is the projection's");

    // The orbit: no turn is the plain front view; the palette turns as the projection does.
    view.orbit = true;
    view.orbitYawDeg = 0;
    view.orbitPitchDeg = 0;
    const Vec2 front = project(view, {0.3, -1, 0}, p);
    require(near(front.x, p.x, 1e-12) && near(front.y, p.y, 1e-12), "the orbit at 0, 0 looks from the front");
    view.orbitYawDeg = -35;
    view.orbitPitchDeg = 18;
    const Vec3 pivot{0.5, -1, 0.1};
    Vec3 origin{0.4, -0.2, 0.05};
    palette = {m};
    orbitPalette(palette, origin, pivot, orbitRotation(view.orbitYawDeg, view.orbitPitchDeg));
    const Vec3 world = origin + apply(palette[0], v);
    const Vec2 expected = project(view, pivot, Vec3{0.4, -0.2, 0.05} + plain);
    require(near(world.x, expected.x, 1e-5) && near(world.y, expected.y, 1e-5),
            "the turned palette is the view's");
    const Rotation r = orbitRotation(30, 40);
    const Vec3 a = rotate(r, {1, 2, 3});
    require(near(dot(a, a), 14, 1e-9), "the orbit is a rotation");

    // The light: the defaults are the renderer's sun.
    view = {};
    const std::array<float, 3> sun = towardsSun(view);
    const std::array<double, 3> level{-.39262, -.84197, .37}; // paint::PlainLight's default (not linked here)
    for (std::size_t i = 0; i < 3; ++i) {
        require(near(sun[i], level[i], 0.01), "the default sun is the level's");
    }

    // The overlay of a standing pose: bones, joints, the bat, the range, the centre of mass.
    RigBench bench;
    bench.setMode(RigMode::Pose);
    const biped::Solved& solved = bench.solved();
    DisplaySettings display;
    display.skeleton = display.joints = display.bat = display.limits = true;
    OverlayGeometry overlay;
    describeOverlay(bench.body(), solved, view, display, {}, 0, overlay);
    const std::size_t bones = bench.body().skeleton().bones().size();
    require(overlay.lines.size() > bones + 49 && overlay.dots.size() > bones, "everything is there");
    std::vector<Vec3> rim;
    jointRangeRim(bench.body(), solved, biped::UpperarmR, rim, 24);
    require(rim.size() == 25 && near(prkos::math::length(rim[0] - solved.bones[biped::UpperarmR].start),
                                     prkos::math::length(solved.bones[biped::UpperarmR].end -
                                                         solved.bones[biped::UpperarmR].start),
                                     1e-6),
            "the rim is the arm's length from the shoulder");
    jointRangeRim(bench.body(), solved, biped::Pelvis, rim);
    require(rim.empty(), "the pelvis is free: no range");
}

// ---- the playground -----------------------------------------------------------------------------

void playground() {
    const pl::Model model = buildModel(MovementTuning{});
    Playground play;
    play.respawn(model);
    require(play.body().position == Vec2{0, 0}, "placed at the start");
    prkos::input::Controls scripted(play.actions().set);
    const prkos::input::ActionScript demo = play.demo();
    bool jumped = false, doubled = false, climbed = false, ran = false;
    double t = 0;
    for (int i = 0; i < 60 * 7; ++i, t += 1.0 / 60) {
        const prkos::animator::Frame& frame =
            play.advance(1.0 / 60, scripted.update(demo.valuesAt(t)), model);
        jumped |= play.body().jump.has_value();
        doubled |= play.body().jumpsMade == 2;
        climbed |= play.body().climb.has_value() && frame.move == prkos::animator::Move::Climb;
        ran |= frame.move == prkos::animator::Move::Gait && play.body().groundSpeedPoint.speed > 9 * 25;
    }
    require(ran && jumped && doubled, "the demo runs, jumps and double-jumps");
    require(climbed, "and climbs the hill");
    require(play.body().position.x > 33 * 25, "and gets over it");
    require(play.course().topAt(26 * 25) < 0 && play.course().topAt(0) == 0,
            "the hill is up, the floor at 0");

    // A key held for a second swings once.
    std::array<double, prkos::input::maxActions> values{};
    values[std::size_t(play.actions().swing.index)] = 1;
    int contacts = 0;
    for (int i = 0; i < 90; ++i) {
        if (i == 60) {
            values = {};
        }
        contacts += play.advance(1.0 / 60, scripted.update(values), model).swingContact ? 1 : 0;
    }
    require(contacts == 1, "a held key swings once, not again as it is let go");

    // Respawn, from the keyboard's action.
    values[std::size_t(play.actions().respawn.index)] = 1;
    play.advance(1.0 / 60, scripted.update(values), model);
    require(play.body().position.x < 1, "R starts again");
}

// One speed, pause and single frame for every page.
void playback() {
    Playback playback;
    playback.begin(.02);
    require(playback.speed() == 1 && playback.runs() && playback.seconds() == .02,
            "it starts at the game's speed");
    playback.setSpeed(.25);
    playback.begin(.02);
    require(near(playback.seconds(), .005) && playback.wallSeconds() == .02 && playback.rate() == .25,
            "a quarter of the time passes");
    playback.toggle();
    playback.begin(.02);
    require(playback.paused() && !playback.runs() && playback.seconds() == 0, "none in a pause");
    playback.step();
    require(playback.seconds() == 0, "not before the next frame begins");
    playback.begin(.004);
    require(playback.runs() && near(playback.seconds(), 1. / 60) && near(playback.wallSeconds(), 1. / 60),
            "a single frame is 1/60 s of play at any speed");
    playback.begin(.004);
    require(playback.paused() && playback.seconds() == 0, "and paused again");
    playback.toggle();
    playback.step();
    playback.begin(.004);
    playback.begin(.004);
    require(playback.paused(), "a single frame pauses what plays");

    playback.setSpeed(9);
    require(playback.speed() == Playback::fastest, "held to the fastest");
    playback.setSpeed(0);
    require(playback.speed() == Playback::slowest, "and the slowest");
    playback.slower();
    require(playback.speed() == Playback::slowest, "nothing below it");
    for (std::size_t i = 1; i < Playback::speeds.size(); ++i) {
        playback.faster();
        require(playback.speed() == Playback::speeds[i], "through the speeds, up");
    }
    playback.faster();
    require(playback.speed() == Playback::fastest, "nothing above the fastest");
    playback.setSpeed(.3);
    playback.slower();
    require(playback.speed() == .25, "from between two the one below");
    playback.setSpeed(.3);
    playback.faster();
    require(playback.speed() == .5, "or above");
}

struct Case {
    const char* name;
    std::function<void()> run;
};
const Case cases[] = {
    {"movement-tuning", movementTuning}, {"speed-chart", speedChart}, {"jump-chart", jumpChart},
    {"climb-chart", climbChart},         {"rig-bench", rigBench},     {"rig-checks", rigChecks},
    {"layer-bench", layerBench},         {"layer-strip", layerStrip}, {"viewing", viewing},
    {"playground", playground},          {"playback", playback},
};

} // namespace

int main(int argc, char** argv) {
    const std::string_view only = argc > 1 ? argv[1] : "";
    int failed = 0;
    int ran = 0;
    for (const Case& c : cases) {
        if (!only.empty() && only != c.name) {
            continue;
        }
        ++ran;
        try {
            c.run();
            std::printf("ok   %s\n", c.name);
        } catch (const std::exception& e) {
            ++failed;
            std::printf("FAIL %s: %s\n", c.name, e.what());
        }
    }
    if (ran == 0) {
        std::printf("no case named %.*s\n", int(only.size()), only.data());
        return 2;
    }
    return failed == 0 ? 0 : 1;
}
