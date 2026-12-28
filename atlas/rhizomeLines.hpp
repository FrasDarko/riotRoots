/// @file
/// @brief The lines of an experiment, and what is known of its scene, as lines the renderer draws on the
/// buildings (prkos/render/surfaceLines.hpp).
/// @details A page of the main stem is one span, and is made anew only when the page changed. Side branches
/// have none of their own: what is settled of them is packed, a span for many pieces of one colour in one
/// part of the level, and only ever added to; the ends that still grow are put together once a tick. What the
/// panel shows besides (borders, portals, candidates, the way planned, how surfaces show, how full they are)
/// is only made while its layer is on.
/// @code
///   RhizomeLines lines;
///   lines.gather(experiment, layers, share);        // every frame that draws it
///   backdrop.lines = lines.spans();
/// @endcode
#pragma once
#include "atlas/rhizome/experiment.hpp"
#include "prkos/render/surfaceLines.hpp"
#include <array>
#include <chrono>
#include <deque>
#include <utility>
#include <vector>

namespace atlas {
/// @brief What is drawn over the scene. Only the line and its tip unless asked for.
struct RhizomeLayers {
    bool trail = true, reference = true;
    bool portals{}, joints{}, surfaces{}, platforms{}, normals{}, candidates{}, plan{}, goal = true;
    bool affinity{};   ///< All surfaces by how well they show (rz::Appeal).
    bool saturation{}; ///< The lines by how full their cells are; with `affinity` as dots on them.
    bool through{};    ///< Look through the buildings.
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
    static constexpr std::size_t orders = prkos::rhizome::Branching::deepest + 1;
    /// The colour of a branch by its order.
    static const std::array<float, 4>& colourOf(int depth);

    /// @brief From cold to warm, for how well a surface shows. @param worth 0 to 1.
    static constexpr std::size_t worths = 8;
    static const std::array<float, 4>& colourOfWorth(double worth);
    /// @brief From white to magenta, for how full a cell is. @param fullness 0 to 1.
    static constexpr std::size_t fills = 6;
    static const std::array<float, 4>& colourOfFullness(double fullness);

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
    /// Pieces of many lines in spans of one colour each, by what they lie on and where on it.
    struct Pack {
        struct Open {
            prkos::rhizome::Instance owner{};
            int depth{}, column{}, row{}; ///< `column` and `row`: a part of its frame.
            std::size_t span{};
        };
        std::uint64_t base{};
        bool leads{}; ///< A span begins with a point that is always drawn up to: SurfaceLinePass
                      ///< leaves one out that begins further on than it is drawn.
        std::deque<Kept> spans{};
        std::vector<int> depth{}; ///< By span.
        std::vector<Open> open{};
        std::size_t used{};
        void clear() { ///< The memory stays.
            used = 0;
            depth.clear();
            open.clear();
        }
    };
    /// @param shift Added to how far along its line a point lies; `scale` first.
    void add(Pack& pack, prkos::rhizome::Instance owner, int depth,
             std::span<const prkos::rhizome::TrailPoint> points, double shift = 0, double scale = 1);
    void branches(const rhizome::Experiment& experiment, const RhizomeLayers& layers, double share);
    /// The lines by how full their cells are. Made anew a few times a second at most while it grows.
    void filling(const rhizome::Experiment& experiment, const RhizomeLayers& layers);
    /// A white dot at every tip that grows, a larger one below that of the selected branch.
    void tips(const rhizome::Experiment& experiment, const RhizomeLayers& layers, double share);

    std::deque<Kept> trail_, still_, moving_;
    Pack settled_{.base = 4ull << 40}, ends_{.base = 5ull << 40, .leads = true},
        reference_{.base = 1ull << 40}, filled_{.base = 6ull << 40};
    std::uint64_t referenceSerial_{}, planting_{}, tick_ = ~0ull;
    struct Filled { ///< What `filled_` was made for.
        std::uint64_t planting{}, tick = ~0ull;
        bool dots{};
        bool operator==(const Filled&) const = default;
    } filledFor_;
    std::chrono::steady_clock::time_point filledAt_{};
    std::vector<std::uint32_t> packed_; ///< By branch: so many of its points are settled.
    std::vector<std::pair<prkos::rhizome::Instance, Kept*>> dotted_;
    std::size_t used_{};
    std::uint32_t serial_{};
    RhizomeLayers stillFor_{};
    std::uint64_t stillTopology_ = ~0ull;
    prkos::rhizome::SurfaceRef stillFrom_{}; ///< What is out of reach is so from there.
    struct StillStyle {
        const Kept* kept{};
        Style style;
    };
    std::vector<StillStyle> stillStyles_;
    Platforms platforms_;
    std::vector<prkos::paint::LineSpan> spans_;
};
} // namespace atlas
