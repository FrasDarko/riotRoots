// What stands in a room: platforms by what she can jump, windows and lamps by what the room is for.
#include "growth.hpp"

#include <algorithm>
#include <array>
#include <optional>

namespace prkos::warren {
namespace {
/// A slab ends this far inside a wall it hangs on.
constexpr double seatM = .1;
/// The ceiling lies this far under the line of its room, and comes down further towards the walls: a strip
/// under it keeps this far from them.
constexpr double vaultM = .35, underVaultM = 1.2;
/// The narrowest slab, and the room left beside one that does not hang on the wall.
constexpr double narrowM = 1.6, besideM = 1.4;

/// A slab as a step: its top at both ends.
struct Step {
    double left = 0, right = 0, yLeft = 0, yRight = 0, thick = .4;
    double high() const {
        return std::min(yLeft, yRight);
    }
    double low() const {
        return std::max(yLeft, yRight);
    }
    Bounds box() const {
        return {left, right, high(), low() + thick};
    }
};

class Furnisher {
public:
    Furnisher(Cell& c, const Measures& measures, Dice& d, int most)
        : cell(c), m(measures), dice(d), tried(most) {}

    bool ways(std::vector<Hop>& hops) {
        std::ranges::sort(cell.ports, [](const Port& a, const Port& b) { return a.y > b.y; });
        for (const Port& port : cell.ports) {
            if (!way(port, hops) || !std::ranges::all_of(hops, [&](const Hop& h) { return open(h); })) {
                return false;
            }
        }
        return true;
    }

    /// More slabs, each within a jump of the floor or of one that is there: spread over the room by taking,
    /// of a few that fit, the one farthest from all others.
    void more(std::vector<Hop>& hops) {
        const Bounds& b = cell.box;
        const double area = wide(b) * tall(b);
        const std::size_t wanted = cell.role == Role::Hall ? std::size_t(area / 40)
                                   : tall(b) >= 6.4        ? std::size_t(area / 44)
                                                           : 0;
        while (steps.size() < wanted) {
            std::optional<Step> best;
            Hop hop;
            double farthest = 0;
            for (int k = 0; k < 90; ++k) {
                Step s;
                const double w = dice.between(2.2, cell.role == Role::Hall ? 7 : 4.2);
                s.left = dice.between(b.left - .8, b.right - w + .8);
                s.right = s.left + w;
                s.yLeft = s.yRight = dice.between(b.top + m.headM + .5, b.bottom - m.headM - .35);
                s.thick = thickness();
                if (w > 3.8 && dice.chance(.4)) {
                    s.yRight += dice.sign() * w * dice.between(.1, .32);
                }
                const auto from = hang(s) && clear(s) && carried(s) ? reached(s) : std::nullopt;
                if (!from || !open(*from)) {
                    continue;
                }
                steps.push_back(s);
                const bool leaves = std::ranges::all_of(hops, [&](const Hop& h) { return open(h); });
                steps.pop_back();
                if (!leaves) {
                    continue;
                }
                double nearest = 1e9;
                for (const Step& o : steps) {
                    nearest = std::min(nearest, std::hypot((s.left + s.right - o.left - o.right) / 2,
                                                           1.6 * (s.high() - o.high())));
                }
                if (nearest > farthest) {
                    farthest = nearest;
                    best = s;
                    hop = *from;
                }
            }
            if (!best) {
                break;
            }
            steps.push_back(*best);
            hops.push_back(hop);
        }
    }

    void cast() {
        for (const Step& s : steps) {
            buildings::Platform p;
            p.points = {{s.left, s.yLeft}};
            if (std::abs(s.yLeft - s.yRight) > .01) {
                // level ends to stand on, the slope between them
                const double end = .18 * (s.right - s.left);
                p.points.push_back({s.left + end, s.yLeft});
                p.points.push_back({s.right - end, s.yRight});
            }
            p.points.push_back({s.right, s.yRight});
            p.thicknessM = s.thick;
            p.jointRadiusM = .5;
            p.endRoundingM = std::min(.24, s.thick / 2);
            p.supports = buildings::SupportMode::Indoors;
            cell.slabs.push_back(std::move(p));
        }
    }

private:
    double thickness() {
        return .02 * std::round(dice.between(15, 31));
    }
    double heightOf(double y) const {
        return cell.box.bottom - y;
    }
    /// The height a first step off the floor has: room to pass under it, and within a jump.
    double lowest(double thick) const {
        return m.headM + thick;
    }

