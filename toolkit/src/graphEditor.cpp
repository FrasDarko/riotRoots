#include "toolkit/graphEditor.hpp"

#include <imgui.h>

#include <string>
#include <vector>

namespace toolkit {
namespace {
using prkos::math::Vec2;

ImU32 colourOf(Rgba c) {
    return ImGui::ColorConvertFloat4ToU32({c.r, c.g, c.b, c.a});
}

/// Dash and gap lengths of a stroke, pixels at scale 1 (the prototype's canvas patterns).
std::array<double, 2> pattern(Stroke stroke) {
    return stroke == Stroke::Dotted ? std::array<double, 2>{2, 3} : std::array<double, 2>{4, 3};
}

/// Draws polylines given in widget pixels, solid or dashed, on one draw list.
class Pen {
public:
    Pen(ImDrawList* list, ImVec2 origin, float scale) : list_(list), origin_(origin), scale_(scale) {}

    ImVec2 at(Vec2 px) const {
        return {origin_.x + float(px.x), origin_.y + float(px.y)};
    }
    void line(std::span<const Vec2> points, Rgba colour, float width, Stroke stroke) {
        if (points.size() < 2) {
            return;
        }
        const ImU32 c = colourOf(colour);
        if (stroke == Stroke::Solid) {
            for (const Vec2 p : points) {
                list_->PathLineTo(at(p));
            }
            list_->PathStroke(c, ImDrawFlags_None, width * scale_);
            return;
        }
        const auto [dash, gap] = pattern(stroke);
        forEachDash(points, dash * scale_, gap * scale_,
                    [&](Vec2 a, Vec2 b) { list_->AddLine(at(a), at(b), c, width * scale_); });
    }
    void segment(Vec2 a, Vec2 b, Rgba colour, float width, Stroke stroke) {
        const std::array<Vec2, 2> points{a, b};
        line(points, colour, width, stroke);
    }

private:
    ImDrawList* list_;
    ImVec2 origin_;
    float scale_;
};

/// The readout's text for a point of the plot: "0.42 s · 6.30 m/s".
std::string pointText(const GraphAxis& x, const GraphAxis& y, Vec2 value) {
    return formatValue(value.x, axisDecimals(x) + 1, x.unit) + "  " +
           formatValue(value.y, axisDecimals(y) + 1, y.unit);
}
} // namespace

GraphEvents graphEditor(const char* id, const Graph& graph, GraphDrag& drag, float width, float height) {
    GraphEvents events;
    const float scale = ImGui::GetFontSize() / 16;
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton(id, {width, height}, ImGuiButtonFlags_MouseButtonLeft);
    const bool hovered = ImGui::IsItemHovered();
    const bool active = ImGui::IsItemActive();
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const Vec2 pointer{mouse.x - origin.x, mouse.y - origin.y};

    // ---- the pointer: grab, drag (with the axes it started with), release
    if (drag.handle && *drag.handle >= graph.handles.size()) {
        drag.handle.reset();
    }
    const auto layoutWith = [&](bool frozen) {
        return layoutGraph(graph, frozen ? drag.x : graph.x, frozen ? drag.y : graph.y, width, height, scale);
    };
    GraphLayout layout = layoutWith(drag.handle.has_value());
    if (ImGui::IsItemActivated()) {
        if (const auto taken = hitHandle(graph, layout, pointer)) {
            drag.handle = taken;
            drag.x = graph.x;
            drag.y = graph.y;
            events.grabbed = taken;
        }
    }
    if (drag.handle) {
        if (active) {
            events.dragged = drag.handle;
            events.value = graph.handles[*drag.handle].limits.apply(layout.mapping.value(pointer));
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
        } else {
            events.released = true;
            drag.handle.reset();
        }
    }
    const GraphAxis& xAxis = drag.handle ? drag.x : graph.x;
    const GraphAxis& yAxis = drag.handle ? drag.y : graph.y;
    const PlotMapping& map = layout.mapping;
    const PixelRect& plot = map.plot();
    // (assigned by branches, not one conditional expression: MinGW GCC 13 reports the latter as maybe
    // uninitialised)
    std::optional<std::size_t> under;
    if (drag.handle) {
        under = drag.handle;
    } else if (hovered) {
        under = hitHandle(graph, layout, pointer);
    }
    if (hovered && under && !drag.handle) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }
    const bool overPlot = hovered && plot.contains(pointer);
    if (overPlot) {
        events.hover = map.value(pointer);
    }

