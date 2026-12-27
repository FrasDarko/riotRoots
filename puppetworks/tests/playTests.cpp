/// @file Tests of the Course page's head-less workbench: the course editor's tools, the view's camera and
/// triangles, the reaction test, the explanations' text, the players, the playfield and the marks.
///
///     puppetworks_play_tests <case>      runs one case (see `cases` below); no argument runs them all
#include "play/defaultMovement.hpp"
#include "play/tuningFile.hpp"
#include "prkos/input/controls.hpp"
#include "prkos/motion/layers/drivers.hpp"
#include "workbench/courseEditing.hpp"
#include "workbench/courseView.hpp"
#include "workbench/layerBench.hpp"
#include "workbench/movementAnalysis.hpp"
#include "workbench/movementExporter.hpp"
#include "workbench/playInfo.hpp"
#include "workbench/players.hpp"
#include "workbench/playfield.hpp"
#include "workbench/reactionTest.hpp"
#include "workbench/sharedTuning.hpp"
#include "workbench/swingMarks.hpp"

#include <array>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <functional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
using namespace puppetworks;
namespace sp = seedAndSprocket::play;
using prkos::math::Vec2;

void require(bool condition, std::string_view message) {
    if (!condition) {
        throw std::runtime_error(std::string(message));
    }
}
bool near(double a, double b, double tolerance = 1e-9) {
    return std::abs(a - b) <= tolerance;
}

// ---- the editor -----------------------------------------------------------------------------------

void courseEditing() {
    // Rectangle: a drag, snapped to whole units, one undoable change.
    CourseEditor editor;
    editor.setTool(Tool::Rectangle);
    editor.press({10.2, 20.6}, 3);
    editor.move({30.4, 40.4}, 3);
    require(editor.draft().kind == Draft::Kind::Rectangle, "a rectangle is being drawn");
    editor.release(3);
    require(editor.polygons().size() == 1 && editor.revision() == 1, "a rectangle is made");
    const Polygon& r = editor.polygons()[0];
    require(r.size() == 4 && r[0].x == 10 && r[0].y == 21 && r[2].x == 30 && r[2].y == 40,
            "snapped to units");
    // (a rectangle of an area of 4 square units or less is not made)
    editor.press({50, 50}, 3);
    editor.move({52, 52}, 3);
    editor.release(3);
    require(editor.polygons().size() == 1, "a speck is no obstacle");
    // Quarter units.
    editor.wholeUnits = false;
    editor.press({100.1, 100.1}, 3);
    editor.move({120.3, 130.6}, 3);
    editor.release(3);
    require(editor.polygons().size() == 2 && near(editor.polygons()[1][0].x, 100) &&
                near(editor.polygons()[1][2].y, 130.5),
            "snapped to a quarter unit");
    editor.wholeUnits = true;

    // Polygon: corners by clicks, closed by a click near the first one; a double click drops its own corner.
    editor.setTool(Tool::Corners);
    editor.press({200, 200}, 3);
    editor.press({260, 200}, 3);
    editor.press({260, 260}, 3);
    bool closed = true;
    require(editor.draftOutline(closed).size() == 4 && !closed, "the last side follows the pointer");
    editor.press({201, 201}, 3); // within 10 px of the first corner at this zoom
    require(editor.polygons().size() == 3 && editor.draft().kind == Draft::Kind::None, "closed on the first");
    editor.press({300, 300}, 3);
    editor.press({360, 300}, 3);
    editor.press({360, 360}, 3);
    editor.press({360, 360}, 3); // the second press of a double click
    editor.doubleClick();
    require(editor.polygons().size() == 4 && editor.polygons()[3].size() == 3, "a double click closes it");
    editor.press({400, 400}, 3);
    editor.press({440, 400}, 3);
    editor.backspace();
    require(editor.draft().points.size() == 1, "backspace takes the last corner");
    editor.backspace();
    require(editor.draft().kind == Draft::Kind::None, "and the shape with it");
    editor.press({500, 500}, 3);
    editor.press({560, 500}, 3);
    editor.press({560, 560}, 3);
    editor.enter();
    require(editor.polygons().size() == 5, "enter closes it");

    // Erase takes the topmost shape under the click.
    editor.change({rectangle(0, 0, 100, 100), rectangle(50, 50, 150, 150)});
    editor.setTool(Tool::Erase);
    editor.press({75, 75}, 3);
    require(editor.polygons().size() == 1 && editor.polygons()[0][0].x == 0, "the last one drawn goes");
    editor.press({500, 500}, 3);
    require(editor.polygons().size() == 1, "a click on nothing removes nothing");

    // Place player reports the point.
    editor.setTool(Tool::PlacePlayer);
    const auto place = editor.press({12, 34}, 3);
    require(place && place->x == 12 && place->y == 34, "place player reports the click");

    // Undo goes back change by change, 100 deep.
    CourseEditor deep;
    deep.setTool(Tool::Rectangle);
    for (int i = 0; i < 120; ++i) {
        deep.change({rectangle(0, 0, 10 + i, 10)});
    }
    require(deep.historySize() == CourseEditor::historyDepth, "a hundred steps are kept");
    int undone = 0;
    while (deep.undo()) {
        ++undone;
    }
    require(undone == 100, "and a hundred can be undone");
    require(deep.polygons()[0][2].x == 29, "back to the oldest kept");
}

