// game.play.<rule>: the play library's own rules (beyond the prototype's numbers, which playReferenceTests
// compares).
//   players      1, 2 and 3 players (and one added during play): each source moves its own characters and
//                no other; Tab-like switching between its batter and its Crawler
//   replay       the same inputs give the same session, bit for bit, twice and through replay()
//   pace         the same commands on the same steps at 30, 60 and 120 frames a second; a long frame; a pause
//   crawler      pace, running jumps, contacts, turning, interpolation, grades, stairs and walls
//   kinds        a second seed kind defined only by data flies, lands and is thrown differently
//   swinging     how a swing looks at game speed: nothing of a key held on, both hands on the bat, the steps
//                of a run under it, the way back to idle
//   strikeables  a thing that is not a seed is struck and reported, once a swing; the seeds are not touched
//   courses      a course survives JSON and a file unchanged; bad documents are refused with a reason
//   presets      every course in assets/courses loads and a batter at its spawn stands on ground
//   controls     the bindings, the up-jumps rule, the switching and the handing over of characters
//   commands     a player, a test or the companion commands a character, one at a time: the same commands
//   give
//                the same way whoever writes them, a press counts once however many steps a frame has, and
//                none is carried over a change
//   sliders      every tuning's slider table: keys, captions, ranges that hold the defaults, steps
// Usage: play_rules_tests <rule> <assets folder>
#include "play/defaultMovement.hpp"
#include "play/playState.hpp"
#include "play/session.hpp"
#include "play/tuningFile.hpp"
#include "prkos/input/controls.hpp"
#include "prkos/motion/layers/animation.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <numbers>
#include <random>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

using namespace seedAndSprocket::play;
using prkos::math::Vec2;
namespace input = prkos::input;

