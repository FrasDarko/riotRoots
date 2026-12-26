/// @file
/// @brief The shapes of the body off its feet, as directions in the plane of play, and the pose made of one.
/// @details A `Shape` says which way each part points for somebody upright and facing forward: 0 forward, 90
/// up, 180 back, in degrees. It says nothing of where she is, which way she faces or how far she has turned
/// over. `posed` lays the bones along the directions: every bend is the joint's own - the elbow's hinge is
/// turned to where the two directions put it, the bat is turned by the forearm, then the wrist, then in the
/// fingers - and the centre of mass stays over the middle of the box, as high as when she stands.
///
/// The trunk can be turned about its own up axis (`Turn`), toward the viewer above all, while the limbs keep
/// their directions in the plane: the outline stays, and no limb hides another. A cartwheel is that: the
/// chest to the viewer, legs and arms apart in the plane.
///
/// @code
///   layers::Shapes shapes;                                              // the built-in ones
///   shapes[layers::ShapeName::Rise].nearThigh = 20;
///   layers::NeutralPose pose =
///       layers::posed(body, shapes[layers::ShapeName::Rise], layers::standingCentreCm(body));
/// @endcode
#pragma once
#include "prkos/motion/layers/neutralPose.hpp"

#include <array>
#include <cstddef>
#include <span>
#include <string_view>

namespace prkos::layers {

/// @brief Directions of the parts, degrees. The bat arm and the near leg are the right ones.
struct Shape {
    double spineLow = 90, spineUp = 90, head = 90;
    double batArm = -90, batForearm = -90;
    double freeArm = -90, freeForearm = -90;
    double nearThigh = -90, nearShin = -90, nearFoot = 0;
    double farThigh = -90, farShin = -90, farFoot = 0;
    double bat = 0;
    // How far the parts stand off the plane, outwards from the body. It does not change the outline.
    double armSpread = 24, forearmSpread = 4, legSpread = 5, batSpread = 4;
    bool operator==(const Shape&) const = default;
};

enum class ShapeName {
    Rise,      ///< Going up.
    Middle,    ///< At the top.
    Reach,     ///< Coming down: the legs reach for the ground.
    PushOff,   ///< Off a wall.
    Cartwheel, ///< Turning over, open.
    Tuck,      ///< Turning over, tucked: a salto.
    Roll,      ///< Over the shoulder on the ground: as tucked, the bat laid across.
    Landing,   ///< Caught by the legs.
    // From wall to wall (see leap.hpp), the free arm and the near leg first:
    LeapOff,     ///< the legs stretched out to the wall she left,
    LeapStretch, ///< all of her stretched out,
    LeapReach,   ///< the knees up, the feet to the next wall behind her,
    LeapFaced,   ///< or to one she still faces.
};
inline constexpr std::size_t shapeCount = 12;

/// @return The shape's name for files and tests ("pushOff").
std::string_view nameOf(ShapeName shape);
/// @return What a tool calls it ("Off a wall").
std::string_view labelOf(ShapeName shape);

class Shapes {
public:
    Shapes();
    Shape& operator[](ShapeName name) {
        return shapes_[static_cast<std::size_t>(name)];
    }
    const Shape& operator[](ShapeName name) const {
        return shapes_[static_cast<std::size_t>(name)];
    }
    bool operator==(const Shapes&) const = default;

private:
    std::array<Shape, shapeCount> shapes_;
};

/// @return The shape `share` of the way from one to the other, direction by direction as plain numbers.
Shape between(const Shape& from, const Shape& to, double share);

/// @return The shape with the other arm and the other leg first; the bat goes on standing up from the hand.
Shape otherSideFirst(const Shape& shape);

/// @brief One number of a shape, for files and sliders.
struct ShapePart {
    double Shape::* member;
    std::string_view key, label;
};
std::span<const ShapePart> shapeParts();

/// @brief Turns of the trunk about its own up axis against the plane its limbs are laid in, degrees: 0 she
/// faces along it, -90 her right.
struct Turn {
    double bodyDeg = 0;               ///< Of the neutral frame itself: she is placed that much further round.
    double headDeg = 0;               ///< Where the head looks.
    double hipsDeg = 0, chestDeg = 0; ///< On top of the body's.
};

/// @param centreCm How high over the bottom of the box her centre of mass is: she turns over about it.
/// @return The pose of a shape, in the neutral frame.
NeutralPose posed(const biped::Body& body, const Shape& shape, double centreCm, const Turn& turn = {});

} // namespace prkos::layers