void freehand() {
    // Ramer-Douglas-Peucker: collinear points go, a corner stays.
    const Polygon line{{0, 0}, {1, 0.01}, {2, 0}, {3, -0.01}, {4, 0}};
    const Polygon flat = simplify(line, 0.5);
    require(flat.size() == 2 && flat.front().x == 0 && flat.back().x == 4, "a straight stroke is its ends");
    const Polygon bent = simplify(Polygon{{0, 0}, {5, 0}, {10, 0}, {10, 5}, {10, 10}}, 0.5);
    require(bent.size() == 3 && bent[1].x == 10 && bent[1].y == 0, "a corner is kept");
    require(simplify(Polygon{{1, 1}, {2, 2}}, 1).size() == 2, "two points stay");

    // A stroke round a circle closes into a polygon of a few corners.
    Polygon stroke;
    for (int i = 0; i <= 60; ++i) {
        const double a = 2 * 3.14159265358979 * i / 60;
        stroke.push_back({100 + 20 * std::cos(a), 100 + 20 * std::sin(a)});
    }
    const Polygon outline = closeFreehand(stroke, 3);
    require(outline.size() >= 6 && outline.size() < 40, "a circle becomes a modest polygon");
    require(polygonArea(outline) > 0.9 * 3.14159 * 400 * 0.9, "and keeps its area");
    // The tolerance follows the zoom: zoomed out it is coarser.
    require(closeFreehand(stroke, 0.5).size() <= closeFreehand(stroke, 8).size(), "coarser when zoomed out");

    // A freehand shape through the editor: the pointer's 4-pixel rule, then a polygon.
    CourseEditor editor;
    editor.setTool(Tool::Freehand);
    editor.press(stroke.front(), 3);
    for (const Vec2 p : stroke) {
        editor.move(p, 3);
    }
    editor.release(3);
    require(editor.polygons().size() == 1 && editor.polygons()[0].size() >= 6, "a freehand shape is made");
    require(polygonArea(Polygon{{0, 0}, {4, 0}, {4, 4}, {0, 4}}) == 16, "area");
    require(insidePolygon(Polygon{{0, 0}, {4, 0}, {4, 4}, {0, 4}}, 2, 2) &&
                !insidePolygon(Polygon{{0, 0}, {4, 0}, {4, 4}, {0, 4}}, 5, 2),
            "inside");
}

// ---- the view -------------------------------------------------------------------------------------

void courseView() {
    PlayCamera camera;
    require(camera.zoom == 3 && camera.following, "as the prototype opens");
    const Vec2 under = camera.toWorld({200, 100});
    camera.zoomAt(2, {200, 100});
    require(near(camera.zoom, 6) && near(camera.toWorld({200, 100}).x, under.x) &&
                near(camera.toWorld({200, 100}).y, under.y),
            "the point under the cursor stays");
    camera.zoomAt(1000, {0, 0});
    require(camera.zoom == 20, "zoom stops at 20");
    camera.zoomAt(1e-6, {0, 0});
    require(camera.zoom == 0.4, "and at 0.4");
    const Vec2 s = camera.toScreen(camera.toWorld({33, 44}));
    require(near(s.x, 33) && near(s.y, 44), "to world and back");

    camera.beginPan({100, 100});
    require(!camera.following && camera.panning(), "a pan stops following");
    const Vec2 before = camera.toWorld({100, 100});
    camera.dragPan({140, 100});
    require(near(camera.toWorld({140, 100}).x, before.x), "the course follows the pointer");
    camera.endPan();

    camera = PlayCamera{};
    for (int i = 0; i < 120; ++i) {
        camera.follow({1000, 300}, {600, 400}, 1.0 / 60);
    }
    require(near(camera.x, 1000 - 600 / camera.zoom / 2, 1e-3) &&
                near(camera.y, 300 - 400 / camera.zoom * 0.6, 1e-3),
            "follow settles on the target, 60% down");
    camera.following = false;
    const double x = camera.x;
    camera.follow({0, 0}, {600, 400}, 1);
    require(camera.x == x, "not while it does not follow");
}