namespace {

constexpr double FRAME = 1.0 / 60;

class Rules {
public:
    void require(bool ok, const std::string& what) {
        ++checked_;
        if (!ok) {
            ++failed_;
            if (failed_ <= 25) {
                std::fprintf(stderr, "FAILED %s\n", what.c_str());
            }
        }
    }
    int finish(const std::string& name) const {
        std::printf("game.play.%s: %d checks, %d failed\n", name.c_str(), checked_, failed_);
        return failed_ == 0 ? 0 : 1;
    }

private:
    int checked_ = 0;
    int failed_ = 0;
};

// A flat course: the floor's top at y 560.
Course flatCourse() {
    Course c;
    c.name = "flat";
    c.polygons = {{{0, 560}, {3200, 560}, {3200, 700}, {0, 700}}};
    return c;
}

// The default kinds: the prototype's pod alone.
struct Kinds {
    SeedBehaviours behaviours;
    SeedKinds kinds{behaviours};
    Kinds() {
        kinds.add(SeedKind{});
    }
};

// Inputs for a session's sources, frame by frame, through the input module's Controls.
class Inputs {
public:
    Inputs(const PlayActions& actions, int sources) : actions_(&actions) {
        for (int s = 0; s < sources; ++s) {
            controls_.emplace_back(actions.set);
        }
    }
    using Script = std::function<void(int frame, int source, std::array<double, input::maxActions>& values)>;
    std::vector<input::ActionFrame> frame(int i, const Script& script) {
        std::vector<input::ActionFrame> out;
        for (std::size_t s = 0; s < controls_.size(); ++s) {
            std::array<double, input::maxActions> v{};
            if (script) {
                script(i, static_cast<int>(s), v);
            }
            out.push_back(controls_[s].update(v));
        }
        return out;
    }
    void addSource() {
        controls_.emplace_back(actions_->set);
    }

private:
    const PlayActions* actions_;
    std::vector<input::Controls> controls_;
};

double& value(std::array<double, input::maxActions>& v, input::ActionId a) {
    return v[static_cast<std::size_t>(a.index)];
}

bool sameBits(const std::vector<double>& a, const std::vector<double>& b) {
    return a.size() == b.size() && std::memcmp(a.data(), b.data(), a.size() * sizeof(double)) == 0;
}

std::vector<int> eventKinds(const Session& s) {
    std::vector<int> k;
    for (const PlayEvent& e : s.events()) {
        k.push_back(static_cast<int>(e.kind));
    }
    return k;
}

// ------------------------------------------------------------------------------------------- players
// Source `active` steers its batter (or, switched, its Crawler) right; every other character must be as in
// a session nobody steers.
void playersCase(Rules& r, int players, int active, bool crawler) {
    Course course = flatCourse();
    course.spawns.batters = {{300, 559}, {700, 559}, {1100, 559}};
    course.spawns.crawlers = {{450, 559}, {850, 559}, {1250, 559}};
    const CourseMap map(course);
    const Arena arena = map.arena();
    const SessionTuning tuning;
    const Kinds k;
    const SessionSetup setup{players, players, players};
    Session quiet(arena, tuning, k.kinds, k.behaviours, setup);
    Session s(arena, tuning, k.kinds, k.behaviours, setup);
    Inputs none(quiet.actions(), players);
    Inputs in(s.actions(), players);
    const PlayActions& A = s.actions();
    const Inputs::Script script = [&](int i, int source, auto& v) {
        if (source != active) {
            return;
        }
        if (crawler && i == 0) {
            value(v, A.switchCharacter) = 1;
        }
        if (i >= 2) {
            value(v, A.right) = 1;
        }
    };
    for (int i = 0; i < 90; ++i) {
        const auto f0 = none.frame(i, nullptr);
        const auto f1 = in.frame(i, script);
        quiet.step(FRAME, f0);
        s.step(FRAME, f1);
    }
    const std::string at = std::to_string(players) + " players, source " + std::to_string(active) +
                           (crawler ? " (its Crawler)" : " (its batter)");
    for (int i = 0; i < players; ++i) {
        const bool mineB = i == active && !crawler;
        const bool mineC = i == active && crawler;
        const double dB = s.batter(i).body.position.x - quiet.batter(i).body.position.x;
        const double dC = s.crawler(i).pose().position.x - quiet.crawler(i).pose().position.x;
        if (mineB) {
            r.require(dB > 20, at + ": its batter went right");
        } else {
            r.require(dB == 0 && s.batter(i).body.position.y == quiet.batter(i).body.position.y,
                      at + ": batter " + std::to_string(i) + " untouched");
        }
        if (mineC) {
            r.require(dC > 20, at + ": its Crawler went right");
        } else {
            r.require(dC == 0 && s.crawler(i).pose().position.y == quiet.crawler(i).pose().position.y,
                      at + ": Crawler " + std::to_string(i) + " untouched");
        }
        r.require(s.controls().ownerOf({CharacterKind::Batter, i}) == i,
                  at + ": owner of batter " + std::to_string(i));
    }
    const auto driven = s.controls().driven(active);
    r.require(driven &&
                  *driven == CharacterRef{crawler ? CharacterKind::Crawler : CharacterKind::Batter, active},
              at + ": the character driven");
}

// The same pair can pass either way. The switch is a short hop over the same patch
// of ground, including when a press arrives between simulation ticks.
void passingCase(Rules& r, int hz) {
    Course course = flatCourse();
    course.spawns.batters = {{300, 559}, {700, 559}};
    course.spawns.crawlers = {{302, 559}, {850, 559}};
    const CourseMap map(course);
    const Arena arena = map.arena();
    const SessionTuning tuning;
    const Kinds kinds;
    Session s(arena, tuning, kinds.kinds, kinds.behaviours, {2, 2, 2});
    const Batter& b = s.batter(0);
    const auto depth = [&] { return b.depth.drawn(b.blend.alpha); };
    const auto machine = [&] { return s.crawler(0).drawnDepthM(); };
    Inputs in(s.actions(), 2);
    const auto step = [&](double seconds, int change = -1) {
        s.step(seconds, in.frame(0, [&](int, int source, auto& v) {
            value(v, s.actions().switchCharacter) = source == change ? 1 : 0;
        }));
    };
    const double dt = 1.0 / hz;
    step(.05);
    const double first = depth();
    r.require(first < 0 && machine() > 0, "active batter comes forward");
    bool rightUp = false, leftUp = false, firstPair = false, secondPair = false;
    const auto& c = s.crawler(0);
    for (int i = 0; i < hz / 3; ++i) {
        step(dt);
        const auto& bones = b.drawnPose().bones;
        const auto& base = b.frame->solved.bones;
        const auto lifted = [&](int leg, int support, double anchored) {
            const auto travel =
                bones[support].end.z - base[support].end.z + (depth() - anchored) * unitsPerMetre;
            return bones[leg].end.y < base[leg].end.y - 2 &&
                   std::abs(bones[support].end.y - base[support].end.y) < .5 && std::abs(travel) < .5;
        };
        rightUp |= lifted(prkos::biped::ShankR, prkos::biped::ShankL, 0);
        leftUp |= lifted(prkos::biped::ShankL, prkos::biped::ShankR, -.46);
        const auto& legs = c.drawnPose().legs;
        const auto up = [&](int leg) { return legs[leg].foot.y < c.pose().legs[leg].foot.y - 2; };
        firstPair |= up(0) && up(3) && !up(1) && !up(2);
        secondPair |= !up(0) && !up(3) && up(1) && up(2);
    }
    r.require(rightUp && leftUp, "batter alternates lifted and planted feet");
    r.require(firstPair && secondPair, "Crawler lifts one diagonal pair at a time");
    const double front = depth();
    r.require(front < first && machine() == -front, "both ease into opposite depths");
    const double x = b.body.position.x;
    for (int direction : {-1, 1}) {
        step(0, 0);
        r.require(depth() == -direction * front, "the switch itself does not teleport either model");
        bool tucked = false;
        int takeoffs = 0;
        for (int i = 0; i < hz; ++i) {
            const bool grounded = b.body.onGround;
            step(dt);
            takeoffs += grounded && !b.body.onGround;
            const auto& pose = b.drawnPose();
            const auto hip = pose.bones[prkos::biped::Pelvis].start;
            r.require(b.frame->move != prkos::animator::Move::Cartwheel &&
                          pose.points[prkos::biped::HeadCentre].y < hip.y,
                      "stay upright through the switch");
            tucked |= b.frame->move == prkos::animator::Move::Air &&
                      pose.bones[prkos::biped::ShankR].start.y < hip.y + 3 &&
                      pose.bones[prkos::biped::ShankL].start.y < hip.y + 3;
            r.require(b.body.position.x == x && !b.frame->restarted, "hop stays above the same ground");
            r.require(std::abs(depth() + machine()) < 1e-10, "cross together in flight");
            r.require(s.batter(1).depth.drawn(1) == 0 && s.crawler(1).drawnDepthM() == 0,
                      "the other player is unaffected");
        }
        r.require(tucked && takeoffs == 1 && b.body.onGround, "one tucked hop on a change either way");
        r.require(depth() == direction * front, "the new player lands in front");
    }
    step(dt, 1);
    r.require(s.batter(1).body.onGround, "no hop on a distant switch");
    s.moveSpawn({CharacterKind::Crawler, 0}, {600, 559});
    step(.05);
    r.require(front < depth() && depth() < 0, "return starts gradually");
    for (int i = 0; i < hz / 3; ++i) {
        step(dt);
    }
    r.require(depth() == 0 && machine() == 0, "back on the walk plane when apart");
}

void interruptedPass(Rules& r, bool ceiling) {
    Course course = flatCourse();
    course.spawns.batters = {{300, 559}};
    course.spawns.crawlers = {{302, 559}};
    if (ceiling) {
        course.polygons.push_back({{200, 470}, {400, 470}, {400, 495}, {200, 495}});
    }
    const CourseMap map(course);
    const Arena arena = map.arena();
    const SessionTuning tuning;
    const Kinds kinds;
    Session s(arena, tuning, kinds.kinds, kinds.behaviours);
    Inputs in(s.actions(), 1);
    const Batter& batter = s.batter(0);
    int takeoffs = 0;
    for (int i = 0; i < 80; ++i) {
        const bool grounded = batter.body.onGround;
        s.step(FRAME, in.frame(i, [&](int frame, int, auto& v) {
            // Reverse the switch while airborne. A ceiling prevents even the first launch.
            value(v, s.actions().switchCharacter) = frame == 15 || (!ceiling && frame == 25) ? 1 : 0;
        }));
        takeoffs += grounded && !batter.body.onGround;
    }
    r.require(takeoffs == (ceiling ? 0 : 1) && batter.body.onGround,
              "switch respects overhead clearance and a hop already in progress");
    const double depth = batter.depth.drawn(batter.blend.alpha);
    r.require((ceiling ? depth > 0 : depth < 0) && depth == -s.crawler(0).drawnDepthM(),
              "the last driver ends up in front");
}

int playersRule() {
    Rules r;
    interruptedPass(r, true);
    interruptedPass(r, false);
    for (int hz : {30, 60, 120, 144}) {
        passingCase(r, hz);
    }
    for (int n = 1; n <= 3; ++n) {
        for (int a = 0; a < n; ++a) {
            playersCase(r, n, a, false);
            playersCase(r, n, a, true);
        }
    }
    // A third player joins a session of two: a batter, a Crawler and a source of its own.
    Course course = flatCourse();
    course.spawns.batters = {{300, 559}, {700, 559}, {1100, 559}};
    course.spawns.crawlers = {{450, 559}, {850, 559}, {1250, 559}};
    const CourseMap map(course);
    const Arena arena = map.arena();
    const SessionTuning tuning;
    const Kinds k;
    Session s(arena, tuning, k.kinds, k.behaviours, {2, 2, 2});
    Inputs in(s.actions(), 2);
    const PlayActions& A = s.actions();
    for (int i = 0; i < 10; ++i) {
        s.step(FRAME, in.frame(i, nullptr));
    }
    const int b = s.addBatter();
    const int c = s.addCrawler();
    s.controls().assign(2, {{CharacterKind::Batter, b}, {CharacterKind::Crawler, c}});
    in.addSource();
    r.require(b == 2 && c == 2 && s.batter(2).spawn.x == 1100, "the third batter at the third spawn");
    const double x0 = s.batter(2).body.position.x;
    const double x1 = s.batter(1).body.position.x;
    for (int i = 0; i < 60; ++i) {
        s.step(FRAME, in.frame(i, [&](int, int source, auto& v) {
            if (source == 2) {
                value(v, A.left) = 1;
            }
        }));
    }
    r.require(s.batter(2).body.position.x < x0 - 20, "the third player's batter went left");
    r.require(s.batter(1).body.position.x == x1, "the second player's batter stayed");
    // its respawn puts its own batter back, no other
    s.step(FRAME, in.frame(0, [&](int, int source, auto& v) {
        if (source == 2) {
            value(v, A.respawn) = 1;
        }
    }));
    r.require(std::abs(s.batter(2).body.position.x - 1100) < 1e-9, "the third player's respawn");
    r.require(s.batter(1).body.position.x == x1, "nobody else respawned");
    // a spawn moved during play: it is there at once, and its respawn brings it back there
    s.moveSpawn({CharacterKind::Batter, b}, {900, 400});
    s.moveSpawn({CharacterKind::Crawler, c}, {1000, 400});
    r.require(s.batter(b).body.position.x == 900 && s.batter(b).body.position.y == 400,
              "a batter is put at her new spawn, in the air");
    for (int i = 0; i < 60; ++i) {
        s.step(FRAME, in.frame(i, [&](int, int source, auto& v) {
            if (source == 2) {
                value(v, A.left) = 1;
            }
        }));
    }
    r.require(s.batter(b).body.position.x < 880 && s.batter(b).body.position.y > 550,
              "she fell to the ground and ran on");
    r.require(std::abs(s.crawler(c).pose().position.x - 1000) < 5, "a Crawler is put at its new spawn");
    s.step(FRAME, in.frame(0, [&](int, int source, auto& v) {
        if (source == 2) {
            value(v, A.respawn) = 1;
        }
    }));
    r.require(std::abs(s.batter(b).body.position.x - 900) < 1e-9, "her respawn is the new one");
    r.require(s.batter(1).body.position.x == x1, "nobody else's spawn moved");
    return r.finish("players");
}

// ------------------------------------------------------------------------------------------- replay
// A pitch, a swing (a hit), a run and a jump.
void pitchScript(const PlayActions& A, int i, std::array<double, input::maxActions>& v) {
    if (i == 10) {
        value(v, A.throwSeed) = 1;
    }
    if (i >= 66 && i < 69) {
        value(v, A.swing) = 1;
    }
    if (i >= 110 && i < 160) {
        value(v, A.right) = 1;
    }
    if (i >= 130 && i < 140) {
        value(v, A.jump) = 1;
    }
}

int replayRule() {
    Rules r;
    Course course = flatCourse();
    course.spawns.batters = {{400, 559}};
    const CourseMap map(course);
    const Arena arena = map.arena();
    const SessionTuning tuning;
    const Kinds k;
    Session a(arena, tuning, k.kinds, k.behaviours);
    Session b(arena, tuning, k.kinds, k.behaviours);
    std::vector<RecordedFrame> recorded;
    a.recording = &recorded;
    Inputs ia(a.actions(), 1);
    Inputs ib(b.actions(), 1);
    const PlayActions& A = a.actions();
    const auto script = [&](int i, int, auto& v) { pitchScript(A, i, v); };
    bool same = true;
    bool sameEvents = true;
    int struck = 0;
    for (int i = 0; i < 200; ++i) {
        // (uneven frames: the fixed steps fall differently from frame to frame)
        const double dt = i % 3 == 0 ? 1.0 / 144 : i % 3 == 1 ? 1.0 / 60 : 0.021;
        a.step(dt, ia.frame(i, script));
        b.step(dt, ib.frame(i, script));
        same = same && sameBits(playState(a), playState(b));
        sameEvents = sameEvents && eventKinds(a) == eventKinds(b);
        for (const PlayEvent& e : a.events()) {
            struck += e.kind == PlayEvent::Kind::Struck ? 1 : 0;
        }
    }
    r.require(struck == 1, "the script hits the pitch (" + std::to_string(struck) + " hits)");
    r.require(same, "two sessions with the same inputs: the same state every frame");
    r.require(sameEvents, "two sessions with the same inputs: the same events every frame");
    r.require(recorded.size() == 200, "every frame recorded");
    Session c(arena, tuning, k.kinds, k.behaviours);
    replay(c, recorded);
    r.require(sameBits(playState(a), playState(c)), "the recording replayed: the same state");
    r.require(c.fixedSteps() == a.fixedSteps() && c.simulatedSeconds() == a.simulatedSeconds(),
              "the same clock");
    // Slow motion is a time scale: at 1/4 the same inputs take four times the frames.
    Session slow(arena, tuning, k.kinds, k.behaviours);
    slow.timeScale = 0.25;
    Inputs is(slow.actions(), 1);
    for (int i = 0; i < 240; ++i) {
        slow.step(FRAME, is.frame(i, nullptr));
    }
    r.require(slow.fixedSteps() == 120 && std::abs(slow.simulatedSeconds() - 1) < 1e-9,
              "a quarter of the time slowed");
    return r.finish("replay");
}

// ------------------------------------------------------------------------------------------- kinds
int kindsRule(const std::filesystem::path& assets) {
    Rules r;
    const SeedBehaviours behaviours;
    const SeedKinds kinds = loadSeedKinds(assets / "seeds" / "kinds.json", behaviours);
    const int pod = kinds.find("pod");
    const int puff = kinds.find("puff");
    r.require(pod >= 0 && puff >= 0, "the pod and the puff are in kinds.json");
    if (pod < 0 || puff < 0) {
        return r.finish("kinds");
    }
    r.require(kinds[pod] == SeedKind{}, "the file's pod is the prototype's");
    // the file's numbers survive a round trip
    const SeedKinds again = seedKindsFromJson(toJson(kinds), behaviours);
    r.require(again.count() == kinds.count() && again[puff] == kinds[puff], "kinds survive JSON");
    bool refused = false;
    try {
        (void)seedKindsFromJson(R"({"kinds": [{"name": "odd", "landed": "explode"}]})", behaviours);
    } catch (const std::exception&) {
        refused = true;
    }
    r.require(refused, "an unknown behaviour is refused");

    // Thrown the same way, the two fly apart: the puff is lighter and drags.
    const Course course = flatCourse();
    const CourseMap map(course);
    const Arena arena = map.arena();
    Seeds seeds(kinds, behaviours);
    const std::uint32_t a = seeds.spawn(pod, {500, 300}, {200, -200}, -1, SeedOrigin::Thrown);
    const std::uint32_t b = seeds.spawn(puff, {500, 300}, {200, -200}, -1, SeedOrigin::Thrown);
    std::vector<PlayEvent> events;
    std::vector<PlayEvent> all;
    for (int i = 0; i < 180; ++i) {
        events.clear();
        seeds.step(prkos::platformer::fixedStepSeconds, arena, events);
        all.insert(all.end(), events.begin(), events.end());
    }
    const Seed* p = seeds.find(a);
    const Seed* q = seeds.find(b);
    r.require(p && q && !p->landed && !q->landed, "both still flying after 1.5 s");
    if (p && q) {
        r.require(q->ball.position.x < p->ball.position.x - 10, "the puff went less far (drag)");
        r.require(q->ball.position.y < p->ball.position.y - 10, "the puff fell less (its gravity)");
    }
    for (int i = 0; i < 1200; ++i) {
        events.clear();
        seeds.step(prkos::platformer::fixedStepSeconds, arena, events);
        all.insert(all.end(), events.begin(), events.end());
        q = seeds.find(b);
        if (q && q->landed) {
            break;
        }
    }
    q = seeds.find(b);
    // (stopped dead in the step it met the floor: its edge within a step's travel of the floor's top)
    r.require(q && q->landed && q->ball.atRest && q->ball.velocity == Vec2{0, 0} &&
                  std::abs(q->ball.position.y + kinds[puff].sizeCm / 8 - 560) < 2,
              "the puff stuck where it landed");
    bool landedEvent = false;
    bool podBounced = false;
    for (const PlayEvent& e : all) {
        landedEvent = landedEvent || (e.kind == PlayEvent::Kind::Landed && e.seed == b);
        podBounced = podBounced || (e.kind == PlayEvent::Kind::Bounced && e.seed == a);
    }
    r.require(podBounced, "the pod bounced");
    r.require(landedEvent, "the puff's landing reported");

    // A Crawler set to throw puffs throws them, on a lower arc for the same flight time.
    Course c2 = flatCourse();
    c2.spawns.batters = {{400, 559}};
    const CourseMap map2(c2);
    const Arena arena2 = map2.arena();
    SessionTuning podTuning;
    SessionTuning puffTuning;
    puffTuning.throwing.kind = "puff";
    Session sp(arena2, podTuning, kinds, behaviours);
    Session sq(arena2, puffTuning, kinds, behaviours);
    for (int i = 0; i < 20; ++i) {
        sp.step(FRAME, {});
        sq.step(FRAME, {});
    }
    const std::uint32_t tp = sp.throwSeed(0, 0);
    const std::uint32_t tq = sq.throwSeed(0, 0);
    const Seed* sp0 = sp.seeds().find(tp);
    const Seed* sq0 = sq.seeds().find(tq);
    r.require(sp0 && sq0 && sp0->kind == pod && sq0->kind == puff, "each throws its kind");
    if (sp0 && sq0) {
        r.require(sq0->ball.velocity.y > sp0->ball.velocity.y,
                  "the puff is pitched less upward (less gravity)");
        r.require(sq0->path.points.size() > 1 && sq0->path.points != sp0->path.points, "its own path");
    }
    return r.finish("kinds");
}

// ------------------------------------------------------------------------------------------- strikeables
/// Without the time she gets ready for, in which the generators only hold the first pose of their swing.
SessionTuning strikingAtOnce() {
    SessionTuning tuning;
    tuning.batter.swingSettings.loadSeconds = 0;
    return tuning;
}

// Check the actual rig and the hitting part of the predicted barrel at game speed: a swing by the press,
// nothing more as long as the key is down, and the swing of the next press.
void baseballCase(Rules& r, int hz) {
    namespace biped = prkos::biped;
    Course course = flatCourse();
    course.spawns.batters = {{300, 559}};
    const CourseMap map(course);
    const Arena arena = map.arena();
    const SessionTuning tuning = strikingAtOnce();
    const Kinds kinds;
    Session s(arena, tuning, kinds.kinds, kinds.behaviours);
    Inputs in(s.actions(), 1);
    const Batter& b = s.batter(0);
    const auto& swing = tuning.batter.swing;
    const double scale = b.rig().unitsPerCm();
    const int again = hz * 3 + hz / 5, release = again - hz / 10;
    bool rearStep = false;
    bool leadStep = false;
    double back = 0;
    int contacts = 0;
    for (int i = 0; i < again + hz; ++i) {
        s.step(1.0 / hz, in.frame(i, [&](int frame, int, auto& v) {
            value(v, s.actions().swing) = (frame >= hz / 2 && frame < release) || frame >= again ? 1 : 0;
        }));
        const auto& state = b.animator().swingState();
        const auto& pose = b.frame->solved;
        const bool pressed = i >= again;
        // (she draws her weight back before she strikes)
        back = i > again ? std::min(back, b.frame->pose.root.x) : b.frame->pose.root.x;
        r.require(state.phase == biped::SwingPhase::Off || state.phase == biped::SwingPhase::Strike,
                  "a key held on draws the bat back");
        if (pressed && contacts == 2 && state.phase == biped::SwingPhase::Off) {
            const double right = (560 - pose.points[biped::TipR].y) / scale;
            const double left = (560 - pose.points[biped::TipL].y) / scale;
            for (const auto side : biped::sides) { // (as she is drawn)
                const auto y = [&](biped::Point at) {
                    return b.drawnPose().points[biped::sided(at, side)].y;
                };
                const double lowest = std::max({y(biped::HeelR), y(biped::BallR), y(biped::TipR)});
                r.require(std::abs(560 - lowest) < .5 * scale, "her feet stay on the floor");
            }
            rearStep |= right > 4;
            leadStep |= rearStep && left > 4;
        }
        contacts += b.frame->swingContact ? 1 : 0;
        if (state.w < 1 || state.tw < 1) {
            continue;
        }
        const auto bat = *biped::swingBat(b.rig(), swing, pose);
        const auto& hand = pose.bones[biped::HandL];
        const auto local = biped::mirrored(b.rig().held(biped::Side::Right)->grip, biped::Side::Left);
        const auto grip = hand.start + prkos::math::rotate(hand.rotation, local) * scale;
        if (state.active) {
            r.require(prkos::math::length(grip - (bat.grip - bat.dir * (swing.gap * scale))) < 1.5 * scale,
                      "both hands stay on the bat through the hit");
        }
        if (state.active) {
            const auto plan = biped::swingPlanBat(b.rig(), swing, state.strike, state.t, *state.bodyFrame);
            r.require(prkos::math::length(plan.cop - bat.cop) < 2 * scale, "bat follows the hit test");
        }
        if (b.frame->swingContact) {
            // (at 30 Hz the frame can come well after the contact)
            if (!pressed || state.t > state.strike.Tc + .008) {
                continue;
            }
            const auto hips = b.frame->pose.root;
            r.require(hips.x - back > 18 * scale, "weight shifts from the rear foot");
            r.require(bat.grip.x - hips.x > 36 * scale && bat.tip.x - hips.x > 96 * scale,
                      "hands and barrel reach in front of the body");
            // Contact falls between frames. By the next sample the follow-through
            // can already be lifting the barrel, especially at 30 Hz.
            const auto& strike = state.strike;
            const auto contact =
                biped::swingPlanBat(b.rig(), swing, strike, strike.D + strike.Tc, *state.bodyFrame);
            r.require(bat.cop.y < 560 - 105 * scale && std::abs(contact.b.y - contact.knob.y) < 5 * scale,
                      "forward swing stays level above the belt");
        }
    }
    r.require(contacts == 2, "a strike by each press, " + std::to_string(contacts));
    r.require(rearStep && leadStep, "return to idle takes two steps");
}

/// The swing as the generators have it is the earlier animation's; the layered one's rules are
/// game.layered.*.
SessionTuning earlierAnimation() {
    SessionTuning tuning = strikingAtOnce();
    tuning.batter.layered = false;
    return tuning;
}

// A swing in a run or a walk takes nothing from the stride: no turn, no hop, the boots on their prints.
void runningSwingCase(Rules& r, int hz, bool left) {
    namespace bp = prkos::biped;
    Course course = flatCourse();
    course.spawns.batters = {{1600, 559}};
    const CourseMap map(course);
    const Arena arena = map.arena();
    const SessionTuning tuning = earlierAnimation();
    const Kinds kinds;
    Session s(arena, tuning, kinds.kinds, kinds.behaviours);
    Inputs in(s.actions(), 1);
    const auto& b = s.batter(0);
    const auto& a = s.actions();
    const double scale = b.rig().unitsPerCm();
    int contacts = 0, supports = 0;
    for (int i = 0; i < 5 * hz; ++i) {
        const double t = double(i) / hz;
        s.step(1.0 / hz, in.frame(i, [&](int, int, auto& v) {
            value(v, left ? a.left : a.right) = 1;
            value(v, a.walk) = t > 2.5 ? 1 : 0;
            value(v, a.swing) = std::fmod(t, .7) > .5 && std::fmod(t, .7) < .6 ? 1 : 0;
        }));
        const auto& swing = b.animator().swingState();
        const auto& pose = b.drawnPose();
        r.require(t < .1 || (b.body.onGround && b.body.position.y > 559),
                  "a swing does not lift her off the ground");
        r.require(pose.yawDeg == b.frame->solved.yawDeg, "nor turn her round");
        contacts += b.frame->swingContact ? 1 : 0;
        if (swing.phase != bp::SwingPhase::Strike || t > 2.5) {
            continue;
        }
        for (auto side : bp::sides) {
            const auto* step = b.animator().gaitFoot(side);
            if (!step || !step->stance) {
                continue;
            }
            const auto toe = pose.points[bp::sided(bp::TipR, side)];
            const double lift = (step->footprint.y - toe.y) / scale;
            r.require(lift > -2, "the boot stays above the floor");
            if (lift < 2) {
                const double planted = step->footprint.x + b.body.facing * 26.3 * scale;
                r.require(std::abs(toe.x - planted) < scale, "the planted toe stays where it is");
                ++supports;
            }
        }
        if (swing.active) {
            const auto& k = tuning.batter.swing;
            const auto bat = *bp::swingBat(b.rig(), k, pose);
            const auto plan = bp::swingPlanBat(b.rig(), k, swing.strike, swing.t, *swing.bodyFrame);
            // (in the stride her arms fall a little short of so fast a swing)
            r.require(prkos::math::length(plan.cop - bat.cop) < 5 * scale, "the bat follows the plan");
        }
    }
    r.require(contacts == 7, "one contact a press (" + std::to_string(contacts) + ")");
    r.require(supports > 3, "sample the supporting steps");
}

// Hold a key across several strides and press it again, braking at the contact or running on. Sample the
// rendered boots, including the first frame back in gait.
void swingRecoveryCase(Rules& r, int hz, bool brake, bool left) {
    namespace bp = prkos::biped;
    using prkos::math::Vec3;
    Course course = flatCourse();
    course.spawns.batters = {{1600, 559}};
    const CourseMap map(course);
    const Arena arena = map.arena();
    const SessionTuning tuning = earlierAnimation();
    const Kinds kinds;
    Session s(arena, tuning, kinds.kinds, kinds.behaviours);
    Inputs in(s.actions(), 1);
    const auto& b = s.batter(0);
    const auto& a = s.actions();
    const double scale = b.rig().unitsPerCm();
    std::array<Vec3, 2> toes{};
    Vec3 barrel{};
    int recovering = 0, recovered = 0;
    int contacts = 0;
    bool swinging = false;
    for (int i = 0; i < 5.3 * hz; ++i) {
        const double t = double(i) / hz;
        s.step(1.0 / hz, in.frame(i, [&](int, int, auto& v) {
            value(v, left ? a.left : a.right) = !brake || (t > 1 && t < 2.6) ? 1 : 0;
            const double second = brake ? 2.53 : 2.1, third = brake ? 3.26 : 2.68, fourth = 4.2;
            const auto from = [&](double press, double let) { return t > press && t < let; };
            constexpr double apart = .1; // (the key is up this long before it is pressed again)
            value(v, a.swing) = from(.3, second - apart) || from(second, second + apart) ||
                                        from(third, fourth - apart) || from(fourth, fourth + apart)
                                    ? 1
                                    : 0;
        }));
        const auto& swing = b.animator().swingState();
        const auto& pose = b.drawnPose();
        const bool recovery = swing.phase == bp::SwingPhase::Off && swinging;
        const auto& plan = swing.strike;
        const bool finishing =
            swing.phase == bp::SwingPhase::Strike && swing.t > plan.D + plan.Tc + plan.Tf / 3;
        const Vec3 origin{b.drawnPosition.x, b.drawnPosition.y, 0};
        for (auto side : bp::sides) {
            const auto toe = pose.points[bp::sided(bp::TipR, side)];
            const auto heel = pose.points[bp::sided(bp::HeelR, side)];
            auto& previous = toes[static_cast<std::size_t>(side)];
            if (recovery || finishing) {
                r.require(prkos::math::length(toe - origin - previous) * hz < 1600 * scale,
                          "boot jumps at the end of the swing");
            }
            previous = toe - origin;
            if (!recovery || swing.w == 0 || !b.body.onGround) {
                continue;
            }
            ++recovered;
            r.require(std::max(toe.y, heel.y) < 560 + 2 * scale, "boot sinks during the recovery");
            const auto* step = b.animator().gaitFoot(side);
            if (step && step->stance && toe.y > 560 - 2 * scale) {
                const Vec3 print = step->footprint + Vec3{b.body.facing * 26.3 * scale, 0, 0};
                r.require(std::hypot(toe.x - print.x, toe.z - print.z) < scale,
                          "support slides while lowering the bat");
                ++recovering;
            }
        }
        const auto tip = bp::swingBat(b.rig(), tuning.batter.swing, pose)->tip - origin;
        if (recovery) {
            const double speed = prkos::math::length(tip - barrel) * hz / scale;
            r.require(speed < 1700, "barrel snaps after a swing");
        }
        barrel = tip;
        swinging = swing.w > 0;
        contacts += b.frame->swingContact ? 1 : 0;
    }
    r.require(recovered > 0 && (brake || recovering > 0), "sample the recovery, and in a run its steps");
    r.require(contacts == 4, "one hit on each press, " + std::to_string(contacts));
}

int swingingRule() {
    Rules r;
    for (int hz : {30, 60, 120, 144}) {
        baseballCase(r, hz);
        runningSwingCase(r, hz, hz == 30 || hz == 120);
    }
    for (int hz : {24, 30, 60, 120, 144, 165}) {
        swingRecoveryCase(r, hz, false, hz == 30 || hz == 120 || hz == 165);
        swingRecoveryCase(r, hz, true, hz == 24 || hz == 60 || hz == 120);
    }
    runningSwingCase(r, 24, false);
    runningSwingCase(r, 165, true);
    return r.finish("swinging");
}

int strikeablesRule() {
    Rules r;
    Course course = flatCourse();
    course.spawns.batters = {{400, 559}};
    course.spawns.seeds = {{{1500, 540}, "pod"}};
    const CourseMap map(course);
    const Arena arena = map.arena();
    const SessionTuning tuning;
    const Kinds k;
    Session quiet(arena, tuning, k.kinds, k.behaviours);
    Session s(arena, tuning, k.kinds, k.behaviours);
    // two before her, one behind her far off
    const std::uint32_t farId = s.strikeables().add({.position = {440, 520}, .radius = 2});
    const std::uint32_t nearId = s.strikeables().add({.position = {425, 535}, .radius = 3});
    const std::uint32_t behindId = s.strikeables().add({.position = {200, 530}, .radius = 3});
    Inputs iq(quiet.actions(), 1);
    Inputs in(s.actions(), 1);
    const PlayActions& A = s.actions();
    std::map<std::uint32_t, int> struck;
    int seedHits = 0;
    int strikes = 0;
    for (int i = 0; i < 160; ++i) {
        quiet.step(FRAME, iq.frame(i, nullptr));
        s.step(FRAME, in.frame(i, [&](int f, int, auto& v) {
            // (two short presses)
            if ((f >= 5 && f < 9) || (f >= 80 && f < 84)) {
                value(v, A.swing) = 1;
            }
        }));
        for (const PlayEvent& e : s.events()) {
            if (e.kind == PlayEvent::Kind::ThingStruck) {
                ++struck[e.thing];
                r.require(e.speed > 1, "a thing struck at the bat's speed");
            }
            seedHits += e.kind == PlayEvent::Kind::Struck ? 1 : 0;
            strikes += e.kind == PlayEvent::Kind::SwingStrike ? 1 : 0;
        }
    }
    r.require(strikes == 2, "two strikes (" + std::to_string(strikes) + ")");
    r.require(struck[nearId] == 2,
              "the nearest struck once a swing (" + std::to_string(struck[nearId]) + ")");
    r.require(struck[farId] == 0, "and no other by the same swing");
    r.require(struck[behindId] == 0, "the thing behind her not struck");
    r.require(seedHits == 0, "no seed struck");
    r.require(s.seeds().all().size() == 1 && !s.seeds().all()[0].hit &&
                  s.seeds().all()[0].origin == SeedOrigin::Spawned,
              "the course's seed untouched");
    r.require(s.seeds().all().size() == quiet.seeds().all().size() &&
                  s.seeds().all()[0].ball.position.x == quiet.seeds().all()[0].ball.position.x &&
                  s.seeds().all()[0].ball.position.y == quiet.seeds().all()[0].ball.position.y,
              "the seed lies as in a session without the swings");
    // a thing moved and removed
    s.strikeables().move(nearId, {430, 530});
    r.require(s.strikeables().find(nearId)->position.x == 430, "a thing moved");
    s.strikeables().remove(behindId);
    r.require(s.strikeables().find(behindId) == nullptr && s.strikeables().all().size() == 2,
              "a thing removed");
    return r.finish("strikeables");
}

// ------------------------------------------------------------------------------------------- courses
int coursesRule() {
    Rules r;
    Course c;
    c.name = "round trip";
    c.width = 1234.5;
    c.height = 650;
    c.cellsPerUnit = 4;
    c.polygons = {{{0, 600}, {1234.5, 600}, {1234.5, 650}, {0, 650}},
                  {{100.25, 600}, {140.125, 571.0 / 3}, {180, 600}}};
    c.spawns.batters = {{50, 599}, {80.5, 599}};
    c.spawns.crawlers = {{120, 599}};
    c.spawns.seeds = {{{300, 500}, "pod"}, {{310.75, 480}, "puff"}};
    r.require(courseFromJson(toJson(c)) == c, "a course survives JSON");
    const auto file = std::filesystem::temp_directory_path() / "seedAndSprocket-play-course-test.json";
    saveCourse(c, file);
    r.require(loadCourse(file) == c, "a course survives a file");
    std::filesystem::remove(file);
    const auto refused = [&](const char* text, const char* field) {
        try {
            (void)courseFromJson(text, "test");
        } catch (const std::exception& e) {
            return std::string(e.what()).find(field) != std::string::npos;
        }
        return false;
    };
    r.require(refused("{", "text"), "broken JSON refused");
    r.require(refused(R"({"name": "x"})", "polygons"), "a course without polygons refused");
    r.require(refused(R"({"polygons": [], "spawns": {"seeds": [{"kind": "pod"}]}})", "seeds"),
              "a seed without a place refused");
    // a course's map: solid inside its polygons, the walls at its sides, the sky open
    const CourseMap map(c);
    const Arena a = map.arena();
    r.require(a.solid(10, 620) && !a.solid(10, 590) && a.solid(-1, 300) && !a.solid(600, -5),
              "the course's map");
    r.require(a.width == c.width && a.spawns == c.spawns, "the arena carries the course's size and spawns");
    return r.finish("courses");
}

// ------------------------------------------------------------------------------------------- presets
int presetsRule(const std::filesystem::path& assets) {
    Rules r;
    const char* files[] = {"default-course.json", "test-level.json", "obstacle-level.json",
                           "crawler-level.json", "movement-level.json"};
    const SessionTuning tuning;
    const Kinds k;
    const prkos::biped::Body rig(prkos::biped::defaultBodySpec());
    for (const char* f : files) {
        const std::string at = f;
        Course course;
        try {
            course = loadCourse(assets / "courses" / f);
        } catch (const std::exception& e) {
            r.require(false, at + ": " + e.what());
            continue;
        }
        r.require(!course.polygons.empty() && !course.spawns.batters.empty(), at + ": polygons and a spawn");
        const CourseMap map(course);
        const Arena arena = map.arena();
        const prkos::platformer::Level level{arena.solid, {0, 0, arena.width, arena.height}};
        for (const Vec2 spawn : course.spawns.batters) {
            Batter b(rig, tuning.batter, arena, spawn);
            for (int i = 0; i < 120; ++i) {
                b.fixedStep({}, level, arena, prkos::platformer::fixedStepSeconds);
            }
            r.require(b.body.onGround, at + ": a batter at the spawn stands on ground");
            r.require(std::abs(b.body.position.y - spawn.y) < 2 &&
                          std::abs(b.body.position.x - spawn.x) < 1e-9,
                      at + ": where it was put");
        }
        // a session on it runs, the Crawler stays in the level
        Session s(arena, tuning, k.kinds, k.behaviours);
        for (int i = 0; i < 120; ++i) {
            s.step(FRAME, {});
        }
        const auto& p = s.crawler(0).pose().position;
        r.require(p.y < arena.height && p.y > 400 && s.batter(0).body.onGround,
                  at + ": a session stands on it");
    }
    return r.finish("presets");
}

// ------------------------------------------------------------------------------------------- controls
int controlsRule() {
    Rules r;
    const PlayActions A;
    // the keyboard: the prototype's keys
    {
        input::Controls c(A.set);
        c.bindings = defaultBindings(A, 0);
        input::Devices d;
        const std::pair<input::Key, input::ActionId> keys[] = {{input::Key::Left, A.left},
                                                               {input::Key::A, A.left},
                                                               {input::Key::Right, A.right},
                                                               {input::Key::D, A.right},
                                                               {input::Key::Up, A.up},
                                                               {input::Key::W, A.up},
                                                               {input::Key::Down, A.down},
                                                               {input::Key::S, A.down},
                                                               {input::Key::Z, A.jump},
                                                               {input::Key::K, A.jump},
                                                               {input::Key::Space, A.jump},
                                                               {input::Key::Space, A.letGo},
                                                               {input::Key::LeftShift, A.walk},
                                                               {input::Key::C, A.aerial},
                                                               {input::Key::J, A.swing},
                                                               {input::Key::X, A.swing},
                                                               {input::Key::B, A.throwSeed},
                                                               {input::Key::R, A.respawn},
                                                               {input::Key::Tab, A.switchCharacter}};
        for (const auto& [key, action] : keys) {
            d.releaseAll();
            c.update(d);
            d.setKey(key, true);
            const input::ActionFrame& f = c.update(d);
            r.require(f.held(action) && f.pressed(action), "the key for " + std::string(A.set.name(action)));
        }
    }
    // a gamepad: its own slot
    {
        const input::Bindings g = defaultBindings(A, 2);
        r.require(g.gamepad == 1, "the third source reads the second pad");
        bool south = false;
        for (const auto& e : g.entries) {
            south = south || (e.action.index == A.jump.index &&
                              e.source == input::Source::button(input::GamepadButton::South));
        }
        r.require(south, "the pad's South button jumps");
    }
    // up jumps with the Crawler only; one jump state for all its keys
    {
        const auto frame = [&](std::initializer_list<input::ActionId> held,
                               const input::ActionFrame& before) {
            input::ActionFrame f;
            for (const input::ActionId a : held) {
                const auto i = static_cast<std::size_t>(a.index);
                f.heldBits.set(i);
                f.values[i] = 1;
            }
            f.pressedBits = f.heldBits & ~before.heldBits;
            f.releasedBits = before.heldBits & ~f.heldBits;
            return f;
        };
        ControlReader reader;
        ControlReader crawlerReader;
        input::ActionFrame f0;
        input::ActionFrame f1 = frame({A.up}, f0);
        CharacterButtons b = reader.read(f1, A, true);
        r.require(b.up && !b.jumpPressed && !b.jumpHeld, "up with a batter: an aim, no jump");
        b = crawlerReader.read(f1, A, false);
        r.require(b.jumpPressed && b.jumpHeld && b.up, "up with the Crawler: a jump");
        input::ActionFrame f2 = frame({A.up, A.jump}, f1);
        b = reader.read(f2, A, true);
        r.require(b.jumpPressed && b.jumpHeld, "the jump's key while she aims: a jump");
        b = crawlerReader.read(f2, A, false);
        r.require(!b.jumpPressed && b.jumpHeld, "the jump's other key while up is held: no second press");
        input::ActionFrame f3 = frame({}, f2);
        b = crawlerReader.read(f3, A, false);
        r.require(!b.jumpHeld, "all released: no jump");
        input::ActionFrame f4 = frame({A.swing}, f3);
        b = reader.read(f4, A, true);
        r.require(b.swing && b.swingPressed, "the swing's press");
        input::ActionFrame f5 = frame({A.swing, A.up}, f4);
        b = reader.read(f5, A, true);
        r.require(b.up && b.swing && !b.swingPressed && !b.jumpHeld, "held on: no second press");
        input::ActionFrame f6 = frame({A.throwSeed}, f0);
        reader.read(f6, A, true);
        r.require(reader.throwPressed, "the throw's press");
    }
    // switching and handing over
    {
        ControlAssignment c;
        const CharacterRef b0{CharacterKind::Batter, 0};
        const CharacterRef c0{CharacterKind::Crawler, 0};
        const CharacterRef b1{CharacterKind::Batter, 1};
        c.assign(0, {b0, c0});
        c.assign(1, {b1});
        r.require(c.driven(0) == b0 && c.driven(1) == b1, "each drives its first");
        r.require(c.next(0) == c0 && c.driven(0) == b0 && c.next(1) == b1 && !c.next(5),
                  "the next character is told without changing to it");
        c.switchNext(0);
        r.require(c.driven(0) == c0 && c.driverOf(c0) == 0 && !c.driverOf(b0), "switched to the Crawler");
        c.switchNext(0);
        r.require(c.driven(0) == b0, "and back");
        c.assign(1, {b1, c0});
        r.require(c.ownerOf(c0) == 1 && c.owned(0).size() == 1 && c.driven(0) == b0,
                  "a character handed over leaves its old owner");
        c.drive(1, c0);
        r.require(c.driven(1) == c0, "driven by choice");
        c.drive(1, b0);
        r.require(c.driven(1) == c0, "not a character it does not own");
        r.require(!c.driven(5) && c.owned(7).empty(), "no such source: nothing");
    }
    return r.finish("controls");
}

// ------------------------------------------------------------------------------------------- sliders
// A table's rows can be told apart by key: every row has one, no two the same.
template <typename Row> void checkKeys(Rules& r, std::span<const Row> rows, const std::string& table) {
    std::set<std::string_view> keys;
    for (const Row& row : rows) {
        r.require(!row.key.empty() && keys.insert(row.key).second,
                  table + " " + std::string(row.label) + ": a key of its own");
    }
}

// Every tuning's slider table, as a tool shows it: a key no other row of the table has, a caption, a range
// that holds the default, a step that fits the range, and a set that reads back.
template <typename T> void checkSliders(Rules& r, std::span<const Slider<T>> sliders, const char* table) {
    r.require(!sliders.empty(), std::string(table) + ": sliders");
    checkKeys(r, sliders, table);
    static const T tuning{}; // (static: GCC's maybe-uninitialized misreads a local here)
    for (const Slider<T>& s : sliders) {
        const std::string at = std::string(table) + " " + std::string(s.label);
        r.require(!s.label.empty() && (s.member != nullptr) != (s.whole != nullptr),
                  at + ": a caption, one member");
        r.require(s.minimum < s.maximum && s.step > 0 && s.step <= s.maximum - s.minimum,
                  at + ": its range and step");
        const double shown = s.shown(tuning);
        r.require(shown >= s.minimum - 1e-9 && shown <= s.maximum + 1e-9, at + ": the default in its range");
        T copy = tuning;
        s.set(copy, s.maximum);
        r.require(std::abs(s.shown(copy) - s.maximum) < 1e-9 * std::max(1.0, s.maximum),
                  at + ": set reads back");
    }
}

int slidersRule() {
    Rules r;
    checkSliders(r, seedKindSliders(), "seed kind");
    checkSliders(r, shotSliders(), "shot");
    checkSliders(r, timingSliders(), "timing");
    checkSliders(r, meetSliders(), "meet");
    checkSliders(r, crawlerSliders(), "Crawler");
    checkSliders(r, crawlerDimensionSliders(), "Crawler size");
    checkSliders(r, throwSliders(), "throw");
    checkSliders(r, swingSettingsSliders(), "swing");
    checkSliders(r, flightSliders(), "flight");
    checkSliders(r, divisionSliders(), "division");
    r.require(!timingToggles().empty(), "the timing's toggles");
    checkKeys(r, timingToggles(), "timing");
    return r.finish("sliders");
}

// ---------------------------------------------------------------------------------------------- files
// A file of tunings: saving, loading and saving again gives the same numbers to the last bit.
int filesRule() {
    Rules r;
    const SessionTuning build;
    r.require(toJson(build).find("movement") == std::string::npos, "the build's own numbers are not listed");
    SessionTuning tuning;
    double odd = 0;
    const auto shift = [&](auto& part, const auto& table) {
        for (const auto& s : table) {
            if (s.member) {
                part.*s.member = part.*s.member * 1.1 + (odd += .1) / 3;
            } else {
                part.*s.whole += 1;
            }
        }
    };
    shift(tuning.batter.swingSettings, swingSettingsSliders());
    shift(tuning.flight, flightSliders());
    shift(tuning.division, divisionSliders());
    shift(tuning.timing, timingSliders());
    shift(tuning.meet, meetSliders());
    shift(tuning.shot, shotSliders());
    shift(tuning.throwing, throwSliders());
    shift(tuning.crawler, crawlerSliders());
    for (const auto& s : prkos::platformer::paramSliders()) {
        tuning.batter.model.params.*s.member += (odd += .1) / 3;
    }
    for (const auto& t : flightToggles()) {
        tuning.flight.*t.member = !(tuning.flight.*t.member);
    }
    // (the curves are built from their numbers)
    auto speed = build.batter.model.speedCurves.profiles();
    speed.run.riseSeconds = .31;
    speed.walk.stop[2] = .61;
    auto jump = build.batter.model.jumpCurves.profiles();
    jump.jump.heightStatures = 1.7;
    jump.doubleJump.fall[1] = .93;
    auto climb = build.batter.model.climbRhythm.params();
    climb.betweenShare = .7;
    tuning.batter.model.speedCurves = prkos::platformer::SpeedCurves(speed);
    tuning.batter.model.jumpCurves = prkos::platformer::JumpCurves(jump);
    tuning.batter.model.climbRhythm = prkos::platformer::ClimbRhythm(climb);
    const std::string text = toJson(tuning);
    SessionTuning read;
    tuningFromJson(read, text);
    const auto& found = read.batter.model;
    r.require(found.speedCurves.profiles().run.riseSeconds == .31 &&
                  found.speedCurves.profiles().walk.stop == speed.walk.stop &&
                  found.jumpCurves.profiles().jump.heightStatures == 1.7 &&
                  found.jumpCurves.profiles().doubleJump.fall == jump.doubleJump.fall &&
                  found.climbRhythm.params().betweenShare == .7,
              "the numbers of the curves");
    bool alike = true;
    for (int i = 0; i <= 40; ++i) {
        using prkos::platformer::Gait;
        const double u = i / 40.;
        alike = alike &&
                found.speedCurves.rise(Gait::Run).at(u) ==
                    tuning.batter.model.speedCurves.rise(Gait::Run).at(u) &&
                found.climbRhythm.speedShare(u) == tuning.batter.model.climbRhythm.speedShare(u);
    }
    r.require(alike, "and the curves themselves are the same to the last bit");
    r.require(toJson(read) == text, "a file read and written again is the same");
    bool same = true;
    for (const auto& s : prkos::platformer::paramSliders()) {
        same = same && read.batter.model.params.*s.member == tuning.batter.model.params.*s.member;
    }
    for (const auto& s : flightSliders()) {
        same = same && s.shown(read.flight) == s.shown(tuning.flight);
    }
    same = same && read.division == tuning.division;
    r.require(same, "every number is the same to the last bit");
    tuningFromJson(read, toJson(build));
    r.require(toJson(read) == toJson(build), "what a file does not list is as the build has it");

    const auto refused = [&](const std::string& what) {
        SessionTuning kept = tuning;
        try {
            tuningFromJson(kept, what, "a file");
        } catch (const std::runtime_error& error) {
            return std::string(error.what()).starts_with("a file: ") && toJson(kept) == text;
        }
        return false;
    };
    const std::string head = R"({"format": "seed-and-sprocket.play-tuning", "version": )";
    r.require(refused("{"), "half a file is refused");
    r.require(refused(R"({"version": 1})"), "another kind of file is refused");
    r.require(refused(head + "2}"), "a later version is refused");
    r.require(refused(head + R"(1, "flight": {"kepes": 1}})"), "a key that is not known is named");
    r.require(refused(head + R"(1, "flight": {"keeps": "much"}})"), "a word for a number is refused");
    r.require(refused(head + R"(1, "flight": {"bounces": 1.5}})"), "half a bounce is refused");
    return r.finish("files");
}

// What Puppetworks exports as the default movement: three files that go together, the former ones kept.
int defaultMovementRule() {
    namespace fs = std::filesystem;
    Rules r;
    const fs::path folder =
        fs::temp_directory_path() / ("play-default-movement-" + std::to_string(std::random_device{}()));
    const MovementFiles files(folder);
    const auto textOf = [](const fs::path& path) {
        std::ifstream file(path, std::ios::binary);
        return std::string(std::istreambuf_iterator<char>(file), {});
    };
    const auto backups = [&] {
        std::set<std::string> names;
        if (fs::exists(folder / "backups")) {
            for (const auto& entry : fs::directory_iterator(folder / "backups")) {
                names.insert(entry.path().filename().string());
            }
        }
        return names;
    };
    using Names = std::set<std::string>;
    prkos::profile::MovementProfile measured;
    for (const auto& m : prkos::profile::measures()) {
        if (m.required) {
            measured.set(m.measure, 2);
        }
    }

    SessionTuning tuning;
    tuning.flight.keeps = .8;
    loadMovement(tuning, folder);
    r.require(tuning.flight.keeps == .8, "without a folder nothing changes");

    auto jump = tuning.batter.model.jumpCurves.profiles();
    jump.jump.heightStatures = 1.6;
    tuning.batter.model.jumpCurves = prkos::platformer::JumpCurves(jump);
    tuning.batter.animation.contacts.staysCm += 1;
    MovementExport done = exportMovement(tuning, &measured, folder, "first");
    r.require(done.written && !done.backup && backups().empty(), "the first export has nothing to keep");
    SessionTuning read;
    loadMovement(read, folder);
    r.require(toJson(read) == toJson(tuning) &&
                  prkos::layers::toJson(read.batter.animation) ==
                      prkos::layers::toJson(tuning.batter.animation) &&
                  prkos::profile::load(files.profile) == measured,
              "what was exported is what a program starts with");
    done = exportMovement(tuning, &measured, folder, "again");
    r.require(!done.written && !done.backup && backups().empty(), "the same once more writes nothing");

    const std::string first = textOf(files.tuning), animation = textOf(files.animation),
                      profile = textOf(files.profile);
    tuning.flight.keeps = .7;
    done = exportMovement(tuning, &measured, folder, "one");
    r.require(done.written && done.backup == folder / "backups" / "one",
              "a new one says where the former is");
    const auto kept = [&](const char* name) { return MovementFiles(folder / "backups" / name); };
    r.require(textOf(kept("one").tuning) == first && textOf(kept("one").animation) == animation &&
                  textOf(kept("one").profile) == profile,
              "all three files of it are kept as they were");
    const std::string second = textOf(files.tuning);
    r.require(second != first, "and the new one is in its place");
    tuning.flight.keeps = .6;
    done = exportMovement(tuning, &measured, folder, "one");
    r.require(done.backup && backups() == Names{"one", "one 2"} && textOf(kept("one").tuning) == first &&
                  textOf(kept("one 2").tuning) == second,
              "no backup is ever written over");

    // One she cannot be measured with: no measures of another movement stay beside it.
    tuning.flight.keeps = .5;
    exportMovement(tuning, nullptr, folder, "unmeasured");
    r.require(!fs::exists(files.profile) && textOf(kept("unmeasured").profile) == profile,
              "a profile that is not hers goes to the backup");

    // What fails changes nothing.
    const std::string before = textOf(files.tuning);
    const Names there = backups();
    const auto fails = [&](const prkos::profile::MovementProfile* with) {
        try {
            exportMovement(tuning, with, folder, "failed");
        } catch (const std::exception&) {
            return textOf(files.tuning) == before;
        }
        return false;
    };
    tuning.flight.keeps = .4;
    const prkos::profile::MovementProfile empty;
    r.require(fails(&empty) && backups() == there, "a profile that is none is refused");
    fs::rename(folder / "backups", folder / "elsewhere");
    std::ofstream(folder / "backups") << "a file where the folder should be";
    r.require(fails(&measured), "nothing is written over that could not be kept");
    std::ofstream(files.animation) << "{";
    bool refused = false;
    read = {};
    try {
        loadMovement(read, folder);
    } catch (const std::runtime_error&) {
        refused = toJson(read) == toJson(SessionTuning{});
    }
    r.require(refused, "half a file is refused, and the other is not taken in without it");
    fs::remove_all(folder);
    return r.finish("default-movement");
}

} // namespace

