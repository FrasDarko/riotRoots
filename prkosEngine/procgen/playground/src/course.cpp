#include "course.hpp"

#include <array>
#include <limits>

namespace prkos::playground {
using profile::Measure;

Dice::Dice(std::uint32_t seed, Zone zone) : state_(seed * 0x9e3779b97f4a7c15ull + std::uint64_t(zone) + 1) {}

double Dice::between(double low, double high) {
    // splitmix64
    state_ += 0x9e3779b97f4a7c15ull;
    std::uint64_t z = state_;
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    z ^= z >> 31;
    return low + (high - low) * (double(z >> 11) * 0x1p-53);
}

Course::Course(Playground& m, const profile::MovementProfile& p, const Options& o, Zone which, double from)
    : made(m), her(p), options(o), zone(which), dice(o.seed, which), x(from), start(from) {}

double Course::runway() const {
    return std::max(2 * height(), 1.5 * of(Measure::AD) + width());
}
double Course::landing() const {
    return std::max(3 * width(), of(Measure::BD) + width());
}
double Course::bestRise() const {
    return std::max(of(Measure::JH), her[Measure::DJH].value_or(0));
}
double Course::climb() const {
    return std::min(2 * height(), .75 * bestRise());
}

void Course::begin(std::optional<double> height) {
    h = height.value_or(h);
    slab = {at(x, h)};
    if (h > lastH) {
        rock(x, lastH - bedM); // a step up: the rock rises behind its face
    }
    rock(x + bankTopM, h - bedM);
}

void Course::walk(double length, double rise, bool spanned) {
    // Under a slope the rock breaks into steps: its line lies deeper there.
    const double bed = bedM + std::min(std::abs(rise) / length, 1.) * .35;
    if (!spanned) {
        rockOn(x + .1, h - bed);
        if (rise != 0) {
            rockOn(x + length - .1, h + rise - bed);
        }
    }
    x += length;
    h += rise;
    slab.push_back(at(x, h));
    top = std::max(top, h);
}

Edge Course::edge(bool indoors) {
    if (slab.size() > 1) {
        platform(slab, indoors);
    }
    slab.clear();
    rock(x - bankTopM, h - bedM);
    lastH = h;
    return {x, h};
}

void Course::pit(double width, double floorH) {
    pitFrom(floorH);
    x += width;
    pitTo(x, floorH);
}

void Course::pitFrom(double floorH) {
    rock(x - bankFootM, floorH);
    bottom = std::min(bottom, floorH);
}

void Course::pitTo(double farX, double floorH) {
    rock(farX + bankFootM, floorH);
    lastH = std::numeric_limits<double>::infinity(); // its face is drawn: nothing rises to it
}

void Course::island(double wide, double height, double groundH) {
    stand(x, x + wide, height, groundH);
    x += wide;
}

void Course::stand(double left, double right, double height, double groundH) {
    top = std::max(top, height);
    platform({at(left, height), at(right, height)});
    if (right - left >= columnWideM && height - slabM - groundH >= columnHighM) {
        return;
    }
    // Thick slabs on one another, the last one in the ground, a little behind the ends of the one walked on.
    constexpr double thickest = 2, behindM = .1;
    for (double up = height - slabM, foot = groundH - strayM; up > foot + .1;) {
        auto& block = platform({at(left + behindM, up), at(right - behindM, up)});
        block.thicknessM = std::clamp(up - foot, .2, thickest);
        block.endRoundingM = 0;
        up -= block.thicknessM;
    }
}

void Course::rock(double atX, double height) {
    auto& line = made.ground.front().points;
    while (!line.empty() && line.back().x > atX - leastM + 1e-9) {
        line.pop_back();
    }
    line.push_back(at(atX, height));
}

void Course::rockOn(double atX, double height) {
    const auto& line = made.ground.front().points;
    if (line.empty() || atX >= line.back().x + leastM) {
        rock(atX, height);
    }
}

void Course::test(std::string name, Measure measure, double ratio, Edge from, Edge to, double landingM) {
    made.tests.push_back({zone, std::move(name), measure, ratio, at(from.x, from.h), at(to.x, to.h),
                          std::abs(to.x - from.x), to.h - from.h, landingM});
}

void Course::note(const std::string& what) {
    made.notes.push_back(std::string(nameOf(zone)) + ": " + what);
}

Area Course::area() const {
    return {zone, {start, x, -(top + height()), -(bottom - 1)}};
}

Id Course::id(const char* what) {
    return idFromText(
        std::string(what) + "-" +
        std::to_string(made.platforms.size() + made.rooms.size() + made.tunnels.size() + made.ground.size()));
}

buildings::Platform& Course::platform(std::vector<WorldPoint> line, bool indoors) {
    using buildings::SupportMode;
    buildings::Platform& p = made.platforms.emplace_back();
    p.id = id("slab");
    p.points = std::move(line);
    p.thicknessM = slabM;
    p.supports = !options.visuals ? SupportMode::None : indoors ? SupportMode::Indoors : SupportMode::Auto;
    return p;
}

buildings::Room& Course::room(double left, double right, double roofH, double floorH) {
    const double half = made.style.wallM / 2; // a side wall stands half inside the room's rectangle
    buildings::Room& r = made.rooms.emplace_back();
    r.id = id("room");
    r.bounds = {left + half, right - half, -roofH, -floorH};
    top = std::max(top, roofH);
    bottom = std::min(bottom, floorH);
    return r;
}

void Course::entrance(const buildings::Room& room, buildings::Wall wall, double overFloor, double tall) {
    buildings::Opening o{buildings::OpeningKind::Entrance, room.id, {}, wall};
    o.at = overFloor;
    o.size = tall;
    made.openings.push_back(o);
}

void Course::windows(buildings::Room& room, double clearM) {
    using buildings::WindowKind;
    constexpr std::array kinds{WindowKind::Mosaic, WindowKind::Honeycomb, WindowKind::BranchNetwork,
                               WindowKind::LongSpan};
    const auto& b = room.bounds;
    const Bounds free{b.left + 1, b.right - 1, b.top + made.style.wallM + .6, b.bottom - clearM};
    // (thrown without visuals too: what is laid out next must not depend on them)
    const double kind = dice.between(0, double(kinds.size()));
    if (options.visuals && free.right - free.left >= 1.5 && free.bottom - free.top >= 1) {
        room.windows.push_back(buildings::windowOf(kinds[std::size_t(kind)], free));
        room.windows.back().seed = options.seed;
    }
}

} // namespace prkos::playground
