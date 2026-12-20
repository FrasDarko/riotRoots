/// @file
/// @brief The material buildings are cast from: a matt ceramic composite with pigment of several colours in
/// its mass, and a hard skin of large shallow cells, cracked along their borders and finely crackled in
/// places.
/// @details The large patches of colour are one field in space, sampled where a surface finally lies
/// (materialPosition()): never by which wall, floor or element it belongs to, nor by how it is turned or
/// seen. Whatever is cast together therefore shows one pattern running over every corner, cove and joint,
/// and nothing has to be matched by hand.
///
/// The frame is the level's: x right, y down, z back from the gameplay plane, all in metres. Lengthening a
/// platform, moving a wall or adding a room changes the pattern nowhere else, and neither does the order in
/// which the rock and the buildings were drawn. A whole building that is moved goes through the pattern.
///
/// The skin's relief is a height over that surface, a field in the same space with patterns of its own: its
/// borders need not follow the colours'. It is never in the geometry: only its slope is used, to tilt the
/// normal the light takes.
///
/// pigmentShares() and reliefAt() define the two patterns. A renderer draws them per pixel with the same
/// arithmetic (buildingMaterial.glsl and buildingSkin.frag in prkosEngine/render/shaders, which take every
/// number from here) and a test holds them together.
///
/// @code
///   prkos::buildings::Material material;                                     // cream and sage
///   material.palette = *prkos::buildings::paletteIndex("ivory-blue");
///   const auto p = prkos::buildings::materialPosition(mesh, mesh.vertices[0]);
///   const auto shares = prkos::buildings::pigmentShares(material, p);        // of the four pigments, sum 1
///   const auto& sage = prkos::buildings::palettes[0].colours[1];             // sRGB, 0..255
///   const float heightM = prkos::buildings::reliefAt(material, p).height;    // -.003 inside a cell
/// @endcode
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace prkos::buildings {
/// @brief What a colour of a palette is for, and about how much of the mass has it.
enum class Pigment : std::uint8_t {
    Dominant,  ///< The ground the others lie in, 55 %.
    Secondary, ///< Its large counterpart, 25 %.
    Accent,    ///< 15 %.
    Rare       ///< Small patches of the second accent over all the others, 5 %.
};
inline constexpr std::size_t pigmentCount = 4;
/// @brief Colours that go together, as sRGB values 0..255, by Pigment.
struct Palette {
    std::string_view id;   ///< Its name in level files.
    std::string_view name; ///< Its name in the editor.
    std::array<std::array<std::uint8_t, 3>, pigmentCount> colours;
};
/// The palettes a level chooses from.
inline constexpr std::array<Palette, 5> palettes{{
    {"cream-sage",
     "Cream and sage",
     {{{0xD9, 0xC6, 0xA7}, {0x87, 0x9A, 0x8D}, {0xBE, 0x78, 0x5E}, {0xD1, 0xA2, 0x4D}}}},
    {"ivory-blue",
     "Ivory and blue",
     {{{0xDE, 0xD7, 0xC2}, {0x78, 0x99, 0xA4}, {0xD2, 0xA8, 0x5C}, {0x9A, 0x63, 0x5B}}}},
    {"sand-olive",
     "Sand and olive",
     {{{0xD5, 0xBD, 0x94}, {0x8F, 0x97, 0x72}, {0xB8, 0x6F, 0x59}, {0x62, 0x7F, 0x87}}}},
    {"rose-petrol",
     "Pale rose and petrol",
     {{{0xD9, 0xC1, 0xB5}, {0x72, 0x93, 0x92}, {0xBD, 0x99, 0x5A}, {0x93, 0x6D, 0x7F}}}},
    {"clay-indigo",
     "Light clay and indigo",
     {{{0xDD, 0xD0, 0xAC}, {0x84, 0x94, 0xA8}, {0xC4, 0x83, 0x65}, {0x75, 0x7C, 0x68}}}},
}};
/// @return The index into `palettes` of the palette with this Palette::id, or nothing.
std::optional<std::uint32_t> paletteIndex(std::string_view id);

/// @brief What a level's buildings are made of. One for all of them: structures that touch must never show
/// where one ends and another begins.
struct Material {
    std::uint32_t palette{}; ///< Into `palettes`.
    std::uint32_t seed{};    ///< Which pattern: where the patches lie.
    double patchM = 2.8;     ///< About how far apart patches of one colour lie, metres (1 to 8).
    double strength = 1;     ///< How far the other colours stand off the dominant one, 0 to 1.
    double relief = 1;       ///< Times the height of all of the surface's relief, 0 to 2.
    double wear = .5;        ///< How much of the surface is chipped and scratched, 0 (none) to 1.
    double cellM = .85;      ///< About how far apart the centres of the skin's cells lie, metres (.6 to 1.2).
    double cellReliefM = .003;    ///< How far a cell's inside lies below its border, metres, 0 to .006.
    double crackleM = .13;        ///< The same as `cellM` of the fine crackle's meshes, metres (.08 to .2).
    double crackleStrength = 1;   ///< Times the depth of all cracks, 0 (none) to 2.
    double crackleCoverage = .35; ///< The share of space whose glaze is crackled, 0 to 1. Outside it the
                                  ///< cells' borders keep a quarter of their cracks' depth.
    /// @return Whether every value is inside its range.
    bool valid() const;
    bool operator==(const Material&) const = default;
};

/// @brief The numbers of the pigment field, for pigmentShares() and the shader alike.
/// @details With n a smooth noise, p the position and q = (p + warp) / Material::patchM:
/// field = patches n(q) + detail n(2 q) + rim n(p / rimM). Where it is lowest the secondary pigment lies,
/// where it is highest the accent: the dominant one lies between them, so neither rings the other. The rare
/// pigment has a field of its own, rareScale times finer.
struct PigmentField {
    double warpM = .35;      ///< The position is displaced by this much along each axis at most, metres.
    double warpScaleM = 1.4; ///< The size of that displacement's waves, metres.
    double rimM = .35;       ///< The size of the irregularities along a patch's edge, metres.
    double patches = .72, detail = .20, rim = .08; ///< What each scale adds to the field.
    double rareScale = 1.6;
    /// The secondary pigment lies below `secondaryBelow`, the accent above `accentAbove` and the rare one
    /// above `rareAbove` in its own field: the quantiles of the fields over space that give the shares
    /// Pigment names (held by a test).
    double secondaryBelow = -.0926, accentAbove = .1467, rareAbove = .3168;
    /// Half the width of the edge between two pigments, as a step of the field: 2 to 10 cm on a surface.
    double edge = .005;
};
inline constexpr PigmentField pigmentField{};

/// @return How much of each Pigment the material has at a place in the level's frame, 0..1 and 1 together.
/// Pure and smooth; about 0.2 microseconds.
std::array<float, pigmentCount> pigmentShares(const Material& material, const std::array<float, 3>& p);
/// @return The two fields behind it, before the thresholds: the large patches' and the rare pigment's. For
/// choosing the thresholds of PigmentField.
std::array<float, 2> pigmentFields(const Material& material, const std::array<float, 3>& p);

/// @brief A network of borders between irregular cells in space, for reliefAt() and the shader alike.
/// @details The cells are those of points strewn one to each cube of a lattice (Voronoi cells), sought at the
/// place displaced by a smooth noise, which bends their borders. Sizes are shares of the distance between the
/// points, so that cells of another size have the same shape.
struct CellNetwork {
    double warp;        ///< The place is displaced by this much along each axis at most.
    double warpScale;   ///< The size of that displacement's waves.
    double reach;       ///< How far from a border the distance to it is worked out at most.
    std::uint32_t seed; ///< Which points: added to the seed of the material's noises.
};
/// @brief The numbers of the skin's relief, for reliefAt() and the shader alike.
/// @details With d the distance to the nearest border of a large cell, e the same of the fine crackle, M how
/// crackled the glaze is there (0 to 1) and groove(d, w) = 1 - smoothstep(0, w, d), the height is
/// -Material::cellReliefM smoothstep(0, rise, d) - (restCracks + (1 - restCracks) M) crackDepthM
/// groove(d, crackM) - M fineCrackDepthM groove(e, fineCrack): a cell's inside is wide and all but flat, its
/// border a fine line, and the crackle comes and goes in zones and crosses the large borders.
struct ReliefField {
    CellNetwork cells{.15 / .85, .90 / .85, .30, 301}, crackle{.018 / .13, .18 / .13, .25, 907};
    double rise = .21;               ///< How far from its border a cell has sunk, of Material::cellM.
    double crackM = .015;            ///< Half the width of the cracks along the cells' borders, metres.
    double crackDepthM = .001;       ///< ... and their depth at a strength of 1.
    double fineCrack = .007 / .13;   ///< The same of the fine crackle, of Material::crackleM ...
    double fineCrackMostM = .01;     ///< ... but never wider than this, metres.
    double fineCrackDepthM = .00045; ///< Metres.
    double restCracks = .25;         ///< What the large cracks keep of their depth where M is 0.
    double zoneM = 2.3;              ///< The size of the crackled zones, metres.
    double zoneEdge = .08;           ///< Half the width of their edges, as a step of the zones' field.
    std::uint32_t zoneSeed = 1301;   ///< As CellNetwork::seed.
    double steepest = .268;          ///< The slope this relief is held to along a surface: tan 15 degrees.
    double finestM = .001;           ///< Slopes are taken over this much at least, metres.
    /// A network goes as a pixel grows from the first to the second share of a cell.
    double fadeFrom = .25, fadeTo = .5;
};
inline constexpr ReliefField reliefField{};

/// @brief What reliefField comes to for one material, in metres.
struct ReliefSizes {
    struct Network {
        double cellM, warpM, warpScaleM, reachM;
    } cells, crackle;
    double riseM, fineCrackM;
    double zonesAbove; ///< zoneThreshold() of its coverage.
};
ReliefSizes reliefSizes(const Material& material);
/// @return Where the zones' field (0 to 1) crosses from a whole glaze to a crackled one, so that `coverage`
/// of space is crackled: a fixed table over the field's distribution, the same for every level (held by a
/// test). At 0 nothing is crackled and at 1 everything.
double zoneThreshold(double coverage);

/// The frames and the ribs of windows are the same material without its pigments, its wear and its skin: the
/// dominant colour alone, with this share of the fine surface's relief.
inline constexpr double cleanRelief = .28;

/// @brief What one pixel covers of a surface: how its place changes to the next pixel across and down,
/// metres.
struct PixelOnSurface {
    std::array<float, 3> across{}, down{};
};
/// @brief The skin's relief at a place.
struct Relief {
    float height{};               ///< Above the plain surface, metres: 0 or less.
    std::array<float, 3> slope{}; ///< The gradient of the height in the level's frame, metres per metre.
};
/// @return The skin's relief at a place in the level's frame. Pure. The displacement and the zones are in the
/// slope. Material::relief and ReliefField::steepest are left to the caller: they act along the surface.
/// @param pixel The slope is the mean over this much, across the border it belongs to, so a crack narrower
/// than a pixel grows faint instead of flickering, and a network too fine for the pixels goes. Nothing (the
/// default) for the relief itself. About 2 microseconds.
Relief reliefAt(const Material& material, const std::array<float, 3>& p, const PixelOnSurface& pixel = {});
/// @return How crackled the glaze is at a place, 0 to 1: the zones of ReliefField.
float crackledAt(const Material& material, const std::array<float, 3>& p);
} // namespace prkos::buildings
