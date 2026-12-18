/// @file
/// @brief What a graph editor shows, as plain data, and the head-less logic its widget runs on it.
/// @details A tool describes a graph as a `Graph` in the plot's own units (seconds, metres per second, a
/// share of a cycle): two axes with their grid and units, traces (the curve edited, faint curves beside
/// it, dashed extra traces), reference rules, lanes below the plot (filled areas over the same x axis: the
/// feet's swings under a speed curve), draggable handles, labels and a live marker (where a running
/// character is on the curve now). `graphEditor` (graphEditor.hpp) draws it with Dear ImGui and reports
/// what the pointer does to the handles; what a handle *means* stays the tool's: the widget says "handle 3
/// is held at (0.42 s, 6.3 m/s)", the tool turns that into its parameters and describes the graph again.
///
/// Everything in this header is independent of ImGui and unit-tested: where the plot and its lanes lie in
/// the widget (`layoutGraph`), the mapping between values and pixels (`PlotMapping`), which handle the
/// pointer takes (`hitHandle`), how a dragged handle is held within its limits (`DragLimits::apply`), grid
/// steps (`niceStep`, `gridLines`), dashed strokes (`forEachDash`), a trace's value under the pointer
/// (`traceValueAt`) and the readout's text (`formatValue`).
///
/// Pixels here are logical interface units from the widget's top-left corner, y down; a `scale` multiplies
/// the fixed sizes (margins, lane heights, the grab radius) for the interface's scale.
///
/// @code
///   toolkit::Graph graph;
///   graph.x = {.minimum = 0, .maximum = 1.2, .gridStep = 0.2, .unit = "s", .decimals = 1};
///   graph.y = {.minimum = 0, .maximum = 12, .gridStep = 2, .unit = "m/s"};
///   graph.traces.push_back({.points = samples, .colour = toolkit::Rgba::hex(0xe0a030), .widthPx = 2.2f});
///   graph.handles.push_back({.at = {0.24, 9.6}, .shape = toolkit::HandleShape::Square});
///   graph.marker = toolkit::GraphMarker{.at = {0.1, 4.0}};
///
///   const toolkit::GraphLayout layout = toolkit::layoutGraph(graph, graph.x, graph.y, 480, 200);
///   std::optional<std::size_t> taken = toolkit::hitHandle(graph, layout, {pointerX, pointerY});
///   prkos::math::Vec2 value = layout.mapping.value({pointerX, pointerY});      // in seconds and m/s
/// @endcode
#pragma once
#include "prkos/math/vector.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace toolkit {

/// @brief A colour with straight alpha, components 0..1 (sRGB, as the interface draws).
struct Rgba {
    float r = 1;
    float g = 1;
    float b = 1;
    float a = 1;

    /// @return The colour written as 0xRRGGBB, with the given alpha.
    static constexpr Rgba hex(std::uint32_t rgb, float alpha = 1) {
        return {float((rgb >> 16) & 0xff) / 255.f, float((rgb >> 8) & 0xff) / 255.f,
                float(rgb & 0xff) / 255.f, alpha};
    }
    bool operator==(const Rgba&) const = default;
};

/// @brief How a line is drawn.
enum class Stroke { Solid, Dashed, Dotted };

/// @brief One axis of a plot.
struct GraphAxis {
    double minimum = 0;
    double maximum = 1;
    double gridStep = 0;     ///< Between grid lines, in the axis's unit; 0 picks a round step (niceStep).
    std::string_view unit{}; ///< Written at the axis's end ("s", "m/s"). Borrowed: give a literal.
    int decimals = -1;       ///< Of the tick labels and the readout; -1: as many as the grid step needs.
    bool labelTop = false;   ///< Label the last grid line too (the y axis skips it by default, as it
                             ///< leaves room for the unit).
    bool operator==(const GraphAxis&) const = default;
};

