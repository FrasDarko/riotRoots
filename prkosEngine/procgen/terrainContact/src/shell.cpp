// The traces on the buildings' mesh (shell.hpp).
#include "prkos/procgen/terrainContact/shell.hpp"

#include "region.hpp"

#include <algorithm>
#include <cmath>
#include <tuple>
#include <unordered_map>

namespace prkos::terrainContact {
namespace {
using buildings::Face;
using buildings::MeshVertex;
using terrain::contact::StripMap;

constexpr double drawnM = .06, deepM = .25; ///< The longest edge that carries a trace, as drawn and in space.
/// A face running back is seen from above only: one that looks down never is, and what a joint leaves on one
/// that looks up less than this is drawn less than a centimetre wide.
constexpr double seenUp = .25;
/// Less than this does not change a colour by one step of 255 (ochre::settled): nothing is cut for it.
constexpr int leastMinerals = 24, leastSediment = 8;
constexpr double rimM = .20, anchorM = .18; ///< How far from a joint the inside and a support take any.

/// Cells of space, for "is anything near here": a set, never walked through.
class Cells {
public:
    explicit Cells(double size) : sizeM(size) {}
    std::int64_t key(double x, double y, double z) const {
        const auto k = [&](double v) { return std::int64_t(std::floor(v / sizeM)) + (1 << 20); };
        return (k(x) << 42) | (k(y) << 21) | k(z);
    }
    /// The middle of the cell a coordinate lies in.
    double middle(double v) const {
        return (std::floor(v / sizeM) + .5) * sizeM;
    }
    /// Let `value` be found from every point within `reach` of a point.
    void add(double x, double y, double z, double reach, std::uint32_t value) {
        const int n = int(std::ceil(2 * reach / sizeM));
        const double step = 2 * reach / n;
        for (int c = 0; c <= n; ++c) {
            for (int b = 0; b <= n; ++b) {
                for (int a = 0; a <= n; ++a) {
                    auto& in = cells[key(x - reach + a * step, y - reach + b * step, z - reach + c * step)];
                    if (in.empty() || in.back() != value) {
                        in.push_back(value);
                    }
                }
            }
        }
    }
    std::span<const std::uint32_t> at(double x, double y, double z) const {
        const auto found = cells.find(key(x, y, z));
        return found == cells.end() ? std::span<const std::uint32_t>{} : std::span(found->second);
    }
    bool empty() const {
        return cells.empty();
    }

private:
    double sizeM;
    std::unordered_map<std::int64_t, std::vector<std::uint32_t>> cells;
};

struct Corner {
    float x{}, y{}, depth{};
    std::array<float, 3> weights{};
};

class Refiner {
public:
    Refiner(const buildings::Mesh& m, const TerrainContact& contact) : mesh(m), traces(contact) {
        for (const auto& block : contact.shell) {
            for (const auto& strip : block->strips) {
                const auto id = std::uint32_t(strips.size());
                strips.push_back(&strip);
                edges.emplace_back(strip);
                std::int64_t last = -1; // texels side by side mostly lie in the same half cell
                for (size_t k = 0; k < strip.masks.size(); ++k) {
                    if (strip.masks[k].minerals < leastMinerals && strip.masks[k].sediment < leastSediment) {
                        continue;
                    }
                    const auto& c = strip.columns[k % strip.columns.size()];
                    const double row =
                        (strip.firstRow + double(k / strip.columns.size()) + .5) * terrain::contact::texelM;
                    if (row >= 0 && c.normalY > -seenUp) {
                        continue;
                    }
                    const double in = std::min(0., row);
                    const double x = c.x + c.normalX * in, y = c.y + c.normalY * in, z = std::max(0., row);
                    if (const auto half = halves.key(x, y, z); half != last) {
                        last = half;
                        settled.add(halves.middle(x), halves.middle(y), halves.middle(z), cellM * .75, id);
                    }
                }
            }
        }
        for (size_t k = 0; k < contact.pieces.size(); ++k) {
            const auto& p = contact.pieces[k];
            if (p.amounts.minerals > 0 && (p.joint == Joint::Portal || p.joint == Joint::Anchor)) {
                const WorldPoint at = (p.a + p.b) * .5;
                (p.joint == Joint::Portal ? rims : anchors)
                    .add(at.x, at.y, p.depthM, p.joint == Joint::Portal ? rimM : anchorM, std::uint32_t(k));
            }
        }
    }

    std::vector<ShellVertex> run() {
        out.reserve(mesh.vertices.size());
        for (size_t t = 0; t + 2 < mesh.vertices.size(); t += 3) {
            triangle = std::uint32_t(t);
            std::array<Corner, 3> corners;
            for (size_t k = 0; k < 3; ++k) {
                const auto& v = mesh.vertices[t + k];
                corners[k] = {v.x, v.y, v.depth, {}};
                corners[k].weights[k] = 1;
            }
            if (mesh.vertices[t].stuff != buildings::Stuff::Cast) { // nothing settles on a lamp
                for (const auto& c : corners) {
                    out.push_back({c.x, c.y, c.depth, triangle, c.weights, 0, 0});
                }
                continue;
            }
            cut(corners, 0);
        }
        return std::move(out);
    }

private:
    static constexpr double cellM = .10;

