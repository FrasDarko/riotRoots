// The zones in the open: the ground itself, canyons, caves, bridges and platforms.
#include "zones.hpp"

#include <numbers>

namespace prkos::playground {
using profile::Measure;

namespace {
std::string percent(double ratio) {
    return std::to_string(int(std::lround(ratio * 100))) + " %";
}
std::string level(double share) {
    return share == .25 ? "0.25 JH" : share == .5 ? "0.5 JH" : "0.75 JH";
}
double slopeOf(double deg) {
    return std::tan(deg * std::numbers::pi / 180);
}
} // namespace

void terrain(Course& c) {
    const double H = c.height(), JH = c.of(Measure::JH);
    // Level, to reach full speed on and to stop.
    c.walk(c.runway() + c.of(Measure::AD) + c.stopAndGo());
    // Two waves, the second higher, each as long as three of her.
    const double wave = 3 * H;
    constexpr int parts = 8;
    const auto waveAt = [](int k) { return std::sin(2 * std::numbers::pi * k / parts); };
    for (const double share : {.1, .25}) {
        for (int k = 0; k < parts; ++k) {
            c.walk(wave / parts, share * JH * (waveAt(k + 1) - waveAt(k)));
        }
    }
    c.walk(c.landing());
    // A hill: up by steps, each on a slab of its own, down by slopes. Where the steps are not high enough for
    // the slopes, a slope leads up to them.
    const double along = 2.5 * H, gentle = along * (slopeOf(5) + slopeOf(15));
    const double missing = gentle + along * slopeOf(30) - 1.5 * JH;
    if (missing > 0) {
        c.walk(missing / slopeOf(15), missing);
        c.walk(c.landing());
    }
    for (const double share : {.25, .5, .75}) {
        const Edge below = c.edge();
        c.begin(below.h + share * JH);
        c.walk(c.runway());
        c.test("Step of " + level(share), Measure::JH, share, below, {below.x, below.h + share * JH},
               c.runway());
    }
    c.walk((c.h - gentle) / slopeOf(30), gentle - c.h);
    c.walk(along, -along * slopeOf(15));
    c.walk(along, -c.h);
    c.walk(c.landing());
    // The rock itself, as the Terrain tool makes it.
    c.edge();
    const double from = c.x, high = std::min(.25 * JH, 1.) / 2;
    c.rock(from - bankFootM, 0);
    for (int k = 1; k < 2 * parts; ++k) {
        c.rock(from + wave * k / parts, high * waveAt(k));
    }
    c.x = from + 2 * wave;
    c.rock(c.x + bankFootM, 0);
    c.begin();
    c.walk(c.landing());
}

void canyons(Course& c) {
    const double JH = c.of(Measure::JH);
    const auto cross = [&](std::string name, Measure measure, double ratio, double gap, double rise) {
        c.walk(c.runway());
        const Edge from = c.edge();
        // The floor: no deeper than she climbs out of on the higher side, and a step under the lower one.
        c.pit(gap,
              std::min(std::max(from.h, from.h + rise) - c.climb(), std::min(from.h, from.h + rise) - .6));
        c.begin(from.h + rise);
        const Edge to{c.x, c.h};
        c.walk(c.landing());
        c.test(std::move(name), measure, ratio, from, to, c.landing());
    };
    cross(percent(usualRatio) + " of JD", Measure::JD, usualRatio, usualRatio * c.of(Measure::JD), 0);
    const auto up = c.her.reach(.5 * JH), down = c.her.reach(-.5 * JH);
    if (up && down) {
        cross(percent(usualRatio) + " of the reach 0.5 JH up", Measure::JD, usualRatio, usualRatio * *up,
              .5 * JH);
        cross(percent(usualRatio) + " of the reach 0.5 JH down", Measure::JD, usualRatio, usualRatio * *down,
              -.5 * JH);
    } else {
        c.note("no canyon with sides of unlike height, the profile has no reach 0.5 JH up and down");
    }
    if (const auto far = c.her[Measure::DJD]) {
        cross(percent(usualRatio) + " of DJD", Measure::DJD, usualRatio, usualRatio * *far, 0);
    } else {
        c.note("no canyon for a double jump, the profile has no DJD");
    }
}

void caves(Course& c) {
    const double JH = c.of(Measure::JH), H = c.height();
    const double terrace = .5 * JH;
    // Over the terrace inside she still has her whole jump, and her height, free.
    const double hollow = .6, passage = H + JH + terrace + hollow + strayM;
    if (passage > highestPassageM) {
        c.note("no cave, a full jump in it needs a higher one than the rock can have");
        c.walk(c.landing());
        return;
    }
    const double gap = .5 * c.of(Measure::JD);
    const double mouth = c.stopAndGo(), top = c.stopAndGo();
    const double length = 2 * mouth + 2 * top + gap;
    c.walk(c.landing());
    c.edge();
    const double from = c.x;
    // The floor, uneven between the terraces and the mouths.
    const double pace = 2, phase = c.dice.between(0, 6.28), second = c.dice.between(0, 6.28);
    const auto uneven = [&](double along) {
        const double ends = std::clamp(std::min(along, length - along) / 3, 0., 1.);
        const double middle = std::abs(along - length / 2) < gap / 2 + 1.2 ? -hollow : 0; // under the gap
        return middle + ends * (.22 * std::sin(along * .55 + phase) + .13 * std::sin(along * 1.2 + second));
    };
    c.rock(from - bankFootM, 0);
    for (double along = pace; along < length - .5; along += pace) {
        c.rock(from + along, uneven(along));
    }
    c.rock(from + length + bankFootM, 0);
    // The rock above it, its top uneven in its own way.
    Path roof{u"cave-top", {}};
    const double over = passage + 2.4, third = c.dice.between(0, 6.28);
    for (int k = 0; k <= 6; ++k) {
        const double along = 1.5 + (length - 3) * k / 6;
        roof.points.push_back(Course::at(from + along, over + .6 * std::sin(1.7 * k + third)));
    }
    c.made.ground.push_back(std::move(roof));
    c.made.passageM = passage;
    c.reachUp(over + 1);
    // Two terraces with a gap between them.
    c.x = from + mouth;
    const Edge left{c.x + top, terrace};
    c.island(top, terrace, 0);
    c.gap(gap);
    const Edge right{c.x, terrace};
    c.island(top, terrace, 0);
    c.test("50 % of JD under a ceiling", Measure::JD, .5, left, right, top);
    c.x = from + length;
    c.begin();
    c.walk(c.landing());
}

void bridges(Course& c) {
    const double G = usualRatio * c.of(Measure::JD), floor = -c.climb();
    // The rhythm of running on: she is in the air for JT and on the ground for a little, at full speed.
    double onGround = .3, P = 0;
    for (; P < 3 * c.width() && onGround < 3; onGround += .1) {
        P = c.of(Measure::RS) * (c.of(Measure::JT) + onGround) - G;
    }
    P = std::max(P, 3 * c.width());
    c.walk(c.runway());
    // Whole.
    const double whole = P + G;
    c.rock(c.x - bankTopM, -bedM);
    c.pitFrom(floor);
    c.walk(whole, 0, true);
    c.pitTo(c.x, floor);
    c.rock(c.x + bankTopM, -bedM);
    c.walk(c.landing() + std::max(0., c.runway() - P));
    // Even gaps: as many platforms as fit between the banks, what is left at the ends.
    const double length = std::ceil(4 * P + 3 * G);
    const Fit even = fit(length, P, G);
    c.walk(even.restM / 2 + P);
    const auto jump = [&](double gap, double ratio, bool last) {
        const Edge from{c.x, 0};
        c.gap(gap);
        const Edge to{c.x, 0};
        if (last) {
            c.begin(0);
            c.walk(P);
        } else {
            c.island(P, 0, floor);
        }
        c.test(percent(ratio) + " of JD", Measure::JD, ratio, from, to, P);
    };
    c.edge();
    c.pitFrom(floor);
    for (int k = 1; k < even.platforms; ++k) {
        const bool last = k + 1 == even.platforms;
        if (last) {
            c.pitTo(c.x + G, floor);
        }
        jump(G, usualRatio, last);
    }
    c.walk(even.restM / 2 + std::max(0., c.stopAndGo() - P));
    // Growing gaps.
    c.edge();
    c.pitFrom(floor);
    const auto samples = c.options.ratios.few(4);
    for (const double ratio : samples) {
        const bool last = ratio == samples.back();
        const double gap = ratio * c.of(Measure::JD);
        if (last) {
            c.pitTo(c.x + gap, floor);
        }
        jump(gap, ratio, last);
    }
    c.walk(c.landing());
}

void platforms(Course& c) {
    const double JD = c.of(Measure::JD), JH = c.of(Measure::JH), floor = -c.climb();
    const double P = c.stopAndGo();
    const auto next = [&](std::string name, Measure measure, double ratio, double gap, double width) {
        const Edge from{c.x, 0};
        c.gap(gap);
        const Edge to{c.x, 0};
        c.island(width, 0, floor);
        c.test(std::move(name), measure, ratio, from, to, width);
    };
    c.walk(c.runway());
    c.edge();
    c.pitFrom(floor);
    // Only the gap changes.
    for (const double ratio : c.options.ratios.samples()) {
        next(percent(ratio) + " of JD", Measure::JD, ratio, ratio * JD, P);
    }
    // Only the landing: after one too short to run up on, a jump from standing to the next run-up.
    const auto standing = c.her[Measure::SJD];
    const double back = usualRatio * (standing ? *standing : .5 * JD);
    for (const int widths : {8, 4, 2, 1}) {
        const double width = widths * c.width();
        next("A landing of " + std::to_string(widths) + " W", Measure::JD, usualRatio, usualRatio * JD,
             width);
        if (width < P) {
            next(percent(usualRatio) + (standing ? " of SJD" : " of half JD"),
                 standing ? Measure::SJD : Measure::JD, usualRatio, back, P);
        }
    }
    // Only the height, the gap what the highest allows: up twice and down at once, each the other way round
    // when she comes back.
    const auto highest = c.her.reach(.75 * JH);
    if (highest) {
        const double gap = usualRatio * *highest;
        double h = 0;
        for (const double share : {.25, .5, -.75}) {
            const Edge from{c.x, h};
            c.gap(gap);
            h += share * JH;
            const Edge to{c.x, h};
            c.island(P, h, floor);
            const std::string by = level(std::abs(share));
            c.test(by + (share > 0 ? " higher" : " lower"), Measure::JH, std::abs(share), from, to, P);
            c.test(by + (share > 0 ? " lower" : " higher") + ", back", Measure::JH, std::abs(share), to, from,
                   P);
        }
    } else {
        c.note("no landings of another height, the profile has no reach 0.75 JH up");
    }
    const double gap = usualRatio * JD;
    c.pitTo(c.x + gap, floor);
    const Edge from{c.x, 0};
    c.gap(gap);
    c.begin(0);
    const Edge to{c.x, 0};
    c.walk(c.landing());
    c.test(percent(usualRatio) + " of JD", Measure::JD, usualRatio, from, to, c.landing());
}

} // namespace prkos::playground
