#include "prkos/level/earthworks.hpp"

#include "prkos/core/localSeed.hpp"
#include "prkos/geometry/perspective.hpp"
#include "prkos/geometry/polygonChecks.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <optional>

namespace prkos {
namespace {
using architecture::Building;
using architecture::RoomPiece;
using architecture::RoomRole;

constexpr double stationM = .1; // spacing of the stations along an outline
constexpr double probeM = .06;  // how far outside its outline a station looks for rock
constexpr double shortestLipM = .4;

/// One drawn piece of a room, with its box for quick rejection.
struct Piece {
    const RoomPiece* piece;
    Bounds box;
    bool contains(WorldPoint p) const {
        return p.x >= box.left && p.x <= box.right && p.y >= box.top && p.y <= box.bottom &&
               insidePolygon(p, piece->outline) &&
               std::ranges::none_of(piece->holes, [&](const auto& hole) { return insidePolygon(p, hole); });
    }
};

Bounds boxOf(const Ring& ring) {
    Bounds box{ring.front().x, ring.front().x, ring.front().y, ring.front().y};
    for (const auto p : ring) {
        box = {std::min(box.left, p.x), std::max(box.right, p.x), std::min(box.top, p.y),
               std::max(box.bottom, p.y)};
    }
    return box;
}

bool within(const Bounds& box, WorldPoint p) {
    return p.x > box.left && p.x < box.right && p.y > box.top && p.y < box.bottom;
}

/// Everything earthworks keep off: the rooms with their shells, doorways and windows.
struct Rooms {
    std::vector<Piece> pieces;
    std::vector<Bounds> interiors, openings;

    /// @return Whether the point is in a room's open space: its interior, a doorway or a window.
    bool open(WorldPoint p) const {
        const auto in = [&](const Bounds& box) { return within(box, p); };
        return std::ranges::any_of(interiors, in) || std::ranges::any_of(openings, in);
    }
    /// @return Whether the point is in a room or in the shell of one.
    bool occupied(WorldPoint p) const {
        return open(p) || std::ranges::any_of(pieces, [&](const Piece& q) { return q.contains(p); });
    }
};

/// A drawn piece: the walls, roof and floor of the shell, its footings and props.
bool drawn(const RoomPiece& piece) {
    return piece.properties.visible && piece.outline.size() >= 3 && piece.role != RoomRole::Glass &&
           piece.role != RoomRole::Back && (piece.properties.physical || piece.role == RoomRole::Lining);
}

Rooms gather(const ConstructionIslands& islands, std::vector<std::pair<const Building*, size_t>>& order) {
    Rooms rooms;
    for (const auto& [key, site] : islands.architectureSites()) {
        for (const auto& b : site.plan->buildings) {
            const size_t first = rooms.pieces.size();
            for (const auto& piece : b.shell) {
                if (drawn(piece)) {
                    rooms.pieces.push_back({&piece, boxOf(piece.outline)});
                }
            }
            if (rooms.pieces.size() == first) {
                continue;
            }
            order.emplace_back(&b, first);
            // (the building's bounds take in its shell; the space is the room inside it)
            for (const auto& space : site.plan->spaces) {
                if (space.owner == b.owner) {
                    rooms.interiors.push_back(space.fittedBounds);
                }
            }
            for (const auto& doorway : b.doorways) {
                const auto a = doorway.aperture;
                rooms.openings.push_back({a.left - .1, a.right + .1, a.top - .1, a.bottom + .1});
            }
            for (const auto& opening : b.openings) {
                rooms.openings.push_back(
                    {std::min(opening.a.x, opening.b.x) - .3, std::max(opening.a.x, opening.b.x) + .3,
                     std::min(opening.a.y, opening.b.y) - .3, std::max(opening.a.y, opening.b.y) + .3});
            }
        }
    }
    return rooms;
}

enum class Beside { Room, Rock, Air };

/// A point on the outline of a piece, with the outward normal there.
struct Station {
    WorldPoint p, n;
    double s;      ///< Arc length from the outline's first vertex.
    Beside beside; ///< What lies just outside it.
};

std::vector<Station> stations(const Ring& ring) {
    double area = 0;
    for (size_t i = 0; i < ring.size(); ++i) {
        const auto a = ring[i], b = ring[(i + 1) % ring.size()];
        area += a.x * b.y - b.x * a.y;
    }
    // +Y down: a ring with a positive area runs clockwise on screen, its outside to the left.
    const double sign = area > 0 ? 1. : -1.;
    std::vector<Station> out;
    double s = 0;
    for (size_t i = 0; i < ring.size(); ++i) {
        const auto a = ring[i], b = ring[(i + 1) % ring.size()];
        const double dx = b.x - a.x, dy = b.y - a.y, length = std::hypot(dx, dy);
        if (length < 1e-9) {
            continue;
        }
        const WorldPoint n{sign * dy / length, -sign * dx / length};
        const int steps = std::max(1, int(std::ceil(length / stationM)));
        for (int k = 0; k < steps; ++k) {
            const double t = double(k) / steps;
            out.push_back({{a.x + dx * t, a.y + dy * t}, n, s + length * t, Beside::Air});
        }
        s += length;
    }
    // Corners turn the normal over a few stations, so offsets stay clear of themselves.
    std::vector<WorldPoint> smooth(out.size());
    for (size_t i = 0; i < out.size(); ++i) {
        WorldPoint sum{};
        for (int k = -2; k <= 2; ++k) {
            const auto& n = out[(i + out.size() - 2 + size_t(k + 2)) % out.size()].n;
            sum = {sum.x + n.x, sum.y + n.y};
        }
        const double length = std::hypot(sum.x, sum.y);
        smooth[i] = length > 1e-9 ? WorldPoint{sum.x / length, sum.y / length} : out[i].n;
    }
    for (size_t i = 0; i < out.size(); ++i) {
        out[i].n = smooth[i];
    }
    return out;
}

/// Deterministic variation along one outline.
class Grain {
public:
    Grain(std::uint32_t levelSeed, const Id& roomId, const Id& pieceId)
        : seed(levelSeed), room(roomId), piece(pieceId) {}
    /// @return A value in [0, 1) for one salt and index.
    double random(std::int64_t salt, std::int64_t k) const {
        return localSeed(seed, {room, piece, salt, k}) / 4294967296.;
    }
    /// @return Smooth value noise in [0, 1) along the outline.
    double noise(double s, double wavelength, std::int64_t salt) const {
        const double u = s / wavelength, cell = std::floor(u), t = u - cell;
        const double smooth = t * t * (3 - 2 * t);
        return std::lerp(random(salt, std::int64_t(cell)), random(salt, std::int64_t(cell) + 1), smooth);
    }

private:
    std::uint32_t seed;
    const Id& room;
    const Id& piece;
};

double smoothstep(double t) {
    t = std::clamp(t, 0., 1.);
    return t * t * (3 - 2 * t);
}

/// Builds the plates.
class Works {
public:
    Works(const LevelTerrain& terrain, const Rooms& shells, Earthworks& result)
        : rock(terrain), rooms(shells), out(result), py(terrain.description.projection.py) {}

