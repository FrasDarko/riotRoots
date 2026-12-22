#include "internal.hpp"
#include "prkos/core/localSeed.hpp"
#include "prkos/procgen/vegetation/assembly.hpp"
#include "prkos/procgen/vegetation/field.hpp"
#include <stdexcept>

namespace prkos::vegetation {
namespace {
Rgb tint(Rgb base, double brightness) {
    for (auto& c : base) {
        c = float(unit(c * brightness));
    }
    return base;
}
struct Brush {
    Mesh mesh;
    const Form& form;
    bool reduced;
    double arc = 0, phase = -1;
    int group = 0;
    double start = 0, end = 1;
    Vertex vertex(Vec2 offset, Rgb rgb, double u = 0, double v = 0, Vec2 slope = {}) const {
        return {float(arc),
                float(section(form, arc)),
                float(offset.x),
                float(offset.y),
                float(start),
                float(end),
                float(phase),
                float(group),
                rgb,
                {float(slope.x), float(slope.y), float(std::sqrt(1 - math::dot(slope, slope)))},
                {float(u), float(v)}};
    }
    void quad(Vertex a, Vertex b, Vertex c, Vertex d) {
        mesh.insert(mesh.end(), {a, b, c, c, d, a});
    }
    void stem(Rgb green) {
        std::array<Vertex, 3> last{};
        const int steps = reduced ? 2 : 6;
        // Share one cross-section at each joint so the outside of a bend never cracks.
        for (int i = 0; i < 4; ++i) {
            for (int j = i ? 1 : 0; j <= steps; ++j) {
                arc = std::lerp(form.arc[i], form.arc[i + 1], double(j) / steps);
                auto delta = form.axis[i + 1] - form.axis[i];
                if (j == steps && i < 3) {
                    delta = form.axis[i + 2] - form.axis[i];
                }
                const Vec2 normal = Vec2{delta.y, -delta.x} * (1 / lengthOf(delta));
                const double t = arc / form.arc.back();
                const auto edge = normal * (form.radius * (1 - .52 * t));
                auto shade = tint(green, .68 + .32 * smooth(t * 3));
                std::array<Vertex, 3> next{
                    vertex(edge * (-1), tint(shade, reduced ? .76 : .48), 0, t, normal * -.72),
                    vertex(edge * .28, tint(shade, 1.18), .64, t),
                    vertex(edge, tint(shade, reduced ? 1.06 : .72), 1, t, normal * .72)};
                if (i || j) {
                    if (reduced) {
                        quad(last[0], last[2], next[2], next[0]);
                    } else {
                        for (int k = 0; k < 2; ++k) {
                            quad(last[k], last[k + 1], next[k + 1], next[k]);
                        }
                    }
                }
                last = next;
            }
        }
    }
    // Both resolutions sample the same outline. The distant one omits the fold between the edges.
    void blade(Vec2 reach, Rgb pigment, double width, double curl, bool petal) {
        const Vec2 side{-reach.y, reach.x};
        const Vec2 normal = side * (1 / lengthOf(side));
        const int steps = reduced ? 4 : 10;
        const int columns = reduced ? 2 : 4;
        std::array<Vertex, 4> last{};
        const auto base = vertex({}, tint(pigment, .42), .5, 0);
        const auto tip = vertex(reach, tint(pigment, 1.21), .5, 1);
        for (int j = 1; j < steps; ++j) {
            double t = double(j) / steps;
            // More samples around a petal's rounded end. Leaves taper to a sharp point.
            if (petal) {
                t = 1 - (1 - t) * (1 - t);
            }
            const double bulge = 4 * t * (1 - t);
            const double bow = curl * bulge;
            const double w =
                petal ? width * std::sqrt(bulge) * (.39 + .86 * t) : width * bulge * (.75 + .5 * t);
            const Vec2 centre = reach * t + side * bow;
            const double light = petal ? .38 + .79 * smooth((t - .12) / .77) : .59 + .56 * smooth(t);
            std::array<Vertex, 4> next;
            next[0] =
                vertex(centre - side * w, tint(pigment, light * (reduced ? .85 : .76)), 0, t, normal * -.61);
            next[columns - 1] = vertex(centre + side * w, tint(pigment, light * 1.04), 1, t, normal * .56);
            if (!reduced) {
                next[1] =
                    vertex(centre - side * (.045 * w), tint(pigment, light * .83), .48, t, normal * -.28);
                next[2] =
                    vertex(centre + side * (.045 * w), tint(pigment, light * 1.23), .52, t, normal * .24);
            }
            for (int k = 0; k < columns - 1; ++k) {
                if (j == 1) {
                    mesh.insert(mesh.end(), {base, next[k + 1], next[k]});
                } else {
                    quad(last[k], last[k + 1], next[k + 1], next[k]);
                }
                if (j == steps - 1) {
                    mesh.insert(mesh.end(), {next[k], next[k + 1], tip});
                }
            }
            last = next;
        }
    }
    void disc(Vec2 centre, double radius, Rgb inside, Rgb outside, int count) {
        const auto middle = vertex(centre, inside);
        for (int j = 0; j < count; ++j) {
            auto edge = [&](int i) {
                return vertex(centre + turn({radius, 0}, 360 * degree * i / count), outside);
            };
            mesh.insert(mesh.end(), {middle, edge(j), edge(j + 1)});
        }
    }
};
Mesh flowerMesh(const Species& s, const Form& f, bool reduced, const Blueprint* input = nullptr,
                std::vector<Organ>* organs = nullptr, std::vector<Assembly::Floret>* florets = nullptr) {
    Brush b{{}, f, reduced};
    auto edit = [&](const std::string& id) {
        if (input) {
            if (auto i = input->edits.find(id); i != input->edits.end()) {
                return i->second;
            }
        }
        return Adjustment{};
    };
    auto record = [&](std::string id, std::string parent, OrganKind kind, int slot, size_t first,
                      Vertex anchor, Vertex tip, Rgb pigment, bool visible = true) {
        if (organs) {
            organs->push_back({std::move(id), std::move(parent), kind, slot, first, b.mesh.size() - first,
                               anchor, tip, pigment, visible});
        }
    };
    auto blade = [&](bool petal, int slot, Vec2 reach, Rgb pigment, double width, double curl) {
        if (!input) {
            b.blade(reach, pigment, width, curl, petal);
            return;
        }
        const auto id = std::string(petal ? "petal." : "leaf.") + std::to_string(slot);
        auto e = edit(id);
        auto head = petal ? edit("head") : Adjustment{};
        reach = turn(reach, e.angle * degree + head.angle * degree) * (head.length * e.length);
        pigment = e.pigment.value_or(head.pigment.value_or(pigment));
        const auto& surface = e.surface ? *e.surface : input->leaves;
        if (!petal && surface.anatomy.type != construction::Venation::None) {
            // Instance variation affects both projections and leaves shared maps intact.
            const double plant = localSeed(s.seed, {u"foliage"}) / double(UINT32_MAX) - .5;
            const double leaf = localSeed(s.seed, {u"blade", slot}) / double(UINT32_MAX) - .5;
            reach = turn(reach, leaf * .065) * (1 + .045 * plant + .055 * leaf - .045 * b.start);
            pigment = tint(pigment, 1 + .065 * plant + .035 * leaf + .045 * (b.start - .5));
        }
        auto first = b.mesh.size();
        if (e.visible) {
            b.blade(reach, pigment, width * e.width * head.width, curl, petal);
        }
        record(id, petal ? "head" : "stem", petal ? OrganKind::Petal : OrganKind::Leaf, slot, first,
               b.vertex({}, pigment), b.vertex(reach, pigment, .5, 1), pigment, e.visible);
    };
    const auto key = genotype(s);
    auto stemColour = edit("stem").pigment.value_or(s.leaf);
    auto root = b.vertex({}, stemColour);
    b.stem(stemColour);
    record("stem", "", OrganKind::Stem, 0, 0, root, b.vertex({}, stemColour), stemColour);
    for (const auto& leaf : f.branches) {
        b.group = leaf.node;
        b.phase = leaf.phase;
        b.arc = leaf.arc;
        b.start = b.arc / f.arc.back();
        b.end = std::min(1., b.start + .13);
        const double light = .86 + .28 * (localSeed(key, {u"pigment", leaf.node}) / double(UINT32_MAX));
        const double arch = localSeed(key, {u"arch", leaf.node}) / double(UINT32_MAX);
        // The widest part is below .163 of the length. Leave room for the arch inside the .22 capsule.
        blade(false, leaf.node, leaf.reach, tint(s.leaf, light), .16,
              (leaf.node % 2 ? -1 : 1) * (.012 + .043 * arch));
    }
    b.group = 33;
    b.arc = f.arc.back();
    b.phase = -1;
    b.start = .8;
    b.end = .92;
    auto anchor = b.vertex({}, s.petal);
    record("head", "stem", OrganKind::Head, 0, b.mesh.size(), anchor, anchor,
           edit("head").pigment.value_or(s.petal));
    const double r = f.flowerRadius;
    auto layout =
        input && input->bloom ? petalLayout(*input->bloom, s.petals, s.seed) : std::vector<Placement>{};
    for (int j = 0; j < s.petals; ++j) {
        auto noise = [&](int channel) { return localSeed(key, {u"petal", j, channel}) / double(UINT32_MAX); };
        b.start = .8 + .05 * noise(0);
        b.end = .97 + .03 * noise(1);
        // Let the breeze travel around the head. Neighbouring petals move together with a small lag.
        b.phase = 360 * degree * (j + .35 * noise(5)) / s.petals;
        auto reach = turn({0, r * (.83 + .15 * noise(2))}, (j + .13 * noise(3)) * 360 * degree / s.petals);
        double overlap = 1;
        if (!layout.empty()) {
            reach = layout[j].direction * r;
            overlap = layout[j].width;
            b.phase = layout[j].phase;
        }
        blade(true, j + 1, reach, tint(s.petal, .9 + .2 * noise(4)), overlap * std::min(.34, 2.4 / s.petals),
              .015 + .045 * noise(6));
        if (organs && !layout.empty()) {
            organs->back().widthScale = overlap;
            organs->back().depth = r * layout[j].depth;
        }
    }
    b.phase = -1;
    b.start = .8;
    b.end = .92;
    const auto centreStart = b.mesh.size();
    auto centreEdit = edit("centre");
    const bool composed = input && input->centre.has_value();
    if (composed) {
        const auto& c = *input->centre;
        const auto pigment = centreEdit.pigment.value_or(Rgb{1, .63f, .1f});
        const double radius = r * .31;
        auto stamens = stamenLayout(c, s.seed);
        if (reduced) {
            b.disc({}, radius * .9, pigment, tint(pigment, .68), 10);
        } else {
            for (const auto& stamen : stamens) {
                const auto a = stamen.base * radius, end = stamen.tip * radius;
                const auto side = turn(end - a, 90 * degree) * .035;
                b.quad(b.vertex(a - side, pigment), b.vertex(a + side, pigment),
                       b.vertex(end + side, pigment), b.vertex(end - side, pigment));
                b.disc(end, radius * .06, tint(pigment, 1.65), pigment, 7);
            }
        }
        b.disc({}, radius * c.pistil, c.colour, tint(c.colour, .62), reduced ? 8 : 24);
    } else if (reduced) {
        b.disc({}, r * .31, {1, .84f, .32f}, {.87f, .38f, .07f}, 8);
    } else {
        b.disc({}, r * .31, {1, .63f, .1f}, {.36f, .11f, .06f}, 24);
        for (int i = 0; i < 38; ++i) {
            double distance = std::sqrt(i / 38.);
            auto centre = turn({0, r * .27 * distance}, i * 137.5 * degree);
            if (florets) {
                auto colour = centreEdit.pigment.value_or(Rgb{1, .85f, .28f});
                auto offset = centre * centreEdit.length;
                florets->push_back(
                    {b.vertex(offset, colour),
                     b.vertex(offset + Vec2{r * (.046 - .017 * distance) * centreEdit.length, 0}, colour)});
            }
            b.disc(centre, r * (.046 - .017 * distance), {1, .94f, .55f},
                   tint({1, .61f, .09f}, 1.16 - .42 * distance), 5);
        }
    }
    const auto inner = composed && input->bloom ? input->bloom->envelope.back() : math::Vec3{};
    const double centreY = inner.y * r;
    for (size_t j = centreStart; input && j < b.mesh.size(); ++j) {
        auto& v = b.mesh[j];
        v.x *= float(centreEdit.length);
        v.y = v.y * float(centreEdit.length) + float(centreY);
        if (centreEdit.pigment && !composed) {
            v.colour = tint(*centreEdit.pigment, v.colour[0]);
        }
    }
    record("centre", "head", OrganKind::Centre, 0, centreStart, b.vertex({0, centreY}, s.petal),
           b.vertex({0, centreY + r * .31 * centreEdit.length}, s.petal, .5, 1),
           centreEdit.pigment.value_or(Rgb{1, .63f, .1f}));
    if (organs) {
        organs->back().depth = r * inner.z;
    }
    return std::move(b.mesh);
}
} // namespace
std::vector<Stamen> stamenLayout(const FlowerCentre& c, std::uint32_t seed) {
    if (c.stamens < 1 || c.stamens > 64 || !(c.pistil >= .18 && c.pistil <= .65) ||
        !std::ranges::all_of(c.colour, [](float x) { return x >= 0 && x <= 1; })) {
        throw std::invalid_argument("Invalid flower centre");
    }
    std::vector<Stamen> result;
    result.reserve(c.stamens);
    for (int i = 0; i < c.stamens; ++i) {
        const auto noise = [&](int k) { return localSeed(seed, {u"stamen", i, k}) / double(UINT32_MAX); };
        const auto angle = (i + .36 * noise(0)) * 360 * degree / c.stamens;
        const auto reach = std::max(c.pistil + .06, .62 + .32 * noise(1));
        result.push_back(
            {turn({0, c.pistil * .78}, angle), turn({0, reach}, angle + (noise(2) - .5) * 12 * degree)});
    }
    return result;
}
std::vector<Placement> petalLayout(const Bloom& bloom, int count, std::uint32_t seed) {
    if (bloom.layers.empty() || bloom.layers.size() > 8 ||
        !(bloom.openness >= 0 && bloom.openness <= 1 && bloom.variation >= 0 && bloom.variation <= .5)) {
        throw std::invalid_argument("Invalid bloom envelope");
    }
    std::array<construction::AxisPoint, 3> points{};
    for (size_t i = 0; i < points.size(); ++i) {
        auto v = bloom.envelope[i];
        if (!(v.x >= .1 && v.x <= 1.5 && std::abs(v.y) <= 1 && std::abs(v.z) <= 1)) {
            throw std::invalid_argument("Invalid bloom control");
        }
        points[i].point = v;
    }
    auto curve = construction::hermite(points);
    std::vector<Placement> result;
    for (size_t k = 0; k < bloom.layers.size(); ++k) {
        auto& layer = bloom.layers[k];
        if (layer.count < 1 || layer.count > 32 ||
            !(std::abs(layer.angle) <= 360 && layer.length >= .25 && layer.length <= 1.5 &&
              layer.overlap >= .2 && layer.overlap <= 2 && std::abs(layer.tilt) <= 85 &&
              std::abs(layer.height) <= 1)) {
            throw std::invalid_argument("Invalid whorl");
        }
        for (int j = 0; j < layer.count; ++j) {
            int slot = int(result.size());
            if (slot >= count) {
                throw std::invalid_argument("Too many petal slots");
            }
            auto variation = [&](int channel) {
                return bloom.variation *
                       (2. * localSeed(seed, {u"whorl", slot, channel}) / double(UINT32_MAX) - 1);
            };
            double t = bloom.spiral ? double(slot) / std::max(1, count - 1)
                                    : double(k) / double(std::max(size_t(2), bloom.layers.size()) - 1);
            auto v = t < .5 ? curve[0].point(2 * t) : curve[1].point(2 * t - 1);
            double angle =
                (layer.angle + (bloom.spiral ? 137.507764 * slot : j * 360. / layer.count)) * degree +
                variation(0);
            double tilt = layer.tilt * degree;
            double radial = layer.length * v.x * (1 + variation(1)) * bloom.openness;
            auto d = turn({0, radial}, angle);
            d.y = d.y * std::cos(tilt) + layer.height + v.y + layer.length * (1 - bloom.openness);
            result.push_back({d, layer.overlap * (1 + variation(2)),
                              v.z + radial * std::cos(angle) * std::sin(tilt) + variation(3) * .25, angle});
        }
    }
    if (int(result.size()) != count) {
        throw std::invalid_argument("Petal count differs from whorls");
    }
    return result;
}
const Organ* Assembly::find(const std::string& id) const {
    auto it = std::ranges::find(organs, id, &Organ::id);
    return it == organs.end() ? nullptr : &*it;
}
const Organ* Assembly::pick(Vec2 point, const Pose& pose) const {
    auto side = [&](Vec2 a, Vec2 b) { return (b.x - a.x) * (point.y - a.y) - (b.y - a.y) * (point.x - a.x); };
    for (auto it = organs.rbegin(); it != organs.rend(); ++it) {
        for (size_t k = it->first; k < it->first + it->count; k += 3) {
            auto a = deform(mesh[k], pose), b = deform(mesh[k + 1], pose), c = deform(mesh[k + 2], pose);
            auto x = side(a, b), y = side(b, c), z = side(c, a);
            if (std::abs(x + y + z) > 1e-14 &&
                ((x >= 0 && y >= 0 && z >= 0) || (x <= 0 && y <= 0 && z <= 0))) {
                return &*it;
            }
        }
    }
    return nullptr;
}
Assembly assemble(const Blueprint& input, bool reduced, std::span<const construction::Material> materials) {
    validate(input.species);
    auto selection = resolve(input.species, {});
    if (!selection.best()) {
        throw std::invalid_argument("No open-ground form");
    }
    Assembly result;
    result.form = *selection.best();
    for (const auto& [id, e] : input.edits) {
        if (!(e.length >= .35 && e.length <= 1.65 && e.width >= .3 && e.width <= 2 &&
              std::abs(e.angle) <= 180) ||
            (e.pigment && !std::ranges::all_of(*e.pigment, [](float c) { return c >= 0 && c <= 1; }))) {
            throw std::invalid_argument("Invalid organ parameters");
        }
        if ((id == "stem" || id == "head" || id == "centre") && !e.visible) {
            throw std::invalid_argument("Required organ hidden");
        }
    }
    result.mesh = flowerMesh(input.species, result.form, reduced, &input, &result.organs, &result.florets);
    for (const auto& [id, e] : input.edits) {
        if (!result.find(id)) {
            throw std::invalid_argument("Missing organ: " + id);
        }
    }
    if (!materials.empty()) {
        for (const auto& part : result.organs) {
            if (part.kind != OrganKind::Petal && part.kind != OrganKind::Leaf) {
                continue;
            }
            const auto e = input.edits.find(part.id);
            const auto& r = e != input.edits.end() && e->second.surface ? *e->second.surface
                            : part.kind == OrganKind::Petal             ? input.petals
                                                                        : input.leaves;
            if (r.stack.empty() && r.anatomy.type == construction::Venation::None) {
                continue;
            }
            construction::validateParameters(r);
            const auto material = std::ranges::find(materials, r.material, &construction::Material::id);
            if (material == materials.end()) {
                throw std::invalid_argument("Unknown surface material");
            }
            for (size_t j = part.first; j < part.first + part.count; ++j) {
                auto& v = result.mesh[j];
                // Reduced blades have only edge vertices. Sample inside each half of the blade.
                const float u = reduced ? .25f + .5f * v.uv[0] : v.uv[0];
                auto c = construction::surfaceColour(*material, r, {}, u, v.uv[1]);
                for (size_t k = 0; k < 3; ++k) {
                    v.colour[k] *= c[k];
                }
            }
        }
    }
    return result;
}
Mesh bake(const Species& s, const Form& f) {
    return flowerMesh(s, f, false);
}
Mesh bakeReduced(const Species& s, const Form& f) {
    return flowerMesh(s, f, true);
}
Library makeLibrary(std::span<const Species> species) {
    Library library;
    for (const auto& s : species) {
        auto selection = resolve(s, {});
        if (auto* f = selection.best()) {
            double reach = f->arc.back() + std::max({s.flowerRadius, s.leafLength * 1.5, s.radius});
            library.flowers.push_back({s, *f, bake(s, *f), bakeReduced(s, *f), reach});
        } else {
            throw std::runtime_error("No open-ground form for " + s.id);
        }
    }
    return library;
}
double limitedAngle(double raw, double left, double right) {
    const double limit = raw < 0 ? left : right;
    if (limit <= .00001) {
        return 0;
    }
    const double t = std::abs(raw) / limit;
    return t <= .8 ? raw : std::copysign(limit * (1 - .04 / (t - .6)), raw);
}
Pose animate(const Form& f, Frame frame) {
    frame.wind = std::clamp(frame.wind, -1., 1.);
    const double t = frame.seconds;
    const double gust = std::max(0., std::sin(t * 2.2));
    double wind = frame.wind * (.35 * std::sin(t * .7) + .15 * std::sin(t * 1.3) +
                                .65 * gust * gust * gust * gust + .12 * std::sin(t * 2.7));
    const double angle = limitedAngle(wind * std::max(f.left, f.right) + frame.contact, f.left, f.right);
    Pose pose;
    const auto axis = bent(f, angle);
    for (int i = 0; i < 4; ++i) {
        auto d = axis[i + 1] - axis[i];
        double a = angle * fraction(i);
        pose.joints[i] = {float(axis[i].x), float(axis[i].y), float(d.x), float(d.y)};
        pose.spans[i] = {float(f.arc[i]), float(f.arc[i + 1] - f.arc[i]), float(std::cos(a)),
                         float(std::sin(a))};
    }
    pose.clock = {float(smooth(frame.growth / .8) * f.arc.back()), float(unit(frame.growth)), float(t),
                  float(flutter * std::abs(frame.wind))};
    return pose;
}
Vec2 deform(const Vertex& v, const Pose& p) {
    const auto [tip, growth, t, amplitude] = p.clock;
    // Unreached sections must collapse onto the moving tip, even before their own segment starts.
    int index = int(v.segment);
    while (index > 0 && tip < p.spans[index][0]) {
        --index;
    }
    const auto& j = p.joints[index];
    const auto& span = p.spans[index];
    const double u = unit((std::min(v.arc, tip) - span[0]) / span[1]);
    Vec2 pivot{j[0] + u * j[2], j[1] + u * j[3]};
    const double length = p.spans[3][0] + p.spans[3][1];
    double k = v.group == 0 ? smooth((tip - v.arc) / (.03 * length))
                            : smooth(((v.group == 33 ? growth : tip / length) - v.start) / (v.end - v.start));
    auto o = turn({v.x * k, v.y * k}, v.phase < 0 ? 0 : amplitude * std::sin(t * 5 + v.phase) * v.uv[1]);
    if (v.arc == 0) {
        return pivot + o;
    }
    return pivot + Vec2{o.x * span[2] + o.y * span[3], o.y * span[2] - o.x * span[3]};
}
} // namespace prkos::vegetation
