// The two chains of houses, what joins them, and the ground they stand in.
#include "growth.hpp"

#include <algorithm>
#include <stdexcept>

namespace prkos::warren {
namespace {
/// Rock kept between a buried room and whatever lies over it; more under a bridge.
constexpr double coverM = 3.4, underBridgeM = 6;
/// A bridge starts this far outside the line of the wall, so that it stays a building of its own.
constexpr double bridgeEndM = .54;
/// A tunnel's end lies this far inside the room it leads into.
constexpr double tunnelEndM = .5;
/// How long the chain above the ground may grow, and how far the buried one may reach past its ends: a
/// level's rock is at most 600 m wide.
constexpr double chainM = 525, besideM = 14;

Id idOf(const std::string& text) {
    return idFromText(text);
}

struct Placed {
    GrownHouse grown;
    House info;
    std::size_t entrance = 0, exit = 0; ///< Into its cells.
    std::vector<Bounds> rampBoxes() const {
        std::vector<Bounds> all;
        for (const auto& ramp : grown.ramps) {
            const auto boxes = boxesOf(ramp.points, ramp.clearWidthM);
            all.insert(all.end(), boxes.begin(), boxes.end());
        }
        return all;
    }
};

class Planner {
public:
    Planner(const profile::MovementProfile& her, const Options& o) : options(o), m(her), dice(o.seed) {}

    Warren run() {
        chain();
        dig();
        write();
        place();
        ground();
        return std::move(made);
    }

private:
    static constexpr const char* above[] = {"terminal", "loft",    "kiln",  "arcade",
                                            "arches",   "cascade", "kiosk", "observatory"};
    static constexpr const char* below[] = {"cistern", "vault", "furnace", "catacomb",
                                            "archive", "well",  "quarry",  "sluice"};

    /// The chain above: each house grown from where the way out of the last one leads.
    void chain() {
        WorldPoint at{0, 0};
        for (int k = 0; k < options.houses; ++k) {
            const Placed* before = houses.empty() ? nullptr : &houses.back();
            Crossing crossing;
            std::optional<Placed> next;
            for (int tries = 0; tries < 400 && !next; ++tries) {
                if (before) {
                    crossing = cross(*before, k);
                    at = crossing.to;
                }
                const double h = onGrid(dice.between(4.6, 7)), w = onGrid(dice.between(6, 9));
                GrowthPlan plan;
                plan.entrance = {at.x, onGrid(at.x + w), onGrid(at.y - h), at.y};
                plan.rooms = options.fewestRooms +
                             int(dice.below(std::size_t(options.mostRooms - options.fewestRooms + 1)));
                // as wide as is left to it when the rest get as much
                const double share = (chainM - at.x) / (options.houses - k) - 26;
                // a way in high up leads down through the house, a low one up
                plan.limits = {at.x, at.x + std::min(34 + .8 * plan.rooms, share), std::max(at.y - 32, -38.),
                               std::max(at.y + 10, 2.)};
                plan.climbs = std::clamp(.62 + .022 * at.y, .2, .7);
                plan.fewest = options.fewestRooms;
                plan.cellar = true;
                Placed p;
                if (auto grown = grow(plan, m, keptClear(), dice)) {
                    p.grown = std::move(*grown);
                    if (wayOut(p)) {
                        next = std::move(p);
                    }
                }
            }
            if (!next) {
                throw std::runtime_error("A warren: no arrangement found for house " + std::to_string(k + 1));
            }
            next->info.name = above[k];
            if (before) {
                crossings.push_back(crossing);
            }
            houses.push_back(std::move(*next));
            for (const Cell& cell : houses.back().grown.cells) {
                obstacles.push_back({cell.box, coverM});
            }
            for (const Bounds& box : houses.back().rampBoxes()) {
                obstacles.push_back({box, coverM - 1});
            }
            if (before) {
                for (const Bounds& box : boxesOf(crossing.line, crossing.bridge ? 1 : m.doorM + .3)) {
                    obstacles.push_back({box, crossing.bridge ? underBridgeM : coverM});
                }
            }
        }
    }

    struct Pipe {
        std::vector<buildings::TunnelPoint> line;
        std::size_t a = 0, roomA = 0;
        int sideA = 1; ///< The wall it leaves by: 1 right, -1 left, 0 through the floor.
        std::size_t b = 0, roomB = 0;
        int sideB = -1;
    };