    // ---- the frame: background, grid, tick labels, units
    ImDrawList* list = ImGui::GetWindowDrawList();
    Pen pen(list, origin, scale);
    const ImVec2 end{origin.x + width, origin.y + height};
    list->PushClipRect(origin, end, true);
    list->AddRectFilled(origin, end, colourOf(graph.background), 3 * scale);
    ImFont* font = ImGui::GetFont();
    const float textSize = ImGui::GetFontSize() * 0.78f;
    const auto text = [&](Vec2 px, Rgba colour, std::string_view s) {
        list->AddText(font, textSize, pen.at(px), colourOf(colour), s.data(), s.data() + s.size());
    };
    const auto textWidth = [&](std::string_view s) {
        return font->CalcTextSizeA(textSize, 1e9f, 0, s.data(), s.data() + s.size()).x;
    };
    const double yStep = yAxis.gridStep > 0 ? yAxis.gridStep : niceStep(yAxis.maximum - yAxis.minimum);
    const int yDecimals = axisDecimals(yAxis);
    forEachGridLine(yAxis, [&](double v) {
        const double py = map.pixelY(v);
        pen.segment({plot.left, py}, {plot.right(), py}, graph.grid, 1, Stroke::Solid);
        if (yAxis.labelTop || v < yAxis.maximum - yStep / 2) {
            text({4 * scale, py - textSize / 2}, graph.ticks, formatValue(v, yDecimals, {}));
        }
    });
    const int xDecimals = axisDecimals(xAxis);
    forEachGridLine(xAxis, [&](double t) {
        const double px = map.pixelX(t);
        pen.segment({px, plot.top}, {px, plot.bottom()}, graph.grid, 1, Stroke::Solid);
        const std::string label = formatValue(t, xDecimals, {});
        text({px - textWidth(label) / 2, height - textSize - 2 * scale}, graph.ticks, label);
    });
    text({4 * scale, 1 * scale}, graph.ticks, yAxis.unit);
    text({width - textWidth(xAxis.unit) - 3 * scale, height - textSize - 2 * scale}, graph.ticks, xAxis.unit);

    // ---- the lanes under the plot
    for (std::size_t i = 0; i < layout.laneCount; ++i) {
        const GraphLane& lane = graph.lanes[i];
        const PixelRect& r = layout.lanes[i];
        const double left = lane.span ? map.pixelX((*lane.span)[0]) : r.left;
        const double right = lane.span ? map.pixelX((*lane.span)[1]) : r.right();
        list->AddRectFilled(pen.at({left, r.top}), pen.at({right, r.bottom()}), colourOf(lane.background));
        for (const LaneArea& area : lane.areas) {
            if (area.top.size() < 2) {
                continue;
            }
            list->PathLineTo(pen.at({map.pixelX(area.top.front().x), r.bottom()}));
            for (const Vec2 p : area.top) {
                list->PathLineTo(pen.at({map.pixelX(p.x), r.bottom() - p.y * r.height}));
            }
            list->PathLineTo(pen.at({map.pixelX(area.top.back().x), r.bottom()}));
            list->PathFillConcave(colourOf(lane.fill));
        }
        text({2 * scale, r.top + (r.height - textSize) / 2}, graph.ticks, lane.name);
    }