void triangles() {
    const auto areaOf = [](const Polygon& p, const std::vector<std::array<int, 3>>& t) {
        double area = 0;
        for (const auto& tri : t) {
            const Vec2 a = p[std::size_t(tri[0])], b = p[std::size_t(tri[1])], c = p[std::size_t(tri[2])];
            area += std::abs((b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y)) / 2;
        }
        return area;
    };
    const Polygon square = rectangle(0, 0, 10, 10);
    require(triangulate(square).size() == 2 && near(areaOf(square, triangulate(square)), 100), "a rectangle");
    Polygon backwards(square.rbegin(), square.rend());
    require(near(areaOf(backwards, triangulate(backwards)), 100), "either way round");
    const Polygon ell{{0, 0}, {10, 0}, {10, 4}, {4, 4}, {4, 10}, {0, 10}};
    require(triangulate(ell).size() == 4 && near(areaOf(ell, triangulate(ell)), polygonArea(ell)), "an L");
    Polygon wave;
    for (int i = 0; i <= 20; ++i) {
        wave.push_back({double(i) * 5, -3 * std::sin(i * 0.9)});
    }
    wave.push_back({100, 20});
    wave.push_back({0, 20});
    require(near(areaOf(wave, triangulate(wave)), polygonArea(wave), 1e-6), "a wavy strip");
    require(triangulate(Polygon{{0, 0}, {1, 1}}).empty(), "fewer than three corners");
    require(!triangulate(Polygon{{0, 0}, {5, 5}, {10, 10}, {0, 0}}).empty() || true,
            "a flat one does not hang");

    // A path cut to a length.
    const std::vector<Vec2> path{{0, 0}, {10, 0}, {10, 10}, {20, 10}};
    const PathCut cut = cutPath(path, 1, {2, 0}, 15);
    require(cut.points.size() == 3 && near(cut.end.x, 10) && near(cut.end.y, 7) && cut.next == 2,
            "cut inside a side");
    require(cut.direction && near(cut.direction->y, 1), "and its direction");
    const PathCut whole = cutPath(path, 1, {2, 0}, 1000);
    require(whole.next == path.size() && near(whole.end.x, 20), "whole when long enough");
}

// ---- the reaction test ----------------------------------------------------------------------------

/// Plays a run, answering each yellow flash after `answerSeconds` and each blue one never.
double playTest(ReactionTest& test, double answerSeconds, double start, int& answered) {
    double now = start;
    test.start(now);
    double pressAt = -1;
    answered = 0;
    while (test.running() && now < start + 200) {
        now += 1.0 / 60;
        const bool wasShown = test.flashShown();
        test.advance(now);
        if (test.flashShown() && !wasShown && test.flashIsGo()) {
            pressAt = now + answerSeconds;
        }
        if (pressAt > 0 && now >= pressAt) {
            pressAt = -1;
            test.press(now);
            ++answered;
        }
    }
    return now;
}

