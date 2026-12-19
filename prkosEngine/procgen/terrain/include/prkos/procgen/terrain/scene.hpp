/// @file
/// @brief Layer 4 of the terrain generator: the render-independent 2.5D scene.
/// @details Port of `src/scene.js` of the reference (`Rock.scene`). Converts the parts of a terrain
/// description into a flat, depth-sorted list of prisms plus the projection and the light. Pure
/// data: a renderer only has to draw these prisms in order and shade them (ARCHITECTURE.md of the
/// reference, sections 5 and 6, has the exact drawing and shading rules).
///
/// A prism: front polygon(s) at depth z, extruded backwards by `depth` along the projection
/// (px, -py) per unit of depth. Drawing one prism = back face, then its floors, then the WALLS of
/// every edge whose outward normal points along the extrusion (those are the visible top faces and
/// tunnel floors), then the front face. Prisms are drawn from far to near (painter's algorithm).
///
/// Nothing in the scene depends on what an application draws behind the rock (that may be any
/// colour, several colours, and change while playing): the light colours are settings of the light
/// (SKY), the holes are shaded like any other rock (HOLE_DEPTH: opaque tunnels, no light of their
/// own), and the optional haze inside the tunnels is transparency.
///
/// The light colours (bounce, sky, holeDepth) are those for the reference stone: with a material
/// the renderer turns them to the material's stone.
///
/// A Scene owns all its data (rings are copied out of the description), so it stays valid when the
/// description changes and can be handed to another thread.
///
/// @code
///   using namespace prkos::terrain;
///   Description terrain = fromJson(text);
///   scene::Options options;                    // every option starts at the reference's default
///   options.lightAngle = 40;                   // degrees from the vertical, + = light from the left
///   scene::Scene s = scene::build(terrain, options);
///
///   for (const scene::Prism& p : s.prisms) {   // far -> near: draw in this order
///       // back face:  p.back, moved by (s.proj.px * p.depth, -s.proj.py * p.depth)
///       // floors:     p.floors[k].rings at p.floors[k].depth (deepest first)
///       // walls:      p.walls[k].ring extruded from depth `from` to depth `to`
///       // front face: p.front (even-odd), normal p.normal, rounded by p.relief
///   }
/// @endcode
#pragma once
#include "prkos/procgen/terrain/description.hpp"
#include "prkos/procgen/terrain/palette.hpp"
#include "prkos/procgen/terrain/visualField.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <vector>