// ---------------------------------------------------------------------------------------------- pace
// Two independent players holding the same horizontal input. The test compares simulated
// positions, and checks that drawing between ticks neither moves a contact nor pauses the camera.
int crawlerRule(const std::filesystem::path& assets) {
    namespace cr = prkos::crawler;
    Rules r;
    Course flat = flatCourse();
    flat.spawns.batters = {{400, 559}};
    flat.spawns.crawlers = {{400, 559}};
    const CourseMap map(flat);
    const Arena arena = map.arena();
    const SessionTuning tuning;
    const Kinds kinds;
    constexpr double tick = 1.0 / 120;
    const auto checkContacts = [&](const CrawlerBot& bot) {
        const auto& pose = bot.pose();
        for (std::size_t j = 0; j < pose.legs.size(); ++j) {
            const auto& leg = pose.legs[j];
            if (leg.mode == cr::FootMode::Stance) {
                const auto& anchor = bot.state.feet[j];
                const auto contact = tuning.batter.projection.project(leg.foot);
                r.require(prkos::math::length(leg.foot - anchor.position) < 1e-6 &&
                              prkos::math::length(contact - anchor.contact) < 1e-6,
                          "a planted leg reaches its anchor even when turning or climbing");
            }
        }
    };
    std::vector<double> reference;
    for (const int fps : {120, 30, 75, 144, 240}) {
        Session s(arena, tuning, kinds.kinds, kinds.behaviours, {1, 1, 2});
        s.controls().assign(0, {{CharacterKind::Batter, 0}});
        s.controls().assign(1, {{CharacterKind::Crawler, 0}});
        Inputs inputs(s.actions(), 2);
        const auto& bot = s.crawler(0);
        const auto& actions = s.actions();
        for (int i = 0; i < 30; ++i) {
            s.step(tick, {});
        }
        const double start = bot.state.centre.x;
        const double batter = s.batter(0).body.position.x;
        const auto ticks = s.fixedSteps();
        std::vector<double> checkpoints;
        int suspended = 0;
        double previousX = bot.drawnPose().position.x;
        double minPitch = 1;
        double maxPitch = -1;
        for (int i = 0; i < 9 * fps; ++i) {
            s.step(1.0 / fps, inputs.frame(i, [&](int, int, auto& v) {
                value(v, actions.right) = i < 6 * fps ? 1 : 0;
                value(v, actions.left) = i >= 6 * fps && i < 8 * fps ? 1 : 0;
                value(v, actions.walk) = i >= 7 * fps ? 1 : 0;
            }));
            const auto& pose = bot.pose();
            r.require(!pose.air && !bot.state.blocked, "a stride on open ground never falls or stalls");
            checkContacts(bot);
            const double x = bot.drawnPose().position.x;
            if (i > fps && i < 6 * fps) {
                // The case also rocks on its suspension. Limit the relative variation
                // of a frame's travel regardless of how many ticks that frame spans.
                const double travel = tuning.crawler.speed / fps;
                r.require(std::abs(x - previousX - travel) < 0.025 * travel,
                          "the drawn body advances between ticks");
                r.require(pose.gait.kind == cr::GaitKind::Gallop && pose.gait.cycleSeconds >= 0.24,
                          "the running cycle leaves time for a full swing");
                minPitch = std::min(minPitch, pose.pitchRad);
                maxPitch = std::max(maxPitch, pose.pitchRad);
                bool flying = true;
                for (const auto& leg : pose.legs) {
                    flying = flying && leg.mode == cr::FootMode::Swing;
                }
                suspended += flying ? 1 : 0;
            }
            previousX = x;
            if ((i + 1) % fps == 0) {
                const double distance = bot.state.centre.x - start;
                checkpoints.insert(checkpoints.end(), {distance, bot.state.phase, pose.pitchRad});
                if (i < 8 * fps) {
                    r.require(std::abs(distance - (s.batter(0).body.position.x - batter)) < 0.5,
                              "the players keep pace through the run, turn and walk");
                }
            }
            if (i + 1 == 7 * fps) {
                r.require(bot.state.driveVelocity.x < -0.99 * tuning.crawler.speed,
                          "the Crawler runs the other way after reversing");
            }
            if (i + 1 == 8 * fps) {
                r.require(std::abs(pose.speed - tuning.crawler.slowSpeed) < 1e-6 &&
                              pose.gait.kind != cr::GaitKind::Gallop,
                          "holding walk shortens the step and leaves the gallop");
            }
        }
        r.require(s.fixedSteps() - ticks == 1080 && bot.pose().speed == 0, "nine seconds of fixed ticks");
        r.require(maxPitch - minPitch > 0.06 && suspended > 0, "the body rocks through a short suspension");
        if (reference.empty()) {
            reference = checkpoints;
        } else {
            r.require(sameBits(reference, checkpoints), "the run, turn and stop agree across frame rates");
        }
        s.moveSpawn({CharacterKind::Crawler, 0}, {1250, 559});
        s.step(0, {});
        r.require(std::abs(bot.drawnPose().position.x - 1250) < 0.01,
                  "a new spawn never interpolates from the old place");
    }

    // At 240 Hz the jump can be pressed and released between successive ticks.
    // At 30 Hz a single press spans four ticks. Both must produce the same arc.
    for (const bool left : {false, true}) {
        std::vector<double> arc;
        const double direction = left ? -1 : 1;
        const auto front = left ? cr::RightHind : cr::RightFront;
        const auto back = left ? cr::RightFront : cr::RightHind;
        for (const int fps : {120, 240, 30}) {
            Session s(arena, tuning, kinds.kinds, kinds.behaviours, {.batters = 0});
            s.moveSpawn({CharacterKind::Crawler, 0}, {1500, 559});
            Inputs inputs(s.actions(), 1);
            const auto& bot = s.crawler(0);
            const auto& a = s.actions();
            const auto run = [&](int i, int, auto& v) {
                value(v, left ? a.left : a.right) = 1;
                // Space sends both actions. A second press in flight stays held through landing.
                value(v, a.jump) = value(v, a.letGo) = i == fps || i >= fps + fps / 5;
            };
            for (int i = 0; i < fps; ++i) {
                s.step(1.0 / fps, inputs.frame(i, run));
            }
            const Vec2 start = bot.state.centre;
            const double runningY = bot.pose().position.y;
            double squatY = runningY;
            double push = 0;
            std::vector<double> samples;
            double rise = 0;
            int launches = 0;
            for (int i = fps; i < 2 * fps; ++i) {
                const bool attached = bot.pose().attached;
                const auto toe = bot.pose().legs[back].foot;
                s.step(1.0 / fps, inputs.frame(i, run));
                const auto& legs = bot.pose().legs;
                const Vec2 p = bot.state.centre;
                launches += attached && bot.pose().air;
                if (launches == 0) {
                    squatY = std::max(squatY, bot.pose().position.y);
                }
                // The case rises while the trailing claw stays planted after the forelegs lift.
                if (bot.pose().air && p.y < start.y && legs[front].mode == cr::FootMode::Air &&
                    legs[back].mode == cr::FootMode::Stance &&
                    prkos::math::length(legs[back].foot - toe) < 0.05) {
                    push = std::max(push, squatY - bot.pose().position.y);
                }
                rise = std::max(rise, start.y - p.y);
                if (bot.pose().air && start.y - p.y > unitsPerMetre) {
                    r.require(!bot.state.striding && !bot.pose().hasWay &&
                                  std::all_of(bot.pose().legs.begin(), bot.pose().legs.end(),
                                              [](const auto& leg) { return leg.mode == cr::FootMode::Air; }),
                              "all four claws leave the ground during the jump");
                }
                if ((i + 1) % (fps / 30) == 0) {
                    samples.insert(samples.end(), {p.x, p.y});
                }
            }
            r.require(squatY - runningY > 0.13 * unitsPerMetre && push > 0.5 * unitsPerMetre,
                      "a deep crouch and a planted hind-leg push precede flight");
            // A 30 Hz frame can miss the apex by half a frame.
            r.require(launches == 1 && std::abs(rise - tuning.crawler.jumpHeight) < 0.4 &&
                          bot.pose().attached,
                      "a running press gives one jump to the selected height and a landing");
            r.require(direction * (bot.state.centre.x - start.x) > 0.95 * tuning.crawler.speed &&
                          bot.pose().gait.kind == cr::GaitKind::Gallop,
                      "the Crawler carries its speed through flight and lands running");
            if (arc.empty()) {
                arc = samples;
            } else {
                r.require(sameBits(samples, arc), "the jump follows the same arc at every frame rate");
            }
        }
    }

    // A held press cannot turn into a delayed launch on reaching running speed.
    {
        Session s(arena, tuning, kinds.kinds, kinds.behaviours, {.batters = 0});
        Inputs inputs(s.actions(), 1);
        const auto& a = s.actions();
        for (int i = 0; i < 180; ++i) {
            s.step(tick, inputs.frame(i, [&](int, int, auto& v) {
                value(v, a.jump) = i == 0 || i >= 60;
                value(v, a.right) = i >= 10;
                value(v, a.walk) = i < 90;
            }));
            r.require(s.crawler(0).pose().attached, "no jump from rest, a walk or a held button");
        }
        r.require(s.crawler(0).pose().gait.kind == cr::GaitKind::Gallop, "the walk became a run");
    }

    // The approach to a gap slows the drive before the lip. The Crawler can
    // still push off there and catch the opposite edge with its leading claws.
    {
        const auto gap = [](double x, double y) { return y >= 560 && (x < 700 || x >= 750); };
        const Arena pit{gap, 3200, 700, 2, {}};
        CrawlerBot runner;
        runner.place(pit, {400, 559});
        bool pressed = false;
        bool crossed = false;
        for (int i = 0; i < 480; ++i) {
            const bool jump = !pressed && runner.state.centre.x >= 673;
            runner.fixedStep(tick, {.right = true, .jumpPressed = jump}, pit, tuning.crawler,
                             tuning.batter.model, tuning.batter.projection);
            pressed |= jump;
            const Vec2 p = runner.state.centre;
            crossed |= p.x > 700 && p.x < 750 && p.y < 520 && runner.pose().air;
            r.require(p.y < 560, "the body clears the gap");
        }
        r.require(crossed && runner.state.centre.x > 800 && runner.pose().attached,
                  "the Crawler runs on after clearing a two-metre gap");
    }

    // The highest points of the folded machine are its knees.
    {
        const auto tunnel = [](double, double y) { return y >= 560 || y <= 514; };
        const Arena low{tunnel, 3200, 700, 2, {}};
        CrawlerBot runner;
        runner.place(low, {400, 559});
        bool rose = false;
        for (int i = 0; i < 210; ++i) {
            runner.fixedStep(tick, {.right = true, .jumpPressed = i == 120}, low, tuning.crawler,
                             tuning.batter.model, tuning.batter.projection);
            rose |= runner.pose().air && runner.state.centre.y < 540;
            for (const auto& leg : runner.pose().legs) {
                const double knee = tuning.batter.projection.project(leg.knee).y;
                r.require(knee - runner.rig().radii.knee * unitsPerMetre / 100 >= 514,
                          "the folded knees stay below the ceiling");
            }
        }
        r.require(rose && runner.pose().attached, "a low ceiling cuts the jump short and the run resumes");
    }

    // Even in slow motion, a throw between ticks leaves the actual launcher at
    // its simulated location. Its drawn pose can be nearly a full tick behind.
    {
        Session s(arena, tuning, kinds.kinds, kinds.behaviours, {1, 1, 1});
        s.controls().assign(0, {{CharacterKind::Crawler, 0}});
        s.timeScale = 0.25;
        Inputs inputs(s.actions(), 1);
        const auto drive = [&](int i, int, auto& v) {
            value(v, s.actions().right) = 1;
            value(v, s.actions().throwSeed) = i == 80 ? 1 : 0;
        };
        for (int i = 0; i < 80; ++i) {
            s.step(1.0 / 60, inputs.frame(i, drive));
        }
        const auto& bot = s.crawler(0);
        const auto from = bot.aimThrow(tuning.throwing, s.batter(0).body, kinds.kinds.ball(0).gravity).from;
        const auto ticks = s.fixedSteps();
        s.step(1.0 / 60, inputs.frame(80, drive));
        bool thrown = false;
        for (const auto& event : s.events()) {
            if (event.kind == PlayEvent::Kind::Thrown) {
                thrown = true;
                r.require(prkos::math::length(event.point - from) < 1e-8, "throws from the simulated pose");
            }
        }
        r.require(thrown && ticks == s.fixedSteps(), "a press between ticks launches a seed");
    }

    // The height changes by a single cell at a time on a rasterised slope.
    // These are not individual stairs that the drive should brake for.
    {
        Course ramp = flat;
        ramp.polygons = {{{0, 760}, {3200, 120}, {3200, 700}, {0, 700}}};
        const CourseMap rampMap(ramp);
        const Arena slope = rampMap.arena();
        CrawlerBot runner;
        runner.place(slope, {1000, 559});
        for (int i = 0; i < 360; ++i) {
            runner.fixedStep(tick, {.right = true}, slope, tuning.crawler, tuning.batter.model,
                             tuning.batter.projection);
            if (i > 120) {
                r.require(!runner.pose().air && std::abs(runner.pose().speed - tuning.crawler.speed) < 1,
                          "a steady gallop up the ramp");
            }
        }
    }

    // Even when starting slowly, reaching the end of the preview on an
    // empty straight must not put an obstacle in the driver's path.
    {
        CrawlerBot runner;
        runner.place(arena, {400, 559});
        CrawlerTuning settings = tuning.crawler;
        settings.acceleration = 6 * unitsPerMetre;
        for (int i = 0; i < 480; ++i) {
            runner.fixedStep(tick, {.right = true}, arena, settings, tuning.batter.model,
                             tuning.batter.projection);
        }
        r.require(std::abs(runner.pose().speed - settings.speed) < 1e-4,
                  "lower acceleration still reaches the requested speed on an open runway");
    }

    // Start partway up a straight face. Vertical input drives up steep
    // climbs even without steering from a previous horizontal surface.
    for (const int degrees : {40, 50, 60, 70, 80, 90}) {
        const double angle = degrees * std::numbers::pi / 180;
        const double dx = 250 / std::tan(angle);
        Course ramp = flat;
        ramp.polygons = {{{0, 560}, {1000 - dx, 560}, {1000 + dx, 60}, {3200, 60}, {3200, 700}, {0, 700}}};
        const CourseMap rampMap(ramp);
        const Arena slope = rampMap.arena();
        CrawlerBot runner;
        const double ride = runner.rig().rideHeightCm * unitsPerMetre / 100;
        cr::place(runner.state, 1000 - ride * std::sin(angle), 310 - ride * std::cos(angle), angle);
        const CharacterButtons drive{.right = degrees < 60, .up = degrees >= 60};
        runner.fixedStep(0, {}, slope, tuning.crawler, tuning.batter.model, tuning.batter.projection);
        for (int i = 0; i < 70; ++i) {
            runner.fixedStep(tick, drive, slope, tuning.crawler, tuning.batter.model,
                             tuning.batter.projection);
            checkContacts(runner);
            if (i > 40) {
                r.require(!runner.pose().air && runner.pose().gait.kind == cr::GaitKind::Gallop &&
                              std::abs(runner.pose().speed - tuning.crawler.speed) < 1e-4,
                          "the angle of a straight climb does not lower its cruising speed");
            }
        }
    }

    // Hold one direction around two right angles. The same run setting
    // must apply along each surface, with support throughout the climb.
    for (const bool left : {false, true}) {
        Course loop = flat;
        const double wall = left ? 1780.0 : 1420.0;
        const double edge = left ? 0.0 : 3200.0;
        loop.polygons.push_back({{wall, 0}, {edge, 0}, {edge, 700}, {wall, 700}});
        loop.polygons.push_back({{180, 0}, {3020, 0}, {3020, 60}, {180, 60}});
        const CourseMap loopMap(loop);
        const Arena sides = loopMap.arena();
        const double sign = left ? -1 : 1;
        const CharacterButtons drive{.left = left, .right = !left};
        for (const double maximum : {tuning.crawler.speed, 12 * unitsPerMetre}) {
            CrawlerTuning settings = tuning.crawler;
            settings.speed = maximum;
            CrawlerBot bot;
            bot.place(sides, {wall - sign * 420, 559});
            bot.fixedStep(0, {}, sides, settings, tuning.batter.model, tuning.batter.projection);
            std::array<int, 3> cruising{};
            bool floorToWall = false, wallToCeiling = false;
            double previous = 0;
            for (int i = 0; i < 960 && cruising[2] < 90; ++i) {
                const auto before = bot.state.centre;
                bot.fixedStep(tick, drive, sides, settings, tuning.batter.model, tuning.batter.projection);
                const auto& pose = bot.pose();
                const double tilt = sign * pose.pitchRad;
                const auto& eye = pose.gaze.eyes[0];
                floorToWall |= std::abs(tilt) < .40 && eye.pitch > .23;
                wallToCeiling |= std::abs(tilt - 1.57) < .40 && eye.pitch > .23;
                const Vec2 p = bot.state.centre;
                const Vec2 velocity = (p - before) * (1.0 / tick);
                const double speed = prkos::math::length(velocity);
                r.require(!pose.air && !bot.state.blocked && pose.speed <= maximum + 1e-6,
                          "the two corners keep contact and respect the selected maximum");
                if (i > 60) {
                    r.require(speed > unitsPerMetre && std::abs(speed - previous) < 0.25 * unitsPerMetre,
                              "travel stays continuous around the wall and ceiling");
                }
                previous = speed;
                checkContacts(bot);
                if (std::abs(pose.pitchRad) > 1.0) {
                    r.require(std::any_of(pose.legs.begin(), pose.legs.end(),
                                          [](const auto& leg) { return leg.mode == cr::FootMode::Stance; }),
                              "at least one claw always holds on the wall and ceiling");
                }
                if (pose.gait.kind == cr::GaitKind::Gallop) {
                    cruising[0] += sign * velocity.x > maximum - 1e-4;
                    cruising[1] += -velocity.y > maximum - 1e-4;
                    cruising[2] += -sign * velocity.x > maximum - 1e-4;
                }
            }
            r.require(*std::min_element(cruising.begin(), cruising.end()) >= 30,
                      "full-speed gallop on floor, wall and ceiling with the same held key");
            r.require(floorToWall && wallToCeiling, "the eyes lead the body into both bends");
            bot.fixedStep(tick, {.jumpPressed = true}, sides, settings, tuning.batter.model,
                          tuning.batter.projection);
            r.require(bot.pose().attached, "a jump alone does not break the ceiling grip");
            bot.fixedStep(tick, {.jumpPressed = true, .letGo = true}, sides, settings, tuning.batter.model,
                          tuning.batter.projection);
            r.require(bot.pose().air && !bot.state.striding, "the driver can let go during a ceiling gallop");
        }
    }

    // Starting a gallop from rest can leave one claw supporting the
    // case for longer than a steady stride. Exercise both leads and the
    // first exchange at maximum speed, including starts on the ceiling.
    for (const bool ceiling : {false, true}) {
        Course room = flat;
        room.polygons.push_back({{1420, 0}, {3200, 0}, {3200, 700}, {1420, 700}});
        room.polygons.push_back({{180, 0}, {3020, 0}, {3020, 60}, {180, 60}});
        const CourseMap roomMap(room);
        const Arena sides = roomMap.arena();
        CrawlerBot bot;
        CrawlerTuning settings = tuning.crawler;
        settings.speed = 12 * unitsPerMetre;
        const double ride = bot.rig().rideHeightCm * unitsPerMetre / 100;
        if (ceiling) {
            cr::place(bot.state, 1000, 60 + ride, std::numbers::pi);
        } else {
            cr::place(bot.state, 1420 - ride, 310, std::numbers::pi / 2);
        }
        bot.fixedStep(0, {}, sides, settings, tuning.batter.model, tuning.batter.projection);
        for (const bool reverse : {false, true}) {
            const CharacterButtons drive{.left = ceiling && reverse,
                                         .right = ceiling && !reverse,
                                         .up = !ceiling && !reverse,
                                         .down = !ceiling && reverse};
            for (int i = 0; i < 209; ++i) {
                bot.fixedStep(tick, i < 59 ? drive : CharacterButtons{}, sides, settings, tuning.batter.model,
                              tuning.batter.projection);
                checkContacts(bot);
                r.require(!bot.pose().air &&
                              std::any_of(bot.pose().legs.begin(), bot.pose().legs.end(),
                                          [](const auto& leg) { return leg.mode == cr::FootMode::Stance; }),
                          "one claw keeps its purchase while the next leg swings in from rest");
                // On the first ascent the ceiling already enters the braking
                // distance before the end of the command.
                if (i == 35) {
                    const auto v = bot.state.driveVelocity;
                    const double along = ceiling ? v.x : -v.y;
                    r.require(std::abs(along - (reverse ? -settings.speed : settings.speed)) < 1e-4,
                              "a fresh direction after stopping follows the input in screen space");
                }
                if (!ceiling && !reverse && i == 55) {
                    r.require(bot.pose().speed < settings.speed && bot.pose().speed > 0.8 * settings.speed,
                              "the wall run starts braking before the ceiling");
                }
            }
        }
    }

    // Each course runs for 96 metres in both directions. The first has
    // rolling grades up to 45 degrees. The second needs the grip planner
    // for a 70 degree climb and a sharp crest with two 60 degree faces.
    for (const bool steep : {false, true}) {
        Course hills = flat;
        if (steep) {
            hills.polygons = {{{0, 560},    {450, 560},  {550, 520},  {640, 430},  {700, 326},
                               {760, 161},  {860, 161},  {940, 299},  {1020, 379}, {1100, 459},
                               {1190, 520}, {1250, 520}, {1340, 364}, {1430, 520}, {1570, 520},
                               {1700, 295}, {1780, 295}, {1910, 520}, {2000, 520}, {2150, 433},
                               {2300, 520}, {2500, 560}, {3200, 560}, {3200, 700}, {0, 700}}};
        } else {
            hills.polygons = {{{0, 560},    {400, 560},  {550, 545},  {700, 492.5}, {850, 395},  {1000, 395},
                               {1150, 485}, {1250, 510}, {1350, 475}, {1450, 380},  {1575, 480}, {1700, 480},
                               {1775, 450}, {1850, 480}, {1925, 461}, {2000, 480},  {2100, 480}, {2220, 360},
                               {2340, 480}, {2475, 560}, {3200, 560}, {3200, 700},  {0, 700}}};
        }
        const CourseMap terrain(hills);
        const Arena grade = terrain.arena();
        for (const bool left : {false, true}) {
            const double start = left ? 2650 : 250;
            CrawlerBot runner;
            runner.place(grade, {start, 515});
            const CharacterButtons drive{.left = left, .right = !left};
            runner.fixedStep(0, {}, grade, tuning.crawler, tuning.batter.model, tuning.batter.projection);
            double distance = 0;
            double previousSpeed = 0;
            bool slowed = false;
            bool climbed = false;
            const int ticks = steep ? 7200 : 3600;
            for (int i = 0; i < ticks && distance < 96 * unitsPerMetre; ++i) {
                const auto before = runner.state.centre;
                const auto poseBefore = runner.pose();
                runner.fixedStep(tick, drive, grade, tuning.crawler, tuning.batter.model,
                                 tuning.batter.projection);
                const auto& pose = runner.pose();
                const auto centre = runner.state.centre;
                distance = (left ? -1 : 1) * (centre.x - start);
                checkContacts(runner);
                r.require(!pose.air && !runner.state.blocked && !grade.solid(centre.x, centre.y),
                          "a change of grade keeps the case clear and moving");
                const double speed = prkos::math::length(centre - before) / tick;
                if (i > 60) {
                    r.require(speed > (steep ? 1 : 2) * unitsPerMetre &&
                                  std::abs(speed - previousSpeed) < 0.25 * unitsPerMetre,
                              "the actual travel changes gradually over a crest or a hollow");
                    r.require(std::abs(pose.pitchRad - poseBefore.pitchRad) < 0.05,
                              "pitch follows the grade smoothly");
                    slowed = slowed || speed < 0.5 * tuning.crawler.speed;
                    climbed = climbed || std::abs(pose.pitchRad) > 1.1;
                }
                previousSpeed = speed;
                int supports = 0;
                for (const auto& leg : pose.legs) {
                    const auto foot = tuning.batter.projection.project(leg.foot);
                    const bool standing = leg.mode == cr::FootMode::Stance;
                    supports += standing ? 1 : 0;
                    // A cell sideways on a 70 degree face can be 3 cells vertically.
                    const double tolerance = steep && standing ? 1.6 : 0.15;
                    r.require(!grade.solid(foot.x, foot.y - tolerance) &&
                                  (!standing || grade.solid(foot.x, foot.y + tolerance)),
                              "a moving claw clears the slope and a planted one rests on it");
                    const auto upper = leg.base - leg.knee;
                    const auto lower = leg.ankle - leg.knee;
                    const double cosine = prkos::math::dot(upper, lower) /
                                          (prkos::math::length(upper) * prkos::math::length(lower));
                    r.require(cosine > (steep ? -0.99 : -0.92) && cosine < 0.97,
                              "a knee neither locks straight nor folds shut");
                }
                r.require(pose.speed > 3.2 * unitsPerMetre || supports >= 2,
                          "two claws support a slow transfer");
            }
            r.require(slowed && (!steep || climbed) && distance >= 96 * unitsPerMetre,
                      "runs the full profile and slows at hard bends");
        }
    }

    // The actual practice course. A run must slow before a step, resume beyond the
    // stairs, round the corner from floor to ceiling and span its opening.
    const CourseMap practice(loadCourse(assets / "courses" / "crawler-level.json"));
    const Arena level = practice.arena();
    for (const double x : {130.0, 715.0}) {
        CrawlerBot bot;
        bot.place(level, {x, 559});
        double highest = 560;
        bool climbed = false;
        for (int i = 0; i < (x < 200 ? 600 : 720); ++i) {
            bot.fixedStep(tick, {.right = true}, level, tuning.crawler, tuning.batter.model,
                          tuning.batter.projection);
            const auto& pose = bot.pose();
            r.require(!pose.air && !bot.state.blocked && !level.solid(pose.position.x, pose.position.y),
                      "the case keeps its grip and clears the course without stopping");
            checkContacts(bot);
            highest = std::min(highest, pose.position.y);
            climbed = climbed || (pose.pitchRad > 1.3 && pose.pitchRad < 1.8);
        }
        if (x < 200) {
            r.require(highest < 535 && bot.state.centre.x > 430 &&
                          bot.pose().gait.kind == cr::GaitKind::Gallop,
                      "steps up and down, then runs again");
        } else {
            r.require(climbed && bot.pose().pitchRad > 2.9 && bot.state.centre.x < 700,
                      "rounds the wall onto the ceiling and crosses its gap");
        }
    }
    return r.finish("crawler");
}