    /// What stands, and the space under each house that its way down will take.
    std::vector<Obstacle> keptClear() const {
        auto all = obstacles;
        for (const Placed& p : houses) {
            const Descent& d = *p.grown.descent;
            const double y = p.grown.cells[d.room].box.bottom, down = p.grown.bounds.bottom - y + 18;
            for (const Bounds& box :
                 boxesOf({{{d.x, y}}, {{d.x + d.side * (down / m.slope + 5), y + down}}}, m.doorM)) {
                all.push_back({box, 2});
            }
        }
        return all;
    }

    struct Crossing {
        bool bridge = true;
        WorldPoint to{};
        std::vector<buildings::TunnelPoint> line; ///< Floors, from the way out to the next way in.
        double thick = .5;
    };
    /// A bridge or a tunnel through a hill, in one of a few shapes.
    Crossing cross(const Placed& from, int k) {
        Crossing c;
        c.bridge = k % 3 != 0;
        const Bounds& out = from.grown.cells[from.exit].box;
        const double gap = onGrid(c.bridge ? dice.between(20, 34) : dice.between(18, 26));
        // back towards the start's height, so that the chain does not wander off
        const double drift = std::clamp(-out.bottom * .4, -6., 6.);
        const double most = .8 * m.slope * (gap - 9);
        const double fall = onGrid(std::clamp(drift + dice.between(-8, 8), -most, most));
        c.to = {out.right + gap, out.bottom + fall};
        const double end = c.bridge ? bridgeEndM : -tunnelEndM;
        const double x0 = out.right + end, x1 = c.to.x - end, y0 = out.bottom, y1 = c.to.y;
        const double level = c.bridge ? 2.4 : 2.8;
        c.line = {{{x0, y0}}, {{x0 + level, y0}}};
        const double from2 = x0 + level, to2 = x1 - level, half = (from2 + to2) / 2;
        // a landing between two slopes, off the straight line: up, down, or a dip and a rise
        const double bend = dice.sign() * dice.between(.35, .8) * (to2 - from2) * .22;
        double middle = (y0 + y1) / 2 + bend;
        const double run = (to2 - from2) / 2 - 2;
        middle = std::clamp(middle, std::max(y0, y1) - m.slope * run, std::min(y0, y1) + m.slope * run);
        const std::optional<double> hollow = c.bridge ? std::nullopt : std::optional(m.doorM + 1.2);
        c.line.push_back({{half - 2, middle}, hollow});
        c.line.push_back({{half + 2, middle}, hollow});
        c.line.push_back({{to2, y1}});
        c.line.push_back({{x1, y1}});
        c.thick = .02 * std::round(dice.between(20, 42));
        return c;
    }

    /// The way out: a room far from the entrance with nothing to its right.
    bool wayOut(Placed& p) const {
        const auto& cells = p.grown.cells;
        const auto far = p.grown.distances(0);
        bool found = false;
        double highest = 0;
        for (std::size_t k = 1; k < cells.size(); ++k) {
            const Bounds& b = cells[k].box;
            if (far[k] < options.routeRooms || b.right < p.grown.bounds.right - 10 || b.bottom < -30 ||
                b.bottom > 14 || std::abs(b.bottom - cells[0].box.bottom) > 26) {
                continue;
            }
            const Bounds way{b.right, p.grown.bounds.right + 12, b.bottom - 5, b.bottom + 3};
            const bool open = doorFits(cells[k], 1) && std::ranges::none_of(cells, [&](const Cell& o) {
                                  return gapX(o.box, way) < -1e-6 && gapY(o.box, way) < -1e-6;
                              });
            const double score = b.right + .2 * far[k] - .5 * std::abs(b.bottom + 6);
            if (open && (!found || score > highest)) {
                found = true;
                highest = score;
                p.exit = k;
            }
        }
        if (!found) {
            return false;
        }
        keepDoor(p.grown.cells[p.exit], 1);
        return true;
    }
    void keepDoor(Cell& cell, int side) const {
        const double x = side > 0 ? cell.box.right : cell.box.left;
        cell.free.push_back({x - 2, x + 2, cell.box.bottom - m.doorM - .3, cell.box.bottom});
    }
    /// Whether an outer wall can still take a door at the floor.
    bool doorFits(const Cell& cell, int side) const {
        const double x = side > 0 ? cell.box.right : cell.box.left;
        const Bounds door{x - 1.9, x + 1.9, cell.box.bottom - m.doorM, cell.box.bottom};
        if (std::ranges::any_of(cell.free,
                                [&](const Bounds& f) { return gapX(f, door) < 0 && gapY(f, door) < 0; })) {
            return false;
        }
        Cell with = cell;
        keepDoor(with, side);
        return furnishable(with, m, 1);
    }