    /// Keep the slab inside the room; seat it in a wall it comes near. False when too little is left of it.
    bool hang(Step& s) const {
        const Bounds& b = cell.box;
        if (s.left < b.left + besideM) {
            s.left = b.left + seatM;
        }
        if (s.right > b.right - besideM) {
            s.right = b.right - seatM;
        }
        return s.right - s.left >= narrowM && s.right - s.left <= wide(b) - besideM - seatM;
    }
    bool clear(const Step& s) const {
        const Bounds b = s.box();
        if (s.high() < cell.box.top + m.headM + .3 || b.bottom > cell.box.bottom - m.headM + 1e-9) {
            return false;
        }
        for (const Bounds& f : cell.free) {
            if (gapX(b, f) < 0 && gapY(b, f) < 0) {
                return false;
            }
        }
        for (const Step& o : steps) {
            const Bounds a = o.box();
            if (gapX(b, a) < .2 && gapY(b, a) < m.headM) {
                return false;
            }
        }
        return true;
    }
    /// Whether something can carry the slab: a wall at its end, or a column on the floor or on a slab below.
    bool carried(const Step& s) const {
        const Bounds& b = cell.box;
        if (s.left < b.left + 2 * seatM || s.right > b.right - 2 * seatM) {
            return true;
        }
        for (double x = s.left + .6; x <= s.right - .6 + 1e-9; x += .2) {
            const Step* under = nullptr;
            for (const Step& o : steps) {
                if (x > o.left - .3 && x < o.right + .3 && o.high() > s.low() &&
                    (!under || o.high() < under->high())) {
                    under = &o;
                }
            }
            const bool stands =
                under ? x > under->left + .7 && x < under->right - .7
                      : std::ranges::none_of(
                            cell.free,
                            [&](const Bounds& f) {
                                return f.bottom >= b.bottom - 1e-9 && x > f.left - .5 && x < f.right + .5;
                            });
            if (stands) {
                return true;
            }
        }
        return false;
    }
    /// Whether no slab is in the way of a jump: of her body straight up from where she stands, and along the
    /// arc to where she lands.
    bool open(const Hop& hop) const {
        const auto blocked = [&](const Bounds& body) {
            return std::ranges::any_of(steps, [&](const Step& s) {
                const auto on = [&](WorldPoint p) {
                    return p.x >= s.left && p.x <= s.right &&
                           std::abs(p.y - (p.x < (s.left + s.right) / 2 ? s.yLeft : s.yRight)) < 1e-6;
                };
                return !on(hop.from) && !on(hop.to) && gapX(s.box(), body) < 0 && gapY(s.box(), body) < 0;
            });
        };
        const double half = .4;
        if (hop.hatch) {
            return !blocked({hop.from.x - 1, hop.from.x + 1, hop.to.y, hop.from.y});
        }
        const double rise = hop.from.y - hop.to.y, along = hop.to.x - hop.from.x;
        const auto high = m.apex(std::abs(along), rise);
        if (!high ||
            blocked({hop.from.x - half, hop.from.x + half, hop.from.y - *high - m.height, hop.from.y})) {
            return false;
        }
        // the ceiling over either end keeps a jump low, and a low one short
        const auto under = [&](WorldPoint p) {
            return p.x < cell.box.left || p.x > cell.box.right ||
                   hop.from.y - *high - m.height > cell.box.top + vaultM;
        };
        if (!under(hop.from) || !under(hop.to)) {
            return false;
        }
        const double up = std::sqrt(*high), all = up + std::sqrt(*high - rise);
        for (int k = 1; k <= 12; ++k) {
            const double t = all * k / 12, x = hop.from.x + along * k / 12;
            const double feet = hop.from.y - *high + (t - up) * (t - up);
            if (blocked({x - half, x + half, feet - m.height, feet})) {
                return false;
            }
        }
        return true;
    }
    /// Whether the floor is open at `x` or beside it.
    bool holed(double x) const {
        return std::ranges::any_of(
            cell.holes, [&](const auto& hole) { return x > hole.first - .4 && x < hole.second + .4; });
    }
    /// A jump from the floor beside a slab onto its end.
    std::optional<Hop> fromFloor(const Step& s) const {
        for (const int side : {-1, 1}) {
            const double end = side < 0 ? s.left : s.right, y = side < 0 ? s.yLeft : s.yRight;
            const double x = end + side * 1.1;
            if (heightOf(y) > m.riseM || x < cell.box.left + .8 || x > cell.box.right - .8) {
                continue;
            }
            if (!holed(x)) {
                return Hop{{x, cell.box.bottom}, {end - side * .5, y}};
            }
        }
        return std::nullopt;
    }
    /// A jump from one slab's end onto the next one's.
    std::optional<Hop> between(const Step& from, const Step& to) const {
        const bool right = to.left > from.right;
        const double gap = right ? to.left - from.right : from.left - to.right;
        const double y0 = right ? from.yRight : from.yLeft, y1 = right ? to.yLeft : to.yRight;
        if (gap < .5 || y0 - y1 > m.riseM || gap > m.gap(std::max(y0 - y1, 0.)) || y1 - y0 > 3) {
            return std::nullopt;
        }
        const int way = right ? 1 : -1;
        return Hop{{(right ? from.right : from.left) - way * .4, y0},
                   {(right ? to.left : to.right) + way * .5, y1}};
    }
    std::optional<Hop> reached(const Step& s) const {
        for (const Step& o : steps) {
            if (o.low() >= s.high()) {
                if (const auto hop = between(o, s)) {
                    return hop;
                }
            }
        }
        return fromFloor(s);
    }

