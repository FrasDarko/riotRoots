#include "prkos/render/flowerModel.hpp"
#include "prkos/procgen/vegetation/assemblyModels.hpp"
#include <algorithm>
#include <cmath>
#include <deque>

namespace prkos::paint {
namespace {
using Matrix = prkos::model::JointMatrix;
using Handle = prkos::paint::ModelHandle;
using Kind = veg::OrganKind;
using Vec = veg::Vec2;
// Preserve the original last-wins rule inside a folded sheet as well as between organs.
// Swap triangles, keeping the winding of each one. The upload is shared across all instances.
void reverseTriangles(prkos::model::Model& mesh) {
    for (const auto& part : mesh.parts) {
        auto first = mesh.indices.begin() + part.firstIndex;
        auto end = first + part.indexCount;
        for (size_t i = 0; i < part.indexCount / 6; ++i) {
            end -= 3;
            std::swap_ranges(first, first + 3, end);
            first += 3;
        }
    }
}
bool hit(const std::vector<build::FlatVertex>& mesh, Vec p) {
    auto side = [&](Vec a, Vec b) { return (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x); };
    for (size_t i = 0; i < mesh.size(); i += 3) {
        auto a = mesh[i].point, b = mesh[i + 1].point, c = mesh[i + 2].point;
        if (side(a, b) >= 0 && side(b, c) >= 0 && side(c, a) >= 0) {
            return true;
        }
    }
    return false;
}
} // namespace
FlowerModel::~FlowerModel() {
    if (!library.hasGpu()) {
        return;
    }
    for (auto h : {stem, core, grain, centreMeshes[0].handle, centreMeshes[1].handle}) {
        if (h) {
            library.models().releaseModel(h);
        }
    }
    for (const auto& m : models) {
        library.models().releaseModel(m.full);
        library.models().releaseModel(m.coarse);
    }
}
void FlowerModel::prepare(const veg::Blueprint& next, const veg::Assembly& full) {
    std::optional<CentreKey> key;
    if (next.centre) {
        key = CentreKey{*next.centre, next.species.seed, full.find("centre")->pigment};
    }
    if (centreKey != key) {
        for (auto& m : centreMeshes) {
            if (m.handle) {
                library.models().releaseModel(m.handle);
                m = {};
            }
        }
        centreKey = key;
    }
    // Group matching materials once per edit. Zoom only changes the largest
    // visible footprint in each group, independent of geometry or organ tint.
    mapGroups.clear();
    surfaceUses.clear();
    bool reverse = next.bloom && full.find("centre")->depth >= 0;
    for (size_t i = 0; i < full.organs.size(); ++i) {
        const auto& organ = full.organs[i];
        if (!organ.visible || (organ.kind != Kind::Petal && organ.kind != Kind::Leaf)) {
            continue;
        }
        const auto e = next.edits.find(organ.id);
        const auto& r = e != next.edits.end() && e->second.surface ? *e->second.surface
                        : organ.kind == Kind::Petal                ? next.petals
                                                                   : next.leaves;
        reverse = reverse && r.layers.opacity == 1;
        auto material = build::mapRecipe(r);
        auto it = std::ranges::find(mapGroups, material, &MapGroup::key);
        surfaceUses.push_back({i, size_t(it - mapGroups.begin())});
        if (it == mapGroups.end()) {
            mapGroups.push_back({std::move(material)});
        }
    }
    // Find the closest overlapping petal once after an edit. Per-frame work is linear.
    for (auto& use : surfaceUses) {
        const auto& a = full.organs[use.organ];
        if (a.kind != Kind::Petal || !next.bloom) {
            continue;
        }
        double best = -.4;
        for (const auto& other : surfaceUses) {
            const auto& b = full.organs[other.organ];
            if (b.kind != Kind::Petal || b.depth < a.depth || use.organ == other.organ) {
                continue;
            }
            double x = a.tip.x, y = a.tip.y, u = b.tip.x, v = b.tip.y;
            double score = (x * u + y * v) / std::max(1e-10, std::hypot(x, y) * std::hypot(u, v));
            if (score > best) {
                best = score;
                use.neighbour = other.organ;
            }
        }
    }
    // The GPU index order is part of the cached geometry. Changing opacity can change that order.
    if (reverseOpaque != reverse) {
        if (stem) {
            library.models().releaseModel(stem);
            stem = {};
        }
        for (const auto& m : models) {
            library.models().releaseModel(m.full);
            library.models().releaseModel(m.coarse);
        }
        models.clear();
        reverseOpaque = reverse;
    }
}
FlowerModel::Shape& FlowerModel::surface(const build::Recipe& r, int tier) {
    auto i =
        std::ranges::find_if(models, [&](const Shape& m) { return m.tier == tier && sameMesh(m.recipe, r); });
    if (i != models.end()) {
        i->used = true;
        return *i;
    }
    // Sample the rippled rim more densely without changing the reduced mesh.
    const bool rippled =
        r.ruffle.edge > 0 && std::ranges::find(r.order, build::Modifier::Ruffle) != r.order.end();
    const bool lobed =
        r.lobes.depth > 0 && std::ranges::find(r.order, build::Modifier::Lobes) != r.order.end();
    auto data = library.library.prepare(r, library.materials, library.textureTone(),
                                        tier      ? tier
                                        : lobed   ? 32
                                        : rippled ? 56
                                                  : 40,
                                        false);
    auto& painter = library.models();
    Shape shape;
    shape.used = true;
    shape.recipe = r;
    shape.tier = tier;
    for (auto* mesh : {&data.full, &data.reduced}) {
        for (const auto& v : mesh->vertices) {
            shape.overhang =
                std::max({shape.overhang, -double(v.position[1]), double(v.position[1]) - r.length});
            shape.extent = std::max(shape.extent, std::abs(double(v.position[0])));
        }
    }
    shape.fineCount = data.full.triangleCount();
    shape.coarseCount = data.reduced.triangleCount();
    if (tier) {
        shape.outline.reserve(data.reduced.indices.size());
        for (auto index : data.reduced.indices) {
            const auto& v = data.reduced.vertices[index];
            shape.outline.push_back({v.position, v.uv[1] * 4});
            if (v.uv[1] >= 1) {
                shape.tip = v.position;
            }
        }
    } else {
        shape.projected = std::move(data.projected);
    }
    if (tier) {
        veg::bindBlade(data.full);
        veg::bindBlade(data.reduced);
    }
    if (reverseOpaque) {
        reverseTriangles(data.full);
        reverseTriangles(data.reduced);
    }
    shape.full = painter.uploadModel(data.full);
    try {
        shape.coarse = painter.uploadModel(data.reduced);
    } catch (...) {
        painter.releaseModel(shape.full);
        throw;
    }
    return models.emplace_back(std::move(shape));
}
void FlowerModel::begin(double scale) {
    auto& painter = library.models();
    if (!stem) {
        auto stalk = veg::stemModel();
        if (reverseOpaque) {
            reverseTriangles(stalk);
        }
        stem = painter.uploadModel(stalk);
        stemCount = stalk.triangleCount();
    }
    for (auto& m : models) {
        m.used = false;
    }
    detailScale = surfaceSteps.follow(scale);
    triangles = 0;
    selectedTip.reset();
}
const veg::Organ* FlowerModel::append(FlowerBatch& batch, const veg::Blueprint& draft,
                                      const veg::Assembly& plant, const veg::Motion& motion,
                                      const veg::Pose& pose, const FlowerView& view) {
    const auto& [w, h, scale, centrePoint, root, height, lod, low, picking, selection, mouse] = view;
    auto& painter = library.models();
    auto& scene = batch.scene;
    const auto first = scene.size();
    veg::BladePose blade{};

    auto place = [&](Handle handle, Vec origin, double depth, std::span<const Matrix> palette, veg::Rgb rgb,
                     size_t count) {
        auto& stored = batch.palettes.emplace_back();
        std::copy(palette.begin(), palette.end(), stored.begin());
        if (height != 1) {
            for (size_t i = 0; i < palette.size(); ++i) {
                for (auto& coefficient : stored[i]) {
                    coefficient *= height;
                }
            }
        }
        scene.push_back(
            {.model = handle,
             .origin = {root.x + origin.x * height, root.y - origin.y * height},
             .depthM = depth * height,
             .palette = {stored.data(), palette.size()},
             .tint = {build::linearOf(rgb[0]), build::linearOf(rgb[1]), build::linearOf(rgb[2]), 1}});
        triangles += count;
    };
    auto instance = [&](Handle handle, Vec origin, double depth, Matrix matrix, veg::Rgb rgb, size_t count) {
        place(handle, origin, depth, {&matrix, 1}, rgb, count);
    };
    const auto& f = plant.form;
    std::array<Matrix, 5> stemPose;
    for (int i = 0; i < 5; ++i) {
        veg::Vertex v{};
        v.arc = float(f.arc[i]);
        v.segment = float(std::min(i, 3));
        auto p = veg::deform(v, pose);
        float radius = float(f.radius);
        stemPose[i] = {radius, 0, 0, float(p.x), 0, -1, 0, i * .25f - float(p.y), 0, 0, -radius, 0};
    }
    if (pose.clock[0] > 0) {
        place(stem, {}, f.radius, stemPose, plant.find("stem")->pigment, stemCount);
    }
    const veg::Organ* result = nullptr;
    auto edit = [&](const std::string& id) -> const veg::Adjustment& {
        static const veg::Adjustment defaults;
        auto i = draft.edits.find(id);
        return i == draft.edits.end() ? defaults : i->second;
    };
    for (auto& group : mapGroups) {
        group.largest = 0;
    }
    bool blended = false;
    for (auto& use : surfaceUses) {
        use.pixels = 0;
        const auto& n = plant.organs[use.organ];
        bool petal = n.kind == Kind::Petal;
        auto origin = veg::deform(n.anchor, pose);
        auto stage = develop(n, pose);
        auto d = stage.reach;
        double len = std::hypot(d.x, d.y);
        if (len < 1e-6) {
            continue;
        }
        const auto& e = edit(n.id);
        const auto& recipe = e.surface ? *e.surface : petal ? draft.petals : draft.leaves;
        blended |= recipe.layers.opacity < 1;
        const float width = float(n.widthScale * e.width * (petal ? edit("head").width : 1));
        const auto tier = recipe.geometry == "splineSurface"
                              ? build::splineDetail(lod == 2   ? 128.
                                                    : lod == 1 ? 3200.
                                                               : std::hypot(n.tip.x, n.tip.y) * detailScale *
                                                                     std::max(1.f, width))
                              : 0;
        auto& m = surface(recipe, tier);
        const float dx = float(d.x / recipe.length), dy = float(d.y / recipe.length);
        // The entire profile lies inside this rotated rectangle, even after bending.
        const auto halfX =
            w * .5 / scale + std::abs(dy) * width * m.extent + len / recipe.length * m.overhang;
        const auto halfY =
            h * .5 / scale + std::abs(dx) * width * m.extent + len / recipe.length * m.overhang;
        auto middle = origin + d * .5;
        if (std::abs(middle.x - centrePoint.x) > halfX + std::abs(d.x) * .5 ||
            std::abs(middle.y + centrePoint.y) > halfY + std::abs(d.y) * .5) {
            continue;
        }
        const bool coarse = lod == 2 || (lod == 0 && len * scale < 200);
        const Matrix matrix{width * dy,
                            dx,
                            0,
                            0,
                            width * dx,
                            -dy,
                            0,
                            0,
                            0,
                            -float(n.depth * stage.open / recipe.length),
                            -float(len / recipe.length) * width,
                            0};
        const auto pigment = n.pigment;
        if (tier) {
            auto& palette = blade;
            palette = motion.palette(use.organ, matrix, recipe.length, lod == 2 ? 0. : len * scale);
            veg::unfurl(palette, stage, recipe.length);
            place(coarse ? m.coarse : m.full, origin, petal ? -f.radius : 0, palette, pigment,
                  coarse ? m.coarseCount : m.fineCount);
        } else {
            instance(coarse ? m.coarse : m.full, origin, petal ? -f.radius : 0, matrix, pigment,
                     coarse ? m.coarseCount : m.fineCount);
        }
        if (use.neighbour && lod != 2 && len * scale > 160) {
            const auto& other = plant.organs[*use.neighbour];
            auto v = develop(other, pose).reach;
            double norm = std::max(1e-10, len * std::hypot(v.x, v.y));
            double align = (d.x * v.x + d.y * v.y) / norm;
            double side = (v.x * d.y - v.y * d.x) / norm;
            double pressure = std::clamp((align + .4) * .64, 0., .78) * std::min(1., double(width));
            scene.back().contactShade = float(pressure * std::clamp(side * 4., -1., 1.));
        }
        use.instance = scene.size() - 1;
        use.pixels = lod == 2 ? 128. : len * scale;
        auto& group = mapGroups[use.group];
        group.largest = std::max(group.largest, use.pixels);
        if (tier && (picking || n.id == selection)) {
            const auto& palette = blade;
            auto project = [&](PickVertex v) {
                auto point = [&](int i) {
                    auto& a = palette[i];
                    auto& p = v.position;
                    return Vec{a[0] * p[0] + a[1] * p[1] + a[2] * p[2] + a[3],
                               -(a[4] * p[0] + a[5] * p[1] + a[6] * p[2] + a[7])};
                };
                int i = std::min(3, int(v.station));
                double u = v.station - i;
                return origin + point(i) * (1 - u) + point(i + 1) * u;
            };
            if (n.id == selection) {
                selectedTip = project({m.tip, 4});
            }
            if (picking) {
                auto side = [&](Vec a, Vec b) {
                    return (b.x - a.x) * (mouse.y - a.y) - (b.y - a.y) * (mouse.x - a.x);
                };
                for (size_t i = 0; i < m.outline.size(); i += 3) {
                    auto a = project(m.outline[i]), b = project(m.outline[i + 1]),
                         c = project(m.outline[i + 2]);
                    auto x = side(a, b), y = side(b, c), z = side(c, a);
                    if ((x >= 0 && y >= 0 && z >= 0 && x + y + z > 1e-14) ||
                        (x <= 0 && y <= 0 && z <= 0 && x + y + z < -1e-14)) {
                        result = &n;
                        break;
                    }
                }
            }
        } else if (picking) {
            auto v = mouse - origin;
            double factor = recipe.length / (len * len);
            Vec point{(v.x * d.y - v.y * d.x) * factor / width, (v.x * d.x + v.y * d.y) * factor};
            if (point.y >= -m.overhang && point.y <= recipe.length + m.overhang && hit(m.projected, point)) {
                result = &n;
            }
        }
    }
    for (const auto& use : surfaceUses) {
        if (use.pixels > 0) {
            const auto& group = mapGroups[use.group];
            library.bindMaps(scene[use.instance], group.key, use.pixels, group.largest);
        }
    }
    const auto& centre = *plant.find("centre");
    // Opaque draws originally resolve equal depths in favour of the last submitted surface.
    // Reverse the entire batch, including the stalk, and keep the first at equal depth.
    // The centre retains its original placement and the editor still picks in authored order.
    if (reverseOpaque) {
        std::reverse(scene.begin() + first, scene.end());
        for (auto& draw : std::span(scene).subspan(first)) {
            draw.firstAtDepth = true;
        }
    }
    // The painter submits translucent surfaces after opaque ones. Keep the centre
    // in front of those petals in the same pass, retaining its full opacity.
    const bool recessed = centre.depth < 0;
    if (centreOverlay != (blended && !recessed)) {
        for (auto* handle : {&core, &grain, &centreMeshes[0].handle, &centreMeshes[1].handle}) {
            if (*handle) {
                painter.releaseModel(*handle);
                *handle = {};
            }
        }
        centreOverlay = blended && !recessed;
    }
    auto uploadCentre = [&](prkos::model::Model& model) {
        if (centreOverlay) {
            for (auto& m : model.materials) {
                m.alphaMode = prkos::model::AlphaMode::Blend;
            }
        }
        return painter.uploadModel(model);
    };
    auto origin = veg::deform(centre.anchor, pose);
    auto delta = veg::deform(centre.tip, pose) - origin;
    float radius = float(std::hypot(delta.x, delta.y));
    if (draft.bloom) {
        float show = std::clamp((pose.clock[1] - .88f) / .095f, 0.f, 1.f);
        radius *= show * show * (3 - 2 * show);
    }
    if (radius > 1e-6) {
        const double depth = -f.radius - radius * .28 - centre.depth;
        if (centreKey) {
            const bool reduced = lod == 2 || (lod == 0 && radius * scale < 12);
            const auto& key = *centreKey;
            auto& mesh = centreMeshes[reduced];
            if (!mesh.handle) {
                auto model = veg::centreModel(key.shape, key.seed, key.pigment, reduced);
                mesh.handle = uploadCentre(model);
                mesh.triangles = model.triangleCount();
            }
            instance(mesh.handle, origin, depth - radius * .35,
                     {radius, 0, 0, 0, 0, -radius, 0, 0, 0, 0, -radius, 0}, {1, 1, 1}, mesh.triangles);
        } else {
            if (!core) {
                auto middle = veg::roundModel(48), dot = veg::roundModel(14);
                core = uploadCentre(middle);
                grain = uploadCentre(dot);
                coreCount = middle.triangleCount();
                grainCount = dot.triangleCount();
            }
            instance(core, origin, depth, {radius, 0, 0, 0, 0, -radius, 0, 0, 0, 0, -radius * .55f, 0},
                     centre.pigment, coreCount);
        }
        // Draw recessed centres before surrounding petals even when depth values quantize together.
        if (recessed && centreKey) {
            std::rotate(scene.begin() + first, scene.end() - 1, scene.end());
        }
        if ((!recessed || !result) && std::hypot(mouse.x - origin.x, mouse.y - origin.y) <= radius) {
            result = &centre;
        }
        if (!draft.centre && !low) {
            for (const auto& seed : plant.florets) {
                auto p = veg::deform(seed.centre, pose);
                auto v = veg::deform(seed.edge, pose) - p;
                float r = float(std::hypot(v.x, v.y));
                instance(grain, p, depth - radius * .53, {r, 0, 0, 0, 0, -r, 0, 0, 0, 0, -r, 0},
                         seed.centre.colour, grainCount);
            }
        }
    }
    return result;
}
void FlowerModel::finish() {
    auto& painter = library.models();
    std::erase_if(models, [&](auto& m) {
        if (m.used) {
            return false;
        }
        painter.releaseModel(m.full);
        painter.releaseModel(m.coarse);
        return true;
    });
}
} // namespace prkos::paint