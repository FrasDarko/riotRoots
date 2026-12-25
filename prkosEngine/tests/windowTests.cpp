// Windows in the rear walls of buildings as pure geometry (prkos/procgen/buildings/windows.hpp): a mosaic's
// frames fit together with the gap that was asked for and never touch, a panorama's ribs hang together and
// shade as one smooth surface, clerestories open only where nothing lies behind, vents stay blind, and all of
// them keep clear of decks and supports. The same input gives the same windows, whatever was drawn first, and
// a change casts only the windows it reaches. Roof windows (Room::windows, kind Roof) open the drawn roof
// only, where nothing lies over it, and leave what is solid alone.
#include "prkos/procgen/buildings/buildings.hpp"
#include "prkos/procgen/buildings/extrusion.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <map>
#include <string>
#include <tuple>

namespace {
using prkos::Bounds;
using prkos::Id;
using prkos::Ring;
using prkos::WorldPoint;
using namespace prkos::buildings;
int failures = 0;
void expect(bool ok, const std::string& what) {
    if (!ok) {
        std::printf("FAILED: %s\n", what.c_str());
        ++failures;
    }
}
double area(const Ring& ring) {
    double sum = 0;
    for (size_t k = 0; k < ring.size(); ++k) {
        const auto a = ring[k], b = ring[(k + 1) % ring.size()];
        sum += a.x * b.y - b.x * a.y;
    }
    return sum / 2;
}
double edgeDistance(const Ring& ring, WorldPoint p) {
    double best = std::numeric_limits<double>::infinity();
    for (size_t k = 0; k < ring.size(); ++k) {
        const auto a = ring[k], b = ring[(k + 1) % ring.size()];
        const double ex = b.x - a.x, ey = b.y - a.y;
        const double t =
            std::clamp(((p.x - a.x) * ex + (p.y - a.y) * ey) / std::max(ex * ex + ey * ey, 1e-12), 0., 1.);
        best = std::min(best, std::hypot(p.x - a.x - ex * t, p.y - a.y - ey * t));
    }
    return best;
}
bool inside(const Ring& ring, WorldPoint p) {
    bool in = false;
    for (size_t k = 0, last = ring.size() - 1; k < ring.size(); last = k++) {
        const auto a = ring[last], b = ring[k];
        if ((a.y > p.y) != (b.y > p.y) && p.x < a.x + (p.y - a.y) / (b.y - a.y) * (b.x - a.x)) {
            in = !in;
        }
    }
    return in;
}
Bounds boxOf(const Ring& ring) {
    Bounds b{1e300, -1e300, 1e300, -1e300};
    for (const auto p : ring) {
        b = {std::min(b.left, p.x), std::max(b.right, p.x), std::min(b.top, p.y), std::max(b.bottom, p.y)};
    }
    return b;
}
/// How large a disc an opening holds, to 2 cm.
double discIn(const Ring& ring) {
    const auto b = boxOf(ring);
    double best = 0;
    for (double y = b.top; y < b.bottom; y += .02) {
        for (double x = b.left; x < b.right; x += .02) {
            if (inside(ring, {x, y})) {
                best = std::max(best, edgeDistance(ring, {x, y}));
            }
        }
    }
    return best;
}
std::vector<Building> cast(const Room& room, const Surroundings& around = {}) {
    return generate(std::span{&room, 1}, Style{}, {}, {}, {}, {}, around);
}
Room roomWith(const Bounds& bounds, WindowKind kind, std::uint32_t seed) {
    Room room{u"room", bounds};
    room.windows.push_back(windowOf(kind, bounds));
    room.windows.back().seed = seed;
    return room;
}
/// What holds for the frames of any window: whole, the right way round, as wide as asked for, inside the
/// rectangle and the room, and `gapM` apart.
void soundFrames(const CastWindow& cast, const Window& window, const std::string& name) {
    const auto& b = window.bounds;
    bool round = true, within = true, wide = true, open = true, apart = true;
    for (size_t i = 0; i < cast.frames.size(); ++i) {
        const auto& frame = cast.frames[i];
        round = round && area(frame.outer) > 0 && area(frame.mouth) > 0 && !frame.panes.empty();
        for (const auto p : frame.outer) {
            within =
                within && p.x > b.left + .2 && p.x < b.right - .2 && p.y > b.top + .2 && p.y < b.bottom - .2;
        }
        for (const auto p : frame.mouth) {
            // In a sharp corner the opening is rounder than the frame.
            const double w = edgeDistance(frame.outer, p) - window.frameM;
            wide = wide && inside(frame.outer, p) && w > -.02 && w < .07;
        }
        for (const auto& pane : frame.panes) {
            round = round && area(pane.ring) > 0 && pane.rimM.size() == pane.ring.size();
            for (size_t k = 0; k < pane.ring.size(); ++k) {
                open = open && inside(frame.mouth, pane.ring[k]) && pane.rimM[k] > 0 &&
                       pane.rimM[k] <= cast.thicknessM / 2 + 1e-6;
            }
        }
        for (size_t j = 0; j < i; ++j) {
            for (const auto p : cast.frames[j].outer) {
                apart = apart && !inside(frame.outer, p) && edgeDistance(frame.outer, p) > window.gapM - .03;
            }
        }
    }
    expect(round, name + ": every ring has its inside on the right");
    expect(within, name + ": the frames keep off the walls and stay in the rectangle");
    expect(wide, name + ": a frame is as wide as asked for all the way round");
    expect(open, name + ": the edges curve back inside the frames, no further than half the wall");
    expect(apart, name + ": frames keep their gap and never touch");
}

void mosaic() {
    for (const auto& [bounds, least] : {std::pair{Bounds{0, 24, -9, 0}, size_t(20)},
                                        {Bounds{0, 6, -24, 0}, size_t(14)},
                                        {Bounds{0, 4, -3, 0}, size_t(1)}}) {
        for (const std::uint32_t seed : {1u, 2u, 9u}) {
            const auto room = roomWith(bounds, WindowKind::Mosaic, seed);
            const auto built = cast(room);
            const auto& window = built.at(0).windows.at(0);
            const std::string name =
                "mosaic " + std::to_string(int(bounds.right)) + " m wide, seed " + std::to_string(seed);
            expect(window.frames.size() >= least && window.ribs.empty() && !window.blind && window.key != 0,
                   name + ": many openings, no ribs");
            soundFrames(window, room.windows[0], name);
            double smallest = 1e300, largest = 0;
            bool usable = true, single = true;
            for (const auto& frame : window.frames) {
                single =
                    single && frame.panes.size() == 1 && frame.panes[0].ring.size() == frame.mouth.size();
                const double a = area(frame.panes[0].ring);
                smallest = std::min(smallest, a);
                largest = std::max(largest, a);
                usable = usable && discIn(frame.panes[0].ring) > .1;
            }
            expect(single && usable, name + ": each frame has one opening, none a slit");
            expect(least < 10 || largest > 2.5 * smallest, name + ": large cells and small ones");
        }
    }
    // One mosaic runs on over the whole height of a tower: no gap between its frames larger than a cell.
    const auto tower = roomWith({0, 6, -24, 0}, WindowKind::Mosaic, 4);
    const auto built = cast(tower);
    std::vector<std::pair<double, double>> spans;
    for (const auto& frame : built[0].windows[0].frames) {
        const auto b = boxOf(frame.outer);
        spans.push_back({b.top, b.bottom});
    }
    std::ranges::sort(spans);
    double reached = spans.front().first;
    bool continuous = reached < -21.5;
    for (const auto& [top, bottom] : spans) {
        continuous = continuous && top < reached + .4;
        reached = std::max(reached, bottom);
    }
    expect(continuous && reached > -2, "a tower's mosaic runs from its vault to its floor");

    // The settings do what they say.
    auto room = roomWith({0, 20, -9, 0}, WindowKind::Mosaic, 3);
    const auto count = [&] { return cast(room)[0].windows[0].frames.size(); };
    room.windows[0].cells = 8;
    const auto few = count();
    room.windows[0].cells = 40;
    const auto many = count();
    expect(few >= 6 && few <= 8 && many > 25 && many <= 40, "the cell count is aimed for");
    room.windows[0].gapM = .4;
    soundFrames(cast(room)[0].windows[0], room.windows[0], "a wide gap");
    room.windows[0].organic = 2;
    room.windows[0].variety = 1.5;
    soundFrames(cast(room)[0].windows[0], room.windows[0], "the loosest mosaic");
}

/// The ceramic inside a panorama's mouth hangs together with its frame, every place of it.
bool hangsTogether(const WindowFrame& frame) {
    constexpr double cell = .03;
    const auto b = boxOf(frame.mouth);
    const int nx = int((b.right - b.left) / cell) + 3, ny = int((b.bottom - b.top) / cell) + 3;
    std::vector<char> solid(size_t(nx) * size_t(ny), 0);
    std::vector<int> front;
    for (int j = 0; j < ny; ++j) {
        for (int i = 0; i < nx; ++i) {
            const WorldPoint p{b.left + (i - 1) * cell, b.top + (j - 1) * cell};
            const bool mouth = inside(frame.mouth, p);
            const bool open =
                std::ranges::any_of(frame.panes, [&](const auto& pane) { return inside(pane.ring, p); });
            solid[size_t(j * nx + i)] = open ? 0 : mouth ? 1 : 2;
            if (!mouth) {
                front.push_back(j * nx + i);
            }
        }
    }
    while (!front.empty()) {
        const int k = front.back();
        front.pop_back();
        for (const int next : {k - 1, k + 1, k - nx, k + nx}) {
            if (next >= 0 && next < nx * ny && solid[size_t(next)] == 1) {
                solid[size_t(next)] = 2;
                front.push_back(next);
            }
        }
    }
    return std::ranges::find(solid, 1) == solid.end();
}

void panoramas() {
    const Bounds hall{0, 14, -7, 0};
    for (const auto kind : {WindowKind::Honeycomb, WindowKind::BranchNetwork, WindowKind::LongSpan}) {
        for (const std::uint32_t seed : {1u, 5u, 12u}) {
            const auto room = roomWith(hall, kind, seed);
            const auto built = cast(room);
            const auto& window = built.at(0).windows.at(0);
            const std::string name =
                "panorama " + std::to_string(int(kind)) + ", seed " + std::to_string(seed);
            expect(window.frames.size() == 1 && !window.ribs.empty() && window.ribs.size() % 3 == 0,
                   name + ": one opening with ribs");
            if (window.frames.size() != 1) {
                continue;
            }
            soundFrames(window, room.windows[0], name);
            const auto& frame = window.frames[0];
            expect(frame.panes.size() >= (kind == WindowKind::LongSpan ? 3u : 4u) && frame.panes.size() <= 9,
                   name + ": the ribs divide it into a few openings");
            expect(hangsTogether(frame), name + ": no rib floats free of the frame");
            bool wide = true, alone = true;
            for (size_t i = 0; i < frame.panes.size(); ++i) {
                wide = wide && discIn(frame.panes[i].ring) > .12;
                for (size_t j = 0; j < i; ++j) {
                    for (const auto p : frame.panes[j].ring) {
                        alone = alone && !inside(frame.panes[i].ring, p) &&
                                edgeDistance(frame.panes[i].ring, p) > .45 * room.windows[0].ribM;
                    }
                }
            }
            expect(wide && alone, name + ": no opening is a slit, no rib thinner than a branch");
            // One smooth surface: a place has one depth and one normal, and neighbours turn gently.
            std::map<std::pair<float, float>, SurfaceVertex> seen;
            bool one = true, upright = true, deep = true;
            double steepest = 0;
            for (size_t t = 0; t < window.ribs.size(); t += 3) {
                for (size_t c = 0; c < 3; ++c) {
                    const auto& v = window.ribs[t + c];
                    const auto [known, fresh] = seen.try_emplace({v.x, v.y}, v);
                    one = one && (fresh || known->second == v);
                    const auto& n = v.normal;
                    upright =
                        upright && n[2] >= 0 && std::abs(n[0] * n[0] + n[1] * n[1] + n[2] * n[2] - 1) < 1e-3;
                    deep = deep && v.depth >= window.faceM - 1e-4 &&
                           v.depth <= window.faceM + window.thicknessM / 2 + 1e-4;
                    const auto& w = window.ribs[t + (c + 1) % 3];
                    if (n[2] > .6 && w.normal[2] > .6) { // off the rims, where an edge may turn away fast
                        steepest = std::max(
                            steepest, std::acos(std::clamp(double(n[0] * w.normal[0] + n[1] * w.normal[1] +
                                                                  n[2] * w.normal[2]),
                                                           -1., 1.)));
                    }
                }
            }
            expect(one && upright, name + ": one surface with one normal at every place");
            expect(deep, name + ": the ribs lie in the thickness of the wall");
            expect(steepest < 1, name + ": its normals turn without a step");
            if (kind == WindowKind::LongSpan) {
                double widest = 0;
                for (const auto& pane : frame.panes) {
                    const auto b = boxOf(pane.ring);
                    widest = std::max(widest, b.right - b.left);
                }
                expect(widest > .55 * (hall.right - hall.left), name + ": the middle stays free");
            }
        }
    }
    // Too small for ribs, it is still a whole window; a plain one never has any.
    const auto small = cast(roomWith({0, 2.6, -2.6, 0}, WindowKind::Honeycomb, 1));
    expect(small[0].windows[0].frames.size() <= 1, "a small panorama");
    const auto plain = cast(roomWith({0, 6, -4, 0}, WindowKind::Plain, 1));
    expect(plain[0].windows[0].frames.size() == 1 && plain[0].windows[0].ribs.empty() &&
               plain[0].windows[0].frames[0].panes.size() == 1,
           "a plain window is one opening");
}

// A slope from the left: below the line from (0, -7) to (20, 1) lies rock.
bool slope(WorldPoint p) {
    return p.y > -7 + .4 * p.x;
}
void exposed() {
    const Bounds hall{0, 20, -8, 0};
    auto room = roomWith(hall, WindowKind::Clerestory, 3);
    Surroundings around;
    around.rock = slope;
    const auto built = cast(room, around);
    const auto& window = built.at(0).windows.at(0);
    expect(window.frames.size() >= 3 && window.limited, "a half-buried room has a band of openings");
    bool clear = true, high = true, shallow = true;
    for (const auto& frame : window.frames) {
        for (const auto p : frame.outer) {
            clear = clear && !slope(p);
            high = high && p.y < -4;
        }
        const auto b = boxOf(frame.panes[0].ring);
        shallow = shallow && b.bottom - b.top > .25 && b.bottom - b.top < 1.1;
    }
    expect(clear, "only where no rock lies behind");
    expect(high && shallow, "under the ceiling, and low");
    soundFrames(window, room.windows[0], "clerestory");
    expect(room.windows[0].bounds == hall, "the rectangle stays as drawn");

    around.rock = [](WorldPoint) { return true; };
    for (const auto kind : {WindowKind::Clerestory, WindowKind::Mosaic, WindowKind::Honeycomb,
                            WindowKind::LongSpan, WindowKind::Plain}) {
        room.windows[0].kind = kind;
        const auto buried = cast(room, around);
        expect(buried[0].windows.size() == 1 && buried[0].windows[0].frames.empty() &&
                   buried[0].windows[0].area.empty() && buried[0].windows[0].limited,
               "no window goes into the rock");
    }
    // Free in the plane, but rock close behind the wall: a window would look into it.
    around.rock = nullptr;
    around.rockBehind = [](WorldPoint p, double from, double to) { return p.x < 10 && from < 5 && to > 4; };
    room.windows[0] = windowOf(WindowKind::Mosaic, hall);
    const auto cave = cast(room, around);
    expect(!cave[0].windows[0].frames.empty(), "in front of a cave's mouth there are windows");
    for (const auto& frame : cave[0].windows[0].frames) {
        expect(boxOf(frame.outer).left > 10, "none before its back");
    }
}

void vents() {
    Surroundings around;
    around.rock = [](WorldPoint) { return true; };
    Tunnel tunnel{u"bore", {{{0, 0}}, {{12, 0}}, {{20, 5}}}};
    tunnel.windows.push_back(windowOf(WindowKind::Vent, {1, 11, -3, 0}));
    for (const std::uint32_t seed : {1u, 2u, 3u, 4u, 5u, 6u}) {
        tunnel.windows[0].seed = seed;
        const auto built = generate({}, Style{}, {}, {}, std::span{&tunnel, 1}, {}, around);
        const auto& window = built.at(0).windows.at(0);
        expect(window.owner == u"bore" && window.blind && window.thicknessM >= .08 && window.thicknessM <= .2,
               "a vent is a shallow recess, in the rock too");
        expect(window.frames.size() >= 2 && window.frames.size() <= 5, "in a small group");
        bool small = true;
        for (const auto& frame : window.frames) {
            const auto b = boxOf(frame.outer);
            small = small && b.right - b.left < 1.6 && b.bottom - b.top < 1.1;
        }
        expect(small, "each of them small");
        soundFrames(window, tunnel.windows[0], "vents");
    }
}

// A hall with a deck on a column in front of its mosaic.
struct Furnished {
    Room hall = roomWith({0, 26, -13, 0}, WindowKind::Mosaic, 6);
    Platform deck{u"deck", {{.4, -7}, {15, -7}}};
    Furnished() {
        deck.supports = SupportMode::Indoors;
        deck.inherit = false;
        deck.ribM = .7;
    }
    std::vector<Building> cast(bool withDeck = true, const Surroundings& around = {}) const {
        return generate(std::span{&hall, 1}, Style{}, {}, {}, {},
                        withDeck ? std::span{&deck, 1} : std::span<const Platform>{}, around);
    }
};
void aroundSupports() {
    Furnished scene;
    const auto built = scene.cast();
    const Support* column = nullptr;
    for (const auto& support : built.at(0).supports) {
        column = support.platform == u"deck" ? &support : column;
    }
    expect(column, "the deck stands on a column in the hall");
    const auto bare = scene.cast(false);
    const auto &window = built[0].windows.at(0), &free = bare[0].windows.at(0);
    expect(window.limited && window.frames.size() > 12 && window.frames != free.frames,
           "the mosaic is another one with the deck and its column there");
    soundFrames(window, scene.hall.windows[0], "a mosaic round a column");
    bool clear = true;
    for (const auto& frame : window.frames) {
        for (const auto p : frame.outer) {
            // The slab itself: 7 m over the floor, from the wall to 15 m.
            clear = clear && !(p.x < 15 && p.y > -7.1 && p.y < -6.4);
        }
    }
    expect(clear, "no frame lies behind the deck");
    if (column) {
        // Where the column is thick enough to touch the wall, nothing opens.
        double widest = 0;
        WorldPoint root{};
        for (const auto& ring : column->outline) {
            const auto b = boxOf(ring);
            for (double y = b.top; y < b.bottom; y += .1) {
                for (double x = b.left; x < b.right; x += .1) {
                    const double d = inside(ring, {x, y}) ? edgeDistance(ring, {x, y}) : 0;
                    if (d > widest) {
                        widest = d;
                        root = {x, y};
                    }
                }
            }
        }
        expect(
            std::ranges::none_of(window.frames, [&](const WindowFrame& f) { return inside(f.outer, root); }),
            "no frame lies behind the column's thickest place");
    }
    // The windows never move a support.
    auto plainHall = scene;
    plainHall.hall.windows.clear();
    expect(plainHall.cast()[0].supports == built[0].supports, "a window leaves the supports as they are");
    // By default a room stays free of supports.
    scene.deck.supports = SupportMode::Auto;
    const auto usual = scene.cast();
    expect(std::ranges::none_of(usual[0].supports, [](const Support& s) { return s.platform == u"deck"; }),
           "without being asked for no column stands in a room");
}

void repeatable() {
    Room low = roomWith({0, 12, -6, 0}, WindowKind::Mosaic, 2);
    low.id = u"low";
    Room high = roomWith({0, 12, -12, -6}, WindowKind::Honeycomb, 2);
    high.id = u"high";
    Room apart = roomWith({30, 42, -6, 0}, WindowKind::BranchNetwork, 2);
    apart.id = u"apart";
    const std::vector rooms{low, high, apart}, turned{apart, high, low};
    const auto windowsOf = [](const std::vector<Building>& built) {
        std::map<Id, CastWindow> found;
        for (const auto& building : built) {
            for (const auto& window : building.windows) {
                found[window.owner] = window;
            }
        }
        return found;
    };
    const auto first = generate(rooms, Style{});
    expect(first == generate(rooms, Style{}), "the same rooms, the same windows");
    expect(windowsOf(first) == windowsOf(generate(turned, Style{})), "whichever was drawn first");
    Surroundings around;
    around.previous = first;
    expect(generate(rooms, Style{}, {}, {}, {}, {}, around) == first,
           "windows taken over from the last cast are those cast afresh");
    // What is built out of a window's reach leaves it the same one; what comes into it does not.
    Room hall = roomWith({30, 60, -12, 0}, WindowKind::Plain, 1);
    hall.id = u"hall";
    hall.windows[0].bounds = {38, 44, -7, -4};
    const auto keyOf = [&](const std::vector<Room>& all) {
        return windowsOf(generate(all, Style{})).at(u"hall").key;
    };
    const auto key = keyOf({hall});
    auto longer = hall;
    longer.bounds.right += 6;
    expect(key != 0 && keyOf({low, longer}) == key, "a wall moved far from a window leaves its key");
    auto lower = hall;
    lower.bounds.top = -7.3;
    expect(keyOf({lower}) != key, "a ceiling that comes near it changes it");
    around.draft = true;
    expect(windowsOf(generate(rooms, Style{}, {}, {}, {}, {}, around)) == windowsOf(first),
           "an editor's draft shows the windows as they will be");
    // A change elsewhere leaves a window alone: it is taken over, not cast again. What is taken over is told
    // by marking what was kept.
    auto marked = first;
    for (auto& building : marked) {
        for (auto& window : building.windows) {
            window.roundM = 99;
        }
    }
    around = {};
    around.previous = marked;
    auto changed = rooms;
    changed[0].windows[0].seed = 8;
    const auto after = windowsOf(generate(changed, Style{}, {}, {}, {}, {}, around));
    expect(after.at(u"low").roundM < 1 && after.at(u"high").roundM == 99 && after.at(u"apart").roundM == 99,
           "only the window that changed is cast again");
    expect(after.at(u"low").frames != windowsOf(first).at(u"low").frames, "another seed, another mosaic");
    for (const auto kind :
         {WindowKind::Plain, WindowKind::Mosaic, WindowKind::Honeycomb, WindowKind::BranchNetwork,
          WindowKind::LongSpan, WindowKind::Clerestory, WindowKind::Vent, WindowKind::Roof}) {
        expect(windowOf(kind, {0, 4, -3, 0}).valid() && windowOf(kind, {0, 4, -3, 0}).kind == kind,
               "every kind starts with values of its own inside the ranges");
    }
    Window wrong = windowOf(WindowKind::Mosaic, {0, 4, -3, 0});
    wrong.gapM = .6f;
    wrong.ribM = .08f;
    expect(wrong.valid(), "the ends of a slider's range are values a window takes");
    wrong.gapM = 2;
    expect(!wrong.valid() && !windowOf(WindowKind::Mosaic, {4, 4, -3, 0}).valid(),
           "a value outside its range, or a rectangle without width, is none");
    // Two windows of one wall keep clear of each other.
    Room two = roomWith({0, 20, -8, 0}, WindowKind::Plain, 1);
    two.windows[0].bounds = {6, 14, -7, -1};
    two.windows.push_back(windowOf(WindowKind::Mosaic, two.bounds));
    const auto both = cast(two);
    bool clear = both[0].windows[0].frames.size() == 1 && both[0].windows[1].frames.size() > 5;
    for (const auto& frame : both[0].windows[1].frames) {
        for (const auto p : frame.outer) {
            clear = clear && !inside(both[0].windows[0].frames[0].outer, p);
        }
    }
    expect(clear, "a mosaic goes round the window before it");
}

/// Whether the last triangle drawn over a place is of the rear wall or a window, and how deep it lies there.
struct Seen {
    Face face{};
    float clean{}, depth{};
};
std::optional<Seen> seenAt(const Mesh& mesh, double x, double y) {
    std::optional<Seen> seen;
    for (size_t t = 0; t + 2 < mesh.vertices.size(); t += 3) {
        const auto &a = mesh.vertices[t], &b = mesh.vertices[t + 1], &c = mesh.vertices[t + 2];
        const auto side = [&](const MeshVertex& p, const MeshVertex& q) {
            return (double(q.x) - p.x) * (y - p.y) - (double(q.y) - p.y) * (x - p.x);
        };
        const double d0 = side(a, b), d1 = side(b, c), d2 = side(c, a);
        if ((d0 >= 0 && d1 >= 0 && d2 >= 0) || (d0 <= 0 && d1 <= 0 && d2 <= 0)) {
            seen = Seen{a.face, a.clean, (a.depth + b.depth + c.depth) / 3};
        }
    }
    return seen;
}
void drawn() {
    const prkos::Perspective view;
    Room hall = roomWith({0, 14, -7, 0}, WindowKind::Mosaic, 2);
    hall.windows[0].bounds = {0, 7, -7, 0};
    hall.windows.push_back(windowOf(WindowKind::Honeycomb, {7, 14, -7, 0}));
    Room vented = roomWith({30, 38, -5, 0}, WindowKind::Vent, 2);
    vented.id = u"vented";
    const std::vector rooms{hall, vented};
    const Style style;
    const auto built = generate(rooms, style);
    const auto mesh = extrude(built, style, view);
    bool whole = true, grooved = false, inRange = true;
    for (size_t t = 0; t + 2 < mesh.vertices.size(); t += 3) {
        const auto* v = &mesh.vertices[t];
        whole = whole && v[0].clean == v[1].clean && v[1].clean == v[2].clean;
        for (int c = 0; c < 3; ++c) {
            inRange = inRange && v[c].groove >= 0 && v[c].groove <= 1 && (v[c].clean == 0 || v[c].clean == 1);
            grooved = grooved || v[c].groove > 0;
            inRange = inRange && !(v[c].clean > 0 && v[c].groove > 0);
        }
    }
    expect(whole && inRange, "a triangle is clean ceramic or plain wall; the groove lies in the wall");
    expect(grooved, "a groove runs round the frames");
    for (const auto& building : built) {
        for (const auto& window : building.windows) {
            const double lift = view.rise * window.faceM - prkos::walkFrontM;
            for (const auto& frame : window.frames) {
                for (const auto& pane : frame.panes) {
                    // Deep inside the opening, past the sill as it is seen.
                    const auto b = boxOf(pane.ring);
                    WorldPoint middle{};
                    double best = 0;
                    for (double y = b.top; y < b.bottom; y += .05) {
                        for (double x = b.left; x < b.right; x += .05) {
                            const double d = inside(pane.ring, {x, y}) ? edgeDistance(pane.ring, {x, y}) : 0;
                            if (d > best) {
                                best = d;
                                middle = {x, y};
                            }
                        }
                    }
                    const auto seen = seenAt(mesh, middle.x, middle.y - lift - .25 * best);
                    if (window.blind) {
                        expect(seen && seen->clean == 1 && seen->depth > window.faceM + .05,
                               "a vent shows its bottom, further back than the wall");
                    } else if (best > .3) {
                        expect(!seen, "through a window nothing of the building shows");
                    }
                }
                // The face of the frame, halfway across it.
                const auto p = frame.outer[0], q = *std::ranges::min_element(frame.mouth, {}, [&](auto m) {
                                                   return std::hypot(m.x - p.x, m.y - p.y);
                                               });
                const auto seen = seenAt(mesh, (p.x + q.x) / 2, (p.y + q.y) / 2 - lift);
                expect(seen && seen->clean == 1 && std::abs(seen->depth - window.faceM) < 1e-3,
                       "a frame is clean ceramic in the wall's face");
            }
        }
    }
}

/// The roof window of a building; none where nothing was cast for it.
const CastWindow* roofOf(const Building& building) {
    for (const auto& window : building.windows) {
        if (!window.bays.empty()) {
            return &window;
        }
    }
    return nullptr;
}
bool glassAt(const std::vector<Building>& built, double x) {
    for (const auto& building : built) {
        for (const auto& window : building.windows) {
            for (const auto& bay : window.bays) {
                if (x > bay.top.front().x && x < bay.top.back().x) {
                    return true;
                }
            }
        }
    }
    return false;
}
/// How many metres of glass lie between two places.
double glassBetween(const std::vector<Building>& built, double from, double to) {
    double sum = 0;
    for (double x = from + .005; x < to; x += .01) {
        sum += glassAt(built, x) ? .01 : 0;
    }
    return sum;
}
void roofs() {
    const Style style;
    Room house = roomWith({0, 12, -6, 0}, WindowKind::Roof, 3);
    Room closed = house;
    closed.windows.clear();
    const auto built = cast(house);
    const auto* window = roofOf(built[0]);
    expect(window && window->bays.size() > 3 && window->bars.size() >= 3,
           "a free roof is glass between ribs");
    if (!window) {
        return;
    }
    expect(built == cast(house), "the same roof window from the same input");
    expect(built[0].section == cast(closed)[0].section, "a roof window leaves what is solid as it was");
    const auto& bays = window->bays;
    const double rib = house.windows[0].ribM;
    bool apart = true, whole = true;
    for (size_t k = 0; k < bays.size(); ++k) {
        const auto& bay = bays[k];
        whole = whole && bay.top.size() >= 2 && bay.ceiling.size() >= 2 &&
                bay.top.front().x == bay.ceiling.front().x && bay.top.back().x == bay.ceiling.back().x &&
                bay.top.back().x - bay.top.front().x > .45;
        for (size_t i = 0; i + 1 < bay.top.size(); ++i) {
            whole = whole && bay.top[i].x < bay.top[i + 1].x;
        }
        for (const auto p : bay.top) {
            whole = whole && p.y < bay.ceiling.front().y;
        }
        apart = apart && (k == 0 || std::abs(bay.top.front().x - bays[k - 1].top.back().x - rib) < 1e-6);
    }
    expect(whole, "a bay runs left to right through the whole roof");
    expect(apart, "a rib of the width asked for lies between two bays");
    auto three = house;
    three.windows[0].cells = 3;
    expect(roofOf(cast(three)[0])->bays.size() == 3, "as many bays as were asked for");
    auto left = house;
    left.windows[0].bounds = {2, 6, -6, -5};
    const auto part = cast(left);
    expect(glassBetween(part, 2, 6) > 2.5 && glassBetween(part, -1, 2) == 0 && glassBetween(part, 6, 13) == 0,
           "a roof window reaches as far as its rectangle does");

    // Only roof that nothing stands on or lies over is glass.
    Room above{u"above", {0, 5, -10, -6}};
    const std::vector stacked{house, above};
    const auto stack = generate(stacked, style);
    expect(glassBetween(stack, 0, 5) == 0 && glassBetween(stack, 5, 12) > 3,
           "no glass in the floor of the room above");
    Surroundings hill;
    hill.rock = [](WorldPoint p) { return p.x < 6 && p.y < -5; };
    const auto under = cast(house, hill);
    expect(glassBetween(under, 0, 6) == 0 && glassBetween(under, 6, 12) > 3, "no glass under the rock");
    Surroundings buried;
    buried.rock = [](WorldPoint) { return true; };
    const auto deep = cast(house, buried);
    expect(!roofOf(deep[0]) && deep[0].windows.size() == 1 && deep[0].windows[0].limited,
           "a room in the rock has no roof window, and the editor is told");
    Platform deck{u"deck", {{4, -6.6}, {8, -6.6}}};
    const auto covered = generate(std::span{&house, 1}, style, {}, {}, {}, {&deck, 1});
    expect(glassBetween(covered, 4, 8) == 0 && glassBetween(covered, 0, 4) > 1.5 &&
               glassBetween(covered, 8, 12) > 1.5,
           "no glass under a slab that lies on the roof");
    Room twice = house;
    twice.windows.push_back(twice.windows[0]);
    twice.windows[1].bounds.right = 20;
    size_t cast2 = 0;
    for (const auto& w : cast(twice)[0].windows) {
        cast2 += !w.bays.empty();
    }
    expect(cast2 == 1, "a roof has one window at a place, the first");

    // What is drawn: the bays are open but for their bars, seen through and closed with glass.
    const prkos::Perspective view;
    const auto mesh = extrude(built, style, view);
    expect(extrude(cast(closed), style, view).glass.empty() && !mesh.glass.empty(),
           "glass is drawn where there is a roof window and nowhere else");
    const auto thin = std::ranges::count_if(mesh.vertices, &MeshVertex::thin);
    expect(thin > 0 &&
               std::ranges::none_of(mesh.vertices,
                                    [](const auto& v) { return v.thin && (v.clean != 1 || v.groove != 0); }),
           "the bars, and only clean ceramic, cast no shadow");
    bool open = true, ribs = true, glazed = true;
    Mesh glass;
    glass.vertices = mesh.glass;
    for (size_t k = 0; k < bays.size(); ++k) {
        const double x = (bays[k].top.front().x + bays[k].top.back().x) / 2;
        // Halfway through the roof at its front, under the first bar.
        const double y = std::ranges::min(bays[k].ceiling, {}, &WorldPoint::y).y - .12 + prkos::walkFrontM;
        const auto seen = seenAt(mesh, x, y);
        open = open && (!seen || seen->depth > .05);
        const auto pane = seenAt(glass, x, y);
        glazed = glazed && pane;
        if (k > 0) {
            const auto r = seenAt(mesh, bays[k].top.front().x - rib / 2, y);
            ribs = ribs && r && r->depth < .05;
        }
    }
    expect(open, "nothing of the roof's front is left in a bay");
    expect(ribs, "the ribs between the bays stand in front");
    expect(glazed, "every bay has its glass");
    bool finite = true;
    for (const auto* list : {&mesh.vertices, &mesh.glass}) {
        for (const auto& v : *list) {
            finite = finite && std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.depth);
        }
    }
    expect(finite && mesh.vertices.size() % 3 == 0 && mesh.glass.size() % 3 == 0, "whole triangles");
}
} // namespace

int main() {
    mosaic();
    panoramas();
    exposed();
    vents();
    aroundSupports();
    repeatable();
    drawn();
    roofs();
    if (failures) {
        std::printf("%d checks failed\n", failures);
        return 1;
    }
    std::printf("Windows: mosaics, panoramas, clerestories, vents and roof windows hold.\n");
    return 0;
}
