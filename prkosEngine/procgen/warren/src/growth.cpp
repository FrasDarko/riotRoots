// A house grown room by room.
#include "growth.hpp"

#include <algorithm>
#include <array>
#include <limits>

namespace prkos::warren {
namespace {
constexpr double same = 1e-6;
/// Two rooms of a house share a wall or lie this far apart; nothing narrower is left between them.
constexpr double slotM = 1.2;
/// Rooms that share a wall share at least this much of it, and corners closer than `stepM` are one.
constexpr double contactM = 1, stepM = .6;
/// A side that ends this near another room grows up to it.
constexpr double reachOutM = 3;

struct Size {
    double wideFrom, wideTo, tallFrom, tallTo;
};
constexpr std::array<Size, 6> sizes{{
    {4, 6.2, 3.2, 4.4}, // Cell
    {7, 13, 3.2, 3.8},  // Corridor
    {4.6, 6, 8, 15},    // Shaft
    {7, 12, 5, 8.4},    // Chamber
    {10, 16, 4.4, 6.4}, // Gallery
    {20.6, 28, 10, 17}, // Hall
}};
/// What follows on what: small rooms before large ones and large before small. By row the last room's role.
constexpr std::array<std::array<double, 6>, 6> rhythm{{
    {.24, .18, .16, .24, .18, 0},
    {.30, .02, .26, .26, .16, 0},
    {.34, .22, .02, .28, .14, 0},
    {.42, .20, .14, .10, .14, 0},
    {.44, .08, .24, .18, .06, 0},
    {.50, .22, .16, .08, .04, 0},
}};

bool near(double a, double b) {
    return std::abs(a - b) < same;
}
/// Whether two lines run side by side closer than a step, but not as one.
bool almost(double a, double b) {
    const double d = std::abs(a - b);
    return d > same && d < stepM - same;
}
/// Whether two rooms of one house can stand like this without sharing their space.
bool compatible(const Bounds& a, const Bounds& b) {
    const double x = gapX(a, b), y = gapY(a, b);
    if (x >= slotM - same || y >= slotM - same) {
        return true;
    }
    if (std::abs(x) < same) {
        return y <= -contactM + same && !almost(a.bottom, b.bottom) && !almost(a.top, b.top);
    }
    if (std::abs(y) < same) {
        return x <= -contactM + same && !almost(a.left, b.left) && !almost(a.right, b.right);
    }
    return false;
}
} // namespace

double Dice::between(double low, double high) {
    state_ += 0x9e3779b97f4a7c15ull;
    std::uint64_t z = state_;
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    z ^= z >> 31;
    return low + (high - low) * (double(z >> 11) * 0x1p-53);
}

Measures::Measures(const profile::MovementProfile& profile)
    : her(profile), height(profile.at(profile::Measure::H)), riseM(.78 * profile.at(profile::Measure::JH)),
      hatchM(.88 * profile.at(profile::Measure::JH)), headM(height + .4), doorM(1.4 * height),
      hatchWide(std::max(1.5 * height, 2.65)) {}
std::optional<double> Measures::apex(double along, double rise) const {
    using profile::Measure;
    const double most = .95 * her.at(Measure::JH);
    // up and down again takes the square roots of the two heights, at the speed of her run; a start from
    // standing costs the same length however long the jump
    const double each = her.at(Measure::JD) / (2 * std::sqrt(her.at(Measure::JH)));
    const double lost = her.at(Measure::JD) - her.at(Measure::SJD) + .55;
    for (double high = std::max(std::max(rise, 0.) + .3, her.at(Measure::MJH)); high <= most; high += .1) {
        if (each * (std::sqrt(high) + std::sqrt(high - rise)) >= along + lost) {
            return high;
        }
    }
    return std::nullopt;
}
double Measures::gap(double rise) const {
    return .5 * her.reach(std::max(rise, 0.)).value_or(0);
}

std::vector<Bounds> boxesOf(const std::vector<buildings::TunnelPoint>& line, double clearWidthM) {
    std::vector<Bounds> boxes;
    for (std::size_t k = 0; k + 1 < line.size(); ++k) {
        const WorldPoint a = line[k].at, b = line[k + 1].at;
        const double clear =
            std::max(line[k].widthM.value_or(clearWidthM), line[k + 1].widthM.value_or(clearWidthM));
        const int parts = std::max(1, int(std::ceil(std::abs(b.x - a.x))));
        for (int i = 0; i < parts; ++i) {
            const double x0 = a.x + (b.x - a.x) * i / parts, x1 = a.x + (b.x - a.x) * (i + 1) / parts;
            const double y0 = a.y + (b.y - a.y) * i / parts, y1 = a.y + (b.y - a.y) * (i + 1) / parts;
            // square to a slanting floor the clear height takes more of the vertical
            boxes.push_back({std::min(x0, x1), std::max(x0, x1), std::min(y0, y1) - 1.16 * clear - .6,
                             std::max(y0, y1) + .6});
        }
    }
    return boxes;
}

std::vector<int> GrownHouse::distances(std::size_t from) const {
    std::vector<int> rooms(cells.size(), 0);
    std::vector<std::size_t> queue{from};
    rooms[from] = 1;
    for (std::size_t i = 0; i < queue.size(); ++i) {
        for (const Link& link : links) {
            for (const auto& [here, there] : {std::pair{link.a, link.b}, std::pair{link.b, link.a}}) {
                if (here == queue[i] && rooms[there] == 0) {
                    rooms[there] = rooms[here] + 1;
                    queue.push_back(there);
                }
            }
        }
    }
    return rooms;
}

namespace {
class Grower {
public:
    Grower(const GrowthPlan& p, const Measures& measures, const std::vector<Obstacle>& o, Dice& d)
        : plan(p), m(measures), obstacles(o), dice(d) {}

