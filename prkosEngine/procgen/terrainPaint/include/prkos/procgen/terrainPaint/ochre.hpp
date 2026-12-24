/// @file
/// @brief The pigment of the OchreV1 look: the masks of the rock (numbers without colour) and the palette
/// that turns them into an albedo in linear light.
/// @details The painter (painter.hpp) paints a scene of the OchreV1 look (scene::Scene::visual version 2)
/// with this rule instead of the Legacy material: per pixel it asks masks() at the rock's own point (a wall
/// or a floor unprojected to where it lies), maps them through the palette with albedo() and lights the
/// albedo once, in linear RGB. Everything is sampled in the level's world in metres (visual::WorldFrame), so
/// the pigment does not depend on the piece, the tile, the camera or the number of threads, and changing
/// the palette changes the colours only: the masks stay what they were.
///
/// The masks, for a point p in level metres with q = (s, t) its coordinates along and across the layers
/// (visual::Bedding), H the hardness of the rock there and D the distance to the outer edge of its face
/// in metres, before fine sediment detail:
/// @verbatim
///   E     = 1 - smoothstep(0.05, 0.65, D)                       exposure: 1 at an edge, 0 inside
///   wet   = clamp01(0.65 N(p / 9, 40) + 0.35 (1 - E))
///   fine  = (2 N(p / 0.16, 41) - 1) * detail(0.16)
///   tone  = clamp01(0.20 + 0.22 H + macro (N(p / 14, 42) - 0.5) + layer (N(q / (5, 1.3), 43) - 0.5))
///   paint = smoothstep(0.60, 0.76, N(q / (11, 3), 44) + 0.032 fine) (1 - 0.65 E)
///   oxide = smoothstep(0.54, 0.74, 0.72 N(q / (8, 2.4), 45) + 0.28 wet + 0.021 fine)
///   worn   = erosion (1 - H) (2 N(p / 0.7, 50) - 1) detail(0.7)       the body's front face (erosionAt)
///   base   = lerp(lerp(lerp(body, light, tone), oldPaint, 0.74 paint), oxide, 0.68 oxide)
///   floor  = lerp(lerp(substrate, deep, 0.60 smoothstep(0.010, 0.040, depth) cut), mineral, 0.32 N(q /
///   (0.27,
///            0.09), 155)) (0.94 + 0.12 N(q / (0.11, 0.04), 156)), then towards the fracture by 0.65 * 4 cut
///            (1 - cut) (1 - soft) smoothstep(0.54, 0.78, N(q / 0.19, 157))
///   albedo = lerp(base, floor, cut) bedValue (1 - 0.25 worn) (1 + 0.09 micro fine)
/// @endverbatim
/// `cut`, `soft` and the depth of the floor come from the peeled rock (peel.hpp): where its outer layer has
/// broken away the coats go with it and the rock under it shows in its own colours (PeelColours); the edge is
/// shaped by the light on its normal, not painted. `worn` is the visual
/// erosion of the body's front face where it meets the air (ErosionTable): the painter moves the face by
/// `0.12 worn` metres into the rock (the depth of its surface) and tilts its normal by the slope of that.
/// `detail(d) = smoothstep(0.8, 2.5, d * pxPerMetre)` fades a detail of d metres out where it would be
/// smaller than about two pixels. Each primary bed has a fixed number of thinner beds. The
/// pigment follows their grain. A narrow undercut and a shelf on its lower bank change the value and
/// tilt the normal across each visible seam. The walk plates skip tone, paint,
/// oxide and groove: `walkPlate (1 + 0.12 (N(p / 0.7, 47) - 0.5) detail(0.7))`, then the fine grain.
/// The floor of a blind cavity is the rock's albedo pulled towards `shadow` by `0.25 + 0.60 clamp01(depth /
/// 48)`. The noise channels are listed in visual::VisualChannels and BedChannel in ochre.cpp.
/// N is visual::N, with the level's noise seed for p and its surface's seed for q.
///
/// Where buildings are set into the rock (contact::Layer), the excavation I, the sediment S, the erosion E
/// and the minerals M change that once, before the light:
/// @verbatim
///   wear  = clamp01(0.65 I + 0.50 E)                                             on the rock only
///   paint = paint (1 - 0.72 wear); oxide = oxide (1 - 0.35 wear)
///   albedo = lerp(albedo, peelSubstrate, 0.22 wear (1 - cut))                    after the floor, before
///   groove albedo = lerp(lerp(albedo, lerp(exposed, oxide, 0.28), m), lerp(body, exposed, 0.38), s)
/// @endverbatim
/// with m = 0.24 M and s = 0.54 S on the rock, at most 0.06 and 0.08 on a walk plate (its edge must stay
/// readable), 0.12 M and 0.32 S on a building's shell.
///
/// @code
///   using namespace prkos::terrain;
///   const scene::Scene s = scene::build(description, options);       // an OchreV1 description
///   const paint::ochre::Look look(s.visual, s.noiseSeed, s.bedding, s.colours);   // once per scene
///   const paint::ochre::Detail detail = paint::ochre::detailAt(48);     // 48 pixels per metre
///   const paint::ochre::Masks m = look.masks(xUnits, yUnits, 0.3, paint::ochre::Part::Rock, detail);
///   const paint::Colour linear = look.albedo(m, paint::ochre::Part::Rock, 0);   // 0..1, linear light
///   const std::uint8_t r = paint::ochre::toByte(linear[0]);                   // sRGB for a picture
/// @endcode
#pragma once
#include "prkos/procgen/terrain/contactLayer.hpp"
#include "prkos/procgen/terrain/description.hpp"
#include "prkos/procgen/terrain/palette.hpp"
#include "prkos/procgen/terrain/visual.hpp"
#include "prkos/procgen/terrain/visualField.hpp"
#include "prkos/procgen/terrainPaint/material.hpp"
#include "prkos/procgen/terrainPaint/peel.hpp"

