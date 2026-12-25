// game.play.reference.<part>: the play library against values recorded from the animation prototype
// (playerMagic src/playground.js at b108712: its player physics, animation, THE BALL and THE CRAWLER cut out
// of the source text and run with gjs around an analytic level - .local/player-port/traces/play.js).
//   throw          the Crawler's pitch: where from, at what velocity, its path; refused beyond its reach
//   seeds          pods stepped at the fixed step and drawn between steps, until they go
//   shot           the levels, a window's edges and bands, the levels planned, the shot's way and speed
//   hits           the plan's barrel swept against a seed's way: where the bat meets it
//   session-*      whole sessions: her, the Crawler, the pods, the meet, the hits and the predictions, frame
//                  by frame from the keys
// Usage: play_reference_tests <part> <fixture>
#include "motion/reference.hpp"
#include "play/session.hpp"
#include "prkos/strike/strike.hpp"

#include <array>
#include <cmath>
#include <cstdio>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using namespace seedAndSprocket::play;
using prkos::math::Vec2;
using prkos::math::Vec3;
using reference::Json;
using reference::number;

namespace {

constexpr double STEP = prkos::platformer::fixedStepSeconds;

// The trace script's analytic level, operation for operation.
struct TestLevel {
    double width = 0;
    double height = 0;
    double floor = 560;
    std::vector<std::array<double, 2>> ground;
    std::vector<std::array<double, 4>> boxes;