/// @brief A polyline in plot units.
struct GraphTrace {
    std::vector<prkos::math::Vec2> points;
    Rgba colour{};
    float widthPx = 1.5f;
    Stroke stroke = Stroke::Solid;
    /// The hover readout also gives this trace's value at the pointer's x (`traceValueAt`), named so.
    std::string_view readout{};
};

/// @brief A straight reference line across the plot: a level, a moment.
struct GraphRule {
    bool vertical = true; ///< At x = `at` (a moment) or at y = `at` (a level).
    double at = 0;
    std::optional<double> from{}; ///< Where it starts along the other axis, plot units; unset: the edge.
    std::optional<double> to{};   ///< Where it ends; unset: the other edge.
    bool throughLanes = false;    ///< A vertical rule goes on down through the lanes.
    Rgba colour = Rgba::hex(0x3d525e);
    Stroke stroke = Stroke::Dashed;
    float widthPx = 1;
};

/// @brief A filled area of a lane: from the lane's foot up to a curve. Points are x in plot units and y
/// from 0 (the lane's foot) to 1 (its top); the area closes along the foot.
struct LaneArea {
    std::vector<prkos::math::Vec2> top;
};

/// The most lanes a graph lays out.
inline constexpr std::size_t maxLanes = 8;

/// @brief A strip under the plot that shares its x axis: a limb's swings under a speed, say.
struct GraphLane {
    std::string_view name{}; ///< Written at the lane's left. Borrowed: give a literal.
    std::vector<LaneArea> areas;
    Rgba fill = Rgba::hex(0x7fb0c8, 0.85f);
    Rgba background = Rgba::hex(0x22303a);
    /// The lane's background from this x to that one, plot units; unset: the plot's width.
    std::optional<std::array<double, 2>> span{};
};

/// @brief Where a dragged handle may go, in plot units: each bound optional, values rounded to a step.
struct DragLimits {
    std::optional<double> minX{}, maxX{}, minY{}, maxY{};
    double stepX = 0; ///< Round x to a multiple of this; 0 leaves it.
    double stepY = 0;

    /// @return The point rounded to the steps and held within the bounds.
    prkos::math::Vec2 apply(prkos::math::Vec2 point) const;
};

/// @brief How a handle is drawn and grabbed.
enum class HandleShape {
    Round,  ///< A dot: a shape point.
    Square, ///< A square: a length or a top.
    Bar,    ///< A thin upright bar standing in a lane: grabbed by its x alone, anywhere over the lanes.
};

/// @brief A point the user drags.
struct GraphHandle {
    prkos::math::Vec2 at{}; ///< Plot units. A bar's y is not read.
    HandleShape shape = HandleShape::Round;
    Rgba colour = Rgba::hex(0xffffff);
    /// A dashed tangent is drawn from this point to the handle (a Bézier's control polygon).
    std::optional<prkos::math::Vec2> anchor{};
    int lane = 0; ///< The lane a bar stands in.
    DragLimits limits{};
    std::string_view name{}; ///< What the hover readout calls it. Borrowed: give a literal.
};

/// @brief Text placed at a point of the plot, offset in pixels.
struct GraphLabel {
    prkos::math::Vec2 at{};
    float offsetX = 0; ///< Pixels right of `at`.
    float offsetY = 0; ///< Pixels below `at`.
    std::string text;
    Rgba colour = Rgba::hex(0x8fa4ae);
    bool keepInside = true; ///< Moved left, when it would run past the widget's right edge.
};

/// @brief The live point: where something running is on the graph now.
struct GraphMarker {
    prkos::math::Vec2 at{};
    Rgba colour = Rgba::hex(0xe8523f);
    bool throughLanes = false; ///< A thin line down through the lanes at its x.
    /// The y it is drawn at is held between these (plot units), as a point off the chart still shows.
    std::optional<double> minY{}, maxY{};
};

/// @brief Space around the plot, logical pixels at interface scale 1 (the tick labels live in it).
struct GraphMargins {
    float left = 28;
    float right = 8;
    float top = 8;
    float bottom = 18;
};

