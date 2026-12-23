#include "moisture.hpp"

#include "prkos/procgen/terrain/core.hpp"
#include "prkos/procgen/terrain/jsMath.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <tuple>

namespace prkos::terrain::paint::moisture {
namespace {
using core::clamp;
using core::lerp;
using core::smoothstep;
using visual::N;
constexpr double pitch = 0.25; // Spacing of the vertical sections, metres.
constexpr double cellSize = 0.6;
constexpr double edgeReach = 0.19; // Broken edge, drying line and largest pixel filter.
constexpr double margin = edgeReach + 0.07; // Also include the shared displacement of the paths.
enum Channel : std::uint32_t { supply = 171, joints, veil, thread, edge, glimmer, soak, drift };

struct Outlet {
    double x{}, y{}, slope{}, end{}, flow{};
};

struct Node {
    double x, y, radius, flow;
};

int cell(double x) {
    return visual::latticeIndex(x / cellSize);
}

std::uint64_t key(int x, int y) {
    return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(x)) << 32) | static_cast<std::uint32_t>(y);
}

// Store a segment once. A pixel only visits the short list in its own cell, including
// the edge filter of the next cell. The grid stays sparse across tunnels and empty ground.
void connect(Field& field, int kind, Node a, Node b) {
    const double dx = b.x - a.x, dy = b.y - a.y;
    const double length2 = dx * dx + dy * dy;
    if (length2 < 1e-10) {
        return;
    }
    const auto index = static_cast<std::uint32_t>(field.segments.size());
    field.segments.push_back({a.x, a.y, dx, dy, 1 / length2, a.radius, b.radius - a.radius,
                              a.flow, b.flow - a.flow, kind});
    const double pad = margin + std::max(a.radius, b.radius);
    const int right = cell(std::max(a.x, b.x) + pad), bottom = cell(std::max(a.y, b.y) + pad);
    for (int x = cell(std::min(a.x, b.x) - pad); x <= right; ++x) {
        for (int y = cell(std::min(a.y, b.y) - pad); y <= bottom; ++y) {
            field.cells[key(x, y)].push_back(index);
        }
    }
}

// Cut a volume on world-aligned vertical lines. Signed winding keeps overlapping caps together
// and opens the empty spans inside arches. No storage for the empty world between formations.
using Cuts = std::map<int, std::vector<std::pair<double, int>>>;
Cuts sections(const scene::Volume& volume, const visual::WorldFrame& frame) {
    Cuts cuts;
    for (const auto& ring : volume.rings) {
        if (ring.size() < 6) {
            continue;
        }
        for (size_t j = ring.size() - 2, i = 0; i < ring.size(); j = i, i += 2) {
            const double a = frame.xM(ring[j]), b = frame.xM(ring[i]);
            const double start = std::ceil(std::min(a, b) / pitch);
            const double stop = std::ceil(std::max(a, b) / pitch);
            for (double k = start; k < stop; ++k) {
                const double t = (k * pitch - a) / (b - a);
                cuts[visual::latticeIndex(k)].emplace_back(frame.yM(lerp(ring[j + 1], ring[i + 1], t)),
                                                           b > a ? 1 : -1);
            }
        }
    }
    return cuts;
}

// A smaller run must start on an existing wet edge. It has its own reach and narrows
// as it loses water. The rounded end retains a narrow mark after the stream dries up.
void trickle(Field& out, int kind, Node p, double end, core::Mulberry32& random) {
    const double start = p.y;
    if (end - start < 0.10) {
        return;
    }
    const double radius = p.radius;
    const double flow = p.flow;
    const double lean = 0.13 * (random() - 0.5);
    while (p.y < end) {
        const double y = std::min(end, p.y + 0.11 + 0.28 * random());
        const double x = p.x + (y - p.y) * (lean + 0.31 * (random() - 0.5));
        const double left = 1 - smoothstep(0.42, 1, (y - start) / (end - start));
        const double r = radius * (0.68 + 0.60 * random()) * (0.24 + 0.76 * left);
        const Node next{x, y, r, flow * left};
        connect(out, kind, p, next);
        p = next;
    }
}

