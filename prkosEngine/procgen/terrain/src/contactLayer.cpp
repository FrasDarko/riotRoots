// Reading the maps of a contact layer (contactLayer.hpp): which block and texel a point lies in, and the
// interpolation between texels, across the edges of the blocks too.
#include "prkos/procgen/terrain/contactLayer.hpp"

#include <algorithm>
#include <cmath>

namespace prkos::terrain::contact {
namespace {
int floorDiv(int a, int b) {
    return a >= 0 ? a / b : -((b - 1 - a) / b);
}
void add(Sample& s, const Masks& m, const Slope& g, double w) {
    s.excavation += m.excavation / 255. * w;
    s.sediment += m.sediment / 255. * w;
    s.erosion += m.erosion / 255. * w;
    s.minerals += m.minerals / 255. * w;
    s.slopeU += g.u / slopeSteps * w;
    s.slopeV += g.v / slopeSteps * w;
}
/// The four texels round a point of the level's grid and their weights: `take(map, texel index, weight)`.
template <class Take> void around(const Layer& layer, int prism, int slot, double x, double y, Take&& take) {
    const double u = x / texelM - .5, v = y / texelM - .5;
    const double fu = std::floor(u), fv = std::floor(v), tu = u - fu, tv = v - fv;
    const int i0 = int(fu), j0 = int(fv);
    const Block* block = nullptr;
    const FaceMap* map = nullptr;
    int bx = 0, by = 0;
    bool known = false;
    for (int k = 0; k < 4; k++) {
        const int i = i0 + (k & 1), j = j0 + (k >> 1);
        const double w = ((k & 1) ? tu : 1 - tu) * ((k >> 1) ? tv : 1 - tv);
        const int cx = floorDiv(i, blockTexels), cy = floorDiv(j, blockTexels);
        if (!known || cx != bx || cy != by) {
            known = true;
            bx = cx;
            by = cy;
            block = layer.at(bx, by);
            map = block ? block->face(prism, slot) : nullptr;
        }
        if (map && w > 0) {
            take(*map, size_t(j - by * blockTexels) * size_t(blockTexels) + size_t(i - bx * blockTexels), w);
        }
    }
}
} // namespace

int blockOf(double metres) {
    return int(std::floor(metres / blockM));
}

const Block* Layer::at(int x, int y) const {
    const auto found =
        std::ranges::lower_bound(blocks, std::pair{y, x}, {},
                                 [](const std::shared_ptr<const Block>& b) { return std::pair{b->y, b->x}; });
    return found != blocks.end() && (*found)->x == x && (*found)->y == y ? found->get() : nullptr;
}

std::array<double, 4> Layer::drawn(const Block& block) const {
    // The depths a level's rock spans in front of and behind the buildings' front, metres: how far a point
    // may lie from where it is drawn. The margin: what is read across the edge of a block, and an edge pixel
    // that borrows the face beside it.
    constexpr double nearestM = -4, furthestM = 6, marginM = .25;
    std::array<double, 4> box{block.x * blockM - marginM, (block.x + 1) * blockM + marginM,
                              block.y * blockM + walkFrontM - rise * furthestM - marginM,
                              (block.y + 1) * blockM + walkFrontM - rise * nearestM + marginM};
    if (!block.loose.empty()) {
        const auto& d = block.looseDrawn;
        box = {std::min(box[0], d[0] - marginM), std::max(box[1], d[1] + marginM),
               std::min(box[2], d[2] - marginM), std::max(box[3], d[3] + marginM)};
    }
    return box;
}

Sample Layer::sampleFace(int prism, int slot, double x, double y) const {
    Sample s;
    around(*this, prism, slot, x, y,
           [&](const FaceMap& map, size_t at, double w) { add(s, map.masks[at], map.slopes[at], w); });
    return s;
}

namespace {
/// The edge between columns i and i + 1 if it is nearer than `best` (squared), as nearestOnEdge() takes it.
void nearer(const StripMap& strip, int i, double x, double y, double& best, double& column) {
    const Column &a = strip.columns[size_t(i)], &b = strip.columns[size_t(i) + 1];
    const double ex = double(b.x) - a.x, ey = double(b.y) - a.y, px = x - a.x, py = y - a.y;
    const double square = ex * ex + ey * ey;
    const double t = square > 0 ? std::clamp((px * ex + py * ey) / square, 0., 1.) : 0.;
    const double dx = px - t * ex, dy = py - t * ey, d = dx * dx + dy * dy;
    if (d < best) {
        best = d;
        column = i + t;
    }
}
} // namespace

EdgeIndex::EdgeIndex(const StripMap& s) : strip(&s) {
    const int edges = int(s.columns.size()) - 1;
    for (int from = 0; from < edges; from += run) {
        std::array<double, 4> box{s.columns[size_t(from)].x, s.columns[size_t(from)].y,
                                  s.columns[size_t(from)].x, s.columns[size_t(from)].y};
        for (int i = from; i <= std::min(from + run, edges); ++i) {
            const auto& c = s.columns[size_t(i)];
            box = {std::min(box[0], double(c.x)), std::min(box[1], double(c.y)),
                   std::max(box[2], double(c.x)), std::max(box[3], double(c.y))};
        }
        boxes.push_back(box);
    }
}

std::optional<OnEdge> EdgeIndex::nearest(double x, double y, double nearM) const {
    double best = nearM * nearM, column = -1;
    const int edges = int(strip->columns.size()) - 1;
    for (size_t r = 0; r < boxes.size(); ++r) {
        // Each edge of the run lies in the box: none is nearer than it. The box is taken a micrometre larger,
        // so that rounding never leaves out one nearestOnEdge() takes.
        const auto& b = boxes[r];
        const double dx = std::max({b[0] - 1e-6 - x, 0., x - b[2] - 1e-6});
        const double dy = std::max({b[1] - 1e-6 - y, 0., y - b[3] - 1e-6});
        if (dx * dx + dy * dy >= best) {
            continue;
        }
        const int from = int(r) * run;
        for (int i = from; i < std::min(from + run, edges); ++i) {
            nearer(*strip, i, x, y, best, column);
        }
    }
    return column < 0 ? std::nullopt : std::optional(OnEdge{column, std::sqrt(best)});
}

std::optional<OnEdge> nearestOnEdge(const StripMap& strip, double x, double y, double nearM) {
    double best = nearM * nearM, column = -1;
    for (int i = 0; i + 1 < int(strip.columns.size()); i++) {
        nearer(strip, i, x, y, best, column);
    }
    return column < 0 ? std::nullopt : std::optional(OnEdge{column, std::sqrt(best)});
}

Sample sampleStrip(const StripMap& strip, double column, double depthM) {
    Sample s;
    const int columns = int(strip.columns.size());
    const double row = depthM / texelM - .5 - strip.firstRow;
    if (columns < 2 || row < -1 || row > strip.rows) {
        return s;
    }
    const int i0 = std::clamp(int(column), 0, columns - 2), j0 = int(std::floor(row));
    const double tu = column - i0, tv = row - j0;
    for (int k = 0; k < 4; k++) {
        const int i = i0 + (k & 1), j = j0 + (k >> 1);
        const double w = ((k & 1) ? tu : 1 - tu) * ((k >> 1) ? tv : 1 - tv);
        if (j >= 0 && j < strip.rows && w > 0) {
            const size_t at = size_t(j) * size_t(columns) + size_t(i);
            add(s, strip.masks[at], strip.slopes[at], w);
        }
    }
    return s;
}

/// The x of the point of its edge a point of a strip was run back from: a sheared plate leans.
static double onEdge(const StripMap& strip, double x, double depthM) {
    if (!(strip.shearToM > strip.shearFromM)) {
        return x;
    }
    const auto& [xa, ka, xb, kb] = strip.shear;
    const double share = (depthM - strip.shearFromM) / (strip.shearToM - strip.shearFromM);
    double at = x;
    for (int round = 0; round < 2; round++) {
        const double t = xb > xa ? std::clamp((at - xa) / (xb - xa), 0., 1.) : 0.;
        at = x - (ka + (kb - ka) * t) * share;
    }
    return at;
}

Sample Layer::sampleLedge(int prism, double x, double y, double depthM) const {
    if (const Block* block = at(blockOf(x), blockOf(y))) {
        for (const auto& ledge : block->ledges) {
            if (ledge.owner == prism) {
                if (const auto at = nearestOnEdge(ledge, onEdge(ledge, x, depthM), y, 2 * texelM)) {
                    if (const Sample s = sampleStrip(ledge, at->column, depthM); s.any()) {
                        return s;
                    }
                }
            }
        }
    }
    return {};
}
} // namespace prkos::terrain::contact
