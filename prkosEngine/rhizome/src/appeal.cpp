#include "prkos/rhizome/appeal.hpp"
#include "gate.hpp"
#include <algorithm>
#include <array>
#include <cmath>

namespace prkos::rhizome {
namespace {
/// How much a surface counts by what it is, by Exposure.
constexpr std::array<double, exposureCount> base{1, .95, .90, .85, .80, .55, .45, .35, .30, .15, .50};
/// What the worth is made of: what it is, how far it faces the viewer, whether it lies behind the characters.
constexpr double ofBase = .70, ofFacing = .20, ofDepth = .10;
/// What can not be seen at all is worth no more than this.
constexpr double hiddenMost = .20;
/// The plane characters move in is no edge: from so far before it to as far behind it, metres.
constexpr double aroundPlaneM = .5;

/// What lies beyond the next surface is worth so much less for every metre across it.
constexpr double lostPerM = .05;

double weightOf(Exposure what) {
    return base[std::size_t(what)];
}
/// 0 up to `from`, 1 from `to` on, without a corner between.
double eased(double x, double from, double to) {
    const double t = std::clamp((x - from) / (to - from), 0., 1.);
    return t * t * (3 - 2 * t);
}
std::uint8_t packed(double worth) {
    return std::uint8_t(std::lround(std::clamp(worth, 0., 1.) * 255));
}
} // namespace

std::string_view nameOf(Exposure what) {
    constexpr std::array<std::string_view, exposureCount> names{
        "rear wall", "window frame", "visible rib", "corner behind", "front of the mass", "underside", "top",
        "roof",      "side",         "hidden",      "unknown"};
    return names[std::size_t(what)];
}

View View::of(const Perspective& perspective) {
    // What lies a metre deeper is drawn `rise` higher: that is the way the eye looks.
    return {math::normalized(Vec3{0, -perspective.rise, -1}), {0, 0, 1}, perspective.gameplayDepthM()};
}

void Appeal::setView(const View& view) {
    if (!(view == view_)) {
        view_ = view;
        kept_.clear();
    }
}

Appeal::Of Appeal::at(Role role, Vec3 at, Vec3 normal) const {
    const double facing = math::dot(normal, view_.toViewer);
    // A floor, seen from a little above, does not face the viewer by that yet.
    const double turned = eased(facing, .2, .7);
    double hidden = eased(-facing, .2, .7);
    const double behind = eased(math::dot(at, view_.into) - view_.planeM, -aroundPlaneM, aroundPlaneM);
    // What it is where it runs back from the viewer, and what where it turns towards them: behind the
    // characters into the wall there, before them round its own front edge, which makes it no better. A
    // narrow edge that did would keep whatever grows along it.
    auto along = Exposure::Side, towards = Exposure::Cove;
    double flat = weightOf(along), full = 0;
    switch (role) {
    case Role::Rear:
        towards = along = Exposure::RearWall;
        break;
    case Role::Front:
        towards = along = Exposure::Front;
        break;
    case Role::Frame:
        towards = Exposure::Frame;
        break;
    case Role::Rib:
    case Role::Joint:
        towards = Exposure::Rib;
        break;
    case Role::Floor:
        along = Exposure::Top;
        flat = weightOf(along);
        break;
    case Role::Ceiling:
        along = Exposure::Underside;
        flat = weightOf(along);
        break;
    case Role::Wall:
        break;
    case Role::Outside: {
        const double roof = eased(-normal.y, .4, .8), under = eased(normal.y, .4, .8);
        along = roof > .5 ? Exposure::Roof : Exposure::Side;
        flat = std::lerp(flat, weightOf(Exposure::Roof), roof);
        hidden = std::max(hidden, under * (1 - turned));
        break;
    }
    case Role::Panel:
        towards = along = Exposure::Other;
        break;
    }
    if (towards == along) {
        flat = full = weightOf(along);
    } else if (towards == Exposure::Cove) {
        full = std::lerp(flat, weightOf(towards), behind);
        towards = behind > .5 ? towards : along;
    } else {
        full = weightOf(towards);
    }
    const double what = std::lerp(std::lerp(flat, full, turned), weightOf(Exposure::Hidden), hidden);
    const double worth = ofBase * what + ofFacing * std::max(0., facing) + ofDepth * behind;
    return {hidden > .5   ? Exposure::Hidden
            : turned > .5 ? towards
                          : along,
            std::clamp(std::min(worth, std::lerp(1, hiddenMost, hidden)), 0., 1.)};
}
Appeal::Of Appeal::at(const Surfaces& surfaces, const SurfaceRef& place, const Evaluation& here) const {
    const auto& where = surfaces.placement(place.instance);
    return at(surfaces.shape(place.instance).patches[place.patch].role, where.toLevel(here.at),
              where.turned(here.normal));
}

void Appeal::ready(const Surfaces& surfaces, Instance instance) {
    if (instance.index >= kept_.size()) {
        kept_.resize(instance.index + 1);
    }
    auto& kept = kept_[instance.index];
    const auto& where = surfaces.placement(instance);
    if (kept.instance == instance && kept.turnRad == where.turnRad && kept.depthM == where.at.z) {
        return;
    }
    kept.instance = instance;
    kept.turnRad = where.turnRad;
    kept.depthM = where.at.z;
    const auto& shape = surfaces.shape(instance);
    kept.gates.assign(2 * shape.gates.size(), 0);
    kept.leads.assign(2 * shape.gates.size(), 0);
    kept.portals.assign(2 * shape.portals.size(), 0);
    kept.best.assign(shape.patches.size(), 0);
    for (std::uint32_t g = 0; g < shape.gates.size(); ++g) {
        for (int side = 0; side < 2; ++side) {
            const auto place = detail::besideGate(shape, instance, shape.gates[g], side);
            const auto here = evaluate(shape, place.patch, place.cursor, place.uv);
            kept.gates[2 * g + std::size_t(side)] = packed(here.valid ? at(surfaces, place, here).worth : .5);
        }
    }
    const auto patchOf = [&](const Gate& gate, int side) { return shape.borders[gate.border[side]].patch; };
    for (std::uint32_t g = 0; g < shape.gates.size(); ++g) {
        const auto& gate = shape.gates[g];
        if (gate.portal == none) {
            continue;
        }
        for (int side = 0; side < 2; ++side) {
            const auto on = patchOf(gate, side), from = patchOf(gate, 1 - side);
            double most = beside(instance, g, side);
            for (auto w = shape.firstWay[g]; w < shape.firstWay[g + 1]; ++w) {
                const auto& way = shape.ways[w];
                const auto& next = shape.gates[way.to];
                if (way.patch != on || next.portal == none || next.portal == gate.portal) {
                    continue;
                }
                const int beyond = 1 - detail::sideOf(shape, next, on);
                if (patchOf(next, beyond) != from) {
                    most = std::max(most, beside(instance, way.to, beyond) - lostPerM * way.lengthM);
                }
            }
            const auto lead = packed(most);
            kept.leads[2 * g + std::size_t(side)] = lead;
            auto& whole = kept.portals[2 * std::size_t(gate.portal) +
                                       (shape.portals[gate.portal].patch[0] == on ? 0u : 1u)];
            whole = std::max(whole, lead);
            kept.best[from] = std::max(kept.best[from], lead);
        }
    }
}
std::size_t Appeal::bytes() const {
    std::size_t sum = kept_.capacity() * sizeof(Kept);
    for (const auto& kept : kept_) {
        sum += kept.gates.capacity() + kept.leads.capacity() + kept.portals.capacity() + kept.best.capacity();
    }
    return sum;
}
} // namespace prkos::rhizome