// Play against the clock of the pictures: the same commands on the same fixed steps at different frame rates,
// a frame that took far too long, and a pause.
int paceRule() {
    Rules r;
    Course course = flatCourse();
    course.spawns.batters = {{400, 559}};
    const CourseMap map(course);
    const Arena arena = map.arena();
    const SessionTuning tuning;
    const Kinds k;
    constexpr double STEP = 1.0 / 120;
    struct Run {
        std::vector<std::vector<double>>
            bodies;      ///< Every 4 steps: the batter's body and the Crawler's place.
        double seedAt{}; ///< Where the seed lies in the end.
        int struck{};
    };
    // Frames of `steps` fixed steps. The commands change only where every pace has a frame.
    const auto play = [&](int steps) {
        Run run;
        Session s(arena, tuning, k.kinds, k.behaviours);
        Inputs in(s.actions(), 1);
        const PlayActions& A = s.actions();
        const auto script = [&A](int step, int, auto& v) {
            value(v, A.throwSeed) = step == 20 ? 1 : 0;
            value(v, A.swing) = step >= 120 && step < 128 ? 1 : 0;
            value(v, A.right) = step >= 200 && step < 360 ? 1 : 0;
            value(v, A.jump) = step >= 260 && step < 300 ? 1 : 0;
            value(v, A.left) = step >= 400 && step < 520 ? 1 : 0;
        };
        for (int step = 0; step < 640; step += steps) {
            s.step(steps * STEP, in.frame(step, script));
            for (const PlayEvent& e : s.events()) {
                run.struck += e.kind == PlayEvent::Kind::Struck ? 1 : 0;
            }
            if ((step + steps) % 4 == 0) {
                const auto& b = s.batter(0).body;
                const auto& c = s.crawler(0).pose().position;
                run.bodies.push_back(
                    {b.position.x, b.position.y, b.velocity.x, b.velocity.y, b.onGround ? 1. : 0., c.x, c.y});
            }
        }
        for (const Seed& seed : s.seeds().all()) {
            run.seedAt = seed.ball.position.x;
        }
        return run;
    };
    const Run at120 = play(1);
    r.require(at120.struck == 1, "the script hits the pitch");
    for (const int steps : {2, 4}) {
        const Run other = play(steps);
        const std::string pace = "at " + std::to_string(120 / steps) + " frames a second ";
        bool same = other.bodies.size() == at120.bodies.size();
        for (std::size_t i = 0; same && i < other.bodies.size(); ++i) {
            same = sameBits(at120.bodies[i], other.bodies[i]);
        }
        r.require(same, pace + "the characters go another way than at 120");
        r.require(other.struck == 1, pace + "the pitch is not hit");
        // The bat and what it meets are worked out once a frame (Session::step), so the hit differs a little.
        std::printf("%sthe seed lies %.2f m from where it does at 120\n", pace.c_str(),
                    std::abs(other.seedAt - at120.seedAt) / 25);
    }

    // A frame that took half a second plays a twentieth of one, and nothing of it is made up for later; a
    // pause plays nothing, and play goes on from where it was as if there had been none.
    Session late(arena, tuning, k.kinds, k.behaviours), paused(arena, tuning, k.kinds, k.behaviours),
        plain(arena, tuning, k.kinds, k.behaviours);
    Inputs il(late.actions(), 1), ip(paused.actions(), 1), in(plain.actions(), 1);
    const auto run = [&](Inputs& inputs, int i) {
        const PlayActions& A = plain.actions();
        return inputs.frame(i, [&A](int, int, auto& v) { value(v, A.right) = 1; });
    };
    for (int i = 0; i < 30; ++i) {
        late.step(STEP, run(il, i));
        paused.step(STEP, run(ip, i));
        plain.step(STEP, run(in, i));
    }
    const auto steps = late.fixedSteps();
    late.step(.5, run(il, 30));
    r.require(late.fixedSteps() - steps == 6, "a frame of half a second plays a twentieth of one");
    late.step(STEP, run(il, 31));
    r.require(late.fixedSteps() - steps == 7, "the time a long frame lost is made up for later");
    const auto before = playState(paused);
    paused.paused = true;
    for (int i = 30; i < 60; ++i) {
        paused.step(STEP, run(ip, i));
    }
    r.require(paused.fixedSteps() == steps && sameBits(before, playState(paused)), "a pause plays on");
    paused.paused = false;
    for (int i = 30; i < 90; ++i) {
        paused.step(STEP, run(ip, i));
        plain.step(STEP, run(in, i));
    }
    r.require(sameBits(playState(paused), playState(plain)), "play goes on another way after a pause");

    // The digest tells every difference apart, however small, and when it came.
    auto state = playState(plain);
    const auto digest = digestOf(state);
    r.require(digestOf(state) == digest && digestOf(state, digest) != digest, "a digest of the same state");
    state[0] = std::nextafter(state[0], 1e9);
    r.require(digestOf(state) != digest, "a digest of a state a last digit apart");
    return r.finish("pace");
}

