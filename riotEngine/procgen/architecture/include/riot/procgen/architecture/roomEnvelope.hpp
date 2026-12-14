#pragma once
/// @file
/// @brief Space-first industrial boundary intent and published geometry, in metres with +Y down.
#include "riot/procgen/architecture/roomShape.hpp"
#include "riot/procgen/architecture/tunnelShape.hpp"
#include "riot/procgen/structure/organic.hpp"
#include <map>
#include <optional>

namespace riot::architecture {
/// Maximum automatic lateral expansion in metres, also used by the site dependency sweep.
inline constexpr double organicReachM = 3.;
/// @brief Local control of a single named boundary. Zero dimensions select automatic sizing.
/// @details The boundary's shape belongs to the room's `RoomShape`. Locked profiles store sampled wall
/// or walking coordinates instead. lockOrigin preserves their original world representation during
/// stationary edits and provides the reference for translations.
struct BoundaryEdit {
    double thicknessM{}; ///< Metal section depth normal to its longitudinal axis, in metres.
    double openingOffsetM{}, openingSizeM{}; ///< Sill displacement or shaft shift, and clear extent.
    std::string opening = "auto";
    organic::Ring lockedProfile;
    std::optional<WorldPoint> lockOrigin{}; ///< Absent on legacy room-local samples.
    double expansionM = -1.; ///< Maximum added wall relief in metres. Negative selects the automatic span.
    double junctionM = -1.;  ///< Vertical extent of a cast junction in metres. Negative selects automatic.
    bool operator==(const BoundaryEdit&) const = default;
};
/// @brief Authored clear span in metres for a specific shared side or floor.
struct PassageIntent {
    organic::Id peer;
    std::string side;
    double clearanceM{};
    bool operator==(const PassageIntent&) const = default;
};
/// @brief The structural frame of a room or a tunnel: ribs standing between its floor and its ceiling,
/// behind the gameplay plane and in front of the rear wall. Negative lengths are automatic.
struct FrameDesign {
    std::string support = "auto"; ///< auto, none, post, arched or braced.
    double thicknessM = -1.;      ///< A rib's width; automatic follows the height it spans.
    double spacingM = -1.;        ///< The mean distance between ribs; automatic is 2.4 m in a tunnel.
    double curvature = .5;        ///< From 0, straight ribs, to 1, bowed ribs with long flared ends.
    double embeddingM = .35;      ///< How far the ribs run into the ceiling, and rock laps over the building.
    bool operator==(const FrameDesign&) const = default;
};
/// @return The names of the frame's support styles, the default first.
std::span<const std::string_view> frameSupports();
/// @brief How the rear wall is filled in between the frame.
struct InfillDesign {
    double coverage = 1.;       ///< The share of the rear wall clad in panels; the rest is a recessed frame.
    double panelSpacingM = 3.6; ///< The pitch of the panel joints along the wall.
    double windowDensity =
        -1.; ///< The share of the wall's width given to windows, up to .8; negative: automatic.
    double openingSpread = 0.; ///< From 0, one window in the middle, to 1, windows spread along the wall.
    bool operator==(const InfillDesign&) const = default;
};
/// @brief Version-one editable room envelope. The default planner chooses all geometry and material roles.
struct RoomDesign {
    double depthM{}; ///< Positive override of the room's depth; zero lets its purpose and width choose it.
    std::map<std::string, BoundaryEdit> boundaries; ///< Keys are left, right, floor, roof and rear.
    RoomShape shape{};           ///< The shell's outline around the drawn rectangle, its functional space.
    bool organicContours = true; ///< Cast free faces organically: haunches, flared feet, rounded ends.
    double organicStrength = 1.; ///< Fraction of the fitted local wall relief, from zero to one.
    std::vector<PassageIntent> passages{}; ///< Retained even while the two rooms are separated.
    FrameDesign frame{};
    InfillDesign infill{};
    /// A tunnel's own floor and ceiling (tunnelShape.hpp). Generated passages carry it; a room does not.
    std::optional<TunnelDesign> tunnel{};
    bool operator==(const RoomDesign&) const = default;
};
/// @brief Cross-section or rear surface material role. Glazing can independently form a physical barrier.
/// A frame is a rib behind the gameplay plane: never collided with, drawn darker the further back it is.
enum class RoomRole { Back, Bearing, Partition, Floor, Roof, Glass, Lining, Frame };
/// @brief Independently queryable behaviour of one connected piece of solid architecture.
struct RoomProperties {
    bool structural{};   ///< Participates in the room load path.
    bool physical{};     ///< Occupies solid area in the gameplay plane.
    bool traversable{};  ///< Supplies a candidate upper walking line.
    bool shelters{};     ///< Has an environmental role such as screening wind or light.
    bool visible = true; ///< Contributes material triangles.
    bool operator==(const RoomProperties&) const = default;
};
/// @brief An exposed upper edge of a piece: nothing as deep as it rests on it and no rock covers it. A
/// renderer draws it as a face running `depthM` back from the gameplay plane. A shallower piece standing
/// on it (a prop, a stair, a shallower room) leaves it whole: that piece is drawn over its front and the
/// face shows behind it.
struct RoomTop {
    organic::Ring line; ///< A polyline along the piece's outline or one of its holes.
    double depthM{};    ///< The piece's depth, or less where a room's rear wall or a doorway ends it.
    bool inside{};      ///< In a room, where it reads as floor rather than as roof or a wall's cap.
    bool operator==(const RoomTop&) const = default;
};
/// @brief Owned geometry after resolving shared boundaries and cutting physical passages.
/// @details Outline and holes describe solid area in the gameplay plane. A walk follows its exact upper
/// contact in metres. The piece reaches `depthM` back from that plane.
struct RoomPiece {
    organic::Id id, peer;
    std::string boundary;
    RoomRole role{};
    RoomProperties properties;
    organic::Ring outline, walk;
    std::vector<organic::Ring> holes;
    double depthM{};             ///< Distance from the gameplay plane to the piece's far face.
    std::vector<RoomTop> tops{}; ///< Its exposed upper edges.
    /// A prop under a room deeper than two props stands again further back, on the roof it stands on:
    /// the distance from the gameplay plane to that row's front face, or zero. It is drawn only; the
    /// piece's outline is what collides.
    double rearRowM{};
    bool operator==(const RoomPiece&) const = default;
};
/// @brief Measured physical or rear aperture, distinguished by its named boundary. Endpoints describe
/// clearance, independent of movement.
struct RoomOpening {
    organic::Id owner, peer;
    std::string boundary;
    WorldPoint a, b;
    bool glazed{};
    bool window{}; ///< Daylight aperture, including open windows without a pane.
    bool operator==(const RoomOpening&) const = default;
};
/// @brief One leaf of a sliding door, kept out of the shell so that a runtime can move it.
/// @details The outline is the closed leaf. Fully open, the leaf is displaced by `travel`; a renderer
/// clips it to the door's aperture, so the part that has slid into the head or the threshold vanishes.
struct DoorLeaf {
    organic::Ring outline;
    WorldPoint travel{};
    bool operator==(const DoorLeaf&) const = default;
};
/// @brief A powered split door in a wall's cross-section. Its leaves meet at a stepped seam in the
/// doorway and part vertically: one up into the head, one down into the threshold.
struct SlidingDoor {
    organic::Id peer;           ///< The room on the other side, or empty for the outside.
    std::string boundary;       ///< The wall it stands in: "left" or "right".
    organic::Bounds aperture{}; ///< The clear doorway across the wall's section.
    double depthM{}; ///< Width of the doorway back from the gameplay plane; the wall goes on behind.
    std::vector<DoorLeaf> leaves;
    bool operator==(const SlidingDoor&) const = default;
};
} // namespace riot::architecture