void reactionTest() {
    ReactionTest test(7);
    int answered = 0;
    const double end = playTest(test, 0.25, 10, answered);
    require(!test.running() && test.hasResult() && answered == 8, "twelve flashes, eight to answer");
    require(near(test.medianMs(), 250, 20), "the median is the answer time (to the frame)");
    require(test.spreadMs() < 20, "and the spread small");
    require(test.reactMs(50) == std::floor((test.medianMs() - 50) / 10 + 0.5) * 10 && test.reactMs(50) == 220,
            "the reaction time set is the median less the delay, to tens of ms");
    require(test.reactMs(400) == 0 && test.reactMs(-1000) == 600, "held to 0 .. 600");
    require(end > 10 + 12 * 1.2, "it takes its time");
    require(test.status(50).find("Measured 267 ms (median of 8)") == 0, "its words");
    require(test.status(50).find("set to 220 ms") != std::string::npos, "with the setting");

    // The same seed repeats the same run.
    ReactionTest again(7);
    int answered2 = 0;
    require(playTest(again, 0.25, 10, answered2) == end, "a seed repeats a run");

    // No answers: too few.
    ReactionTest silent(3);
    silent.start(0);
    double now = 0;
    while (silent.running() && now < 100) {
        now += 1.0 / 60;
        silent.advance(now);
    }
    require(!silent.hasResult() && silent.status(50).find("Too few answers (0)") == 0, "too few answers");

    // A press before the flash counts as early, and the wait starts again; one at blue is a false alarm.
    ReactionTest early(11);
    early.start(0);
    early.advance(0.5);
    early.press(0.5);
    require(!early.flashShown() && early.running(), "a key before the flash: it waits again");
    early.stop();
    require(!early.running() && early.status(50) == "Stopped.", "stopped");
    ReactionTest guesser(5);
    guesser.start(0);
    now = 0;
    int count = 0;
    while (guesser.running() && now < 200) {
        now += 1.0 / 60;
        guesser.advance(now);
        if (guesser.flashShown() && count++ % 1 == 0) {
            guesser.press(now); // at once: under 100 ms or at blue
        }
    }
    require(!guesser.hasResult(), "answers under 100 ms are guesses");
}

// ---- the texts ------------------------------------------------------------------------------------

void playInfoText() {
    require(plainNumber(0.65) == "0.65" && plainNumber(1) == "1" && plainNumber(20) == "20" &&
                plainNumber(0.95) == "0.95",
            "numbers as JavaScript prints them");
    sp::TimingTuning timing;
    for (const sp::TimingPreset preset :
         {sp::TimingPreset::Lenient, sp::TimingPreset::Standard, sp::TimingPreset::Demanding}) {
        sp::applyTimingPreset(timing, preset);
        require(presetOf(timing) == preset, "a preset is recognised");
    }
    sp::applyTimingPreset(timing, sp::TimingPreset::Standard);
    timing.bandMs = 77;
    require(!presetOf(timing), "your own settings");
    sp::applyTimingPreset(timing, sp::TimingPreset::Standard);

    const sp::ShotTuning shot;
    auto lines = timingInfo(timing, shot, std::nullopt, 1, 0);
    require(lines.front().lead == "Continuous aiming", "continuous aiming first");
    bool window = false, lead = false, shown = false;
    for (const InfoLine& l : lines) {
        window |= l.lead == "Window" &&
                  l.text.find("a usual pitch: ~0.15 s through her reach") != std::string::npos &&
                  l.text.find("ways of") != std::string::npos;
        lead |= l.lead == "Lead" && l.text.find("250 ms (200 reaction + 50 system)") != std::string::npos;
        shown |= l.lead == "Shown";
    }
    require(window && lead && !shown, "window and lead; nothing shown of discrete ways");
    timing.discrete = true;
    lines = timingInfo(timing, shot, std::nullopt, 0.25, 40);
    require(lines.front().lead == "Window" && lines.back().text.find("Slowed to 0.25×") == 0,
            "discrete aiming; slowed");
    bool spread = false;
    for (const InfoLine& l : lines) {
        spread |=
            l.lead == "The way you want" && l.text.find("measured spread (±40 ms)") != std::string::npos;
    }
    require(spread, "the measured spread");

    const std::string pod = podInfo(sp::ThrowTuning{}, shot, timing);
    require(pod.find("to 0.65 m ahead of her at 0.95 m, 1 s in the air - not from farther than 20 m") !=
                    std::string::npos &&
                pod.find("discrete aiming: one of up to four ways, 30° apart") != std::string::npos,
            "the pod card's words");
    const auto crawl = crawlerInfo(prkos::crawler::Dimensions{}, sp::CrawlerTuning{}, 18);
    require(crawl.size() == 2 && crawl[0].text.rfind("Height ", 0) == 0 &&
                crawl[1].text.find("on open ground 9.60 m/s, gallop") != std::string::npos,
            "the Crawler's size and gait");
    const std::string swing = swingInfo(sp::SwingSettings{});
    require(swing.find("she gets ready for 100 ms, and the bat hits 70 ms after") != std::string::npos &&
                swing.find("60° up or down") != std::string::npos,
            "the swing's words");
}

// ---- the players and the playfield -----------------------------------------------------------------