// ------------------------------------------------------------------------------------------ handover
// A source that changes to another character drives nobody until it is handed over, and no press counts
// twice.
int handoverRule() {
    Rules r;
    Course course = flatCourse();
    course.spawns.batters = {{400, 559}};
    course.spawns.crawlers = {{1200, 559}};
    const CourseMap map(course);
    const Arena arena = map.arena();
    const SessionTuning tuning;
    const Kinds k;
    const SessionSetup waits{.sourceThatWaits = 0};
    constexpr int tab = 40, handover = 100, letGo = 130, again = 150, end = 190;

    // She runs and jumps just before the change, with the keys held on across it and beyond the hand-over;
    // beside it the same until the change, and then no key at all: the two must not differ until `again`.
    std::vector<RecordedFrame> recorded;
    Session a(arena, tuning, k.kinds, k.behaviours, waits), b(arena, tuning, k.kinds, k.behaviours, waits);
    a.recording = &recorded;
    Inputs ia(a.actions(), 1), ib(b.actions(), 1);
    const PlayActions& A = a.actions();
    const auto script = [&](bool holdsOn) {
        return [&A, holdsOn](int i, int, auto& v) {
            const bool before = i >= 5 && i < (holdsOn ? letGo : tab);
            value(v, A.right) = before || i >= again ? 1 : 0;
            value(v, A.jump) = before && i >= 30 ? 1 : 0;
            value(v, A.swing) = before && i >= 35 ? 1 : 0;
            value(v, A.switchCharacter) = i == tab ? 1 : 0;
        };
    };
    const double crawlerAt = a.crawler(0).pose().position.x;
    double flewOn = 0;
    for (int i = 0; i < end; ++i) {
        if (i == handover) {
            r.require(a.waiting(0), "a source waits until it is handed over");
            flewOn = a.batter(0).body.position.x;
            a.handOver();
            b.handOver();
        }
        if (i == tab) {
            flewOn = a.batter(0).body.position.x;
            r.require(!a.batter(0).body.onGround && a.batter(0).body.velocity.x > 0,
                      "she is in the air and moving when the change comes");
        }
        a.step(FRAME, ia.frame(i, script(true)));
        b.step(FRAME, ib.frame(i, script(false)));
        if (i == tab) {
            r.require(a.waiting(0) && a.controls().driven(0) == CharacterRef{CharacterKind::Crawler, 0},
                      "the change names the new character at once, and waits");
            r.require(a.batter(0).body.velocity.x > 0, "the former character keeps its momentum");
        }
        if (i == tab + 10) {
            r.require(a.batter(0).body.position.x > flewOn, "the former character flies on");
        }
        if (i >= tab && i < again) {
            r.require(sameBits(playState(a), playState(b)),
                      "keys held since before the change do nothing, frame " + std::to_string(i));
        }
        if (i >= handover) {
            r.require(!a.waiting(0), "once handed over it waits no more");
        }
    }
    r.require(a.crawler(0).pose().position.x > crawlerAt + 5, "pressed again, the key drives the new one");
    Session c(arena, tuning, k.kinds, k.behaviours, waits);
    replay(c, recorded);
    r.require(sameBits(playState(a), playState(c)), "a recording with a hand-over replays the same");

    // Pressed while it waits: a direction counts from the hand-over on, a jump or a respawn never.
    Session d(arena, tuning, k.kinds, k.behaviours, waits);
    Inputs id(d.actions(), 1);
    const auto early = [&](int i, int, auto& v) {
        value(v, A.switchCharacter) = i == 10 || i == 20 || i == 120 || i == 125 ? 1 : 0; // (there and back)
        value(v, A.right) = i >= 30 ? 1 : 0;
        value(v, A.jump) = i >= 35 ? 1 : 0;
        value(v, A.respawn) = i >= 35 && i < 70 ? 1 : 0;
    };
    const double start = d.batter(0).body.position.x;
    for (int i = 0; i < 110; ++i) {
        if (i == 60) {
            r.require(d.waiting(0) && d.batter(0).body.position.x == start,
                      "back with the former character it waits as well");
            d.handOver();
        }
        d.step(FRAME, id.frame(i, early));
        r.require(i == 0 || d.batter(0).body.onGround, // (she starts a little above it)
                  "a jump pressed while it waited comes later, frame " + std::to_string(i));
    }
    r.require(d.batter(0).body.position.x > start + 20, "a direction held since it waited counts");
    for (int i = 110; i < 140; ++i) { // there and back while the keys are held: they count for neither
        d.step(FRAME, id.frame(i, early));
    }
    d.handOver();
    const double there = d.crawler(0).pose().position.x;
    for (int i = 140; i < 170; ++i) {
        d.step(FRAME, id.frame(i, early));
    }
    const double rests = d.batter(0).body.position.x;
    for (int i = 170; i < 180; ++i) {
        d.step(FRAME, id.frame(i, early));
    }
    r.require(d.batter(0).body.position.x == rests && d.crawler(0).pose().position.x == there,
              "a key held across two changes drives somebody");

    // Nobody else waits, and nobody to change to is no change.
    Session alone(arena, tuning, k.kinds, k.behaviours, {.crawlers = 0, .sourceThatWaits = 0});
    Inputs one(alone.actions(), 1);
    Session usual(arena, tuning, k.kinds, k.behaviours);
    Inputs two(usual.actions(), 1);
    const auto press = [&](int i, int, auto& v) { value(v, A.switchCharacter) = i == 3 ? 1 : 0; };
    for (int i = 0; i < 6; ++i) {
        alone.step(FRAME, one.frame(i, press));
        usual.step(FRAME, two.frame(i, press));
        r.require(!alone.waiting(0) && !usual.waiting(0), "a source waits that has no reason to");
    }
    return r.finish("handover");
}

