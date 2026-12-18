/// @file
/// @brief The movement's cards - the speed curve, the jump curve, the climb rhythm and the physics - drawn
/// on the shared tuning, for every page that shows them.
/// @details The Curves page and the Course page edit the same `MovementTuning` of the `SharedTuning`: the
/// charts (`workbench/curveCharts.hpp`) with their presets and "Defaults", and the physics panel from the
/// engine's slider table in groups. After any edit the batter's model (`SharedTuning::model()`) is brought
/// up to the tuning at once and the shared revision counted, so the other page's cards and summary follow.
/// Each card draws a collapsing header and returns whether the tuning changed this frame; a live marker
/// shows where a character's body is on its curve.
///
/// @code
///   puppetworks::MovementCards cards(shared);                     // once per page
///   // in the page's frame, inside a child window:
///   cards.speedCurve(&body);   cards.jumpCurve(&body);
///   cards.climbRhythm(&body, motion.slope.handLead);
///   cards.physics(motion.roll.v);
/// @endcode
#pragma once
#include "workbench/curveCharts.hpp"
#include "workbench/sharedTuning.hpp"

#include "toolkit/graphEditor.hpp"

namespace puppetworks {

class MovementCards {
public:
    explicit MovementCards(SharedTuning& shared);

    /// @param live The body whose place on the curve is marked; null: no marker.
    bool speedCurve(const prkos::platformer::Body* live);
    bool jumpCurve(const prkos::platformer::Body* live);
    /// @param handLead The batter's slope tuning's hand lead (`biped::Tuning::slope.handLead`).
    bool climbRhythm(const prkos::platformer::Body* live, double handLead);
    /// @param rollSpeedMs The horizontal speed from which a landing rolls (`biped::Tuning::roll.v`).
    bool physics(double rollSpeedMs);

private:
    bool curveEditor(CurveChart& chart, toolkit::Graph& graph, toolkit::GraphDrag& drag, const char* id,
                     const prkos::platformer::Body* live);
    void edited();

    SharedTuning& shared_;
    CurveChart speed_;
    CurveChart jump_;
    ClimbChart climb_;
    toolkit::Graph speedGraph_, jumpGraph_, climbGraph_;
    toolkit::GraphDrag speedDrag_, jumpDrag_, climbDrag_;
    PhysicsSummary summary_;
    std::uint64_t summaryOf_ = ~std::uint64_t(0);
};

} // namespace puppetworks
