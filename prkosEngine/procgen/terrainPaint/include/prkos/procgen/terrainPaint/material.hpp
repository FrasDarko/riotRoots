/// @file
/// @brief The MATERIAL of the 2.5D rock: colour and surface detail, as data.
/// @details Port of `src/material.js` (`Rock.material`) and `src/materialbake.js` (`Rock.materialbake`)
/// of the terrainGen reference. A material is a descriptor (`material.jsonc`: JSON with comments) plus
/// two tileable RGBA textures (detail and facets), so the look is skinnable. This file defines the
/// descriptor, its defaults, and the exact per-pixel colour rule that the painter applies.
///
/// The colour of a pixel comes from its shading value v (ambient * AO + diffuse light * shadow, as in
/// the clay view; about 0 = black ... 1.1 = fully lit) and from what the pixel is:
///
/// @verbatim
///   detail   = the detail texture sampled in WORLD coordinates (so it is resolution independent and
///              never stretched): R = mottling (large blotches), G = streaks (brush strokes, drawn
///              along the texture's u axis; sampled rotated to the rib direction on front faces and
///              horizontally on top faces), B = grain and small pits, A = cracks
///   v'       = v * part.value * face.value
///              * (1 + dp * (mottle * (R - .5) + streaks * (G - .5) + grain * (B - .5)) * 2)
///              * (1 - dp * cracks * part.cracks * C)          dk = face.detail * part.detail
///   dp       = dk * (1 + patches * (2 p - 1)),  p = clamp(0.5 + 2.5 * (R_patch - 0.5), 0, 1): worn smooth
///              patches next to rough, flaky ones (R_patch = mottling sampled at 1.5 times the tile size;
///              detail.patches = 0: uniform)
///                                                             C = (255 - A * 255) / 127 = crack (alpha in
///                                                             128..255)
///   colour   = ramp(v') * lerp(warmth.red, warmth.gold, w)       ramp: gradient map v -> colour
///              * lerp(1, stains.tint, max(stains.amount * mask, drip) * dk * part.stains * fadeV)
///              * lerp(1, cavity.tint, cavity.amount * (1 - ao) / 0.7)
///              (stains.tint and cavity.tint null = automatic: they follow the stone, see AUTOMATIC COLOURS)
///   w        = clamp(part.warmth + face.warmth + warmth.variation * (R_large - .5) * 2, 0, 1)
///              (R_large = mottling sampled at warmth.scale times the tile size: big warm / cool areas)
///   mask     = smoothstep(1 - coverage - .08, 1 - coverage + .08, R_stain)
///              R_stain = mottling sampled at stains.scale times the tile size (dark, cool patches)
///   fadeV    = 1 - smoothstep(fade0, fade1, v'): the stains fade out in the highlights
///   drip     = drips.amount * smoothstep(1 - dc - .08, 1 - dc + .08, G_drip) * (1 - smoothstep(0.3 * len,
///   len, dTop))
///              (desert varnish: dark streaks running down from the top edge of a front face; dc =
///              drips.coverage) dTop = distance of the pixel below the top edge of its front face (world
///              units, from the painter: a run down each column that restarts where the pixel above is not
///              the same front face; none on other faces); G_drip = the streak channel turned to run
///              vertically: sampled at (wy / (T * scale * stretch), wx / (T * scale)), T = the tile size in
///              world units; len = drips.length * (0.3 + 1.4 * k), k = clamp(0.5 + 2.5 * (R_col - 0.5), 0,
///              1), R_col = mottling sampled at (wx / (0.3 T) + 0.17, 0.43): every column its own length
///   ao       = ambient occlusion of the pixel (0.3 = deep cavity ... 1 = open): cavities turn cooler
///   colour  := D + (colour - D) * clamp(1 + saturation.variation * dk * n, saturation.range[0],
///   saturation.range[1])
///                                * (1 - saturation.cavity * clamp((1 - ao) / 0.7, 0, 1))
///              D = Y * saturation.dust / luma(dust), Y = luma (0.299 r + 0.587 g + 0.114 b): a warm, sandy
///              grey of the same luminance (dull flakes turn sandy, not pink-grey); the luminance does not
///              change
///   colour  := colour * light                                 light = the colour of the light at the pixel
///              (luma 1; white = [1, 1, 1]), from the painter: after the saturation, which belongs to the
///              stone. The colour is clamped to 0..255 once, here at the end: clamped before the light, a
///              warm tint over 1 on the brightest ramp stops was cut at 255 and the cool light then took the
///              highlights to R 237
///   n        = 0.5 * (fine + mid + grain + saturation.strokes * strokes + saturation.cells * cell),
///              each term (X - .5) * 2, every one sampled at its own offset (independent of the value
///              modulation): fine / mid = mottling at 1/4 and 1 times the tile size, grain / strokes = the
///              grain / streak channels (rotated like the value modulation), cell = the value channel of the
///              FACET texture sampled at (u / 0.34, t / 0.75) (one value per cell: sharp-edged flakes of
///              about 18 x 12 units along the ribs; exact offsets and mip levels: see colour()). Dull, dusty
///              flakes and strokes next to vivid ones at every scale from about 1 to 50 world units, at the
///              same luminance; saturation.cavity: occluded areas (holes, crevices, under plates) turn dull,
///              open surfaces stay vivid
/// @endverbatim
///
/// Before lighting, the painter tilts the normal by the FACET texture (facetNormal): chisel facets,
/// cells stretched along the rib direction, each with its own tilt (R, G) and value (B):
///
/// @verbatim
///   n'       = normalize(n + facets.amount * dk * rotate(angle, (R - .5, G - .5) * 2) * n.z)
///   v'      *= (1 + facets.value * dk * (B - .5) * 2) * (1 - facets.seam * dk * (e < .25 ? 1 - 4e : 0))
///              e = (A * 255 - 128) / 127 = distance to the facet edge (alpha is stored in 128..255)
/// @endverbatim
///
/// AUTOMATIC COLOURS: the only colours a material sets are those of its stone (the ramp, with warmth and
/// dust: the pigment). Every other colour - the cool tints of the stains and the cavities here, and the
/// colours of the light in the scene (the sky light, the rings around the holes, the bounce from the
/// ground: scene SKY, HOLE_DEPTH, BOUNCE) - is set once, for the REFERENCE STONE, and turns with the stone
/// of the material: the colour's chroma rotates around the grey axis by the difference between the hue of
/// the stone and that of the reference stone, at the same luminance. So every colour keeps its relation to
/// the stone for any stone, and nothing has to be chosen per material:
///
/// @verbatim
///   stone    = mean of the ramp (its lookup table) over v in STONE_V (the lit mid-tones), divided by its
///   luma cbcr(n)  = ((n.b - 1) / 1.772, (n.r - 1) / 1.402) of a colour n at luma 1 (BT.601 Cb Cr) s        =
///   |cbcr(stone)| / |cbcr(STONE_REF)|   (how colourful the stone is, against the reference stone) turn     =
///   (angle(cbcr(stone)) - angle(cbcr(STONE_REF))) * min(1, 2 s)   (angle = atan2(cr, cb), the
///              difference in -pi..pi; a nearly grey stone has no reliable hue: below half the reference
///              chroma the turn fades out)
///   warm     = clamp(cr(stone) / cr(STONE_REF), 0, 1)   (how warm the stone is, against the reference)
///   colour'  = luma(c) * rgb(1, k * rotate(cbcr(c / luma(c)), a))   channels >= 0;
///              the cool colours (sky light, rings, stains, cavities): a = turn x warm, k = 1 - they follow
///              the complement of a warm stone, next to a cool stone they stay the reference's cool colours;
///              light reflected by the stone itself (the bounce): a = turn, k = min(1.5, s)
/// @endverbatim
///
/// The reference stone is that of the gen pack (`assets/materials/terrain/gen`), the material the painted
/// look was calibrated with: for it turn = 0 and k = 1, and the colours are exactly the set ones. An
/// explicit stains.tint / cavity.tint is used as it is.
///
/// Kinds (scene KIND): 1 recess, 2 body, 3 cap (incl. raised plates), 4 capLow, 5 talus.
/// Faces: Front (front faces), Top (walls facing up: the top faces of plates), Side (other walls: tunnel
/// walls, undersides), Floor (floors of blind holes and other back faces).
///
/// Thread safety: a compiled Material is immutable and may be shared by any number of threads. The
/// reference keeps the facet value between facetNormal() and colour() inside the material; here that
/// state lives in a MaterialState, one per thread (or per pixel loop).
///
/// @code
///   using namespace prkos::terrain::paint;
///   Descriptor descriptor = parseDescriptor(readTextFile("materials/terrain/gen/material.jsonc"));
///   Texture detail = descriptor.detail.image ? decodePng(*descriptor.detail.image) : bakeDetail();
///   Texture facets = bakeFacets();                       // detail.facets.image is null in the gen pack
///   const Material material = compile(descriptor, &detail, &facets);
///
///   MaterialState state;                                 // one per thread
///   double normal[3] = {0, 0, 1};
///   const int level = mipLevel(material, pixelsPerWorldUnit);
///   facetNormal(material, state, normal, kindBody, Face::Front, worldX, worldY, streakAngle, level);
///   double value = shade(normal);                        // the painter's lighting, about 0 ... 1.1
///   Colour rgb;                                          // 0 ... 255 per channel
///   colour(material, state, rgb, value, kindBody, Face::Front, worldX, worldY, streakAngle, level,
///   occlusion);
/// @endcode
#pragma once
#include <array>
#include <cstdint>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace prkos::terrain::paint {
/// @brief A colour or tint as `[r, g, b]` (the unit depends on the use: 0..255, or a multiplier around 1).
using Colour = std::array<double, 3>;