    /// The buried chain: under each house another one, at the end of a tunnel through one of its lower
    /// floors, and a tunnel from the one dug before.
    void dig() {
        const std::size_t upper = houses.size();
        std::optional<std::size_t> last;
        for (std::size_t k = 0; k < upper; ++k) {
            // one that nothing leads to from the one before is kept only in case there is no better
            std::optional<Placed> next;
            std::optional<Pipe> joined;
            Shaft chosen;
            for (int tries = 0, grownFrom = 0; tries < 20000 && grownFrom < 160; ++tries) {
                if (next && (joined || !last)) {
                    break;
                }
                const auto found = descend(houses[k]);
                if (!found) {
                    continue;
                }
                ++grownFrom;
                const Shaft& shaft = *found;
                const WorldPoint end = shaft.line.back().at;
                const double s = shaft.side, wall = end.x - s * tunnelEndM;
                const double h = onGrid(dice.between(5, 7)), w = onGrid(dice.between(6, 9));
                GrowthPlan plan;
                plan.buried = true;
                plan.climbs = .4;
                plan.walled = false;
                plan.entrance = {s > 0 ? wall : onGrid(wall - w), s > 0 ? onGrid(wall + w) : wall,
                                 onGrid(end.y - h), end.y};
                const Bounds& over = houses[k].grown.bounds;
                plan.inwards = shaft.side;
                plan.limits = {std::max(std::min(over.left - 15, s > 0 ? wall : wall - 40),
                                        houses[0].grown.bounds.left - besideM),
                               std::min(std::max(over.right + 15, s > 0 ? wall + 40 : wall),
                                        houses[upper - 1].grown.bounds.right + besideM),
                               over.top, end.y + 22};
                plan.fewest = options.fewestRooms;
                plan.rooms = options.fewestRooms +
                             int(dice.below(std::size_t((options.mostRooms - options.fewestRooms) / 2 + 1)));
                auto around = obstacles;
                for (Bounds box : boxesOf(shaft.line, m.doorM)) {
                    // the last stretch belongs to the entrance
                    if (s > 0) {
                        box.right = std::min(box.right, wall - 1.2);
                    } else {
                        box.left = std::max(box.left, wall + 1.2);
                    }
                    if (box.right > box.left) {
                        around.push_back({box, 1});
                    }
                }
                if (auto grown = grow(plan, m, around, dice)) {
                    Placed p;
                    p.grown = std::move(*grown);
                    p.info.buried = true;
                    const std::size_t kept = obstacles.size();
                    claim(p, shaft.line);
                    auto pipe = last ? between(*last, p) : std::nullopt;
                    obstacles.resize(kept);
                    if (!next || pipe) {
                        next = std::move(p);
                        joined = std::move(pipe);
                        chosen = shaft;
                    }
                }
            }
            if (!next) {
                made.notes.push_back(std::string("nothing dug under ") + houses[k].info.name +
                                     ": no room for a tunnel or a house");
                continue;
            }
            next->info.name = below[k];
            claim(*next, chosen.line);
            pipes.push_back({chosen.line, k, chosen.room, 0, houses.size(), 0, -chosen.side});
            if (joined) {
                for (const Bounds& box : boxesOf(joined->line, m.doorM)) {
                    obstacles.push_back({box, 1.4});
                }
                keepDoor(houses[*last].grown.cells[joined->roomA], joined->sideA);
                keepDoor(next->grown.cells[joined->roomB], joined->sideB);
                houses[*last].exit = joined->roomA;
                pipes.push_back(std::move(*joined));
            } else if (last) {
                made.notes.push_back("no way between " + houses[*last].info.name + " and " + next->info.name);
            }
            last = houses.size();
            houses.push_back(std::move(*next));
        }
        if (houses.size() + 1 < 2 * upper) {
            throw std::runtime_error("A warren: " + made.notes.back() + "; another seed gives one");
        }
    }

