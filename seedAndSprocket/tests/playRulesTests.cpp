// game.play.<rule>: the play library's own rules (beyond the prototype's numbers, which playReferenceTests
// compares).
//   players      1, 2 and 3 players (and one added during play): each source moves its own characters and
//                no other; Tab-like switching between its batter and its Crawler
//   replay       the same inputs give the same session, bit for bit, twice and through replay()
//   pace         the same commands on the same steps at 30, 60 and 120 frames a second; a long frame; a pause
//   kinds        a second seed kind defined only by data flies, lands and is thrown differently
//   strikeables  a thing that is not a seed is struck by the bat and reported, once a strike; the seeds are
//                not touched
//   courses      a course survives JSON and a file unchanged; bad documents are refused with a reason
//   presets      every course in assets/courses loads and a batter at its spawn stands on ground
//   controls     the bindings, the up-jumps rule, the switching and the handing over of characters
//   commands     a player, a test or the companion commands a character, one at a time: the same commands
//   give
//                the same way whoever writes them, a press counts once however many steps a frame has, and
//                none is carried over a change
//   sliders      every tuning's slider table: keys, captions, ranges that hold the defaults, steps
// Usage: play_rules_tests <rule> <assets folder>
#include "play/playState.hpp"
#include "play/session.hpp"
#include "prkos/input/controls.hpp"

#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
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

int playersRule() {
    Rules r;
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
// A pitch, a hold and a release (a hit), a run and a jump.
void pitchScript(const PlayActions& A, int i, std::array<double, input::maxActions>& v) {
    if (i == 10) {
        value(v, A.throwSeed) = 1;
    }
    if (i >= 31 && i < 45) {
        value(v, A.swing) = 1;
    }
    if (i >= 100 && i < 150) {
        value(v, A.right) = 1;
    }
    if (i >= 120 && i < 130) {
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
    // a post in front of her (a capsule from 50 to 5 units up), a ball at her chest, one behind her far off
    Strikeable post;
    post.shape = prkos::strike::TargetShape::Capsule;
    post.position = {420, 509};
    post.axis = {0, 45};
    post.radius = 2;
    const std::uint32_t postId = s.strikeables().add(post);
    Strikeable ball;
    ball.position = {418, 535};
    ball.radius = 3;
    const std::uint32_t ballId = s.strikeables().add(ball);
    Strikeable behind;
    behind.position = {200, 530};
    behind.radius = 3;
    const std::uint32_t behindId = s.strikeables().add(behind);
    Inputs iq(quiet.actions(), 1);
    Inputs in(s.actions(), 1);
    const PlayActions& A = s.actions();
    std::map<std::uint32_t, int> struck;
    int seedHits = 0;
    int strikes = 0;
    for (int i = 0; i < 160; ++i) {
        quiet.step(FRAME, iq.frame(i, nullptr));
        s.step(FRAME, in.frame(i, [&](int f, int, auto& v) {
            // (two swings: held and released, twice)
            if ((f >= 5 && f < 25) || (f >= 80 && f < 100)) {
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
    r.require(struck[postId] == 2, "the post struck once a strike (" + std::to_string(struck[postId]) + ")");
    r.require(struck[ballId] == 2, "the ball struck once a strike (" + std::to_string(struck[ballId]) + ")");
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
    s.strikeables().move(ballId, {430, 530});
    r.require(s.strikeables().find(ballId)->position.x == 430, "a thing moved");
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
                           "crawler-level.json"};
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
    // up jumps - unless the swing is held while driving a batter; one jump state for all its keys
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
        input::ActionFrame f0;
        input::ActionFrame f1 = frame({A.up}, f0);
        CharacterButtons b = reader.read(f1, A, true);
        r.require(b.jumpPressed && b.jumpHeld && b.up, "up pressed: a jump");
        input::ActionFrame f2 = frame({A.up, A.jump}, f1);
        b = reader.read(f2, A, true);
        r.require(!b.jumpPressed && b.jumpHeld, "the jump's other key while up is held: no second press");
        input::ActionFrame f3 = frame({}, f2);
        b = reader.read(f3, A, true);
        r.require(!b.jumpHeld, "all released: no jump");
        input::ActionFrame f4 = frame({A.swing}, f3);
        reader.read(f4, A, true);
        input::ActionFrame f5 = frame({A.swing, A.up}, f4);
        b = reader.read(f5, A, true);
        r.require(!b.jumpPressed && !b.jumpHeld && b.up && b.swing,
                  "up with the swing held: an aim, no jump");
        ControlReader crawlerReader;
        crawlerReader.read(f4, A, false);
        b = crawlerReader.read(f5, A, false);
        r.require(b.up && b.jumpPressed, "a Crawler's driver: up is up (the swing is the batter's)");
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
    r.require(!timingToggles().empty(), "the timing's toggles");
    checkKeys(r, timingToggles(), "timing");
    return r.finish("sliders");
}

} // namespace

// ---------------------------------------------------------------------------------------------- pace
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
            value(v, A.swing) = step >= 64 && step < 92 ? 1 : 0;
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
        if (rule == "pace") {
            return paceRule();
        }
        if (rule == "replay") {
            return replayRule();
        }
        if (rule == "kinds") {
            return kindsRule(assets);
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
        if (rule == "commands") {
            return commandsRule();
        }
        if (rule == "sliders") {
            return slidersRule();
        }
        std::fprintf(stderr, "no such rule: %s\n", rule.c_str());
        return 2;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }
}