/// @brief Face kinds of the colour rule (`Rock.material.FACE`). Usable as `int`: `Face::Front`.
struct Face {
    enum : int { Front = 0, Top = 1, Side = 2, Floor = 3 };
};
/// @brief Ramp domain: v in [0, VMAX].
inline constexpr double VMAX = 1.3;

/// @name Automatic colours (see the file comment)
/// @{
/// @brief The lit mid-tones of the ramp that make up the stone colour.
inline constexpr std::array<double, 2> STONE_V{0.25, 0.95};
/// @brief The stone colour of the gen pack (stoneOf of its ramp, as computed, so that its turn is exactly 0).
inline constexpr Colour STONE_REF{1.3983268065917307, 0.8878041011985811, 0.5329761177675909};
/// @brief Stain and cavity tints for the reference stone.
inline constexpr Colour STAIN_TINT{0.62, 0.58, 0.76};
inline constexpr Colour CAVITY_TINT{0.78, 0.74, 0.92};
/// @}

/// @brief A material descriptor or texture that cannot be used. `what()` names the field and the reason.
class MaterialError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// ---------------------------------------------------------------- descriptor
/// @brief One stop of the gradient map: shading value and the colour there (0..255 per channel).
struct RampStop {
    double v{};
    std::array<int, 3> rgb{};
};
/// @brief Per part kind: value = multiplier of v (brighter / darker material), warmth = 0 (redder) ... 1
/// (yellower), detail = multiplier of all detail (texture and facets; calmer far walls), cracks / stains =
/// multipliers of the crack and stain strength.
struct PartStyle {
    double value{1}, warmth{0.5}, detail{1}, cracks{1}, stains{1};
};
/// @brief Per face kind: value multiplies and warmth is added to the part's, detail scales the strength of
/// the detail texture.
struct FaceStyle {
    double value{1}, warmth{0}, detail{1};
};
/// @brief The five part kinds (recess = gallery back walls, body = rock mass, cap = walkable plates and
/// raised plates, capLow = plates below them, talus = blocks at the base).
struct Parts {
    PartStyle recess{0.85, 0.3, 0.55, 0.3, 0.4};
    PartStyle body{0.92, 0.35, 1.0, 0.4, 1.0};
    PartStyle cap{1.0, 0.5, 1.0, 1.2, 0.35};
    PartStyle capLow{1.0, 0.5, 1.0, 1.0, 0.5};
    PartStyle talus{1.0, 0.45, 1.0, 1.0, 0.6};
};
/// @brief The four face kinds (front = front faces, top = upward facing walls, side = other walls, floor =
/// floors of blind holes).
struct Faces {
    FaceStyle front{1.0, 0, 1.0};
    FaceStyle top{0.9, 0.25, 0.7};
    FaceStyle side{0.95, -0.1, 0.6};
    FaceStyle floor{0.9, -0.15, 0.4};
};
/// @brief Desert varnish: dark streaks in the stain tint running down from the top edge of every front
/// face. amount = strength (0 = off), length = mean length in world units (each column its own: 0.3 to 1.7
/// times), scale = width of the streak pattern (times the tile size), stretch = how far the streaks run
/// along the drip, coverage = share of the columns that carry a streak.
struct Drips {
    double amount{0}, length{50}, scale{2}, stretch{4}, coverage{0.35};
};
/// @brief Dark, cool patches: where the mottling channel sampled at `scale` times the tile size is in its
/// top `coverage` share, the colour is multiplied by `tint` with strength `amount` (times face.detail and
/// part.stains). fade = [v0, v1]: the stains fade out between these values (no value = they never fade).
/// tint without a value = automatic: a cool tint that follows the colour of the stone.
struct Stains {
    std::optional<Colour> tint;
    double amount{0.8}, coverage{0.38}, scale{1.2};
    std::optional<std::array<double, 2>> fade{{0.75, 1.0}};
    Drips drips;
};
/// @brief Occluded areas are multiplied towards `tint` with strength `amount` * (1 - AO) / 0.7. tint without
/// a value = automatic.
struct Cavity {
    std::optional<Colour> tint;
    double amount{0.6};
};
/// @brief Colour temperature: the ramp colour is multiplied by lerp(red, gold, w) with w from the part /
/// face warmth plus variation * large-scale noise (the mottling channel at `scale` times the tile size).
struct Warmth {
    Colour red{1.08, 0.9, 0.92}, gold{1.0, 1.02, 0.84};
    double variation{0.6}, scale{3};
};
/// @brief Saturation variety at the same luminance (see the file comment). variation = 0 and cavity = 0
/// turn it off.
struct Saturation {
    double variation{1.35}, strokes{0.5}, cells{1.5};
    std::array<double, 2> range{0, 1.6};
    double cavity{0};
    Colour dust{1.14, 0.99, 0.8};
};
/// @brief Chisel facets (second texture: R, G = tilt, B = value, A = distance to the facet edge). image =
/// file name next to the descriptor, no value = the baked default (bakeFacets). amount = normal tilt,
/// value = value variation per facet, seam = darkening of the thin seams between facets.
struct Facets {
    std::optional<std::string> image;
    double amount{0.15}, value{0.06}, seam{0.06};
};
/// @brief Detail texture: tileable RGBA image sampled in world coordinates. image = file name next to the
/// descriptor, no value = the baked default (bakeDetail). unitsPerTile = world units covered by one tile.
/// mottle / streaks / grain = strength of the value modulation by that channel, cracks = darkening by the
/// crack channel, patches = how much the strength of the detail varies over the rock.
struct Detail {
    std::optional<std::string> image;
    double unitsPerTile{160}, mottle{0.2}, streaks{0.3}, streakAngle{0}, grain{0.1}, cracks{0.35}, patches{0};
    Facets facets;
};
/// @brief The material descriptor (`material.jsonc`). A default-constructed one is the reference's DEFAULT
/// sandstone.
struct Descriptor {
    std::string format{"rock-material"};
    int version{1};
    std::string name{"sandstone (default)"};
    /// Gradient map: stops from dark to light (v from 0 to VMAX). The colour of a pixel is the ramp colour
    /// at its (modulated) shading value: the main control of the look.
    std::vector<RampStop> ramp{defaultRamp()};
    Parts parts;
    Faces faces;
    Stains stains;
    Cavity cavity;
    Warmth warmth;
    Saturation saturation;
    Detail detail;