    /// Keep what is dug later clear of a buried house and the tunnel down to it.
    void claim(const Placed& p, const std::vector<buildings::TunnelPoint>& line) {
        for (const Bounds& box : boxesOf(line, m.doorM)) {
            obstacles.push_back({box, 1.4});
        }
        for (const Cell& cell : p.grown.cells) {
            obstacles.push_back({cell.box, coverM});
        }
        for (const Bounds& box : p.rampBoxes()) {
            obstacles.push_back({box, 1.4});
        }
    }

    struct Shaft {
        std::size_t room = 0;
        int side = 1;
        std::vector<buildings::TunnelPoint> line;
    };
    /// The way down a house kept while it grew, led on under it with a landing on its way.
    std::optional<Shaft> descend(const Placed& house) {
        const Descent& d = *house.grown.descent;
        const Bounds& b = house.grown.cells[d.room].box;
        const Bounds& all = house.grown.bounds;
        Shaft s;
        s.room = d.room;
        s.side = d.side;
        // straight past everything of the house, then a landing
        const double first = std::max(all.bottom - b.bottom, 0.) + dice.between(3.6, 7.5);
        const double depth = first + dice.between(4, 11), landing = dice.between(3, 5);
        double at = d.x, y = b.bottom;
        s.line.push_back({{at, y}});
        const auto on = [&](double along, double down, std::optional<double> clear = std::nullopt) {
            at += s.side * along;
            y += down;
            s.line.push_back({{at, y}, clear});
        };
        on(first / m.slope, first, m.doorM + .8);
        on(landing, 0, m.doorM + .8);
        on((depth - first) / m.slope, depth - first);
        on(1.6 + tunnelEndM, 0);
        // the end on the grid, where a wall can stand
        const double wall = onGrid(at - s.side * tunnelEndM), floor = onGrid(y);
        s.line[4].at = {wall + s.side * tunnelEndM, floor};
        s.line[3].at = {wall - s.side * 1.6, floor};
        for (const Bounds& box : boxesOf(s.line, m.doorM)) {
            const Bounds under{box.left, box.right, std::max(box.top, b.bottom + .4), box.bottom};
            for (const Obstacle& o : obstacles) {
                if (!(o.box == b) && gapX(under, o.box) < .5 && gapY(under, o.box) < .5) {
                    return std::nullopt;
                }
            }
        }
        return s;
    }
    /// Whether a tunnel can lie along the line: clear of all but the rooms at its ends.
    bool open(const std::vector<buildings::TunnelPoint>& line, const Bounds* from,
              const Bounds* to = nullptr) const {
        for (const Bounds& box : boxesOf(line, m.doorM + .2)) {
            for (const Obstacle& o : obstacles) {
                const bool own = (from && o.box == *from) || (to && o.box == *to);
                const double keep = own ? 0 : o.clearM > coverM ? o.clearM - 1 : std::min(o.clearM, 1.6);
                if (gapX(box, o.box) < keep && gapY(box, o.box) < keep) {
                    if (!own) {
                        return false;
                    }
                    // in its own room only as far as its end reaches
                    if (gapX(box, o.box) < -tunnelEndM - 1.2) {
                        return false;
                    }
                }
            }
        }
        return true;
    }

