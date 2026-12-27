/// @file
/// @brief Sparse grass masks, distance field, cached draw ranges and repeatable blade atlas.
/// @code
///   prkos::grass::Patch patch;
///   patch.surface.line = {{0,0},{9,-.3}};
///   patch.bed.strokes.push_back(prkos::grass::stamp(1, {}, 4, .75));
///   patch.rebuild();
/// @endcode
#pragma once
#include "prkos/core/grassEdits.hpp"
#include "prkos/procgen/vegetation/meadow.hpp"
#include <filesystem>
#include <map>
#include <memory>
#include <set>
#include <span>

namespace prkos::grass {
enum Layer { Ground, Short, Edge, Tall, Rosettes, Flowers, Material, Wind };
struct MeadowStyle {
    MeadowRegion defaults;
    double low = .35, high = .85, overlap = .40, curvature = .75, widthVariation = .30;
    double contact = 1;
    std::uint32_t shadow = 0x214b20, sun = 0xe0ef58;
    std::array<bool, 8> enabled{true, true, true, true, true, true, true, true};
    bool operator==(const MeadowStyle&) const = default;
};
/// Profile parameters are independent of stroke history.
struct Style : Brush {
    std::string id = "meadow";
    double height = .79, edgeHeight = .40, edgeWidth = .165, crownPower = .67, heightVariation = .15,
           variationScale = .55;
    std::uint32_t seed = 741;
    int bladesPerRepeat = 154;
    double bladeWidth = .022, lean = .019, leanJitter = .06, repeatLength = 1.22, edgeThinning = .32,
           alphaCutoff = .40;
    /// Relative opening angle, outer tip fall and density of shorter leaves.
    double fanSpread = .88, tipDrop = .89, undergrowth = .90;
    std::uint32_t mossColor = 0x465924, rootColor = 0x1e351b, midColor = 0x6a8737, tipColor = 0xd4d672;
    double baseStrength = .96, tintVariation = .12;
    /// Ground material, shared by every row. The fade is relative to the painted edge width.
    std::uint32_t soilColor = 0xcda569;
    double turfMix = .86, lowGrowth = .96, soilExposure = .085, humus = .70, contactShadow = .46,
           groundFade = .72, edgeBreakup = .85, tileSize = .96, detailContrast = 1.22;
    int accentsPerM = 0;
    double windAmplitude = .052, frequency = .26, wavelength = 1.7;
    std::optional<MeadowStyle> profile;
    bool operator==(const Style&) const = default;
};
Style preset(int index);
/// Another colouring of a bed's blades, over that of its Style, from the root up (Bed::palette). Colours are
/// sRGB, `strength` how much of it replaces the style's colour, `variation` how far a whole clump may be
/// lighter or darker in linear light, and `tipStart` where on the clump's height the tips' colour begins.
struct Palette {
    std::uint32_t root{}, middle{}, tip{};
    double tipStart = .55, strength{}, variation{};
    bool operator==(const Palette&) const = default;
};
/// Read a .palette.json. @throws std::runtime_error naming the file and what is wrong in it.
Palette loadPalette(const std::filesystem::path& file);
/// Shared domains for sliders, import and invalidation. K brush, M mesh, A atlas, U blade or G ground
/// uniform.
struct Parameter {
    const char* key;
    double Style::* field;
    double low, high;
    const char* unit;
    char cost;
    int version = 1;
};
std::span<const Parameter> parameters();
/// Six independent RGBA8 layers, each followed by its own mip chain. The
/// channels are coverage, then premultiplied tone, depth and fold direction.
using Atlas = std::vector<std::uint8_t>;
inline constexpr int atlasWidth = 768, atlasHeight = 512, atlasLayers = 6, atlasLevels = 10;
inline constexpr size_t atlasBytes = [] {
    size_t bytes = 0;
    for (int i = 0; i < atlasLevels; ++i) {
        bytes += (atlasWidth >> i) * (atlasHeight >> i) * 4;
    }
    return bytes * atlasLayers;
}();
Atlas bake(const Style& style);
/// The mean light of what is leaf in the first `layers` layers, 0 to 1: a texel's tone, the darker the deeper
/// in the clump it lies, as grass.frag draws it. A texel's own light over it is the detail without the
/// colour. Reads every texel: once per atlas.
double meanLight(const Atlas& atlas, int layers);
/// Store a validated snapshot including the prepared atlas and content checksum.
void save(const Style& style, const std::filesystem::path& file);
Style load(const std::filesystem::path& file, Atlas* atlas = nullptr);
/// One worker's cache, discarded at the end of one scene load. Recheck each profile's checksum.
using AtlasCache = std::map<std::filesystem::path, std::shared_ptr<const Atlas>>;
Style load(const std::filesystem::path& file, AtlasCache& cache, std::shared_ptr<const Atlas>& output);
/// Capture the stable phase of a brush. All dabs of one stroke share it.
Stroke stamp(std::uint32_t id, Brush brush, double s, double d);
/// World metres, +Y down. Arc is filled at preparation.
struct Knot {
    double x{}, y{}, arc{};
};
struct Sample {
    double x, y, nx, ny;
    bool valid;
};
/// The walk already includes the projection of the character plane. The front and rear
/// are equidistant from it in the final rock plates.
struct Surface {
    std::vector<Knot> line;
    double halfSpan = 1. / 3;
    double front = 0; ///< `Bed::front`, taken over by `Patch::rasterize`.
    void measure();
    double arcAt(double x) const;
    Sample project(double s, double d, double depth) const;
    /// @return How far below the walk a root is drawn, metres. @param u Its depth: 0 the front edge, 1 the
    /// rear.
    double below(double u) const {
        return (halfSpan + (u < .5 ? front : 0)) * (1 - 2 * u);
    }
};
/// Logical pages are 8 x 2 m at both resolutions.
using Key = std::pair<int, int>;
struct Page {
    std::vector<std::uint16_t> bits;
    std::vector<float> distance;
    std::uint64_t revision{};
};
/// Dirty rectangles mark all pages reached by the changed edge, even across depth bands.
struct Mask {
    int resolution = 16;
    std::map<Key, Page> pages;
    std::uint64_t revision{};
    double q() const {
        return 1. / resolution;
    }
    Key key(int x, int y) const {
        return {x / (8 * resolution), y / (2 * resolution)};
    }
    int offset(int x, int y) const {
        return x % (8 * resolution) + (y % (2 * resolution)) * 8 * resolution;
    }
    std::uint16_t bits(int x, int y) const;
    int coverage(int x, int y) const;
    bool occupied(int x, int y) const;
    float distance(int x, int y) const;
    std::uint64_t hash() const;
};
/// Interleaved static shader inputs. Each crown shares one root and two lateral offsets.
/// Plane distance is in metres from the walk. Negative selects moss.
/// Depth is normalised for projection. Negative U selects an accent.
/// Crown U packs twice the texture layer plus the local horizontal coordinate.
struct Vertex {
    float x, y, offsetX, offsetY, s, v, planeDistance, edge, shade, height, u, depth;
    bool operator==(const Vertex&) const = default;
};
struct Mesh {
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
    int spans{}, omitted{}, accents{};
};
/// Shared by the preview, the game and Foundry. One slice per longitudinal page,
/// with intervals stitched across all depth pages before mesh extraction.
struct Slice {
    Mesh base;
    int pitch{}, rows{}, pages{};
    /// RGBA8 coverage, edge, canopy shade and root contact with a one-cell gutter.
    std::vector<std::uint8_t> pixels;
    std::array<std::array<Mesh, 2>, 3> strips;
    double left{}, right{}, top{}, bottom{};
    std::uint64_t revision{};
};
struct Patch {
    Bed bed;
    Style style;
    std::optional<Palette> palette; ///< `Bed::palette`, read. Only colours: no mesh depends on it.
    Surface surface;
    Mask mask, cover;
    bool oneRow = false; ///< Development comparison, never serialized.
    double tallFraction() const;
    double landing(double s) const;
    std::map<int, Slice> slices;
    vegetation::Meadow meadow{};
    double depth(double s) const;
    bool allowed(double s, double d) const;
    /// Full replay, or update only the specified local rectangle and its dependencies.
    void rasterize(const Gap* changed = nullptr);
    void mesh(bool all = true);
    void rebuild() {
        rasterize();
        mesh();
    }
    void append(Stroke stroke);
    int components() const;
    double bare(double start, double end) const;
};
} // namespace prkos::grass