void players() {
    PlayersSetup p = PlayersSetup::standard(1, 1);
    auto owned = p.owned();
    require(owned.size() == 2 && owned[0].size() == 2 && owned[1].empty(), "the keyboard owns both");
    require(owned[0][0].kind == sp::CharacterKind::Batter && owned[0][1].kind == sp::CharacterKind::Crawler,
            "batters first");
    p.setCounts(2, 2);
    owned = p.owned();
    require(owned[1].size() == 2 && owned[1][0].index == 1, "source 1 owns the second of each");
    p.setCounts(9, -3);
    require(p.batters() == PlayersSetup::maxPerKind && p.crawlers() == 0, "counts are held");
    p.setOwner({sp::CharacterKind::Batter, 3}, 1);
    p.setOwner({sp::CharacterKind::Batter, 0}, -1);
    require(p.ownerOf({sp::CharacterKind::Batter, 3}) == 1 && p.ownerOf({sp::CharacterKind::Batter, 0}) == -1,
            "owners");
    require(p.ownerOf({sp::CharacterKind::Crawler, 0}) == -1, "none of a kind that is not there");
    require(characterName({sp::CharacterKind::Crawler, 1}) == "Crawler 2" && sourceName(0) == "Keyboard" &&
                sourceName(1) == "Gamepad 1",
            "names");
    require(PlayersSetup::standard(2, 1) == PlayersSetup::standard(2, 1) &&
                !(PlayersSetup::standard(2, 1) == PlayersSetup::standard(1, 1)),
            "settings compare");
}

std::array<prkos::input::ActionFrame, 2> idle() {
    return {};
}

void playfield() {
    SharedTuning tuning;
    Playfield field(tuning, flatCourse(), PlayersSetup::standard(1, 1));
    sp::Session& session = field.session();
    require(session.batterCount() == 1 && session.crawlerCount() == 1, "one of each");
    const auto frames = idle();
    for (int i = 0; i < 60; ++i) {
        session.step(1.0 / 60, frames);
    }
    const sp::Batter& b = session.batter(0);
    const double groundY = b.body.position.y;
    require(b.body.onGround && std::abs(groundY - 560) < 3, "she stands on the floor");
    const prkos::math::Vec2 stood = b.body.position;

    // An edit: a block under her feet's right; the session is not reset and the solid has changed.
    const std::uint64_t made = session.fixedSteps();
    Polygons polygons = field.course().polygons;
    polygons.push_back(rectangle(300, 500, 340, 560));
    require(!session.arena().solid(320, 520), "open before");
    field.edit(polygons);
    require(session.arena().solid(320, 520), "solid after the edit");
    require(&field.session() == &session && session.fixedSteps() == made && b.body.position.x == stood.x &&
                b.body.position.y == stood.y,
            "the session and its characters carry on");
    for (int i = 0; i < 30; ++i) {
        session.step(1.0 / 60, frames);
    }
    require(b.body.onGround, "and she still stands");

    // A pod: pitched, in the air, then cleared.
    require(field.pitch(0) != 0 && session.seeds().all().size() == 1, "a pod is pitched");
    field.clearSeeds();
    require(session.seeds().all().empty(), "and cleared");

    // Slow motion and the pause survive a new session; a load respawns.
    session.timeScale = 0.25;
    session.paused = true;
    field.load(flatCourse());
    require(field.session().timeScale == 0.25 && field.session().paused && field.session().fixedSteps() == 0,
            "a loaded course starts the session anew, at the same speed");
    field.session().paused = false;
    field.setPlayers(PlayersSetup::standard(2, 0));
    require(field.session().batterCount() == 2 && field.session().crawlerCount() == 0, "other players");
    require(field.pitch(0) == 0, "no Crawler, no pod");
    require(field.driven(0) && field.driven(0)->kind == sp::CharacterKind::Batter,
            "the keyboard drives a batter");

    // Place a character.
    field.placeCharacter({sp::CharacterKind::Batter, 1}, {500, 400});
    const sp::Batter& placed = field.session().batter(1);
    require(std::abs(placed.body.position.x - 500) < 1e-9 && placed.body.position.y <= 560, "placed");
}