    /// The shortest tunnel from a buried house to the one dug after it.
    std::optional<Pipe> between(std::size_t left, const Placed& b) {
        const Placed& a = houses[left];
        std::optional<Pipe> best;
        double shortest = 1e9;
        for (std::size_t r = 0; r < a.grown.cells.size(); ++r) {
            for (std::size_t q = 0; q < b.grown.cells.size(); ++q) {
                const Bounds &from = a.grown.cells[r].box, &to = b.grown.cells[q].box;
                const double gap = to.left - from.right, fall = to.bottom - from.bottom;
                const bool near = gap < 15;
                if (gap < 5 || std::abs(fall) > (near ? m.slope * (gap - 3.2) : .75 * m.slope * (gap - 10)) ||
                    gap + std::abs(fall) > shortest) {
                    continue;
                }
                if (!doorFits(a.grown.cells[r], 1) || !doorFits(b.grown.cells[q], -1)) {
                    continue;
                }
                for (int tries = 0; tries < 3; ++tries) {
                    const double x0 = from.right - tunnelEndM, x1 = to.left + tunnelEndM;
                    const double s0 = from.right + 1.6, s1 = to.left - 1.6;
                    const double where = s0 + (s1 - s0) * dice.between(.35, .65);
                    const double room = m.slope * (std::min(where - s0, s1 - where) - 2.4);
                    const double middle =
                        near ? 0.
                             : std::clamp((from.bottom + to.bottom) / 2 + dice.between(-5, 5),
                                          std::max(from.bottom, to.bottom) - room,
                                          std::min(from.bottom, to.bottom) + room);
                    std::vector<buildings::TunnelPoint> line{{{x0, from.bottom}},
                                                             {{s0, from.bottom}},
                                                             {{where - 2.4, middle}, m.doorM + 1.4},
                                                             {{where + 2.4, middle}, m.doorM + 1.4},
                                                             {{s1, to.bottom}},
                                                             {{x1, to.bottom}}};
                    if (near) { // no room for a landing: straight across
                        line.erase(line.begin() + 2, line.begin() + 4);
                    }
                    if (open(line, &from, &to)) {
                        shortest = gap + std::abs(fall);
                        best = Pipe{line, left, r, 1, houses.size(), q, -1};
                        break;
                    }
                }
            }
        }
        return best;
    }

