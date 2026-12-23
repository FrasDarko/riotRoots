/// @file
/// @brief Optional surface finish of a terrain. Distances are in metres, dip is positive uphill.
/// @code
///   prkos::terrain::Finish finish;
///   finish.enabled = true;
///   finish.edge.maxInsetM = .04;
/// @endcode
#pragma once
#include <array>
#include <cstdint>
#include <optional>

namespace prkos::terrain {
/// Ordered like the groups in the terrain inspector. Used for transient solo views too.
enum class Process {
    Edge,
    Layers,
    Cracks,
    Fragments,
    Sediment,
    Strata,
    Erosion,
    Spalling,
    Runoff,
    Inclusions,
    Veins,
    Count
};
/// The quality limits the finest spatial detail when painting a tile.
enum class FinishQuality { Low, Balanced, High };
/// Authored decisions only. A missing material override inherits the common strength.
struct Finish {
    bool enabled{};
    std::uint32_t seed{417};
    FinishQuality quality{FinishQuality::Balanced};
    double strength{1};
    std::optional<double> plateStrength{}, rockStrength{};
    /// A1. Edge erosion.
    struct Edge {
        bool enabled{true};
        double maxInsetM{.065};
        double bevelM{.22}; ///< Depth occupied by the sloping shoulder, before chipping.
        double intact{.42};
        double density{1.6};
        std::array<double, 2> widthM{.04, .22};
        std::array<double, 3> lengthsM{1.6, .32, .07};
        std::array<double, 3> amplitudesM{.038, .016, .005};
        bool operator==(const Edge&) const = default;
    } edge;
    /// A2. Thin layers.
    struct Layers {
        bool enabled{true};
        int maxCount{3};
        std::array<double, 2> lengthM{.25, 1.8};
        std::array<double, 2> thicknessM{.01, .08};
        double maxRetreatM{.022};
        double tone{.18};
        bool operator==(const Layers&) const = default;
    } layers;
    /// A3. Fractures.
    struct Cracks {
        bool enabled{true};
        double cellM{.84};
        double keep{.22};
        double widthM{.012};
        double depthM{.006};
        int branchDepth{2};
        int seed{0};
        bool operator==(const Cracks&) const = default;
    } cracks;
    /// A4. Embedded stones.
    struct Fragments {
        bool enabled{true};
        std::array<double, 3> densityPerM2{8, 1.8, .12};
        std::array<double, 4> sizeM{.02, .08, .2, .4};
        double gapM{.009};
        double heightM{.003};
        double contrast{.36};
        bool operator==(const Fragments&) const = default;
    } fragments;
    /// A5. Sediment.
    struct Sediment {
        bool enabled{true};
        double strength{.64};
        double patchM{.48};
        double slope{.65};
        double wash{.75};
        double tone{.7};
        bool operator==(const Sediment&) const = default;
    } sediment;
    /// B1. Sedimentary beds.
    struct Strata {
        bool enabled{true};
        double dipDeg{12};
        std::array<double, 2> thicknessM{.35, 1.2};
        double continuity{.68};
        std::array<double, 2> lengthsM{3.8, .86};
        std::array<double, 2> amplitudesM{.12, .025};
        double hardness{.17};
        double tone{.14};
        bool operator==(const Strata&) const = default;
    } strata;
    /// B2. Differential erosion.
    struct Erosion {
        bool enabled{true};
        double intensityM{.08};
        double exposure{.75};
        double limitM{.065};
        bool operator==(const Erosion&) const = default;
    } erosion;
    /// B3. Spalling.
    struct Spalling {
        bool enabled{true};
        double density{.36};
        std::array<double, 2> diameterM{.15, .9};
        std::array<double, 2> depthM{.01, .06};
        double bevel{.14};
        double tone{.55};
        int seed{};
        bool operator==(const Spalling&) const = default;
    } spalling;
    /// B4. Runoff.
    struct Runoff {
        bool enabled{true};
        double sourceSpacingM{1.4};
        double widthM{.056};
        double stepM{.07};
        double hardness{.85};
        double decayLengthM{2.8};
        double tone{-.26};
        bool operator==(const Runoff&) const = default;
    } runoff;
    /// B5. Inclusions.
    struct Inclusions {
        bool enabled{true};
        double coverage{.055};
        double sizeM{.23};
        double aspect{2.6};
        double hardnessDelta{.22};
        double tone{-.32};
        int seed{};
        bool operator==(const Inclusions&) const = default;
    } inclusions;
    /// B6. Mineral veins.
    struct Veins {
        bool enabled{true};
        double widthM{.008};
        double coverage{.06};
        double frequency{1.6};
        int isoCount{2};
        double breaks{.38};
        int palette{0};
        bool operator==(const Veins&) const = default;
    } veins;
    bool operator==(const Finish&) const = default;
    bool paintsPlate() const {
        return plateStrength.value_or(1) > 0 &&
               (edge.enabled || layers.enabled || cracks.enabled || fragments.enabled || sediment.enabled);
    }
    bool paintsRock() const {
        return rockStrength.value_or(1) > 0 && (strata.enabled || erosion.enabled || spalling.enabled ||
                                                runoff.enabled || inclusions.enabled || veins.enabled);
    }
    /// Whether the painter needs any derived data for this terrain.
    bool active() const {
        return enabled && strength > 0 && (paintsPlate() || paintsRock());
    }
    /// Reject invalid numbers, candidate densities and inverted intervals.
    void validate() const;
};
} // namespace prkos::terrain