// ------------------------------------------------------------------------------------------ commands
// Who writes a character's commands: a player, a test or the companion, one at a time.
int commandsRule() {
    Rules r;
    Course course = flatCourse();
    course.spawns.batters = {{400, 559}};
    course.spawns.crawlers = {{1200, 559}};
    const CourseMap map(course);
    const Arena arena = map.arena();
    const SessionTuning tuning;
    const Kinds k;
    constexpr double STEP = 1.0 / 120;
    constexpr CharacterRef her{CharacterKind::Batter, 0}, machine{CharacterKind::Crawler, 0};
    const SessionSetup experiment{.experiment = true};
    const auto make = [&](SessionSetup setup) {
        return std::make_unique<Session>(arena, tuning, k.kinds, k.behaviours, setup);
    };

    // A run by hand, its buttons kept step by step; the same given by a test moves both characters the same
    // way, bit for bit, and at 30 frames a second her body too.
    constexpr int frames = 420, change = 260;
    std::vector<CharacterButtons> herTape, machineTape;
    std::vector<std::vector<double>> byHand;
    {
        const auto s = make({});
        Inputs in(s->actions(), 1);
        const PlayActions& A = s->actions();
        for (int i = 0; i < frames; ++i) {
            const CharacterRef driven = *s->controls().driven(0);
            s->step(STEP, in.frame(i, [&](int f, int, auto& v) {
                value(v, A.right) = f >= 10 && f < 200 ? 1 : 0;
                value(v, A.left) = f >= 300 ? 1 : 0;
                value(v, A.walk) = f < 40 ? 1 : 0;
                value(v, A.jump) = (f >= 90 && f < 120) || (f >= 130 && f < 150) ? 1 : 0;
                value(v, A.aerial) = f == 220 ? 1 : 0;
                value(v, A.switchCharacter) = f == change ? 1 : 0;
            }));
            const CharacterButtons shown = s->batter(0).buttons;
            herTape.push_back(shown);
            CharacterButtons steered;
            steered.left = i >= 300;
            machineTape.push_back(driven == machine ? steered : CharacterButtons{});
            byHand.push_back(playState(*s));
        }
    }
    const auto tape = [](const std::vector<CharacterButtons>& t) {
        return
            [&t](const CommandMoment& now) { return now.step < t.size() ? t[now.step] : CharacterButtons{}; };
    };
    {
        const auto s = make(experiment);
        s->commandBy(her, CommandSource::Test, tape(herTape));
        s->commandBy(machine, CommandSource::Test, tape(machineTape));
        bool same = true;
        for (int i = 0; i < frames; ++i) {
            s->step(STEP, {});
            same = same && sameBits(playState(*s), byHand[static_cast<std::size_t>(i)]);
        }
        r.require(same, "recorded buttons move both characters as the player's did");
        const auto slow = make(experiment);
        slow->commandBy(her, CommandSource::Test, tape(herTape));
        for (int i = 0; i < frames / 4; ++i) {
            slow->step(4 * STEP, {});
        }
        r.require(slow->fixedSteps() == static_cast<std::uint64_t>(frames), "four steps in every frame");
        r.require(std::abs(slow->batter(0).body.position.x - s->batter(0).body.position.x) < 1e-9 &&
                      std::abs(slow->batter(0).body.position.y - s->batter(0).body.position.y) < 1e-9,
                  "her body goes the same way at 30 frames a second");
    }

    // One press in a frame of several steps is one jump, not a jump and a double jump.
    {
        const auto s = make(experiment);
        s->commandBy(her, CommandSource::Test, [](const CommandMoment& now) {
            return CharacterButtons{.jumpHeld = now.step >= 41, .jumpPressed = now.step == 41};
        });
        int most = 0;
        for (int i = 0; i < 25; ++i) {
            s->step(6 * STEP, {});
            most = std::max(most, s->batter(0).body.onGround ? 0 : s->batter(0).body.jumpsMade);
        }
        r.require(most == 1, "a press counts once");
    }

    // Both programs are asked before anyone moves, and see the same world.
    {
        const auto s = make(experiment);
        std::vector<double> seenByHer, seenByMachine;
        const auto look = [](std::vector<double>& out, bool right) {
            return [&out, right](const CommandMoment& now) {
                out.push_back(now.session.batter(0).body.position.x);
                out.push_back(now.session.crawler(0).pose().position.x);
                return CharacterButtons{.left = !right, .right = right};
            };
        };
        s->commandBy(her, CommandSource::Test, look(seenByHer, true));
        s->commandBy(machine, CommandSource::Test, look(seenByMachine, false));
        for (int i = 0; i < 60; ++i) {
            s->step(2 * STEP, {});
        }
        r.require(seenByHer.size() == 240 && sameBits(seenByHer, seenByMachine),
                  "both are asked once a step, about the same moment");
    }

    // The player's keys and a program's commands are never added up; taking her over ends the companion's.
    {
        const auto s = make({});
        Inputs in(s->actions(), 1);
        const PlayActions& A = s->actions();
        s->controls().drive(0, machine);
        s->commandBy(her, CommandSource::PuppetMaster,
                     [](const CommandMoment&) { return CharacterButtons{.left = true}; });
        const auto keys = [&](int f, int, auto& v) {
            value(v, A.right) = 1;
            value(v, A.switchCharacter) = f == 60 ? 1 : 0;
        };
        const double from = s->batter(0).body.position.x;
        for (int i = 0; i < 60; ++i) {
            s->step(STEP, in.frame(i, keys));
        }
        r.require(s->batter(0).body.position.x < from - 10 && s->batter(0).body.velocity.x < 0,
                  "the companion goes its own way while the player drives the other");
        s->step(STEP, in.frame(60, keys));
        r.require(s->commandSource(her) == CommandSource::Player,
                  "the player who takes her over commands her");
        const double turned = s->batter(0).body.position.x;
        for (int i = 61; i < 160; ++i) {
            s->step(STEP, in.frame(i, keys));
        }
        r.require(s->batter(0).body.position.x > turned, "and only the player does");
        // While a program has her, the same keys do nothing to her.
        s->commandBy(her, CommandSource::PuppetMaster,
                     [](const CommandMoment&) { return CharacterButtons{}; });
        for (int i = 160; i < 300; ++i) {
            s->step(STEP, in.frame(i, keys));
        }
        r.require(s->batter(0).body.velocity.x == 0, "a held key does not move her beside a program");
    }

    // A change keeps how she moves, and forgets what was pressed: with the jump held across it she rises on
    // and jumps no second time, and a press that waited for the ground is nobody's.
    for (const bool buffered : {false, true}) {
        const auto s = make({});
        Inputs in(s->actions(), 1);
        const PlayActions& A = s->actions();
        bool pressedAgain = false;
        int at = -1, jumps = 0;
        bool wasOnGround = true;
        for (int i = 0; i < 400; ++i) {
            const prkos::platformer::Body before = s->batter(0).body;
            // (pressed again just over the ground: it waits there for the landing)
            pressedAgain = pressedAgain || (buffered && i > 80 && !before.onGround && before.velocity.y > 0 &&
                                            before.jumpsMade == 2 && before.position.y > 545);
            const bool now = at < 0 && (buffered ? before.jumpBufferSeconds > 0 && pressedAgain
                                                 : i > 45 && !before.onGround && before.velocity.y < 0);
            if (now) {
                at = i;
            }
            s->step(STEP, in.frame(i, [&](int f, int, auto& v) {
                value(v, A.right) = f >= 5 && at < 0 ? 1 : 0;
                const bool second = buffered && f >= 62 && f < 70;
                value(v, A.jump) = (f >= 40 && f < (buffered ? 60 : 400)) || second || pressedAgain ? 1 : 0;
                value(v, A.switchCharacter) = f == at ? 1 : 0;
            }));
            const prkos::platformer::Body& after = s->batter(0).body;
            if (now) {
                r.require(after.velocity.x > 0 && std::abs(after.position.x - before.position.x) > 0.5 &&
                              after.jump.has_value() == before.jump.has_value(),
                          "the change keeps her speed and her jump");
                r.require(after.jumpBufferSeconds == 0, "a waiting press is forgotten");
            }
            jumps += wasOnGround && !after.onGround && after.velocity.y < 0 ? 1 : 0;
            wasOnGround = after.onGround;
        }
        r.require(at > 0, buffered ? "the case with a waiting press came" : "the case in the air came");
        r.require(jumps == 1 && s->batter(0).body.onGround,
                  "she lands and stays, " + std::to_string(jumps) + " jumps");
    }

    // Only an experiment takes test commands; nonsense is refused.
    const auto refuses = [&](Session& s, CharacterRef who, CommandSource source, CommandWriter writer) {
        try {
            s.commandBy(who, source, std::move(writer));
        } catch (const std::invalid_argument&) {
            return true;
        }
        return false;
    };
    const auto still = [](const CommandMoment&) { return CharacterButtons{}; };
    const auto game = make({});
    const auto lab = make(experiment);
    r.require(refuses(*game, her, CommandSource::Test, still), "a game refuses test commands");
    r.require(!refuses(*lab, her, CommandSource::Test, still), "an experiment takes them");
    r.require(refuses(*lab, her, CommandSource::Player, still), "a player is no program");
    r.require(refuses(*lab, her, CommandSource::Test, {}), "a program needs a writer");
    r.require(refuses(*lab, {CharacterKind::Crawler, 3}, CommandSource::Test, still), "nobody is there");
    return r.finish("commands");
}

