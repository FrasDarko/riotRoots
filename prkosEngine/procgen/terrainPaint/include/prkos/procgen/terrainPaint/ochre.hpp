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
/// (visual::Bedding), H the hardness of the rock there, D the distance to the outer edge of its face and B
/// the distance to the nearest boundary between layers (both metres):
/// @verbatim
///   E     = 1 - smoothstep(0.05, 0.65, D)                       exposure: 1 at an edge, 0 inside
///   wet   = clamp01(0.65 N(p / 9, 40) + 0.35 (1 - E))
///   fine  = (2 N(p / 0.16, 41) - 1) * detail(0.16)
///   tone  = clamp01(0.20 + 0.22 H + macro (N(p / 14, 42) - 0.5) + layer (N(q / (5, 1.3), 43) - 0.5))
///   paint = smoothstep(0.60, 0.76, N(q / (11, 3), 44) + 0.10 fine) (1 - 0.65 E)
///   oxide = smoothstep(0.54, 0.74, 0.72 N(q / (8, 2.4), 45) + 0.28 wet + 0.08 fine)
///   peel  = smoothstep(0.99 - 0.48 peel, 1.04 - 0.48 peel, N(q / (3.2, 1.7), 46) + 0.035 fine), 0 at peel 0
///   groove = (1 - smoothstep(0.015, 0.12, B)) (1 - H) detail(0.12)
///   paint  = paint (1 - peeled)                     inside a peeled patch of the body (peelAt)
///   worn   = erosion (1 - H) (2 N(p / 0.7, 50) - 1) detail(0.7)       the body's front face (erosionAt)
///   albedo = lerp(lerp(lerp(lerp(lerp(body, light, tone), oldPaint, 0.74 paint), oxide, 0.68 oxide),
///   exposed,
///            peel), exposed (1 + 0.3 (tone - 0.4)), peeled) (1 - 0.24 groove) (1 - 0.22 lip) (1 - 0.10 worn)
///            (1 + 0.09 micro fine)
/// @endverbatim
/// `peeled` and `lip` come from a peeled patch of the body (terrain::Peel, scene::Peel): the warm layer under
/// the coat shows inside it, its old paint gone, its sharp edge darkened by a narrow shadow (0.06 m, the
/// albedo times 0.78 at the edge, over the broken edge of the coat and then the layer) and its opposite edge
/// blending into the coat (peelAt). `worn` is the visual
/// erosion of the body's front face where it meets the air (ErosionTable): the painter moves the face by
/// `0.12 worn` metres into the rock (the depth of its surface) and tilts its normal by the slope of that.
/// `detail(d) = smoothstep(0.8, 2.5, d * pxPerMetre)` fades a detail of d metres out where it would be
/// smaller than about two pixels: at 16 to 80 pixels per metre every mask is there in full, zoomed further
/// out the masses stay and the grain goes. B counts the primary layers and secondary ones inside them (0.5
/// to 2 m, their boundaries moved by `0.18 (2 N(q / (6, 1.5), 48) - 1)` m, at most 0.3 of their thickness,
/// and interrupted where `smoothstep(0.46, 0.68, N(p / 2.5, 49))` is 0). The walk plates skip tone, paint,
/// oxide, peel and groove: `walkPlate (1 + 0.12 (N(p / 0.7, 47) - 0.5) detail(0.7))`, then the fine grain.
/// The floor of a blind cavity is the rock's albedo pulled towards `shadow` by `0.25 + 0.60 clamp01(depth /
/// 48)`. The noise channels are listed in visual::VisualChannels; N is visual::N, with the level's noise seed
/// for p and the seed of the surface whose layers they are for q.
///
/// Where buildings are set into the rock (contact::Layer), the excavation I, the sediment S, the erosion E
/// and the minerals M change that once, before the light:
/// @verbatim
///   wear  = clamp01(0.65 I + 0.50 E)                                             on the rock only
///   paint = paint (1 - 0.72 wear); oxide = oxide (1 - 0.35 wear); peel = max(peel, 0.58 wear)
///   albedo = lerp(lerp(albedo, lerp(exposed, oxide, 0.28), m), lerp(body, exposed, 0.38), s)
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