    /// Rooms, openings, platforms, windows and lamps of all houses as a designer would have drawn them.
    void write() {
        made.style.passageHeightM = m.doorM;
        made.style.passageWidthM = m.hatchWide;
        made.style.autoPassages = made.style.autoEntrances = false;
        made.style.partitionM = .32;
        made.style.vault = .14;
        made.style.coveM = .2;
        made.style.rounding = .28;
        made.style.openingRadiusM = .15;
        made.style.seed = options.seed;
        using buildings::OpeningKind;
        for (std::size_t n = 0; n < houses.size(); ++n) {
            Placed& p = houses[n];
            p.info.first = made.rooms.size();
            p.info.count = p.grown.cells.size();
            p.info.bounds = p.grown.bounds;
            p.info.entrance = p.info.first + p.entrance;
            p.info.exit = p.info.first + p.exit;
            const auto name = [&](std::size_t k) { return roomId(p, k); };
            for (std::size_t k = 0; k < p.grown.cells.size(); ++k) {
                Cell& cell = p.grown.cells[k];
                buildings::Room room;
                room.id = name(k);
                room.bounds = cell.box;
                const auto hopsBefore = made.hops.size();
                if (!furnish(cell, m, dice, made.hops)) {
                    made.hops.resize(hopsBefore);
                    made.notes.push_back("no way up in " + idText(room.id));
                    stuck = true;
                }
                dress(cell, room, p.info.buried, dice, made.lamps);
                int count = 0;
                for (auto& slab : cell.slabs) {
                    slab.id = idOf(idText(room.id) + "-deck-" + std::to_string(++count));
                    made.platforms.push_back(slab);
                }
                made.rooms.push_back(std::move(room));
            }
            std::size_t ramp = 0;
            for (std::size_t k = 0; k < p.grown.links.size(); ++k) {
                const Link& link = p.grown.links[k];
                made.joints.push_back({link.kind, p.info.first + link.a, p.info.first + link.b});
                const Bounds &a = p.grown.cells[link.a].box, &b = p.grown.cells[link.b].box;
                buildings::Opening opening;
                opening.room = name(link.a);
                opening.other = name(link.b);
                if (link.kind == JointKind::Door) {
                    opening.kind = OpeningKind::Passage;
                    // wide open between two tall rooms, a door elsewhere
                    const double common = std::min(a.bottom, b.bottom) - std::max(a.top, b.top);
                    if (common > 5) {
                        opening.size = onGrid(dice.between(m.doorM, std::min(common - 1, 5.)));
                    }
                    made.openings.push_back(opening);
                } else if (link.kind == JointKind::Hatch) {
                    opening.kind = OpeningKind::Hatch;
                    opening.size = m.hatchWide;
                    opening.at =
                        link.at - m.hatchWide / 2 - std::max(a.left, b.left) - made.style.partitionM / 2;
                    made.openings.push_back(opening);
                } else if (link.kind == JointKind::Ramp) {
                    auto tunnel = p.grown.ramps[ramp++];
                    tunnel.id = idOf(p.info.name + "-ramp-" + std::to_string(ramp));
                    entrance(name(link.a), buildings::Wall::Right, tunnel.id);
                    entrance(name(link.b), buildings::Wall::Left, tunnel.id);
                    made.tunnels.push_back(std::move(tunnel));
                }
            }
            made.houses.push_back(p.info);
        }
        for (std::size_t k = 0; k < crossings.size(); ++k) {
            const Placed &a = houses[k], &b = houses[k + 1];
            const Id id = idOf(b.info.name + "-approach");
            entrance(roomId(a, a.exit), buildings::Wall::Right, crossings[k].bridge ? Id{} : id);
            entrance(roomId(b, b.entrance), buildings::Wall::Left, crossings[k].bridge ? Id{} : id);
            if (crossings[k].bridge) {
                buildings::Platform deck;
                deck.id = id;
                for (const auto& p : crossings[k].line) {
                    deck.points.push_back(p.at);
                }
                deck.thicknessM = crossings[k].thick;
                deck.jointRadiusM = 1.15;
                deck.endRoundingM = .2;
                made.platforms.push_back(std::move(deck));
            } else {
                tunnelAlong(id, crossings[k].line);
            }
        }
        entrance(roomId(houses.front(), houses.front().entrance), buildings::Wall::Left, {});
        for (const Pipe& pipe : pipes) {
            const Id id =
                idOf(houses[pipe.b].info.name + (houses[pipe.a].info.buried ? "-passage" : "-descent"));
            entrance(roomId(houses[pipe.a], pipe.roomA),
                     pipe.sideA > 0   ? buildings::Wall::Right
                     : pipe.sideA < 0 ? buildings::Wall::Left
                                      : buildings::Wall::Floor,
                     id);
            entrance(roomId(houses[pipe.b], pipe.roomB),
                     pipe.sideB > 0 ? buildings::Wall::Right : buildings::Wall::Left, id);
            tunnelAlong(id, pipe.line);
        }
        if (stuck) {
            throw std::runtime_error("A warren: " + made.notes.back() + "; another seed gives one");
        }
    }
    Id roomId(const Placed& p, std::size_t k) const {
        return idOf(p.info.name + (k < 9 ? "-0" : "-") + std::to_string(k + 1));
    }
    void entrance(Id room, buildings::Wall wall, Id tunnel) {
        buildings::Opening o;
        o.kind = buildings::OpeningKind::Entrance;
        o.room = std::move(room);
        o.other = std::move(tunnel);
        o.wall = wall;
        made.openings.push_back(std::move(o));
    }
    void tunnelAlong(const Id& id, const std::vector<buildings::TunnelPoint>& line) {
        buildings::Tunnel tunnel;
        tunnel.id = id;
        tunnel.points = line;
        tunnel.clearWidthM = m.doorM;
        tunnel.cornerRadiusM = 1.5;
        tunnel.junctionRadiusM = .46;
        for (std::size_t k = 1; k + 2 < line.size(); ++k) {
            const WorldPoint a = line[k].at, b = line[k + 1].at;
            const double clear =
                std::min(line[k].widthM.value_or(m.doorM), line[k + 1].widthM.value_or(m.doorM));
            made.lamps.push_back({{(a.x + b.x) / 2, (a.y + b.y) / 2 - .85 * clear}, 1, 1.5, 5.4});
        }
        made.tunnels.push_back(std::move(tunnel));
    }

