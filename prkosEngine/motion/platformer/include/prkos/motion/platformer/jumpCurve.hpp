/// @file
/// @brief A jump's height over time, drawn as a curve, and the state of a jump that follows it.
/// @details For each kind of jump (from the ground, the double jump in the air):
///
///     the rise:   h(t) = H U(t / Tu)                0 <= t <= Tu          (U: 0 -> 1; h above the take-off)
///     the fall:   h(t) = H' F((t - Tu) / Tf')       Tu <= t <= Tu + Tf'   (F: 1 -> 0; back to the take-off's
///     height) below it:   the body's gravity, from the curve's last speed, up to the fall speed's cap
///
/// U and F are cubic Béziers in the unit square (`math::UnitCurve`). The Parabola preset is the
/// ballistic jump exactly (U(u) = 1 - (1 - u)^2, F(u) = 1 - u^2): the same as a constant gravity
/// 2 H / Tu^2 with the take-off speed 2 H / Tu. The default is the Snappy rise and the Hang fall.
///
/// Released early (a lower jump) the rest of the rise shrinks: from the release on its time by c and its
/// height by c^2, so the speed drops to c of what it was and the apex comes sooner and lower; for the
/// parabola that is exactly the ballistic jump with its speed cut to c. A fall from a lower apex H'
/// takes Tf' = Tf sqrt(H' / H), as a free fall would, with F's shape. A head against a ceiling: the fall
/// from there. The curve only gives the vertical speed of each step (vy = -dh/dt), so collisions stay
/// the body's.
///
/// Heights are factors of the character's stature. Inside a `JumpState` lengths are game units (4 cm),
/// h upwards; the speed returned is y downwards, units/s.
///
/// @code
///   using namespace prkos::platformer;
///   JumpCurves curves;                                   // the default profiles
///   JumpState jump = curves.start(JumpKind::Jump);
///   while (auto vy = curves.verticalSpeed(jump, 1.0 / 120)) {   // nothing once the curve is over
///       if (!jumpKeyHeld) { curves.release(jump, 0.42); }
///       y += *vy / 120;
///   }
///   JumpFlight held = curves.simulate(JumpKind::Jump, std::nullopt, 1);   // for a chart: apex 3.5 m
/// @endcode
#pragma once
#include "prkos/math/unitCurve.hpp"
#include "prkos/motion/platformer/curvePreset.hpp"

#include <optional>
#include <span>
#include <vector>

namespace prkos::platformer {

/// @brief The jumps that follow a height curve.
enum class JumpKind { Jump, Double };

/// @brief One jump's curve: its height, the times of its two parts and their shapes.
struct JumpProfile {
    double heightStatures;       ///< H as a factor of the character's stature.
    double riseSeconds;          ///< Tu: take-off to apex, s.
    double fallSeconds;          ///< Tf: apex back to the take-off's height, s, for the full height.
    math::UnitCurveHandles rise; ///< U's handles (a part from 0 to 1).
    math::UnitCurveHandles fall; ///< F's handles (a part from 1 to 0).
};

/// @brief The profiles of both jumps, with the defaults the movement was tuned at: the Snappy rise and
/// the Hang fall, timed as a real jump (landings and the double jump's salto are animated to the times).
struct JumpProfiles {
    /// The jump: twice the stature (3.5 m) in 0.33 s.
    JumpProfile jump{2, 0.33, 0.33, {0.08, 0.7, 0.45, 1}, {0.6, 1, 0.85, 0.45}};
    /// The double jump: 0.97 of the stature (1.70 m) in 0.29 s.
    JumpProfile doubleJump{0.97, 0.29, 0.29, {0.08, 0.7, 0.45, 1}, {0.6, 1, 0.85, 0.45}};
    /// The character's height, m: the jumps' heights are factors of it.
    double statureMetres = 1.75;

