/// @file
/// @brief What Aether measured and decided, for SOKRAT and for people: counts, memory and times.
/// @details A measurement that was not taken is empty (`std::optional`), never zero: SDL's GPU API has no
/// timer queries, so GPU times stay empty until a backend that can measure them is connected, and a zero
/// would read as proof of a cost that was never seen.
///
/// @code
///   const Telemetry& t = renderer.telemetry();
///   if (t.gpuMs.transfer) { log("R-HRC %.2f ms", *t.gpuMs.transfer); } else { log("R-HRC: not measured"); }
///   sokratSamples.add(t.cpuMs.simulation.value_or(0));      // only where a missing value may count as 0
/// @endcode
#pragma once
#include "prkos/aether/types.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <string>

namespace prkos::aether {
/// @brief Counts of the simulation, per frame unless said otherwise. Arrays are indexed by priority 0 to 3.
struct SimulationTelemetry {
    int instances = 0;
    int particles = 0;
    int contacts = 0;              ///< New particle contacts with solid geometry this frame.
    std::array<int, 4> born{};     ///< Particles born this frame.
    std::array<int, 4> thinned{};  ///< Planned births a lower quality left out.
    std::array<int, 4> rejected{}; ///< Births refused because a capacity was full.
    std::array<int, 4> evicted{};  ///< Particles removed to make room for essential ones.
    int eventsFired = 0;
    int eventsRefused = 0;     ///< By depth, children, per-step or per-second limits.
    int capacityOverflows = 0; ///< Times a capacity was found full.
    int steps = 0;             ///< Fixed steps run this frame.
    int droppedSteps = 0;      ///< Whole steps' worth of time dropped this frame (never caught up).
    double droppedSeconds = 0; ///< In all, since the start.
    int staleHandles = 0;      ///< Commands that named an instance that no longer exists, in all.
    int unknownEffects = 0;    ///< `create` with an id the library does not have, in all.
    int clampedParameters = 0; ///< Parameter values set outside their range, in all.
    int sources = 0;           ///< Light sources put into the plane this frame.
    int splats = 0;
};

/// @brief Milliseconds of each part of a frame; empty: not measured.
struct PartTimes {
    std::optional<double> inputs;     ///< Masks, splats and sources into the field images.
    std::optional<double> simulation; ///< Fixed steps of particles and the medium.
    std::optional<double> particles;  ///< Drawing the sprites, trails and beams.
    std::optional<double> transferUp;
    std::optional<double> transferDown;
    std::optional<double> upsample;
    std::optional<double> composite;
};

/// @brief Bytes held, by purpose; empty: not known.
struct MemoryUse {
    std::optional<std::uint64_t> targets;      ///< Field images and the composed output.
    std::optional<std::uint64_t> transfer;     ///< R-HRC levels, as planned.
    std::optional<std::uint64_t> transferPeak; ///< The most that is alive at once.
    std::optional<std::uint64_t> atlases;
    std::optional<std::uint64_t> mediumHistory; ///< Fields kept from step to step.
    std::optional<std::uint64_t> particles;
};

/// @brief Everything Aether reports after a frame.
struct Telemetry {
    std::string profile;     ///< "low", "medium", "high", "ultra".
    std::string limitedBy;   ///< Why the profile is below what was asked; empty when it is not.
    GridSize transferSize;   ///< R-HRC grid in use, 0 x 0 when the transfer is off.
    std::string transferOff; ///< Why the transfer is off; empty when it runs.
    SimulationTelemetry simulation;
    PartTimes cpuMs;
    PartTimes gpuMs; ///< Empty with SDL GPU (no timer queries).
    MemoryUse memory;
    bool qualityChanged = false; ///< This frame runs at a profile other than the last frame's.
};
} // namespace prkos::aether
