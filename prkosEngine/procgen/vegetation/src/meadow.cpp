#include "prkos/procgen/vegetation/meadow.hpp"
#include "internal.hpp"
#include "prkos/procgen/vegetation/field.hpp"
#include "prkos/procgen/vegetation/grass.hpp"
#include <algorithm>
#include <cmath>
#include <map>
#include <stdexcept>

namespace prkos::vegetation {
namespace {
// Integer keys keep all random choices independent of neighbours, page splits and rejected roots.
std::uint32_t mix(std::uint32_t x) {
    x = (x ^ (x >> 16)) * 0x7feb352du;
    x = (x ^ (x >> 15)) * 0x846ca68bu;
    return x ^ (x >> 16);
}
double draw(std::uint32_t seed, int slot) {
    return mix(seed + std::uint32_t(slot) * 0x9e3779b9u) / 4294967296.;
}
double noise(std::uint32_t seed, double x, double y) {
    const auto i = int(std::floor(x)), j = int(std::floor(y));
    auto row = [&](int k) {
        auto key = seed ^ mix(std::uint32_t(k));
        return std::lerp(draw(key, i), draw(key, i + 1), smooth(x - i));
    };
    return 2 * std::lerp(row(j), row(j + 1), smooth(y - j)) - 1;
}

struct Blend {
    const MeadowZone& a;
    const MeadowZone& b;
    double t;
    double value(double MeadowZone::* member) const {
        return std::lerp(a.*member, b.*member, t);
    }
    size_t species(double u) const {
        for (size_t i = 0; i + 1 < a.weights.size(); ++i) {
            u -= std::lerp(a.weights[i], b.weights[i], t);
            if (u < 0) {
                return i;
            }
        }
        return a.weights.size() - 1;
    }
};
Blend blend(const Meadow& meadow, double arc) {
    const auto& zones = meadow.zones;
    auto at = std::ranges::upper_bound(zones, arc, {}, &MeadowZone::start);
    // Each transition takes at most half of either adjacent stretch.
    if (at == zones.begin()) {
        return {zones.front(), zones.front(), 0};
    }
    for (auto it : {at - 1, at}) {
        if (it <= zones.begin() || it == zones.end()) {
            continue;
        }
        double width = std::min(.95, (it->start - it[-1].start) * .5);
        if (it + 1 != zones.end()) {
            width = std::min(width, (it[1].start - it->start) * .5);
        }
        if (std::abs(arc - it->start) < width) {
            return {it[-1], *it, smooth(.5 + .5 * (arc - it->start) / width)};
        }
    }
    return {at[-1], at[-1], 0};
}
} // namespace

MeadowSample Meadow::sample(double arc, double depth) const {
    if (zones.empty()) {
        return {1, 1, 1, 0, 0};
    }
    // Warp the sampling coordinates, never the walk or the painted exclusion mask.
    double s = arc + .29 * noise(seed + 11, arc / 2.3, depth * 1.6);
    auto zone = blend(*this, std::max(0., s));
    auto band = [&](unsigned key, double length, double fine) {
        return .71 * noise(seed + key, s / length, depth * 1.3) +
               .29 * noise(seed + key + 1, s / fine, depth * 3.1);
    };
    double vigour = unit(.36 + .36 * moisture + .48 * band(17, 7, 2));
    double cover =
        unit(zone.value(&MeadowZone::density) * (1 + .43 * band(23, 1.8, .32) + .22 * (vigour - .6)));
    double bloom = unit(zone.value(&MeadowZone::bloom) * (.93 + .66 * band(29, 3.6, .59)));
    double height = zone.value(&MeadowZone::height) * (.71 + .42 * vigour + .4 * band(37, 3.4, 1.05));
    double warmth = std::clamp(zone.value(&MeadowZone::warmth) + .52 * band(43, 9.5, 3), -1., 1.);
    return {unit(height), cover * density, vigour, bloom, warmth};
}

namespace {
struct Centre {
    double arc, depth, priority;
    std::uint32_t key;
};
// Matérn thinning of a jittered point process. Only four neighbouring bins can
// violate the 1.1 m exclusion radius. Centres outside the bed can seed its margins.
Centre centre(std::uint32_t seed, int bin) {
    auto key = mix(seed ^ mix(std::uint32_t(bin)));
    return {.62 * (bin + draw(key, 0)), .18 + .70 * draw(key, 1), draw(key, 2), key};
}
bool survives(const Centre& c, std::uint32_t seed, int bin) {
    for (int j = bin - 2; j <= bin + 2; ++j) {
        auto other = centre(seed, j);
        double x = other.arc - c.arc, y = other.depth - c.depth;
        if (other.priority > c.priority && x * x + y * y < 1.21) {
            return false;
        }
    }
    return true;
}
struct Candidate {
    FlowerSite site;
    Vec2 head;
    double radius, score;
    bool front;
};
struct Crown {
    double x, y, radius, height, depth;
};
// Index the resting silhouette of the actual crowns once. Keep the centre of a
// flower above opaque foliage, allowing the outer petals to meet the blade tips.
class Silhouette {
public:
    explicit Silhouette(const grass::Patch& patch) {
        for (const auto& [page, slice] : patch.slices) {
            for (const auto& mesh : slice.strips[0]) {
                const grass::Vertex* previous = nullptr;
                for (auto& v : mesh.vertices) {
                    if (v.v != 0 || v.u < 0 ||
                        (previous && v.s == previous->s && v.depth == previous->depth)) {
                        continue;
                    }
                    previous = &v;
                    double radius = patch.style.repeatLength * .46;
                    for (int i = int(std::floor(v.x - radius)); i <= int(std::floor(v.x + radius)); ++i) {
                        crowns[i].push_back({v.x, v.y, radius, v.height, v.depth});
                    }
                }
            }
        }
    }
    bool hidden(Vec2 head, double depth, double radius) const {
        auto it = crowns.find(int(std::floor(head.x)));
        if (it == crowns.end()) {
            return false;
        }
        for (auto& c : it->second) {
            // Both rows of front grass are drawn over low blooms. Rear grass
            // can only hide the taller plants on the far side of the walk.
            if ((depth < .5 && c.depth >= .5) || c.y < head.y) {
                continue;
            }
            double x = (head.x - c.x) / c.radius;
            if (head.y - radius * .12 > c.y - c.height * (.81 - .66 * x * x)) {
                return true;
            }
        }
        return false;
    }

private:
    std::map<int, std::vector<Crown>> crowns;
};
bool fits(const Surface& support, double x, double reach) {
    auto it = std::ranges::upper_bound(support.knots, x, {}, [](const Knot& k) { return k.position.x; });
    if (it == support.knots.begin() || it == support.knots.end() || !it[-1].plantNext) {
        return false;
    }
    double t = (x - it[-1].position.x) / (it->position.x - it[-1].position.x);
    return reach <= std::lerp(it[-1].clearance, it->clearance, t);
}

class Composition {
public:
    Composition(const grass::Patch& bed, const Surface& surface, const Library& models)
        : patch(bed), support(surface), library(models), meadow(bed.meadow), canopy(bed) {}