    void piece(const Building& b, const Piece& piece) {
        const RoomPiece& p = *piece.piece;
        const Grain grain(rock.brief.seed, b.id, p.id);
        auto st = stations(p.outline);
        if (st.size() < 3) {
            return;
        }
        for (auto& station : st) {
            station.beside = beside(station);
        }
        // The frame's terrain embedding sets how far rock laps over the shell; the default is 1.
        static const double usual = Building{}.embeddingM;
        const double lap = b.embeddingM / usual;
        const size_t n = st.size();
        size_t start = n;
        for (size_t i = 0; i < n; ++i) {
            if (st[i].beside != st[(i + n - 1) % n].beside) {
                start = i;
                break;
            }
        }
        if (start == n) { // the same all around
            if (st[0].beside == Beside::Rock) {
                lip(piece, grain, st, 0, n, true, lap);
            }
            return;
        }
        for (size_t i = start, done = 0; done < n;) {
            size_t count = 1;
            while (count < n - done && st[(i + count) % n].beside == st[i].beside) {
                ++count;
            }
            if (st[i].beside == Beside::Rock) {
                lip(piece, grain, st, i, count, false, lap);
            }
            // Where the rock's surface meets an upright face from outside, heap a few boulders.
            const auto& last = st[(i + count - 1) % n];
            const auto& next = st[(i + count) % n];
            const auto& before = st[(i + n - 1) % n];
            if (st[i].beside == Beside::Rock && before.beside == Beside::Air && before.p.y < st[i].p.y) {
                heap(piece, grain, st[i]);
            }
            if (last.beside == Beside::Rock && next.beside == Beside::Air && next.p.y < last.p.y) {
                heap(piece, grain, last);
            }
            done += count;
            i = (i + count) % n;
        }
    }

private:
    const LevelTerrain& rock;
    const Rooms& rooms;
    Earthworks& out;
    double py;
    std::vector<std::pair<WorldPoint, double>> heaps; ///< Where heaps were laid, and on which side.