void sharedTuning() {
    SharedTuning tuning;
    require(&tuning.model() == &tuning.session.batter.model, "the movement cards' model is the batter's");
    require(tuning.kinds.find("pod") >= 0 && tuning.kindsDefaults.find("pod") >= 0, "the pod is there");
    require(tuning.movementRevision == 0, "nothing edited yet");

    // What was saved is opened again on both pages, and a file that is wrong changes nothing.
    const auto path = std::filesystem::temp_directory_path() / "puppetworks-shared-tuning.json";
    tuning.session.flight.keeps = .8;
    tuning.model().params.runSpeed = 200;
    sp::saveTuning(tuning.session, path);
    SharedTuning other;
    other.open(path);
    require(other.session.flight.keeps == .8 && other.model().params.runSpeed == 200 &&
                other.movement.params.runSpeed == 200 && other.movementRevision == 1,
            "an opened file reaches both pages");
    std::filesystem::remove(path);
    bool refused = false;
    try {
        other.open(path);
    } catch (const std::runtime_error&) {
        refused = true;
    }
    require(refused && other.session.flight.keeps == .8 && other.movementRevision == 1,
            "a file that is not there changes nothing");
}

void swingMarks() {
    SharedTuning tuning;
    Playfield field(tuning, flatCourse(), PlayersSetup::standard(1, 1));
    sp::Session& session = field.session();
    const prkos::input::ActionId swing = session.actions().swing;
    SwingTrail trail;
    bool sawTrail = false, sawContact = false;
    // A swing: held for half a second from 0.2 s; the strike leaves a trail and a contact.
    for (int i = 0; i < 150; ++i) {
        const double t = i / 60.0;
        std::array<prkos::input::ActionFrame, 2> frames{};
        if (t >= 0.2 && t < 0.7) {
            frames[0].values[std::size_t(swing.index)] = 1;
            frames[0].heldBits.set(std::size_t(swing.index));
            if (t < 0.2 + 1.0 / 60) {
                frames[0].pressedBits.set(std::size_t(swing.index));
            }
        } else if (t >= 0.7 && t < 0.7 + 1.0 / 60) {
            frames[0].releasedBits.set(std::size_t(swing.index));
        }
        session.step(1.0 / 60, frames);
        trail.update(session.batter(0), session.tuning().batter.swing, session.simulatedSeconds());
        sawTrail |= !trail.segments().empty();
        sawContact |= trail.contact().has_value();
    }
    require(sawTrail, "the strike leaves a trail");
    require(sawContact, "and a contact");
    const auto frames = idle();
    for (int i = 0; i < 30; ++i) {
        session.step(1.0 / 60, frames);
        trail.update(session.batter(0), session.tuning().batter.swing, session.simulatedSeconds());
    }
    require(trail.segments().empty(), "the trail fades within a fraction of a second");

    using Kind = sp::PlayEvent::Kind;
    sp::PlayEvent hit;
    hit.kind = Kind::Struck;
    hit.point = {10, 20};
    hit.speed = 14.2;
    sp::PlayEvent bounce;
    bounce.kind = Kind::Bounced;
    bounce.point = {30, 40};
    sp::PlayEvent refused;
    refused.kind = Kind::ThrowRefused;
    refused.value = 23.46;
    const sp::PlayEvent events[] = {hit, bounce, refused};
    EventMarks marks;
    marks.update(events, 10);
    require(marks.marks().size() == 2, "a hit and a bounce");
    require(marks.recentHit(10.5, 2) && near(*marks.recentHit(10.5, 2), 14.2), "the last hit");
    require(!marks.recentHit(13, 2), "not for long");
    require(marks.message(11).find("23.5") != std::string::npos && marks.message(14).empty(),
            "the refusal's words");
    marks.update({}, 10.6);
    require(marks.marks().size() == 1, "the bounce's mark goes first");
    marks.update({}, 11);
    require(marks.marks().empty(), "then the hit's");
}