    /// @brief The ramp of the default sandstone, fitted to the reference painting.
    static std::vector<RampStop> defaultRamp();
};

/// @brief Read a descriptor from JSONC text (JSON with `//` and block comments and trailing commas).
/// @details Every missing field keeps the value of the default descriptor, as `Rock.material.normalize`
/// does; unknown fields are ignored. A ramp with fewer than two stops is replaced by the default ramp.
/// @throws MaterialError naming the field when the text is not JSON, a field has the wrong type, a colour is
/// not `"#rrggbb"`, or a value would make the colour rule divide by zero.
Descriptor parseDescriptor(std::string_view jsoncText);

// ---------------------------------------------------------------- textures
/// @brief An RGBA8 image, rows top to bottom, 4 bytes per pixel. Width and height are powers of two.
struct Texture {
    int width{}, height{};
    std::vector<std::uint8_t> rgba;
};
/// @brief Bake the default DETAIL texture (`Rock.materialbake.bake`): tileable, channels centred at 128.
/// @details R = mottling (fractal noise, blotches of about 1/4 .. 1/16 of the tile), G = streaks (strongly
/// anisotropic noise: brush strokes along the x axis, a few long dark ones), B = grain (fine noise plus
/// small dark pits), A = cracks (255 = none ... 128 = full crack; alpha is kept >= 128 everywhere: image
/// pipelines that premultiply alpha would otherwise destroy R, G, B where alpha is 0).
Texture bakeDetail(int size = 512, double seed = 7);
/// @brief Bake the default FACET texture (`Rock.materialbake.bakeFacets`): chisel facets.
/// @details Voronoi cells stretched along the x axis (the rib direction when sampled). Each cell is a flat
/// facet with its own tilt. R, G = tilt of the facet along x / y (128 = none, 0 / 255 = -1 / +1), B = value
/// variation of the facet (128 = none), A = distance to the facet edge: 128 = on the edge ... 255 = half a
/// cell or more (thin dark seams).
/// @param cells Voronoi cells per tile along x and y.
Texture bakeFacets(int size = 512, double seed = 7, std::array<int, 2> cells = {3, 10});

