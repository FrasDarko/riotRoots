#include "prkos/aether/quality.hpp"

#include "prkos/aether/transfer.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <string>

namespace prkos::aether {
namespace {
constexpr double sqrt2 = 1.4142135623730951;
/// The transfer may grow coarser than its profile by this many half octaves to fit the memory budget.
constexpr int maxTransferRungs = 4;
/// Longest axis of any planned image, cells. Far below every GPU's texture limit.
constexpr int maxCells = 8192;
/// Fewest cells across the short axis of a transfer worth running.
constexpr int minTransferCells = 32;

std::string mib(std::uint64_t bytes) {
    const double m = double(bytes) / double(1u << 20);
    return std::to_string(int(std::lround(m))) + " MiB";
}

/// A grid of square cells covering `area` exactly, `share` of the output's pixels: for images drawn anew
/// each frame (sprites, composition), which keep nothing from the last frame.
GridMap covering(const PlaneRect& area, GridSize output, double share) {
    GridMap map;
    map.area = area;
    map.size = {std::clamp(int(std::lround(output.width * share)), 1, maxCells),
                std::clamp(int(std::lround(output.height * share)), 1, maxCells)};
    return map;
}

/// A grid of `cellM` cells on the plane's lattice that covers `area`; two cells of slack let the fixed size
/// cover the area wherever the lattice falls (see placeOnLattice).
GridSize latticeSize(const PlaneRect& area, double cellM) {
    return {std::clamp(int(std::ceil(area.width() / cellM)) + 2, 1, maxCells),
            std::clamp(int(std::ceil(area.height() / cellM)) + 2, 1, maxCells)};
}

GridMap onLattice(const PlaneRect& area, double cellM) {
    return placeOnLattice(area, latticeSize(area, cellM), cellM).map;
}

// A few extra cells can double the padded length of a whole cascade. On capped grids allow up
// to 1/16 of a level's width in slack. Fit square cells to both axes, including the margin.
double fitCascade(const PlaneRect& area, double cellM) {
    const auto size = latticeSize(area, cellM);
    const auto fit = [cellM](double length, int cells) {
        const int boundary = int(std::bit_floor(unsigned(cells)));
        if (cells == boundary || boundary < minTransferCells || cells - boundary > boundary / 16) {
            return cellM;
        }
        return std::nextafter(length / (boundary - 2), 2 * cellM);
    };
    const double fitted = std::max(fit(area.width(), size.width), fit(area.height(), size.height));
    if (fitted > cellM) {
        const auto next = latticeSize(area, fitted);
        if (std::min(next.width, next.height) >= minTransferCells) {
            return fitted;
        }
    }
    return cellM;
}

/// Metres per cell of an image given `share` of the output across the visible width, on the ladder.
double fieldCell(const PlaneRect& visible, GridSize output, double share) {
    return cellLadder(visible.width() / (output.width * share));
}

void note(std::string& to, const std::string& what) {
    to += to.empty() ? what : "; " + what;
}
} // namespace

const char* profileName(Profile p) {
    switch (p) {
    case Profile::Low:
        return "low";
    case Profile::Medium:
        return "medium";
    case Profile::High:
        return "high";
    case Profile::Ultra:
        return "ultra";
    }
    return "medium";
}

ProfileSpec profileSpec(Profile p) {
    switch (p) {
    case Profile::Low:
        return {.sharp = .75, .soft = .25, .density = .125, .velocity = .0625, .transfer = {256, 144}};
    case Profile::Medium:
        return {.sharp = 1, .soft = .5, .density = .25, .velocity = .125, .transfer = {512, 288}};
    case Profile::High:
        return {.sharp = 1, .soft = .5, .density = .25, .velocity = .25, .transfer = {512, 288}};
    case Profile::Ultra:
        return {.sharp = 1, .soft = 1, .density = .5, .velocity = .25, .transfer = {1024, 576}};
    }
    return {};
}

TargetPlan planTargets(const Budget& budget, GridSize output, const PlaneRect& visible, double marginM,
                       int step) {
    TargetPlan plan;
    plan.profile = budget.profile;
    plan.step = std::clamp(step, 0, qualitySteps - 1);
    plan.output = output;
    plan.visible = visible;
    if (output.cells() == 0 || visible.empty() || !std::isfinite(visible.width()) ||
        !std::isfinite(visible.height())) {
        plan.transferOn = false;
        plan.transferOff = "no output";
        plan.limitedBy = "no output";
        return plan;
    }
    const double margin = std::isfinite(marginM) ? std::max(marginM, 0.) : 0.;
    plan.extended = visible.expanded(margin);

    // The steps, in the order of AETHER_09: what goes first costs the player least.
    ProfileSpec spec = profileSpec(budget.profile);
    SimulationQuality& sim = plan.simulation;
    if (plan.step >= 1) {
        sim.keep = {1, 1, .75, .5};
        sim.frameBlending = false;
        sim.subEmitterDepth = 3;
    }
    if (plan.step >= 2) {
        spec.soft /= 2;
    }
    if (plan.step >= 3) {
        spec.density /= 2;
        spec.velocity /= 2;
    }
    if (budget.fullImages) {
        spec.sharp = spec.soft = 1;
    }
    int transferRungs = 0; // Half octaves coarser than the profile.
    if (plan.step >= 4) {
        transferRungs = plan.step >= 5 ? 2 : 1;
    }
    if (plan.step >= 5) {
        sim.keep = {1, .75, .5, .25};
        sim.subEmitterDepth = 2;
    }
    const bool transferWanted = budget.transfer && plan.step <= lastTransferStep;

    // Images drawn anew each frame cover what the camera shows.
    plan.sharp = {.name = "sharp", .map = covering(visible, output, spec.sharp), .bytesPerCell = 8};
    plan.soft = {.name = "soft", .map = covering(visible, output, spec.soft), .bytesPerCell = 8};
    plan.composite = {.name = "composite", .map = covering(visible, output, 1), .bytesPerCell = 8};
    // Fields that persist cover the margin too, on the plane's lattice; each keeps its last state.
    const GridSize medium = budget.mediumOutput.cells() ? budget.mediumOutput : output;
    plan.density = {.name = "density",
                    .map = onLattice(plan.extended, fieldCell(visible, medium, spec.density)),
                    .bytesPerCell = 2,
                    .copies = 2};
    plan.velocity = {.name = "velocity",
                     .map = onLattice(plan.extended, fieldCell(visible, medium, spec.velocity)),
                     .bytesPerCell = 4,
                     .copies = 2};
    // The CPU medium runs at half the GPU's fields in each direction: it serves particles that follow the
    // flow, the reference renderer and the tests.
    sim.mediumDensity = {std::max(1, plan.density.map.size.width / 2),
                         std::max(1, plan.density.map.size.height / 2)};
    sim.mediumVelocity = {std::max(1, plan.velocity.map.size.width / 2),
                          std::max(1, plan.velocity.map.size.height / 2)};

    plan.imageBytes = plan.sharp.bytes() + plan.soft.bytes() + plan.composite.bytes() + plan.density.bytes() +
                      plan.velocity.bytes();

    if (!transferWanted) {
        plan.transferOn = false;
        plan.transferOff =
            budget.transfer ? "quality step: ambient fog and direct effects only" : "off by budget";
        return plan;
    }

    // The transfer's cells: as many per square metre as the profile's size gives a 16:9 view, whatever the
    // view's aspect, so a wide or tall window neither stretches nor coarsens them.
    double baseCell =
        cellLadder(std::sqrt(visible.width() * visible.height() / double(spec.transfer.cells()))) *
        std::pow(sqrt2, transferRungs);
    if (budget.transferLimit.cells() > 0) {
        const auto limit = budget.transferLimit;
        if (std::min(limit.width, limit.height) < minTransferCells) {
            plan.transferOn = false;
            plan.transferOff = "light grid limit below minimum";
            plan.limitedBy = plan.transferOff;
            return plan;
        }
        // The extra two cells in onLattice must fit too. Round up by one ULP so ceil() cannot
        // push a 128-cell grid to 129 and double the length of a whole cascade.
        const double cell =
            std::max(plan.extended.width() / (limit.width - 2), plan.extended.height() / (limit.height - 2));
        if (cell > baseCell) {
            baseCell = std::nextafter(cell, 2 * cell);
        }
    }
    const std::uint64_t perTransferCell = 8 + 2 + 8; // emission, transmittance, received light
    std::optional<std::uint64_t> room;
    if (budget.memoryBytes) {
        const std::uint64_t taken =
            budget.fullImages ? plan.density.bytes() + plan.velocity.bytes() : plan.imageBytes;
        room = *budget.memoryBytes > taken ? *budget.memoryBytes - taken : 0;
        if (*budget.memoryBytes < taken) {
            note(plan.limitedBy,
                 "memory: the images alone need " + mib(taken) + " of " + mib(*budget.memoryBytes));
        }
    }
    for (int rung = transferRungs;; ++rung) {
        const double wanted = baseCell * std::pow(sqrt2, rung - transferRungs);
        const double cellM = budget.transferLimit.cells() ? fitCascade(plan.extended, wanted) : wanted;
        const GridMap map = onLattice(plan.extended, cellM);
        const std::uint64_t images = map.size.cells() * perTransferCell;
        const std::uint64_t levels = transferBytes(map.size);
        const bool tooSmall = std::min(map.size.width, map.size.height) < minTransferCells;
        const bool fits = !room || images + levels <= *room;
        if (fits && !tooSmall) {
            plan.transferCellM = cellM;
            plan.emission = {.name = "emission", .map = map, .bytesPerCell = 8};
            plan.occlusion = {.name = "occlusion", .map = map, .bytesPerCell = 2};
            plan.light = {.name = "light", .map = map, .bytesPerCell = 8};
            plan.imageBytes += images;
            plan.transferBytes = levels;
            if (rung > transferRungs) {
                note(plan.limitedBy, "memory: light transfer " + std::to_string(map.size.width) + " x " +
                                         std::to_string(map.size.height) + " to fit " + mib(*room));
            }
            return plan;
        }
        if (tooSmall || rung >= transferRungs + maxTransferRungs) {
            plan.transferOn = false;
            plan.transferOff = "memory: the light transfer needs " + mib(images + levels) +
                               " at its coarsest allowed size, " + mib(room.value_or(0)) + " left";
            note(plan.limitedBy, plan.transferOff);
            return plan;
        }
    }
}

void reportPlan(const TargetPlan& plan, Telemetry& telemetry) {
    telemetry.profile = profileName(plan.profile);
    telemetry.limitedBy = plan.limitedBy;
    if (plan.step > 0) {
        note(telemetry.limitedBy, "quality step " + std::to_string(plan.step));
    }
    telemetry.transferSize = plan.transferOn ? plan.light.map.size : GridSize{};
    telemetry.transferOff = plan.transferOff;
    telemetry.memory.targets = plan.imageBytes;
    telemetry.memory.transfer = plan.transferBytes;
    telemetry.memory.mediumHistory = plan.density.bytes() + plan.velocity.bytes();
}
} // namespace prkos::aether