    /// Slabs from a port down to the floor. Tried many times over; of the first few that work the one that
    /// changes its rhythm the most is taken.
    bool way(const Port& port, std::vector<Hop>& hops) {
        const double up = heightOf(port.y);
        if (port.hatch) {
            if (up <= m.hatchM) {
                hops.push_back({{port.x, cell.box.bottom}, {port.x, port.y}, true, m.hatchWide / 2});
                return true;
            }
        } else if (up <= m.riseM) {
            // from where the floor is whole: a hatch may lie before the door
            for (const double back : {1.5, 1.1, 1.9, 2.3}) {
                const Hop hop{{port.x - port.way * back, cell.box.bottom}, {port.x + port.way * .7, port.y}};
                if (!holed(hop.from.x) && open(hop)) {
                    hops.push_back(hop);
                    return true;
                }
            }
        }
        const auto before = steps;
        std::vector<Step> best;
        std::vector<Hop> bestHops;
        double liveliest = -1;
        for (int tries = 0, found = 0; tries < tried && found < 4; ++tries) {
            steps = before;
            std::vector<Hop> made;
            const auto life = descend(port, made);
            const auto clearOf = [&](const Hop& h) { return open(h); };
            if (!life || !std::ranges::all_of(made, clearOf) || !std::ranges::all_of(hops, clearOf) ||
                !std::all_of(steps.begin() + std::ptrdiff_t(before.size()), steps.end(),
                             [&](const Step& s) { return carried(s); })) {
                continue;
            }
            ++found;
            if (*life > liveliest) {
                liveliest = *life;
                best = steps;
                bestHops = made;
            }
        }
        steps = liveliest < 0 ? before : best;
        hops.insert(hops.end(), bestHops.begin(), bestHops.end());
        return liveliest >= 0;
    }