/// @brief A whole graph. Rebuild it in place every frame with a `GraphBuilder`, which keeps the storage of
/// its lists and of their points.
struct Graph {
    GraphAxis x{};
    GraphAxis y{};
    GraphMargins margins{};
    std::vector<GraphTrace> traces;   ///< Drawn in order: faint ones first.
    std::vector<GraphRule> rules;     ///< Drawn under the traces.
    std::vector<GraphLane> lanes;     ///< Under the plot, top to bottom.
    std::vector<GraphHandle> handles; ///< Grabbed by index; drawn over the traces.
    std::vector<GraphLabel> labels;
    std::optional<GraphMarker> marker{};
    float laneHeightPx = 11;
    float laneGapPx = 3;
    Rgba grid = Rgba::hex(0x26343d);
    Rgba ticks = Rgba::hex(0x6f848e);
    Rgba background = Rgba::hex(0x162026);
};

/// @brief Describes a graph anew in the storage the last description left: elements are handed out in
/// order, reused (their point lists emptied, their capacity kept), and the lists are cut to what was
/// handed out when the builder goes. Axes, margins and colours are left as they are.
/// @code
///   {
///       toolkit::GraphBuilder build(graph);
///       toolkit::GraphTrace& curve = build.trace();          // points empty, capacity kept
///       curve.colour = toolkit::Rgba::hex(0xe0a030);
///       for (...) curve.points.push_back({t, v});
///       build.handle() = {.at = {0.24, 9.6}, .shape = toolkit::HandleShape::Square};
///   }                                                        // the lists now hold exactly these
/// @endcode
class GraphBuilder {
public:
    explicit GraphBuilder(Graph& graph) : graph_(graph) {
        graph_.marker.reset();
    }
    ~GraphBuilder();
    GraphBuilder(const GraphBuilder&) = delete;
    GraphBuilder& operator=(const GraphBuilder&) = delete;

    /// @return The next trace, with its other fields as they were: set every field you use.
    GraphTrace& trace();
    GraphRule& rule();
    /// @return The next lane, its areas emptied (their storage kept).
    /// @throws std::length_error past `maxLanes`.
    GraphLane& lane();
    /// @return The next area of the lane `lane()` returned last, its points emptied.
    LaneArea& area();
    GraphHandle& handle();
    GraphLabel& label();
    Graph& graph() {
        return graph_;
    }

private:
    Graph& graph_;
    std::size_t traces_ = 0, rules_ = 0, lanes_ = 0, handles_ = 0, labels_ = 0;
    std::array<std::size_t, maxLanes> areas_{};
};

/// @brief A rectangle in logical pixels from the widget's top left.
struct PixelRect {
    float left = 0;
    float top = 0;
    float width = 0;
    float height = 0;
    float right() const {
        return left + width;
    }
    float bottom() const {
        return top + height;
    }
    bool contains(prkos::math::Vec2 p) const {
        return p.x >= left && p.x <= right() && p.y >= top && p.y <= bottom();
    }
};

/// @brief Values to pixels and back for one plot rectangle. x grows to the right, y upwards on screen.
class PlotMapping {
public:
    PlotMapping() = default;
    PlotMapping(const GraphAxis& x, const GraphAxis& y, PixelRect plot);

    double pixelX(double value) const;
    double pixelY(double value) const;
    prkos::math::Vec2 pixel(prkos::math::Vec2 value) const {
        return {pixelX(value.x), pixelY(value.y)};
    }
    double valueX(double px) const;
    double valueY(double py) const;
    prkos::math::Vec2 value(prkos::math::Vec2 px) const {
        return {valueX(px.x), valueY(px.y)};
    }
    const PixelRect& plot() const {
        return plot_;
    }

private:
    double x0_ = 0, x1_ = 1, y0_ = 0, y1_ = 1;
    PixelRect plot_{};
};