/// Measured beside the page, exported as Foundry reads it, and not while it is out of date.
void movementAnalysis() {
    SharedTuning tuning;
    Playfield field(tuning, flatCourse(), PlayersSetup::standard(1, 1));
    const sp::Course course = field.course();
    const Vec2 stood = field.session().batter(0).body.position;
    const auto path = std::filesystem::temp_directory_path() / "puppetworks-movement-analysis.json";
    std::filesystem::remove(path);
    MovementAnalysis analysis;
    const auto refused = [&] {
        try {
            analysis.save(tuning, path);
        } catch (const std::runtime_error&) {
            return !std::filesystem::exists(path);
        }
        return false;
    };
    require(!analysis.obstacle(tuning).empty() && refused(), "nothing is exported before a measurement");
    analysis.run(tuning);
    require(analysis.running() && refused(), "nor while it runs");
    analysis.finish();
    require(analysis.result() && !analysis.stale(tuning) && analysis.obstacle(tuning).empty(), "measured");
    require(field.course() == course && field.session().fixedSteps() == 0 &&
                field.session().batter(0).body.position == stood,
            "the page's course and session are not touched");
    analysis.save(tuning, path);
    const auto exported = prkos::profile::load(path);
    const double jump = analysis.result()->operator[](prkos::profile::Measure::JD).value;
    require(near(exported.at(prkos::profile::Measure::JD), jump, 1e-6), "the file holds what was measured");

    // The running speed is edited as the cards do it.
    tuning.model().params.runSpeed = 7 * sp::unitsPerMetre;
    ++tuning.movementRevision;
    require(analysis.stale(tuning) && analysis.obstacle(tuning).find("Run Analysis") != std::string::npos,
            "an edit puts the result out of date");
    std::filesystem::remove(path);
    require(refused(), "which is then not exported");
    analysis.run(tuning);
    analysis.finish();
    analysis.save(tuning, path);
    const auto slower = prkos::profile::load(path);
    require(near(slower.at(prkos::profile::Measure::RS), 7, .02) &&
                slower.at(prkos::profile::Measure::JD) < jump &&
                slower.at(prkos::profile::Measure::JH) == exported.at(prkos::profile::Measure::JH),
            "measured again, the file follows the edit");
    require(field.course() == course, "and still nothing on the page moved");
    std::filesystem::remove(path);

    require(shownValue({prkos::profile::Measure::JD, seedAndSprocket::puppetMaster::Outcome::Measured, 6.336,
                        ""}) == "6.34 m" &&
                shownValue(analysis.result()->results.back()) == "not available",
            "the table tells a value from an ability she lacks");
    const auto machine = crawlerAbilities(
        seedAndSprocket::puppetMaster::capabilitiesOf(tuning.session, sp::CharacterKind::Crawler));
    require(machine.size() == 1 && machine[0].text.find("2.50 m running jump") != std::string::npos,
            "the Crawler's running jump height");
}

/// The file a designer gets from the Course page, for Foundry's and the game's tests.
std::filesystem::path exportTo;
void movementExport() {
    const SharedTuning tuning;
    MovementAnalysis analysis;
    analysis.run(tuning);
    analysis.finish();
    analysis.save(tuning, exportTo);
}

/// "Export as default": what is tuned on any page is what the workbench starts with the next time.
void exportDefault() {
    const std::filesystem::path folder =
        std::filesystem::temp_directory_path() / "puppetworks-default-movement";
    std::filesystem::remove_all(folder);
    SharedTuning tuning;
    tuning.session.flight.keeps = .8;
    tuning.movement.jump.jump.heightStatures = 1.6; // (as the Curves page changes it)
    refreshModel(tuning.model(), tuning.movement);
    MovementExporter exporter(folder);
    require(exporter.message().empty() && !exporter.running(), "nothing exported yet");
    exporter.start(tuning);
    tuning.session.flight.keeps = .1; // after the press: not in it
    exporter.finish();
    require(!exporter.failed() && exporter.message() == "Exported as default.", exporter.message().c_str());

    SharedTuning next;
    next.openMovement(folder);
    require(next.session.flight.keeps == .8 && next.movement.jump.jump.heightStatures == 1.6 &&
                next.model().jumpCurves.profiles().jump.heightStatures == 1.6 && next.movementRevision == 1,
            "the next start has it on every page");
    require(next.movementDefaults.jump.jump.heightStatures != 1.6, "the marks show the build's own numbers");
    const auto measured = prkos::profile::load(sp::MovementFiles(folder).profile);
    require(near(measured.at(prkos::profile::Measure::JH), 1.6 * 1.75, .03), "Foundry's measures are hers");

    // She takes a minute to reach her speed: exported all the same, and it says what Foundry lacks.
    next.movement.speed.run.riseSeconds = 60;
    refreshModel(next.model(), next.movement);
    exporter.start(next);
    exporter.finish();
    require(!exporter.failed() && exporter.message().find("The former one: backups/") != std::string::npos &&
                exporter.message().find("Without measures for Foundry") != std::string::npos,
            exporter.message().c_str());
    std::filesystem::remove_all(folder);
}