// Probe the same grooves as the painter at a fixed footprint. At a ledge the flow spreads
// sideways along the bed and resumes its fall at a low point. Depth and zoom never reseed it.
void trace(Field& out, int kind, const ochre::Look& look, Outlet run, bool cap) {
    const auto section = [&](double x, double y) {
        return look.masks(out.frame.xUnits(x), out.frame.yUnits(y), 1, ochre::Part::Rock, {});
    };
    core::Mulberry32 random(core::ihash(std::round(run.x / pitch), std::round(run.y / pitch), out.seed));
    if (!cap) {
        run.y -= clamp(section(run.x, run.y).jointM, -0.10, 0.10);
    }
    const double flow = 0.48 + 0.52 * smoothstep(0.41, 0.86, run.flow);
    const double end = std::min(run.end, run.y + 0.55 + 5.8 * flow * flow);
    const double width = (0.32 + 0.34 * random()) * flow;

    const auto ledge = [&](Node p, bool primary, double span) {
        Node low = p;
        for (const int side : {-1, 1}) {
            const double length = span * (0.10 + 1.07 * random());
            Node last = p;
            for (double d = 0.12; d < length + 0.12; d += 0.12) {
                const double t = std::min(1.0, d / length);
                const double x = p.x + side * t * length;
                double y = last.y + (x - last.x) * run.slope;
                if (primary) {
                    const double offset = section(x, y).jointM;
                    if (std::abs(offset) > 0.14) {
                        break;
                    }
                    y -= clamp(offset, -0.055, 0.055);
                } else {
                    y += 0.038 * (random() - 0.5);
                }
                if (y > end) {
                    break;
                }
                const double taper = 1 - t * t;
                const Node next{x, y, p.radius * taper * (0.62 + 0.52 * random()), p.flow * taper};
                connect(out, kind, last, next);
                if (next.y > low.y && t < 0.75 && std::abs(x - run.x) < 0.38) {
                    low = next;
                }
                // The wet sheet breaks into unequal streaks below the lip.
                if (t < 0.88 && random() < 0.40) {
                    const double reach = (0.11 + 1.32 * random()) * p.flow;
                    const double r = std::min(reach * 0.35, 0.035 + 0.21 * random());
                    trickle(out, kind, {x, y, r, 0.49 * next.flow}, std::min(end, y + reach), random);
                }
                last = next;
            }
        }
        return low;
    };

    Node p = ledge({run.x, run.y, 0.065 + 0.09 * flow, flow}, !cap, 0.58 + 0.91 * flow);
    double nextShelf = p.y + 0.32;
    while (p.y < end) {
        double y = std::min(end, p.y + 0.14 + 0.31 * random());
        const double lean = 0.31 * (random() - 0.5) + 0.10 * run.slope;
        bool turn = false, primary = false;
        for (double at = std::max(nextShelf, p.y + 0.025); at < y && at < end - 0.18; at += 0.025) {
            const auto m = section(p.x + lean * (at - p.y), at);
            primary = std::abs(m.jointM) < 0.020;
            if (primary || m.groove > 0.39) {
                y = at;
                turn = true;
                break;
            }
        }
        const double x = p.x + lean * (y - p.y);
        const double t = clamp((y - run.y) / (end - run.y), 0, 1);
        const double left = 1 - smoothstep(0.14, 1, t);
        const double taper = end == run.end ? 1 - 0.56 * t : 1 - 0.82 * smoothstep(0.76, 1, t);
        const double radius = width * (0.65 + 0.55 * random()) * (1 - 0.43 * t) * taper;
        Node next{x, y, radius, flow * (0.28 + 0.72 * left)};
        connect(out, kind, p, next);
        if (turn) {
            const double span = (primary ? 0.87 : 0.37) * (0.4 + random()) * (0.52 + left);
            next.radius = std::min(radius, 0.06 + 0.09 * left);
            next = ledge(next, primary, span);
            nextShelf = next.y + 0.54;
        } else if (radius > 0.09 && random() < 0.33) {
            const double dx = (random() < 0.5 ? -1 : 1) * radius * 0.97;
            trickle(out, kind, {x + dx, y, 0.46 * radius, 0.53 * next.flow},
                    std::min(end, y + 0.25 + 1.20 * random()), random);
        }
        p = next;
    }
}