    /// Move everything so that the middle house's hall has its floor at the start.
    void place() {
        const Placed& middle = houses[std::size_t(options.houses) / 2];
        double best = -1;
        WorldPoint at{};
        for (const Cell& cell : middle.grown.cells) {
            if (cell.role != Role::Hall) {
                continue;
            }
            for (double x = cell.box.left + 3; x < cell.box.right - 6; x += gridM) {
                const Bounds spot{x - 1.6, x + 4.4, cell.box.bottom - 3, cell.box.bottom};
                const bool clear = std::ranges::none_of(
                    cell.free, [&](const Bounds& f) { return gapX(f, spot) < 0 && gapY(f, spot) < 0; });
                const double score =
                    wide(cell.box) - .2 * std::abs(x + 1 - (cell.box.left + cell.box.right) / 2);
                if (clear && score > best) {
                    best = score;
                    at = {x + 1, cell.box.bottom};
                }
            }
        }
        if (best < 0) {
            throw std::runtime_error("A warren: no free floor in the middle hall; another seed gives one");
        }
        shift = {onGrid(options.start.x - at.x), onGrid(options.start.y - at.y)};
        const auto move = [&](WorldPoint& p) {
            p.x = std::round((p.x + shift.x) * 1000) / 1000;
            p.y = std::round((p.y + shift.y) * 1000) / 1000;
        };
        const auto moveBox = [&](Bounds& b) {
            WorldPoint a{b.left, b.top}, c{b.right, b.bottom};
            move(a);
            move(c);
            b = {a.x, c.x, a.y, c.y};
        };
        for (auto& room : made.rooms) {
            moveBox(room.bounds);
            for (auto& window : room.windows) {
                moveBox(window.bounds);
            }
        }
        for (auto& tunnel : made.tunnels) {
            for (auto& p : tunnel.points) {
                move(p.at);
            }
        }
        for (auto& platform : made.platforms) {
            for (auto& p : platform.points) {
                move(p);
            }
        }
        for (auto& lamp : made.lamps) {
            move(lamp.at);
        }
        for (auto& hop : made.hops) {
            move(hop.from);
            move(hop.to);
        }
        for (auto& house : made.houses) {
            moveBox(house.bounds);
        }
        for (auto& opening : made.openings) {
            if (opening.at) {
                opening.at = std::round(*opening.at * 1000) / 1000;
            }
        }
    }

