#include "prkos/procgen/buildings/shell.hpp"
#include "casting.hpp"
#include "faces.hpp"
#include "windows.hpp"
#include <algorithm>
#include <cmath>

namespace prkos::buildings {
static_assert(shellRoundPower == detail::roundPower && shellRoundSteps == detail::roundSteps &&
              shellCoveSteps == detail::coveSteps && shellWindowSteps == detail::windowRoundSteps);

std::vector<ShellRing> shellRings(const Building& building, const Style& style) {
    const auto refined = detail::withEndPoints(building.section);
    const detail::Thickness thickness(refined);
    std::vector<ShellRing> rings;
    for (size_t r = 0; r < refined.size(); ++r) {
        auto faces = detail::facesOf(refined, r, thickness, building.interior, style);
        auto& out = rings.emplace_back();
        const size_t count = refined[r].ring.size();
        out.ring = refined[r].ring;
        out.out = std::move(faces.normals.corners);
        out.roundM = std::move(faces.roundM);
        out.inner = refined[r].inner;
        out.depthM = refined[r].depth;
        out.platform = refined[r].platform;
        for (size_t k = 0; k < count; ++k) {
            out.rear.push_back(faces.coveM[k] > 0);
            out.coveM.push_back(std::max(faces.coveM[k], faces.coveM[(k + count - 1) % count]) *
                                faces.coveShare[k]);
        }
    }
    return rings;
}

namespace {
/// How a rib lies in the wall: its half depth by its half width, and at most this share of the wall's
/// thickness; how far in from its edge it curves at most.
constexpr double ribDepthShare = 1.15, ribDepthMost = .3, ribReachM = .17;
/// How often the ribs' thickness is averaged over five cells each way, so that it changes gently at a fork.
constexpr int thicknessPasses = 4;
double smoothstep(double from, double to, double v) {
    const double t = std::clamp((v - from) / (to - from), 0., 1.);
    return t * t * (3 - 2 * t);
}
double mix(double a, double b, double t) {
    return a + (b - a) * t;
}
/// How thick the ceramic is round every place: the radius of the largest disc in it that covers the
/// place, smoothed.
std::vector<float> halfThickness(std::span<const float> edge, const geometry::PlaneGrid& grid) {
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
} // namespace

RibSurface::RibSurface(const geometry::PlaneGrid& grid, std::vector<float> inside,
                       std::span<const Ring> panes, double wallM, double roundM)
    : grid_(grid), inside_(std::move(inside)),
      edge_(geometry::distanceField(panes, grid, .34)), // how far in the ceramic a place lies
      half_(halfThickness(edge_, grid)), wall_(wallM), round_(roundM) {}

RibSurface RibSurface::of(const CastWindow& window, const WindowFrame& frame) {
    // The same grid and the same distances as the ribs were cast with (Caster::ribs).
    const auto grid = detail::ribGrid(frame.outer, frame.ribCellM);
    const Ring throat = detail::straightIn(frame.mouth, frame.roundM).ring;
    std::vector<Ring> panes;
    for (const auto& pane : frame.panes) {
        panes.push_back(pane.ring);
    }
    return {grid, geometry::distanceField({&throat, 1}, grid, .7), panes, window.thicknessM, frame.roundM};
}

RibSurface::Place RibSurface::at(WorldPoint p) const {
    return {grid_.sample(edge_, p), grid_.sample(inside_, p), grid_.sample(half_, p)};
}
double RibSurface::rim(double inside) const {
    return mix(round_, wall_ / 2, smoothstep(0, rootM, -inside));
}
double RibSurface::ribDepth(double half) const {
    return std::clamp(ribDepthShare * half, .05, ribDepthMost * wall_);
}
double RibSurface::ribReach(double half) {
    return std::min(.95 * half, ribReachM);
}
RibSurface::Section RibSurface::section(double e, double inside, double half) const {
    const double away = smoothstep(0, rootM, -inside);
    const double middle = wall_ / 2;
    const double rim = mix(round_, middle, away), front = mix(0, middle - ribDepth(half), away);
    const double reach = std::min(.95 * half, mix(round_, ribReachM, away)), power = mix(2, ribPower, away);
    const double x = std::clamp(e / std::max(reach, 1e-6), 0., 1.), left = std::pow(1 - x, power);
    const double s = std::pow(1 - left, 1 / power);
    const double rise =
        x >= 1 ? 0. : std::pow(1 - x, power - 1) * std::pow(std::max(1 - left, 1e-4), 1 / power - 1);
    return {rim + (front - rim) * s, (front - rim) * rise / std::max(reach, 1e-6)};
}
} // namespace prkos::buildings
