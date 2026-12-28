#include "windows.hpp"
#include "casting.hpp"
#include "prkos/core/localSeed.hpp"
#include "prkos/geometry/planeField.hpp"
#include "windowLayout.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <limits>
#include <numbers>
#include <optional>

namespace prkos::buildings {
bool Window::valid() const {
    // A slider's end is the float next to the bound, which may lie just past it.
    const auto in = [](double v, double low, double high) {
        return std::isfinite(v) && v >= low - 1e-6 && v <= high + 1e-6;
    };
    const auto& b = bounds;
    return std::isfinite(b.left) && std::isfinite(b.right) && std::isfinite(b.top) &&
           std::isfinite(b.bottom) && b.right > b.left && b.bottom > b.top && in(radiusM, 0, 10) &&
           std::size_t(kind) < windowKindCount && cells >= 0 && cells <= 80 && in(variety, 0, 1.5) &&
           in(organic, 0, 2) && in(gapM, .05, .6) && in(frameM, .05, .3) && in(ribM, .08, .5);
}
Window windowOf(WindowKind kind, const Bounds& bounds, bool roof) {
    Window window;
    window.bounds = bounds;
    window.kind = kind;
    if (isPanorama(kind) || kind == WindowKind::Plain) {
        window.frameM = .15;
    } else if (kind == WindowKind::Vent) {
        window.radiusM = .14;
        window.variety = .7;
        window.gapM = .12;
        window.frameM = .08;
    } else {
        window.radiusM = .35;
        window.variety = kind == WindowKind::Clerestory ? .6 : 1.;
    }
    if (roof) { // a shallow band: everything finer
        window.roof = true;
        window.radiusM = std::min(window.radiusM, .35);
        window.frameM = .08;
        window.ribM = .14;
        window.gapM = .12;
    }
    return window;
}
} // namespace prkos::buildings