    void scatter() {
        auto length = patch.surface.line.back().arc;
        for (int bin = -5; bin * .62 < length + 3; ++bin) {
            auto c = centre(meadow.seed, bin);
            if (!survives(c, meadow.seed, bin)) {
                continue;
            }
            auto dominant = draw(c.key, 3);
            double radius = .98 + 1.47 * draw(c.key, 4);
            int groups = 4 + int(4 * draw(c.key, 5));
            for (int i = 0; i < groups; ++i) {
                auto k = mix(c.key + 601u + unsigned(i));
                double arc = c.arc + radius * (2 * draw(k, 0) - 1);
                double depth = .34 * c.depth + .66 * draw(k, 1);
                double x = (arc - c.arc) / radius, y = depth - c.depth;
                double influence = 1 - smooth(x * x + y * y + .24 * noise(k, arc, depth));
                if (draw(k, 2) > .27 + .73 * influence) {
                    continue;
                }
                auto species = draw(k, 3) < .68 ? dominant : draw(k, 4);
                int count = 3 + int(6 * draw(k, 5));
                double spread = .23 + .51 * draw(k, 6);
                for (int j = 0; j < count; ++j) {
                    auto key = mix(k + 809u + unsigned(j));
                    double s = arc + (draw(key, 0) - draw(key, 1)) * spread * 1.65;
                    double z = std::clamp(depth + .42 * (draw(key, 2) - draw(key, 3)), .21, .94);
                    propose(s, z, key, draw(key, 4) < .84 ? species : draw(key, 5), .55 + .45 * influence);
                }
            }
        }
        // Sparse outliers bridge clusters without filling a deliberate clearing.
        for (int i = 0; i < length; ++i) {
            auto key = mix(meadow.seed + 191u + unsigned(i));
            propose(i + draw(key, 0), .22 + .68 * draw(key, 1), key, draw(key, 2), .48);
        }
    }

