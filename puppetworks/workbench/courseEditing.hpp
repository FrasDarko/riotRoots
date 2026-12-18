/// @file
/// @brief Editing a course with the mouse, head-less: the five tools' state machine, the shapes they make,
/// snapping, erasing, and the undo history.
/// @details The prototype's playground edits its course with these tools (`src/playground.js`, "editing
/// with the mouse"): **Rectangle** (drag), **Polygon** (click the corners; click near the first one,
/// double-click or Enter to close; Backspace takes the last back), **Freehand** (draw an outline, it
/// closes itself and is simplified by Ramer-Douglas-Peucker), **Erase** (click a shape: the topmost goes)
/// and **Place player** (a click is reported to the page). A page forwards what the mouse does in world
/// units (game units of 4 cm) and the camera's zoom (pixels per unit), which sets how near a click is to
/// the first corner and how fine a freehand line is. Every change of the course is one entry of the
/// history (100 deep, as there); `undo` goes back one.
///
/// Snapping: a finished shape's points are rounded to whole units (4 cm) or, with `wholeUnits` off, to
/// quarter units (1 cm).
///
/// @code
///   puppetworks::CourseEditor editor(course.polygons);
///   editor.setTool(puppetworks::Tool::Rectangle);
///   editor.press({100, 500}, zoom);  editor.move({160, 540}, zoom);  editor.release(zoom);
///   if (editor.revision() != seen) { rasterise(editor.polygons()); seen = editor.revision(); }
///   editor.undo();
/// @endcode
#pragma once
#include "prkos/math/vector.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace puppetworks {

using Polygon = std::vector<prkos::math::Vec2>;
using Polygons = std::vector<Polygon>;

/// @return The four corners of the rectangle (clockwise on the screen: y down).
Polygon rectangle(double x0, double y0, double x1, double y1);
/// @return The outline without the points within `tolerance` of the line between those kept
/// (Ramer-Douglas-Peucker, the prototype's `simplify`); fewer than three points come back as they are.
Polygon simplify(std::span<const prkos::math::Vec2> points, double tolerance);
/// @return The outline a freehand stroke makes: the stroke is split at the point farthest from its start,
/// each half simplified with the tolerance the zoom gives (`max(0.5, 1.5 / zoom)` units) and the halves
/// joined. @param zoom Pixels per unit.
Polygon closeFreehand(std::span<const prkos::math::Vec2> stroke, double zoom);
/// @return The (unsigned) area of a polygon, square units.
double polygonArea(std::span<const prkos::math::Vec2> polygon);
/// @return Whether the point is inside a polygon by the even-odd rule (the prototype's `inside`).
bool insidePolygon(std::span<const prkos::math::Vec2> polygon, double x, double y);
/// @return A coordinate snapped: to a whole unit, or to a quarter unit.
double snapped(double value, bool wholeUnits);

enum class Tool { Rectangle, Corners, Freehand, Erase, PlacePlayer };

/// @brief The shape being drawn.
struct Draft {
    enum class Kind { None, Rectangle, Corners, Freehand };
    Kind kind = Kind::None;
    prkos::math::Vec2 a{}, b{}; ///< A rectangle's corners.
    Polygon points;             ///< A polygon's corners or a stroke's points.
};

class CourseEditor {
public:
    /// The most undo steps kept.
    static constexpr std::size_t historyDepth = 100;

    explicit CourseEditor(Polygons polygons = {}) : polygons_(std::move(polygons)) {}

    const Polygons& polygons() const {
        return polygons_;
    }
    /// @brief Counts every change of the polygons (an edit, an undo, `change`): a page re-rasterises when it
    /// differs from what it saw.
    std::uint64_t revision() const {
        return revision_;
    }
    Tool tool() const {
        return tool_;
    }
    /// @brief Choose a tool; the shape being drawn is dropped.
    void setTool(Tool tool);
    bool wholeUnits = true; ///< Snap a finished shape to whole units (4 cm); off: to quarter units.

    /// @brief The left button went down at `world`. @return For `Tool::PlacePlayer` the place clicked.
    std::optional<prkos::math::Vec2> press(prkos::math::Vec2 world, double zoom);
    /// @brief The pointer moved (also with no button down: a polygon's last side follows it).
    void move(prkos::math::Vec2 world, double zoom);
    /// @brief The left button went up.
    void release(double zoom);
    /// @brief A double click (after its second press): closes a polygon without that press's corner.
    void doubleClick();
    void enter();     ///< Enter: closes a polygon.
    void backspace(); ///< Backspace: takes a polygon's last corner back.
    void escape();    ///< Escape: drops the shape being drawn.

    /// @brief Replace the course's polygons (a level, an import) as one undoable change.
    void change(Polygons next);
    /// @brief Back to before the last change. @return Whether there was one.
    bool undo();
    std::size_t historySize() const {
        return history_.size();
    }

    const Draft& draft() const {
        return draft_;
    }
    /// @return The outline to draw for the shape being drawn (a polygon's runs on to the pointer); empty
    /// when there is none. `closed` tells whether it is drawn as a closed shape.
    Polygon draftOutline(bool& closed) const;

private:
    void finish(Polygon points);

    Polygons polygons_;
    std::vector<Polygons> history_;
    std::uint64_t revision_ = 0;
    Tool tool_ = Tool::Rectangle;
    Draft draft_;
    prkos::math::Vec2 mouse_{};
};

} // namespace puppetworks
