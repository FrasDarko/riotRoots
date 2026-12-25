/// @file
/// @brief Internal to the buildings module: casting the windows of one rear wall (prkos/procgen/buildings/
/// windows.hpp says what a window is), once everything else of the building stands.
#pragma once
#include "prkos/procgen/buildings/buildings.hpp"
#include "prkos/procgen/buildings/windows.hpp"
#include <algorithm>
#include <functional>
#include <optional>
#include <span>

namespace prkos::buildings::detail {
/// @brief Something a window keeps clear of, or would rather not lie behind.
struct WindowObstacle {
    std::vector<Ring> rings; ///< Where it lies in the plane of the wall, filled by non-zero winding.
    double marginM{};        ///< `hard`: how far round it stays wall.
    bool hard{};             ///< Nothing is opened in it; otherwise it only hides what lies behind it.
};
/// @brief The rear wall of a room or of a tunnel, and what stands round it.
struct WindowSite {
    Id owner;
    double faceM{}, wallM{}; ///< The depth of its inner face, and how thick it is.
    bool roof{};             ///< It is a roof laid out flat (CastWindow::roof): a low band.
    /// The wall as it shows inside the building, filled even-odd, and how far from its edge it is free: the
    /// cove there, the groove and a little more.
    std::vector<Ring> wall;
    double marginM{};
    /// The room's own part of it: a window stays inside, off a passage to the next room.
    std::optional<Bounds> within;
    std::vector<WindowObstacle> obstacles;
    /// Whether what lies right behind the wall at a point is taken, so that no window can open there. None:
    /// it is free everywhere. Asked only for windows that go through.
    std::function<bool(WorldPoint)> blocked;
};
/// @brief Cast one window.
/// @param before The windows cast before it in the same wall: it keeps clear of their frames.
/// @param previous Windows cast earlier: one with the same key is taken over as it is.
/// @return The window, without frames where none fits.
CastWindow castWindow(const Window& window, size_t index, const WindowSite& site,
                      std::span<const CastWindow> before, std::span<const CastWindow* const> previous);
/// @return How high a line from left to right lies at `x`, level beyond its ends.
inline double heightOn(std::span<const WorldPoint> line, double x) {
    size_t k = 1;
    while (k + 1 < line.size() && line[k].x < x) {
        ++k;
    }
    const auto a = line[k - 1], b = line[k];
    return a.y + (b.y - a.y) * std::clamp((x - a.x) / (b.x - a.x), 0., 1.);
}
/// @brief Cast the roof windows of a room into its finished building (src/roofWindows.cpp).
/// @param room Which of `rooms`' windows: those with Window::roof. @param hollow The room's exact hollow.
/// @param built Every building: none may stand on the roof. @param previous As castWindow takes them.
void addRoofWindows(Building& building, const Room& room, const Bounds& hollow, const Style& style,
                    std::span<const Building> built, const Surroundings& around,
                    std::span<const CastWindow* const> previous);
/// @brief Cast the windows of every building (Building::windows), once the rest of it is complete.
/// @param hollows By room: its exact hollow.
void addWindows(std::vector<Building>& built, std::span<const Room> rooms, std::span<const Bounds> hollows,
                std::span<const Tunnel> tunnels, const Style& style, const Surroundings& around);
} // namespace prkos::buildings::detail