    std::optional<GrownHouse> run() {
        Cell first;
        first.box = plan.entrance;
        first.role = Role::Chamber;
        if (!fits(first.box, npos)) {
            return std::nullopt;
        }
        // the way in from outside, at its floor
        const double door = plan.inwards > 0 ? first.box.left : first.box.right;
        first.free.push_back({door - 2, door + 2, first.box.bottom - m.doorM - .3, first.box.bottom});
        house.cells.push_back(first);
        while (int(house.cells.size()) < plan.rooms && idle < 150) {
            idle = add() ? 0 : idle + 1;
            if (plan.cellar && !house.descent && idle == 0 && 2 * int(house.cells.size()) >= plan.fewest) {
                openDown();
            }
        }
        if (int(house.cells.size()) < plan.fewest || halls == 0 || (plan.cellar && !house.descent)) {
            return std::nullopt;
        }
        loops();
        house.bounds = house.cells.front().box;
        for (const Cell& cell : house.cells) {
            house.bounds = {
                std::min(house.bounds.left, cell.box.left), std::max(house.bounds.right, cell.box.right),
                std::min(house.bounds.top, cell.box.top), std::max(house.bounds.bottom, cell.box.bottom)};
        }
        return std::move(house);
    }

private:
    static constexpr std::size_t npos = std::size_t(-1);
    struct Candidate {
        Bounds box{};
        Role role{};
        JointKind kind{};
        std::size_t parent = 0;
        int side = 1, up = 1;
        double at = 0; ///< A hatch's middle.
        std::vector<buildings::TunnelPoint> ramp;
        double score = -std::numeric_limits<double>::infinity();
    };

    Role nextRole(Role after) {
        const std::size_t due = house.cells.size() * 100 / std::size_t(plan.rooms);
        if ((halls == 0 && due >= 12) || (halls == 1 && due >= 48 && plan.rooms >= 30)) {
            return Role::Hall;
        }
        double roll = dice.between(0, 1);
        const auto& row = rhythm[std::size_t(after)];
        for (std::size_t k = 0; k < row.size(); ++k) {
            roll -= row[k];
            if (roll < 0) {
                return Role(k);
            }
        }
        return Role::Cell;
    }