    void select(std::vector<Surface>& rows) {
        // Rank in world space before page packing. Only blooms whose projected
        // discs could overlap need testing, including those on the other plane.
        std::stable_sort(candidates.begin(), candidates.end(),
                         [](const auto& a, const auto& b) { return a.score > b.score; });
        std::map<int, std::vector<const Candidate*>> accepted;
        for (const auto& c : candidates) {
            int lo = int(std::floor(c.head.x - c.radius)), hi = int(std::floor(c.head.x + c.radius));
            bool crowded = false;
            for (int j = lo; j <= hi && !crowded; ++j) {
                for (auto* other : accepted[j]) {
                    Vec2 delta = other->head - c.head;
                    double limit = .86 * (other->radius + c.radius);
                    if (math::dot(delta, delta) < limit * limit) {
                        crowded = true;
                        break;
                    }
                }
            }
            if (!crowded) {
                rows[c.front].sites.push_back(c.site);
                for (int j = lo; j <= hi; ++j) {
                    accepted[j].push_back(&c);
                }
            }
        }
        for (auto& row : rows) {
            std::ranges::sort(row.sites, {}, &FlowerSite::arc);
        }
    }

private:
    const grass::Patch& patch;
    const Surface& support;
    const Library& library;
    const Meadow& meadow;
    Silhouette canopy;
    std::vector<Candidate> candidates;

    void propose(double s, double z, std::uint32_t key, double species, double influence) {
        double w = patch.depth(s), d = z * w;
        if (!patch.allowed(s, d)) {
            return;
        }
        const int res = patch.mask.resolution;
        int x = int(s * res * 4), y = int(d * res * 4);
        if (!(patch.mask.bits(x / 4, y / 4) & (1u << (x % 4 + 4 * (y % 4)))) ||
            patch.mask.distance(x / 4, y / 4) < .04) {
            return;
        }
        auto f = meadow.sample(s, z);
        if (draw(key, 6) >= f.bloom * f.density * influence) {
            return;
        }
        auto index = blend(meadow, s).species(species);
        auto& model = library.flowers.at(index);
        auto& form = model.form;
        bool front = z < .5;
        double maxHeight = front ? .55 : z < .72 ? 1. : 1.20;
        double height = maxHeight * (.39 + .47 * f.height + .27 * f.vigour) * (.68 + .52 * draw(key, 7));
        double scale = std::min(1., std::min(height, maxHeight) / (form.axis.back().y + form.flowerRadius));
        auto root = patch.surface.project(s, d, w);
        double offset = patch.surface.halfSpan * (1 - 2 * z);
        if (!fits(support, root.x, model.radius * scale + std::max(0., -offset))) {
            return;
        }
        Vec2 head{root.x + form.axis.back().x * scale, root.y - form.axis.back().y * scale};
        double radius = form.flowerRadius * scale;
        if (canopy.hidden(head, z, radius)) {
            return;
        }
        auto warmth = std::clamp(f.warmth + .24 * (draw(key, 8) - .5), -1., 1.);
        candidates.push_back({{s, offset, scale, warmth, index},
                              head,
                              radius,
                              .45 * influence + .30 * f.bloom + .25 * draw(key, 9),
                              front});
    }
};
} // namespace

std::vector<Surface> composeMeadow(const grass::Patch& patch, const Surface& support,
                                   const Library& library) {
    if (patch.meadow.zones.empty() || library.flowers.empty() || patch.surface.line.size() < 2 ||
        std::ranges::any_of(patch.meadow.zones,
                            [&](auto& zone) { return zone.weights.size() != library.flowers.size(); })) {
        throw std::invalid_argument("Meadow requires a painted walk and a garden");
    }
    std::vector<Surface> rows(2, support);
    rows[0].plane = Plane::Back;
    rows[1].plane = Plane::Ground;
    for (auto& row : rows) {
        row.grassDensity = 0;
        row.flowers = false;
    }
    Composition composition(patch, support, library);
    composition.scatter();
    composition.select(rows);
    return rows;
}
} // namespace prkos::vegetation