    /// The level's y of a drawn point.
    double levelY(double y, double depth) const {
        return y + mesh.rise * depth - walkFrontM;
    }
    const Cells& cellsOf(Face face) const {
        return face == Face::Support ? anchors : face == Face::Inner || face == Face::Rear ? rims : settled;
    }
    /// Whether an edge must be cut: long, with something near it. The same for both triangles at it: it
    /// looks at nothing but the two points, in one order.
    double cutLength(Corner a, Corner b) const {
        if (std::tie(b.x, b.y, b.depth) < std::tie(a.x, a.y, a.depth)) {
            std::swap(a, b);
        }
        const double dx = double(b.x) - a.x, dy = double(b.y) - a.y, dz = double(b.depth) - a.depth;
        const double ay = levelY(a.y, a.depth), by = levelY(b.y, b.depth);
        const double drawn = std::hypot(dx, dy), deep = std::hypot(dx, by - ay, dz);
        if (drawn <= drawnM && deep <= deepM) {
            return 0;
        }
        const int n = int(std::ceil(deep / (cellM * .8)));
        for (int k = 0; k <= n; ++k) {
            const double t = double(k) / n;
            const double x = a.x + dx * t, y = ay + (by - ay) * t, z = a.depth + dz * t;
            if (!settled.at(x, y, z).empty() || !rims.at(x, y, z).empty() || !anchors.at(x, y, z).empty()) {
                return std::max(drawn / drawnM, deep / deepM);
            }
        }
        return 0;
    }
    void cut(const std::array<Corner, 3>& c, int depth) {
        size_t longest = 3;
        double most = 0;
        for (size_t k = 0; k < 3 && depth < 24; ++k) {
            if (const double l = cutLength(c[k], c[(k + 1) % 3]); l > most) {
                most = l;
                longest = k;
            }
        }
        if (longest == 3) {
            for (const auto& corner : c) {
                out.push_back(vertex(corner));
            }
            return;
        }
        const Corner &a = c[longest], &b = c[(longest + 1) % 3], &d = c[(longest + 2) % 3];
        Corner middle{(a.x + b.x) / 2, (a.y + b.y) / 2, (a.depth + b.depth) / 2, {}};
        for (size_t k = 0; k < 3; ++k) {
            middle.weights[k] = (a.weights[k] + b.weights[k]) / 2;
        }
        cut({a, middle, d}, depth + 1);
        cut({middle, b, d}, depth + 1);
    }
    ShellVertex vertex(const Corner& c) const {
        ShellVertex v{c.x, c.y, c.depth, triangle, c.weights, 0, 0};
        const MeshVertex* corners = &mesh.vertices[triangle];
        const Face face = corners->face;
        const double x = c.x, y = levelY(c.y, c.depth), z = c.depth;
        const auto near = cellsOf(face).at(x, y, z);
        if (near.empty()) {
            return v;
        }
        if (face == Face::Inner || face == Face::Rear || face == Face::Support) {
            const bool support = face == Face::Support;
            const double reach = support ? anchorM : rimM;
            // A rim has less than the joint outside it.
            const double share =
                support ? 1 : weightsOf(Joint::Threshold).minerals / weightsOf(Joint::Portal).minerals;
            for (const auto k : near) {
                const auto& p = traces.pieces[k];
                const WorldPoint at = (p.a + p.b) * .5;
                const double d = std::hypot(at.x - x, at.y - y, p.depthM - z);
                v.minerals = std::max(v.minerals, float(p.amounts.minerals * share * band(d, reach)));
            }
            return v;
        }
        std::array<double, 2> normal{};
        for (size_t k = 0; k < 3; ++k) {
            normal[0] += double(corners[k].normal[0]) * c.weights[k];
            normal[1] += double(corners[k].normal[1]) * c.weights[k];
        }
        double nearest = face == Face::Side ? 2 * terrain::contact::texelM : shellFrontM;
        for (const auto id : near) {
            const StripMap& strip = *strips[id];
            const auto at = edges[id].nearest(x, y, nearest);
            if (!at) {
                continue;
            }
            const auto& column = strip.columns[size_t(std::lround(at->column))];
            if (normal[0] * column.normalX + normal[1] * column.normalY < -.1) {
                continue; // the rounding of an inner edge
            }
            nearest = at->distanceM + 1e-9;
            // Over the front and its rounding the strip runs on, the edge being its row 0.
            const auto s = sampleStrip(strip, at->column, face == Face::Side ? z : z - at->distanceM);
            v.minerals = float(s.minerals);
            v.sediment = float(s.sediment);
        }
        return v;
    }

    const buildings::Mesh& mesh;
    const TerrainContact& traces;
    std::vector<const StripMap*> strips;
    std::vector<terrain::contact::EdgeIndex> edges; ///< Of each strip.
    Cells settled{cellM}, halves{cellM / 2}, rims{cellM}, anchors{cellM};
    std::uint32_t triangle{};
    std::vector<ShellVertex> out;
};
} // namespace

std::vector<ShellVertex> refineShell(const buildings::Mesh& mesh, const TerrainContact& contact) {
    return Refiner(mesh, contact).run();
}
} // namespace prkos::terrainContact