    /// Whether a room can stand there; `partner` shares its space and is not asked.
    bool fits(const Bounds& box, std::size_t partner) const {
        Bounds in = plan.limits;
        in.bottom = std::min(in.bottom, deepest);
        if (box.left < in.left - same || box.right > in.right + same || box.top < in.top - same ||
            box.bottom > in.bottom + same) {
            return false;
        }
        for (std::size_t k = 0; k < house.cells.size(); ++k) {
            if (k != partner && !compatible(box, house.cells[k].box)) {
                return false;
            }
        }
        for (const Bounds& pipe : pipes) {
            if (gapX(box, pipe) < .5 && gapY(box, pipe) < .5) {
                return false;
            }
        }
        for (const Obstacle& o : obstacles) {
            if (gapX(box, o.box) < o.clearM && gapY(box, o.box) < o.clearM) {
                return false;
            }
        }
        return true;
    }
    /// Move a side of the box out to the nearest room it faces, when that is near.
    void growTo(Bounds& box, bool alongX, int way, std::size_t partner) const {
        double best = reachOutM + same;
        for (std::size_t k = 0; k < house.cells.size(); ++k) {
            const Bounds& o = house.cells[k].box;
            if (k == partner || (alongX ? gapY(box, o) : gapX(box, o)) > -same) {
                continue;
            }
            const double d = alongX ? (way > 0 ? o.left - box.right : box.left - o.right)
                                    : (way > 0 ? o.top - box.bottom : box.top - o.bottom);
            if (d > same && d < best) {
                best = d;
            }
        }
        if (best > reachOutM) {
            return;
        }
        (alongX ? (way > 0 ? box.right : box.left) : (way > 0 ? box.bottom : box.top)) += way * best;
    }
    std::optional<double> hatchBetween(std::size_t below, std::size_t above, const Bounds& lower,
                                       const Bounds& upper) {
        const double side = m.hatchWide / 2 + .7;
        const double from = std::max(lower.left, upper.left) + side,
                     to = std::min(lower.right, upper.right) - side;
        if (to < from) {
            return std::nullopt;
        }
        // clear of the other hatches of either room: she lands beside one and takes off under the other
        for (int tries = 0; tries < 8; ++tries) {
            const double x = onGrid(dice.between(from, to));
            const bool clear = std::ranges::none_of(house.links, [&](const Link& link) {
                const bool touches = link.a == above || link.b == above || link.a == below || link.b == below;
                return link.kind == JointKind::Hatch && touches && std::abs(link.at - x) < m.hatchWide + 1.4;
            });
            if (clear && x >= from - same && x <= to + same) {
                return x;
            }
        }
        return std::nullopt;
    }

