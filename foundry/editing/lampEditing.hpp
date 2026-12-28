/// @file
/// @brief The rules of editing the lamps cast into rooms (prkos/procgen/lightFixtures), without a window: how
/// one starts, how its mounts, balloons and contacts come and go, what a hand decided and what happens to it,
/// which part lies under the pointer, where a drag takes it, and why an edit is refused. The Building tool's
/// Lamp mode and the inspector apply them; EditSession keeps the result.
/// @details Everything here goes by identifiers. What names a mount never means another one afterwards: a
/// mount is only removed together with an answer to who takes over what a hand gave it (removeMount()).
/// @code
///   using namespace foundry;
///   auto lamp = newLamp(room.id, prkos::lightFixtures::placeNear(hollow.box, pointer), seed);
///   lamp.id = session.addLamp(lamp);
///   if (const auto part = lampPartAt(lamp, session.lamps()[0], pointer, .1)) {
///       const auto next = dragged(lamp, *part, {.2, 0});             // two decimetres to the right
///       const auto draft = session.draftLamp(next);
///       if (const auto why = newProblem(session.lamps()[0], draft.lamps[0])) {
///           show(inWords(*why), placeOf(*why, next, draft.lamps[0]));       // and keep the lamp
///       } else {
///           session.setLamp(next);
///       }
///   }
///   if (heldByHand(lamp, u"m1").empty()) { removeMount(lamp, u"m1", std::nullopt); } // else ask first
/// @endcode
#pragma once
#include "prkos/procgen/lightFixtures/casting.hpp"

#include <optional>
#include <string>
#include <vector>

namespace foundry {
/// @brief A part of a lamp under the pointer.
struct LampPart {
    enum Kind { Mount, Balloon, Contact } kind{};
    prkos::Id id;
    bool operator==(const LampPart&) const = default;
};
/// @return A lamp of one mount and one balloon held in two places. Its own identifier is empty.
prkos::lightFixtures::Lamp newLamp(const prkos::Id& room, prkos::lightFixtures::MountPlace place,
                                   std::uint32_t seed);

/// @brief Add a mount. @return Its identifier. @throws std::invalid_argument when the lamp has them all.
prkos::Id addMount(prkos::lightFixtures::Lamp& lamp, prkos::lightFixtures::MountPlace place);
/// @return The contacts a hand gave to a mount: who removes it has to say who holds them then.
std::vector<prkos::Id> heldByHand(const prkos::lightFixtures::Lamp& lamp, const prkos::Id& mount);
/// @brief Remove a mount.
/// @param instead Who holds what a hand had given to it, and takes the supply over if it was there; none: the
/// mounts take turns, and the first left has the supply.
/// @throws std::invalid_argument for the last mount, an unknown one or an unknown `instead`.
void removeMount(prkos::lightFixtures::Lamp& lamp, const prkos::Id& mount,
                 const std::optional<prkos::Id>& instead);

/// @brief Add a balloon held in two places, or remove the last ones, until there are `count`.
void setBalloonCount(prkos::lightFixtures::Lamp& lamp, std::size_t count);
/// @return Whether a hand decided something about a balloon: moved a contact, or named who holds it.
bool byHand(const prkos::lightFixtures::Balloon& balloon);
/// @return How many balloons decided by hand setBalloonCount(lamp, count) would remove.
std::size_t lostByHand(const prkos::lightFixtures::Lamp& lamp, std::size_t count);
/// @brief Remove a balloon. @throws std::invalid_argument for the last one or an unknown one.
void removeBalloon(prkos::lightFixtures::Lamp& lamp, const prkos::Id& balloon);
/// @brief Add contacts to a balloon or remove its last ones, until there are `count`.
void setContactCount(prkos::lightFixtures::Balloon& balloon, const prkos::lightFixtures::Lamp& of,
                     std::size_t count);
/// @brief Give a contact to a mount, or to whose turn it is.
void setHolder(prkos::lightFixtures::Lamp& lamp, const prkos::Id& contact,
               const std::optional<prkos::Id>& mount);
/// @brief Put every contact back where it would lie; who holds them stays.
void resetMoves(prkos::lightFixtures::Lamp& lamp);
/// @brief Let the mounts take turns again; what was moved stays moved.
void resetHolders(prkos::lightFixtures::Lamp& lamp);
/// @return A copy for a room, with nothing of the lamp it came from but its recipe: its identifier is empty,
/// and those of its parts are its own, as they are unique within a lamp only.
prkos::lightFixtures::Lamp copyFor(const prkos::lightFixtures::Lamp& lamp, const prkos::Id& room);

/// @return The part of a lamp within `reach` of a point of its plane: a contact, a mount's foot, else the
/// balloon the point lies in.
std::optional<LampPart> lampPartAt(const prkos::lightFixtures::Lamp& lamp,
                                   const prkos::lightFixtures::CastLamp& cast, prkos::WorldPoint point,
                                   double reach);
/// @return Whether a point of its plane lies on a lamp's glass or within `reach` of one of its branches.
bool liesOn(const prkos::lightFixtures::CastLamp& cast, prkos::WorldPoint point, double reach);
/// @return The lamp with a contact, or a balloon with all its contacts, moved in its plane, none further from
/// where it would lie than prkos::lightFixtures::mostMoveM.
prkos::lightFixtures::Lamp dragged(const prkos::lightFixtures::Lamp& lamp, const LampPart& part,
                                   prkos::WorldPoint by);
/// @return The lamp with a mount at another place of the room's sides.
prkos::lightFixtures::Lamp withMountAt(const prkos::lightFixtures::Lamp& lamp, const prkos::Id& mount,
                                       prkos::lightFixtures::MountPlace place);

/// @return Why an edit from `before` to `after` is refused: a problem the lamp did not have. None for a lamp
/// that is no worse than it was, so that one the room was taken from can be mended step by step.
std::optional<prkos::lightFixtures::LampProblem> newProblem(const prkos::lightFixtures::CastLamp& before,
                                                            const prkos::lightFixtures::CastLamp& after);
/// @return Where in its plane a lamp has a problem: at the mount, else at the balloon, else in its middle.
prkos::WorldPoint placeOf(const prkos::lightFixtures::LampProblem& problem,
                          const prkos::lightFixtures::Lamp& lamp, const prkos::lightFixtures::CastLamp& cast);
/// @return What a designer reads for a part: its identifier in capitals, "M2". It stays when others go.
std::string nameOf(const prkos::Id& part);
/// @return A problem in words, with the mount and the balloon it is about: "M2, B1: a branch finds no way to
/// its balloon".
std::string inWords(const prkos::lightFixtures::LampProblem& problem);
} // namespace foundry