    // ---- rules, traces, tangents and handles, labels, the live marker
    for (const GraphRule& rule : graph.rules) {
        if (rule.vertical) {
            const double px = map.pixelX(rule.at);
            const double top = map.pixelY(rule.to.value_or(yAxis.maximum));
            const double bottom = rule.throughLanes && layout.laneCount > 0
                                      ? layout.lanesBottom
                                      : map.pixelY(rule.from.value_or(yAxis.minimum));
            pen.segment({px, top}, {px, bottom}, rule.colour, rule.widthPx, rule.stroke);
        } else {
            const double py = map.pixelY(rule.at);
            pen.segment({map.pixelX(rule.from.value_or(xAxis.minimum)), py},
                        {map.pixelX(rule.to.value_or(xAxis.maximum)), py}, rule.colour, rule.widthPx,
                        rule.stroke);
        }
    }
    thread_local std::vector<Vec2> pixels; // reused: no allocation once it has grown
    for (const GraphTrace& trace : graph.traces) {
        pixels.clear();
        for (const Vec2 p : trace.points) {
            pixels.push_back(map.pixel(p));
        }
        pen.line(pixels, trace.colour, trace.widthPx, trace.stroke);
    }
    const Rgba tangent = Rgba::hex(0x8fa4ae);
    for (const GraphHandle& h : graph.handles) {
        if (h.anchor && h.shape != HandleShape::Bar) {
            pen.segment(map.pixel(*h.anchor), map.pixel(h.at), tangent, 1, Stroke::Dashed);
        }
    }
    for (std::size_t i = 0; i < graph.handles.size(); ++i) {
        const GraphHandle& h = graph.handles[i];
        const ImU32 c = colourOf(h.colour);
        ImVec2 centre = pen.at(map.pixel(h.at));
        if (h.shape == HandleShape::Round) {
            list->AddCircleFilled(centre, 4.5f * scale, c);
        } else if (h.shape == HandleShape::Square) {
            list->AddRectFilled({centre.x - 5 * scale, centre.y - 5 * scale},
                                {centre.x + 5 * scale, centre.y + 5 * scale}, c);
        } else if (layout.laneCount > 0) {
            const PixelRect& r =
                layout.lanes[std::size_t(std::clamp<int>(h.lane, 0, int(layout.laneCount) - 1))];
            const double px = map.pixelX(h.at.x);
            list->AddRectFilled(pen.at({px - 2 * scale, r.top - 2 * scale}),
                                pen.at({px + 2 * scale, r.bottom() + 2 * scale}), c);
            centre = pen.at({px, r.top + r.height / 2});
        }
        if (under && *under == i) {
            list->AddCircle(centre, 8 * scale, colourOf(Rgba::hex(0xe8a33a)), 0, 1.5f * scale);
        }
    }
    for (const GraphLabel& label : graph.labels) {
        Vec2 at = map.pixel(label.at);
        at.x += label.offsetX * scale;
        at.y += label.offsetY * scale - textSize;
        if (label.keepInside) {
            at.x = std::min<double>(at.x, width - textWidth(label.text) - 2 * scale);
        }
        text(at, label.colour, label.text);
    }
    if (graph.marker) {
        const GraphMarker& m = *graph.marker;
        double y = m.at.y;
        if (m.minY) {
            y = std::max(y, *m.minY);
        }
        if (m.maxY) {
            y = std::min(y, *m.maxY);
        }
        const Vec2 at = map.pixel({m.at.x, y});
        list->AddCircleFilled(pen.at(at), 4 * scale, colourOf(m.colour));
        if (m.throughLanes && layout.laneCount > 0) {
            list->AddRectFilled(pen.at({at.x - 0.5 * scale, layout.lanesTop}),
                                pen.at({at.x + 0.5 * scale, layout.lanesBottom}), colourOf(m.colour));
        }
    }

    // ---- the readout: a hairline at the pointer and the values there
    if (overPlot || drag.handle) {
        std::string readout;
        if (under) {
            const GraphHandle& h = graph.handles[*under];
            const Vec2 value = events.dragged ? events.value : h.at;
            readout = std::string(h.name.empty() ? "handle" : h.name) + ": " +
                      (h.shape == HandleShape::Bar ? formatValue(value.x, xDecimals + 2, xAxis.unit)
                                                   : pointText(xAxis, yAxis, value));
        } else {
            const Vec2 value = map.value(pointer);
            pen.segment({pointer.x, plot.top}, {pointer.x, plot.bottom()}, Rgba::hex(0xffffff, 0.18f), 1,
                        Stroke::Solid);
            readout = pointText(xAxis, yAxis, value);
            for (const GraphTrace& trace : graph.traces) {
                if (const auto v = trace.readout.empty() ? std::nullopt : traceValueAt(trace, value.x)) {
                    readout +=
                        "   " + std::string(trace.readout) + " " + formatValue(*v, yDecimals + 2, yAxis.unit);
                }
            }
        }
        const float w = textWidth(readout) + 8 * scale;
        const float h = textSize + 4 * scale;
        Vec2 at{pointer.x + 12 * scale, pointer.y - h - 6 * scale};
        at.x = std::clamp<double>(at.x, 0, std::max(0.f, width - w));
        at.y = std::clamp<double>(at.y, 0, std::max(0.f, height - h));
        list->AddRectFilled(pen.at(at), pen.at({at.x + w, at.y + h}), colourOf(Rgba::hex(0x0d1418, 0.88f)),
                            3 * scale);
        text({at.x + 4 * scale, at.y + 2 * scale}, Rgba::hex(0xdde3e7), readout);
    }
    list->PopClipRect();
    return events;
}

} // namespace toolkit