    JointKind nextKind() {
        const double roll = dice.between(0, 1);
        return roll < .30   ? JointKind::Door
               : roll < .52 ? JointKind::Hatch
               : roll < .82 ? JointKind::Corner
                            : JointKind::Ramp;
    }
    Candidate propose(std::size_t parent, JointKind kind) {
        Candidate c;
        c.parent = parent;
        c.kind = kind;
        const Cell& from = house.cells[parent];
        const Bounds p = from.box;
        c.role = nextRole(from.role);
        // where nothing has fitted for a while, smaller rooms of the same kind are tried, and small rooms
        if (idle > 40 && c.role != Role::Hall && dice.chance(.5)) {
            c.role = Role::Cell;
        }
        Size size = sizes[std::size_t(c.role)];
        size.wideTo -= (size.wideTo - size.wideFrom) * std::min(1., idle / 50.);
        size.tallTo -= (size.tallTo - size.tallFrom) * std::min(1., idle / 50.);
        const double w = onGrid(dice.between(size.wideFrom, size.wideTo)),
                     h = onGrid(dice.between(size.tallFrom, size.tallTo));
        c.side = dice.chance(.6) ? plan.inwards : -plan.inwards;
        c.up = dice.chance(plan.climbs) ? 1 : -1;
        Bounds b{};
        const auto beside = [&](double away) {
            b.left = c.side > 0 ? p.right + away : p.left - away - w;
            b.right = b.left + w;
        };
        std::size_t partner = npos;
        switch (c.kind) {
        case JointKind::Door: {
            // the floors a step apart, or anywhere up a tall room's wall
            double off = .6 * std::round(dice.between(-4.49, 4.49));
            if (tall(p) > 7 && dice.chance(.5)) {
                off = onGrid(dice.between(2.4, tall(p) - 3.4));
            } else if (h > 7 && dice.chance(.5)) {
                off = -onGrid(dice.between(2.4, h - 3.4));
            }
            beside(0);
            b.bottom = p.bottom - off;
            b.top = b.bottom - h;
            growTo(b, true, c.side, npos);
            growTo(b, false, -1, npos);
            if (std::min(b.bottom, p.bottom) - std::max(b.top, p.top) < m.doorM + .55) {
                return c;
            }
            break;
        }
        case JointKind::Hatch: {
            const double least = m.hatchWide + 1.6;
            const double left = onGrid(dice.between(p.left - w + least, p.right - least));
            b.left = left;
            b.right = left + w;
            b.bottom = c.up > 0 ? p.top : p.bottom + h;
            b.top = b.bottom - h;
            growTo(b, true, 1, npos);
            growTo(b, true, -1, npos);
            growTo(b, false, -c.up, npos);
            break;
        }
        case JointKind::Corner: {
            const double ox = onGrid(dice.between(2.8, std::min({4.8, .45 * w, .45 * wide(p)}))),
                         oy = onGrid(dice.between(2.8, 3.4));
            if (ox < 2.8 - same || w - ox < 2.8 || wide(p) - ox < 2.8 || h - oy < 1.2 || tall(p) - oy < 1.2) {
                return c;
            }
            beside(-ox);
            b.bottom = c.up > 0 ? p.top + oy : p.bottom - oy + h;
            b.top = b.bottom - h;
            growTo(b, true, c.side, parent);
            growTo(b, false, -c.up, parent);
            partner = parent;
            break;
        }
        case JointKind::Ramp: {
            const double away = onGrid(dice.between(5, 11)), rise = (away - 2.4) * m.slope;
            const double off = onGrid(dice.sign() * dice.between(.45 * rise, rise));
            beside(away);
            b.bottom = p.bottom - off;
            b.top = b.bottom - h;
            const double s = c.side, a = c.side > 0 ? p.right : p.left, e = c.side > 0 ? b.left : b.right;
            c.ramp = {{{a - .5 * s, p.bottom}},
                      {{a + 1.2 * s, p.bottom}},
                      {{e - 1.2 * s, b.bottom}},
                      {{e + .5 * s, b.bottom}}};
            auto boxes = boxesOf(c.ramp, m.doorM);
            for (Bounds& box : boxes) {
                box.left = std::max(box.left, std::min(a, e));
                box.right = std::min(box.right, std::max(a, e));
                for (std::size_t k = 0; k < house.cells.size(); ++k) {
                    if (k != parent && gapX(box, house.cells[k].box) < .5 &&
                        gapY(box, house.cells[k].box) < .5) {
                        return c;
                    }
                }
                for (const Bounds& pipe : pipes) {
                    if (gapX(box, pipe) < .6 && gapY(box, pipe) < .6) {
                        return c;
                    }
                }
                for (const Obstacle& o : obstacles) {
                    if (gapX(box, o.box) < o.clearM && gapY(box, o.box) < o.clearM) {
                        return c;
                    }
                }
            }
            break;
        }
        }
        b = {onGrid(b.left), onGrid(b.right), onGrid(b.top), onGrid(b.bottom)};
        c.box = b;
        // nothing beyond the entrance: the way in stays open to the sky or the rock
        const Bounds& door = plan.entrance;
        if (plan.walled && (plan.inwards > 0 ? b.left < door.left - same : b.right > door.right + same)) {
            return c;
        }
        if (!fits(b, partner)) {
            return c;
        }
        if (c.kind == JointKind::Hatch) {
            const auto x = c.up > 0 ? hatchBetween(parent, npos, p, b) : hatchBetween(npos, parent, b, p);
            if (!x) {
                return c;
            }
            c.at = *x;
        }
        // Close to many rooms, in line with few.
        double contact = 0, inLine = 0;
        for (const Cell& other : house.cells) {
            const Bounds& o = other.box;
            const double x = gapX(b, o), y = gapY(b, o);
            if (std::abs(x) < same && y < 0) {
                contact -= y;
                inLine += near(b.bottom, o.bottom) + near(b.top, o.top);
            } else if (std::abs(y) < same && x < 0) {
                contact -= x;
                inLine += near(b.left, o.left) + near(b.right, o.right);
            }
        }
        c.score = .3 * contact - 1.3 * inLine + .1 * std::abs(tall(b) - tall(p)) + dice.between(0, 2.4);
        return c;
    }