// ---------------------------------------------------------------- compiled material
/// @brief One level of a mip chain: channels as floats 0..1, 4 per texel.
struct MipLevel {
    int w{}, h{};
    std::vector<float> px;
};
/// @brief How the stone of a material is turned against the reference stone (see AUTOMATIC COLOURS).
struct StoneTurn {
    double angle{}, chroma{1}, warm{1};
};
/// @brief A compiled material: everything the colour rule reads, immutable after compile().
struct Material {
    Descriptor desc;
    std::vector<float> lut; ///< The ramp as 256 rgb entries over [0, VMAX], 0..255 per channel.
    Colour stone{};         ///< The stone colour (luma 1).
    StoneTurn stoneTurn;
    std::array<PartStyle, 6> parts; ///< By kind; index 0 = neutral.
    std::array<FaceStyle, 4> faces; ///< By Face.
    std::vector<MipLevel> mips;     ///< Detail texture, box-filtered chain down to 4 texels.
    std::vector<MipLevel> fmips;    ///< Facet texture.
    double unitsPerTile{}, mottle{}, streaks{}, streakAngle{}, grain{}, cracks{}, patches{};
    Colour red{}, gold{};
    double variation{}, warmScale{};
    Colour stainTint{};
    double stainAmount{}, stainCover{}, stainScale{};
    std::array<double, 2> stainFade{};
    double dripAmount{}, dripLen{}, dripScale{}, dripStretch{}, dripCover{};
    Colour cavityTint{};
    double cavityAmount{};
    double satVariation{}, satStrokes{}, satCells{};
    std::array<double, 2> satRange{};
    double satCavity{};
    Colour satDust{}; ///< saturation.dust scaled to luma 1.
    double facetAmount{}, facetValue{}, facetSeam{};
};
/// @brief What the colour rule carries from one call to the next (the reference keeps it in the material).
/// @details `fv` = facet value set by facetNormal() and consumed by the next colour(); `v` = the modulated
/// value v' of the last colour() call (for calibration); the rest caches cos / sin of the last angle.
struct MaterialState {
    double fv{1}, v{0};
    double ang{std::numeric_limits<double>::quiet_NaN()}, ca{1}, sa{0};
};