// ------------------------------------------------------------------------------------------- restart
// Whatever she was doing: put back at a start, she moves from there on as one who just came into the level.
int restartRule() {
    Rules r;
    const CourseMap map(flatCourse());
    const Arena arena = map.arena();
    const CharacterRef her{CharacterKind::Batter, 0};
    const Vec2 start{600, 300}; // (in the air: how she falls is what is asked)
    const auto left = [](const CommandMoment&) { return CharacterButtons{.left = true}; };
    const struct {
        const char* name;
        int steps;
        CharacterButtons once;
    } doings[] = {{"running", 40, {.right = true}},
                  {"in an aerial", 60, {.right = true, .aerialPressed = true}},
                  {"in a jump", 60, {.right = true, .jumpHeld = true, .jumpPressed = true}}};
    for (const auto& doing : doings) {
        Kinds k;
        const SessionTuning tuning;
        const SessionSetup alone{.crawlers = 0, .experiment = true};
        Session moved(arena, tuning, k.kinds, k.behaviours, alone),
            fresh(arena, tuning, k.kinds, k.behaviours, alone);
        // The last thing asked is asked ten steps before she is moved, while it still goes on.
        moved.commandBy(her, CommandSource::Test, [&](const CommandMoment& now) {
            return int(now.step) == doing.steps - 10 ? doing.once : CharacterButtons{.right = true};
        });
        while (moved.fixedSteps() < std::uint64_t(doing.steps)) {
            moved.step(1. / 120, {});
        }
        for (Session* s : {&moved, &fresh}) {
            s->commandBy(her, CommandSource::Test, left);
            s->moveSpawn(her, start);
        }
        bool same = true;
        for (int i = 0; i < 90; ++i) {
            moved.step(1. / 120, {});
            fresh.step(1. / 120, {});
            same = same && moved.batter(0).body.position == fresh.batter(0).body.position;
        }
        r.require(same && fresh.batter(0).body.position.x < start.x - 25,
                  std::string("moved while ") + doing.name + " she starts anew");
    }
    return r.finish("restart");
}