#include <array>
#include <cstdint>
#include <optional>

namespace prkos::terrain::paint::ochre {
/// @return The linear value of an sRGB value, both 0..1 (the curve of IEC 61966-2-1).
double toLinear(double srgb);
/// @return The sRGB value of a linear value, both 0..1 (clamped).
double toSrgb(double linear);
/// @return A linear value 0..1 as an sRGB byte, rounded.
std::uint8_t toByte(double linear);
/// @return An sRGB colour in linear light, 0..1 per channel.
Colour linear(Rgb8 colour);

/// @brief The colours of the rock under its outer layer, in linear light.
struct PeelColours {
    Colour substrate{}, deep{}, fracture{}, mineral{};
};
/// @brief The colours of the seven roles in linear light: a preset with the designer's colours over it.
struct LinearPalette {
    std::array<Colour, paletteRoleCount> roles{};
    /// Original Ochre has its own (194, 140, 87), (149, 99, 63), (213, 161, 107), (170, 131, 94); another
    /// preset, and one whose body, exposed layer, shadow or oxide the designer set, mixes them from its
    /// roles: 0.35 and 0.65 of the way from the body to the exposed layer, 0.30 to the shadow, 0.20 to the
    /// oxide.
    PeelColours peel;
    const Colour& operator[](PaletteRole role) const {
        return roles[static_cast<std::size_t>(role)];
    }
};
/// @return PALETTES[paletteId] (taken modulo their number) in linear light, with every role the designer set
/// in `colours` replaced by that colour.
LinearPalette resolvePalette(std::uint32_t paletteId,
                             const std::array<std::optional<Rgb8>, paletteRoleCount>& colours = {});

/// @brief What a pixel shows, for the rule.
enum class Part : std::uint8_t {
    Rock,       ///< The body, the back wall, the talus, the body plates: every mask.
    WalkPlate,  ///< A walkable plate (cap plates): its own colour and the fine grain only.
    CavityFloor ///< The floor of a blind cavity: the rock pulled towards the shadow.
};

/// @brief What sediment and minerals settle on (settled()).
enum class Ground : std::uint8_t { Rock, WalkPlate, Shell };
/// @brief The linear colours minerals and sediment take a ground towards, and how far at most, 0..1.
struct Settling {
    Colour minerals{}, sediment{};
    double mineralShare{}, sedimentShare{};
    bool operator==(const Settling&) const = default;
};
/// @return What settles on that ground, in the rock's colours: first the minerals, then the sediment on them.
Settling settling(Ground ground, const LinearPalette& palette);
/// @return The albedo with minerals and sediment (0..1) on it, in linear light; the same colour without any.
Colour settled(const Colour& albedo, double minerals, double sediment, Ground ground,
               const LinearPalette& palette);
/// @return The albedo of sediment or a stone (contact::LooseTriangle) that came from rock of the albedo
/// `rock`, in linear light.
Colour looseAlbedo(contact::Loose kind, double shade, const Colour& rock, const LinearPalette& palette);

/// @brief The weights of the details at one scale (detailAt): 1 where a detail is a few pixels wide or more.
struct Detail {
    double fine = 1;       ///< The fine grain (0.16 m).
    double groove = 1;     ///< The grooves along the layer boundaries (0.12 m).
    double plate = 1;      ///< The grain of the walk plates (0.7 m).
    double erosion = 1;    ///< The visual erosion of the body's front face (0.7 m).
    double mineral = 1;    ///< Mineral lenses and minerals on peeled rock (0.09 m).
    double floor = 1;      ///< Fine streaks and the grain of peeled rock (0.04 m).
    double pixelM = 0.025; ///< Footprint across a seam, metres.
};
/// @return The weights `smoothstep(0.8, 2.5, d * pxPerMetre)` of the details at this scale.
Detail detailAt(double pxPerMetre);

/// @brief The visual erosion of the body's front face: how far its surface is worn where it meets the air.
/// @details Only the look: the outline, the collision and the walk lines stay as they are. The painter
/// measures on screen how far the nearest air lies from a point of the body's front face, in which direction
/// (horizontally and vertically alike, unlike the erosion mask of the layout, which measures along the rows
/// and counts some openings as rock) and how thick the rock is across the point (AirSample). The rock is the
/// front faces of the body, its cap and its talus; the openings, the galleries and the open space around
/// the rock are air. The wear is strongest at the air and fades `reachM` into the rock, with the intensity of
/// the side the air lies on:
/// | the air lies                                                       | intensity |
/// | ------------------------------------------------------------------ | --------- |
/// | beside (a side)                                                    | 1         |
/// | obliquely, or above                                                | 0.7       |
/// | below, in an opening or a gallery of the body (a ceiling)          | 0.3       |
/// | below, bounded on both sides within 8 m (the inside of an arch)    | 0.4       |
/// | below, open to a side (an overhang)                                | 0.5       |
/// | on a walk line                                                     | 0         |
/// Between beside and oblique, and between oblique and below, the intensities blend by the direction of
/// the air. Narrow pillars are spared: the strength is damped by `smoothstep(0.25, 1.0, T)`, T the local
/// thickness in metres (the rock's width through the point, towards the air and away from it).
struct ErosionTable {
    double side = 1, oblique = 0.7, ceiling = 0.3, arch = 0.4, overhang = 0.5, walk = 0;
    double depthM = 0.12; ///< The largest move of the surface along z, metres.
    double cellM = 0.7;   ///< Size of the noise of the wear (channel 50), metres.
    /// The wear is full up to the first distance from the air and gone at the second, metres.
    std::array<double, 2> reachM{0.1, 1.5};
    /// Local thickness: no wear on rock thinner than the first, full wear from the second, metres.
    std::array<double, 2> thicknessM{0.25, 1.0};
    double walkM = 0.30; ///< Along a walk line the strength rises from `walk` over this distance, metres.
    /// The air under an underside is an arch's while its farther side ends within the first distance, an
    /// overhang's from the second on, metres.
    std::array<double, 2> archM{8, 14};
    double capM = 2.5;    ///< The painter looks for the air this far, metres (no wear farther).
    double smoothM = 0.2; ///< The painter evens the strength out over about this distance, metres.
    /// The normal tilts as if the wear were this many times deeper: 0.12 m over 0.7 m alone barely turns
    /// the light (the depth itself stays at most depthM).
    double tilt = 3;
    double shade = 0.25; ///< The albedo times 1 - shade x worn: worn hollows darker, the ridges lighter.
};
inline constexpr ErosionTable EROSION{};
/// @brief Where the air lies around a point of the body's front face, as the painter measures it on screen.
struct AirSample {
    double distanceM{};                ///< Distance to the nearest air, metres.
    std::array<double, 2> toAir{1, 0}; ///< Unit vector towards it, on screen (y down: +1 the air below).
    double thicknessM{};               ///< Width of the rock through the point along `toAir`, metres.
    double under{};    ///< The intensity of the underside the air below belongs to (undersideAt).
    double walkM{1e9}; ///< Distance to the nearest walk line, metres.
};
/// @return The strength of the erosion at a point of the body's front face, 0..1: the intensity of the side
/// the air lies on, faded into the rock, damped on narrow pillars and along walk lines.
double erosionAt(const AirSample& air);
/// @return The intensity of an underside whose air below is `enclosed` by the body (an opening or a gallery:
/// a ceiling) or else ends `farSideM` metres away on its farther side, along the row (arch .. overhang).
double undersideAt(bool enclosed, double farSideM);
/// @return The factor of the strength at `walkM` metres from the nearest walk line: `walk` on it, rising to 1
/// over EROSION.walkM.
double alongWalk(double walkM);

/// @brief The face where the rock is sampled. A detached stone carries one seed across all its faces.
struct RockFace {
    std::uint32_t stone{}; ///< Zero uses the continuous bedding of the cliff.
    double depthM{};       ///< Depth into a wall or cavity from the front of the rock, metres.
    double contrast{1};    ///< Softer layers on distant and recessed faces.
    double microcracks{};  ///< Strength of the fine fractures on this face.