/// @brief Where everything of a graph lies in a widget of a given size.
struct GraphLayout {
    PlotMapping mapping;
    std::array<PixelRect, maxLanes> lanes{}; ///< The first `laneCount` are used.
    std::size_t laneCount = 0;
    /// The lanes' block, top and bottom (both equal to the plot's bottom without lanes).
    float lanesTop = 0;
    float lanesBottom = 0;
    float width = 0;
    float height = 0;
    float scale = 1;
};

/// @brief Lay a graph out in a widget of `width` x `height` logical pixels, with the given axes (the
/// graph's own, or the ones frozen while a handle is dragged). Lanes stack under the plot, above the x
/// axis's tick labels.
GraphLayout layoutGraph(const Graph& graph, const GraphAxis& x, const GraphAxis& y, float width, float height,
                        float scale = 1);

/// @brief The handle the pointer takes: the nearest within `radiusPx` (times the layout's scale) - a bar
/// by its horizontal distance alone while the pointer is over the lanes - the first of equals.
std::optional<std::size_t> hitHandle(const Graph& graph, const GraphLayout& layout, prkos::math::Vec2 pointer,
                                     double radiusPx = 12);

/// @return A round grid step (1, 2 or 5 times a power of ten) that divides `range` into at most `lines`.
double niceStep(double range, int lines = 8);

/// @brief Call `f(value)` for each grid line of an axis: the multiples of its step (or of `niceStep`) from
/// its minimum to its maximum, at most 200 of them.
template <class F> void forEachGridLine(const GraphAxis& axis, F&& f) {
    const double step = axis.gridStep > 0 ? axis.gridStep : niceStep(axis.maximum - axis.minimum);
    if (!(axis.maximum >= axis.minimum) || !(step > 0)) {
        return;
    }
    // From the first multiple of the step at or above the minimum; the tolerance keeps the last line that
    // floating point puts a hair beyond the maximum.
    const double first = std::ceil(axis.minimum / step - 1e-9) * step;
    for (int i = 0; i < 200; ++i) {
        const double v = first + i * step;
        if (v > axis.maximum + step * 1e-9) {
            break;
        }
        f(std::abs(v) < step * 1e-9 ? 0.0 : v);
    }
}

/// @return The grid's values along an axis (`forEachGridLine`).
std::vector<double> gridLines(const GraphAxis& axis);

/// @return The decimals an axis's labels need: its own, or as many as its step has (0 for whole steps).
int axisDecimals(const GraphAxis& axis);

/// @return The value with `decimals` decimals and its unit: "6.30 m/s".
std::string formatValue(double value, int decimals, std::string_view unit);

/// @return The trace's value at x by linear interpolation between its points (x rising), or nothing
/// outside its points.
std::optional<double> traceValueAt(const GraphTrace& trace, double x);

/// @brief Call `emit(a, b)` for each dash of a polyline in pixels: `dashPx` drawn, `gapPx` left out, the
/// pattern running on across the corners.
template <class Emit>
void forEachDash(std::span<const prkos::math::Vec2> polyline, double dashPx, double gapPx, Emit&& emit) {
    if (polyline.size() < 2 || dashPx <= 0) {
        return;
    }
    const double period = dashPx + std::max(0.0, gapPx);
    double phase = 0; // how far into the pattern the current point is
    for (std::size_t i = 0; i + 1 < polyline.size(); ++i) {
        const prkos::math::Vec2 a = polyline[i];
        const prkos::math::Vec2 b = polyline[i + 1];
        const double length = prkos::math::length(b - a);
        double done = 0;
        while (done < length) {
            const bool drawing = phase < dashPx;
            const double left = drawing ? dashPx - phase : period - phase;
            const double run = std::min(left, length - done);
            if (drawing) {
                emit(a + (b - a) * (done / length), a + (b - a) * ((done + run) / length));
            }
            done += run;
            phase += run;
            if (phase >= period - 1e-12) {
                phase = 0;
            }
        }
    }
}

} // namespace toolkit