    bool add() {
        const std::size_t n = house.cells.size();
        Candidate best;
        // the way of joining is chosen first: a door fits nearly everywhere and would win every time
        const JointKind kind = nextKind();
        for (int k = 0; k < 40; ++k) {
            const double roll = dice.between(0, 1);
            const std::size_t parent = roll < .5    ? n - 1
                                       : roll < .75 ? n - 1 - dice.below(std::min<std::size_t>(n, 6))
                                                    : dice.below(n);
            Candidate c = propose(parent, kind);
            if (c.score > best.score) {
                best = std::move(c);
            }
        }
        if (!(best.score > -std::numeric_limits<double>::infinity())) {
            return false;
        }
        const GrownHouse before = house;
        Cell cell;
        cell.box = best.box;
        cell.role = best.role;
        cell.steps = house.cells[best.parent].steps + 1;
        house.cells.push_back(cell);
        const bool parentFirst =
            best.kind == JointKind::Hatch ? best.up < 0 : best.side > 0; // the left one or the one above
        const std::size_t a = parentFirst ? best.parent : n, b = parentFirst ? n : best.parent;
        connect({best.kind, a, b, best.at});
        if (!usable(a, b)) {
            house = before;
            return false;
        }
        halls += best.role == Role::Hall;
        if (best.kind == JointKind::Ramp) {
            buildings::Tunnel tunnel;
            tunnel.points = best.ramp;
            tunnel.clearWidthM = m.doorM;
            tunnel.cornerRadiusM = 1.2;
            const double from = std::min(best.ramp.front().at.x, best.ramp.back().at.x),
                         to = std::max(best.ramp.front().at.x, best.ramp.back().at.x);
            for (Bounds box : boxesOf(best.ramp, m.doorM)) {
                box.left = std::max(box.left, from + .5);
                box.right = std::min(box.right, to - .5);
                if (box.right > box.left) {
                    pipes.push_back(box);
                }
            }
            house.ramps.push_back(std::move(tunnel));
            house.rampLinks.push_back(house.links.size() - 1);
        }
        return true;
    }

    /// Keep a way down out of one of the lower rooms, if one has the place for it now: what is added later
    /// keeps clear of it.
    void openDown() {
        double low = plan.entrance.bottom;
        for (const Cell& cell : house.cells) {
            low = std::max(low, cell.box.bottom);
        }
        for (int tries = 0; tries < 40; ++tries) {
            Descent d;
            d.room = dice.below(house.cells.size());
            Cell& cell = house.cells[d.room];
            const Bounds& b = cell.box;
            // how long the ramp lies open in the floor, until its ceiling is under the slab
            const double hole = (1.16 * m.doorM + 1.1) / m.slope;
            if (wide(b) < hole + 3.4) {
                continue;
            }
            // back under the house, which stretches inwards from its entrance
            d.side = (b.left + b.right) / 2 < plan.entrance.left + 24 ? 1 : -1;
            d.x = onGrid(d.side > 0 ? dice.between(b.left + 2.2, b.right - hole - .6)
                                    : dice.between(b.left + hole + .6, b.right - 2.2));
            const double near = d.x - d.side * .8, far = d.x + d.side * hole;
            d.mouth = {std::min(near, far), std::max(near, far), b.bottom - m.headM - .6, b.bottom};
            if (std::ranges::any_of(cell.free, [&](const Bounds& f) {
                    return gapX(f, d.mouth) < 0 && gapY(f, d.mouth) < 0;
                })) {
                continue;
            }
            const double down = low - b.bottom + 8;
            const auto boxes =
                boxesOf({{{d.x, b.bottom}}, {{d.x + d.side * down / m.slope, b.bottom + down}}}, m.doorM);
            const bool blocked = std::ranges::any_of(boxes, [&](const Bounds& box) {
                for (std::size_t k = 0; k < house.cells.size(); ++k) {
                    if (k != d.room && gapX(box, house.cells[k].box) < 1.2 &&
                        gapY(box, house.cells[k].box) < .8) {
                        return true;
                    }
                }
                for (const Bounds& pipe : pipes) {
                    if (gapX(box, pipe) < 1.2 && gapY(box, pipe) < .8) {
                        return true;
                    }
                }
                return std::ranges::any_of(obstacles, [&](const Obstacle& o) {
                    return gapX(box, o.box) < 1.2 && gapY(box, o.box) < 1;
                });
            });
            if (blocked) {
                continue;
            }
            cell.free.push_back(d.mouth);
            cell.holes.push_back({d.mouth.left, d.mouth.right});
            if (!furnishable(cell, m, d.room + 1)) {
                cell.free.pop_back();
                cell.holes.pop_back();
                continue;
            }
            for (Bounds box : boxes) {
                box.top = std::max(box.top, b.bottom + .4);
                if (box.bottom > box.top) {
                    pipes.push_back({box.left - .4, box.right + .4, box.top, box.bottom + .3});
                }
            }
            house.descent = d;
            deepest = low + 6;
            return;
        }
    }

    bool usable(std::size_t a, std::size_t b) const {
        return furnishable(house.cells[a], m, a + 1) && furnishable(house.cells[b], m, b + 1);
    }

