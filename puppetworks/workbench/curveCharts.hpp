/// @file
/// @brief The Curves page's three charts as head-less editors: what each shows of the movement's numbers,
/// and what dragging its handles, a preset or "Defaults" does to them.
/// @details The prototype's editors (curve.js for the speed and the jump curves, climbRhythm.js for the
/// climb) draw on a canvas and change their numbers in the pointer's handlers. Here each chart describes
/// itself as a `toolkit::Graph` (drawn and hit-tested by `toolkit::graphEditor`) and takes the handle the
/// widget reports dragged, in chart units, back into a `MovementTuning`. The page rebuilds the model from
/// the tuning (`refreshModel`) and describes the chart again.
///
/// Speed and jump: two tabs (Run / Walk, Jump / Double), each curve in two parts - the rise (speed-up,
/// rise) over T1 up to the top Y, the fall (stop, fall) over T2 from it, a cruise of `gap` between. The
/// handles, by index: 0, 1 the rise's Bézier points; 2, 3 the fall's; 4 the top (T1 and Y); 5 the end (T2).
/// Dragging the speed chart's top sets the gait's speed (`Params::runSpeed`, `walkSpeed`); the jump
/// chart's sets the jump's height.
///
/// Climb: one cycle of the speed along the slope, the feet's and the bat's swings in lanes below. The
/// handles: 0 the average (`Params::climbSpeed`), 1 the cycle's end (Tc), 2 the push's peak (its phase and
/// sharpness), 3 the trough (the share between pushes), 4 the stance's end (duty), a bar in the lanes.
///
/// @code
///   puppetworks::MovementTuning tuning;
///   prkos::platformer::Model model = puppetworks::buildModel(tuning);
///   puppetworks::CurveChart speed(puppetworks::CurveChart::Kind::Speed, tuning);
///   toolkit::Graph graph;
///   speed.describe(tuning, model, speed.live(body, model), graph);   // every frame
///   const toolkit::GraphEvents events = toolkit::graphEditor("speed", graph, drag, width, height);
///   if (events.grabbed) speed.grab(*events.grabbed);
///   if (events.dragged && speed.drag(*events.dragged, events.value, tuning)) refreshModel(model, tuning);
///   if (events.released) speed.release(tuning);
/// @endcode
#pragma once
#include "prkos/motion/platformer/body.hpp"
#include "prkos/motion/platformer/model.hpp"
#include "toolkit/graph.hpp"
#include "workbench/movementTuning.hpp"

#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <string_view>

namespace puppetworks {

/// @brief A live point on a chart: where the running character is on the curve now.
struct LivePoint {
    int tab = 0;        ///< The curve it is on (a two-part chart's tab).
    double seconds = 0; ///< Along the chart's time axis.
    double value = 0;   ///< In the chart's unit (m/s, m).
};

/// @brief The speed or the jump curves' chart.
class CurveChart {
public:
    enum class Kind { Speed, Jump };
    /// @brief The two parts of a curve; the presets act on the one grabbed last.
    enum class Part { Rise, Fall };
    struct Tab {
        std::string_view label;
        toolkit::Rgba colour;
    };
    /// The handles' indices.
    enum Handle : std::size_t { RiseFirst, RiseSecond, FallFirst, FallSecond, Top, End, handleCount };

    CurveChart(Kind kind, const MovementTuning& tuning);

    Kind kind() const {
        return kind_;
    }
    std::span<const Tab> tabs() const;
    int tab() const {
        return tab_;
    }
    void selectTab(int tab);
    Part part() const {
        return part_;
    }
    /// @return The grabbed part's name: "speed-up", "stop", "rise" or "fall".
    std::string_view partName() const;
    /// @return The preset shapes (`speedCurvePresets`, `jumpCurvePresets`).
    std::span<const prkos::platformer::CurvePreset> presets() const;

    /// @brief Describe the chart as it stands: the other tab's curve faint, this tab's bright with its
    /// handles, tangents and labels, the jump's tap flight dashed, the live point.
    void describe(const MovementTuning& tuning, const prkos::platformer::Model& model,
                  std::optional<LivePoint> live, toolkit::Graph& graph) const;

    /// @brief A handle was taken: its part becomes the one the presets act on.
    void grab(std::size_t handle);
    /// @brief A handle dragged to `at` (chart units). @return Whether the tuning changed.
    bool drag(std::size_t handle, prkos::math::Vec2 at, MovementTuning& tuning) const;
    /// @brief The drag ended: the axes fit the curves again.
    void release(const MovementTuning& tuning);
    /// @brief The preset's shape on the grabbed part of this tab's curve.
    void applyPreset(std::size_t preset, MovementTuning& tuning) const;
    /// @brief This chart's curves back to their defaults (the speeds and heights of the parameters stay).
    void defaults(MovementTuning& tuning);

    /// @return Where the body is on this chart's curves now, if it is on one: the speed chart's not while
    /// she climbs or slides (her speed curve keeps its state then, but does not move her).
    std::optional<LivePoint> live(const prkos::platformer::Body& body,
                                  const prkos::platformer::Model& model) const;

    /// @brief One tab's curve in chart units.
    struct Curve {
        double rise = 0; ///< T1, s.
        double fall = 0; ///< T2, s.
        double gap = 0;  ///< The cruise between, s.
        double top = 0;  ///< Y.
        prkos::math::UnitCurveHandles riseHandles{};
        prkos::math::UnitCurveHandles fallHandles{};
    };
    /// @return A tab's curve as the tuning has it.
    Curve curve(const MovementTuning& tuning, int tab) const;

    /// @return The time axis's end and the value axis's top the chart is fitted to.
    double span() const {
        return span_;
    }
    double top() const {
        return yMax_;
    }

private:
    void store(MovementTuning& tuning, int tab, const Curve& curve) const;
    void fit(const MovementTuning& tuning);

    Kind kind_;
    int tab_ = 0;
    Part part_ = Part::Rise;
    double span_ = 1;
    double yMax_ = 1;
};

/// @brief The climb rhythm's chart.
class ClimbChart {
public:
    enum Handle : std::size_t { Average, CycleEnd, Peak, Trough, Duty, handleCount };
    /// The lanes under the speed: the right foot, the left foot, the bat's stab.
    static constexpr std::array<std::string_view, 3> lanes{"R foot", "L foot", "bat"};

    explicit ClimbChart(const MovementTuning& tuning);

    /// @param handLead How far the bat's stab follows the left foot, cycles
    /// (`biped::Tuning::slope.handLead`).
    void describe(const MovementTuning& tuning, const prkos::platformer::Model& model, double handLead,
                  std::optional<LivePoint> live, toolkit::Graph& graph) const;
    /// @brief A handle dragged to `at`. The trough reads the rhythm as `model` has it.
    bool drag(std::size_t handle, prkos::math::Vec2 at, MovementTuning& tuning,
              const prkos::platformer::Model& model) const;
    void release(const MovementTuning& tuning);
    void applyPreset(std::size_t preset, MovementTuning& tuning);
    void defaults(MovementTuning& tuning);
    /// @return The climb's phase and speed along the slope while the body climbs.
    std::optional<LivePoint> live(const prkos::platformer::Body& body, const MovementTuning& tuning) const;

    double span() const {
        return span_;
    }
    double top() const {
        return yMax_;
    }

private:
    void fit(const MovementTuning& tuning);
    double span_ = 1;
    double yMax_ = 10;
};

} // namespace puppetworks