namespace prkos::buildings::detail {
namespace {
using geometry::contoursOf;
using geometry::distanceField;
using geometry::evenly;
using geometry::Fill;
using geometry::gridOver;
using geometry::PlaneGrid;
using geometry::ringArea;
using geometry::thinned;
/// The wall's free part is found on a grid this fine, coarser on a window of more nodes than `mostNodes`;
/// the rock behind it is asked for this many times as coarsely.
constexpr double areaCellM = .06, gridMarginM = .2;
constexpr double mostNodes = 60'000;
constexpr int rockStride = 2;
/// A window keeps this far from where its outside is taken.
constexpr double exposedMarginM = .12;
/// ... and this far from the sides of its room.
constexpr double besideM = .25;
/// Smaller free places are nothing.
constexpr double leastAreaM2 = .08;
/// The free area's distances are exact this far from its edge.
constexpr double areaBandM = 2;
/// How much less a place is wanted that a support hides, and one close to the edge of what is free.
constexpr double hiddenCost = .6, crowdedCost = .2, crowdedM = 1;
/// How far round a support that is known.
constexpr double hiddenBandM = .5;
/// Openings and frames are found on a grid this fine. Their outlines are taken at steps this long, short
/// enough for a gentle bend to stay one, and then lose the points that lie this close to the line between the
/// rest.
constexpr double openingCellM = .04, outlineStepM = .025, outlineOffM = .001;
/// An opening is at least this wide, or it is not cut.
constexpr double narrowestM = .35, narrowestVentM = .1;
/// The groove round a frame, and its largest share of the gap to the next.
constexpr double grooveM = .025, grooveShare = .28;
/// How far the edge of an opening curves back: a small one and a panorama; its share of the wall's thickness
/// and of the rounding of the opening's corners.
constexpr double smallRoundM = .09, largeRoundM = .14, roundOfWall = .45, roundOfCorner = .75;
/// ... and at least this far.
constexpr double leastRoundM = .02;
/// What a window takes one cell for, of the area of its outline: a mosaic and a honeycomb.
constexpr double mosaicCellM2 = 2, honeycombCellM2 = 3.8;
constexpr int fewestHoneycombs = 4, mostHoneycombs = 7;
/// A clerestory: how high its openings are, how far below the highest free place it still follows the top, up
/// to which length it is one opening, and how long a cell is of a longer one; its cells are longer than high.
constexpr double clerestoryLeastM = .35, clerestoryMostM = .85, clerestoryDropM = 1.2,
                 clerestorySingleM = 2.8, clerestoryCellM = 1.6, clerestoryStretch = 1.9;
/// A group of vents: how long and how high a recess with its frame and gap is, and how deep.
constexpr double ventCellWideM = .84, ventCellHighM = .5, ventStretch = 1.8, ventDeepM = .14;
constexpr int fewestVents = 2, mostVents = 5;
/// A panorama is at least this wide and high inside its frame. A branch is this share of a main rib.
constexpr double panoramaLeastM = .9, branchShare = .6;
/// The same in a roof, laid out as a band about 1.7 m high; how long a cell of a honeycomb is there,
/// how much longer than high by that, and how far at least from its middle to its edge, by the band's.
constexpr double roofLeastM = .35, roofCellM = 2, roofCellStretch = 1.3, roofCellRoom = .7;
/// What an opening between branches holds at least: a disc of this radius, and this area; then in a roof.
constexpr double branchRoomM = .2, branchAreaM2 = .2, roofBranchRoomM = .12, roofBranchAreaM2 = .1;
/// The ribs' surface is solved on a grid this fine, at least a rib's width over this many cells.
constexpr double ribCellM = .032, cellsPerRib = 5.5;
/// How a rib lies in the wall: its half depth by its half width, and at most this share of the wall's
/// thickness; over how far from the frame it widens into it; how oval its section is.
constexpr double ribDepthShare = 1.15, ribDepthMost = .3, ribRootM = .3, ribPower = 2.5;
/// How often the ribs' thickness is averaged over five cells each way, so that it changes gently at a fork.
constexpr int thicknessPasses = 4;
/// How many arrangements a group of vents is tried in until all of them fit.
constexpr int ventTries = 6;

double smoothstep(double from, double to, double v) {
    const double t = std::clamp((v - from) / (to - from), 0., 1.);
    return t * t * (3 - 2 * t);
}
double mix(double a, double b, double t) {
    return a + (b - a) * t;
}
Bounds boundsOf(std::span<const Ring> rings) {
    Bounds b{1e300, -1e300, 1e300, -1e300};
    for (const auto& ring : rings) {
        for (const auto p : ring) {
            b = {std::min(b.left, p.x), std::max(b.right, p.x), std::min(b.top, p.y),
                 std::max(b.bottom, p.y)};
        }
    }
    return b;
}
/// The signed distance to a box with round corners.
double boxDistance(WorldPoint p, const Bounds& box, double radius) {
    const double wide = (box.right - box.left) / 2, high = (box.bottom - box.top) / 2;
    const double r = std::clamp(radius, 0., std::min(wide, high));
    const double x = std::abs(p.x - (box.left + box.right) / 2) - (wide - r),
                 y = std::abs(p.y - (box.top + box.bottom) / 2) - (high - r);
    return std::hypot(std::max(x, 0.), std::max(y, 0.)) + std::min(std::max(x, y), 0.) - r;
}

/// A shape moved `inset` metres inwards, its corners then rounded by `radius` without growing (what a disc of
/// that radius reaches inside it).
std::vector<Ring> rounded(std::span<const Ring> rings, const PlaneGrid& grid, double inset, double radius) {
    if (radius < grid.cell / 2) {
        return contoursOf(distanceField(rings, grid, inset + 2 * grid.cell), grid, -inset);
    }
    const auto core =
        contoursOf(distanceField(rings, grid, inset + radius + 2 * grid.cell), grid, -(inset + radius));
    return contoursOf(distanceField(core, grid, radius + 2 * grid.cell), grid, radius);
}
/// The shapes a field's negative side falls into, each one ring without holes, the largest first. One that
/// has a hole is cut through it from top to bottom.
std::vector<Ring> simpleParts(std::vector<float> field, const PlaneGrid& grid, double leastArea) {
    for (int tries = 0;; ++tries) {
        auto rings = contoursOf(field, grid, 0);
        std::vector<Bounds> holes;
        for (const auto& ring : rings) {
            if (const double area = ringArea(ring); area < -1e-3) {
                holes.push_back(boundsOf({&ring, 1}));
            }
        }
        if (holes.empty() || tries == 4) {
            std::erase_if(rings, [&](const Ring& ring) { return ringArea(ring) < leastArea; });
            std::ranges::stable_sort(rings, std::greater{}, ringArea);
            return rings;
        }
        for (size_t k = 0; k < field.size(); ++k) {
            const auto p = grid.point(k);
            for (const auto& hole : holes) {
                field[k] = std::max(field[k], float(std::min(p.x - hole.left, hole.right - p.x)));
            }
        }
    }
}
/// The radius of the largest disc in a ring, up to `most`.
double innerRadius(const Ring& ring, double most) {
    const auto box = boundsOf({&ring, 1});
    const double size = std::min(box.right - box.left, box.bottom - box.top);
    const auto grid = gridOver(box, std::max(size / 40, .01), .05);
    const auto field = distanceField({&ring, 1}, grid, most);
    return -*std::ranges::min_element(field);
}

/// A number that follows from all that is added to it.
struct Key {
    std::uint64_t value = 14695981039346656037ull;
    template <class Plain> void add(const Plain& v) {
        std::array<unsigned char, sizeof v> bytes;
        std::memcpy(bytes.data(), &v, sizeof v);
        for (const auto byte : bytes) {
            value = (value ^ byte) * 1099511628211ull;
        }
    }
    /// Of rings, only what is seen from inside a box: the edges that come into it, and how often the rings
    /// wind round it otherwise. Where a ring starts and which ring comes first does not matter: that changes
    /// with the order things were drawn in.
    /// @return Whether there is anything to see.
    bool add(std::span<const Ring> rings, const Bounds& box) {
        bool any = false;
        int winding = 0; // round the top left corner of the box
        std::uint64_t edges = 0;
        for (const auto& ring : rings) {
            for (size_t k = 0; k < ring.size(); ++k) {
                const auto a = ring[k], b = ring[(k + 1) % ring.size()];
                if ((a.y <= box.top) != (b.y <= box.top) &&
                    a.x + (box.top - a.y) * (b.x - a.x) / (b.y - a.y) > box.left) {
                    winding += a.y < b.y ? 1 : -1;
                }
                if (std::max(a.x, b.x) >= box.left && std::min(a.x, b.x) <= box.right &&
                    std::max(a.y, b.y) >= box.top && std::min(a.y, b.y) <= box.bottom) {
                    Key edge;
                    for (const double v : {a.x, a.y, b.x, b.y}) {
                        edge.add(v);
                    }
                    edges += edge.value;
                    any = true;
                }
            }
        }
        if (any || winding != 0) {
            add(edges);
            add(winding);
        }
        return any || winding != 0;
    }
};

/// Casts one window, step by step.
class Caster {
public:
    Caster(const Window& w, const WindowSite& s, CastWindow& to) : window(w), site(s), out(to) {}