// Search a short stretch of a bed for an outlet. Prefer a low joint with permeable rock
// above a harder layer. The cap itself can also feed a run on the wall underneath it.
void collect(Field& out, const scene::Scene& scene, const scene::Volume& volume, const ochre::Look& look) {
    using Key = std::tuple<int, std::uint32_t, int>;
    std::map<Key, Outlet> outlets;
    auto cuts = sections(volume, out.frame);
    for (auto& [column, hits] : cuts) {
        std::sort(hits.begin(), hits.end());
        const double x = column * pitch;
        int winding = 0;
        double top = 0;
        for (const auto& [bottom, turn] : hits) {
            if (winding == 0) {
                top = bottom;
            }
            winding += turn;
            if (winding != 0 || bottom - top < 0.7) {
                continue;
            }
            for (int step = 0; ; ++step) {
                const double y = top + 0.10 + step * pitch;
                if (y >= bottom) {
                    break;
                }
                const auto bed = scene.bedding.at(out.frame.xUnits(x), out.frame.yUnits(y));
                if (bed.surface < 0) {
                    continue;
                }
                const bool cap = step == 0;
                const double depth = bed.t - bed.layerTop;
                if (!cap && (bed.layer == 0 || depth >= pitch)) {
                    continue;
                }
                const double origin = cap ? top + 0.68 : y - depth;
                if (origin > bottom - 0.35 || (!cap && origin < top + 0.65)) {
                    continue;
                }
                const int layer = cap ? -1 : bed.layer;
                const auto hard = [&](int k) {
                    return visual::U(bed.seed, k, 0, visual::VisualChannels::layerHardness);
                };
                const double trap = cap ? 0.12 : hard(layer) - hard(layer - 1);
                const double flow = 0.55 * N(bed.seed, x / 3.6, layer, supply) +
                                    0.27 * N(bed.seed, x / 0.6, layer, joints) + 0.21 * trap +
                                    0.13 * (1 - smoothstep(0, 38, std::abs(bed.slopeDeg)));
                if (flow < 0.41) {
                    continue;
                }
                const int basin = visual::latticeIndex(x / (cap ? 5.0 : 3.5));
                Outlet& best = outlets[{basin, bed.seed, layer}];
                if (best.flow == 0 || flow + 0.12 * (origin - best.y) > best.flow) {
                    best = {x, origin, bed.slopeDeg * (jsm::PI / 180), bottom, flow};
                }
            }
        }
    }
    for (const auto& [id, run] : outlets) {
        trace(out, volume.kind, look, run, std::get<2>(id) < 0);
    }
}
} // namespace

Field prepare(const scene::Scene& scene, const ochre::Look& look, double strength) {
    Field field;
    field.strength = strength;
    field.frame = {scene.visual.originM[0], scene.visual.originM[1]};
    field.seed = scene.noiseSeed;
    for (const auto& volume : scene.volumes) {
        collect(field, scene, volume, look);
    }
    return field;
}