    explicit TestLevel(const Json& j) : width(number(j["width"])), height(number(j["height"])) {
        if (j.contains("floor")) {
            floor = number(j["floor"]);
        }
        for (const auto& p : j["ground"]) {
            ground.push_back({number(p[0]), number(p[1])});
        }
        for (const auto& b : j["boxes"]) {
            boxes.push_back({number(b[0]), number(b[1]), number(b[2]), number(b[3])});
        }
    }
    bool operator()(double x, double y) const {
        if (x < 0 || x >= width) {
            return true;
        }
        if (y < 0 || y >= height) {
            return false;
        }
        for (const auto& b : boxes) {
            if (x >= b[0] && x < b[2] && y >= b[1] && y < b[3]) {
                return true;
            }
        }
        std::size_t i = 0;
        while (i + 2 < ground.size() && x >= ground[i + 1][0]) {
            ++i;
        }
        const auto& a = ground[i];
        const auto& c = ground[i + 1];
        return y >= a[1] + (c[1] - a[1]) * (x - a[0]) / (c[0] - a[0]);
    }
};

Arena arenaOf(const TestLevel& level) {
    Arena a{level, level.width, level.height, 2, {}};
    a.spawns.batters = {{60, level.floor - 1}};
    a.spawns.crawlers = {{130, level.floor - 1}};
    return a;
}

// A fixture's value that may be null against an optional.
void nearOptional(reference::Check& check, std::optional<double> actual, const Json& expected,
                  const std::string& what) {
    check.require(actual.has_value() == !expected.is_null(), what + " (present)");
    if (actual && !expected.is_null()) {
        check.near(*actual, expected, what);
    }
}

void comparePath(reference::Check& check, const prkos::ballistics::BallPath& p, const Json& e,
                 const std::string& at) {
    check.equal(static_cast<int>(p.points.size()), e["n"].get<int>(), at + " points");
    if (p.points.empty() || p.points.size() != e["n"].get<std::size_t>()) {
        return;
    }
    check.near(p.points.back(), e["last"], at + " last");
    check.near(p.points[p.points.size() / 2], e["mid"], at + " middle");
    check.equal(static_cast<int>(p.bounces.size()), static_cast<int>(e["bounces"].size()), at + " bounces");
    for (std::size_t i = 0; i < p.bounces.size() && i < e["bounces"].size(); ++i) {
        check.near(p.bounces[i].point, e["bounces"][i], at + " bounce " + std::to_string(i));
        check.equal(p.bounces[i].pointIndex, e["bounces"][i][2].get<int>(), at + " bounce index");
    }
    check.require(p.rest.has_value() == !e["rest"].is_null(), at + " rest");
    if (p.rest && !e["rest"].is_null()) {
        check.near(*p.rest, e["rest"], at + " rest");
    }
}

// ------------------------------------------------------------------------------------------- throw
int throwPart(reference::Check& check) {
    const Json& doc = check.doc();
    const TestLevel level(doc["level"]);
    const Arena arena = arenaOf(level);
    const SeedBehaviours behaviours;
    SeedKinds kinds(behaviours);
    kinds.add(SeedKind{});
    CrawlerBot bot;
    check.near(bot.rig().widthCm, doc["rig"]["width"], "rig width");
    check.near(bot.rig().heightCm, doc["rig"]["height"], "rig height");
    check.near(bot.rig().rideHeightCm, doc["rig"]["rideH"], "rig ride height");
    const ThrowTuning T;
    int n = 0;
    for (const Json& c : doc["cases"]) {
        const std::string at = "case " + std::to_string(n++);
        bot.state.hasPose = true;
        bot.state.pose.position = reference::vec3(c["pose"]["pos"]);
        bot.state.pose.pitchRad = number(c["pose"]["pitch"]);
        prkos::platformer::Body her;
        her.position = {number(c["her"][0]), number(c["her"][1])};
        her.velocity = {number(c["her"][2]), number(c["her"][3])};
        her.facing = number(c["her"][4]) < 0 ? -1 : 1;
        const ThrowAim aim = bot.aimThrow(T, her, kinds.ball(0).gravity);
        check.equal(aim.inReach, !c["ball"].is_null(), at + " in reach");
        if (!aim.inReach) {
            // (the message's distance, one decimal)
            check.require(std::abs(aim.distanceMetres - number(c["refused"])) <= 0.05 + 1e-9,
                          at + " distance");
            continue;
        }
        const Json& b = c["ball"];
        check.near(aim.from, b["x"], at + " from");
        check.near(aim.velocity, b["v"], at + " velocity");
        check.near((aim.velocity.x < 0 ? -1 : 1) * T.spinRadPerSecond, b["w"], at + " spin");
        const prkos::ballistics::Ball ball = prkos::ballistics::makeBall(aim.from, aim.velocity);
        comparePath(check,
                    prkos::ballistics::predictPath(ball, T.pathSeconds, STEP, arena.solid, kinds.ball(0),
                                                   T.pathBounces),
                    b["path"], at + " path");
    }
    return check.finish("game.play.reference.throw");
}

// ------------------------------------------------------------------------------------------- seeds
void compareSeed(reference::Check& check, const Seed& s, const Json& e, const std::string& at,
                 std::size_t base = 1) {
    // [id, x, y, vx, vy, rx, ry, rot, flags, restT, t, bounces, ...]
    check.equal(static_cast<int>(s.id), e[0].get<int>(), at + " id");
    check.near(s.ball.position, Json::array({e[base], e[base + 1]}), at + " position");
    check.near(s.ball.velocity, Json::array({e[base + 2], e[base + 3]}), at + " velocity");
    check.near(s.drawnPosition, Json::array({e[base + 4], e[base + 5]}), at + " drawn");
    check.near(s.ball.rotationRad, e[base + 6], at + " rotation");
    const int flags = (s.ball.rolling ? 1 : 0) | (s.ball.atRest ? 2 : 0);
    check.equal(flags, e[base + 7].get<int>(), at + " rolling / at rest");
    check.near(s.restSeconds, e[base + 8], at + " rest time");
    check.near(s.ball.ageSeconds, e[base + 9], at + " age");
    check.equal(s.ball.bounces, e[base + 10].get<int>(), at + " bounces");
}

int seedsPart(reference::Check& check) {
    const Json& doc = check.doc();
    const TestLevel level(doc["level"]);
    const Arena arena = arenaOf(level);
    const SeedBehaviours behaviours;
    SeedKinds kinds(behaviours);
    kinds.add(SeedKind{});
    Seeds seeds(kinds, behaviours);
    for (const Json& s : doc["starts"]) {
        seeds.spawn(0, {number(s[0]), number(s[1])}, {number(s[2]), number(s[3])}, -1, SeedOrigin::Thrown,
                    number(s[4]));
    }
    std::vector<PlayEvent> events;
    std::size_t next = 0;
    const Json& steps = doc["steps"];
    for (int i = 0; i < 700 && next < steps.size(); ++i) {
        events.clear();
        seeds.step(STEP, arena, events);
        const Json& rec = steps[next];
        if (rec[0].get<int>() != i) {
            continue;
        }
        ++next;
        // (drawn at the trace's time between steps)
        seeds.interpolate(number(rec[1]));
        const std::string at = "step " + std::to_string(i);
        const Json& list = rec[2];
        check.equal(static_cast<int>(seeds.all().size()), static_cast<int>(list.size()), at + " seeds");
        for (std::size_t k = 0; k < list.size() && k < seeds.all().size(); ++k) {
            const Seed& s = seeds.all()[k];
            compareSeed(check, s, list[k], at + " seed " + std::to_string(s.id));
            check.near(s.drawnRotationRad, list[k][12], at + " drawn rotation");
        }
    }
    check.require(next == steps.size(), "every recorded step reached");
    return check.finish("game.play.reference.seeds");
}

// ------------------------------------------------------------------------------------------- shot
std::vector<WindowSample> profileOf(const Json& j) {
    std::vector<WindowSample> p;
    if (!j.is_null()) {
        for (const Json& s : j) {
            p.push_back({number(s[0]), number(s[1]), number(s[2])});
        }
    }
    return p;
}

int shotPart(reference::Check& check) {
    const Json& doc = check.doc();
    for (const Json& l : doc["levels"]) {
        const int n = l[0].get<int>();
        const double u = number(l[1]);
        const std::string at = "levels n " + std::to_string(n) + " u " + std::to_string(u);
        nearOptional(check, levelOf(u, n), l[2], at + " levelOf");
        nearOptional(check, levelAt(u, n, false), l[3], at + " levelAt");
        nearOptional(check, levelAt(u, n, true), l[4], at + " levelAt discrete");
    }
    int k = 0;
    for (const Json& c : doc["plans"]) {
        const std::string at = "plan " + std::to_string(k++);
        TimingTuning t;
        t.levels = c["set"]["levels"].get<int>();
        t.bandMs = number(c["set"]["band"]);
        t.waitSeconds = number(c["set"]["wait"]);
        t.waitMaxSeconds = number(c["set"]["waitMax"]);
        const std::vector<WindowSample> P = profileOf(c["profile"]);
        const double pass = number(c["pass"]);
        const LevelPlan L = planLevels(t, P, pass);
        check.equal(L.levels, c["n"].get<int>(), at + " levels");
        check.near(L.waitSeconds, c["W"], at + " wait");
        const auto E = levelEdges(P, L.waitSeconds, L.levels);
        check.require(E.has_value() == !c["edges"].is_null(), at + " edges present");
        if (E && !c["edges"].is_null()) {
            for (int i = 0; i <= L.levels; ++i) {
                check.near((*E)[static_cast<std::size_t>(i)], c["edges"][static_cast<std::size_t>(i)],
                           at + " edge");
            }
        }
        const auto B = levelBands(P, pass, L.waitSeconds, L.levels);
        for (int i = 0; i < L.levels; ++i) {
            check.near(B[static_cast<std::size_t>(i)], c["bands"][static_cast<std::size_t>(i)], at + " band");
        }
        const auto B3 = levelBands(P, pass, 0.3, 3);
        for (std::size_t i = 0; i < 3; ++i) {
            check.near(B3[i], c["bands3"][i], at + " band of three");
        }
    }
    const prkos::biped::Body body(prkos::biped::defaultBodySpec());
    const prkos::biped::SwingTuning swing;
    const TimingTuning timing;
    k = 0;
    for (const Json& w : doc["ways"]) {
        // [k, f, cS, vHer, vPod, lift, shotStep, d, v, lift(30 k)]
        const std::string at = "way " + std::to_string(k++);
        ShotTuning shotTuning;
        shotTuning.liftDeg = number(w[5]);
        shotTuning.shotStepDeg = number(w[6]);
        const ShotRules rules{body, swing, shotTuning, timing};
        const Vec2 d = shotDirection(rules, number(w[0]), w[1].get<int>());
        check.near(d, w[7], at + " direction");
        check.near(shotSpeed(rules, d, number(w[2]), number(w[3]), number(w[4])), w[8], at + " speed");
        check.near(liftedAim(shotTuning, number(w[0]) * 30), w[9], at + " lifted");
    }
    return check.finish("game.play.reference.shot");
}

// ------------------------------------------------------------------------------------------- hits
int hitsPart(reference::Check& check) {
    const Json& doc = check.doc();
    check.require(!doc["hits"].empty(), "the runs have hits");
    const prkos::math::ObliqueProjection projection{0, 0.4, 0};
    const ShotTuning shotTuning;
    check.near(seedHitRadius(SeedKind{}, shotTuning), doc["hits"][0]["rad"], "the pod's hit radius");
    int n = 0;
    for (const Json& h : doc["hits"]) {
        const std::string at =
            h["run"].get<std::string>() + " frame " + std::to_string(h["frame"].get<int>());
        // (as strikeFrame tests a seed: the plan's barrel from the last frame to this one, the seed's drawn
        // way)
        const prkos::strike::Striker bat{{reference::vec3(h["e0"][0]), reference::vec3(h["e0"][1])},
                                         {reference::vec3(h["e1"][0]), reference::vec3(h["e1"][1])},
                                         0,
                                         1.0 / 60,
                                         projection};
        prkos::strike::Target pod;
        pod.id = 1;
        pod.start = reference::vec2(h["p0"]);
        pod.end = reference::vec2(h["p1"]);
        pod.radius = number(h["rad"]);
        const auto c = prkos::strike::firstContact(bat, pod);
        check.require(c.has_value(), at + " hit");
        if (c) {
            check.near(c->targetPoint, h["at"], at + " where");
        }
        ++n;
    }
    std::printf("%d hits\n", n);
    return check.finish("game.play.reference.hits");
}

// ------------------------------------------------------------------------------------------- session
prkos::input::ActionFrame actionFrame(const PlayActions& a, int bits, int before) {
    const std::pair<int, prkos::input::ActionId> keys[] = {{1, a.left},   {2, a.right}, {4, a.jump},
                                                           {8, a.walk},   {16, a.down}, {32, a.aerial},
                                                           {64, a.swing}, {128, a.up},  {256, a.throwSeed}};
    prkos::input::ActionFrame f;
    for (const auto& [bit, id] : keys) {
        const auto i = static_cast<std::size_t>(id.index);
        const bool held = (bits & bit) != 0;
        const bool was = (before & bit) != 0;
        f.values[i] = held ? 1 : 0;
        f.heldBits.set(i, held);
        f.pressedBits.set(i, held && !was);
        f.releasedBits.set(i, !held && was);
    }
    return f;
}

TimingTuning timingOf(const Json& j) {
    TimingTuning t;
    t.reactMs = number(j["react"]);
    t.lagMs = number(j["lag"]);
    t.mid = j["mid"].get<bool>();
    t.waitSeconds = number(j["wait"]);
    t.waitMaxSeconds = number(j["waitMax"]);
    t.levels = j["levels"].get<int>();
    t.bandMs = number(j["band"]);
    t.ghosts = j["ghosts"].get<bool>();
    t.click = j["click"].get<bool>();
    t.discrete = j["discrete"].get<bool>();
    return t;
}

int phaseOf(prkos::biped::SwingPhase p) {
    return p == prkos::biped::SwingPhase::Off ? 0 : p == prkos::biped::SwingPhase::Wind ? 1 : 2;
}

void sessionRun(reference::Check& check, const Json& run, int& hits, int& predictions) {
    const std::string name = run["name"].get<std::string>();
    const TestLevel level(run["level"]);
    Arena arena = arenaOf(level);
    arena.spawns.batters = {reference::vec2(run["start"])};
    if (!run["crawler"].is_null()) {
        arena.spawns.crawlers = {reference::vec2(run["crawler"])};
    }
    SessionTuning tuning;
    // The recorded pitch windows and seed trajectories use the prototype's contact keys.
    tuning.batter.swing = prkos::biped::SwingTuning{};
    // (and its swing: loaded as long as the key is held)
    tuning.batter.swingSettings = {
        .mode = prkos::biped::SwingTuning::Mode::Hold, .chargeSeconds = 0.6, .speed = 1};
    tuning.timing = timingOf(run["timing"]);
    const SeedBehaviours behaviours;
    SeedKinds kinds(behaviours);
    kinds.add(SeedKind{});
    Session session(arena, tuning, kinds, behaviours);
    session.timeScale = number(run["rate"]);
    const Json& frames = run["frames"];
    const Json& recs = run["rec"];
    int before = 0;
    int ticks = 0;
    for (std::size_t i = 0; i < frames.size(); ++i) {
        const std::string at = name + " frame " + std::to_string(i);
        const int bits = frames[i][1].get<int>();
        const prkos::input::ActionFrame f = actionFrame(session.actions(), bits, before);
        before = bits;
        // In slow motion the original launcher settled on fractional ticks. Feed the
        // recorded launch height to the throw so every subsequent seed, meet and
        // prediction is still compared at the original precision.
        const bool slow = session.timeScale < 1;
        const bool recordedThrow = slow && i > 0 && f.pressed(session.actions().throwSeed);
        const auto ticksBefore = session.fixedSteps();
        auto& launcher = session.crawler(0).state.pose.position.y;
        const double heightBefore = launcher;
        if (recordedThrow) {
            launcher = number(recs[i - 1][1][1]);
        }
        session.step(number(frames[i][0]), std::span(&f, 1));
        if (recordedThrow && ticksBefore == session.fixedSteps()) {
            launcher = heightBefore;
        }
        const Json& r = recs[i];
        Batter& b = session.batter(0);
        // her
        check.near(b.body.position, Json::array({r[0][0], r[0][1]}), at + " her position");
        check.near(b.body.velocity, Json::array({r[0][2], r[0][3]}), at + " her velocity");
        check.near(b.drawnPosition, Json::array({r[0][4], r[0][5]}), at + " her drawn");
        // the Crawler
        const auto& cp = session.crawler(0).pose();
        check.near(cp.position.x, r[1][0], at + " crawler x");
        if (slow) {
            if (i > 0 && ticksBefore == session.fixedSteps()) {
                check.require(cp.position.y == heightBefore, at + " no tick leaves the launcher in place");
            }
            check.require(std::abs(cp.position.y - number(r[1][1])) < 0.001,
                          at + " fixed-step launcher stays at the recorded rest height");
        } else {
            check.near(cp.position.y, r[1][1], at + " crawler y");
        }
        check.near(cp.pitchRad, r[1][2], at + " crawler pitch");
        // the swing and the meet
        const Json& sw = r[2];
        check.equal(phaseOf(b.animator().swingState().phase), sw[0].get<int>(), at + " swing phase");
        check.equal(b.strikes, sw[1].get<int>(), at + " strikes");
        check.near(b.keyAimDeg, sw[2], at + " key aim");
        check.near(b.meet.aimDeg, sw[3], at + " meet aim");
        check.near(b.meet.delaySeconds, sw[4], at + " meet wait");
        check.near(b.meet.k, sw[5], at + " meet k");
        nearOptional(check, b.meet.level, sw[6], at + " meet level");
        nearOptional(check, b.meet.u, sw[7], at + " meet u");
        if (!sw[8].is_null()) {
            check.equal(b.meet.levels, sw[8].get<int>(), at + " meet levels");
        }
        check.equal(static_cast<int>(b.meet.k > 0 ? b.meet.seed : 0), sw[9].get<int>(), at + " meet seed");
        // the seeds
        const Json& list = r[3];
        const auto seeds = session.seeds().all();
        check.equal(static_cast<int>(seeds.size()), static_cast<int>(list.size()), at + " seeds");
        for (std::size_t k = 0; k < list.size() && k < seeds.size(); ++k) {
            const Seed& s = seeds[k];
            const Json& e = list[k];
            const std::string sat = at + " seed " + std::to_string(s.id);
            compareSeed(check, s, e, sat);
            check.near(s.ball.spinRadPerSecond, e[12], sat + " spin");
            check.require(s.hit.has_value() == !e[13].is_null(), sat + " hit");
            if (s.hit && !e[13].is_null()) {
                check.equal(s.hit->strike, e[13].get<int>(), sat + " hit by strike");
            }
            const SeedMeetMemory* m = nullptr;
            for (const SeedMeetMemory& q : b.help.memory) {
                if (q.seed == s.id) {
                    m = &q;
                }
            }
            const bool levelsKept = m && m->levels.has_value();
            check.require(levelsKept == !e[14].is_null(), sat + " levels kept");
            if (levelsKept && !e[14].is_null()) {
                check.equal(*m->levels, e[14].get<int>(), sat + " levels kept");
            }
            nearOptional(check, m ? m->waitSeconds : std::nullopt, e[15], sat + " wait kept");
            nearOptional(check, m ? m->aimDeg : std::nullopt, e[16], sat + " aim kept");
        }
        // what a release now would do
        const Json& pr = r[4];
        const std::optional<Prediction>& P = b.help.prediction;
        check.require(P.has_value() == !pr.is_null(), at + " prediction");
        if (P && !pr.is_null()) {
            ++predictions;
            check.equal(static_cast<int>(P->seed), pr[0].get<int>(), at + " prediction seed");
            check.near(P->at, Json::array({pr[1], pr[2]}), at + " prediction at");
            check.near(P->strikeSeconds, pr[3], at + " prediction time");
            check.near(P->speed, pr[4], at + " prediction speed");
            check.near(P->level, pr[5], at + " prediction level");
            nearOptional(check, P->u, pr[6], at + " prediction u");
            check.require(P->levels.has_value() == !pr[7].is_null(), at + " prediction levels");
            if (P->levels && !pr[7].is_null()) {
                check.equal(*P->levels, pr[7].get<int>(), at + " prediction levels");
            }
            check.equal(P->dim, pr[8].get<int>() != 0, at + " prediction dim");
            check.near(P->leadSeconds, pr[9], at + " prediction lead");
            check.equal(static_cast<int>(P->ghosts.size()), pr[10].get<int>(), at + " prediction ghosts");
            check.equal(P->path ? static_cast<int>(P->path->points.size()) : 0, pr[11].get<int>(),
                        at + " prediction path");
            check.near(P->direction, Json::array({pr[12], pr[13]}), at + " prediction direction");
            nearOptional(check, P->uShown, pr[14], at + " prediction place shown");
        }
        // the look-ahead the frame used
        const Json& la = r[5];
        if (!la.is_null()) {
            const auto id = static_cast<std::uint32_t>(la[2].get<int>());
            const auto h1 = b.help.lookAhead.her(0.5);
            const auto h2 = b.help.lookAhead.her(3.25);
            const auto s1 = b.help.lookAhead.seed(id, 2.5);
            const auto s2 = b.help.lookAhead.seed(id, -1.5);
            for (std::size_t q = 0; q < 4; ++q) {
                check.near(h1[q], la[0][q], at + " look-ahead her(0.5)");
                check.near(h2[q], la[1][q], at + " look-ahead her(3.25)");
                check.near(s1[q], la[3][q], at + " look-ahead seed(2.5)");
                check.near(s2[q], la[4][q], at + " look-ahead seed(-1.5)");
            }
        }
        bool refused = false;
        for (const PlayEvent& e : session.events()) {
            refused = refused || e.kind == PlayEvent::Kind::ThrowRefused;
            ticks += e.kind == PlayEvent::Kind::WayChanged ? 1 : 0;
            hits += e.kind == PlayEvent::Kind::Struck ? 1 : 0;
        }
        check.equal(refused, r[6].get<int>() != 0, at + " throw refused");
        check.equal(ticks, r[7].get<int>(), at + " ticks");
    }
}

int sessionPart(reference::Check& check, const std::string& part) {
    int hits = 0;
    int predictions = 0;
    for (const Json& run : check.doc()["runs"]) {
        sessionRun(check, run, hits, predictions);
    }
    std::printf("%d hits, %d frames with a prediction\n", hits, predictions);
    return check.finish(("game.play.reference." + part).c_str());
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: play_reference_tests <part> <fixture>\n");
        return 2;
    }
    try {
        const std::string part = argv[1];
        reference::Check check(argv[2]);
        if (part == "throw") {
            return throwPart(check);
        }
        if (part == "seeds") {
            return seedsPart(check);
        }
        if (part == "shot") {
            return shotPart(check);
        }
        if (part == "hits") {
            return hitsPart(check);
        }
        if (part.rfind("session", 0) == 0) {
            return sessionPart(check, part);
        }
        std::fprintf(stderr, "no such part: %s\n", part.c_str());
        return 2;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }
}
