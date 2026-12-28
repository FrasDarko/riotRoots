/// @file
/// @brief The line of an experiment, and what is known of its scene, as lines the renderer draws on the
/// buildings (prkos/render/surfaceLines.hpp).
/// @details A page of the trail is one span, and is made anew only when the page changed; what the panel
/// shows besides (borders, portals, candidates, the way planned) is only made while its layer is on.
/// @code
///   RhizomeLines lines;
///   lines.gather(experiment, layers, share);        // every frame that draws it
///   backdrop.lines = lines.spans();
/// @endcode
#pragma once
#include "atlas/rhizome/experiment.hpp"
#include "prkos/render/surfaceLines.hpp"
#include <array>
#include <deque>
#include <vector>

namespace atlas {
/// @brief What is drawn over the scene. Only the line and its tip unless asked for.
struct RhizomeLayers {
    bool trail = true, reference = true;
    bool portals{}, joints{}, surfaces{}, platforms{}, normals{}, candidates{}, plan{}, goal = true;
    bool through{}; ///< Look through the buildings.
    bool operator==(const RhizomeLayers&) const = default;
};
class RhizomeLines {
public:
    void gather(const rhizome::Experiment& experiment, const RhizomeLayers& layers, double share);
    void clear();
    std::span<const prkos::paint::LineSpan> spans() const {
        return spans_;
    }
    /// What the layer of the platforms shows, counted.
    struct Platforms {
        std::size_t surfaces{}, joints{}; ///< Joints: portals to surfaces that are of no platform.
        double closedM{};                 ///< Edges of theirs that lead nowhere.
    };
    const Platforms& platforms() const {
        return platforms_;
    }

private:
    using Points = std::array<prkos::paint::SurfacePoint, prkos::paint::LineSpan::most>;
    /// Points that are kept from frame to frame, and the box round them in their owner's frame.
    struct Kept {
        std::uint64_t id{};
        std::uint32_t revision{}, count{};
        prkos::rhizome::Instance owner{};
        prkos::rhizome::Vec3 low{}, high{};
        Points points{};
    };
    struct Style {
        std::array<float, 4> colour{};
        float radiusM = .01f, dashM{};
        bool through{};
    };
    void show(const rhizome::Experiment& experiment, const Kept& kept, const Style& style,
              float untilM = 1e9f);
    /// A short line that is made in every frame.
    void stroke(const rhizome::Experiment& experiment, prkos::rhizome::Instance owner,
                std::span<const std::array<prkos::rhizome::Vec3, 2>> points, const Style& style);
    void still(const rhizome::Experiment& experiment, const RhizomeLayers& layers);

    std::deque<Kept> trail_, reference_, still_, moving_;
    std::size_t used_{};
    std::uint32_t serial_{};
    RhizomeLayers stillFor_{};
    std::uint64_t stillTopology_ = ~0ull;
    struct StillStyle {
        const Kept* kept{};
        Style style;
    };
    std::vector<StillStyle> stillStyles_;
    Platforms platforms_;
    std::vector<prkos::paint::LineSpan> spans_;
};
} // namespace atlas