    /// Lay the grid over the window's rectangle: false where that is off the wall.
    bool place() {
        onWall = window.bounds;
        const auto wall = boundsOf(site.wall);
        onWall = {std::max(onWall.left, wall.left), std::min(onWall.right, wall.right),
                  std::max(onWall.top, wall.top), std::min(onWall.bottom, wall.bottom)};
        if (!(onWall.right - onWall.left > .1) || !(onWall.bottom - onWall.top > .1)) {
            return false;
        }
        const double size = (onWall.right - onWall.left + .4) * (onWall.bottom - onWall.top + .4);
        grid = gridOver(onWall, std::max(areaCellM, std::sqrt(size / mostNodes)), gridMarginM);
        if (site.blocked && window.kind != WindowKind::Vent) {
            coarse = gridOver({grid.left, grid.left + (grid.nx - 1) * grid.cell, grid.top,
                               grid.top + (grid.ny - 1) * grid.cell},
                              rockStride * grid.cell, rockStride * grid.cell);
            for (size_t k = 0; k < coarse.count(); ++k) {
                rock.push_back(site.blocked(coarse.point(k)));
            }
        }
        return true;
    }
    /// Where a window can be (step 1): false where nothing is.
    bool area(std::span<const CastWindow> before) {
        const auto shape = distanceField(site.wall, grid, site.marginM + 2 * grid.cell, Fill::EvenOdd);
        std::vector<float> field(grid.count());
        for (size_t k = 0; k < field.size(); ++k) {
            const auto p = grid.point(k);
            field[k] = float(std::max(boxDistance(p, window.bounds, 0), shape[k] + site.marginM));
            if (site.within) {
                field[k] = std::max(field[k], float(boxDistance(p, *site.within, 0) + besideM));
            }
        }
        const size_t wanted = size_t(std::ranges::count_if(field, [](float f) { return f < 0; }));
        // The groove runs outside a frame, on the wall.
        const auto keepOut = [&](std::span<const Ring> rings, double margin) {
            const auto distance = distanceField(rings, grid, margin + 2 * grid.cell);
            for (size_t k = 0; k < field.size(); ++k) {
                field[k] = std::max(field[k], float(margin) - distance[k]);
            }
        };
        hidden.assign(grid.count(), 0.f);
        for (const auto& obstacle : site.obstacles) {
            if (obstacle.hard) {
                keepOut(obstacle.rings, obstacle.marginM);
                continue;
            }
            const auto distance = distanceField(obstacle.rings, grid, hiddenBandM);
            for (size_t k = 0; k < field.size(); ++k) {
                hidden[k] = std::max(hidden[k], float(1 - smoothstep(-.1, .3, distance[k])));
            }
        }
        for (const auto& other : before) {
            for (const auto& frame : other.frames) {
                keepOut({&frame.outer, 1}, gapToOther());
            }
        }
        if (!rock.empty()) {
            if (const auto taken = takenBehind(field); !taken.empty()) {
                keepOut(taken, exposedMarginM);
            }
        }
        const size_t left = size_t(std::ranges::count_if(field, [](float f) { return f < 0; }));
        out.limited = double(left) < .99 * double(wanted);
        out.area = contoursOf(field, grid, 0);
        std::erase_if(out.area, [](const Ring& ring) { return std::abs(ringArea(ring)) < leastAreaM2; });
        if (std::ranges::none_of(out.area, [](const Ring& ring) { return ringArea(ring) > 0; })) {
            out.area.clear();
            return false;
        }
        free = distanceField(out.area, grid, areaBandM);
        return true;
    }
    /// What the window follows from, as one number: its own values, the rock behind it and of everything else
    /// only what is near enough to change it. Costs far less than finding the free area, so that a window
    /// nothing has changed for is known at once.
    std::uint64_t key(std::span<const CastWindow> before) const {
        Key key;
        for (const double v : {window.bounds.left, window.bounds.right, window.bounds.top,
                               window.bounds.bottom, window.radiusM, window.variety, window.organic,
                               window.gapM, window.frameM, window.ribM, site.faceM, site.wallM, site.marginM,
                               grid.left, grid.top, grid.cell, double(grid.nx), double(grid.ny)}) {
            key.add(v);
        }
        key.add(std::uint32_t(window.kind));
        key.add(std::uint32_t(site.roof));
        key.add(window.cells);
        key.add(window.seed);
        // What is kept clear of by a margin changes nothing from further away than that.
        const auto near = [&](double margin) {
            return Bounds{onWall.left - margin, onWall.right + margin, onWall.top - margin,
                          onWall.bottom + margin};
        };
        if (site.within) {
            const auto seen = near(besideM);
            key.add(std::clamp(site.within->left, seen.left, seen.right));
            key.add(std::clamp(site.within->right, seen.left, seen.right));
            key.add(std::clamp(site.within->top, seen.top, seen.bottom));
            key.add(std::clamp(site.within->bottom, seen.top, seen.bottom));
        }
        key.add(site.wall, near(site.marginM));
        std::uint64_t obstacles = 0; // in any order
        for (const auto& obstacle : site.obstacles) {
            Key one;
            if (one.add(obstacle.rings, near(obstacle.hard ? obstacle.marginM : gridMarginM + hiddenBandM))) {
                one.add(obstacle.marginM);
                one.add(std::uint32_t(obstacle.hard));
                obstacles += one.value;
            }
        }
        key.add(obstacles);
        for (const auto& other : before) {
            for (const auto& frame : other.frames) {
                key.add({&frame.outer, 1}, near(gapToOther()));
            }
        }
        for (const bool taken : rock) {
            key.add(std::uint32_t(taken));
        }
        return key.value;
    }
    void cast() {
        const bool panorama = isPanorama(window.kind);
        out.grooveM = grooveM;
        if (!panorama && window.kind != WindowKind::Plain) {
            out.grooveM = std::min(grooveM, grooveShare * window.gapM);
        }
        switch (window.kind) {
        case WindowKind::Plain:
        case WindowKind::Honeycomb:
        case WindowKind::BranchNetwork:
        case WindowKind::LongSpan:
            panoramas();
            break;
        case WindowKind::Mosaic:
            mosaic();
            break;
        case WindowKind::Clerestory:
            clerestory();
            break;
        case WindowKind::Vent:
            vents();
            break;
        }
    }

private:
    /// Where nothing is free behind the wall, of the places still free by `field`.
    std::vector<Ring> takenBehind(std::span<const float> field) const {
        std::vector<float> taken(coarse.count(), 0.f);
        bool any = false;
        for (size_t k = 0; k < taken.size(); ++k) {
            const auto p = coarse.point(k);
            // Asked past the edge of what is free too, so that the edge of the rock itself is known there.
            if (rock[k] && grid.sample(field, p) < exposedMarginM + 2 * coarse.cell) {
                taken[k] = -1;
                any = true;
            }
        }
        return any ? contoursOf(taken, coarse, -.5) : std::vector<Ring>{};
    }
    /// How far it stays from the frames of another window.
    double gapToOther() const {
        return std::max(window.gapM, .2);
    }
    /// The places a layout is made on: every node inside a shape, with its distance to the shape's edge.
    LayoutField layoutField(std::span<const float> shape) const {
        LayoutField field;
        size_t inside = 0;
        for (const float d : shape) {
            inside += d < 0;
        }
        const int stride = std::max(1, int(std::ceil(std::sqrt(double(inside) / 9000))));
        field.nodeM2 = grid.cell * grid.cell * stride * stride;
        for (int j = 0; j < grid.ny; j += stride) {
            for (int i = 0; i < grid.nx; i += stride) {
                const size_t k = grid.at(i, j);
                if (shape[k] < 0) {
                    const double crowded = 1 - std::clamp(-double(free[k]) / crowdedM, 0., 1.);
                    const double ease = 1 - hiddenCost * hidden[k] - crowdedCost * crowded;
                    field.nodes.push_back({grid.point(k), -double(shape[k]), std::clamp(ease, 0., 1.)});
                }
            }
        }
        return field;
    }
    /// A smooth wave over the plane between -1 and 1, its crests about `length` apart.
    struct Wave {
        std::array<double, 4> x, y, phase;
        Wave(LayoutRandom& random, double length) {
            for (size_t k = 0; k < 4; ++k) {
                const double angle = 2 * std::numbers::pi * random.next();
                const double rate = 2 * std::numbers::pi / (length * mix(.75, 1.4, random.next()));
                x[k] = rate * std::cos(angle);
                y[k] = rate * std::sin(angle);
                phase[k] = 2 * std::numbers::pi * random.next();
            }
        }
        double at(WorldPoint p) const {
            double sum = 0;
            for (size_t k = 0; k < 4; ++k) {
                sum += std::sin(x[k] * p.x + y[k] * p.y + phase[k]);
            }
            return std::clamp(sum / 2.4, -1., 1.);
        }
    };
    /// The outline of a group of openings: the free area, drawn in here and there by a slow wave, and what
    /// large discs reach inside that. Smaller discs where large ones would leave too much of it out.
    std::vector<Ring> envelope(std::span<const float> shape, double largest) {
        const auto box = boundsOf(contoursOf(shape, grid, 0));
        const double narrow = std::min(box.right - box.left, box.bottom - box.top);
        const Wave wave(random, std::clamp(.8 * narrow, 1.5, 5.));
        const double depth = site.roof ? 0. : window.organic * std::min(.4, .09 * narrow); // a roof's is low
        std::vector<float> drawn(shape.begin(), shape.end());
        double all = 0;
        for (size_t k = 0; k < drawn.size(); ++k) {
            drawn[k] += float(out.grooveM + depth * (.5 + .5 * wave.at(grid.point(k))));
            all += drawn[k] < 0 ? grid.cell * grid.cell : 0.;
        }
        const auto rings = contoursOf(drawn, grid, 0);
        for (double radius = std::min(largest, .42 * narrow);; radius *= .7) {
            auto open = rounded(rings, grid, 0, radius);
            double area = 0;
            for (const auto& ring : open) {
                area += ringArea(ring);
            }
            if (area > .78 * all || radius < .3) {
                return open;
            }
        }
    }
    /// The frame in a shape given by a field, if an opening fits into it. `wide`: the frame's width.
    std::optional<WindowFrame> frameIn(std::vector<float> field, const PlaneGrid& local, double wide,
                                       double narrowest, double deepest) const {
        auto parts = simpleParts(std::move(field), local, .02);
        if (parts.empty()) {
            return std::nullopt;
        }
        const auto& shape = parts.front();
        const double inner = innerRadius(shape, 1);
        if (inner < wide + narrowest / 2 + leastRoundM) {
            return std::nullopt;
        }
        const double corners = std::min(window.radiusM, .85 * inner);
        auto outer = rounded({&shape, 1}, local, 0, corners);
        if (outer.empty()) {
            return std::nullopt;
        }
        WindowFrame frame;
        frame.outer =
            thinned(evenly(*std::ranges::max_element(outer, {}, ringArea), outlineStepM), outlineOffM);
        // The corners of the opening are round enough for its edge to curve back inside them.
        const double within = inner - wide;
        const double round = std::min({deepest, roundOfWall * out.thicknessM, within - narrowest / 2});
        const double corner = std::min(std::max(corners - wide, round / roundOfCorner), .9 * within);
        auto mouth = rounded({&frame.outer, 1}, local, wide, corner);
        if (mouth.empty()) {
            return std::nullopt;
        }
        frame.mouth =
            thinned(evenly(*std::ranges::max_element(mouth, {}, ringArea), outlineStepM), outlineOffM);
        frame.panes.push_back(straightIn(frame.mouth, round));
        return frame;
    }
    /// The opening `round` metres inside a mouth, point for point.
    static WindowPane straightIn(const Ring& mouth, double round) {
        WindowPane pane;
        const size_t n = mouth.size();
        for (size_t k = 0; k < n; ++k) {
            const auto along = unit(minus(mouth[(k + 1) % n], mouth[(k + n - 1) % n]));
            pane.ring.push_back(plus(mouth[k], times(downward(along), round))); // the opening on the right
            pane.rimM.push_back(float(round));
        }
        return pane;
    }
    /// A frame of its own in every cell of a shape.
    void frames(std::span<const Ring> outline, const Cells& cells, double wide, double narrowest,
                double deepest) {
        for (const auto& cell : cells) {
            auto box = boundsOf({&cell, 1});
            const auto whole = boundsOf(outline);
            box = {std::max(box.left, whole.left), std::min(box.right, whole.right),
                   std::max(box.top, whole.top), std::min(box.bottom, whole.bottom)};
            if (!(box.right > box.left) || !(box.bottom > box.top)) {
                continue;
            }
            const auto local = gridOver(box, narrowest < .2 ? openingCellM / 2 : openingCellM, .12);
            auto field = distanceField({&cell, 1}, local, window.gapM / 2 + .1);
            const auto inside = distanceField(outline, local, .1);
            for (size_t k = 0; k < field.size(); ++k) {
                field[k] = std::max(field[k] + float(window.gapM / 2), inside[k]);
            }
            if (auto frame = frameIn(std::move(field), local, wide, narrowest, deepest)) {
                out.roundM = std::max(out.roundM, double(frame->panes[0].rimM[0]));
                out.frames.push_back(std::move(*frame));
            }
        }
    }
    void mosaic() {
        const auto outline = envelope(free, 1.6);
        divided(outline, 1, mosaicCellM2, window.frameM, site.roof ? roofLeastM : narrowestM, smallRoundM);
    }
    /// Divide an outline among cells and frame each. `stretch`: how much longer than high the cells are.
    void divided(std::span<const Ring> outline, double stretch, double cellM2, double wide, double narrowest,
                 double deepest, int wanted = 0) {
        if (outline.empty()) {
            return;
        }
        const auto field = layoutField(distanceField(outline, grid, areaBandM));
        const double area = field.nodeM2 * double(field.nodes.size());
        CellSettings settings;
        settings.count = wanted > 0         ? wanted
                         : window.cells > 0 ? window.cells
                                            : std::max(1, int(std::lround(area / cellM2)));
        settings.variety = window.variety;
        settings.bend = window.organic;
        settings.stretch = stretch;
        settings.leastRadiusM = window.gapM / 2 + wide + narrowest / 2 + std::min(.05, .15 * narrowest);
        frames(outline, divide(field, settings, random), wide, narrowest, deepest);
    }
    void clerestory() {
        // The band: from the highest free place of every column down, as high as an opening and its frame.
        const double least = clerestoryLeastM + 2 * (window.frameM + leastRoundM + .05),
                     most = clerestoryMostM + 2 * (window.frameM + smallRoundM);
        std::vector<double> tops(size_t(grid.nx), std::numeric_limits<double>::infinity());
        double highest = std::numeric_limits<double>::infinity();
        for (int i = 0; i < grid.nx; ++i) {
            for (int j = 0, from = -1; j < grid.ny; ++j) {
                const bool inside = free[grid.at(i, j)] < 0;
                from = inside ? (from < 0 ? j : from) : -1;
                if (inside && (j - from) * grid.cell >= least) {
                    tops[size_t(i)] = grid.point(i, from).y;
                    break;
                }
            }
            highest = std::min(highest, tops[size_t(i)]);
        }
        if (!std::isfinite(highest)) {
            return;
        }
        const Wave wave(random, 4.5);
        std::vector<float> band(free.begin(), free.end());
        for (int i = 0; i < grid.nx; ++i) {
            const double top = tops[size_t(i)];
            const double varied =
                most * (1 - .16 * window.organic * (.5 + .5 * wave.at({grid.point(i, 0).x, 0})));
            for (int j = 0; j < grid.ny; ++j) {
                const double below =
                    top > highest + clerestoryDropM ? 1. : grid.point(i, j).y - top - std::max(varied, least);
                auto& f = band[grid.at(i, j)];
                f = std::max(f, float(below));
            }
        }
        const auto shape = distanceField(contoursOf(band, grid, 0), grid, areaBandM);
        auto drawn = shape;
        for (auto& f : drawn) {
            f += float(out.grooveM);
        }
        const auto parts = simpleParts(drawn, grid, .2);
        for (const auto& part : parts) {
            const auto outline = rounded({&part, 1}, grid, 0, .45 * least);
            for (const auto& ring : outline) {
                const auto box = boundsOf({&ring, 1});
                const double length = box.right - box.left;
                if (ringArea(ring) <= 0) {
                    continue;
                }
                const int count = window.cells > 0 ? window.cells
                                  : length <= clerestorySingleM
                                      ? 1
                                      : std::max(2, int(std::lround(length / clerestoryCellM)));
                divided({&ring, 1}, clerestoryStretch, 1, window.frameM, narrowestM * .8, smallRoundM, count);
            }
        }
    }
    void vents() {
        const int count =
            window.cells > 0 ? std::clamp(window.cells, fewestVents, mostVents) : 3 + int(2 * random.next());
        // One row where the wall is low, else a compact group.
        double deepest = 0;
        for (const float f : free) {
            deepest = std::max(deepest, -double(f));
        }
        const int rows = count > 2 && deepest > .9 * ventCellHighM ? 2 : 1;
        const double high = std::min(rows * ventCellHighM, std::max(2 * deepest, .01)),
                     wide = std::max(count * ventCellWideM * ventCellHighM / high, high + .2);
        // High on the wall and near the middle of the rectangle, where it fits.
        const auto box = boundsOf(out.area);
        double best = -std::numeric_limits<double>::infinity();
        WorldPoint centre{};
        for (size_t k = 0; k < free.size(); ++k) {
            if (free[k] >= 0) {
                continue;
            }
            const auto p = grid.point(k);
            double room = -free[k];
            for (const double side : {-1., 1.}) {
                room = std::min(room, -grid.sample(free, {p.x + side * (wide - high) / 2, p.y}));
            }
            const double score = 4 * std::min(room / (high / 2), 1.) - .6 * hidden[k] +
                                 .5 * (box.bottom - p.y) / (box.bottom - box.top) -
                                 .35 * std::abs(p.x - (box.left + box.right) / 2) / (box.right - box.left);
            if (score > best) {
                best = score;
                centre = p;
            }
        }
        std::vector<float> shape(free.size());
        const Bounds place{centre.x - wide / 2, centre.x + wide / 2, centre.y - high / 2,
                           centre.y + high / 2};
        for (size_t k = 0; k < shape.size(); ++k) {
            shape[k] =
                std::max(float(boxDistance(grid.point(k), place, .42 * high)), free[k] + float(out.grooveM));
        }
        const auto rings = simpleParts(shape, grid, .05);
        std::vector<WindowFrame> most;
        for (int tries = 0; tries < ventTries && !rings.empty() && most.size() < size_t(count); ++tries) {
            out.frames.clear();
            divided({&rings.front(), 1}, ventStretch, 1, window.frameM, narrowestVentM, .035, count);
            if (out.frames.size() > most.size()) {
                most = std::move(out.frames);
            }
        }
        out.frames = std::move(most);
    }