    double dipM() const {
        return depthM * 0.17;
    }
};

/// @brief The masks of one point before the palette and lighting.
struct Masks {
    double E{};            ///< Exposure.
    double wet{};          ///< Where water lingers.
    double fine{};         ///< The fine grain, weighted by its detail.
    double H{};            ///< Hardness of the rock.
    double tone{};         ///< How far the body turns to the light role.
    double paint{};        ///< Old paint.
    double oxide{};        ///< Oxidation.
    double groove{};       ///< Groove along a layer boundary, weighted by its detail.
    double jointM{1e9};    ///< Signed distance to the nearest primary seam, positive below it.
    double bedValue{1};    ///< Value multiplier from laminae, recessed seams and exposed ledges.
    double bedX{}, bedY{}; ///< Slope of the bedding relief on the front face.
    double grain{};        ///< Walk plates: the factor of their grain (1 elsewhere).
    double cut{};          ///< Peeled rock: the share of the outer layer that is gone (peel::Relief::cut).
    /// The floor there: how far it turns to the deep material, to the minerals and, on the broken edge, to
    /// the fresh fracture, and the factor of its grain.
    double deep{}, mineral{}, fracture{}, floorGrain{1};
    double wear{}; ///< Where buildings meet the rock: how far its coats are worn (wornBy).
    /// The visual erosion of the body's front face: the move of its surface into the rock as a share of
    /// EROSION.depthM (-1..1, negative: a ridge), and the slope of that move along x and y (metres per
    /// metre).
    double worn{}, wornX{}, wornY{};
    /// @return The masks where the rock is worn: excavation and erosion 0..1, and `fresh`, 1 on a face that
    /// broke open only now, which carries no old coats.
    Masks wornBy(double excavation, double erosion, double fresh) const;
    bool operator==(const Masks&) const = default;
};

/// @brief The rule of one scene: its parameters, the frame of its world, its layers and its palette.
/// @details Immutable after construction and cheap to ask from any number of threads. The bedding is
/// referenced: it must outlive the Look.
class Look {
public:
    /// @param seed The level's noise seed (visual::noiseSeed; scene::Scene::noiseSeed).
    Look(const VisualInfo& info, std::uint32_t seed, const visual::Bedding& bedding,
         const std::array<std::optional<Rgb8>, paletteRoleCount>& colours);

