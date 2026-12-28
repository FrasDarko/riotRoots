/// @file
/// @brief Lines that lie on the surfaces of buildings: covered by what stands in front of them, hidden behind
/// what they run round.
/// @details A line comes in spans of at most LineSpan::most points in the frame of the thing they lie on. A
/// span is uploaded when it is new or its revision changed, and not when what it lies on moves: that is only
/// its `place`. Spans outside the view cost nothing. With none in Backdrop::lines there is no pass, no buffer
/// and no upload.
///
/// The buildings are drawn in the picture's order, without depths of their own. With a line in view their
/// depths are made first, in the same order, so that the line is tested against exactly what is seen.
///
/// @code
///   std::vector<SurfacePoint> points = ...;                       // in the owner's frame, metres
///   const LineSpan span{.id = 7, .revision = 3, .points = points, .place = {50, 0, 0, 0}, .drawn = box};
///   level.lines = {&span, 1};                                     // Backdrop, for PainterlyRenderer::draw
/// @endcode
#pragma once
#include "prkos/geometry/shapes.hpp"
#include <array>
#include <cstdint>
#include <span>

namespace prkos::paint {
/// @brief A point of a line: where it lies, how far along the line, and the surface's normal there.
struct SurfacePoint {
    float x{}, y{}, z{}, alongM{}; ///< x right, y down, z away from the viewer.
    float normalX{}, normalY{}, normalZ{};
    float gap{}; ///< 1: nothing is drawn from here to the next point. So one span holds many short lines.
};
struct LineSpan {
    static constexpr std::size_t most = 128;
    std::uint64_t id{}; ///< Of this span among all that are shown.
    std::uint32_t revision{};
    std::span<const SurfacePoint> points;
    std::array<double, 4> place{};               ///< Where its frame stands in the level: x, y, z, turned by.
    Bounds drawn{};                              ///< The box round it as drawn, level metres.
    std::array<float, 4> colour{.3f, 1, .4f, 1}; ///< Of the canvas; the last is how solid it is.
    float radiusM = .01f;
    float untilM = 1e9f; ///< It is drawn up to this length along the line.
    float dashM{};       ///< So long a dash and as long a gap; 0: solid.
    bool through{};      ///< Seen through everything. For looking into things, never by default.
};
/// @brief What lines cost in a frame.
struct LineWork {
    std::size_t spans{}, shown{}, draws{}, segments{};
    std::size_t sentBytes{}, heldBytes{}; ///< Uploaded in this frame; kept on the GPU.
    std::size_t depthDraws{};             ///< For the depths of the buildings and the rock before them.
};
} // namespace prkos::paint