    /// Rooms are drawn walkFrontM lower than their gameplay outline; the rock is drawn where it is.
    static WorldPoint shown(WorldPoint p) {
        return {p.x, p.y + walkFrontM};
    }
    bool rockAt(WorldPoint gameplay) const {
        return rock.solid(shown(gameplay));
    }
    Beside beside(const Station& st) const {
        const WorldPoint q{st.p.x + st.n.x * probeM, st.p.y + st.n.y * probeM};
        if (rooms.occupied(q)) {
            return Beside::Room;
        }
        return rockAt(q) ? Beside::Rock : Beside::Air;
    }
    /// @return How far the piece's solid reaches inward from a station.
    static double thickness(const Piece& piece, const Station& st) {
        double depth = 0;
        for (double d = .03; d <= 1.2; d += .03) {
            if (!piece.contains({st.p.x - st.n.x * d, st.p.y - st.n.y * d})) {
                break;
            }
            depth = d;
        }
        return depth;
    }

    terrain::Ring toUnits(const Ring& ring, double& topY) const {
        terrain::Ring flat;
        flat.reserve(ring.size() * 2);
        double area = 0;
        for (size_t i = 0; i < ring.size(); ++i) {
            const auto a = ring[i], b = ring[(i + 1) % ring.size()];
            area += a.x * b.y - b.x * a.y;
        }
        topY = std::numeric_limits<double>::infinity();
        for (size_t i = 0; i < ring.size(); ++i) {
            // the terrain's rings run clockwise on screen (a positive area)
            const auto p = rock.toUnits(ring[area > 0 ? i : ring.size() - 1 - i]);
            flat.push_back(std::round(p.x * 100) / 100);
            flat.push_back(std::round(p.y * 100) / 100);
            topY = std::min(topY, flat.back());
        }
        return flat;
    }
    static std::array<double, 3> tilt(double x, double y) {
        const double length = std::hypot(x, y, 1.);
        const auto round = [](double v) { return std::round(v * 1000) / 1000; };
        return {round(x / length), round(y / length), round(1 / length)};
    }

    /// Lay flakes of rock over a run of stations that have rock beside them, reaching `lap` times
    /// their usual depth over the piece, and never through it.
    void lip(const Piece& piece, const Grain& grain, const std::vector<Station>& st, size_t first,
             size_t count, bool closed, double lap) {
        const size_t n = st.size(), total = closed ? count + 1 : count;
        std::vector<double> along(total, 0.);
        for (size_t k = 1; k < total; ++k) {
            const auto a = st[(first + k - 1) % n].p, b = st[(first + k) % n].p;
            along[k] = along[k - 1] + std::hypot(b.x - a.x, b.y - a.y);
        }
        const double length = along.back();
        if (length < shortestLipM) {
            return;
        }
        std::vector<double> inner(total), outer(total);
        for (size_t k = 0; k < total; ++k) {
            const Station& s = st[(first + k) % n];
            const double end = closed ? 1. : smoothstep(std::min(along[k], length - along[k]) / .35);
            const double taper = std::max(.12, end);
            const double broken = .65 * grain.noise(s.s, .55, 1) + .35 * grain.noise(s.s, .22, 2);
            const double solid = thickness(piece, s);
            inner[k] = std::min({.4 * lap, solid * (.3 + .42 * broken) * lap, .9 * solid}) * taper;
            double reach = (.14 + .3 * grain.noise(s.s, .8, 3)) * taper;
            for (int tries = 0; tries < 3; ++tries) {
                const WorldPoint q{s.p.x + s.n.x * reach, s.p.y + s.n.y * reach};
                if (!rooms.occupied(q) && rockAt(q)) {
                    break;
                }
                reach *= tries < 2 ? .55 : 0.;
            }
            outer[k] = std::max(.03, reach);
        }
        // An abrupt change of thickness (a corner of the piece) would bite into the flake.
        std::vector<double> calm = inner;
        for (size_t k = 0; k < total; ++k) {
            double sum = 0;
            int used = 0;
            for (int d = -2; d <= 2; ++d) {
                const auto j = std::ptrdiff_t(k) + d;
                if (j >= 0 && j < std::ptrdiff_t(total)) {
                    sum += inner[size_t(j)];
                    ++used;
                }
            }
            calm[k] = std::min(inner[k], sum / used);
        }
        // Split the run into flakes that meet at cracks.
        std::int64_t index = 0;
        for (size_t k = 0; k + 1 < total; ++index) {
            const double want = 1. + 1.3 * grain.random(4, index);
            size_t end = k + 1;
            while (end + 1 < total && along[end] - along[k] < want) {
                ++end;
            }
            if (length - along[end] < .6) {
                end = total - 1;
            }
            flake(grain, st, first, k, end, calm, outer, index);
            k = end;
        }
    }