    /// @return The masks at the point (x, y) of the rock, in the scene's units.
    /// @param edgeM Distance D to the outer edge of the point's face, metres (0 on a wall, large inside).
    /// @param peel Part::Rock on peeled rock: its relief there (peel::reliefAt).
    /// @param erosion Part::Rock on the body's front face: the strength of its erosion there (erosionAt).
    /// @param face Depth and contrast of the exposed rock and the seed of a detached block, if any.
    Masks masks(double x, double y, double edgeM, Part part, const Detail& detail,
                const peel::Relief& peel = {}, double erosion = 0, RockFace face = {}) const;
    /// @return The albedo of a point with these masks, in linear light (0..1).
    /// @param cavityDepth Part::CavityFloor: the depth of the cavity, units.
    Colour albedo(const Masks& masks, Part part, double cavityDepth) const;
    /// @return The compactness of the rock at the point (x, y), for the mask view (visualField.hpp).
    visual::Compactness compactness(double x, double y) const;

    const VisualParamsV2& params() const {
        return params_;
    }
    const LinearPalette& palette() const {
        return palette_;
    }

private:
    VisualParamsV2 params_;
    std::uint32_t seed_{};
    visual::WorldFrame frame_;
    const visual::Bedding* bedding_{};
    LinearPalette palette_;
};
} // namespace prkos::terrain::paint::ochre