// All branches share a continuous displacement in rock coordinates. Union their distances
// before shading to keep the drying line on the outside of the wet area, never across a fork.
Sample sample(const Field& field, double x, double y, int kind, double shelter, const ochre::Masks& rock,
              double pixelM, double strength) {
    const double u = field.frame.xM(x), v = field.frame.yM(y);
    const auto seed = field.seed;
    // Shelter changes the general tone without drawing a separate wet front.
    const double shade = 0.59 * shelter + 0.32 * rock.wet + 0.36 * (N(seed, u / 3.9, v / 4.8, soak) - 0.5);
    const double ambient = clamp(shade + (kind == scene::KIND.RECESS ? 0.27 : 0.095), 0, 0.82);
    const auto bucket = field.cells.find(key(cell(u), cell(v)));
    if (bucket == field.cells.end()) {
        return {ambient * strength};
    }
    const double grain = N(seed, u / 0.15, v / 0.19, edge) - 0.5;
    const double fibre = N(seed, u / 0.12, v / 0.57, thread) - 0.5;
    const double px = u + 0.076 * (N(seed, u / 0.52, v / 0.41, drift) - 0.5) + 0.031 * grain;
    const double py = v + 0.058 * fibre + 0.023 * grain;
    double inside = -1, film = -1, flow = 0, filmWidth = 0, facing = 0;
    for (const auto index : bucket->second) {
        const auto& s = field.segments[index];
        if (s.kind != kind) {
            continue;
        }
        const double dx = px - s.x, dy = py - s.y;
        const double t = clamp((s.dx * dx + s.dy * dy) * s.inverseLengthSquared, 0, 1);
        const double ax = dx - t * s.dx, ay = dy - t * s.dy;
        const double radius = s.radius + t * s.dr;
        const double distance2 = ax * ax + ay * ay;
        if (distance2 > (radius + margin) * (radius + margin)) {
            continue;
        }
        const double distance = std::sqrt(distance2);
        inside = std::max(inside, radius - distance);
        const double power = s.flow + t * s.df;
        const double width = std::min(radius, 0.007 + 0.038 * power);
        if (width - distance > film) {
            film = width - distance;
            flow = power;
            filmWidth = width;
            facing = s.dx * ay - s.dy * ax >= 0 ? 1 : 0.14;
        }
    }
    if (inside < -edgeReach) {
        return {ambient * strength};
    }
    // Small chips affect the contour only. Keep even a very narrow trickle connected.
    const double fine = (1 - smoothstep(0.016, 0.055, pixelM)) *
                        (1 - smoothstep(0.12, edgeReach, std::abs(inside)));
    const double grit = fine > 0 ? fine * (N(seed, u / 0.047, v / 0.041, veil) - 0.5) : 0;
    const double chips = 0.102 * fibre + 0.046 * grain + 0.040 * grit;
    const double border = inside + chips * smoothstep(0, 0.15, inside - film);
    const double feather = clamp(0.58 * pixelM, 0.003, 0.075);
    const auto line = [feather](double d, double halfWidth) {
        return std::min(clamp((halfWidth + feather - std::abs(d)) / (2 * feather), 0, 1),
                        halfWidth / feather);
    };
    const double wet = smoothstep(-feather, feather, border);
    const double body = 0.43 + 0.34 * smoothstep(0.01, 0.22, border) + 0.27 * fibre + 0.08 * grain;
    const double damp = ambient + (1 - ambient) * wet * body;
    const double water = wet * flow * line(film - filmWidth, filmWidth);
    const double edgeDark = line(border - 0.011, 0.011) * (0.70 + 0.35 * grain);
    const double salt = smoothstep(0.44, 0.74, 0.46 + fibre + 0.43 * grain + 0.45 * grit);
    const double stain = salt * line(border + 0.009 + 0.013 * salt, 0.003 + 0.002 * grain);
    double glint = 0;
    if (wet > 0 && pixelM < 0.11) {
        const double sheen = smoothstep(0.47, 0.82, N(seed, u / 0.17, v / 0.11, glimmer) + 0.25 * grain);
        const double lip = std::max(0.0, -rock.bedY);
        glint = wet * sheen * (1 - smoothstep(0.035, 0.11, pixelM)) *
                (facing * flow * line(film - 0.008, 0.012) + 0.24 * water * water + 0.39 * lip);
    }
    return {damp * strength, water * strength, stain * strength, glint * strength, edgeDark * strength};
}

void apply(Colour& colour, const Sample& wet) {
    // Saturation darkens the pigment while retaining its hue. Small reflections of the sky
    // are confined to exposed wet lips and the thinnest running film.
    const double water = wet.water;
    const double damp = wet.damp;
    const double luma = 0.2126 * colour[0] + 0.7152 * colour[1] + 0.0722 * colour[2];
    const double film = (1 - 0.42 * water) * (1 - 0.31 * wet.edge);
    const double sky = 0.14 * luma * damp;
    const double rim = 0.13 * wet.stain * (1 - water);
    const double light = 0.55 * wet.glint;
    colour[0] = clamp(colour[0] * (1 - 0.68 * damp) * film + 0.22 * sky + rim + 0.85 * light, 0, 1);
    colour[1] = clamp(colour[1] * (1 - 0.53 * damp) * film + 0.78 * sky + 0.85 * rim + 0.96 * light, 0, 1);
    colour[2] = clamp(colour[2] * (1 - 0.38 * damp) * film + sky + 0.52 * rim + light, 0, 1);
}
} // namespace prkos::terrain::paint::moisture