int main(int argc, char** argv) {
    if (argc < 3) {
        std::fprintf(stderr, "usage: play_rules_tests <rule> <assets folder>\n");
        return 2;
    }
    try {
        const std::string rule = argv[1];
        const std::filesystem::path assets = argv[2];
        if (rule == "players") {
            return playersRule();
        }
        if (rule == "crawler") {
            return crawlerRule(assets);
        }
        if (rule == "pace") {
            return paceRule();
        }
        if (rule == "replay") {
            return replayRule();
        }
        if (rule == "kinds") {
            return kindsRule(assets);
        }
        if (rule == "swinging") {
            return swingingRule();
        }
        if (rule == "strikeables") {
            return strikeablesRule();
        }
        if (rule == "courses") {
            return coursesRule();
        }
        if (rule == "presets") {
            return presetsRule(assets);
        }
        if (rule == "controls") {
            return controlsRule();
        }
        if (rule == "handover") {
            return handoverRule();
        }
        if (rule == "files") {
            return filesRule();
        }
        if (rule == "default-movement") {
            return defaultMovementRule();
        }
        if (rule == "commands") {
            return commandsRule();
        }
        if (rule == "sliders") {
            return slidersRule();
        }
        if (rule == "restart") {
            return restartRule();
        }
        std::fprintf(stderr, "no such rule: %s\n", rule.c_str());
        return 2;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }
}
