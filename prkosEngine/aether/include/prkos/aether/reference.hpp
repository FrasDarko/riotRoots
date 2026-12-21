/// @file
/// @brief The whole frame on the CPU: the reference the GPU passes are compared with, and pictures for tests.
/// @details `renderReference` takes what `EffectSystem::beginFrame` produced and makes Aether's HDR output
/// the way the GPU passes are planned to (`gpuPlan.hpp`), one plain loop at a time:
///
/// 1. `rasteriseTransfer` puts light sources, splats, obstacles and density into the transfer's grid:
///    emission, and transmittance from coverage and density. Small sources are spread over the cells they
///    touch by bilinear weights, so that they do not flicker as they move between cells. A directional
///    source gets its housing here: the obstacle masks are cleared inside it (nothing the caller drew there
///    may close the opening) and an opaque ring around it leaves only the aperture open.
/// 2. `transferLight` (transfer.hpp) delivers the light.
/// 3. Each output pixel gets its fog film from the medium's density, the light upsampled along edges and
///    the front mask (composite.hpp).
/// 4. Sprites, trails and beams are drawn layer by layer, in ordered groups of soft and sharp elements, and
///    composed with the film.
///
/// The result is premultiplied linear HDR, never tone-mapped, with each pixel's bloom share. It is a
/// standalone layer: the renderer that owns the scene puts it over its own picture, `out = aether + (1 -
/// aether.a) * scene`.
///
/// The CPU reference costs seconds for a full frame. It serves tests, tools and small previews; it is
/// never the game's renderer. Textures are read through a callback the caller supplies (the engine's image
/// loading lives in `render`); without one every sprite is drawn as a soft dot of its size and colour.
///
/// @code
///   using namespace prkos::aether;
///   TargetPlan plan = planTargets({.profile = Profile::Low}, {480, 270}, products.visible, 2.0);
///   ReferenceSettings settings{.fog = FogMode::Transfer, .keepViews = true};
///   ReferenceFrame frame = renderReference(plan, products, obstacles, &effects.medium(), settings);
///   ViewImage light = viewImage(frame, View::Light, &effects.medium());   // what the transfer delivered
/// @endcode
#pragma once
#include "prkos/aether/composite.hpp"
#include "prkos/aether/frame.hpp"
#include "prkos/aether/medium.hpp"
#include "prkos/aether/quality.hpp"
#include "prkos/aether/system.hpp"
#include "prkos/aether/transfer.hpp"

#include <functional>
#include <span>

namespace prkos::aether {
/// @brief What the fog shows: for comparing one moment and seed without fog, with ambient fog only and
/// with the transfer.
enum class FogMode { None, Ambient, Transfer };

/// @brief The diagnostic images of a frame.
enum class View {
    Final,         ///< The HDR output.
    Emission,      ///< Light put into the transfer.
    Coverage,      ///< Obstacles as the transfer sees them.
    Density,       ///< Medium and instant density at the transfer's cells.
    Velocity,      ///< The medium's flow (red: x, green: y; 0.5 is still, 4 m/s reaches 0 or 1).
    Transmittance, ///< Per cell, from coverage and density.
    Light,         ///< What the transfer delivered, raw.
    Film,          ///< The lit fog alone.
    Sharp,         ///< Sharp elements alone, in their order.
    Soft,          ///< Soft elements alone, in their order.
    Bloom          ///< The bloom share of the output.
};
const char* viewName(View view);

/// @brief Reads one cell of a texture: premultiplied linear colour at `uv` (0 to 1 within the cell).
using TextureSampler =
    std::function<Rgba(const EffectDefinition& effect, int texture, int cell, WorldPoint uv)>;

struct ReferenceSettings {
    FogLook look;
    FogMode fog = FogMode::Transfer;
    /// How a mask finer than the transfer is reduced to its cells: 0 takes the mean coverage of the cell, 1
    /// its most covered point. Between them a thin wall keeps blocking light while a small opening stays
    /// partly open; 1 would close small openings and narrow lamps, 0 would let thin walls fade.
    float thinKeep = .5f;
    EdgeGuide edges;
    Order order = Order::Gather;
    bool keepViews = false; ///< Keep the intermediate images for `viewImage` (not in normal use).
    TextureSampler sampler;
};

/// @brief The transfer's images for one frame, on its grid.
struct TransferInputs {
    GridMap map;
    TransferImage image;
    Grid<float> coverage; ///< Obstacles alone, 0 to 1 (the housings of directional sources included).
    Grid<float> density;  ///< All density at the cell centres: the medium's and the instant splats'.
    Grid<float> instant;  ///< The instant splats' density alone.
};

/// @brief Put sources, splats, obstacles and density into the transfer's grid (step 1 of the file comment).
/// @param medium May be null: no persistent density.
TransferInputs rasteriseTransfer(const GridMap& map, std::span<const LightSource> sources,
                                 std::span<const FieldSplat> splats, const Obstacles& obstacles,
                                 const Medium* medium, const FogLook& look, float thinKeep);

/// @brief A frame made on the CPU.
struct ReferenceFrame {
    GridMap map;              ///< The output's grid: the visible rectangle at the output size.
    Grid<Paint> output;       ///< Premultiplied HDR colour and bloom share per pixel.
    bool transferRan = false; ///< False when the plan or the mode had it off; the film is then ambient.
    // With keepViews only:
    TransferInputs transfer;
    Grid<Rgb> light;               ///< On transfer.map.
    Grid<Paint> film, sharp, soft; ///< On map.
};

/// @brief Make the frame. @param medium May be null (no persistent density, no flow view).
ReferenceFrame renderReference(const TargetPlan& plan, const FrameProducts& products,
                               const Obstacles& obstacles, const Medium* medium,
                               const ReferenceSettings& settings);

/// @brief A diagnostic image, on the grid it was made on.
struct ViewImage {
    GridMap map;
    Grid<Rgba> image; ///< Empty when the frame did not keep that view.
};
ViewImage viewImage(const ReferenceFrame& frame, View view, const Medium* medium);
} // namespace prkos::aether
