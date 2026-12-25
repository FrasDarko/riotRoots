// The CPU reference of a whole frame. Plain loops, one image at a time, in the order of the GPU's passes.
#include "prkos/aether/reference.hpp"
#include "prkos/aether/beamMouth.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

namespace prkos::aether {
namespace {
constexpr double pi = 3.141592653589793;
constexpr int supersample = 4; ///< Points per cell side for coverage of shapes and masks.

double distanceToSegment(WorldPoint p, WorldPoint a, WorldPoint b, double* along = nullptr) {
    const double dx = b.x - a.x, dy = b.y - a.y;
    const double len2 = dx * dx + dy * dy;
    double t = len2 > 0 ? ((p.x - a.x) * dx + (p.y - a.y) * dy) / len2 : 0;
    t = std::clamp(t, 0., 1.);
    if (along) {
        *along = t;
    }
    return std::hypot(p.x - (a.x + t * dx), p.y - (a.y + t * dy));
}

bool insideObstacle(const ObstacleShape& s, WorldPoint p) {
    switch (s.kind) {
    case ObstacleKind::Box:
        return std::abs(p.x - s.centre.x) <= s.halfSize.x && std::abs(p.y - s.centre.y) <= s.halfSize.y;
    case ObstacleKind::Disc:
        return std::hypot(p.x - s.centre.x, p.y - s.centre.y) <= s.radius;
    case ObstacleKind::Segment:
        return distanceToSegment(p, s.centre, s.to) <= s.radius;
    }
    return false;
}

bool insideSource(const LightSource& s, WorldPoint p) {
    switch (s.shape) {
    case SourceShape::Disc:
        return std::hypot(p.x - s.position.x, p.y - s.position.y) <= s.radius;
    case SourceShape::Box:
        return std::abs(p.x - s.position.x) <= s.halfSize.x && std::abs(p.y - s.position.y) <= s.halfSize.y;
    case SourceShape::Segment:
        return distanceToSegment(p, s.position, s.to) <= s.radius;
    }
    return false;
}

/// Combine two coverages of independent things in one cell.
float combine(float a, float b) {
    return 1 - (1 - a) * (1 - b);
}

/// Add `value` at plane point `p` bilinearly between cell centres; parts beyond the grid are lost.
void deposit(Grid<Rgb>& grid, const GridMap& map, WorldPoint p, Rgb value) {
    const WorldPoint c = map.toCells(p);
    const double fx = c.x - .5, fy = c.y - .5;
    const int x0 = int(std::floor(fx)), y0 = int(std::floor(fy));
    const float tx = float(fx - x0), ty = float(fy - y0);
    for (int dy = 0; dy < 2; ++dy) {
        for (int dx = 0; dx < 2; ++dx) {
            if (grid.inside(x0 + dx, y0 + dy)) {
                grid.at(x0 + dx, y0 + dy) += value * ((dx ? tx : 1 - tx) * (dy ? ty : 1 - ty));
            }
        }
    }
}

/// Points spread evenly over a source's shape, at most half a cell apart, each with an equal share.
std::vector<WorldPoint> pointsOver(const LightSource& s, double cellM) {
    std::vector<WorldPoint> points;
    const double step = cellM / 2;
    switch (s.shape) {
    case SourceShape::Disc: {
        const double area = pi * s.radius * s.radius;
        const int n = std::clamp(int(std::ceil(area / (step * step))), 1, 4096);
        // A sunflower: even over the disc without a grid's pattern.
        const double golden = pi * (3 - std::sqrt(5.));
        for (int k = 0; k < n; ++k) {
            const double r = s.radius * std::sqrt((k + .5) / n);
            points.push_back(
                {s.position.x + r * std::cos(k * golden), s.position.y + r * std::sin(k * golden)});
        }
        break;
    }
    case SourceShape::Box: {
        const int nx = std::clamp(int(std::ceil(2 * s.halfSize.x / step)), 1, 256);
        const int ny = std::clamp(int(std::ceil(2 * s.halfSize.y / step)), 1, 256);
        for (int j = 0; j < ny; ++j) {
            for (int i = 0; i < nx; ++i) {
                points.push_back({s.position.x - s.halfSize.x + (i + .5) * 2 * s.halfSize.x / nx,
                                  s.position.y - s.halfSize.y + (j + .5) * 2 * s.halfSize.y / ny});
            }
        }
        break;
    }
    case SourceShape::Segment: {
        const double len = std::hypot(s.to.x - s.position.x, s.to.y - s.position.y);
        const int n = std::clamp(int(std::ceil(len / step)) + 1, 1, 4096);
        for (int k = 0; k < n; ++k) {
            const double t = n == 1 ? .5 : double(k) / (n - 1);
            points.push_back(
                {s.position.x + t * (s.to.x - s.position.x), s.position.y + t * (s.to.y - s.position.y)});
        }
        break;
    }
    }
    return points;
}

/// The coverage of a cell by everything that blocks light: shapes by supersampling, the mask reduced by
/// `thinKeep` between its mean and its most covered point.
float cellCoverage(const GridMap& map, int i, int j, const Obstacles& obstacles, float thinKeep,
                   std::vector<int>& hits) {
    const double w = map.cellWidth(), h = map.cellHeight();
    const double left = map.area.left + i * w, top = map.area.top + j * h;
    float maskSum = 0, maskMax = 0;
    hits.assign(obstacles.shapes.size(), 0);
    for (int sy = 0; sy < supersample; ++sy) {
        for (int sx = 0; sx < supersample; ++sx) {
            const WorldPoint p{left + (sx + .5) * w / supersample, top + (sy + .5) * h / supersample};
            if (!obstacles.light.empty()) {
                const float m = std::clamp(obstacles.light.sample(p), 0.f, 1.f);
                maskSum += m;
                maskMax = std::max(maskMax, m);
            }
            for (std::size_t k = 0; k < obstacles.shapes.size(); ++k) {
                if (obstacles.shapes[k].blocksLight && insideObstacle(obstacles.shapes[k], p)) {
                    ++hits[k];
                }
            }
        }
    }
    const float n = float(supersample * supersample);
    const float keep = std::clamp(thinKeep, 0.f, 1.f);
    const float mean = maskSum / n;
    float coverage = mean + (maskMax - mean) * keep;
    for (std::size_t k = 0; k < obstacles.shapes.size(); ++k) {
        if (hits[k] > 0) {
            // The same reduction as the mask's: the share of the cell covered, towards 1 by thinKeep.
            const float share = float(hits[k]) / n;
            const float reduced = share + (1 - share) * keep;
            coverage = combine(coverage, reduced * std::clamp(obstacles.shapes[k].coverage, 0.f, 1.f));
        }
    }
    return coverage;
}

/// What stands in front of the medium at a pixel, and what blocks light there (the fine guide for
/// upsampling the light).
float frontAt(const Obstacles& obstacles, WorldPoint p) {
    float m = obstacles.front.empty() ? 0.f : std::clamp(obstacles.front.sample(p), 0.f, 1.f);
    for (const ObstacleShape& s : obstacles.shapes) {
        if (s.hidesMedium && insideObstacle(s, p)) {
            m = combine(m, std::clamp(s.coverage, 0.f, 1.f));
        }
    }
    return m;
}
float lightCoverageAt(const Obstacles& obstacles, WorldPoint p) {
    float c = obstacles.light.empty() ? 0.f : std::clamp(obstacles.light.sample(p), 0.f, 1.f);
    for (const ObstacleShape& s : obstacles.shapes) {
        if (s.blocksLight && insideObstacle(s, p)) {
            c = combine(c, std::clamp(s.coverage, 0.f, 1.f));
        }
    }
    return c;
}

/// The housing of a directional source: cleared inside, opaque around, open over the aperture.
void addHousing(TransferInputs& t, const LightSource& s) {
    const GridMap& map = t.map;
    const double cell = map.cellWidth();
    const Housing housing = housingOf(s, cell);
    const double inner = housing.innerM, outer = housing.outerM;
    const double half = std::clamp(s.apertureRad, 0., 2 * pi) / 2;
    const WorldPoint lo = map.toCells({s.position.x - outer, s.position.y - outer});
    const WorldPoint hi = map.toCells({s.position.x + outer, s.position.y + outer});
    const int i0 = std::max(0, int(std::floor(lo.x))), j0 = std::max(0, int(std::floor(lo.y)));
    const int i1 = std::min(map.size.width - 1, int(std::floor(hi.x)));
    const int j1 = std::min(map.size.height - 1, int(std::floor(hi.y)));
    for (int j = j0; j <= j1; ++j) {
        for (int i = i0; i <= i1; ++i) {
            const WorldPoint c = map.cellCentre(i, j);
            const double dx = c.x - s.position.x, dy = c.y - s.position.y;
            const double d = std::hypot(dx, dy);
            if (d > outer) {
                continue;
            }
            // Whatever the caller drew here (the lamp's own body) may not close the opening.
            t.coverage.at(i, j) = 0;
            if (d > inner) {
                double off = std::atan2(dy, dx) - s.directionRad;
                off = std::abs(std::remainder(off, 2 * pi));
                const bool slit = off < pi / 2 && d * std::sin(off) <= housing.slitM;
                if (off > half && !slit) {
                    t.coverage.at(i, j) = 1;
                }
            }
        }
    }
}

/// Emission of a directional source: into whole cells of its core only, never bilinearly into the housing,
/// whose cells would send light backwards.
void emitDirectional(TransferInputs& t, const LightSource& s, Rgb power) {
    const GridMap& map = t.map;
    const double core = housingOf(s, map.cellWidth()).coreM;
    std::vector<std::pair<int, int>> cells;
    const WorldPoint lo = map.toCells({s.position.x - core, s.position.y - core});
    const WorldPoint hi = map.toCells({s.position.x + core, s.position.y + core});
    for (int j = std::max(0, int(std::floor(lo.y)));
         j <= std::min(map.size.height - 1, int(std::floor(hi.y))); ++j) {
        for (int i = std::max(0, int(std::floor(lo.x)));
             i <= std::min(map.size.width - 1, int(std::floor(hi.x))); ++i) {
            const WorldPoint c = map.cellCentre(i, j);
            if (std::hypot(c.x - s.position.x, c.y - s.position.y) <= core) {
                cells.emplace_back(i, j);
            }
        }
    }
    if (cells.empty()) {
        const WorldPoint c = map.toCells(s.position);
        const int i = int(std::floor(c.x)), j = int(std::floor(c.y));
        if (!t.image.emission.inside(i, j)) {
            return;
        }
        cells.emplace_back(i, j);
    }
    const float share = 1.f / float(cells.size());
    for (const auto& [i, j] : cells) {
        t.image.emission.at(i, j) += power * share;
    }
}

float splatFalloff(double distance, double radius) {
    if (!(radius > 0) || distance >= radius) {
        return 0;
    }
    const double x = distance / radius;
    const double k = 1 - x * x;
    return float(k * k);
}

Rgba texel(const SpriteInstance& s, WorldPoint uv, const ReferenceSettings& settings) {
    if (s.texture >= 0 && s.effect && settings.sampler) {
        const Rgba a = settings.sampler(*s.effect, s.texture, s.frame.a, uv);
        if (s.frame.blend <= 0 || s.frame.b == s.frame.a) {
            return a;
        }
        const Rgba b = settings.sampler(*s.effect, s.texture, s.frame.b, uv);
        const float k = std::clamp(s.frame.blend, 0.f, 1.f);
        return {a.r + (b.r - a.r) * k, a.g + (b.g - a.g) * k, a.b + (b.b - a.b) * k, a.a + (b.a - a.a) * k};
    }
    // A soft round dot: (1 - r^2)^2 over the quad's inscribed ellipse.
    const double x = 2 * uv.x - 1, y = 2 * uv.y - 1;
    const double r2 = x * x + y * y;
    const float d = r2 < 1 ? float((1 - r2) * (1 - r2)) : 0.f;
    return {d, d, d, d};
}

Rgba tint(Rgba colour, Rgba t, Blend blend) {
    Rgba out{colour.r * t.r, colour.g * t.g, colour.b * t.b, colour.a * t.a};
    if (blend == Blend::Additive) {
        out.a = 0;
    }
    return out;
}

/// A rectangle of cells drawn into, to clear and to read back only what changed.
struct Dirty {
    int i0 = 1 << 30, j0 = 1 << 30, i1 = -1, j1 = -1;
    void add(int a, int b, int c, int d) {
        i0 = std::min(i0, a);
        j0 = std::min(j0, b);
        i1 = std::max(i1, c);
        j1 = std::max(j1, d);
    }
    bool empty() const {
        return i1 < i0 || j1 < j0;
    }
};

/// The cells of `map` whose centres may lie inside a plane rectangle, clipped to the grid.
void cellRange(const GridMap& map, double left, double top, double right, double bottom, int& i0, int& j0,
               int& i1, int& j1) {
    const WorldPoint a = map.toCells({left, top});
    const WorldPoint b = map.toCells({right, bottom});
    i0 = std::max(0, int(std::floor(a.x - .5)));
    j0 = std::max(0, int(std::floor(a.y - .5)));
    i1 = std::min(map.size.width - 1, int(std::ceil(b.x - .5)));
    j1 = std::min(map.size.height - 1, int(std::ceil(b.y - .5)));
}

/// Draw one sprite into `image` over what is there.
void drawSprite(Grid<Paint>& image, const GridMap& map, const SpriteInstance& s,
                const ReferenceSettings& settings, Dirty& dirty, const GridMap& output) {
    if (!s.frame.visible || !(s.size.x > 0) || !(s.size.y > 0)) {
        return;
    }
    WorldPoint position = s.position;
    WorldPoint size = s.size;
    if (s.screen) {
        // Screen-space effects are given in output pixels.
        position = output.toPlane(position);
        size = {s.size.x * output.cellWidth(), s.size.y * output.cellHeight()};
    }
    const double c = std::cos(s.rotationRad), sn = std::sin(s.rotationRad);
    // Corners of the quad, for its bounds.
    double left = 1e300, top = 1e300, right = -1e300, bottom = -1e300;
    for (int k = 0; k < 4; ++k) {
        const double lx = ((k & 1) - s.anchor.x) * size.x, ly = ((k >> 1) - s.anchor.y) * size.y;
        const double x = position.x + lx * c - ly * sn, y = position.y + lx * sn + ly * c;
        left = std::min(left, x);
        right = std::max(right, x);
        top = std::min(top, y);
        bottom = std::max(bottom, y);
    }
    int i0, j0, i1, j1;
    cellRange(map, left, top, right, bottom, i0, j0, i1, j1);
    for (int j = j0; j <= j1; ++j) {
        for (int i = i0; i <= i1; ++i) {
            const WorldPoint p = map.cellCentre(i, j);
            if (s.boundary && !s.boundary->contains(p))
                continue;
            const double dx = p.x - position.x, dy = p.y - position.y;
            const WorldPoint uv{(dx * c + dy * sn) / size.x + s.anchor.x,
                                (-dx * sn + dy * c) / size.y + s.anchor.y};
            if (uv.x < 0 || uv.x > 1 || uv.y < 0 || uv.y > 1) {
                continue;
            }
            const Rgba e = tint(s.colour, texel(s, uv, settings), s.blend);
            image.at(i, j) = paintOver(asPaint(e, s.bloomScale), image.at(i, j));
        }
    }
    if (i0 <= i1 && j0 <= j1) {
        dirty.add(i0, j0, i1, j1);
    }
}

/// How much of a ribbon's colour lies `d` metres from its line: a sharp edge one cell wide, or with a
/// softness a smooth fall over that share of its half width (sprite.frag does the same).
float ribbonEdge(double d, double half, double cell, float softness) {
    if (softness <= 0) {
        return float(std::clamp((half - d) / cell + .5, 0., 1.));
    }
    const double x = std::clamp((half - d) / std::max(cell, softness * half), 0., 1.);
    return float(x * x * (3 - 2 * x));
}

/// Draw one ribbon: each cell takes the strongest of its segments, so joints are not covered twice.
void drawRibbon(Grid<Paint>& image, const GridMap& map, const Ribbon& r, Dirty& dirty) {
    if (r.points.size() < 2 || !(r.widthM > 0)) {
        return;
    }
    const double half = r.widthM / 2;
    const double soft = map.cellWidth();
    double left = 1e300, top = 1e300, right = -1e300, bottom = -1e300;
    for (const WorldPoint& p : r.points) {
        left = std::min(left, p.x - half - soft);
        right = std::max(right, p.x + half + soft);
        top = std::min(top, p.y - half - soft);
        bottom = std::max(bottom, p.y + half + soft);
    }
    int i0, j0, i1, j1;
    cellRange(map, left, top, right, bottom, i0, j0, i1, j1);
    for (int j = j0; j <= j1; ++j) {
        for (int i = i0; i <= i1; ++i) {
            const WorldPoint p = map.cellCentre(i, j);
            float strongest = 0;
            for (std::size_t k = 0; k + 1 < r.points.size(); ++k) {
                double t = 0;
                const double d = distanceToSegment(p, r.points[k], r.points[k + 1], &t);
                const float edge = ribbonEdge(d, half, soft, r.softness);
                const float fa = k < r.fade.size() ? r.fade[k] : 1.f;
                const float fb = k + 1 < r.fade.size() ? r.fade[k + 1] : 1.f;
                strongest = std::max(strongest, edge * (fa + (fb - fa) * float(t)));
            }
            if (strongest <= 0) {
                continue;
            }
            const Rgba e = tint(r.colour, {strongest, strongest, strongest, strongest}, r.blend);
            image.at(i, j) = paintOver(asPaint(e, 1), image.at(i, j));
        }
    }
    if (i0 <= i1 && j0 <= j1) {
        dirty.add(i0, j0, i1, j1);
    }
}

/// One drawable in the order of composition.
struct Item {
    Layer layer = Layer::Inside;
    int order = 0;
    ResolutionGroup group = ResolutionGroup::Sharp;
    bool ribbon = false;
    std::size_t index = 0;
};

Rgba grey(float v) {
    return {v, v, v, 1};
}
} // namespace

const char* viewName(View view) {
    switch (view) {
    case View::Final:
        return "final";
    case View::Emission:
        return "emission";
    case View::Coverage:
        return "coverage";
    case View::Density:
        return "density";
    case View::Velocity:
        return "velocity";
    case View::Transmittance:
        return "transmittance";
    case View::Light:
        return "light";
    case View::Film:
        return "film";
    case View::Sharp:
        return "sharp";
    case View::Soft:
        return "soft";
    case View::Bloom:
        return "bloom";
    }
    return "final";
}

TransferInputs rasteriseTransfer(const GridMap& map, std::span<const LightSource> sources,
                                 std::span<const FieldSplat> splats, const Obstacles& obstacles,
                                 const Medium* medium, const FogLook& look, float thinKeep) {
    TransferInputs t;
    t.map = map;
    t.image = TransferImage(map.size);
    t.coverage.reset(map.size, 0.f);
    t.density.reset(map.size, 0.f);
    t.instant.reset(map.size, 0.f);
    if (!map.valid()) {
        return t;
    }
    const double cell = map.cellWidth();
    std::vector<int> hits;
    for (int j = 0; j < map.size.height; ++j) {
        for (int i = 0; i < map.size.width; ++i) {
            t.coverage.at(i, j) = cellCoverage(map, i, j, obstacles, thinKeep, hits);
        }
    }
    // Splats: light spread over their disc, instant density and occlusion with a smooth falloff.
    for (const FieldSplat& s : splats) {
        const double r = std::max<double>(s.radius, cell / 2);
        if (s.emission.peak() > 0) {
            LightSource disc;
            disc.position = s.centre;
            disc.radius = r;
            const std::vector<WorldPoint> points = pointsOver(disc, cell);
            const Rgb share = s.emission * (1.f / float(points.size()));
            for (const WorldPoint& p : points) {
                deposit(t.image.emission, map, p, share);
            }
        }
        if (s.density > 0 || s.occlusion > 0) {
            int i0, j0, i1, j1;
            cellRange(map, s.centre.x - r, s.centre.y - r, s.centre.x + r, s.centre.y + r, i0, j0, i1, j1);
            for (int j = j0; j <= j1; ++j) {
                for (int i = i0; i <= i1; ++i) {
                    const WorldPoint c = map.cellCentre(i, j);
                    const float f = splatFalloff(std::hypot(c.x - s.centre.x, c.y - s.centre.y), r);
                    t.instant.at(i, j) += std::max(s.density, 0.f) * f;
                    t.coverage.at(i, j) = combine(t.coverage.at(i, j), std::clamp(s.occlusion, 0.f, 1.f) * f);
                }
            }
        }
    }
    // Sources: housings first (they clear what was drawn inside them), then light.
    for (const LightSource& s : sources) {
        if (s.directional) {
            addHousing(t, s);
        }
    }
    for (const LightSource& s : sources) {
        const Rgb power = s.colour * float(std::max(s.intensity, 0.));
        if (s.directional) {
            emitDirectional(t, s, power);
            continue;
        }
        const std::vector<WorldPoint> points = pointsOver(s, cell);
        const Rgb share = power * (1.f / float(points.size()));
        for (const WorldPoint& p : points) {
            deposit(t.image.emission, map, p, share);
        }
        if (s.opaque) {
            for (int j = 0; j < map.size.height; ++j) {
                for (int i = 0; i < map.size.width; ++i) {
                    if (insideSource(s, map.cellCentre(i, j))) {
                        t.coverage.at(i, j) = 1;
                    }
                }
            }
        }
    }
    for (int j = 0; j < map.size.height; ++j) {
        for (int i = 0; i < map.size.width; ++i) {
            const float rho = (medium ? medium->densityAt(map.cellCentre(i, j)) : 0.f) + t.instant.at(i, j);
            t.density.at(i, j) = rho;
            t.image.transmittance.at(i, j) =
                cellTransmittance(t.coverage.at(i, j), rho, look.sigmaPlane, float(cell));
        }
    }
    return t;
}

ReferenceFrame renderReference(const TargetPlan& plan, const FrameProducts& products,
                               const Obstacles& obstacles, const Medium* medium,
                               const ReferenceSettings& settings) {
    ReferenceFrame frame;
    frame.map = plan.composite.map;
    if (!frame.map.valid()) {
        return frame;
    }
    const GridSize size = frame.map.size;
    frame.output.reset(size);

    // 1 and 2: the transfer, when the plan and the mode run it.
    TransferInputs transfer;
    Grid<Rgb> light;
    const bool runTransfer = settings.fog == FogMode::Transfer && plan.transferOn && plan.light.map.valid();
    if (settings.fog != FogMode::None) {
        const GridMap tmap = plan.light.map.valid() ? plan.light.map : plan.density.map;
        transfer = rasteriseTransfer(tmap,
                                     runTransfer ? std::span<const LightSource>(products.sources)
                                                 : std::span<const LightSource>(),
                                     products.splats, obstacles, medium, settings.look, settings.thinKeep);
        if (runTransfer) {
            light = transferLight(transfer.image, transfer.map.cellWidth(), settings.order);
            frame.transferRan = true;
        }
    }

    // 3: the film per pixel.
    const auto received = [&](WorldPoint p) {
        return upsampleLight(light, transfer.coverage, transfer.map, p, lightCoverageAt(obstacles, p),
                             settings.edges);
    };
    const double air = medium ? std::max(medium->settings().atmosphere, 0.) : 0.;
    const auto mouths = frame.transferRan
                            ? beamMouths(products.sources, transfer.map, settings.look.sigmaPlane * air)
                            : std::vector<BeamMouth>{};
    Grid<Paint> film(size);
    Grid<float> front(size, 0.f);
    for (int j = 0; j < size.height; ++j) {
        for (int i = 0; i < size.width; ++i) {
            const WorldPoint p = frame.map.cellCentre(i, j);
            front.at(i, j) = frontAt(obstacles, p);
            if (settings.fog == FogMode::None) {
                continue;
            }
            const float rho =
                (medium ? medium->densityAt(p) : 0.f) + sampleField(transfer.instant, transfer.map, p);
            const Rgb l = frame.transferRan ? lightAtMouths(mouths, p, received(p), received) : Rgb{};
            auto look = settings.look;
            if (!obstacles.sky.empty()) {
                look.ambient = look.ambient * obstacles.sky.sample(p);
            }
            const auto sun = obstacles.sunlight * obstacles.sun.sample(p);
            film.at(i, j) = asPaint(fogFilm(look, rho, front.at(i, j), l + sun), look.bloomScale);
        }
    }

    // 4: the elements, layer by layer, in ordered groups.
    std::vector<Item> items;
    items.reserve(products.sprites.size() + products.ribbons.size());
    for (std::size_t k = 0; k < products.sprites.size(); ++k) {
        const SpriteInstance& s = products.sprites[k];
        items.push_back({s.layer, s.order, s.group, false, k});
    }
    for (std::size_t k = 0; k < products.ribbons.size(); ++k) {
        const Ribbon& r = products.ribbons[k];
        items.push_back({r.layer, r.order, r.group, true, k});
    }
    std::stable_sort(items.begin(), items.end(), [](const Item& a, const Item& b) {
        return a.layer != b.layer ? int(a.layer) < int(b.layer) : a.order < b.order;
    });

    const GridMap softMap = plan.soft.map.valid() ? plan.soft.map : frame.map;
    const GridMap sharpMap = plan.sharp.map.valid() ? plan.sharp.map : frame.map;
    Grid<Paint> layers[3] = {Grid<Paint>(size), Grid<Paint>(size), Grid<Paint>(size)};
    Grid<Paint> softImage(softMap.size), sharpImage(sharpMap.size);
    Grid<Paint> sharpView, softView;
    if (settings.keepViews) {
        sharpView.reset(size);
        softView.reset(size);
    }
    // Put what a group drew into its layer (and the views), and clear it for the next group.
    auto flush = [&](Grid<Paint>& image, const GridMap& map, Dirty& dirty, Grid<Paint>& layer,
                     Grid<Paint>* view) {
        if (dirty.empty()) {
            return;
        }
        const WorldPoint a = map.toPlane({double(dirty.i0) - .5, double(dirty.j0) - .5});
        const WorldPoint b = map.toPlane({double(dirty.i1) + 1.5, double(dirty.j1) + 1.5});
        int i0, j0, i1, j1;
        cellRange(frame.map, a.x, a.y, b.x, b.y, i0, j0, i1, j1);
        for (int j = j0; j <= j1; ++j) {
            for (int i = i0; i <= i1; ++i) {
                const Paint p = samplePaint(image, map, frame.map.cellCentre(i, j));
                layer.at(i, j) = paintOver(p, layer.at(i, j));
                if (view) {
                    view->at(i, j) = paintOver(p, view->at(i, j));
                }
            }
        }
        for (int j = dirty.j0; j <= dirty.j1; ++j) {
            for (int i = dirty.i0; i <= dirty.i1; ++i) {
                image.at(i, j) = {};
            }
        }
        dirty = {};
    };
    for (std::size_t begin = 0; begin < items.size();) {
        std::size_t end = begin;
        while (end < items.size() && items[end].layer == items[begin].layer &&
               items[end].order == items[begin].order) {
            ++end;
        }
        Grid<Paint>& layer = layers[int(items[begin].layer)];
        Dirty softDirty, sharpDirty;
        for (const ResolutionGroup group : {ResolutionGroup::Soft, ResolutionGroup::Sharp}) {
            const bool isSoft = group == ResolutionGroup::Soft;
            Grid<Paint>& image = isSoft ? softImage : sharpImage;
            const GridMap& map = isSoft ? softMap : sharpMap;
            Dirty& dirty = isSoft ? softDirty : sharpDirty;
            for (std::size_t k = begin; k < end; ++k) {
                if (items[k].group != group) {
                    continue;
                }
                if (items[k].ribbon) {
                    drawRibbon(image, map, products.ribbons[items[k].index], dirty);
                } else {
                    drawSprite(image, map, products.sprites[items[k].index], settings, dirty, frame.map);
                }
            }
            flush(image, map, dirty, layer, settings.keepViews ? (isSoft ? &softView : &sharpView) : nullptr);
        }
        begin = end;
    }

    // Composition, back to front.
    for (int j = 0; j < size.height; ++j) {
        for (int i = 0; i < size.width; ++i) {
            const FilmHalves halves = splitFilm(film.at(i, j).colour);
            frame.output.at(i, j) = composeLayers(
                layers[int(Layer::Behind)].at(i, j), halves, layers[int(Layer::Inside)].at(i, j),
                layers[int(Layer::Front)].at(i, j), front.at(i, j), settings.look.bloomScale);
        }
    }
    if (settings.keepViews) {
        frame.transfer = std::move(transfer);
        frame.light = std::move(light);
        frame.film = std::move(film);
        frame.sharp = std::move(sharpView);
        frame.soft = std::move(softView);
    }
    return frame;
}

ViewImage viewImage(const ReferenceFrame& frame, View view, const Medium* medium) {
    ViewImage out;
    const TransferInputs& t = frame.transfer;
    auto onTransfer = [&](auto colourOf) {
        out.map = t.map;
        if (t.image.size().cells() == 0) {
            return;
        }
        out.image.reset(t.map.size);
        for (int j = 0; j < t.map.size.height; ++j) {
            for (int i = 0; i < t.map.size.width; ++i) {
                out.image.at(i, j) = colourOf(i, j);
            }
        }
    };
    auto onOutput = [&](const Grid<Paint>& image, bool bloom) {
        out.map = frame.map;
        if (image.size.cells() == 0) {
            return;
        }
        out.image.reset(image.size);
        for (std::size_t k = 0; k < image.cells.size(); ++k) {
            const Paint& p = image.cells[k];
            out.image.cells[k] = bloom ? Rgba{p.bloom.r, p.bloom.g, p.bloom.b, 1} : p.colour;
        }
    };
    switch (view) {
    case View::Final:
        onOutput(frame.output, false);
        break;
    case View::Bloom:
        onOutput(frame.output, true);
        break;
    case View::Film:
        onOutput(frame.film, false);
        break;
    case View::Sharp:
        onOutput(frame.sharp, false);
        break;
    case View::Soft:
        onOutput(frame.soft, false);
        break;
    case View::Emission:
        onTransfer([&](int i, int j) {
            const Rgb e = t.image.emission.at(i, j);
            return Rgba{e.r, e.g, e.b, 1};
        });
        break;
    case View::Coverage:
        onTransfer([&](int i, int j) { return grey(t.coverage.at(i, j)); });
        break;
    case View::Density:
        onTransfer([&](int i, int j) {
            const float rho = t.density.at(i, j);
            return grey(rho / (1 + rho));
        });
        break;
    case View::Transmittance:
        onTransfer([&](int i, int j) { return grey(t.image.transmittance.at(i, j)); });
        break;
    case View::Light:
        onTransfer([&](int i, int j) {
            if (frame.light.size.cells() == 0) {
                return Rgba{0, 0, 0, 1};
            }
            const Rgb l = frame.light.at(i, j);
            return Rgba{l.r, l.g, l.b, 1};
        });
        break;
    case View::Velocity:
        onTransfer([&](int i, int j) {
            const WorldPoint v = medium ? medium->velocityAt(t.map.cellCentre(i, j)) : WorldPoint{};
            const auto channel = [](double c) { return float(std::clamp(.5 + c / 8, 0., 1.)); };
            return Rgba{channel(v.x), channel(v.y), .5f, 1};
        });
        break;
    }
    return out;
}
} // namespace prkos::aether
