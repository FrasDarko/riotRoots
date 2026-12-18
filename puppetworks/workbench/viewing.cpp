#include "workbench/viewing.hpp"

#include "prkos/motion/rig/skeleton.hpp"

#include <cmath>
#include <numbers>

namespace puppetworks {
namespace {
using prkos::math::Vec2;
using prkos::math::Vec3;
using toolkit::Rgba;

constexpr double degrees = std::numbers::pi / 180;

constexpr Rgba rightSide = Rgba::hex(0xff9a4d); // the bat's side, as the prototype colours it
constexpr Rgba leftSide = Rgba::hex(0x4dd2c6);
constexpr Rgba midline = Rgba::hex(0xeeeeee);
constexpr Rgba batColour = Rgba::hex(0xc79c63);
constexpr Rgba comColour = Rgba::hex(0xff3b3b);
constexpr Rgba groundColour = Rgba::hex(0x7a5a3a);
constexpr Rgba gridColour = Rgba::hex(0x383e44);
constexpr Rgba rangeColour = Rgba::hex(0xffd75a);

Rgba sideColour(const prkos::rig::Bone& bone) {
    return bone.side == prkos::rig::Side::Right  ? rightSide
           : bone.side == prkos::rig::Side::Left ? leftSide
                                                 : midline;
}

} // namespace

Rotation orbitRotation(double yawDeg, double pitchDeg) {
    const double cy = std::cos(yawDeg * degrees), sy = std::sin(yawDeg * degrees);
    const double cp = std::cos(pitchDeg * degrees), sp = std::sin(pitchDeg * degrees);
    // x1 = x cy - z sy; z1 = x sy + z cy; then y2 = y cp - z1 sp; z2 = y sp + z1 cp (the prototype's T3).
    return {Vec3{cy, 0, -sy}, Vec3{-sp * sy, cp, -sp * cy}, Vec3{cp * sy, sp, cp * cy}};
}

Vec3 rotate(const Rotation& r, Vec3 v) {
    return {dot(r[0], v), dot(r[1], v), dot(r[2], v)};
}

Vec2 project(const ViewSettings& view, Vec3 pivot, Vec3 m) {
    if (view.orbit) {
        const Vec3 turned = rotate(orbitRotation(view.orbitYawDeg, view.orbitPitchDeg), m - pivot);
        return {pivot.x + turned.x, pivot.y + turned.y};
    }
    return {m.x + view.obliqueX * m.z, m.y - view.obliqueY * m.z};
}

Vec3 metresOf(const prkos::rig::Solved& solved, Vec3 units) {
    return units * (1 / (solved.unitsPerCm * 100));
}

void shearPalette(std::span<prkos::model::JointMatrix> palette, double px) {
    if (px == 0) {
        return;
    }
    for (prkos::model::JointMatrix& m : palette) {
        for (std::size_t c = 0; c < 4; ++c) {
            m[c] += static_cast<float>(px) * m[8 + c]; // row x += px * row z
        }
    }
}

void orbitPalette(std::span<prkos::model::JointMatrix> palette, Vec3& origin, Vec3 pivot, const Rotation& r) {
    for (prkos::model::JointMatrix& m : palette) {
        prkos::model::JointMatrix turned{};
        for (std::size_t i = 0; i < 3; ++i) {
            // (R M) row i, the translation column included: the turn about the origin of the palette.
            for (std::size_t c = 0; c < 4; ++c) {
                turned[4 * i + c] = static_cast<float>(r[i].x * m[c] + r[i].y * m[4 + c] + r[i].z * m[8 + c]);
            }
        }
        m = turned;
    }
    origin = pivot + rotate(r, origin - pivot);
}

std::array<float, 3> towardsSun(const ViewSettings& view) {
    const double a = view.sunAngleDeg * degrees;
    const double e = view.sunTowardViewerDeg * degrees;
    Vec3 sun{std::cos(e) * std::cos(a), -std::cos(e) * std::sin(a), std::sin(e)}; // z toward the viewer
    if (view.orbit) {
        // The light stays with the character: turned as she is, in the level's axes (z away).
        const Vec3 world =
            rotate(orbitRotation(view.orbitYawDeg, view.orbitPitchDeg), {sun.x, sun.y, -sun.z});
        sun = {world.x, world.y, -world.z};
    }
    return {float(sun.x), float(sun.y), float(sun.z)};
}

void jointRangeRim(const prkos::biped::Body& body, const prkos::biped::Solved& solved, int bone,
                   std::vector<Vec3>& rim, int segments) {
    rim.clear();
    const prkos::rig::Skeleton& skeleton = body.skeleton();
    if (bone < 0 || bone >= skeleton.boneCount()) {
        return;
    }
    const prkos::rig::Bone& b = skeleton.bone(bone);
    if (!b.dof || b.free) {
        return;
    }
    const prkos::rig::BoneState& state = solved.bones[std::size_t(bone)];
    const prkos::math::Quat parent = solved.parentRotation(skeleton, bone);
    const double twist = prkos::rig::quatToParams(b, state.local).z;
    const prkos::rig::Dof& d = *b.dof;
    for (int i = 0; i <= segments; ++i) {
        const double theta = 2 * std::numbers::pi * i / segments;
        const double c = std::cos(theta), s = std::sin(theta);
        const double a = c >= 0 ? c * d.a.maxDeg : -c * d.a.minDeg;
        const double bb = s >= 0 ? s * d.b.maxDeg : -s * d.b.minDeg;
        const prkos::math::Quat q = parent * prkos::rig::paramsToQuat(b, {a, bb, twist});
        rim.push_back(madd(state.start, prkos::math::rotate(q, b.to), solved.unitsPerCm));
    }
}

void describeOverlay(const prkos::biped::Body& body, const prkos::biped::Solved& solved,
                     const ViewSettings& view, const DisplaySettings& display, Vec3 pivot, double groundY,
                     OverlayGeometry& out) {
    out.clear();
    const auto at = [&](Vec3 units) { return project(view, pivot, metresOf(solved, units)); };
    const prkos::rig::Skeleton& skeleton = body.skeleton();
    const double groundM = groundY / (solved.unitsPerCm * 100);

    if (display.ground) {
        if (view.orbit) {
            // A grid of 20 cm squares under her (the prototype's 5-unit grid of +-20 units) and the axes.
            const double step = 0.2, reach = 0.8;
            for (double i = -reach; i <= reach + 1e-9; i += step) {
                out.lines.push_back({project(view, pivot, {pivot.x + i, groundM, pivot.z - reach}),
                                     project(view, pivot, {pivot.x + i, groundM, pivot.z + reach}),
                                     gridColour, 1});
                out.lines.push_back({project(view, pivot, {pivot.x - reach, groundM, pivot.z + i}),
                                     project(view, pivot, {pivot.x + reach, groundM, pivot.z + i}),
                                     gridColour, 1});
            }
            const Vec3 o{pivot.x, groundM, pivot.z};
            out.lines.push_back({project(view, pivot, o), project(view, pivot, o + Vec3{0.48, 0, 0}),
                                 Rgba::hex(0xe05555), 2});
            out.lines.push_back({project(view, pivot, o), project(view, pivot, o + Vec3{0, 0, 0.48}),
                                 Rgba::hex(0x5599ee), 2});
            out.lines.push_back({project(view, pivot, o), project(view, pivot, o + Vec3{0, -0.48, 0}),
                                 Rgba::hex(0x55cc66), 2});
        } else {
            // The walk band's front edge and its back edge, 15 cm either side of the gameplay plane.
            for (const double z : {-0.15, 0.15}) {
                out.lines.push_back({project(view, pivot, {pivot.x - 30, groundM, z}),
                                     project(view, pivot, {pivot.x + 30, groundM, z}), groundColour, 1.5f});
            }
        }
    }
    if (display.skeleton) {
        for (const prkos::rig::Bone& b : skeleton.bones()) {
            const prkos::rig::BoneState& s = solved.bones[std::size_t(b.index)];
            out.lines.push_back({at(s.start), at(s.end), sideColour(b), 3});
        }
    }
    if (display.joints) {
        for (const prkos::rig::Bone& b : skeleton.bones()) {
            out.dots.push_back({at(solved.bones[std::size_t(b.index)].start), sideColour(b), 3});
        }
        for (std::size_t p = 0; p < skeleton.points().size(); ++p) {
            out.dots.push_back({at(solved.points[p]), Rgba::hex(0xffffff), 2});
        }
    }
    if (display.bat) {
        for (std::size_t a = 0; a < skeleton.attachments().size(); ++a) {
            const prkos::rig::AttachmentState& s = solved.attachments[a];
            out.lines.push_back({at(s.start), at(s.end), batColour, 4});
            out.dots.push_back({at(s.grip), batColour, 4, true});
        }
    }
    if (display.limits) {
        thread_local std::vector<Vec3> rim;
        jointRangeRim(body, solved, display.selectedBone, rim);
        for (std::size_t i = 0; i + 1 < rim.size(); ++i) {
            out.lines.push_back({at(rim[i]), at(rim[i + 1]), rangeColour, 1.5f});
        }
        if (!rim.empty()) {
            const prkos::rig::BoneState& s = solved.bones[std::size_t(display.selectedBone)];
            for (std::size_t i = 0; i < rim.size(); i += rim.size() / 8 + 1) {
                out.lines.push_back({at(s.start), at(rim[i]), Rgba::hex(0xffd75a, 0.35f), 1});
            }
            out.lines.push_back({at(s.start), at(s.end), rangeColour, 3});
            out.dots.push_back({at(s.start), rangeColour, 4, true});
        }
    }
    if (display.centreOfMass) {
        out.dots.push_back({at(solved.centreOfMass), comColour, 6, true});
        if (!view.orbit) {
            // Its plumb line to the ground.
            const Vec3 com = metresOf(solved, solved.centreOfMass);
            out.lines.push_back({project(view, pivot, com), project(view, pivot, {com.x, groundM, com.z}),
                                 Rgba::hex(0xff3b3b, 0.5f), 1});
        }
    }
}

} // namespace puppetworks