    const JumpProfile& of(JumpKind kind) const {
        return kind == JumpKind::Jump ? jump : doubleJump;
    }
    /// @return A jump's full height H, m.
    double heightMetres(JumpKind kind) const {
        return of(kind).heightStatures * statureMetres;
    }
};

/// @brief The preset shapes of the jump curves' editor: Parabola (constant gravity: the physical jump),
/// Hang (a long float at the top), Snappy (fast off the ground, a short top, a hard fall), Linear
/// (constant speed up and down). Keys: `para`, `hang`, `snap`, `linear`.
std::span<const CurvePreset> jumpCurvePresets();

/// @brief A jump under way. Plain data: copy it to look ahead (step the copy with `verticalSpeed`).
struct JumpState {
    /// Rise: up the first curve. Fall: down the second. Free: the curve is over, gravity takes on.
    enum class Phase { Rise, Fall, Free };
    JumpKind kind = JumpKind::Jump;
    Phase phase = Phase::Rise;
    double u = 0;          ///< Progress through the phase's curve, 0..1.
    double rate = 0;       ///< du/dt, 1/s.
    double base = 0;       ///< The rise: h = base + scale * fullHeight * U(u), units.
    double scale = 1;      ///< 1, or the square of what a release kept.
    double fullHeight = 0; ///< H, units.
    double apexHeight = 0; ///< H': the height the fall started from, units.
    double height = 0;     ///< h now, units above the take-off.
    bool released = false; ///< The rise has been shrunk by a release (once only).
    double endSpeed = 0;   ///< The speed the curve ended with, units/s downwards (set on reaching Free).
    double push = 0;       ///< A hit's change of speed on top of the curve's, units/s downwards (`push`).
};

/// @brief A whole flight sampled for a chart, from take-off back to the take-off's height.
struct JumpFlight {
    /// A sample: time since the take-off and height above it.
    struct Sample {
        double seconds;
        double heightMetres;
    };
    std::vector<Sample> samples; ///< Every 1/240 s, from (0, 0).
    double apexMetres = 0;       ///< The highest sample.
    double landingSpeed = 0;     ///< The speed at the take-off's height, m/s downwards.
    double seconds = 0;          ///< The flight's time.
};

/// @brief The jump curves of both jumps, sampled. Build it when a profile changes, not per frame.
class JumpCurves {
public:
    JumpCurves() : JumpCurves(JumpProfiles{}) {}
    explicit JumpCurves(const JumpProfiles& profiles);

    const JumpProfiles& profiles() const {
        return profiles_;
    }
    /// @return The sampled rise (U) of a jump.
    const math::UnitCurve& rise(JumpKind kind) const {
        return rise_[index(kind)];
    }
    /// @return The sampled fall (F) of a jump.
    const math::UnitCurve& fall(JumpKind kind) const {
        return fall_[index(kind)];
    }

    /// @return A jump at its take-off.
    JumpState start(JumpKind kind) const;
    /// @brief One step along the curve.
    /// @return The vertical speed (y downwards, units/s) that follows the curve over `dt`, with the jump's
    /// `push`; nothing once the curve is over (the caller's gravity goes on from the speed it had).
    std::optional<double> verticalSpeed(JumpState& jump, double dt) const;
    /// @brief The jump key let go: the rest of the rise shrinks (time by `keeps`, height by its square).
    /// Does nothing after the rise, a second time, or for `keeps` of 1 or more; `keeps` is at least 0.05.
    void release(JumpState& jump, double keeps) const;
    /// @brief The head against a ceiling: a rise becomes the fall from the height reached, and a push up
    /// is spent.
    void bump(JumpState& jump) const;

    /// @brief The whole flight to the take-off's height (for a chart and a summary).
    /// @param releaseAtSeconds When the key is let go; nothing for a held jump.
    /// @param keeps What the release keeps (see `release`).
    JumpFlight simulate(JumpKind kind, std::optional<double> releaseAtSeconds, double keeps) const;

    /// @brief A point on an editor's chart of one jump: the rise, then the fall.
    struct ChartPoint {
        JumpKind kind;
        double seconds; ///< Along the chart's time axis.
        double heightMetres;
    };
    /// @brief Where a jump under way lies on the chart; nothing once its curve is over.
    std::optional<ChartPoint> chartPoint(const JumpState& jump) const;

private:
    static constexpr int index(JumpKind kind) {
        return kind == JumpKind::Jump ? 0 : 1;
    }
    double heightOf(const JumpState& jump) const;
    void toFall(JumpState& jump, double apexHeight) const;

    JumpProfiles profiles_;
    math::UnitCurve rise_[2];
    math::UnitCurve fall_[2];
};

} // namespace prkos::platformer
