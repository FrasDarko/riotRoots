/// @file
/// @brief The visible fog and the order of layers: how one pixel of Aether's HDR output is made.
/// @details These are the per-pixel rules the CPU reference (`reference.hpp`) and the GPU's
/// `fogFilm.frag` and `composite.frag` share.
///
/// **Fog film.** The medium is seen as one thin layer of single scattering:
///
///     Tview = exp(-sigmaView * max(density, 0) * depthM)
///     Afilm = (1 - Tview) * (1 - front)
///     Cfilm = Afilm * (ambient + scatterColour * scatterGain * L)
///
/// where L is the light the transfer delivered to the pixel and `front` the coverage of whatever stands in
/// front of the medium for the camera (`Obstacles::front`, not the mask that blocks light: a grating can
/// cast a shadow in the plane while the fog is seen in front of it). The result is premultiplied.
///
/// **Order.** Each pixel is composed from the back: elements `Behind` the medium, the back half of the
/// film, elements `Inside` it, the front half of the film, elements in `Front`. The two halves together are
/// exactly the film (`splitFilm`), so a frame without inside elements gets the film as the formula gives
/// it. Behind and Inside elements are cut where something stands in front of the medium, as the fog is;
/// Front elements are not. Within a layer, elements keep their `order`; the soft (low resolution) and the
/// sharp elements of one order are an ordered group, soft first, so soft smoke is never moved behind every
/// sharp spark just because it is drawn at another resolution.
///
/// **Light is added once.** The transfer's light reaches the picture only through the film. It is never
/// added again as a glow over every surface, and additive elements (alpha 0) stay additive through the
/// premultiplied rule `top + (1 - top.a) * bottom`: nothing multiplies them by what is behind.
///
/// **Bloom** has one owner outside Aether. Aether returns linear HDR, never tone-mapped, and with each
/// pixel the part of it that should bloom (`Paint::bloom`: each element's colour times its `bloomScale`,
/// attenuated by what covers it like the colour itself), so the owner need not guess.
///
/// **Edge-aware upsampling.** The light comes from a coarser grid. `upsampleLight` weighs the four nearest
/// coarse cells by distance and by how alike their coverage is to the pixel's own, so light does not leak
/// across a wall that the coarse grid still resolves. A wall thinner than a coarse cell is not recovered by
/// any filter; the transfer's masks keep thin walls (`ReferenceSettings::thinKeep`).
///
/// @code
///   using namespace prkos::aether;
///   FogLook look;                                    // data: tuned per level, not per frame
///   Rgba film = fogFilm(look, density, front, light);
///   FilmHalves halves = splitFilm(film);
///   Paint out = composeLayers(behind, halves, inside, frontLayer, front);
/// @endcode
#pragma once
#include "prkos/aether/plane.hpp"
#include "prkos/aether/types.hpp"

namespace prkos::aether {
/// @brief How the medium looks to the camera. Data: tuned per level or per scene, never per frame.
struct FogLook {
    float sigmaView = 1.2f;           ///< Extinction towards the camera, per unit of density per metre.
    float depthM = 1.f;               ///< Effective depth of the layer, metres (an artistic value).
    float sigmaPlane = 1.2f;          ///< Extinction along the plane, for the transfer's transmittance.
    Rgb ambient{.015f, .018f, .022f}; ///< Light every bit of fog scatters regardless of sources.
    Rgb scatterColour{1, 1, 1};
    float scatterGain = 1.f;
    float bloomScale = 0.f; ///< Share of the lit fog handed to the bloom owner; 0: fog does not bloom.
};

/// @brief One pixel of a layer: premultiplied linear HDR colour, and the share of it that should bloom.
struct Paint {
    Rgba colour{};
    Rgb bloom{};
};
/// @brief Put `top` over `bottom`; the bloom share is covered by the same alpha as the colour.
constexpr Paint paintOver(Paint top, Paint bottom) {
    const float k = 1 - top.colour.a;
    return {over(top.colour, bottom.colour), top.bloom + bottom.bloom * k};
}
/// @brief A premultiplied element as a paint with its bloom share.
constexpr Paint asPaint(Rgba colour, float bloomScale) {
    return {colour, colour.rgb() * bloomScale};
}
/// @brief Scale everything of `p` by `keep` (0 to 1): what is left where something covers it from in front.
constexpr Paint scaled(Paint p, float keep) {
    return {{p.colour.r * keep, p.colour.g * keep, p.colour.b * keep, p.colour.a * keep}, p.bloom * keep};
}

/// @return The film of one pixel, premultiplied (see the file comment). Non-finite inputs count as 0.
Rgba fogFilm(const FogLook& look, float density, float front, Rgb light);

/// @brief The film in two equal halves, back and front, with `front over back == film` exactly.
struct FilmHalves {
    Rgba back, front;
};
FilmHalves splitFilm(Rgba film);

/// @brief One output pixel from its three layers and the film.
/// @param frontMask Coverage of what stands in front of the medium; cuts Behind and Inside.
Paint composeLayers(Paint behind, const FilmHalves& film, Paint inside, Paint front, float frontMask,
                    float filmBloomScale = 0);

/// @brief How strongly coverage decides the weights of upsampling.
struct EdgeGuide {
    float sharpness = 6.f; ///< exp(-sharpness * |coverage difference|) per coarse cell.
    float floor = 1e-4f;   ///< Below this total weight no coarse cell is like the pixel: take the most alike.
};

/// @return The light at plane point `p` from a coarse grid `light` laid over `map`.
/// @param coverage The coarse grid's coverage per cell (same size as `light`).
/// @param here The coverage at `p` itself, from the finer mask.
Rgb upsampleLight(const Grid<Rgb>& light, const Grid<float>& coverage, const GridMap& map, WorldPoint p,
                  float here, const EdgeGuide& guide = {});

/// @return A paint image sampled bilinearly at `p` (between cell centres; transparent outside).
Paint samplePaint(const Grid<Paint>& image, const GridMap& map, WorldPoint p);
/// @return A float image sampled bilinearly at `p` (between cell centres; edge values outside).
float sampleField(const Grid<float>& image, const GridMap& map, WorldPoint p);
} // namespace prkos::aether