    /// Join two rooms: the openings' places are kept free, and what lies over a floor becomes a port of it.
    void connect(const Link& link) {
        house.links.push_back(link);
        Cell &a = house.cells[link.a], &b = house.cells[link.b];
        switch (link.kind) {
        case JointKind::Door: {
            const double x = a.box.right, floor = std::min(a.box.bottom, b.box.bottom);
            const Bounds door{x - 1.7, x + 1.7, floor - m.doorM - .3, floor + .2};
            a.free.push_back(door);
            b.free.push_back(door);
            if (a.box.bottom > floor + same) {
                a.ports.push_back({x, 1, floor});
            } else if (b.box.bottom > floor + same) {
                b.ports.push_back({x, -1, floor});
            }
            break;
        }
        case JointKind::Hatch: {
            const double half = m.hatchWide / 2, y = a.box.bottom;
            a.holes.push_back({link.at - half, link.at + half});
            a.free.push_back({link.at - half - .9, link.at + half + .9, y - m.headM - 1.2, y});
            b.free.push_back({link.at - half - .2, link.at + half + .2, b.box.top, y + .8});
            b.ports.push_back({link.at, 1, y, true});
            break;
        }
        case JointKind::Corner: {
            Cell &high = a.box.bottom < b.box.bottom ? a : b, &low = a.box.bottom < b.box.bottom ? b : a;
            // she lands past the wall line the upper floor ends at
            const bool right = high.box.right > low.box.right;
            const double edge = right ? low.box.right : low.box.left;
            low.ports.push_back({edge, right ? 1 : -1, high.box.bottom});
            const Bounds mouth{edge - 1.7, edge + 1.7, high.box.bottom - m.headM - .4, high.box.bottom + .2};
            low.free.push_back(mouth);
            high.free.push_back(mouth);
            // over the drop there is no floor to stand a platform's column on
            high.holes.push_back({std::max(a.box.left, b.box.left), std::min(a.box.right, b.box.right)});
            high.free.push_back({std::max(a.box.left, b.box.left), std::min(a.box.right, b.box.right),
                                 high.box.top, high.box.bottom});
            break;
        }
        case JointKind::Ramp: {
            for (Cell* cell : {&a, &b}) {
                const double x = cell == &a ? a.box.right : b.box.left;
                cell->free.push_back({x - 2, x + 2, cell->box.bottom - m.doorM - .3, cell->box.bottom});
            }
            break;
        }
        }
    }

    /// A few more doors and hatches between rooms that touch but are far apart on foot.
    void loops() {
        for (std::size_t i = 0; i < house.cells.size(); ++i) {
            for (std::size_t j = 0; j < house.cells.size(); ++j) {
                if (i == j) {
                    continue;
                }
                const Bounds a = house.cells[i].box, b = house.cells[j].box;
                const bool besides = near(a.right, b.left) &&
                                     std::min(a.bottom, b.bottom) - std::max(a.top, b.top) > m.doorM + .55;
                const bool over = near(a.bottom, b.top) &&
                                  std::min(a.right, b.right) - std::max(a.left, b.left) > m.hatchWide + 1.5;
                if ((!besides && !over) || !dice.chance(.3) || house.distances(i)[j] < 6) {
                    continue;
                }
                const GrownHouse before = house;
                if (besides) {
                    // a door that opens in the middle of another room's hatch or over a high wall is left out
                    if (std::abs(a.bottom - b.bottom) < 3) {
                        connect({JointKind::Door, i, j, 0});
                    }
                } else if (tall(b) < 5) {
                    if (const auto x = hatchBetween(j, i, b, a)) {
                        connect({JointKind::Hatch, i, j, *x});
                    }
                }
                if (!usable(i, j)) {
                    house = before;
                }
            }
        }
    }

    const GrowthPlan& plan;
    const Measures& m;
    const std::vector<Obstacle>& obstacles;
    Dice& dice;
    GrownHouse house;
    std::vector<Bounds> pipes;                                ///< The ramps' own space.
    double deepest = std::numeric_limits<double>::infinity(); ///< Nothing is added under the way down.
    int halls = 0;
    int idle = 0; ///< Tries in a row that added no room.
};
} // namespace

std::optional<GrownHouse> grow(const GrowthPlan& plan, const Measures& m,
                               const std::vector<Obstacle>& obstacles, Dice& dice) {
    return Grower(plan, m, obstacles, dice).run();
}

} // namespace prkos::warren
