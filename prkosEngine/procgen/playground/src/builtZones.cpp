// The zones inside and between what is built: tunnels, a building, pairs of buildings.
#include "zones.hpp"

#include <numbers>

namespace prkos::playground {
using buildings::Wall;
using profile::Measure;

namespace {
/// How tall an entrance is: she runs through upright, with a little over her.
double entranceOf(const Course& c) {
    return 1.3 * c.height();
}
/// How a building ends at the top.
enum class Roof {
    Round, ///< As it is cast: its corners rounded away.
    Edged, ///< With a slab from face to face, whose ends are edges to jump from and to.
};
/// A building across the walkway, from its left face on, open on both sides at the ground.
void building(Course& c, double wide, double roofH, Roof roof) {
    c.edge();
    buildings::Room& room = c.room(c.x, c.x + wide, roofH, 0);
    c.entrance(room, Wall::Left, 0, entranceOf(c));
    c.entrance(room, Wall::Right, 0, entranceOf(c));
    c.windows(room, 1);
    if (roof == Roof::Edged) {
        auto& deck = c.platform({Course::at(c.x, roofH), Course::at(c.x + wide, roofH)});
        // Its ends stay whole: blended into the round corner under it, they would draw in from the face.
        deck.endRoundingM = 0;
        deck.jointRadiusM = .1;
    }
    c.x += wide;
    c.begin();
}
} // namespace

void tunnels(Course& c) {
    const double H = c.height(), JH = c.of(Measure::JH), part = 2.5 * H, taper = .8 * H;
    c.walk(c.landing());
    const Edge in = c.edge();
    const double slope = std::tan(25 * std::numbers::pi / 180), rise = .5 * JH;
    buildings::Tunnel& main = c.made.tunnels.emplace_back();
    main.id = c.id("tunnel");
    const auto on = [&](double along, double up, double clear) {
        c.x += along;
        c.h += up;
        main.points.push_back({Course::at(c.x, c.h), clear * H});
    };
    main.clearWidthM = 1.5 * H;
    // Level at three heights, narrowing between them.
    on(0, 0, 2);
    on(part, 0, 2);
    on(taper, 0, 1.5);
    on(part, 0, 1.5);
    on(taper, 0, 1.25);
    on(part, 0, 1.25);
    // Up, level and down. The clear height is square to the floor, so straight up there is a little more.
    on(taper, 0, 1.5);
    on(rise / slope, rise, 1.5);
    on(part, 0, 1.5);
    on(rise / slope, -rise, 1.5);
    on(part, 0, 1.5);
    // A hill over it, so that its ends come out of the rock.
    const double hill = rise + 1.5 * H + 2;
    c.rock(in.x + 1, in.h - bedM);
    c.rock(in.x + 1 + leastM, hill + c.dice.between(-.3, .3));
    const double middle = (in.x + c.x) / 2;
    c.rock(middle, hill + c.dice.between(0, .6));
    c.rock(c.x - 1 - leastM, hill + c.dice.between(-.3, .3));
    c.rock(c.x - 1, -bedM);
    c.reachUp(hill + 1);
    // Out of it into a jump.
    c.begin();
    c.walk(c.runway());
    const Edge from = c.edge();
    const double gap = usualRatio * c.of(Measure::JD), floor = -c.climb();
    c.pit(gap, floor);
    c.begin();
    c.test("65 % of JD", Measure::JD, usualRatio, from, {c.x, 0}, c.landing());
    c.walk(c.landing());
    // Lower than she is: a blind end beside the way, off the pit's floor.
    const double low = .95 * H, sill = .35;
    if (c.climb() >= low + sill + c.made.style.wallM + slabM + .1) {
        buildings::Tunnel& blind = c.made.tunnels.emplace_back();
        blind.id = c.id("tunnel");
        blind.clearWidthM = low;
        blind.points = {{Course::at(from.x - 2 * H, floor + sill)}, {Course::at(from.x + .2, floor + sill)}};
    } else {
        c.note("no passage lower than she is, the pit she climbs out of is too shallow for one");
    }
}

void singleBuilding(Course& c) {
    const double H = c.height(), wall = c.made.style.wallM, pit = c.climb();
    const double gap = usualRatio * c.of(Measure::JD), slab = c.stopAndGo() + c.dice.between(0, H);
    c.walk(c.landing());
    const double left = c.x;
    // The floor of the hall is broken: a slab from each wall, the gap between their edges.
    c.walk(wall + slab - indoorEndM);
    Edge from = c.edge(true);
    from.x += indoorEndM;
    const Edge to{from.x + gap, 0};
    c.x = to.x + indoorEndM;
    c.begin();
    c.walk(slab - indoorEndM + wall);
    const double right = c.x;
    const double roof = H + c.of(Measure::JH) + .6 + wall;
    buildings::Room& hall = c.room(left, right, roof, -pit);
    c.entrance(hall, Wall::Left, pit, entranceOf(c));
    c.entrance(hall, Wall::Right, pit, entranceOf(c));
    c.windows(hall, pit + 1);
    c.test("65 % of JD in a hall", Measure::JD, usualRatio, from, to, slab);
    // A ledge over each entrance, where her jump gets that high.
    const double ledge = entranceOf(c) + slabM + .3, wide = 3 * c.width();
    if (ledge <= .85 * c.bestRise()) {
        c.platform({Course::at(left + wall / 2, ledge), Course::at(left + wall + wide - indoorEndM, ledge)},
                   true);
        c.platform({Course::at(right - wall - wide + indoorEndM, ledge), Course::at(right - wall / 2, ledge)},
                   true);
    } else {
        c.note("no ledges over the entrances, her jump does not get so high");
    }
    c.walk(c.landing());
    c.edge(true);
    c.begin();
}

void twoBuildings(Course& c) {
    const double H = c.height(), JD = c.of(Measure::JD), JH = c.of(Measure::JH), wide = 3 * c.width();
    const auto extra = [&] { return c.dice.between(0, 1.5 * H); };

    // Two roofs of one height, then one half a jump higher. Steps lead up; the way below stays open through
    // the buildings, so that a missed jump leads on and back.
    const double roof = std::max(1.5 * H, entranceOf(c) + .4) + c.made.style.wallM;
    const int steps = int(std::ceil(roof / (.6 * JH)));
    const double apart = std::min(.25 * JD, 2.);
    c.walk(c.landing());
    for (int k = 1; k < steps; ++k) {
        c.stand(c.x, c.x + wide, roof * k / steps, 0);
        c.walk(wide + apart);
    }
    double length = c.stopAndGo() + extra();
    building(c, length, roof, Roof::Edged);
    Edge from{c.x, roof};
    const auto next = [&](std::string name, double gap, double rise) {
        c.walk(gap);
        const Edge to{c.x, from.h + rise};
        length = c.stopAndGo() + extra();
        building(c, length, to.h, Roof::Edged);
        c.test(std::move(name), Measure::JD, usualRatio, from, to, length);
        from = {c.x, to.h};
    };
    next("65 % of JD, roofs of one height", usualRatio * JD, 0);
    if (const auto up = c.her.reach(.5 * JH)) {
        next("65 % of the reach 0.5 JH up, roof to roof", usualRatio * *up, .5 * JH);
    } else {
        c.note("no roofs of unlike height, the profile has no reach 0.5 JH up");
    }
    c.walk(c.landing());

    // A shaft to climb by jumps off its walls: nothing stands out into it.
    const auto off = c.her[Measure::WJD], lift = c.her[Measure::WJH];
    if (off && lift) {
        const double gap = std::max(usualRatio * *off, 1.5 * c.width()), high = .5 * JH + *lift;
        building(c, c.stopAndGo() + extra(), high, Roof::Edged);
        const Edge foot{c.x, 0};
        c.walk(gap);
        length = c.stopAndGo() + extra();
        building(c, length, high, Roof::Edged);
        c.test("65 % of WJD, wall to wall", Measure::WJD, gap / *off, foot, {foot.x + gap, high}, length);
        c.walk(c.landing());
    } else {
        c.note("no shaft for wall jumps, the profile has no " + std::string(off ? "WJH" : "WJD"));
    }

    // A shaft with a platform out of one wall and the other in turn, each within a jump of the last. Under
    // the first she gets through to the door; where that is too high for her, a step stands between them.
    const double each = std::max(.6 * JH, (H + .7) / 2), first = std::max(each, H + slabM + .2);
    const bool step = first > .9 * JH;
    const auto reach = c.her.reach(each);
    if (reach && each <= .9 * JH && first - each <= .9 * JH) {
        constexpr int levels = 3;
        const double between = std::max(.5 * *reach, step ? 2 * c.width() : 0), gap = 2 * wide + between;
        const double roofH = first + levels * each;
        building(c, c.stopAndGo() + extra(), roofH, Roof::Round);
        const double left = c.x;
        c.walk(gap);
        building(c, c.stopAndGo() + extra(), roofH, Roof::Round);
        if (step) {
            const double middle = left + gap / 2, half = .75 * c.width();
            c.stand(middle - half, middle + half, first - each, 0);
        }
        for (int k = 0; k < levels; ++k) {
            const double h = first + k * each;
            const bool onLeft = k % 2 == 0;
            c.platform(onLeft ? std::vector{Course::at(left, h), Course::at(left + wide, h)}
                              : std::vector{Course::at(left + gap - wide, h), Course::at(left + gap, h)});
            if (k + 1 < levels) {
                const double a = left + wide, b = left + gap - wide;
                c.test("Facade platform " + std::to_string(k + 2), Measure::JD, between / JD,
                       {onLeft ? a : b, h}, {onLeft ? b : a, h + each}, wide);
            }
        }
        c.walk(c.landing());
    } else {
        c.note("no platforms between facades, her jump does not clear one over another");
    }
}

} // namespace prkos::playground
