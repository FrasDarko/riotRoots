/// @file
/// @brief Windows through the rear wall of a room or a tunnel, and through the roof of a room: what the
/// designer chooses, and what is cast from it.
/// @details A window is authored as a rectangle on the wall and a kind. The rectangle says where windows are
/// wanted; which openings there are, and where, is derived from the finished building (generate()):
///
/// 1. **Where a window can be.** The free part of the rear wall inside the rectangle, less a strip along
///    floors, walls, ceilings and decks, round the windows before it and round the supports that come as far
///    back as the wall; for a window through the wall also less what has no free space behind it (rock, or a
///    deeper tunnel). Supports in front of the wall only make a place less wanted. A window never digs: where
///    nothing is left, nothing is cast, and the rectangle stays as drawn.
/// 2. **How it is divided.** A mosaic's outline is divided among cells of three size classes by a power
///    diagram, bent as one by a smooth warp, so that neighbours fit like the pieces of a puzzle; each cell
///    then gets a frame and an opening of its own, set off by metric distances. A panorama is one opening
///    with one frame, and ribs: the borders of a few large cells (Honeycomb), a main rib with branches
///    (BranchNetwork) or a fork at either end (LongSpan).
/// 3. **In depth.** The edge of an opening curves back into the wall over a quarter circle; ribs are oval,
///    their middle in the middle of the wall, and widen into the frame in one smooth surface.
///
/// The frame and the ribs are the building's own ceramic, left clean, and a shallow groove runs round each
/// frame. Windows are open: what lies behind the building shows through them, or through the glass in them
/// (Window::glazed). A vent is blind: a recess with
/// a bottom, for tunnels and rooms inside the rock.
///
/// **In a roof.** A window of a room can lie in its roof instead of its rear wall (Window::roof): the same
/// kinds, cast by the same steps. The front of the roof, its top as the level's view shows it running
/// back and its back are one more wall to them, laid out flat: so they lie halfway back and reach as far over
/// the one edge as over the other. It is free where the finished roof has nothing on it, no opening in it and
/// the sky over it. Of the rectangle only the left and the right count there. Its openings are glazed:
/// light passes, characters do not, for the roof stays as solid as it was (Building::section).
///
/// @code
///   using namespace prkos::buildings;
///   Room tower{u"tower", {0, 6, -22, 0}};
///   tower.windows.push_back(windowOf(WindowKind::Mosaic, {0, 6, -22, 0}));  // all of the rear wall
///   tower.windows.back().seed = 4;                                         // another arrangement
///   const auto built = generate(std::span{&tower, 1}, {});
///   const CastWindow& mosaic = built[0].windows[0];
///   mosaic.frames.size();                                                  // one clean frame a pane
///   mosaic.frames[0].panes[0].ring;                                        // what is open of the first
/// @endcode
#pragma once
#include "prkos/geometry/shapes.hpp"
#include "prkos/procgen/buildings/supports.hpp"
#include <cstddef>
#include <cstdint>
#include <vector>

