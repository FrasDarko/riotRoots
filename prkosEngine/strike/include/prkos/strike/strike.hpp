/// @file
/// @brief Things that hit things: a striker swept over one step against round and capsule-shaped
/// targets, with when, where and how hard each contact happened.
/// @details A striker is a straight segment with a thickness - a bat's barrel, a blade, a tail, a door
/// that swings - that can move a long way in one step, and what it should hit moves too: testing one
/// instant misses. Both are taken to move evenly over the step and are tested at a few instants from
/// its start to its end (seven by default); the first instant at which they touch is the contact.
///
/// The test is in the plane of the picture. The striker has depth (world z, away from the viewer) and is
/// projected first (`math::ObliqueProjection`), so what it covers on the screen is what it hits, at any
/// depth; a target that should only be hit from near its own depth gives a depth range, which the
/// striker's point at the contact must lie in. Targets are given in the picture plane, as a side-view
/// game keeps them.
///
/// Nothing here knows what a striker or a target is: a target carries an opaque id the caller maps back
/// to its thing, and the answer to a contact (a ball's way off a bat, a lamp that breaks) is the
/// caller's. Units are the caller's (games here use units of 4 cm, y downwards); seconds.
/// Deterministic; nothing is allocated.
///
/// @code
///   using namespace prkos::strike;
///   Striker bat{.start = {barrelBase0, barrelTip0}, .end = {barrelBase1, barrelTip1}, .radius = 0.83,
///               .stepSeconds = frameSeconds, .projection = {.shearY = 0.4}};
///   Target pod{.id = 7, .start = podBefore, .end = podNow, .radius = 1.5};
///   if (std::optional<Contact> c = firstContact(bat, pod)) {
///       // c->targetPoint: where the pod was; c->strikerVelocity: how fast the bat went there
///   }
///   std::array<Contact, 16> found;
///   std::size_t n = findContacts(bat, targets, found);        // every target, at most found.size()
/// @endcode
#pragma once
#include "prkos/math/oblique.hpp"
#include "prkos/math/vector.hpp"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>

namespace prkos::strike {

/// @brief A straight striker at one instant: the segment from its base to its tip, in the world
/// (x right, y down, z depth away from the viewer).
struct StrikerSegment {
    math::Vec3 base{};
    math::Vec3 tip{};
};

/// @brief A striker over one step: where it was at the step's start and at its end. It moves evenly
/// between the two.
struct Striker {
    StrikerSegment start{};
    StrikerSegment end{};
    /// Its thickness from the segment, added to every target's radius.
    double radius = 0;
    /// The step's length, s: the contact's velocities are per second. 0 (a paused step) reports none.
    double stepSeconds = 0;
    /// How depth is drawn: the striker hits what it covers in the picture.
    math::ObliqueProjection projection{};
};

/// @brief The shape of a target.
enum class TargetShape : std::uint8_t {
    Round,   ///< A disc: `start`, `end` are its centre.
    Capsule, ///< A segment with a radius: `start`, `end` are its first end; `axis` reaches the second.
};

/// @brief Something a striker can hit, over the same step, in the picture plane.
struct Target {
    std::uint64_t id = 0; ///< The caller's: which thing this is. Reported back with the contact.
    TargetShape shape = TargetShape::Round;
    math::Vec2 start{}; ///< Its centre (round) or first end (capsule) at the step's start.
    math::Vec2 end{};   ///< The same at the step's end; it moves evenly between, without turning.
    math::Vec2 axis{};  ///< Capsule: from its first end to its second.
    double radius = 0;
    /// The striker's point at the contact must lie at a depth in this range (world z). Unbounded by
    /// default: anything drawn over the target hits it.
    double depthMin = -std::numeric_limits<double>::infinity();
    double depthMax = std::numeric_limits<double>::infinity();
    /// Its own velocity, units/s (a ball's flight; not its motion over the step, which `start` and `end`
    /// give): only for the contact's closing speed.
    math::Vec2 velocity{};
};

/// @brief Where and when a striker touched a target.
struct Contact {
    std::uint64_t id = 0;   ///< The target's id.
    std::size_t target = 0; ///< The target's index in the span searched.
    /// When in the step, 0 its start to 1 its end: the first sampled instant at which they touched.
    double fraction = 0;
    double along = 0;          ///< Where on the striker, 0 its base to 1 its tip.
    math::Vec2 targetPoint{};  ///< The target's centre (round) or the nearest point of its axis (capsule).
    math::Vec2 strikerPoint{}; ///< The striker's point nearest to it, in the picture.
    double depth = 0;          ///< That point's depth.
    /// That point of the striker (the same `along`) moved over the step, per second, in the picture; zero
    /// for a step of no length.
    math::Vec2 strikerVelocity{};
    /// Unit, from the striker's point toward the target's: the way the striker pushes it. Where the two
    /// points coincide, the way the striker moves (or up, when it does not).
    math::Vec2 normal{};
    double distance = 0; ///< Between the two points; at most the radii's sum.
    /// How fast they approach along the normal, units/s: dot(strikerVelocity - target velocity, normal).
    double closingSpeed = 0;
};

/// The instants a step is tested at by default: its start, its end and five between (the prototype's).
inline constexpr int defaultInstants = 7;

/// @brief The first instant of the step at which the striker touches the target.
/// @param instants How many instants are tested, evenly from the step's start to its end (at least 2).
/// @return The contact; nothing when they do not touch at any instant tested (a target that passes
/// between two instants is missed: test more of them for fast things).
std::optional<Contact> firstContact(const Striker& striker, const Target& target,
                                    int instants = defaultInstants);

/// @brief Every target the striker touches in the step, in the targets' order.
/// @param out Receives the contacts; once it is full the search stops.
/// @return How many contacts were written. Allocates nothing.
std::size_t findContacts(const Striker& striker, std::span<const Target> targets, std::span<Contact> out,
                         int instants = defaultInstants);

} // namespace prkos::strike