    /// One try. @return How lively it is, or nothing when it does not reach the floor.
    std::optional<double> descend(const Port& port, std::vector<Hop>& made) {
        Step s;
        s.thick = thickness();
        const double least = lowest(s.thick);
        const double up = heightOf(port.y);
        double rise = dice.between(1.7, port.hatch ? m.hatchM - .2 : m.riseM);
        // the first slab stands at a height the floor or a further slab leads up to
        rise = std::min(rise, up - least);
        if (rise < .3) {
            return std::nullopt;
        }
        s.yLeft = s.yRight = port.y + rise;
        const double w = dice.between(1.8, std::min(5., .5 * wide(cell.box)));
        if (port.hatch) {
            s.left = port.x - 1 - dice.between(0, std::max(0., w - 2));
            s.right = std::max(port.x + 1, s.left + w);
        } else {
            const double nearEnd = port.x - port.way * (.25 + dice.between(.2, std::min(2.2, m.gap(rise))));
            s.left = port.way > 0 ? nearEnd - w : nearEnd;
            s.right = s.left + w;
            // it must not hang on the wall she climbs past
            if (port.way > 0 ? s.right > cell.box.right - .4 : s.left < cell.box.left + .4) {
                return std::nullopt;
            }
        }
        const double wanted = port.way > 0 ? s.right : s.left;
        if (!hangBut(s, port) || !clear(s)) {
            return std::nullopt;
        }
        if (port.hatch) {
            made.push_back({{port.x, s.yLeft}, {port.x, port.y}, true, m.hatchWide / 2});
        } else {
            made.push_back({{wanted - port.way * .4, s.yLeft}, {port.x + port.way * .7, port.y}});
        }
        steps.push_back(s);
        double life = 0, lastWidth = s.right - s.left;
        for (int k = 0; k < 9; ++k) {
            const Step from = steps.back();
            // a slab that is there already may lead on, or the floor
            if (const auto hop = heightOf(from.high()) <= m.riseM ? fromFloor(from) : std::nullopt) {
                made.push_back(*hop);
                return life;
            }
            for (std::size_t i = 0; i + 1 < steps.size(); ++i) {
                if (steps[i].low() > from.high() + .3) {
                    if (const auto hop = between(steps[i], from)) {
                        made.push_back(*hop);
                        return life + .5;
                    }
                }
            }
            Step next;
            next.thick = thickness();
            const double left = heightOf(from.high()) - lowest(next.thick);
            const double fall = left < 1.5           ? left
                                : left < m.riseM + 1 ? std::min(left, dice.between(1.5, m.riseM))
                                                     : dice.between(1.6, m.riseM);
            if (fall < .2) {
                return std::nullopt;
            }
            next.yLeft = next.yRight = from.high() + fall;
            const double away = dice.between(.55, std::min(2.8, m.gap(fall)));
            const double broad = dice.between(1.7, std::min(5.4, .5 * wide(cell.box)));
            const int side = dice.sign();
            next.left = side > 0 ? from.right + away : from.left - away - broad;
            next.right = next.left + broad;
            const double nearEnd = side > 0 ? next.left : next.right;
            if (!hang(next) || std::abs((side > 0 ? next.left : next.right) - nearEnd) > 1e-9 ||
                !clear(next)) {
                return std::nullopt;
            }
            const auto hop = between(next, from);
            if (!hop) {
                return std::nullopt;
            }
            made.push_back(*hop);
            life += std::abs(broad - lastWidth) * .3 + away * .3 + std::abs(fall - 2);
            lastWidth = broad;
            steps.push_back(next);
        }
        return std::nullopt;
    }
    /// As hang(), but the end beside the wall she climbs past stays where it is.
    bool hangBut(Step& s, const Port& port) const {
        const double left = s.left, right = s.right;
        if (!hang(s)) {
            return false;
        }
        if (!port.hatch) {
            (port.way > 0 ? s.right : s.left) = port.way > 0 ? right : left;
        }
        return s.right - s.left >= narrowM;
    }