    /// The rock's line: what each stretch asks for, then the cover over whatever is buried.
    void ground() {
        std::vector<WorldPoint> line;
        const std::size_t n = std::size_t(options.houses);
        const auto under = [&](const House& house, double x) {
            // the lowest floor near x: rooms higher up hang over the rock or stand on columns, and a bridge
            // leaves the house in the open though other rooms jut out over it
            const std::size_t at = std::size_t(&house - made.houses.data());
            const Bounds& out = made.rooms[house.exit].bounds;
            double y = at + 1 < n && crossings[at].bridge && x > out.right - 1 ? out.bottom : -1e9;
            for (std::size_t k = house.first; k < house.first + house.count; ++k) {
                const Bounds& b = made.rooms[k].bounds;
                if (b.left < x + 2.5 && b.right > x - 2.5) {
                    y = std::max(y, b.bottom);
                }
            }
            return y;
        };
        const auto add = [&](double x, double y) {
            if (line.empty() || x > line.back().x + .6) {
                line.push_back({x, y});
            }
        };
        const House& first = made.houses.front();
        const double entry = made.rooms[first.entrance].bounds.bottom;
        double leftmost = first.bounds.left - 26, rightmost = made.houses[n - 1].bounds.right + 27;
        for (const House& house : made.houses) {
            leftmost = std::min(leftmost, house.bounds.left - 12);
            rightmost = std::max(rightmost, house.bounds.right + 12);
        }
        add(leftmost, entry + 14);
        add(first.bounds.left - 16, entry + 7);
        add(first.bounds.left - 9, entry + 1.2);
        add(first.bounds.left - 1.6, entry + .2);
        for (std::size_t k = 0; k < n; ++k) {
            const House& house = made.houses[k];
            for (double x = house.bounds.left + .6; x < house.bounds.right - .4; x += dice.between(4.5, 8)) {
                add(x, under(house, x) + .25);
            }
            const double right = house.bounds.right, edge = under(house, right - .5) + .25;
            add(right - .3, edge);
            if (k + 1 == n) {
                const double out = made.rooms[house.exit].bounds.bottom;
                add(right + 1.6, std::max(edge, out + .2));
                add(right + 10, out + 1.4);
                add(right + 18, out + 8);
                add(rightmost, out + 15);
                break;
            }
            const House& next = made.houses[k + 1];
            const double left = next.bounds.left, far = under(next, left + .5) + .25;
            const double span = left - right;
            if (crossings[k].bridge) {
                // A canyon: rims, a ledge on either side, a floor well under the bridge.
                const double deep = std::max(edge, far) + dice.between(11, 20);
                add(right + 1.6, edge + .4);
                add(right + .16 * span, edge + .3 * (deep - edge));
                add(right + .25 * span, edge + dice.between(.3, .45) * (deep - edge));
                add(right + .34 * span, deep - 2.5);
                add(right + .5 * span, deep);
                add(right + .64 * span, deep - 2);
                add(right + .74 * span, far + dice.between(.35, .5) * (deep - far));
                add(right + .85 * span, far + .3 * (deep - far));
                add(left - 1.6, far + .4);
            } else {
                // A hill over the tunnel.
                for (const auto& p : crossings[k].line) {
                    if (p.at.x + shift.x > right + 1 && p.at.x + shift.x < left - 1) {
                        add(p.at.x + shift.x, p.at.y + shift.y - m.doorM - dice.between(4.5, 9));
                    }
                }
            }
        }
        // Cover the buried rooms: more points where the line would lie too low over them. A tunnel may cross
        // the canyon in the open.
        std::vector<WorldPoint> covered;
        const auto top = [&](double x) {
            double y = 1e9;
            for (const House& house : made.houses) {
                for (std::size_t k = house.first; house.buried && k < house.first + house.count; ++k) {
                    const Bounds& b = made.rooms[k].bounds;
                    if (b.left < x + 2.8 && b.right > x - 2.8) {
                        y = std::min(y, b.top - 2);
                    }
                }
            }
            return y;
        };
        for (std::size_t k = 0; k < line.size(); ++k) {
            if (k > 0) {
                const WorldPoint a = line[k - 1], b = line[k];
                const int parts = std::max(1, int(std::ceil((b.x - a.x) / 2.6)));
                for (int i = 1; i < parts; ++i) {
                    const WorldPoint p{a.x + (b.x - a.x) * i / parts, a.y + (b.y - a.y) * i / parts};
                    if (const double most = top(p.x); p.y > most) {
                        covered.push_back({p.x, most});
                    }
                }
            }
            covered.push_back({line[k].x, std::min(line[k].y, top(line[k].x))});
        }
        double lowest = -1e9;
        for (WorldPoint& p : covered) {
            p = {std::round(p.x * 100) / 100, std::round(p.y * 100) / 100};
            lowest = std::max(lowest, p.y);
        }
        for (const House& house : made.houses) {
            lowest = std::max(lowest, house.bounds.bottom);
        }
        made.ground = {u"ridge", std::move(covered)};
        made.groundY = std::ceil(lowest + 4);
    }
    const Options& options;
    Measures m;
    Dice dice;
    Warren made;
    std::vector<Placed> houses; ///< The chain above, then the buried one.
    std::vector<Crossing> crossings;
    std::vector<Pipe> pipes;
    std::vector<Obstacle> obstacles;
    WorldPoint shift{};
    bool stuck = false;
};
} // namespace

std::string problemOf(const Options& options) {
    if (options.houses < 1 || options.houses > 8) {
        return "one to eight houses";
    }
    if (options.fewestRooms < 8 || options.mostRooms > 100 || options.mostRooms < options.fewestRooms) {
        return "eight to a hundred rooms a house, the fewest first";
    }
    if (options.routeRooms < 2 || options.routeRooms > options.fewestRooms) {
        return "a route of at least two rooms, no longer than the smallest house";
    }
    return {};
}

Warren generate(const profile::MovementProfile& her, const Options& options) {
    her.validate();
    if (const std::string problem = problemOf(options); !problem.empty()) {
        throw std::invalid_argument("A warren: " + problem);
    }
    // the first platform over a floor leaves room to walk under it, and is reached in one jump
    if (const Measures m(her); m.riseM < m.headM + .4) {
        throw std::invalid_argument(
            "A warren: with this profile no jump reaches a platform she can walk under");
    }
    return Planner(her, options).run();
}

} // namespace prkos::warren