/// @brief Compile a descriptor and its textures for the colour rule.
/// @param detail Detail texture or null (no texture: flat ramp colours, no stains).
/// @param facets Facet texture or null (no facets).
/// @throws MaterialError when a texture's size is not a power of two or its data has the wrong length.
Material compile(const Descriptor& desc, const Texture* detail, const Texture* facets);
/// @return Mip level of the detail texture for `scale` pixels per world unit (one texel per pixel).
int mipLevel(const Material& m, double scale);
/// @brief Bilinear, wrapping sample of one mip level at texture coordinates (u, v) in tiles.
/// @return The four channels, 0..1.
std::array<double, 4> sample(const MipLevel& level, double u, double v);
/// @return The stone colour (luma 1) of a ramp lookup table (Material::lut).
Colour stoneOf(const std::vector<float>& lut);
/// @return The turn of a stone colour against STONE_REF.
StoneTurn stoneTurnOf(const Colour& stone);
/// @brief A colour set for the reference stone, turned to another stone (AUTOMATIC COLOURS).
/// @param reflected True for light reflected by the stone (the bounce): its chroma scales with the stone's.
Colour harmonize(const StoneTurn& turn, const Colour& colour, bool reflected = false);
/// @copydoc harmonize(const StoneTurn&, const Colour&, bool)
inline Colour harmonize(const Material& m, const Colour& colour, bool reflected = false) {
    return harmonize(m.stoneTurn, colour, reflected);
}
/// @brief Tilt the normal `n = [nx, ny, nz]` in place by the facet texture (call before lighting).
/// @details Also stores the facet value in `state`, used by the next colour() call.
/// @param kind Part kind 1..5 (anything else: body). @param face Face kind (anything else: front).
/// @param wx,wy World point. @param angle Streak direction in radians. @param level Mip level (mipLevel()).
void facetNormal(const Material& m, MaterialState& state, double n[3], int kind, int face, double wx,
                 double wy, double angle, int level);