    void flake(const Grain& grain, const std::vector<Station>& st, size_t first, size_t from, size_t to,
               const std::vector<double>& inner, const std::vector<double>& outer, std::int64_t index) {
        const size_t n = st.size();
        for (double scale : {1., .55}) {
            Ring ring;
            const auto add = [&](WorldPoint p) {
                if (ring.empty() || std::hypot(p.x - ring.back().x, p.y - ring.back().y) > .015) {
                    ring.push_back(p);
                }
            };
            for (size_t k = from; k <= to; ++k) {
                const Station& s = st[(first + k) % n];
                add(shown({s.p.x + s.n.x * outer[k] * scale, s.p.y + s.n.y * outer[k] * scale}));
            }
            for (size_t k = to + 1; k-- > from;) {
                const Station& s = st[(first + k) % n];
                add(shown({s.p.x - s.n.x * inner[k] * scale, s.p.y - s.n.y * inner[k] * scale}));
            }
            if (ring.size() > 2 && ring.front() == ring.back()) {
                ring.pop_back();
            }
            if (ring.size() < 4 || !geometry::simple(ring)) {
                continue;
            }
            // A flake at the rock's surface looks like the slabs there, one deeper down like the body.
            const auto top = std::ranges::min_element(ring, {}, &WorldPoint::y);
            const bool surfaced = !rock.solid({top->x, top->y - .45});
            terrain::Plate plate;
            plate.kind = surfaced ? terrain::PlateKind::CapLow : terrain::PlateKind::BodyPlate;
            plate.ring = toUnits(ring, plate.topY);
            plate.z = rock.frontZ - 4 - 3 * grain.random(5, index);
            plate.depth = std::round((3.5 + 1.5 * grain.random(6, index)) / py * 100) / 100;
            plate.relief = std::round((2 + 1.5 * grain.random(7, index)) * 100) / 100;
            plate.normal = tilt(.16 * (grain.random(8, index) - .5), .16 * (grain.random(9, index) - .5));
            out.description.parts.plates.push_back(std::move(plate));
            ++out.lips;
            return;
        }
    }

    /// @return The first drawn rock below the air above `y` at `x`, near `y`.
    std::optional<double> surface(double x, double y) const {
        double from = y - .7;
        while (rock.solid({x, from})) {
            from -= .05;
            if (from < y - 1.5) {
                return std::nullopt;
            }
        }
        for (double at = from; at <= y + .8; at += .03) {
            if (rock.solid({x, at})) {
                return at;
            }
        }
        return std::nullopt;
    }

    /// A stone in screen metres: an uneven dome on a flat bottom sunk into the rock.
    static Ring stone(const Grain& grain, std::int64_t key, double centre, double width, double base,
                      double height) {
        Ring ring;
        constexpr int seg = 10;
        for (int k = 0; k <= seg; ++k) {
            // from the right end over the top to the left end; a little squarer than an ellipse
            const double a = std::numbers::pi * k / seg, c = std::cos(a);
            const double bump = k == 0 || k == seg ? 1. : .88 + .24 * grain.random(40 + k, key);
            ring.push_back({centre + width / 2 * std::copysign(std::pow(std::abs(c), .85), c),
                            base - height * std::pow(std::sin(a), .7) * bump});
        }
        ring.push_back({centre - width * .46, base + .1});
        ring.push_back({centre + width * .46, base + .1});
        return ring;
    }

    void addPlate(Ring ring, double z, double topFace, double relief, std::array<double, 3> normal) {
        terrain::Plate plate;
        plate.kind = terrain::PlateKind::Talus;
        plate.ring = toUnits(ring, plate.topY);
        plate.z = z;
        plate.depth = std::round(topFace / py * 100) / 100;
        plate.relief = std::round(relief * 100) / 100;
        plate.normal = normal;
        out.description.parts.plates.push_back(std::move(plate));
        ++out.boulders;
    }

