/// @file
/// @brief The style layer: springs on the upper body that add follow-through to a generator's pose.
/// @details `applyStyle` takes a pose from a generator (idle, gait, air) and passes the upper body's joint
/// parameters through damped springs, for an action platformer's expressiveness without touching the
/// contacts (Lasseter 1987; Neff & Fiume 2002 tension, 2003 succession and amplitude; the values are
/// derived, [D]):
///
/// - exaggeration: every upper-body joint's deviation from the rest pose is scaled by
///   `1 + exaggerate * level` - a bigger arm swing, counter-rotation and lean (the joint limits still
///   clamp in `solve`);
/// - follow-through and succession: each upper-body joint parameter follows its target through a damped
///   spring whose frequency falls along the chain (spine 7 Hz ... hand 4 Hz), so the motion travels outward
///   with a small delay; the damping ratio falls with the level (0 -> 0.9, 0.5 -> 0.55, 1 -> 0.35: natural
///   ... cartoon), so it overshoots and settles;
/// - hair: the mohawk's crest bends against the root's horizontal acceleration through an underdamped
///   spring (`Pose::hairBend`, degrees, drawn by the figure's projection).
///
/// The legs, the pelvis and the root are not touched: the feet stay exactly where the generators put
/// them. Last of all the carried bat is moved clear of the head again (`batClear`), since the springs lag
/// the wrist behind the arm. The swing (`swing.hpp`) comes after this layer: its 0.2 s strike would be
/// dragged behind by springs of 4-7 Hz.
///
/// Units are the world's (game units of 4 cm, y down), angles in degrees.
///
/// @code
///   using namespace prkos::biped;
///   StyleTuning style;                                // level 0.5
///   StyleState state;                                 // kept between frames
///   Pose pose = idle(body, tuning, idleState, idleInput);
///   pose = applyStyle(body, tuning, style, state, pose, dt, {.cheat = Cheat{10, 20, 25}});
///   Solved her = solve(body, pose, {.cheat = Cheat{10, 20, 25}});
/// @endcode
#pragma once
#include "prkos/motion/biped/body.hpp"
#include "prkos/motion/biped/pose.hpp"
#include "prkos/motion/biped/tuning.hpp"

#include <algorithm>
#include <array>
#include <optional>

namespace prkos::biped {

/// @brief The style layer's numbers. Prototype: `STYLE`.
struct StyleTuning {
    /// 0 the measured motion ... 1 cartoon; 0.5 is a moderate action style (recommended).
    double level = 0.5;
    /// Hz of each upper-body joint's spring (both sides alike): falling along the chain, so a movement
    /// travels outward [D]. Prototype: `STYLE.freq`.
    struct Freq {
        double spine1 = 7;
        double spine2 = 6.5;
        double spine3 = 6;
        double neck = 5.5;
        double head = 5;
        double clavicle = 6;
        double upperarm = 5;
        double forearm = 4.5;
        double hand = 4;
    } freq;
    /// Rows `{level, damping ratio}`: 0.5-0.7 is the range the expressiveness notes give for wrists and
    /// props [D].
    std::array<std::array<double, 2>, 3> zeta{{{0, 0.9}, {0.5, 0.55}, {1, 0.35}}};
    double exaggerate = 0.3; ///< The deviation's scale at level 1.
    /// Full-scale accent of the authored stride, climb and swing. The same style
    /// slider drives this and the upper body's springs, including at the endpoints.
    double actionGain = 1;
    double actionLevel(double slider) const {
        return std::clamp(slider * actionGain, 0.0, 1.0);
    }
    struct Hair {
        double freq = 3; ///< Hz.
        double zeta = 0.3;
        double gain = 2.5; ///< Degrees of bend per m/s^2 of acceleration, + = backward [D].
        double max = 35;   ///< Degrees.
    } hair;
};

/// @brief What the style layer keeps between frames. Prototype: `st`.
struct StyleState {
    /// By bone: the sprung joint parameters and their rates; unset until the bone's first frame.
    std::array<std::optional<rig::JointParams>, rig::maxBones> position{};
    std::array<rig::JointParams, rig::maxBones> velocity{};
    double hair = 0;                   ///< The crest's bend (degrees) ...
    double hairV = 0;                  ///< ... and its rate.
    std::optional<double> rootX{};     ///< The last root x (`st.rx`).
    std::optional<double> rootSpeed{}; ///< The root's horizontal speed in m/s (`st.rvel`).
};

/// @brief Per-call options of `applyStyle`. Prototype: `opts`.
struct StyleOptions {
    std::optional<double> level{}; ///< Unset: `StyleTuning::level`.
    /// Joint parameters of the rest pose the deviation is measured from; unset: all zero.
    std::optional<std::array<rig::JointParams, rig::maxBones>> base{};
    std::optional<Cheat> cheat{}; ///< For `batClear`; unset: 10, 20, 25.
};

/// @brief The pose with the upper body's joint parameters sprung and exaggerated, the hair's bend set and
/// the carried bat cleared of the head. A frame with `dtSeconds` <= 0 restarts every spring at its target.
/// The bat is cleared only when the body holds one (`batClear`'s assumption: the right hand).
Pose applyStyle(const Body& body, const Tuning& tuning, const StyleTuning& style, StyleState& state,
                const Pose& pose, double dtSeconds, const StyleOptions& options = {});

} // namespace prkos::biped