namespace prkos::terrain::scene {
/// @brief A light colour `[r, g, b]` with luma 1: it tints, it does not brighten.
using Colour = std::array<double, 3>;
/// @brief `[xa, ka, xb, kb]`: the shear of a prism (see Prism::shear).
using Shear = std::array<double, 4>;

// ---------------------------------------------------------------- constant tables
/// @brief The kinds of prisms: small integers, also written into the renderer's G-buffer (kind * 40).
/// DEEP is the rock behind the back wall of a cave (DEEP_WALL), painted in the back wall's material.
struct Kinds {
    int RECESS = 1, BODY = 2, CAP = 3, CAP_LOW = 4, TALUS = 5, DEEP = 6;
};
inline constexpr Kinds KIND{};

/// @brief A table with one value per plate kind, readable by member (`TONE.cap`) and by kind
/// (`TONE[plate.kind]`).
template <typename T> struct PerPlateKind {
    T cap, capLow, capRaised, talus, bodyPlate, ground;
    constexpr T operator[](PlateKind kind) const {
        switch (kind) {
        case PlateKind::Cap:
            return cap;
        case PlateKind::CapLow:
            return capLow;
        case PlateKind::CapRaised:
            return capRaised;
        case PlateKind::Talus:
            return talus;
        case PlateKind::BodyPlate:
            return bodyPlate;
        case PlateKind::Ground:
            return ground;
        }
        return cap;
    }
};
/// @brief The prism kind of every plate kind.
/// @details The body plates are drawn as the body: its material, its volume and its shingles (flakes
/// of the same rock; drawn as lower beds, flat and in the plates' lighter material, they lifted the
/// body's dark masses: contrast at 32 px below the reference band, median luminance above it). The
/// ground strip is drawn as the talus.
inline constexpr PerPlateKind<int> PLATE_KIND{.cap = KIND.CAP,
                                              .capLow = KIND.CAP_LOW,
                                              .capRaised = KIND.CAP,
                                              .talus = KIND.TALUS,
                                              .bodyPlate = KIND.BODY,
                                              .ground = KIND.TALUS};
/// @brief TONE (painted look): every plate has its own value.
/// @details On all its faces the renderer moves the material's colour by tone x its luminance in
/// every channel (the chroma stays), tone uniform in +- TONE[plate kind] from a hash of the plate (its
/// first vertex and kind: a plate keeps its tone when others change). The painting's slabs differ in
/// value from slab to slab, its top faces too; ours were alike, the ground strip one even band
/// (contrast at 32 px under the band, flat share over it). A tilted normal changes only the front
/// faces and only under the light; this is the material's value, in light and in shade. 1.5 x the
/// first values (0.1 ...): the difference reads without looking patchy.
inline constexpr PerPlateKind<double> TONE{
    .cap = 0.15, .capLow = 0.12, .capRaised = 0.15, .talus = 0.15, .bodyPlate = 0.09, .ground = 0.18};

/// @brief One scale of the volume of the rounded masses: a Gaussian blur and its weight.
struct VolumeScale {
    double sigma;     ///< Standard deviation of the Gaussian, world units.
    double amplitude; ///< Height the blurred mask of the mass is multiplied by, world units.
};
/// @brief The volume of the rounded masses (renderer step 2b).
/// @details The height of a mass is the sum of its mask blurred by a Gaussian of every sigma times
/// the amplitude (small: the struts are rounded like tubes, large: the masses bulge). In the painted
/// reference the masses turn away from the light over a wide band near their outline (a cove's flank
/// goes into shadow) while the struts are not tubes: `[[8, 10], [24, 22]]` before.
inline constexpr std::array<VolumeScale, 2> VOLUME{{{8, 4}, {40, 50}}};

/// @brief The plates of the rounded masses (renderer step 2c).
/// @details Overlapping plates along the ribs on the front faces of the kinds with a volume (the
/// body, the recess), so that the body and the back wall share the style of separate cap plates.
struct Shingles {
    std::array<double, 2> size; ///< `[along, across]` the ribs, world units.
    double turn; ///< The plates' direction as a share of the rib angle (1 = along the ribs, 0 = horizontal).
    double jitter; ///< Seed jitter (share of a cell).
    double tilt;   ///< Height gradient of a plate across the ribs (> 0: its lower edge stands above the next
                   ///< plate).
    double tiltJitter; ///< +- of the tilt per plate.
    double twist;  ///< +- height gradient along the ribs per plate (neighbours catch the light differently).
    double offset; ///< +- height offset per plate.
    double step;   ///< Largest height step that counts.
    double bevel;  ///< Width of the rounded raised edge.
    double seam;   ///< Width of the foot of a higher neighbour.
    double seamDark; ///< Darkening of that foot.
    double shade;    ///< Strength of the strip a higher plate shades.
    double value;    ///< +- value per plate.
    /// The material's streaks run at matTurn x the rib angle; empty = along the plates (`turn`).
    std::optional<double> matTurn;
};
/// @brief The shingles without ribs (layout parameter `ribStyle` 0 or `ribGaps` 0).
inline constexpr Shingles SHINGLES{.size = {80, 26},
                                   .turn = 0.4,
                                   .jitter = 0.85,
                                   .tilt = 0.2,
                                   .tiltJitter = 0.15,
                                   .twist = 0.25,
                                   .offset = 2.5,
                                   .step = 3,
                                   .bevel = 1.4,
                                   .seam = 1.2,
                                   .seamDark = 0.3,
                                   .shade = 0.5,
                                   .value = 0.1,
                                   .matTurn = std::nullopt};
/// @brief The shingles with the ribs (layout parameter `ribStyle` >= 1, the default).
/// @details With the ribs the plates are a RANDOM VORONOI pattern and a quiet one: seeds jittered
/// across their whole cells (regular courses along the ribs, jitter 0.35 at 80 x 26, read as a
/// striped pattern).
///
/// Since the painted reference: long flakes along the flow (110 x 32 at 0.6 x the rib angle, about
/// -30 degrees), each raised at its LOWER edge (tilt 0.25): a dark crack under it and the strip it
/// shades, the lines running mostly along the flow (few cross lines), the slate-like flakes of the
/// painted reference. The soft facets before (70 x 45, tilt -0.06, no seams) left the body a smooth
/// mass; isotropic cells with seams (50 x 26) read as a net of lines.
///
/// Step 3 of the painted look: the painting's body reads as chiselled PLANES of different value
/// (lit faces next to shaded ones), not as lines: value 0.1 -> 0.2, twist 0.05 -> 0.15 and
/// tiltJitter 0.1 -> 0.2 (each flake catches the light differently), seamDark 0.3 -> 0.15 (a softer
/// crack under each flake). The material's streaks keep matTurn x the rib angle (along the ribs
/// they put the edge directions out of the reference band).
///
/// The reference lays this table over SHINGLES member by member; it names every member, so the
/// result is this table.
inline constexpr Shingles SHINGLES_RIBS{.size = {110, 32},
                                        .turn = 0.6,
                                        .jitter = 0.85,
                                        .tilt = 0.25,
                                        .tiltJitter = 0.2,
                                        .twist = 0.15,
                                        .offset = 0.5,
                                        .step = 3,
                                        .bevel = 2,
                                        .seam = 1,
                                        .seamDark = 0.15,
                                        .shade = 0.4,
                                        .value = 0.2,
                                        .matTurn = 0.4};

/// @brief Light reflected from the ground (renderer step 6).
/// @details From below (it lights the faces whose normal points down: the lower flanks of the rounded
/// struts and lips, the undersides of overhangs), without shadows, scaled by the ambient occlusion, in
/// a strongly warm colour (it tints the material's colour by its share of the light). The undersides
/// in the references are dark but warm orange, not the dull brown of the ambient light alone.
struct Bounce {
    double amount; ///< Strength of the reflected light.
    Colour colour; ///< Its colour for the reference stone (luma 1).
};
/// @brief A weak light in a strong colour: an amount of 0.3 lifted the undersides so much that the
/// value masses of the formation flattened out; 0.05 keeps them and still warms the undersides.
inline constexpr Bounce BOUNCE{0.05, {1.73, 0.77, 0.29}};

/// @brief HOLE DEPTH (renderer step 2d): how the front face turns into every hole of a rounded mass.
/// @details The front face around a hole turns into it like the inner wall of a funnel, so a hole
/// reads as a tunnel through the rock and not as a cut through a sheet. Shading only: within
/// `width` x the hole's inradius (2 x area / perimeter, clamped to [min, max] world units) of the
/// hole's outline the normal tilts towards the hole and the ambient occlusion drops: the funnel's upper
/// side faces down and goes dark, its lower side faces up into the light. The width scales with the
/// hole, the slope does not (every hole is the same shape of tunnel).
///
/// With u = 1 at the wall ... 0 beyond the funnel and t = distance / funnel width:
struct HoleDepth {
    double width; ///< Width of the funnel as a share of the hole's inradius.
    double min;   ///< Smallest funnel width, world units.
    double max;   ///< Largest funnel width, world units.
    double slope; ///< Tilt of the normal towards the hole at the outline.
    double dark;  ///< Drop of the ambient occlusion: `dark * u^2` (the inner wall gets less of the sky).
    double
        lip; ///< Outer share of the width over which the face turns into the wall (0 = a parabolic funnel).
    double shade; ///< The tunnel's own shadow on the wall: direct light x `(1 - shade * u^2)`.
    double sky;   ///< Sky light on the wall, in `colour`: `sky * u^2 * (1 - up + up * max(0, -n.y))`.
    double up;    ///< How much that light (and `cool`) is limited to wall faces that look up.
    /// Colour of the light of the holes; empty = the sky's colour. scene::build always fills it in.
    std::optional<Colour> colour;
    double ambient; ///< How much of the sky light (ambient share and rim) the wall loses: x `(1 - ambient *
                    ///< u^2)`.
    double cool;    ///< How far the light colour of the inner wall turns to `colour`.
    double grey;    ///< How far the wall's material goes to a neutral grey of the same luminance.
    double haze; ///< Inside a hole the walls / floors / back faces fade to transparent by haze x the depth.
};
/// @brief NORMAL HOLES: a hole is shaded like any other rock, independent of the background.
/// @details Only the funnel's geometry (slope, lip) and its occlusion (`dark`), the tunnel's own
/// shadow on the wall (`shade`) and no sky light on the wall (`ambient` 1: the wall sees the rock, not
/// the sky). No light of its own colour (`sky`, `cool`, `grey` 0) and opaque tunnels (`haze` 0): the
/// tunnel walls are rock, lit and shadowed like the rest, the background shows only through the
/// opening itself. `dark` 0.4 and `shade` 0.3: at 0.6 / 1 every hole had a black outline; with `shade`
/// 0 the lit lower wall went grey-green. The painted options stay available (sky, cool, grey, colour,
/// haze): there the face stays flat up to a crisp lip and then turns into a steep inner wall, warm and
/// dark under the upper lip, a blue-grey haze where the wall faces up.
inline constexpr HoleDepth HOLE_DEPTH{.width = 0.5,
                                      .min = 3,
                                      .max = 14,
                                      .slope = 2.2,
                                      .dark = 0.4,
                                      .lip = 0.4,
                                      .shade = 0.3,
                                      .sky = 0,
                                      .up = 1,
                                      .colour = std::nullopt,
                                      .ambient = 1,
                                      .cool = 0,
                                      .grey = 0,
                                      .haze = 0};

/// @brief SKY (renderer step 4): the light of the sky, a setting of the light like its angle.
/// @details NOT taken from what an application draws behind the rock (the background will be
/// multicoloured and change while playing). Warm light, cool shadows.
struct Sky {
    Colour colour; ///< Colour of the sky light (luma 1), for the reference stone.
    double amount; ///< Share of the ambient light that has the sky's colour (the rest is neutral).
    /// Strength of the sky light on faces turned away from the light near the silhouette:
    /// `rim * AO * max(0, -(n.l) in the picture plane) * (1 - n.z)^rimPower`, added in the sky's colour.
    double rim;
    double rimPower; ///< Exponent of that rim.
};
/// @brief The default is the tint of the teal sky of the painted reference (#143033: its colour / its
/// luma, the deviation from grey scaled to at most 0.6).
inline constexpr Sky SKY{{0.5, 1.2, 1.28}, 0.5, 0.6, 2};

/// @brief TOON (renderer step 4): the direct light n.l in soft value steps.
/// @details Planes facing the light, half turned and turned away read as separate values, as in the
/// painted reference.
struct Toon {
    double steps; ///< Number of levels; 0 = smooth.
    double soft;  ///< Width of a transition as a share of a level.
};
inline constexpr Toon TOON{3, 0.5};

// ---------------------------------------------------------------- helper functions
/// @brief Light direction from an angle.
/// @param deg Angle of the light from the vertical in degrees, + = from the left.
/// @param lz How much the light comes from the viewer's side (0 = grazing, 1 = head-on).
/// @return `[lx, ly, lz]`, a unit vector TOWARDS the light.
std::array<double, 3> lightFromAngle(double deg, double lz = 0.37);

/// @brief x offset of the back outline of a sheared prism at x (see Prism::shear).
/// @return `k(x) = ka + (kb - ka) * clamp((x - xa) / (xb - xa), 0, 1)` for `sh = [xa, ka, xb, kb]`.
double shearAt(const Shear& sh, double x);

// ---------------------------------------------------------------- the scene
/// @brief A side surface of a prism: a ring extruded from one depth to another.
struct Wall {
    Ring ring; ///< The outline; the solid lies to its right, so the outward normal of an edge is (dy, -dx).
    double from{}; ///< Depth where the wall starts, relative to the prism's z.
    double to{};   ///< Depth where it ends, relative to the prism's z; `to > from`.
};

/// @brief A face parallel to the front inside a hole: the bottom of a blind hole or a terrace of a
/// stepped hole.
struct Floor {
    /// One ring = the bottom of a blind hole; two rings = a terrace between a step and the next one
    /// (even-odd). The renderer rounds terraces like front faces; bottoms stay flat.
    Rings rings;
    double depth{}; ///< Depth of the face, relative to the prism's z.
    /// OchreV1 (Hole::cavity): the class of the blind cavity this is the bottom of; empty for the floors of
    /// the Legacy look and for terraces. The painter gives such a floor its own colour (see terrainPaint).
    std::optional<CavityKind> cavity;
};

/// @brief One prism of the scene.
struct Prism {
    int id{};       ///< Index in the order the prisms were created (before sorting): a stable identity.
    int kind{};     ///< One of KIND.
    double z{};     ///< Depth of the front face.
    double depth{}; ///< Thickness: the back face lies at `z + depth`.
    /// The front polygon(s), even-odd fill: the outline rings and the outline of every hole.
    Rings front;
    /// The side surfaces: every ring extruded from depth `from` to depth `to`. The outline and the
    /// hole rings of the front face start at 0, the inner steps of a stepped hole at the depth of the
    /// step around them. Only edges whose outward normal points along the extrusion are visible.
    std::vector<Wall> walls;
    /// The back face, even-odd, to be drawn moved by `(proj.px * depth, -proj.py * depth)`: the outline
    /// rings plus the through holes. Already sheared when the prism has a shear.
    Rings back;
    /// Faces inside holes, drawn at their own depth after the back face, deepest first.
    std::vector<Floor> floors;
    std::array<double, 3> normal{0, 0, 1}; ///< Normal of the front face, nz > 0 towards the viewer.
    double relief{}; ///< Radius (world units) of the rounding of the front face towards its own edges.
    /// `[x0, y0, x1, y1]`: bounds of the front and the back face on screen (for culling).
    std::array<double, 4> bbox{};
    double sortY{}; ///< Draw order among prisms of (almost) the same depth: lower ones (larger y) first.
    double sortZ{}; ///< Depth used for the draw order: z unless the part asks to be drawn elsewhere.
    /// `[xa, ka, xb, kb]` (plates): the walls and the back face are sheared in x. A point of the outline
    /// at x lies at `x + k(x) * d / depth` at depth d, `k(x) = shearAt(shear, x)`.
    std::optional<Shear> shear;
    /// The value of the prism's material (plates, see TONE; empty = 0): on every face of the prism the
    /// renderer adds tone x the luminance of the material's colour to each channel.
    std::optional<double> tone;
};

/// @brief The outline of a rounded mass (renderer step 2b).
/// @details The front faces of the prisms of that kind bulge with the volume.
struct Volume {
    int kind{}; ///< KIND.BODY (the body with its cap) or KIND.RECESS.
    /// Filled with the NONZERO rule: outlines clockwise, holes reversed. The body: its rings less its
    /// tafoni and windows (not the grooves), plus the cap plates (the body does not round off under the
    /// cap, the struts run on into it). The recess: its rings less its through holes.
    Rings rings;
};

/// @brief An opening of a rounded mass with the width of its funnel (renderer step 2d).
/// @details One per hole of kind "hole" of the body and the recess, through or blind; not the grooves.
struct Hole {
    int kind{};     ///< KIND.BODY or KIND.RECESS: the mass the hole is cut into.
    Ring ring;      ///< The outermost ring of the hole (the solid on its right).
    double width{}; ///< Width of its funnel, world units: HoleDepth::width x the hole's inradius, clamped.
    double z{};     ///< Front depth of the part (the tunnel, for its haze).
    double depth{}; ///< Thickness of the part.
    /// OchreV1 (terrain::Hole::cavity): the opening's class and, for a blind cavity, its depth in units;
    /// empty and 0 in the Legacy look.
    std::optional<CavityKind> cavity;
    double cavityDepth{};
};

/// @brief OchreV1: a patch of the body's front face where its old coat has peeled off (terrain::Peel).
/// @details Not a prism: the painter shows it on the front face of the body (the prism of kind BODY at depth
/// `z`) wherever that face is seen.
struct Peel {
    Ring ring;                   ///< The outline, clockwise on screen: the peeled rock on its right.
    std::array<double, 2> lip{}; ///< Unit vector from the patch towards its sharp edge, on screen (y down).
    double z{};                  ///< Depth of the front face it lies on: the body's.
};

/// @brief The rock behind the back wall of a cave (Parts::caves): a prism of the cave's outline, `gap`
/// behind the back wall's back face and `depth` thick, rounded by `relief`. What the openings of the back
/// wall show instead of the background; further from the cave's mouths, it keeps `light` of the cave's
/// light (CaveLight), so that the back wall stands out against it.
struct DeepWall {
    double gap, depth, relief, light;
};
inline constexpr DeepWall DEEP_WALL{24, 36, 8, 0.5};

/// @brief How the light inside the caves is found (CaveLight): rays in the plane of the level from every
/// node of a lattice over the caves, through their mouths and shafts.
struct CaveLightRules {
    double cell;  ///< Spacing of the lattice, world units.
    double reach; ///< A ray that has hit no rock after this many units sees the open sky.
    int skyRays;  ///< Rays over the upper half, from one horizon to the other (more weight upwards).
    int sunRays;  ///< Rays towards the light, spread over `spread` degrees on either side (a soft edge).
    double spread;
    /// The share of the sky light the darkest cave keeps (lamps light the rest): not pitch black.
    double keep;
    /// The share of open rays that counts as all of the sky: a point in a cave's mouth sees half of it.
    double open;
    int smooth; ///< Passes of a 3 x 3 mean over the open nodes (the rays leave a fine grain).
};
inline constexpr CaveLightRules CAVE_LIGHT{12, 720, 24, 5, 6, 0.4, 0.5, 2};

/// @brief The light inside the caves (Parts::caves): how much of the sky and of the sun reaches a point
/// of a cave, in the plane of the level (its mouths and shafts let it in; the rock in front of the level,
/// cut away for the view, does not), on a lattice over the caves. 1 everywhere else; a cave of amount a
/// keeps 1 - a of the light it takes away. A renderer dims the ambient light of the faces in the caves
/// by `sky`, and their sunlight by `sun`: the back walls, the rock behind them and the faces seen in the
/// caves' open space (floors and sides), not the front faces of the rock around them.
struct CaveLight {
    double x0{}, y0{}, cell{};      ///< The lattice's first node and spacing, world units.
    int w{}, h{};                   ///< Nodes per row and rows; 0 without caves.
    std::vector<float> sky;         ///< Per node, row by row: the share of the sky light.
    std::vector<float> sun;         ///< Per node: the share of the sunlight.
    std::vector<std::uint8_t> open; ///< Per node: 1 in a cave's open space, 0 elsewhere (also in its rock).
    /// @brief The light at a point.
    struct Sample {
        double sky{1}, sun{1};
        bool open{}; ///< The nearest node lies in a cave's open space.
    };
    /// @return The light at a world point: `sky` and `sun` interpolated between the nodes, 1 off the lattice.
    Sample at(double x, double y) const;
};

/// @brief Settings of the look that are not lights.
struct Style {
    double reliefScale{}; ///< Multiplier of the relief height.
    double aoLarge{};     ///< Strength of the large-scale ambient occlusion (value masses).
    double ink{};         ///< Strength of the contact lines where a nearer part occludes a farther one.
    std::vector<VolumeScale> volume;    ///< The volume scales (VOLUME); empty = flat masses.
    std::optional<Shingles> shingles;   ///< The plates of the rounded masses; empty = smooth masses.
    std::optional<HoleDepth> holeDepth; ///< The funnels of the holes; empty = none. Its colour is set.
};

/// @brief What scene::build returns.
struct Scene {
    Projection proj; ///< The projection: a point at depth d is drawn shifted by (px * d, -py * d).
    std::array<double, 3> light{}; ///< Unit vector TOWARDS the light; lz > 0 = from the viewer's side.
    double ambient{};              ///< Strength of the ambient light.
    double diffuse{};              ///< Strength of the direct light.
    double shadow{};               ///< Strength of the cast shadows.
    std::optional<Bounce> bounce;  ///< Warm light reflected from the ground; empty = none.
    std::optional<Toon> toon;      ///< The direct light in soft value steps; empty = smooth.
    std::optional<Sky> sky;        ///< The sky light; empty = neutral ambient light, no rim.
    Style style;
    double zMin{};               ///< Smallest z of all prisms (+infinity without prisms).
    double zMax{};               ///< Largest `z + depth` of all prisms (-infinity without prisms).
    double reliefMax{};          ///< Largest relief of all prisms.
    std::vector<Prism> prisms;   ///< Far -> near: the draw order.
    std::vector<Volume> volumes; ///< The outlines of the rounded masses.
    std::vector<Hole> holes;     ///< The openings of those masses; empty when `style.holeDepth` is.
    World world;                 ///< The world bounds of the description.
    bool toned{};                ///< A prism has a tone: the renderer needs its tone target only then.
    /// Direction of the rib lattice in degrees (the body's `ribAngle`); materials orient their streaks
    /// along it.
    double ribAngle{};
    CaveLight caves; ///< The light inside the caves; empty (w = 0) without caves.
    /// The visual procedure of the rock (visual.hpp): the description's, with the members that only colour
    /// it taken from Options::look. Version 1 (Legacy) needs nothing else; for OchreV1 (version 2) a painter
    /// takes from it the parameters of the pigment, the frame of the level's world and the curves'
    /// identities.
    VisualInfo visual;
    /// OchreV1: the seed of the look's noise, visual::noiseSeed of the description's seed (0 in Legacy).
    std::uint32_t noiseSeed{};
    /// OchreV1: the layers of the rock (visualField.hpp) from the description's curves and identities, for
    /// the pigment that follows them. Empty in the Legacy look.
    visual::Bedding bedding;
    /// OchreV1: the colour the designer set for a role of the palette, by PaletteRole; empty: the preset's
    /// (PALETTES[visual.params.paletteId]).
    std::array<std::optional<Rgb8>, paletteRoleCount> colours{};
    /// OchreV1: the patches of the body where its coat has peeled off (Parts::peels). Empty in Legacy.
    std::vector<Peel> peels;
    /// OchreV1: the walk lines (Walkable::lines), where the visual erosion of the body's front face is 0.
    /// Empty in Legacy.
    std::vector<Polyline> walk;
};

/// @brief Options of scene::build. Every member starts at the reference's default.
/// @details The reference tells an option that was not given from one given as `null`. Here an
/// option carries its default; an empty optional is the reference's `null` ("none"). The reference's
/// shorthand options map to members of the tables:
/// `skyAmount`, `skyRim`, `skyColour` -> `sky->amount`, `sky->rim`, `sky->colour`;
/// `toonSteps`, `toonSoft` -> `toon->steps`, `toon->soft` (`toonSteps: 0` -> `toon.reset()`).
struct Options {
    /// Direction towards the light (any length); when empty it is `lightFromAngle(lightAngle, lightFront)`.
    std::optional<std::array<double, 3>> light;
    double lightAngle{25};   ///< Angle of the light from the vertical in degrees, + = from the left.
    double lightFront{0.37}; ///< How much the light comes from the viewer's side (0 = grazing, 1 = head-on).
    double ambient{0.3};
    double diffuse{0.8};
    double shadow{0.85};
    std::optional<Bounce> bounce{BOUNCE};
    std::optional<Toon> toon{TOON};
    std::optional<Sky> sky{SKY};
    // defaults chosen on the corpus against the reference band
    double reliefScale{0.6};
    double aoLarge{1};
    double ink{0.5};
    std::vector<VolumeScale> volume =
        std::vector<VolumeScale>(VOLUME.begin(), VOLUME.end()); ///< Empty = flat.
    /// The plates of the rounded masses. Not set (the default): SHINGLES when the terrain's layout
    /// parameter `capPlates` is 1 or missing, SHINGLES_RIBS for the clean ribs, none otherwise. Set to
    /// an empty optional (`options.shingles.emplace()`): none. Set to a table: that table.
    std::optional<std::optional<Shingles>> shingles;
    /// The funnels of the holes; empty = none (then the scene lists no holes).
    std::optional<HoleDepth> holeDepth{HOLE_DEPTH};
    double tone{1}; ///< Multiplier of TONE (the value of every plate; 0 = all plates alike).
    /// The OchreV1 look's members that only colour the rock (palette, macro, layer, roughness, highlights,
    /// peel, micro): a description keeps only what built it (VisualParamsV2::forBuild), so the level passes
    /// its look here. Empty: their defaults. Ignored in the Legacy look.
    std::optional<VisualParamsV2> look;
    /// The designer's colours of single roles of the palette (Scene::colours). Ignored in the Legacy look.
    std::array<std::optional<Rgb8>, paletteRoleCount> colours{};
};

/// @brief Build the scene of a terrain description.
/// @param terrain The description; its parts become prisms. Nothing of it is referenced afterwards.
/// @param opts Light and look; see Options.
/// A cave (Parts::caves) adds a prism of kind DEEP behind its back wall (DEEP_WALL) and its light
/// (Scene::caves). Without caves the scene is what it was before caves existed.
/// In the OchreV1 look (Description::visual) the scene carries the look, the bedding of the rock, its
/// peeled patches and the walk lines (Scene::visual, bedding, colours, peels, walk); a blind cavity
/// shallower than one unit is not cut, its funnel alone shades it (normal and occlusion), and the floor of
/// every other one names its class (Floor::cavity).
/// The Legacy look gives the scene it always gave.
/// @return The scene with its prisms sorted far -> near. Parts at (almost) the same depth are sorted
/// lower ones first, so an upper plate's overhanging lip is drawn over the top face of the plate
/// below it. The sort key is `round(sortZ / 3)` descending, then `sortY` descending, and stable.
Scene build(const Description& terrain, const Options& opts = {});
} // namespace prkos::terrain::scene
