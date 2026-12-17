// The structural frame: ribs standing between a room's floor and its ceiling, in front of its rear wall.
#include "prkos/core/localSeed.hpp"
#include "roomPlanning.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace prkos::architecture {
std::span<const std::string_view> frameSupports() {
    static constexpr std::array<std::string_view, 5> names{"auto", "none", "post", "arched", "braced"};
    return names;
}
} // namespace prkos::architecture

namespace prkos::architecture::enclosure {
namespace {
constexpr double tunnelSpacingM = 2.4; // the automatic distance between a tunnel's ribs
constexpr double roomSpacingM = 4.8;   // and between a room's
constexpr double framedWidthM = 7.;    // the narrowest room framed automatically
constexpr double windowGapM = .12;     // a rib keeps this far from a rear window
constexpr int edgeStations = 24;       // stations along each side of a rib

const RoomProperties frameProperties{true, false, false, false, true};

/// One rib: a column from the floor to the ceiling, flaring into both.
struct Rib {
    double x;                   ///< Where its foot stands.
    double thickness;           ///< The column's width.
    double lean, bow;           ///< How far its head stands from its foot, and its middle bulges.
    double foot;                ///< How far its foot flares on either side.
    double headLeft, headRight; ///< How far its head flares along the ceiling on either side.
    bool brace{};               ///< Carries a diagonal brace up to the ceiling.
    bool braceRight{};          ///< The side the brace leans to.
};

double unit(std::uint32_t seed, size_t rib, std::int64_t channel) {
    return double(localSeed(seed, {std::int64_t(rib), channel})) / 4294967296.;
}
double signedUnit(std::uint32_t seed, size_t rib, std::int64_t channel) {
    return 2. * unit(seed, rib, channel) - 1.;
}
// The quarter ellipse a haunch follows: none at its spring, all of it where it meets the slab.
double haunch(double u) {
    u = std::clamp(u, 0., 1.);
    return 1. - std::sqrt(1. - u * u);
}

/// The lines a rib stands between.
class Span {
public:
    Span(const Room& room, double embedding) {
        const auto& p = room.building.profiles;
        floor = p.at("floor");
        ceiling = p.at("roof");
        const double slab = slabDepth(room, "roof");
        for (auto& point : ceiling) {
            point.y += slab;
        }
        tuck = std::min(embedding, .6 * slab);
    }
    double floorAt(double x) const {
        return sample(floor, x);
    }
    double ceilingAt(double x) const {
        return sample(ceiling, x);
    }
    /// A point at height fraction `s` from the foot (0), on the floor, to the head (1), run into the
    /// ceiling's slab.
    WorldPoint at(double s, double x) const {
        return {x, std::lerp(floorAt(x), ceilingAt(x) - tuck, s)};
    }
    double height(double x) const {
        return floorAt(x) - ceilingAt(x);
    }
    double left() const {
        return std::max(floor.front().x, ceiling.front().x);
    }
    double right() const {
        return std::min(floor.back().x, ceiling.back().x);
    }

private:
    static double sample(const Ring& line, double x) {
        return *sampleSurface(line, std::clamp(x, line.front().x, line.back().x));
    }
    Ring floor, ceiling;
    double tuck{};
};

// The outline of a rib: up its left side, along the floor, up its right side and back along the ceiling.
Ring ribOutline(const Rib& rib, const Span& span) {
    const double height = std::max(span.height(rib.x), .5);
    const double footRise = std::min(rib.foot, .3 * height) / height;
    const double dropLeft = std::min(.9 * rib.headLeft, .45 * height) / height;
    const double dropRight = std::min(.9 * rib.headRight, .45 * height) / height;
    auto half = [&](double s, bool west) {
        double w = rib.thickness * .5;
        if (footRise > 0. && s < footRise) {
            w += rib.foot * haunch(1. - s / footRise);
        }
        const double drop = west ? dropLeft : dropRight;
        if (drop > 0. && s > 1. - drop) {
            w += (west ? rib.headLeft : rib.headRight) * haunch((s - (1. - drop)) / drop);
        }
        return w;
    };
    auto centre = [&](double s) { return rib.x + rib.lean * s + rib.bow * std::sin(std::numbers::pi * s); };
    // Stations crowd towards the ends, where the haunches turn.
    auto station = [](int i) { return .5 - .5 * std::cos(std::numbers::pi * i / edgeStations); };
    Ring ring;
    for (int i = edgeStations; i >= 0; --i) {
        const double s = station(i);
        ring.push_back(span.at(s, centre(s) - half(s, true)));
    }
    const double footLeft = ring.back().x, footRight = centre(0.) + half(0., false);
    for (int j = 1; j < 4; ++j) {
        ring.push_back(span.at(0., std::lerp(footLeft, footRight, j / 4.)));
    }
    for (int i = 0; i <= edgeStations; ++i) {
        const double s = station(i);
        ring.push_back(span.at(s, centre(s) + half(s, false)));
    }
    const double headRight = ring.back().x, headLeft = ring.front().x;
    const int pieces = std::max(2, int(std::ceil((headRight - headLeft) / .2)));
    for (int j = 1; j < pieces; ++j) {
        ring.push_back(span.at(1., std::lerp(headRight, headLeft, double(j) / pieces)));
    }
    return ring;
}
// A diagonal brace from a rib's column up to the ceiling, curving into it.
Ring braceOutline(const Rib& rib, const Span& span, double reach) {
    const double side = rib.braceRight ? 1. : -1., width = .55 * rib.thickness;
    Ring lower, upper;
    for (int i = 0; i <= 12; ++i) {
        const double t = i / 12.;
        // From a third of the way up the column to the ceiling, bending to meet it squarely.
        const double x = rib.x + side * (rib.thickness * .4 + reach * (1. - (1. - t) * (1. - t)));
        const double s = std::lerp(.38, 1., std::sqrt(t));
        const auto p = span.at(s, x);
        lower.push_back({p.x + side * width * .5, p.y + width * .5});
        upper.push_back({p.x - side * width * .5, p.y - width * .5});
    }
    upper.back() = span.at(1., upper.back().x);
    lower.back() = span.at(1., lower.back().x);
    Ring ring = lower;
    ring.insert(ring.end(), upper.rbegin(), upper.rend());
    return ring;
}
// A beam along the ceiling's underside or the floor between two stations.
Ring beamOutline(const Span& span, double from, double to, bool head, double depth) {
    Ring near, far;
    const int pieces = std::max(1, int(std::ceil((to - from) / .25)));
    for (int j = 0; j <= pieces; ++j) {
        const double x = std::lerp(from, to, double(j) / pieces);
        if (head) {
            near.push_back(span.at(1., x));
            far.push_back({x, span.ceilingAt(x) + depth});
        } else {
            near.push_back(span.at(0., x));
            far.push_back({x, span.floorAt(x) - depth});
        }
    }
    Ring ring = near;
    ring.insert(ring.end(), far.rbegin(), far.rend());
    return ring;
}
} // namespace

void frameRoom(Room& room, const std::vector<Room>& rooms, const Site& site) {
    const auto& design = *room.mark->envelope;
    const auto& frame = design.frame;
    const bool tunnel = design.tunnel.has_value();
    const auto bounds = room.mark->bounds;
    const double width = bounds.right - bounds.left;
    std::string support = frame.support;
    if (support == "auto") {
        support = tunnel ? "arched" : width >= framedWidthM ? "post" : "none";
    }
    if (support == "none" || !room.parent.empty() || room.building.profiles.size() < 4) {
        return;
    }
    const Span span(room, frame.embeddingM);
    const double spacing = frame.spacingM > 0. ? frame.spacingM : tunnel ? tunnelSpacingM : roomSpacingM;
    const double curvature = std::clamp(frame.curvature, 0., 1.);
    const double height = span.height((bounds.left + bounds.right) * .5);
    const double thickness =
        frame.thicknessM > 0. ? frame.thicknessM : std::clamp((tunnel ? .085 : .1) * height, .16, .34);
    const auto seed = localSeed(site.levelSeed, {std::u16string_view(room.mark->id), u"frame"});

    // Where the ribs may stand: inside the functional space, clear of the rear windows.
    std::vector<std::pair<double, double>> windows;
    for (const auto& piece : room.building.shell) {
        if (piece.role == RoomRole::Back) {
            for (const auto& hole : piece.holes) {
                const auto [west, east] = std::ranges::minmax(hole, {}, &WorldPoint::x);
                windows.emplace_back(west.x - windowGapM, east.x + windowGapM);
            }
        }
    }
    const double low = std::max(bounds.left, span.left()), high = std::min(bounds.right, span.right());
    // A tunnel meets a room with one portal rib, heavier than the rest, and keeps its own ribs clear
    // of the room's wall; the wall and the portal frame the doorway together.
    auto junction = [&](bool west) {
        const double x = west ? low : high;
        const double floor = span.floorAt(x);
        return std::ranges::any_of(rooms, [&](const Room& other) {
            const auto b = other.mark->bounds;
            return other.mark != room.mark && other.grounded &&
                   std::abs((west ? b.right : b.left) - x) < .05 && b.top < floor - .5 &&
                   b.bottom > floor - .5;
        });
    };
    const bool portals = tunnel && design.tunnel->autoJunction;
    const bool westPortal = portals && junction(true), eastPortal = portals && junction(false);
    const double portal = 1.5 * thickness;
    double from = low, to = high;
    if (tunnel) {
        from += westPortal ? portal + .6 * spacing : portals ? .4 * spacing : thickness;
        to -= eastPortal ? portal + .6 * spacing : portals ? .4 * spacing : thickness;
    }

    std::vector<Rib> ribs;
    auto make = [&](double x, double t, size_t k) {
        Rib rib{x,
                t * (.9 + .2 * unit(seed, k, 0)),
                .07 * (.5 + curvature) * signedUnit(seed, k, 1),
                (.02 + .1 * curvature) * signedUnit(seed, k, 2),
                t * (.45 + 1.1 * curvature) * (.85 + .3 * unit(seed, k, 3)),
                0.,
                0.};
        rib.brace = support == "braced";
        rib.braceRight = unit(seed, k, 4) < .5;
        return rib;
    };
    if (tunnel) {
        // Ribs stand along the tunnel at about the spacing, each a little off its station.
        const double run = to - from;
        if (run >= 0.) {
            const int count = std::max(1, int(std::lround(run / spacing)) + 1);
            const double pitch = count > 1 ? run / (count - 1) : 0.;
            for (int k = 0; k < count; ++k) {
                // The end ribs keep their stations, so the ends stay clear of the mouths.
                const bool inner = k > 0 && k + 1 < count;
                const double x = count == 1 ? (from + to) * .5
                                            : from + pitch * k +
                                                  (inner ? .18 * pitch * signedUnit(seed, size_t(k), 5) : 0.);
                ribs.push_back(make(x, thickness, size_t(k)));
            }
        }
    } else {
        int count = std::max(0, int(std::lround(width / spacing)) - 1);
        if (count == 0 && frame.support != "auto" && width > 2.5) {
            count = 1;
        }
        const double pitch = width / (count + 1);
        for (int k = 0; k < count; ++k) {
            const double x = bounds.left + pitch * (k + 1) + .18 * pitch * signedUnit(seed, size_t(k), 5);
            ribs.push_back(make(x, thickness, size_t(k)));
        }
    }
    // A rib in front of a window moves to the nearer side of it, if there is room there.
    std::erase_if(ribs, [&](Rib& rib) {
        for (const auto& [a, b] : windows) {
            const double reach = rib.thickness * .5 + rib.foot;
            if (rib.x + reach > a && rib.x - reach < b) {
                const double left = a - reach, right = b + reach;
                rib.x = rib.x - left < right - rib.x && left > from ? left : right < to ? right : NAN;
            }
        }
        return std::isnan(rib.x) || rib.x < low + thickness || rib.x > high - thickness;
    });
    std::ranges::sort(ribs, {}, &Rib::x);
    if (westPortal) {
        auto rib = make(low + portal * .5 + .03, portal, ribs.size() + 1);
        rib.lean = rib.bow = 0.;
        rib.brace = false;
        ribs.insert(ribs.begin(), rib);
    }
    if (eastPortal) {
        auto rib = make(high - portal * .5 - .03, portal, ribs.size() + 2);
        rib.lean = rib.bow = 0.;
        rib.brace = false;
        ribs.push_back(rib);
    }
    // Heads spread along the ceiling: an arched rib towards its neighbours, a post a little. No head
    // reaches over a window, past the room or into its neighbour's.
    for (size_t k = 0; k < ribs.size(); ++k) {
        auto& rib = ribs[k];
        rib.foot = std::clamp(rib.foot, 0., std::min(rib.x - low, high - rib.x) - rib.thickness * .5 - .02);
        const bool arched = support == "arched";
        const double post = rib.thickness * (.8 + 2.2 * curvature);
        for (const bool west : {true, false}) {
            double free = west ? rib.x - low : high - rib.x;
            if (west ? k > 0 : k + 1 < ribs.size()) {
                free = std::abs(ribs[west ? k - 1 : k + 1].x - rib.x) * .5;
            }
            for (const auto& [a, b] : windows) {
                if (west && b <= rib.x) {
                    free = std::min(free, rib.x - b);
                } else if (!west && a >= rib.x) {
                    free = std::min(free, a - rib.x);
                }
            }
            const double wanted = arched ? .9 * free * (.55 + .45 * curvature) : post;
            const double spread = std::clamp(wanted * (.85 + .3 * unit(seed, k, west ? 6 : 7)), 0.,
                                             std::max(0., free - rib.thickness * .5 - .06));
            (west ? rib.headLeft : rib.headRight) = spread;
        }
        if ((westPortal && k == 0) || (eastPortal && k + 1 == ribs.size())) {
            // The portal leans its weight into the tunnel; the room's wall carries the other side.
            (k == 0 && westPortal ? rib.headLeft : rib.headRight) = 0.;
        }
    }

    const Ring outline = room.outline();
    // The outline runs along the walking line, on which the feet stand: judge them just above it.
    auto inside = [&](const Ring& ring) {
        return std::ranges::all_of(ring, [&](WorldPoint p) {
            return insidePolygon({p.x, std::min(p.y, span.floorAt(p.x) - .01)}, outline);
        });
    };
    double first = INFINITY, last = -INFINITY, sum = 0.;
    int placed = 0;
    for (size_t k = 0; k < ribs.size(); ++k) {
        const auto& rib = ribs[k];
        auto ring = ribOutline(rib, span);
        if (!inside(ring)) {
            continue;
        }
        const bool gate = (westPortal && k == 0) || (eastPortal && k + 1 == ribs.size());
        addPiece(room, gate ? "frame-portal" : "frame-rib", RoomRole::Frame, frameProperties,
                 std::move(ring));
        first = std::min(first, rib.x - rib.headLeft - rib.thickness * .5);
        last = std::max(last, rib.x + rib.headRight + rib.thickness * .5);
        sum += rib.thickness;
        ++placed;
        if (rib.brace) {
            const double reach = rib.braceRight ? rib.headRight : rib.headLeft;
            auto brace = braceOutline(rib, span, std::max(reach * 1.6, .5));
            if (inside(brace)) {
                addPiece(room, "frame-brace", RoomRole::Frame, frameProperties, std::move(brace));
            }
        }
    }
    // Beams along the ceiling and the floor tie the ribs together.
    if (last - first > 1.) {
        const double depth = .45 * sum / placed;
        for (const bool head : {true, false}) {
            auto beam = beamOutline(span, std::max(first, low), std::min(last, high), head, depth);
            if (inside(beam)) {
                addPiece(room, head ? "frame-head" : "frame-sill", RoomRole::Frame, frameProperties,
                         std::move(beam));
            }
        }
    }
}
} // namespace prkos::architecture::enclosure