namespace prkos::buildings {
/// @brief What a window's rectangle is filled with.
enum class WindowKind : std::uint8_t {
    Plain,         ///< One opening with one frame.
    Mosaic,        ///< Many small openings that fit together, each with a frame of its own; no ribs.
    Honeycomb,     ///< A panorama: one large opening, its ribs the borders of a few rounded cells.
    BranchNetwork, ///< A panorama: a main rib across it with a few branches.
    LongSpan,      ///< A panorama: a fork of thin ribs at either end, the middle free.
    Clerestory,    ///< A shallow band of openings along the top of what is free of the wall.
    Vent,          ///< A few shallow blind recesses. Not in a roof.
};
inline constexpr std::size_t windowKindCount = 7;
/// @return Whether windows of this kind have one large opening with ribs.
constexpr bool isPanorama(WindowKind kind) {
    return kind == WindowKind::Honeycomb || kind == WindowKind::BranchNetwork || kind == WindowKind::LongSpan;
}
/// @brief A window: authored with its room or tunnel, and moved with it.
struct Window {
    Bounds bounds{};    ///< Where windows are wanted, in the level's plane; never changed by what is cast.
    double radiusM = 1; ///< How round the corners of its openings are at most.
    WindowKind kind = WindowKind::Plain;
    bool roof = false;   ///< In the roof of its room, over the rectangle's width, not in its rear wall.
    bool glazed = false; ///< With glass in its openings. In a roof they always have it, a vent never.
    /// How many openings a mosaic or cells a honeycomb aims for; 0: by the area.
    int cells = 0;
    double variety = 1; ///< How unlike in size the cells are: 0 all alike, 1 the three classes.
    /// How far the borders between cells, the outline and the ribs bend, 0 to 2.
    double organic = 1;
    double gapM = .18;    ///< The wall left between two frames of a mosaic.
    double frameM = .11;  ///< How wide a frame is on the wall's face.
    double ribM = .22;    ///< How wide the main ribs of a panorama are; branches .6 of it.
    std::uint32_t seed{}; ///< Which arrangement.
    /// @return Whether the rectangle has a width and a height and every value is inside the range Foundry
    /// offers.
    bool valid() const;
    bool operator==(const Window&) const = default;
};
/// @return A window of a kind over a rectangle, with the sizes that suit the kind on a wall or in a roof.
Window windowOf(WindowKind kind, const Bounds& bounds, bool roof = false);

/// @brief One opening at its narrowest: the edge the rounding of its frame or of a rib ends in.
struct WindowPane {
    Ring ring; ///< The opening on the right, clockwise on screen.
    /// By point: how far behind the wall's face that edge lies. The wall's thickness through the opening
    /// there (a sill) runs from here to as far before the wall's outer face.
    std::vector<float> rimM;
    bool operator==(const WindowPane&) const = default;
};
/// @brief A clean frame in the wall's face and what is open in it.
struct WindowFrame {
    Ring outer; ///< Its outer edge, clockwise on screen: outside it lies the groove, then the plain wall.
    Ring mouth; ///< Its inner edge on the wall's face, where the surface begins to curve back.
    /// The openings inside `mouth`. Without ribs one, with a point for each of `mouth`, straight in from it.
    std::vector<WindowPane> panes;
    /// With ribs: how far its edge curves back, and the grid their surface was solved on, metres: what
    /// RibSurface::of (prkos/procgen/buildings/shell.hpp) finds that surface with again. Else 0.
    double roundM{}, ribCellM{};
    bool operator==(const WindowFrame&) const = default;
};
/// @brief A stretch of a room's roof that has windows in it.
struct RoofStretch {
    /// Its outer face and its ceiling, left to right, on the lines of Building::section; both begin and end
    /// at the same x.
    std::vector<WorldPoint> top, ceiling;
    double depthM{}; ///< How far back it runs.
    bool operator==(const RoofStretch&) const = default;
};
/// @brief A window as cast: derived, for the eye only. It adds no walking line and no collision.
struct CastWindow {
    Id owner;            ///< The room or the tunnel.
    std::size_t index{}; ///< Into its windows.
    double faceM{};      ///< How far behind the gameplay plane the wall's inner face lies; 0 in a roof.
    /// How deep it is: the wall's thickness, or a vent's recess, whose bottom lies there.
    double thicknessM{};
    bool blind{}; ///< It ends in a bottom.
    /// It lies in a roof (Building::roofs). Its frames and ribs are then laid out flat, as the view shows
    /// the front and the top: a place `z` behind the front is the default view's rise times z higher. Over
    /// the top's far edge they go on down the back.
    bool roof{};
    bool glazed{};    ///< Its openings have glass.
    double roundM{};  ///< The radius its frames' inner edges curve back with, at most.
    double grooveM{}; ///< How wide the groove round each frame is.
    std::vector<WindowFrame> frames;
    /// A panorama's frame from its mouth inwards and its ribs, one surface: triangles in the level's plane,
    /// depth behind the gameplay plane. Empty without ribs.
    std::vector<SurfaceVertex> ribs;
    std::vector<Ring> area; ///< Where in its rectangle a frame could lie, solid on the right; may be empty.
    bool limited{};         ///< Something of the building or the rock takes a part of the rectangle.
    std::uint64_t key{};    ///< Of everything it was derived from: the same key, the same window.
    bool operator==(const CastWindow&) const = default;
};
} // namespace prkos::buildings
