/// @file
/// @brief A skeleton: bones in a hierarchy, each joint with its degrees of freedom and their limits.
/// @details Any jointed body is described once as a `SkeletonSpec` (only the midline and the right side;
/// the left is mirrored) and built into an immutable `Skeleton`. It knows nothing about people: the
/// humanoid is one description (`prkos::biped`), a different creature is another.
///
/// **Frames.** The model frame is centimetres, X forward, Y up, Z to the right (right-handed). Every
/// bone's rest frame is aligned with the model frame; a bone starts at `at` in its parent's frame and
/// ends at `to` in its own. The left side mirrors the right: z changes sign, and so do rotations about
/// x and y.
///
/// **Joint parameters** are three angles in degrees, `[a, b, t]`: two swing components about named
/// axes of the bone's frame and the twist about the bone's long axis. The rotation is
/// `expMap(swing vector) * twist` (swing-twist with the exponential map: Grassia 1998, Dobrowolski
/// 2015). Limits clamp the twist to an interval and the swing to an ellipse with one semi-axis per
/// side; a range of [0, 0] locks a component, which makes a hinge.
///
/// @code
///   using namespace prkos::rig;
///   SkeletonSpec spec;
///   spec.bones.push_back({.name = "pelvis", .to = {0, 10, 0}, .free = true,
///                         .dof = Dof{{Axis::Z, -1, -180, 180}, {Axis::X, 1, -180, 180}, {1, -180, 180}}});
///   spec.bones.push_back({.name = "thigh", .side = Side::Right, .parent = "pelvis", .at = {0, 0, 9},
///                         .to = {0, -44, 0}, .dof = Dof{{Axis::Z, 1, -25, 134}, {Axis::X, -1, -30, 45}, {1,
///                         -45, 40}}});
///   Skeleton skeleton(spec);                          // pelvis, thigh_R, thigh_L
///   int thigh = skeleton.find("thigh_L");
///   prkos::math::Quat q = paramsToQuat(skeleton.bone(thigh), {30, 0, 0});   // 30 degrees of flexion
/// @endcode
#pragma once
#include "prkos/math/quaternion.hpp"
#include "prkos/math/vector.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace prkos::rig {

/// The most bones, named points and attachments a skeleton may have: poses are fixed-size arrays.
inline constexpr int maxBones = 32;
inline constexpr int maxPoints = 16;
inline constexpr int maxAttachments = 4;

enum class Axis { X = 0, Y = 1, Z = 2 };
/// Which side of the body a bone is on. A spec lists `None` and `Right`; building adds `Left`.
enum class Side { None, Right, Left };

/// @brief One swing component of a joint: an angle about `axis`, positive in the anatomical direction.
struct SwingDof {
    Axis axis = Axis::Z;
    double sign = 1;   ///< +1 or -1: turns the anatomical angle into the rotation about the axis.
    double minDeg = 0; ///< Lower limit of the anatomical angle.
    double maxDeg = 0; ///< Upper limit of the anatomical angle.
};
/// @brief The twist of a joint about its bone's long axis.
struct TwistDof {
    double sign = 1;
    double minDeg = 0;
    double maxDeg = 0;
};
/// @brief A joint's three degrees of freedom.
struct Dof {
    SwingDof a;
    SwingDof b;
    TwistDof t;
};

/// @brief Joint parameters `[a, b, t]` in degrees.
using JointParams = math::Vec3;

/// @brief One bone as described: on the midline, or on the right side (the left is mirrored).
struct BoneSpec {
    std::string name{};       ///< Without a side suffix; a sided bone becomes `name_R` and `name_L`.
    Side side = Side::None;   ///< `None` or `Right`.
    std::string parent{};     ///< The parent's name without a side suffix; empty for the root.
    math::Vec3 at{};          ///< Start, in the parent's frame (cm).
    math::Vec3 to{};          ///< End, in the bone's own frame (cm).
    Axis axis = Axis::Y;      ///< The bone's long axis, about which it twists.
    double mass = 0;          ///< Segment mass in kg; 0 for a bone counted with a neighbour.
    math::Vec3 com{};         ///< Segment centre of mass, in the bone's frame (cm).
    bool free = false;        ///< A root that orients the whole body: its limits are not applied.
    std::optional<Dof> dof{}; ///< Missing: the joint does not turn.
};

/// @brief A named point fixed to a bone (a heel, a fingertip base). On a sided bone it exists once per
/// side, as `name_R` and `name_L`.
struct PointSpec {
    std::string name;
    std::string bone;  ///< Bone name without a side suffix.
    math::Vec3 offset; ///< In the bone's frame (cm), as on the right side.
};