/// @brief The colour rule: `out` = [r, g, b] in 0..255 (not rounded).
/// @details The same as finishColour(m, state, colourTerms(m, state, kind, ...), out, v, light, grey).
/// @param v Shading value. @param kind,face,wx,wy,angle,level As for facetNormal().
/// @param ao Ambient occlusion (0.3 = deep cavity ... 1 = open).
/// @param dTop Distance below the top edge of the front face in world units; negative = no drips.
/// @param light Colour of the light at the pixel (luma 1), null = white.
/// @param grey 0..1: how far the colour goes to a neutral grey of its luminance before the light.
void colour(const Material& m, MaterialState& state, Colour& out, double v, int kind, int face, double wx,
            double wy, double angle, int level, double ao = 1, double dTop = -1,
            const Colour* light = nullptr, double grey = 0);
/// @brief What the colour rule takes from the pixel, before the shading value is known: a renderer that
/// lights the rock again (prkos::terrain::paint::Surface) finishes the colour from these.
struct ColourTerms {
    double value{1};      ///< part.value * face.value * the facet value: v' = v * value * detail.
    double detail{1};     ///< The detail texture: (1 + dp * (mottle ...) * 2) * (1 - dp * cracks ...).
    double warmth{};      ///< w, 0..1.
    double stain{};       ///< The stain and the drips, before they fade in the highlights (fadeV).
    double saturation{1}; ///< The saturation factor, with saturation.cavity.
    double cavity{};      ///< cavity.amount * clamp((1 - ao) / 0.7, 0, 1).
};
/// @brief The first half of colour(): everything but the shading value. Consumes the facet value of state.
ColourTerms colourTerms(const Material& m, MaterialState& state, int kind, int face, double wx, double wy,
                        double angle, int level, double ao = 1, double dTop = -1);
/// @brief The second half of colour(): the colour at shading value `v` (also sets state.v = v').
void finishColour(const Material& m, MaterialState& state, const ColourTerms& terms, Colour& out, double v,
                  const Colour* light = nullptr, double grey = 0);
} // namespace prkos::terrain::paint
