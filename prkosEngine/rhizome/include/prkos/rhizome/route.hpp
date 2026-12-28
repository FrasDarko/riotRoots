/// @file
/// @brief How far it is over the surface from anywhere to one goal, and which way to go next.
/// @details One search spreads from the goal over the gates of all shapes that hang together and leaves at
/// each of them how far it still is. After that a step only looks at the gates of the patch it stands on:
/// no search is made while something grows. In a joint, where a direction in space says little, the distance
/// is spread over the joint's own triangles, once, when it is first asked for there.
///
/// It may be told to prefer what shows (Appeal): then a way over what shows badly costs up to `mostToll` more
/// than it is long, and never less, and the search looks for the cheapest way instead of the shortest. No way
/// is closed by that.
///
/// A route holds for the way things stood when it was found (topology()). When that changes, find it again.
/// Where a gate of it can not be got through after all, find another that does without that gate.
///
/// @code
///   Route route;
///   route.find(surfaces, goal);
///   const auto next = route.from(surfaces, tip);
///   if (!next.reachable) { ... }                  // no way there, or it is on something that is gone
///   next.distanceM;                               // over the surface, about
///   trace(surfaces, tip, next.direction, .1, limits, out);
/// @endcode
#pragma once
#include "prkos/rhizome/appeal.hpp"
#include "prkos/rhizome/walk.hpp"
#include <memory>
#include <span>
#include <vector>

namespace prkos::rhizome {
namespace detail {
class MeshDistance;
}
class Route {
public:
    Route();
    ~Route();
    Route(Route&&) noexcept;
    Route& operator=(Route&&) noexcept;

    /// What a crossing between patches costs on top of its length, metres: of two ways as long, the one with
    /// fewer borders.
    static constexpr double crossingM = .01;

    /// What a way costs more, by its length, where it shows least and that counts in full.
    static constexpr double mostToll = .65;

    /// @brief A place a way leads through: a gate, or where two things touch.
    struct Stop {
        Instance instance{};
        std::uint32_t gate = none; ///< Of the instance's shape; none: a contact.
        Vec3 at{};                 ///< In the instance's frame. Filled in by plan().
    };

    /// @brief Find how far every gate is from a goal. Costs up to some milliseconds and allocates.
    /// @param without Gates that no way is to lead through.
    /// @param appeal What shows, to be asked until the next find(). @pre It is ready() for every instance.
    /// @param affinity How much that counts, 0 to 1.
    void find(const Surfaces& surfaces, const SurfaceRef& goal, std::span<const Stop> without = {},
              const Appeal* appeal = nullptr, double affinity = 0);
    void clear();
    bool empty() const {
        return owners_.empty();
    }
    const SurfaceRef& goal() const {
        return goal_;
    }
    /// @return Surfaces::topology() when it was found.
    std::uint64_t topology() const {
        return topology_;
    }

    /// @brief What to do at a place.
    struct Step {
        bool reachable{};
        double distanceM{};        ///< To the goal, over the surface.
        double costM{};            ///< The same with what its ways cost more; without Appeal the same.
        Vec3 direction{};          ///< Which way next: along the surface, of length 1.
        double aimM{};             ///< How far what is aimed at lies.
        std::uint32_t gate = none; ///< What is aimed at, of the shape it stands on; none: the goal itself.
        bool crosses{};            ///< It leads out of the patch there.
    };
    /// @param keep A gate that was aimed at before: stays so unless another is clearly better.
    Step from(const Surfaces& surfaces, const SurfaceRef& at, std::uint32_t keep = none) const {
        Node first{};
        return from(surfaces, at, keep, first);
    }

    /// @return How much a length counts at a place: 1 where it shows best, up to 1 + mostToll; without Appeal
    /// and in a joint always 1.
    double toll(const Surfaces& surfaces, const SurfaceRef& at) const {
        return appeal_ ? tollAt(surfaces, at, evaluate(surfaces, at)) : 1;
    }

    /// @brief Work ahead on the joint behind a gate that is being aimed at, so many of its corners at a time.
    /// Changes no answer: only when the work is done.
    void prepare(const Surfaces& surfaces, const SurfaceRef& at, std::uint32_t gate,
                 std::size_t corners) const;

    /// @brief One stop after another from a place to the goal, for a picture of the plan. The first is what
    /// is aimed at from there; empty: the goal itself is, or nothing leads there.
    void plan(const Surfaces& surfaces, const SurfaceRef& at, std::vector<Stop>& out,
              std::uint32_t keep = none) const;
    /// @return Whether the plan from a place leads through a portal.
    bool leadsThrough(const Surfaces& surfaces, const SurfaceRef& at, Instance instance,
                      std::uint32_t portal) const;

private:
    /// A side of a gate, or of a contact between two instances.
    using Node = std::uint32_t;
    static constexpr Node toGoal = none - 1;
    Step from(const Surfaces& surfaces, const SurfaceRef& at, std::uint32_t keep, Node& first) const;
    std::uint32_t slotOf(Node node) const; ///< Which instance a gate's node belongs to, by index.
    Node nodeOf(Instance instance, std::uint32_t gate, int side) const;
    /// Whether the way from a node to the goal leads over a patch.
    bool comesBack(const Surfaces& surfaces, Node node, Instance instance, std::uint32_t patch) const;
    /// As toll(), beside a gate and where the place is known already.
    double tollAt(const Surfaces& surfaces, Instance instance, std::uint32_t gate, int side) const;
    double tollAt(const Surfaces& surfaces, const SurfaceRef& at, const Evaluation& here) const;
    /// How far it still is from a place right over a border from patch `from`, not going back there.
    double beside(const Surfaces& surfaces, const SurfaceRef& at, std::uint32_t from,
                  std::uint32_t portal) const;
    /// Go on measuring how far the goal is from everywhere on a joint, or begin with it. `corners` is how
    /// much to do now: a corner of its mesh is one, a border it can be left by twenty.
    void measure(const Surfaces& surfaces, Instance instance, std::uint32_t patch, std::size_t corners) const;
    bool meshStep(const Surfaces& surfaces, const SurfaceRef& at, Step& out) const;

    SurfaceRef goal_{};
    std::uint64_t topology_{};
    const Appeal* appeal_{}; ///< Null: a length counts as it is.
    double affinity_{};
    std::vector<std::uint32_t> base_; ///< By instance index: its first node, or none.
    std::vector<Instance> owners_;    ///< By instance index.
    std::uint32_t contactBase_{};
    std::vector<Contact> contacts_; ///< Those that touch.
    std::vector<double> distance_;  ///< By node: what the way from there costs.
    std::vector<double> length_;    ///< By node: how long it is. Empty without Appeal: as `distance_`.
    std::vector<Node> next_;        ///< By node.

    /// The joint whose triangles the distance was last spread over.
    struct Field {
        Instance instance{};
        std::uint32_t patch = none;
        std::uint32_t borders{}; ///< So many of its borders have been looked at.
        bool begun{};            ///< All of them, and the wave is on its way.
    };
    mutable Field field_; ///< Only saves work: who asks changes no answer.
    std::unique_ptr<detail::MeshDistance> wave_;
};
} // namespace prkos::rhizome