/// @brief A rigid thing fixed to a bone along an axis: what a hand holds.
struct AttachmentSpec {
    std::string name;
    std::string bone;     ///< Full bone id, e.g. `hand_R`.
    math::Vec3 grip;      ///< Where it is held, in the bone's frame (cm).
    math::Vec3 direction; ///< Its axis from start to end, in the bone's frame (unit).
    double lengthCm = 0;
    double gripAtCm = 0; ///< Distance of the grip from its start.
    double massKg = 0;
    double comCm = 0;                ///< Centre of mass, from its start.
    double inertiaKgM2 = 0;          ///< Its own moment of inertia about its centre.
    std::vector<math::Vec2> profile; ///< Radius along it: {cm from the start, radius cm}.
};

/// @brief A body as described. Fill it in, then build a `Skeleton`.
struct SkeletonSpec {
    std::vector<BoneSpec> bones;
    std::vector<PointSpec> points;
    std::vector<AttachmentSpec> attachments;
    double unitsPerCm = 0.25; ///< World length of a model centimetre (game units of 4 cm by default).
};

/// @brief A built bone.
struct Bone {
    std::string id;   ///< With its side: `thigh_R`.
    std::string name; ///< Without: `thigh`.
    Side side = Side::None;
    int index = 0;   ///< Its place in `Skeleton::bones()`; parents come first.
    int parent = -1; ///< Index of the parent, -1 for the root.
    math::Vec3 at;
    math::Vec3 to;
    math::Vec3 unitAxis; ///< The long axis as a unit vector of the bone's frame.
    Axis axis = Axis::Y;
    double mass = 0;
    math::Vec3 com;
    bool free = false;
    std::optional<Dof> dof;
};

/// @brief A built named point.
struct Point {
    std::string id; ///< `heel_R`, or the plain name on a midline bone.
    int bone = 0;
    math::Vec3 offset; ///< In the bone's frame (cm), mirrored on the left.
};

/// @brief A built attachment.
struct Attachment {
    AttachmentSpec spec;
    int bone = 0;
};

/// @brief An immutable skeleton. Cheap to query; build it when a body's description changes.
class Skeleton {
public:
    Skeleton() = default;
    /// @throws std::runtime_error when a parent or a bone named by a point or an attachment is missing,
    /// or a limit of `maxBones`, `maxPoints` or `maxAttachments` is exceeded.
    explicit Skeleton(const SkeletonSpec& spec);

    const std::vector<Bone>& bones() const {
        return bones_;
    }
    const Bone& bone(int index) const {
        return bones_[static_cast<std::size_t>(index)];
    }
    int boneCount() const {
        return static_cast<int>(bones_.size());
    }
    /// @return The index of the bone with this id (`thigh_R`, `pelvis`), or -1.
    int find(std::string_view id) const;
    /// @return As `find`, but a missing bone is an error. @throws std::runtime_error
    int require(std::string_view id) const;

    const std::vector<Point>& points() const {
        return points_;
    }
    /// @return The index of the named point (`heel_L`), or -1.
    int findPoint(std::string_view id) const;
    const std::vector<Attachment>& attachments() const {
        return attachments_;
    }
    /// @return The index of the named attachment, or -1.
    int findAttachment(std::string_view name) const;
    /// @return The index of the attachment fixed to this bone, or -1.
    int attachmentOn(int bone) const;

    double unitsPerCm() const {
        return unitsPerCm_;
    }
    const SkeletonSpec& spec() const {
        return spec_;
    }

private:
    SkeletonSpec spec_;
    std::vector<Bone> bones_;
    std::vector<Point> points_;
    std::vector<Attachment> attachments_;
    double unitsPerCm_ = 0.25;
};

/// @brief The rotation of a joint with the given parameters; no rotation for a bone without `dof`.
math::Quat paramsToQuat(const Bone& bone, JointParams params);
/// @brief The parameters of a joint rotation: the inverse of `paramsToQuat` within the limits' range.
JointParams quatToParams(const Bone& bone, math::Quat rotation);
/// @brief Parameters brought within the joint's limits: the twist into its interval, the swing into
/// its ellipse.
JointParams clampParams(const Bone& bone, JointParams params);
/// @brief A joint rotation brought within the joint's limits.
math::Quat clampQuat(const Bone& bone, math::Quat rotation);

} // namespace prkos::rig