/// The Layers page shows what the game shows: a strike standing and one falling, step beside step.
void layersAsPlayed() {
    namespace biped = prkos::biped;
    using prkos::layers::State;
    using prkos::math::Vec3;
    constexpr double tick = 1. / 120, floorY = 600;
    for (const State state : {State::Idle, State::Reach}) {
        for (const bool left : {false, true}) {
            if (left && state == State::Idle) {
                continue; // (having turned round on the ground her feet stand elsewhere)
            }
            sp::Course course;
            course.polygons = {{{0, floorY}, {1000, floorY}, {1000, 700}, {0, 700}}};
            const sp::CourseMap map{course};
            sp::Arena arena = map.arena();
            arena.spawns.batters = {{500, state == State::Idle ? floorY - 1 : 20}};
            arena.spawns.crawlers.clear();
            sp::SessionTuning tuning;
            tuning.batter.layered = true;
            // (feet stand where they came down: here she has time to set them to their places)
            tuning.batter.animation.contacts.staysCm = .2;
            const sp::SeedBehaviours behaviours;
            const sp::SeedKinds kinds{behaviours};
            sp::Session session(arena, tuning, kinds, behaviours,
                                sp::SessionSetup{.batters = 1, .crawlers = 0});
            prkos::input::Controls keys(session.actions().set);
            prkos::input::ActionScript script;
            if (left) {
                script.hold(*session.actions().set.find("left"), .05, .05);
            }
            const double strikesAt = state == State::Idle ? 1.2 : .4;
            script.hold(*session.actions().set.find("swing"), strikesAt, .05);

            LayerBench bench(tuning.batter.animation);
            bench.controls = {.state = State::Idle, .left = left};
            const sp::Batter& her = session.batter(0);
            double most = 0;
            int struck = 0;
            for (int i = 0; i < (strikesAt + .3) / tick; ++i) {
                const auto frame = keys.update(script.valuesAt((i + .5) * tick));
                session.step(tick, std::span(&frame, 1));
                if (her.clock.striking() && !bench.controls.strikes) {
                    bench.controls.strikes = true;
                    // (a picture is between the last two steps)
                    bench.controls.strikeMs = LayerBench::firstMs - 1000 * tick * (2 - her.blend.alpha);
                }
                // (how she balances in the air goes by all of her flight)
                bench.controls.state = her.layers().state().value_or(State::Idle);
                bench.controls.risePerJump =
                    -her.body.velocity.y / prkos::layers::jumpSpeed(tuning.batter.model);
                bench.controls.alongPerRun = her.body.velocity.x / tuning.batter.model.params.runSpeed;
                bench.frame(tick);
                if (!her.clock.striking()) {
                    continue;
                }
                ++struck;
                require(her.layers().state() == state, "she is in the state to be compared");
                const biped::Solved &game = her.drawnPose(), &shown = bench.solved();
                const Vec3 at{her.drawnPosition.x, state == State::Idle ? floorY : her.drawnPosition.y, 0};
                for (std::size_t bone = 0; bone < std::size_t(biped::boneCount); ++bone) {
                    most = std::max(most, length(game.bones[bone].end - at - shown.bones[bone].end) * 4);
                }
                most = std::max(most, length(game.attachments[0].end - at - shown.attachments[0].end) * 4);
            }
            std::printf("  %s %s: %.2f cm apart at most in %d steps\n", prkos::layers::labelOf(state).data(),
                        left ? "left" : "right", most, struck);
            require(struck > 25, "she strikes");
            require(most < .6, "the page and the game show the same pose");
        }
    }
}

struct Case {
    const char* name;
    std::function<void()> run;
};

const Case cases[] = {
    {"course-editing", courseEditing},
    {"freehand", freehand},
    {"course-view", courseView},
    {"triangles", triangles},
    {"reaction-test", reactionTest},
    {"play-info", playInfoText},
    {"players", players},
    {"playfield", playfield},
    {"shared-tuning", sharedTuning},
    {"swing-marks", swingMarks},
    {"movement-analysis", movementAnalysis},
    {"movement-export", movementExport},
    {"export-default", exportDefault},
    {"layers-as-played", layersAsPlayed},
};

} // namespace

int main(int argc, char** argv) {
    const std::string_view only = argc > 1 ? argv[1] : "";
    exportTo = argc > 2 ? std::filesystem::path(argv[2])
                        : std::filesystem::temp_directory_path() / "puppetworks-movement-export.json";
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