    /// Heap earth and stones where the rock's surface meets an upright face of a piece from outside:
    /// a fillet that rises against the face, as if the piece had been set into the ground.
    void heap(const Piece& piece, const Grain& grain, const Station& at) {
        if (std::abs(at.n.x) < .45) {
            return; // not an upright face
        }
        const double side = at.n.x > 0 ? 1. : -1.;
        const WorldPoint foot = shown(at.p);
        if (std::ranges::any_of(heaps, [&](const auto& h) {
                return h.second == side && std::hypot(h.first.x - foot.x, h.first.y - foot.y) < .5;
            })) {
            return;
        }
        heaps.emplace_back(foot, side);
        const auto key = std::int64_t(std::llround(at.s * 100));
        const auto r = [&](std::int64_t salt) { return grain.random(20 + salt, key); };
        // (the fillet starts a little inside the face, so that no seam shows between them)
        const double face = foot.x - side * std::min(.12, .35 * thickness(piece, at));
        const double reach = .55 + .45 * r(0), height = .2 + .18 * r(1);
        const double bend = 1.6 + .6 * r(2);
        // Rubble lies against the shell, never in front of a room's open space.
        const auto clear = [&](const Ring& ring) {
            return geometry::simple(ring) && std::ranges::none_of(ring, [&](WorldPoint p) {
                       return rooms.open({p.x, p.y - walkFrontM});
                   });
        };
        Ring fillet;
        std::vector<double> ground;
        constexpr int seg = 12;
        for (int k = 0; k <= seg; ++k) {
            const double x = face + side * reach * k / seg;
            const auto base = surface(x, foot.y);
            if (!base) {
                break;
            }
            ground.push_back(*base);
        }
        if (ground.size() < 4) {
            return;
        }
        const double length = reach * double(ground.size() - 1) / seg;
        for (size_t k = 0; k < ground.size(); ++k) {
            const double t = double(k) / double(ground.size() - 1);
            const double wobble = 1 + .14 * (grain.noise(t * length, .2, 30) - .5);
            fillet.push_back({face + side * length * t, ground[k] - height * std::pow(1 - t, bend) * wobble});
        }
        fillet.push_back({face + side * length, ground.back() + .12});
        fillet.push_back({face, ground.front() + .12});
        if (!clear(fillet)) {
            return;
        }
        addPlate(fillet, rock.frontZ - 26 - r(3), 2.5, 2.5, tilt(side * .3, -.3));
        // a stone or two on its slope
        const int stones = 1 + (r(4) < .55 ? 1 : 0);
        for (int i = 0; i < stones; ++i) {
            const double t = i == 0 ? .3 + .25 * r(5) : .8 + .25 * r(6);
            const double width = i == 0 ? .2 + .14 * r(7) : .13 + .09 * r(8);
            const double tall = width * (.5 + .2 * r(9 + i));
            const double x = face + side * length * t;
            const auto base = surface(x, foot.y);
            if (!base) {
                continue;
            }
            const double slope = height * std::pow(std::max(0., 1 - t), bend);
            const Ring ring = stone(grain, key * 4 + i, x, width, *base - slope + .04, tall);
            if (clear(ring)) {
                addPlate(ring, rock.frontZ - 30 - 2. * i, 2.,
                         std::clamp(.3 * tall * terrainUnitsPerMetre, 1.5, 3.5),
                         tilt(side * .15 * r(11 + i), -.2));
            }
        }
    }
};
} // namespace

std::shared_ptr<const Earthworks> buildEarthworks(const LevelTerrain& rock,
                                                  const ConstructionIslands& islands) {
    auto works = std::make_shared<Earthworks>();
    auto& description = works->description;
    description.world = rock.description.world;
    description.source = rock.description.source;
    description.projection = rock.description.projection;
    description.visual = rock.description.visual; // (painted in the look of the rock it lies on)
    std::vector<std::pair<const Building*, size_t>> order;
    const Rooms rooms = gather(islands, order);
    Works builder(rock, rooms, *works);
    for (size_t i = 0; i < order.size(); ++i) {
        const size_t end = i + 1 < order.size() ? order[i + 1].second : rooms.pieces.size();
        for (size_t k = order[i].second; k < end; ++k) {
            builder.piece(*order[i].first, rooms.pieces[k]);
        }
    }
    terrain::scene::Options lighting;
    lighting.lightAngle = rock.view.sunDeg;
    lighting.look = rock.brief.look.params;
    lighting.colours = rock.brief.look.colours;
    works->scene = terrain::scene::build(description, lighting);
    return works;
}
} // namespace prkos