    /// A plain opening, or the panoramas: one in every place apart that is large enough.
    void panoramas() {
        const bool plain = window.kind == WindowKind::Plain;
        const auto box = boundsOf(out.area);
        const double narrow = std::min(box.right - box.left, box.bottom - box.top);
        // A rounded rectangle over what is free, a little out of true, inside what is free.
        const Wave across(random, 1.6 * narrow), down(random, 1.6 * narrow);
        const double bend = plain ? 0. : window.organic * std::min(.1, .025 * narrow);
        std::vector<float> shape(free.size());
        for (size_t k = 0; k < shape.size(); ++k) {
            const auto p = grid.point(k);
            const WorldPoint q{p.x + bend * across.at(p), p.y + bend * down.at(p)};
            shape[k] =
                float(std::max(boxDistance(q, box, window.radiusM) + bend, double(free[k]) + out.grooveM));
        }
        const double corner = std::min(window.radiusM, .35 * narrow);
        for (const auto& part : simpleParts(std::move(shape), grid, .3)) {
            for (const auto& ring : rounded({&part, 1}, grid, 0, corner)) {
                if (ringArea(ring) <= 0) {
                    continue;
                }
                const auto local = gridOver(boundsOf({&ring, 1}), std::max(openingCellM, narrow / 250), .12);
                auto frame = frameIn(distanceField({&ring, 1}, local, .5), local, window.frameM,
                                     site.roof ? roofLeastM
                                     : plain   ? narrowestM
                                               : panoramaLeastM,
                                     site.roof ? smallRoundM : largeRoundM);
                if (!frame) {
                    continue;
                }
                out.roundM = std::max(out.roundM, double(frame->panes[0].rimM[0]));
                if (!plain) {
                    ribs(*frame);
                }
                out.frames.push_back(std::move(*frame));
            }
        }
    }
    /// Divide a panorama's opening by ribs, and shape them and the frame's inner edge as one surface.
    void ribs(WindowFrame& frame) {
        const double round = frame.panes[0].rimM[0];
        const auto box = boundsOf({&frame.outer, 1});
        const double size = (box.right - box.left + .3) * (box.bottom - box.top + .3);
        const double thinnest =
            window.kind == WindowKind::BranchNetwork ? branchShare * window.ribM : .85 * window.ribM;
        const auto local = gridOver(
            box, std::max(std::min(ribCellM, thinnest / cellsPerRib), std::sqrt(size / 220'000)), .15);
        const Ring throat = frame.panes[0].ring;
        const auto inside = distanceField({&throat, 1}, local, .7);
        std::vector<Ring> panes;
        if (window.kind == WindowKind::Honeycomb) {
            panes = honeycomb(throat, local, inside);
        } else {
            panes = branched(throat, local, inside);
        }
        if (panes.size() < 2) {
            return; // no room for a rib: the opening stays whole
        }
        const double wall = out.thicknessM, middle = wall / 2;
        const auto edge = distanceField(panes, local, .34); // how far in the ceramic a place lies
        const auto thick = halfThickness(edge, local);
        const auto mouth = distanceField({&frame.mouth, 1}, local, .2);
        const auto rooted = [&](double in) { return smoothstep(0, ribRootM, in); };
        // How far behind the wall's face the surface lies, `e` from the edge of an opening.
        struct Section {
            double depth, steep; ///< `steep`: by how much it deepens per metre away from the edge.
        };
        const auto section = [&](double e, double in, double half) {
            const double away = rooted(-in);
            const double deep = std::clamp(ribDepthShare * half, .05, ribDepthMost * wall);
            const double rim = mix(round, middle, away), front = mix(0, middle - deep, away);
            const double reach = std::min(.95 * half, mix(round, .17, away)), power = mix(2, ribPower, away);
            const double x = std::clamp(e / std::max(reach, 1e-6), 0., 1.), left = std::pow(1 - x, power);
            const double s = std::pow(1 - left, 1 / power);
            const double rise =
                x >= 1 ? 0. : std::pow(1 - x, power - 1) * std::pow(std::max(1 - left, 1e-4), 1 / power - 1);
            return Section{rim + (front - rim) * s, (front - rim) * rise / std::max(reach, 1e-6)};
        };
        // Its depth and normal at every node of the ceramic inside the mouth.
        const auto slopeOf = [&](std::span<const float> field, int i, int j) {
            return WorldPoint{(field[local.at(i + 1, j)] - field[local.at(i - 1, j)]) / (2 * local.cell),
                              (field[local.at(i, j + 1)] - field[local.at(i, j - 1)]) / (2 * local.cell)};
        };
        const auto wanted = [&](size_t k) { return mouth[k] < 1.5 * local.cell; };
        std::vector<SurfaceVertex> nodes(local.count());
        const auto normal = [](double x, double y, double z) {
            const double l = std::sqrt(x * x + y * y + z * z);
            return std::array<float, 3>{float(x / l), float(y / l), float(z / l)};
        };
        for (int j = 1; j + 1 < local.ny; ++j) {
            for (int i = 1; i + 1 < local.nx; ++i) {
                const size_t k = local.at(i, j);
                if (!wanted(k) || edge[k] <= 0) {
                    continue;
                }
                const double e = edge[k];
                const auto at = section(e, inside[k], thick[k]);
                const auto away = slopeOf(edge, i, j);
                double slopeX = at.steep * away.x, slopeY = at.steep * away.y;
                // The section itself changes along a rib: the same place in its neighbours' sections.
                const auto other = [&](int oi, int oj) {
                    const size_t o = local.at(oi, oj);
                    return edge[o] > 0 ? section(e, inside[o], thick[o]).depth : at.depth;
                };
                slopeX += (other(i + 1, j) - other(i - 1, j)) / (2 * local.cell);
                slopeY += (other(i, j + 1) - other(i, j - 1)) / (2 * local.cell);
                const auto p = local.point(i, j);
                nodes[k] = {float(p.x), float(p.y), float(site.faceM + at.depth), normal(slopeX, slopeY, 1)};
            }
        }
        const auto rim = [&](int ai, int aj, int bi,
                             int bj) { // between a node in the ceramic and one outside
            const size_t a = local.at(ai, aj), b = local.at(bi, bj);
            const double t = std::clamp(double(edge[a]) / (double(edge[a]) - edge[b]), .001, .999);
            const auto p = local.point(ai, aj), q = local.point(bi, bj);
            const WorldPoint at{mix(p.x, q.x, t), mix(p.y, q.y, t)};
            const auto from = slopeOf(edge, ai, aj);
            const double in = mix(inside[a], inside[b], t);
            return SurfaceVertex{float(at.x), float(at.y), float(site.faceM + section(0, in, thick[a]).depth),
                                 normal(-from.x, -from.y, 0)};
        };
        for (int j = 1; j + 2 < local.ny; ++j) {
            for (int i = 1; i + 2 < local.nx; ++i) {
                const int ci[4]{i, i + 1, i + 1, i}, cj[4]{j, j, j + 1, j + 1};
                bool in[4], all = true;
                int kept = 0;
                for (int c = 0; c < 4; ++c) {
                    const size_t k = local.at(ci[c], cj[c]);
                    all = all && wanted(k);
                    in[c] = edge[k] > 0;
                    kept += in[c];
                }
                if (!all || kept == 0) {
                    continue;
                }
                std::vector<SurfaceVertex> corners;
                for (int c = 0; c < 4; ++c) {
                    const int n = (c + 1) % 4;
                    if (in[c]) {
                        corners.push_back(nodes[local.at(ci[c], cj[c])]);
                    }
                    if (in[c] != in[n]) {
                        corners.push_back(in[c] ? rim(ci[c], cj[c], ci[n], cj[n])
                                                : rim(ci[n], cj[n], ci[c], cj[c]));
                    }
                }
                for (size_t k = 1; k + 1 < corners.size(); ++k) {
                    out.ribs.insert(out.ribs.end(), {corners[0], corners[k], corners[k + 1]});
                }
            }
        }
        frame.panes.clear();
        for (auto& ring : panes) {
            WindowPane pane;
            for (const auto p : ring) {
                pane.rimM.push_back(float(mix(round, middle, rooted(-local.sample(inside, p)))));
            }
            pane.ring = std::move(ring);
            frame.panes.push_back(std::move(pane));
        }
    }
    /// How thick the ceramic is round every place: the radius of the largest disc in it that covers the
    /// place, smoothed.
    static std::vector<float> halfThickness(std::span<const float> edge, const PlaneGrid& grid) {
        std::vector<float> thick(edge.size(), 0.f);
        for (int j = 0; j < grid.ny; ++j) {
            for (int i = 0; i < grid.nx; ++i) {
                const float r = edge[grid.at(i, j)];
                if (r <= 0) {
                    continue;
                }
                const int reach = int(r / grid.cell);
                for (int y = std::max(0, j - reach); y <= std::min(grid.ny - 1, j + reach); ++y) {
                    for (int x = std::max(0, i - reach); x <= std::min(grid.nx - 1, i + reach); ++x) {
                        const double dx = (x - i) * grid.cell, dy = (y - j) * grid.cell;
                        if (dx * dx + dy * dy <= double(r) * r) {
                            auto& t = thick[grid.at(x, y)];
                            t = std::max(t, r);
                        }
                    }
                }
            }
        }
        // Smoothed along rows and columns in turn, over the ceramic alone.
        std::vector<float> weight(edge.size()), other(edge.size());
        for (size_t k = 0; k < edge.size(); ++k) {
            weight[k] = edge[k] > 0 ? 1.f : 0.f;
        }
        const auto smear = [&](std::vector<float>& field) {
            for (int pass = 0; pass < 2 * thicknessPasses; ++pass) {
                const size_t step = pass % 2 == 0 ? 1 : size_t(grid.nx);
                other = field;
                for (int j = 2; j + 2 < grid.ny; ++j) {
                    for (int i = 2; i + 2 < grid.nx; ++i) {
                        const size_t k = grid.at(i, j);
                        field[k] = .2f * (other[k - 2 * step] + other[k - step] + other[k] + other[k + step] +
                                          other[k + 2 * step]);
                    }
                }
            }
        };
        smear(thick);
        smear(weight);
        for (size_t k = 0; k < edge.size(); ++k) {
            thick[k] = edge[k] > 0 ? thick[k] / std::max(weight[k], 1e-3f) : 0.f;
        }
        return thick;
    }
    /// The openings a field's negative side leaves, their corners round.
    static std::vector<Ring> openings(const std::vector<float>& field, const PlaneGrid& local, double radius,
                                      double share) {
        std::vector<Ring> panes;
        for (const auto& part : simpleParts(field, local, .05)) {
            const double inner = innerRadius(part, 1.5);
            for (const auto& ring : rounded({&part, 1}, local, 0, std::min(radius, share * inner))) {
                if (ringArea(ring) > .05) {
                    panes.push_back(thinned(evenly(ring, outlineStepM), outlineOffM));
                }
            }
        }
        return panes;
    }
    std::vector<Ring> honeycomb(const Ring& throat, const PlaneGrid& local, std::span<const float> inside) {
        const auto field = layoutField(distanceField({&throat, 1}, grid, areaBandM));
        const double area = field.nodeM2 * double(field.nodes.size());
        CellSettings settings;
        settings.count = window.cells > 0 ? window.cells
                                          : std::clamp(int(std::lround(area / honeycombCellM2)),
                                                       fewestHoneycombs, mostHoneycombs);
        settings.variety = .8 * window.variety;
        settings.bend = .8 * window.organic;
        settings.leastRadiusM = window.ribM / 2 + .42;
        if (site.roof) {
            const auto box = boundsOf({&throat, 1});
            if (window.cells == 0) {
                settings.count = std::max(1, int(std::lround((box.right - box.left) / roofCellM)));
            }
            settings.stretch = roofCellStretch;
            settings.leastRadiusM = roofCellRoom * -*std::ranges::min_element(inside);
        }
        std::vector<Ring> panes;
        for (const auto& cell : divide(field, settings, random)) {
            auto pane = distanceField({&cell, 1}, local, window.ribM / 2 + .1);
            for (size_t k = 0; k < pane.size(); ++k) {
                pane[k] = std::max(pane[k] + float(window.ribM / 2), inside[k]);
            }
            auto open = openings(pane, local, .55, .5);
            if (!open.empty()) {
                panes.push_back(*std::ranges::max_element(open, {}, ringArea));
            }
        }
        return panes;
    }
    std::vector<Ring> branched(const Ring& throat, const PlaneGrid& local, std::span<const float> inside) {
        // Another arrangement, then fewer branches, where one leaves an opening too small to be one.
        for (int leaveOut = 0; leaveOut < 4; ++leaveOut) {
            for (int tries = 0; tries < 4; ++tries) {
                const bool span = window.kind == WindowKind::LongSpan;
                const auto lines =
                    site.roof ? bandLines(throat, local, inside, window.organic, span || leaveOut > 0, random)
                    : span    ? spanLines(throat, local, inside, window.organic, leaveOut, random)
                              : branchLines(throat, local, inside, window.organic, leaveOut, random);
                if (lines.empty()) {
                    continue;
                }
                std::vector<float> field(inside.begin(), inside.end());
                for (const auto& line : lines) {
                    const double half = window.ribM / 2 * (line.branch ? branchShare : 1.) *
                                        (window.kind == WindowKind::LongSpan ? .85 : 1.);
                    const auto away = lineDistance(line.points, local, half + .4);
                    for (size_t k = 0; k < field.size(); ++k) {
                        field[k] = std::max(field[k], float(half) - away[k]);
                    }
                }
                const auto parts = simpleParts(field, local, 1e-3);
                if (std::ranges::all_of(parts, [&](const Ring& part) {
                        return innerRadius(part, .4) > (site.roof ? roofBranchRoomM : branchRoomM) &&
                               ringArea(part) > (site.roof ? roofBranchAreaM2 : branchAreaM2);
                    })) {
                    return openings(field, local, .24, .6);
                }
            }
        }
        return {};
    }

    const Window& window;
    const WindowSite& site;
    CastWindow& out;
    LayoutRandom random{localSeed(window.seed, {u"window", std::int64_t(window.kind)})};
    Bounds onWall{}; ///< The part of its rectangle that is on the wall.
    PlaneGrid grid;
    PlaneGrid coarse;          ///< The same place for the rock, and at each of its nodes:
    std::vector<bool> rock;    ///< whether it fills the space behind the wall. Empty where nothing asks.
    std::vector<float> free;   ///< How far a place lies from the edge of the free area, negative inside.
    std::vector<float> hidden; ///< How much what stands in front of the wall hides a place, 0 to 1.
};
} // namespace

CastWindow castWindow(const Window& window, size_t index, const WindowSite& site,
                      std::span<const CastWindow> before, std::span<const CastWindow* const> previous) {
    CastWindow cast;
    cast.owner = site.owner;
    cast.index = index;
    cast.faceM = site.faceM;
    cast.thicknessM = site.wallM;
    cast.roof = site.roof;
    cast.blind = window.kind == WindowKind::Vent;
    cast.glazed = !cast.blind && (site.roof || window.glazed);
    if (cast.blind) {
        cast.thicknessM = std::min(ventDeepM, .6 * site.wallM);
    }
    Caster caster(window, site, cast);
    if (!caster.place()) {
        cast.limited = true;
        return cast;
    }
    cast.key = caster.key(before);
    for (const auto* known : previous) {
        if (known->key == cast.key) {
            auto same = *known;
            same.owner = site.owner;
            same.index = index;
            same.glazed = cast.glazed; // (no part of the key: the opening is the same)
            return same;
        }
    }
    if (caster.area(before)) {
        caster.cast();
    } else {
        cast.limited = true;
    }
    return cast;
}
} // namespace prkos::buildings::detail
