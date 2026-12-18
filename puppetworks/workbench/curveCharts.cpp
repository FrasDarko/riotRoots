#include "workbench/curveCharts.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>

namespace puppetworks {
namespace {
namespace pl = prkos::platformer;
using prkos::math::Vec2;
using toolkit::Rgba;

constexpr double speedGapSeconds = 0.3; // the cruise drawn between the speed-up and the stop
constexpr double perMetre = pl::unitsPerMetre;

constexpr Rgba faint = Rgba::hex(0x3d525e);
constexpr Rgba dim = Rgba::hex(0x8fa4ae);
constexpr Rgba otherHandle = Rgba::hex(0x9aabb2);
constexpr Rgba white = Rgba::hex(0xffffff);
constexpr Rgba liveRed = Rgba::hex(0xe8523f);
constexpr Rgba liveYellow = Rgba::hex(0xffd24a);

constexpr std::array<CurveChart::Tab, 2> speedTabs{
    {{"Run", Rgba::hex(0xe0a030)}, {"Walk", Rgba::hex(0x5fb8d8)}}};
constexpr std::array<CurveChart::Tab, 2> jumpTabs{
    {{"Jump", Rgba::hex(0x9ad46a)}, {"Double", Rgba::hex(0xc78ae0)}}};

double clamp01(double v) {
    return std::clamp(v, 0.0, 1.0);
}
double hundredths(double v) {
    return std::round(v * 100) / 100;
}
double wrap(double x) {
    return x - std::floor(x);
}
/// The grid step of a time axis, as the prototype's charts choose it.
double timeStep(double span) {
    return span > 2 ? 0.5 : span > 1 ? 0.2 : 0.1;
}

void setLabel(toolkit::GraphLabel& label, Vec2 at, float dx, float dy, const char* text, Rgba colour = dim) {
    label.at = at;
    label.offsetX = dx;
    label.offsetY = dy;
    label.text.assign(text);
    label.colour = colour;
    label.keepInside = true;
}

void setTrace(toolkit::GraphTrace& trace, Rgba colour, float width, toolkit::Stroke stroke,
              std::string_view readout = {}) {
    trace.colour = colour;
    trace.widthPx = width;
    trace.stroke = stroke;
    trace.readout = readout;
}

} // namespace

// ---- the speed and jump curves ---------------------------------------------------------------------

CurveChart::CurveChart(Kind kind, const MovementTuning& tuning) : kind_(kind) {
    fit(tuning);
}

std::span<const CurveChart::Tab> CurveChart::tabs() const {
    return kind_ == Kind::Speed ? std::span<const Tab>(speedTabs) : std::span<const Tab>(jumpTabs);
}

void CurveChart::selectTab(int tab) {
    tab_ = std::clamp(tab, 0, 1);
}

std::string_view CurveChart::partName() const {
    if (kind_ == Kind::Speed) {
        return part_ == Part::Rise ? "speed-up" : "stop";
    }
    return part_ == Part::Rise ? "rise" : "fall";
}

std::span<const pl::CurvePreset> CurveChart::presets() const {
    return kind_ == Kind::Speed ? pl::speedCurvePresets() : pl::jumpCurvePresets();
}

CurveChart::Curve CurveChart::curve(const MovementTuning& tuning, int tab) const {
    if (kind_ == Kind::Speed) {
        const pl::SpeedProfile& p = tab == 0 ? tuning.speed.run : tuning.speed.walk;
        const double speed = tab == 0 ? tuning.params.runSpeed : tuning.params.walkSpeed;
        return {p.riseSeconds, p.stopSeconds, speedGapSeconds, speed / perMetre, p.rise, p.stop};
    }
    const pl::JumpProfile& p = tab == 0 ? tuning.jump.jump : tuning.jump.doubleJump;
    return {p.riseSeconds, p.fallSeconds, 0, p.heightStatures * tuning.jump.statureMetres, p.rise, p.fall};
}

void CurveChart::store(MovementTuning& tuning, int tab, const Curve& c) const {
    if (kind_ == Kind::Speed) {
        pl::SpeedProfile& p = tab == 0 ? tuning.speed.run : tuning.speed.walk;
        p.riseSeconds = c.rise;
        p.stopSeconds = c.fall;
        p.rise = c.riseHandles;
        p.stop = c.fallHandles;
        (tab == 0 ? tuning.params.runSpeed : tuning.params.walkSpeed) = c.top * perMetre;
        return;
    }
    pl::JumpProfile& p = tab == 0 ? tuning.jump.jump : tuning.jump.doubleJump;
    p.riseSeconds = c.rise;
    p.fallSeconds = c.fall;
    p.rise = c.riseHandles;
    p.fall = c.fallHandles;
    p.heightStatures = c.top / tuning.jump.statureMetres;
}

void CurveChart::fit(const MovementTuning& tuning) {
    double longest = 0.6;
    for (int t = 0; t < 2; ++t) {
        const Curve c = curve(tuning, t);
        longest = std::max(longest, c.rise + c.gap + c.fall);
    }
    span_ = longest * 1.25;
    if (kind_ == Kind::Speed) {
        yMax_ = 12;
    } else {
        yMax_ = std::max(2.0, std::ceil(std::max(curve(tuning, 0).top, curve(tuning, 1).top) * 1.25));
    }
}

void CurveChart::describe(const MovementTuning& tuning, const pl::Model& model, std::optional<LivePoint> live,
                          toolkit::Graph& graph) const {
    using toolkit::HandleShape;
    using toolkit::Stroke;
    graph.margins = {};
    graph.x = {.minimum = 0, .maximum = span_, .gridStep = timeStep(span_), .unit = "s", .decimals = 1};
    graph.y = {.minimum = 0,
               .maximum = yMax_,
               .gridStep = yMax_ > 8 ? 2.0 : 1.0,
               .unit = kind_ == Kind::Speed ? "m/s" : "m"};
    toolkit::GraphBuilder build(graph);
    const auto& names = kind_ == Kind::Speed ? std::array<const char*, 3>{"Ta", "Td", "V"}
                                             : std::array<const char*, 3>{"Tu", "Tf", "H"};
    const auto riseCurve = [&](int t) -> const prkos::math::UnitCurve& {
        return kind_ == Kind::Speed
                   ? model.speedCurves.rise(t == 0 ? pl::Gait::Run : pl::Gait::Walk)
                   : model.jumpCurves.rise(t == 0 ? pl::JumpKind::Jump : pl::JumpKind::Double);
    };
    const auto fallCurve = [&](int t) -> const prkos::math::UnitCurve& {
        return kind_ == Kind::Speed
                   ? model.speedCurves.stop(t == 0 ? pl::Gait::Run : pl::Gait::Walk)
                   : model.jumpCurves.fall(t == 0 ? pl::JumpKind::Jump : pl::JumpKind::Double);
    };

    // The jump: the tap jump (the key let go at once) dashed under the curves.
    if (kind_ == Kind::Jump) {
        const pl::JumpFlight tap = model.jumpCurves.simulate(
            tab_ == 0 ? pl::JumpKind::Jump : pl::JumpKind::Double, 0.0, tuning.params.releaseKeeps);
        toolkit::GraphTrace& dashed = build.trace();
        setTrace(dashed, Rgba::hex(0x6f848e), 1.2f, Stroke::Dashed, "tap");
        for (const pl::JumpFlight::Sample& s : tap.samples) {
            dashed.points.push_back({s.seconds, s.heightMetres});
        }
        char text[48];
        std::snprintf(text, sizeof text, "tap %.2f m", tap.apexMetres);
        setLabel(build.label(), {tap.seconds * 0.5, tap.apexMetres}, -16, -16, text, Rgba::hex(0x6f848e));
    }

    // The other tab faint, then this one.
    for (const int t : {1 - tab_, tab_}) {
        const Curve c = curve(tuning, t);
        const bool on = t == tab_;
        toolkit::GraphTrace& trace = build.trace();
        setTrace(trace, on ? tabs()[std::size_t(t)].colour : faint, on ? 2.2f : 1.4f, Stroke::Solid,
                 on ? tabs()[std::size_t(t)].label : std::string_view{});
        const prkos::math::UnitCurve& a = riseCurve(t);
        const prkos::math::UnitCurve& d = fallCurve(t);
        for (int i = 0; i <= 80; ++i) {
            const double u = i / 80.0;
            trace.points.push_back({u * c.rise, c.top * a.at(u)});
        }
        const double fallStart = c.rise + c.gap;
        for (int i = 0; i <= 80; ++i) {
            const double u = i / 80.0;
            trace.points.push_back({fallStart + u * c.fall, c.top * d.at(u)});
        }
        if (!on) {
            continue;
        }
        const double end = fallStart + c.fall;
        const Vec2 a1{c.riseHandles[0] * c.rise, c.riseHandles[1] * c.top};
        const Vec2 a2{c.riseHandles[2] * c.rise, c.riseHandles[3] * c.top};
        const Vec2 d1{fallStart + c.fallHandles[0] * c.fall, c.fallHandles[1] * c.top};
        const Vec2 d2{fallStart + c.fallHandles[2] * c.fall, c.fallHandles[3] * c.top};
        const bool rise = part_ == Part::Rise;
        const std::string_view riseName = kind_ == Kind::Speed ? "speed-up" : "rise";
        const std::string_view fallName = kind_ == Kind::Speed ? "stop" : "fall";
        build.handle() = {
            .at = a1, .colour = rise ? white : otherHandle, .anchor = Vec2{0, 0}, .name = riseName};
        build.handle() = {
            .at = a2, .colour = rise ? white : otherHandle, .anchor = Vec2{c.rise, c.top}, .name = riseName};
        build.handle() = {.at = d1,
                          .colour = rise ? otherHandle : white,
                          .anchor = Vec2{fallStart, c.top},
                          .name = fallName};
        build.handle() = {
            .at = d2, .colour = rise ? otherHandle : white, .anchor = Vec2{end, 0}, .name = fallName};
        build.handle() = {.at = {c.rise, c.top},
                          .shape = HandleShape::Square,
                          .colour = tabs()[std::size_t(t)].colour,
                          .name = kind_ == Kind::Speed ? "Ta and V" : "Tu and H"};
        build.handle() = {.at = {end, 0},
                          .shape = HandleShape::Square,
                          .colour = tabs()[std::size_t(t)].colour,
                          .name = kind_ == Kind::Speed ? "Td" : "Tf"};
        char text[48];
        std::snprintf(text, sizeof text, "%s %.2f s", names[0], c.rise);
        setLabel(build.label(), {c.rise / 2, 0}, -18, -14, text);
        std::snprintf(text, sizeof text, "%s %.2f s", names[1], c.fall);
        setLabel(build.label(), {end, 0}, 8, -20, text);
        std::snprintf(text, sizeof text, kind_ == Kind::Speed ? "%s %.1f" : "%s %.2f", names[2], c.top);
        setLabel(build.label(), {c.rise, c.top}, 8, -16, text);
    }
    if (live) {
        build.graph().marker = toolkit::GraphMarker{
            .at = {live->seconds, live->value}, .colour = liveRed, .minY = -0.2, .maxY = yMax_};
    }
}

void CurveChart::grab(std::size_t handle) {
    part_ = handle == RiseFirst || handle == RiseSecond || handle == Top ? Part::Rise : Part::Fall;
}

bool CurveChart::drag(std::size_t handle, Vec2 at, MovementTuning& tuning) const {
    Curve c = curve(tuning, tab_);
    const double fallStart = c.rise + c.gap;
    const double t = at.x;
    const double v = at.y;
    switch (handle) {
    case Top: {
        c.rise = std::max(0.02, hundredths(t));
        const double step = kind_ == Kind::Speed ? 0.1 : 0.05;
        const double lowest = kind_ == Kind::Speed ? 0.3 : 0.1;
        c.top = std::clamp(std::round(v / step) * step, lowest, yMax_);
        break;
    }
    case End:
        c.fall = std::max(0.02, hundredths(t - fallStart));
        break;
    case RiseFirst:
        c.riseHandles[0] = clamp01(t / c.rise);
        c.riseHandles[1] = clamp01(v / c.top);
        break;
    case RiseSecond:
        c.riseHandles[2] = clamp01(t / c.rise);
        c.riseHandles[3] = clamp01(v / c.top);
        break;
    case FallFirst:
        c.fallHandles[0] = clamp01((t - fallStart) / c.fall);
        c.fallHandles[1] = clamp01(v / c.top);
        break;
    case FallSecond:
        c.fallHandles[2] = clamp01((t - fallStart) / c.fall);
        c.fallHandles[3] = clamp01(v / c.top);
        break;
    default:
        return false;
    }
    const Curve before = curve(tuning, tab_);
    store(tuning, tab_, c);
    const Curve after = curve(tuning, tab_);
    return after.rise != before.rise || after.fall != before.fall || after.top != before.top ||
           after.riseHandles != before.riseHandles || after.fallHandles != before.fallHandles;
}

void CurveChart::release(const MovementTuning& tuning) {
    fit(tuning);
}

void CurveChart::applyPreset(std::size_t preset, MovementTuning& tuning) const {
    if (preset >= presets().size()) {
        return;
    }
    Curve c = curve(tuning, tab_);
    (part_ == Part::Rise ? c.riseHandles : c.fallHandles) =
        part_ == Part::Rise ? presets()[preset].rising : presets()[preset].falling;
    store(tuning, tab_, c);
}

void CurveChart::defaults(MovementTuning& tuning) {
    if (kind_ == Kind::Speed) {
        tuning.speed = {};
    } else {
        tuning.jump = {};
    }
    fit(tuning);
}

std::optional<LivePoint> CurveChart::live(const pl::Body& body, const pl::Model& model) const {
    if (kind_ == Kind::Speed) {
        if (body.climb || body.slide) {
            return std::nullopt; // the ground's speed curve keeps its state, but it does not move her here
        }
        const auto point = model.speedCurves.chartPoint(body.groundSpeedPoint, speedGapSeconds);
        if (!point) {
            return std::nullopt;
        }
        return LivePoint{point->gait == pl::Gait::Run ? 0 : 1, point->seconds, point->speed / perMetre};
    }
    if (!body.jump) {
        return std::nullopt;
    }
    const auto point = model.jumpCurves.chartPoint(*body.jump);
    if (!point) {
        return std::nullopt;
    }
    return LivePoint{point->kind == pl::JumpKind::Jump ? 0 : 1, point->seconds, point->heightMetres};
}

// ---- the climb's rhythm ----------------------------------------------------------------------------

ClimbChart::ClimbChart(const MovementTuning& tuning) {
    fit(tuning);
}

void ClimbChart::fit(const MovementTuning& tuning) {
    span_ = tuning.climb.cycleSeconds * 1.18;
    const pl::ClimbRhythm rhythm(tuning.climb);
    yMax_ = std::max(2.0, std::ceil(tuning.params.climbSpeed / perMetre * rhythm.peak() * 1.15));
}

void ClimbChart::describe(const MovementTuning& tuning, const pl::Model& model, double handLead,
                          std::optional<LivePoint> live, toolkit::Graph& graph) const {
    using toolkit::HandleShape;
    using toolkit::Stroke;
    const pl::ClimbRhythmParams& p = tuning.climb;
    const pl::ClimbRhythm& rhythm = model.climbRhythm;
    const double average = tuning.params.climbSpeed / perMetre;
    const double cycle = p.cycleSeconds;
    graph.margins = {.left = 40};
    graph.x = {.minimum = 0, .maximum = span_, .gridStep = timeStep(span_), .unit = "s", .decimals = 1};
    graph.y = {.minimum = 0,
               .maximum = yMax_,
               .gridStep = yMax_ > 12  ? 4.0
                           : yMax_ > 6 ? 2.0
                                       : 1.0,
               .unit = "m/s"};
    toolkit::GraphBuilder build(graph);

    // The touchdowns (the right foot at 0 and Tc, the left at Tc / 2) down through the lanes, the average.
    for (const double t : {0.0, cycle / 2, cycle}) {
        build.rule() = {
            .vertical = true, .at = t, .throughLanes = true, .colour = faint, .stroke = Stroke::Dotted};
    }
    build.rule() = {.vertical = false, .at = average, .from = 0.0, .to = cycle, .colour = dim};

    // The speed over the cycle, and on into the next faint.
    toolkit::GraphTrace& speed = build.trace();
    setTrace(speed, Rgba::hex(0xe07a5f), 2.2f, Stroke::Solid, "speed");
    for (int i = 0; i <= 160; ++i) {
        const double t = cycle * i / 160;
        speed.points.push_back({t, average * rhythm.speedShare(t / cycle)});
    }
    toolkit::GraphTrace& next = build.trace();
    setTrace(next, Rgba::hex(0x5a4a48), 1.4f, Stroke::Solid);
    for (int i = 0; i <= 40; ++i) {
        const double t = cycle + (span_ - cycle) * i / 40;
        next.points.push_back({t, average * rhythm.speedShare(t / cycle)});
    }

    // The lanes: each limb's swings, the swing foot's speed in it as the minimum-jerk bell 30 u^2 (1-u)^2.
    const std::array<double, 3> offsets{0, 0.5, 0.5 + handLead};
    for (std::size_t i = 0; i < lanes.size(); ++i) {
        toolkit::GraphLane& lane = build.lane();
        lane.name = lanes[i];
        lane.fill = i == 2 ? Rgba::hex(0xc9a46a, 0.85f) : Rgba::hex(0x7fb0c8, 0.85f);
        lane.background = Rgba::hex(0x22303a);
        lane.span = std::array<double, 2>{0, cycle};
        toolkit::LaneArea* area = nullptr;
        for (int k = 0; k <= 200; ++k) {
            const double t = cycle * k / 200;
            const double phase = wrap(t / cycle + offsets[i]);
            if (phase >= p.duty) {
                const double u = (phase - p.duty) / (1 - p.duty);
                const double bell = 30 * u * u * (1 - u) * (1 - u) / 1.875;
                if (!area) {
                    area = &build.area();
                }
                area->top.push_back({t, 0.25 + 0.75 * bell});
            } else {
                area = nullptr;
            }
        }
    }

    // The handles.
    const double half = cycle / 2;
    build.handle() = {.at = {cycle, average}, .shape = HandleShape::Square, .colour = dim, .name = "average"};
    build.handle() = {
        .at = {cycle, 0}, .shape = HandleShape::Square, .colour = Rgba::hex(0xe07a5f), .name = "Tc"};
    build.handle() = {.at = {p.pushPhase * half, average * rhythm.peak()}, .colour = white, .name = "peak"};
    build.handle() = {
        .at = {wrap(p.pushPhase + 0.5) * half, average * rhythm.trough()}, .colour = white, .name = "trough"};
    build.handle() = {
        .at = {p.duty * cycle, 0}, .shape = HandleShape::Bar, .colour = white, .lane = 0, .name = "stance"};
    char text[96];
    std::snprintf(text, sizeof text, "avg %.1f m/s", average);
    setLabel(build.label(), {cycle, average}, 8, -16, text);
    std::snprintf(text, sizeof text, "Tc %.2f s · step %.2f m · stance %d%%", cycle, average * cycle / 2,
                  int(std::lround(p.duty * 100)));
    setLabel(build.label(), {0, 0}, 4, -14, text);
    if (live) {
        build.graph().marker = toolkit::GraphMarker{
            .at = {live->seconds, live->value}, .colour = liveYellow, .throughLanes = true, .maxY = yMax_};
    }
}

bool ClimbChart::drag(std::size_t handle, Vec2 at, MovementTuning& tuning, const pl::Model& model) const {
    pl::ClimbRhythmParams& p = tuning.climb;
    const pl::ClimbRhythmParams before = p;
    const double beforeSpeed = tuning.params.climbSpeed;
    const double average = tuning.params.climbSpeed / perMetre;
    switch (handle) {
    case Average:
        tuning.params.climbSpeed = std::clamp(std::round(at.y * 10) / 10, 0.3, yMax_) * perMetre;
        break;
    case CycleEnd:
        p.cycleSeconds = std::max(0.15, hundredths(at.x));
        break;
    case Peak:
        p.pushPhase = std::clamp(at.x / (p.cycleSeconds / 2), 0.0, 0.999);
        if (p.betweenShare < 1) {
            p.sharpness = pl::ClimbRhythm::sharpnessForPeak(p.betweenShare, std::max(1.02, at.y / average));
        }
        break;
    case Trough:
        p.betweenShare = model.climbRhythm.betweenShareForTrough(at.y / average);
        break;
    case Duty:
        p.duty = std::clamp(hundredths(at.x / p.cycleSeconds), 0.08, 0.92);
        break;
    default:
        return false;
    }
    return tuning.params.climbSpeed != beforeSpeed || p.cycleSeconds != before.cycleSeconds ||
           p.duty != before.duty || p.pushPhase != before.pushPhase ||
           p.betweenShare != before.betweenShare || p.sharpness != before.sharpness;
}

void ClimbChart::release(const MovementTuning& tuning) {
    fit(tuning);
}

void ClimbChart::applyPreset(std::size_t preset, MovementTuning& tuning) {
    const auto presets = pl::climbRhythmPresets();
    if (preset < presets.size()) {
        tuning.climb = presets[preset].applied(tuning.climb);
        fit(tuning);
    }
}

void ClimbChart::defaults(MovementTuning& tuning) {
    tuning.climb = {};
    fit(tuning);
}

std::optional<LivePoint> ClimbChart::live(const pl::Body& body, const MovementTuning& tuning) const {
    if (!body.climb || !body.climbBaseSpeed) {
        return std::nullopt;
    }
    const double along = std::abs(body.velocity.x) / std::cos(body.climb->angleDeg * std::numbers::pi / 180);
    return LivePoint{0, wrap(body.climbPhase) * tuning.climb.cycleSeconds, along / perMetre};
}

} // namespace puppetworks
