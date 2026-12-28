/// @file
/// @brief How well a surface shows: what a plant that likes to be seen goes by.
/// @details A number from 0 to 1 for every place of every surface, made of what the surface is (Exposure),
/// how far it faces the viewer and whether it lies behind the plane the characters move in. It belongs to the
/// level: it follows from the view the level is laid out for, not from any camera, light or level of detail,
/// and only changes for an instance that is turned or moved in depth.
///
/// The number at a place costs a few multiplications once its normal is known. What lies beyond the gates of
/// a shape is worked out once for every instance and kept: beside(), and leadsTo(), which also counts what
/// comes after the next surface. A front would else keep what grows on it, though a rear wall lies behind the
/// ceiling beside it.
///
/// @code
///   Appeal appeal;
///   appeal.setView(View::of(level.perspective));
///   const auto here = evaluate(surfaces, tip);
///   appeal.at(surfaces, tip, here).worth;               // 1: a rear wall behind the heroine; .15: a hidden
///   back appeal.ready(surfaces, tip.instance);               // may allocate, once for every instance
///   appeal.beside(tip.instance, gate, 1);               // the same on the far side of a gate
/// @endcode
#pragma once
#include "prkos/geometry/perspective.hpp"
#include "prkos/rhizome/walk.hpp"
#include <cstdint>
#include <string_view>
#include <vector>

namespace prkos::rhizome {
/// @brief What a surface is to someone who looks at the level. The order is that of their weights.
enum class Exposure : std::uint8_t {
    RearWall,  ///< The rear wall of a room, a parapet under a window included.
    Frame,     ///< The side of a window's frame that faces the viewer.
    Rib,       ///< Likewise of a rib, or of the shell where ribs join.
    Cove,      ///< The hollow in which a floor, a wall or a ceiling passes into the wall behind it.
    Front,     ///< The front of the mass: of a pillar, of a slab. The rounding at its edge belongs to what is
               ///< behind.
    Underside, ///< Of a slab, inside.
    Top,       ///< Of a slab, inside.
    Roof,      ///< Faces up, outside.
    Side,      ///< Faces sideways.
    Hidden,    ///< Turned away from the viewer: a back, the underside of the whole building.
    Other,     ///< Not known to be any of these.
};
inline constexpr std::size_t exposureCount = 11;
std::string_view nameOf(Exposure what);

/// @brief From where a level is looked at.
struct View {
    Vec3 toViewer{0, -.17364818, -.98480775}; ///< Of length 1.
    Vec3 into{0, 0, 1};     ///< Away from the viewer, square to the plane characters move in.
    double planeM = 1.8904; ///< Where that plane lies along `into`.
    static View of(const Perspective& perspective);
    bool operator==(const View&) const = default;
};

class Appeal {
public:
    struct Of {
        Exposure what = Exposure::Other;
        double worth = .5; ///< 0 to 1.
    };
    void setView(const View& view);
    const View& view() const {
        return view_;
    }
    /// @param at In the level. @param normal Likewise, of length 1.
    Of at(Role role, Vec3 at, Vec3 normal) const;
    /// @param place Of `here`. @pre Its instance is valid.
    Of at(const Surfaces& surfaces, const SurfaceRef& place, const Evaluation& here) const;

    /// @brief Work out what lies beside the gates of an instance, if that is not known yet or it was turned.
    void ready(const Surfaces& surfaces, Instance instance);
    /// @return The worth on one side of a gate, a little way in. @pre ready(instance).
    double beside(Instance instance, std::uint32_t gate, int side) const {
        return kept_[instance.index].gates[2 * std::size_t(gate) + std::size_t(side)] / 255.;
    }
    /// @return What one gets to over a gate to that side of it: the worth there, or what lies beyond that
    /// patch, less the further it is. Not what lies on the patch one comes from.
    double leadsTo(Instance instance, std::uint32_t gate, int side) const {
        return kept_[instance.index].leads[2 * std::size_t(gate) + std::size_t(side)] / 255.;
    }
    /// @return The most of leadsTo() over a portal. @param side Of Portal::patch.
    double over(Instance instance, std::uint32_t portal, int side) const {
        return kept_[instance.index].portals[2 * std::size_t(portal) + std::size_t(side)] / 255.;
    }
    /// @return The most any portal of a patch leads to. @pre ready(instance).
    double bestAround(Instance instance, std::uint32_t patch) const {
        return kept_[instance.index].best[patch] / 255.;
    }
    std::size_t bytes() const;

private:
    struct Kept {
        Instance instance{};
        double turnRad{}, depthM{};
        /// By gate and side, twice, by portal and side, by patch.
        std::vector<std::uint8_t> gates, leads, portals, best;
    };
    View view_{};
    std::vector<Kept> kept_; ///< By instance index.
};
} // namespace prkos::rhizome
