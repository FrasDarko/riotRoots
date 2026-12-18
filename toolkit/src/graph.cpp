#include "toolkit/graph.hpp"

#include <cstdio>
#include <stdexcept>

namespace toolkit {

prkos::math::Vec2 DragLimits::apply(prkos::math::Vec2 point) const {
    const auto hold = [](double v, double step, const std::optional<double>& lo,
                         const std::optional<double>& hi) {
        if (step > 0) {
            v = std::round(v / step) * step;
        }
        if (lo) {
            v = std::max(*lo, v);
        }
        if (hi) {
            v = std::min(*hi, v);
        }
        return v;
    };
    return {hold(point.x, stepX, minX, maxX), hold(point.y, stepY, minY, maxY)};
}

namespace {
/// The next element of a list being rebuilt: an existing one reused, or a new one.
template <class T> T& nextOf(std::vector<T>& list, std::size_t& used) {
    if (used == list.size()) {
        list.emplace_back();
    }
    return list[used++];
}
} // namespace

GraphBuilder::~GraphBuilder() {
    graph_.traces.resize(traces_);
    graph_.rules.resize(rules_);
    for (std::size_t i = 0; i < lanes_; ++i) {
        graph_.lanes[i].areas.resize(areas_[i]);
    }
    graph_.lanes.resize(lanes_);
    graph_.handles.resize(handles_);
    graph_.labels.resize(labels_);
}

GraphTrace& GraphBuilder::trace() {
    GraphTrace& t = nextOf(graph_.traces, traces_);
    t.points.clear();
    return t;
}
GraphRule& GraphBuilder::rule() {
    return nextOf(graph_.rules, rules_);
}
GraphLane& GraphBuilder::lane() {
    if (lanes_ == maxLanes) {
        throw std::length_error("A graph lays out at most 8 lanes");
    }
    areas_[lanes_] = 0;
    return nextOf(graph_.lanes, lanes_);
}
LaneArea& GraphBuilder::area() {
    if (lanes_ == 0) {
        throw std::logic_error("GraphBuilder::area before a lane");
    }
    std::vector<LaneArea>& areas = graph_.lanes[lanes_ - 1].areas;
    LaneArea& a = nextOf(areas, areas_[lanes_ - 1]);
    a.top.clear();
    return a;
}
GraphHandle& GraphBuilder::handle() {
    return nextOf(graph_.handles, handles_);
}
GraphLabel& GraphBuilder::label() {
    return nextOf(graph_.labels, labels_);
}

PlotMapping::PlotMapping(const GraphAxis& x, const GraphAxis& y, PixelRect plot)
    : x0_(x.minimum), x1_(x.maximum), y0_(y.minimum), y1_(y.maximum), plot_(plot) {
    // A degenerate axis would divide by zero; it is drawn as a unit range instead.
    if (!(x1_ > x0_)) {
        x1_ = x0_ + 1;
    }
    if (!(y1_ > y0_)) {
        y1_ = y0_ + 1;
    }
}

double PlotMapping::pixelX(double value) const {
    return plot_.left + (value - x0_) / (x1_ - x0_) * plot_.width;
}
double PlotMapping::pixelY(double value) const {
    return plot_.bottom() - (value - y0_) / (y1_ - y0_) * plot_.height;
}
double PlotMapping::valueX(double px) const {
    return x0_ + (px - plot_.left) / plot_.width * (x1_ - x0_);
}
double PlotMapping::valueY(double py) const {
    return y0_ + (plot_.bottom() - py) / plot_.height * (y1_ - y0_);
}

GraphLayout layoutGraph(const Graph& graph, const GraphAxis& x, const GraphAxis& y, float width, float height,
                        float scale) {
    GraphLayout layout;
    layout.width = width;
    layout.height = height;
    layout.scale = scale;
    const GraphMargins& m = graph.margins;
    const float laneH = graph.laneHeightPx * scale;
    const float laneStep = (graph.laneHeightPx + graph.laneGapPx) * scale;
    layout.laneCount = std::min(graph.lanes.size(), maxLanes);
    const auto lanes = static_cast<float>(layout.laneCount);
    // The lanes sit between the plot and the x axis's labels, 4 px under the plot (as the prototype's
    // climb chart lays them out).
    const float laneBlock = layout.laneCount > 0 ? lanes * laneStep + 4 * scale : 0;
    const float plotBottom = height - m.bottom * scale - laneBlock;
    const PixelRect plot{m.left * scale, m.top * scale, std::max(1.f, width - (m.left + m.right) * scale),
                         std::max(1.f, plotBottom - m.top * scale)};
    layout.mapping = PlotMapping(x, y, plot);
    for (std::size_t i = 0; i < layout.laneCount; ++i) {
        const float top = height - m.bottom * scale - (lanes - static_cast<float>(i)) * laneStep;
        layout.lanes[i] = {plot.left, top, plot.width, laneH};
    }
    layout.lanesTop = layout.laneCount > 0 ? layout.lanes[0].top : plot.bottom();
    layout.lanesBottom = layout.laneCount > 0 ? layout.lanes[layout.laneCount - 1].bottom() : plot.bottom();
    return layout;
}

std::optional<std::size_t> hitHandle(const Graph& graph, const GraphLayout& layout, prkos::math::Vec2 pointer,
                                     double radiusPx) {
    const double reach = radiusPx * layout.scale;
    double best = reach * reach;
    std::optional<std::size_t> found;
    // A bar is taken anywhere over the lanes' block, 3 px beyond it either way.
    const double margin = 3 * layout.scale;
    const bool overLanes = layout.laneCount > 0 && pointer.y >= layout.lanesTop - margin &&
                           pointer.y <= layout.lanesBottom + margin;
    for (std::size_t i = 0; i < graph.handles.size(); ++i) {
        const GraphHandle& h = graph.handles[i];
        double d = 0;
        if (h.shape == HandleShape::Bar) {
            if (!overLanes) {
                continue;
            }
            const double dx = layout.mapping.pixelX(h.at.x) - pointer.x;
            d = dx * dx;
        } else {
            const prkos::math::Vec2 p = layout.mapping.pixel(h.at);
            const prkos::math::Vec2 delta = p - pointer;
            d = prkos::math::dot(delta, delta);
        }
        if (d < best) {
            best = d;
            found = i;
        }
    }
    return found;
}

double niceStep(double range, int lines) {
    if (!(range > 0) || lines < 1) {
        return 1;
    }
    const double raw = range / lines;
    const double power = std::pow(10.0, std::floor(std::log10(raw)));
    for (const double factor : {1.0, 2.0, 5.0, 10.0}) {
        if (factor * power >= raw * (1 - 1e-9)) {
            return factor * power;
        }
    }
    return 10 * power;
}

std::vector<double> gridLines(const GraphAxis& axis) {
    std::vector<double> lines;
    forEachGridLine(axis, [&](double v) { lines.push_back(v); });
    return lines;
}

int axisDecimals(const GraphAxis& axis) {
    if (axis.decimals >= 0) {
        return axis.decimals;
    }
    const double step = axis.gridStep > 0 ? axis.gridStep : niceStep(axis.maximum - axis.minimum);
    int decimals = 0;
    while (decimals < 6 &&
           std::abs(step * std::pow(10.0, decimals) - std::round(step * std::pow(10.0, decimals))) > 1e-6) {
        ++decimals;
    }
    return decimals;
}

std::string formatValue(double value, int decimals, std::string_view unit) {
    char text[64];
    std::snprintf(text, sizeof text, "%.*f", std::clamp(decimals, 0, 9), value);
    std::string out = text;
    if (out == "-0" || (out.starts_with("-0.") && out.find_first_not_of("-0.") == std::string::npos)) {
        out.erase(0, 1); // no "-0.00" for a value that rounds to zero
    }
    if (!unit.empty()) {
        if (!unit.starts_with("\u00b0") && !unit.starts_with('%')) {
            out += ' '; // "9.6 m/s", but "35°" and "40%"
        }
        out += unit;
    }
    return out;
}

std::optional<double> traceValueAt(const GraphTrace& trace, double x) {
    const auto& p = trace.points;
    for (std::size_t i = 0; i + 1 < p.size(); ++i) {
        const double a = p[i].x;
        const double b = p[i + 1].x;
        if (x >= std::min(a, b) && x <= std::max(a, b)) {
            if (b == a) {
                return p[i + 1].y;
            }
            return p[i].y + (p[i + 1].y - p[i].y) * (x - a) / (b - a);
        }
    }
    return std::nullopt;
}

} // namespace toolkit