    Cell& cell;
    const Measures& m;
    Dice& dice;
    int tried; ///< How often a way is thrown before it counts as not there.
    std::vector<Step> steps;
};
} // namespace

bool furnish(Cell& cell, const Measures& m, Dice& dice, std::vector<Hop>& hops) {
    // the ports in one order may leave no room for the last way; another throw does
    for (int k = 0; k < 60; ++k) {
        Furnisher f(cell, m, dice, 1200);
        std::vector<Hop> made;
        if (f.ways(made)) {
            f.more(made);
            f.cast();
            hops.insert(hops.end(), made.begin(), made.end());
            return true;
        }
    }
    return false;
}
bool furnishable(const Cell& cell, const Measures& m, std::uint64_t seed) {
    Cell copy = cell;
    Dice dice(seed);
    std::vector<Hop> hops;
    return Furnisher(copy, m, dice, 500).ways(hops);
}

void dress(Cell& cell, buildings::Room& room, bool buried, Dice& dice, std::vector<Lamp>& lamps) {
    using buildings::WindowKind;
    const Bounds b = cell.box;
    const double w = wide(b), h = tall(b);
    const auto window = [&](WindowKind kind, Bounds at, double radius, double organic) {
        auto made = buildings::windowOf(kind, at);
        made.seed = std::uint32_t(dice.below(100000));
        made.radiusM = radius;
        made.organic = organic;
        room.windows.push_back(made);
    };
    const auto row = [&](int count, double broad, double top, double bottom, double radius) {
        const double each = (w - 1.6) / count;
        for (int k = 0; k < count; ++k) {
            const double x = b.left + .8 + each * (k + .5), half = std::min(broad, each - .5) / 2;
            window(WindowKind::Plain, {x - half, x + half, top, bottom}, radius, dice.between(.1, .3));
        }
    };
    if (buried) {
        if (cell.role == Role::Chamber || cell.role == Role::Hall) {
            window(WindowKind::Vent, {b.left + 1, b.right - 1, b.top + 1, b.top + .55 * h}, .4, .5);
        }
    } else {
        switch (cell.role) {
        case Role::Hall: {
            constexpr std::array kinds{WindowKind::LongSpan, WindowKind::BranchNetwork, WindowKind::Honeycomb,
                                       WindowKind::Mosaic};
            const double aside = dice.between(2, .22 * w);
            window(kinds[dice.below(kinds.size())],
                   {b.left + aside, b.right - dice.between(2, .22 * w), b.top + (h > 12 ? 3.2 : 1.4),
                    b.bottom - dice.between(1.1, .3 * h)},
                   1.6, .5);
            if (h > 12) {
                window(WindowKind::Clerestory, {b.left + 1.6, b.right - 1.6, b.top + .9, b.top + 2.6}, .4,
                       .4);
            }
            break;
        }
        case Role::Gallery:
            if (dice.chance(.5)) {
                row(int(w / 2.6), 1.5, b.top + .9, b.bottom - .8, .75);
            } else if (dice.chance(.6)) {
                window(WindowKind::Honeycomb, {b.left + 1.2, b.right - 1.2, b.top + 1, b.bottom - 1}, 1.2,
                       .5);
            }
            break;
        case Role::Chamber:
            if (dice.chance(.4)) {
                window(WindowKind::Mosaic, {b.left + 1, b.right - 1, b.top + 1, b.bottom - 1}, .7, .8);
            } else if (dice.chance(.5)) {
                row(2, 1.9, b.top + 1, b.bottom - 1, .9);
            }
            break;
        case Role::Shaft:
            if (dice.chance(.7)) {
                const int count = std::max(2, int(h / 4));
                for (int k = 0; k < count; ++k) {
                    const double y = b.top + 1.2 + (h - 2) * k / count,
                                 x = (b.left + b.right) / 2 + (k % 2 ? .6 : -.6);
                    window(WindowKind::Plain, {x - .55, x + .55, y, y + .55 * h / count}, .5, .25);
                }
            }
            break;
        case Role::Corridor:
            if (dice.chance(.35)) {
                window(WindowKind::Clerestory, {b.left + 1, b.right - 1, b.top + .7, b.top + 2}, .35, .4);
            }
            break;
        case Role::Cell:
            if (dice.chance(.4)) {
                row(w > 5 && dice.chance(.5) ? 2 : 1, 1.6, b.top + .8, b.bottom - .8, .7);
            }
            break;
        }
    }
    // Lamps: a strip under the ceiling, clear of the hatches in it, and under some platforms.
    const auto strip = [&](double x, double y, double broad, double strength, double reach, double aside) {
        const Bounds at{x - broad / 2 - .15, x + broad / 2 + .15, y - .2, y + .2};
        if (at.left < b.left + aside || at.right > b.right - aside) {
            return false;
        }
        for (const Bounds& f : cell.free) {
            if (gapX(at, f) < 0 && gapY(at, f) < 0) {
                return false;
            }
        }
        for (const auto& slab : cell.slabs) {
            const double top = std::min(slab.points.front().y, slab.points.back().y),
                         bottom = std::max(slab.points.front().y, slab.points.back().y) + slab.thicknessM;
            if (gapX(at, {slab.points.front().x, slab.points.back().x, top, bottom}) < 0 && at.bottom > top &&
                at.top < bottom + .05) {
                return false;
            }
        }
        lamps.push_back({{x, y}, broad, strength, reach});
        return true;
    };
    const bool lit = !room.windows.empty() && !buried;
    if (cell.role == Role::Hall) {
        for (int k = 0; k < 3; ++k) {
            strip(b.left + w * (k + 1) / 4, b.top + 1, 2.4, 1.7, std::clamp(.85 * h, 7., 12.), underVaultM);
        }
        // the ceiling's light is thin at the floor of a hall: a strip on the wall over head height on either
        // side of the middle
        for (const int side : {-1, 1}) {
            for (const double share : {.12, .2, .28, .36}) {
                if (strip(b.left + (.5 + side * share) * w, b.bottom - 3, 1.6, 1.4, 5.5, underVaultM)) {
                    break;
                }
            }
        }
    } else if (!lit || h > 6 || dice.chance(.4)) {
        const double broad = std::min({2.2, .4 * w, w - 2 * underVaultM - .4});
        for (const double share : {.5, .28, .72, .18, .82}) {
            if (strip(b.left + share * w, b.top + (h > 6 ? .9 : .6), broad, buried ? 1.5 : 1.25,
                      std::clamp(h, 4.4, 6.), underVaultM)) {
                break;
            }
        }
    }
    if (h > 7) {
        for (std::size_t k = dice.below(2); k < cell.slabs.size(); k += 2) {
            const auto& p = cell.slabs[k];
            const double x = (p.points.front().x + p.points.back().x) / 2;
            const double under = std::max(p.points.front().y, p.points.back().y) + p.thicknessM + .35;
            strip(x, under, std::min(1.6, .5 * (p.points.back().x - p.points.front().x)), 1.15, 4.6, .5);
        }
    }
}

} // namespace prkos::warren
