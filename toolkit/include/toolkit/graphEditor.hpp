/// @file
/// @brief The graph editor widget: draws a `Graph` (graph.hpp) with Dear ImGui and reports what the pointer
/// does to its handles.
/// @details The widget is one item of the current ImGui window, `width` x `height` logical pixels. It draws
/// the grid with its tick labels and units, the lanes, the rules, the traces, the handles (with their
/// tangents), the labels and the live marker, and under the pointer a hairline with a readout: the values
/// at the pointer, a hovered handle's name and value, and the values of traces marked `readout`.
///
/// Dragging: a press near a handle grabs it (`hitHandle`), and while the button is held the widget reports
/// the pointer's place in plot units, held within the handle's `DragLimits`. The axes the drag started with
/// are kept until it ends (`GraphDrag`), so a curve whose axes follow its own extent does not slide away
/// under the pointer; the tool refits its axes when `released` is reported. The tool owns a `GraphDrag`
/// per graph, kept between frames.
///
/// @code
///   static toolkit::GraphDrag drag;                     // a member of the tool, in practice
///   const toolkit::GraphEvents events = toolkit::graphEditor("speed", graph, drag, 480, 200);
///   if (events.dragged) {
///       applyHandle(*events.dragged, events.value);     // the tool's meaning of handle i at a value
///   }
///   if (events.released) {
///       refitAxes();
///   }
/// @endcode
#pragma once
#include "toolkit/graph.hpp"

#include <cstddef>
#include <optional>

namespace toolkit {

/// @brief What the widget keeps of a drag between frames.
struct GraphDrag {
    std::optional<std::size_t> handle{}; ///< The handle being dragged.
    GraphAxis x{};                       ///< The axes when it was grabbed, kept while it is dragged.
    GraphAxis y{};
};

/// @brief What the pointer did this frame.
struct GraphEvents {
    std::optional<std::size_t> grabbed{};     ///< A handle was grabbed this frame.
    std::optional<std::size_t> dragged{};     ///< The handle held (from the frame it is grabbed) ...
    prkos::math::Vec2 value{};                ///< ... and where, in plot units, within its limits.
    bool released = false;                    ///< A drag ended this frame.
    std::optional<prkos::math::Vec2> hover{}; ///< The pointer over the plot, in plot units.
};

/// @brief Draw a graph as the next item of the current window and follow the pointer on it.
/// @param id Unique within the window.
/// @param width, height The widget's size, logical pixels (scaled sizes inside follow the font size).
GraphEvents graphEditor(const char* id, const Graph& graph, GraphDrag& drag, float width, float height);

} // namespace toolkit
