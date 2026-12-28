/// @file
/// @brief What stands behind everything: a sky and layers far away that pass more slowly the farther they
/// are.
/// @details A backdrop is data (BACKDROPS.md): the colours of the sky, and up to `mostBackdropLayers` layers
/// from the farthest to the nearest, each a picture painted from a recipe (prkos::backdrops), where it lies,
/// how fast it passes and its colours by day, in twilight and at night. `placeBackdrop` turns it and the
/// frame's view into `BackdropPass`, all numbers one full-screen pass needs: `shaders/backdrop.frag` reads
/// exactly this block, and `renderBackdrop` is the same pass on the CPU, for tests and previews. Lengths are
/// view heights, so that a backdrop looks the same in every window; colours are as shown (sRGB), not linear.
///
/// @code
///   using namespace prkos::aether;
///   BackdropFile file = parseBackdrop(text);                  // file.problems says what is wrong, by field
///   std::vector<prkos::backdrops::Picture> pictures = paintBackdrop(*file.backdrop);
///   BackdropPass pass = placeBackdrop(*file.backdrop, {.centre = camera.center, .heightM = 9, .aspect = 16.
///   / 9,
///                                                      .day = 0});
///   Grid<Rgb> picture = renderBackdrop(*file.backdrop, pass, pictures, {1280, 720});
/// @endcode
#pragma once
#include "prkos/aether/library.hpp"
#include "prkos/geometry/worldScale.hpp"
#include "prkos/procgen/backdrops/backdrops.hpp"

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace prkos::aether {
/// The most layers a backdrop can have: what one pass samples.
inline constexpr std::size_t mostBackdropLayers = 12;

/// @brief A value by day, in the middle of twilight and at night; between them it changes smoothly.
template <class T> struct ByHour {
    T day{}, twilight{}, night{};
    bool operator==(const ByHour&) const = default;
};

/// @brief One layer. A layer of the kind "sun" has no picture: the sun stands where the light comes from.
struct BackdropLayer {
    std::string id;
    bool sun = false;
    backdrops::Recipe picture;
    /// Share of the camera's movement by which the layer passes, across and up: 0 stands still in the sky, 1
    /// would move with the level.
    double parallax = 0, parallaxY = 0;
    double drift = 0;    ///< Moves by itself, view heights a second to the right.
    double height = 1;   ///< The picture's height. Of the sun: its radius.
    double x = 0, y = 0; ///< The picture's middle: from the view's middle, and below the horizon.
    ByHour<double> opacity{1, 1, 1};
    ByHour<Rgb> colour{
        {1, 1, 1}, {1, 1, 1}, {1, 1, 1}}; ///< Tint of what shines; the shaded side of what is lit.
    ByHour<Rgb> lit{{1, 1, 1}, {1, 1, 1}, {1, 1, 1}}; ///< The side towards the light.
    double haze = 0;                                  ///< How far the air takes the layer's colours.
    double mist = 0;                                  ///< How far more it does so towards the picture's foot.
    double snow = 1;                                  ///< Strength of the picture's snow.
    double twinkle = 0;                               ///< How much stars flicker.
    double glow = 0;                                  ///< Of the sun: strength of the light about it.
    bool operator==(const BackdropLayer&) const = default;
};
/// @brief A whole backdrop.
struct BackdropDefinition {
    double speed = 1;          ///< Multiplies every layer's parallax.
    double viewHeightM = 10;   ///< The view's height, metres, at which the sizes and the parallax hold.
    double horizon = .62;      ///< Height of the horizon in the view, from its top.
    double verticalLimit = .1; ///< The farthest any layer goes up or down, view heights.
    ByHour<Rgb> zenith, middle, low, ground; ///< The sky from the top to the horizon, and what is under it.
    ByHour<Rgb> air;                         ///< What distance and mist turn colours into.
    std::vector<BackdropLayer> layers;       ///< From the farthest to the nearest.
    bool operator==(const BackdropDefinition&) const = default;
};

/// @brief A backdrop read from JSON: there when nothing was wrong.
struct BackdropFile {
    std::optional<BackdropDefinition> backdrop;
    std::vector<Problem> problems;
};
/// @brief Read a backdrop ("prkos.aether.backdrop/1"). Unknown fields and values out of range are problems.
/// @param name Names the backdrop in the problems.
BackdropFile parseBackdrop(std::string_view json, const std::string& name = "backdrop");

/// @brief What a frame says about the view and the hour.
struct BackdropView {
    WorldPoint centre{};       ///< The camera, metres from where the layers stand as they were placed.
    double heightM = 10;       ///< The view's height, metres.
    double aspect = 16. / 9;   ///< Its width by its height.
    double seconds = 0;        ///< For drift and twinkling.
    double day = 1;            ///< 0 at night, 1 by day.
    double twilight = 0;       ///< 1 in the middle of dawn and dusk.
    double lightFrom = -1;     ///< -1: the light comes from the left, 1: from the right.
    double sunX = 0, sunY = 0; ///< Sun or moon in the view, 0 to 1 from the left and top.
    double sunShown = 0;       ///< 0 when it is under the horizon.
    Rgb sunColour{1, 1, 1};
    bool moon = false; ///< Draw the moon in the sun layer, with a fainter halo and lunar markings.
};

/// @brief The numbers of the pass, as the shader's uniform block (std140) has them.
struct BackdropPass {
    using Four = std::array<float, 4>;
    struct Layer {
        Four map;   ///< Picture coordinate = (view heights from the middle, share of the height) * xy + zw.
        Four shade; ///< Colour in the shade or tint; opacity.
        Four lit;   ///< Colour in the light; 0: light from the left, 1: from the right.
        Four air;   ///< Colour of the air; mist at the foot.
        Four rest;  ///< 0 shines, 1 is lit, 2 sun; mip level; twinkling; snow.
    };
    Four view;               ///< Layers, seconds, aspect, height in pixels.
    std::array<Four, 4> sky; ///< Colours from the top down; the height each stands at.
    Four sun;                ///< Its middle as `map` takes it, radius, glow.
    Four sunColour;          ///< Disc colour and a flag for lunar shading.
    std::array<Layer, mostBackdropLayers> layers;
};
static_assert(sizeof(BackdropPass) == 16 * (7 + 5 * mostBackdropLayers));

/// @return Whether a layer's picture goes on past its left and right edge.
bool repeatsAcross(const BackdropLayer& layer);
/// @return Whether it goes on past its upper and lower edge.
bool repeatsDown(const BackdropLayer& layer);

/// @brief Where every layer lies in this view, and its colours at this hour.
/// @param pixelHeight The view's height in pixels: chooses how fine a mip of each picture is read.
BackdropPass placeBackdrop(const BackdropDefinition& backdrop, const BackdropView& view,
                           int pixelHeight = 720);

/// @return The picture of every layer, in order; an empty one for the sun.
std::vector<backdrops::Picture> paintBackdrop(const BackdropDefinition& backdrop);
/// @brief The pass on the CPU: colours as shown, 0 to 1. Reads the pictures at full size, without mips.
Grid<Rgb> renderBackdrop(const BackdropDefinition& backdrop, const BackdropPass& pass,
                         const std::vector<backdrops::Picture>& pictures, GridSize size);
} // namespace prkos::aether