/// @brief The colours of the seven roles in linear light: a preset with the designer's colours over it.
struct LinearPalette {
    std::array<Colour, paletteRoleCount> roles{};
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
/// @return The albedo with minerals and sediment (0..1) on it, in linear light; the same colour without any.
Colour settled(const Colour& albedo, double minerals, double sediment, Ground ground,
               const LinearPalette& palette);
/// @return The albedo of a heap or a stone (contact::LooseTriangle), in linear light.
Colour looseAlbedo(contact::Loose kind, double shade, const LinearPalette& palette);

/// @brief The weights of the details at one scale (detailAt): 1 where a detail is a few pixels wide or more.
struct Detail {
    double fine = 1;    ///< The fine grain (0.16 m).
    double groove = 1;  ///< The grooves along the layer boundaries (0.12 m).
    double plate = 1;   ///< The grain of the walk plates (0.7 m).
    double erosion = 1; ///< The visual erosion of the body's front face (0.7 m).
};
/// @return The weights `smoothstep(0.8, 2.5, d * pxPerMetre)` of the details at this scale.
Detail detailAt(double pxPerMetre);

/// @brief A point inside a peeled patch of the body (scene::Peel), as the rule of the pigment takes it.
struct PeelSample {
    double reveal{}; ///< How far the layer under the coat shows, 0..1.
    double shadow{}; ///< Share of the narrow shadow along the sharp edge, 0..1 (1: the albedo times 0.78).
};
/// @brief The look of a peeled patch: where its layer shows and where its sharp edge throws its shadow.
struct PeelTable {
    double shadowM = 0.06;      ///< Width of the shadow along the sharp edge, metres.
    double shadowFactor = 0.78; ///< The albedo at the sharp edge, under the shadow.
    double sharpM = 0.02;       ///< The coat ends this abruptly at the sharp edge, metres (at least a pixel).
    /// The broken edge of the coat: at the sharp edge the coat still shows this far, metres (at least a
    /// pixel), under the shadow, a dark line between the coat and the layer it has come off: the step reads.
    double edgeM = 0.02;
    /// The opposite edge blends into the coat over this share of the patch's size, metres within [lo, hi].
    double soft = 0.15;
    std::array<double, 2> softM{0.08, 0.35};
    /// The sharp edge is the side of the patch towards `lip`: from this position across the patch (0: the far
    /// side, 1: the sharp edge) the coat begins to end abruptly, and from the next one it does.
    std::array<double, 2> sharpFrom{0.35, 0.8};
    /// The layer under the coat varies with the tone of the rock: its colour times 1 + tone x (tone - 0.4).
    double tone = 0.3;
};
inline constexpr PeelTable PEEL{};
/// @return The width in metres over which the edge of a patch `sizeM` across, opposite its sharp edge, blends
/// into the coat.
double peelSoftM(double sizeM);
/// @return The pigment of a point inside a peeled patch.
/// @param edgeM Distance to the patch's outline, metres.
/// @param towardsLip Where the point lies across the patch towards its sharp edge: 0 the far side, 1 the
/// edge.
/// @param softM peelSoftM of the patch.
/// @param pixelM The size of a pixel, metres: the sharp edge, the coat's broken edge and the shadow are never
/// narrower, and the shadow keeps its darkness over the area it would have had (fainter, never lost, when
/// zoomed out).
PeelSample peelAt(double edgeM, double towardsLip, double softM, double pixelM);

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

/// @brief The masks of one point: numbers without colour, all 0..1 but `fine` (-1..1).
struct Masks {
    double E{};      ///< Exposure.
    double wet{};    ///< Where water lingers.
    double fine{};   ///< The fine grain, weighted by its detail.
    double H{};      ///< Hardness of the rock.
    double tone{};   ///< How far the body turns to the light role.
    double paint{};  ///< Old paint.
    double oxide{};  ///< Oxidation.
    double peel{};   ///< Peeled coat: the exposed layer.
    double groove{}; ///< Groove along a layer boundary, weighted by its detail.
    double grain{};  ///< Walk plates: the factor of their grain (1 elsewhere).
    double peeled{}; ///< A peeled patch of the body: how far its layer shows (PeelSample::reveal).
    double lip{};    ///< A peeled patch: its edge shadow (PeelSample::shadow).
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
    /// @param peel Part::Rock inside a peeled patch of the body: the patch there (peelAt).
    /// @param erosion Part::Rock on the body's front face: the strength of its erosion there (erosionAt).
    Masks masks(double x, double y, double edgeM, Part part, const Detail& detail,
                const PeelSample& peel = {}, double erosion = 0) const;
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
