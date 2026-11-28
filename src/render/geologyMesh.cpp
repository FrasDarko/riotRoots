#include "geologyMesh.hpp"
#include "riot/constructionIslands.hpp"
#include "riot/painterlyRenderer.hpp"
#include "riot/rockSegmentation.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
namespace riot::paint {
Mesh prepareGeology(const terrain::Mesh& section, const Catalog& catalog) {
    const auto begin = std::chrono::steady_clock::now();
    Mesh mesh;
    mesh.bounds = section.bounds;
    mesh.origin = {section.bounds.left, section.bounds.top};
    const auto tile = catalog[size_t(Material::Sandstone)].sizeM;
    // Reduce a whole shader superperiod before narrowing to float. A rock body and its separate
    // trunk therefore sample the same bed at the same world point, including after distant edits.
    const WorldPoint phase{std::remainder(mesh.origin.x, 16. * tile.x),
                           std::remainder(mesh.origin.y, 16. * tile.y)};
    auto vertex = [&](WorldPoint p, double offset, float slope, float opacity, float ambient) {
        const double x = p.x - mesh.origin.x, y = p.y - mesh.origin.y;
        return Vertex{float(x),
                      float(y + offset),
                      float(x + phase.x),
                      float(y + offset + phase.y),
                      1,
                      0,
                      slope,
                      opacity,
                      float(offset),
                      ambient};
    };
    auto quad = [&](Vertex a, Vertex b, Vertex c, Vertex d) {
        mesh.vertices.insert(mesh.vertices.end(), {a, b, c, a, c, d});
    };
    auto finish = [&](Material material) {
        const auto first = mesh.batches.empty() ? 0u : mesh.batches.back().first + mesh.batches.back().count;
        const auto count = static_cast<std::uint32_t>(mesh.vertices.size()) - first;
        if (count) {
            mesh.batches.push_back({material, first, count});
        }
    };
    mesh.vertices.reserve(6 * (section.strips.size() + 3 * section.surface.size()));
    for (const auto& strip : section.strips) {
        if (strip.layer == terrain::Layer::Through) {
            continue;
        }
        const bool inside = strip.layer == terrain::Layer::Recess;
        if (section.field) {
            // Keep the original G8 triangles, including their shared hole and silhouette edges.
            // The derived maps share the padded face's normalized coordinate frame.
            const auto& bounds = section.field->bounds();
            auto face = [&](WorldPoint p) {
                auto v = vertex(p, 0, strip.layer == terrain::Layer::Support ? 1.f : 0.f, 1, 6);
                v.tx = float((p.x - bounds.left) / (bounds.right - bounds.left));
                v.ty = float((p.y - bounds.top) / (bounds.bottom - bounds.top));
                // Inverse extents recover the SDF pitch and metric distances used to protect chipped
                // contours.
                v.capShift = float(1. / (bounds.right - bounds.left));
                v.weight = float(1. / (bounds.bottom - bounds.top));
                return v;
            };
            quad(face(strip.a), face(strip.b), face(strip.c), face(strip.d));
        } else if (section.windCarved) {
            // Across a stem the section coordinate follows its actual width. Across an eroded
            // bed it runs from the local roof to the lower edge. The fragment shader uses this
            // interpolant to expose the walls of the void without a second layer of geometry.
            const bool stem = strip.layer == terrain::Layer::Support;
            const float role = stem ? 2.f : inside ? 3.f : 1.f;
            const double dx = (strip.d.x - strip.a.x) + (strip.c.x - strip.b.x);
            const double dy = (strip.d.y - strip.a.y) + (strip.c.y - strip.b.y);
            const double length = stem ? std::hypot(dx, dy) : 0.;
            auto face = [&](WorldPoint point, float cross) {
                auto result = vertex(point, 0, 0, cross, role);
                if (length > 1e-8) {
                    result.tx = float(dx / length);
                    result.ty = float(dy / length);
                }
                return result;
            };
            quad(face(strip.a, 0), face(strip.b, stem ? 1.f : 0.f), face(strip.c, 1),
                 face(strip.d, stem ? 0.f : 1.f));
        } else {
            const auto rock = [&](WorldPoint p) {
                return vertex(p, 0, inside ? -.14f : 0.f, 1, inside ? .43f : 1.f);
            };
            quad(rock(strip.a), rock(strip.b), rock(strip.c), rock(strip.d));
        }
    }
    // The rear ledge is solid up to contact. Its raised top and orientation expose the width.
    // Each section is opaque here, so a joint between supports never doubles the color.
    for (size_t i = 1; i < section.surface.size(); ++i) {
        const auto& a = section.surface[i - 1];
        const auto& b = section.surface[i];
        const float ridge = section.windCarved ? 4.f : .74f;
        const float contact = section.windCarved ? 4.f : .96f;
        quad(vertex(a.contact, -a.rearM, .52f, 1, ridge), vertex(b.contact, -b.rearM, .52f, 1, ridge),
             vertex(b.contact, 0, .29f, 1, contact), vertex(a.contact, 0, .29f, 1, contact));
    }
    finish(Material::Sandstone);
    // The soil deposit feathers into its host face. The amount scales with the locally
    // available envelope, exposing rock at steep lips and gathering earth on broader benches.
    for (size_t i = 1; i < section.surface.size(); ++i) {
        const auto& a = section.surface[i - 1];
        const auto& b = section.surface[i];
        if (section.windCarved && std::max(a.soilCover, b.soilCover) < .001) {
            continue;
        }
        auto soil = [&](const terrain::SurfaceDepth& p, double fraction, float tilt, float weight,
                        float ambient) {
            const float deposit = float(std::clamp((p.frontM + .48 * p.rearM - .075) * 2.4, 0., 1.));
            const auto dy = fraction < 0. ? fraction * p.rearM : fraction * p.frontM;
            return vertex(p.contact, dy, tilt, weight * (section.windCarved ? float(p.soilCover) : deposit),
                          section.windCarved ? 5.f : ambient);
        };
        // A shallow upper deposit turns down into a crumbling front lip. The inner row
        // is shared; the outer rows fade to exposed host rock on both sides of contact.
        const auto leftCrest = soil(a, .18, .68f, 1.f, 1.f), rightCrest = soil(b, .18, .68f, 1.f, 1.f);
        quad(soil(a, -.87, .35f, .28f, .70f), soil(b, -.87, .35f, .28f, .70f), rightCrest, leftCrest);
        quad(leftCrest, rightCrest, soil(b, 1., -.74f, 0.f, .72f), soil(a, 1., -.74f, 0.f, .72f));
    }
    finish(Material::Earth);
    mesh.uvMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - begin).count();
    return mesh;
}
void appendGeology(std::vector<Instance>& scene, const terrain::Land& land) {
    // Preserve the same support-before-body order as the geometry inspector. Holding immutable
    // handles allows the device cache to survive local updates, camera movement and palette changes.
    auto append = [&](const auto& parts) {
        for (const auto& [key, part] : parts) {
            Instance item{};
            item.geology = part;
            scene.push_back(std::move(item));
        }
    };
    append(land.supports());
    append(land.branches());
    append(land.sections());
}
void prepareLevelScene(std::vector<Instance>& scene, const LevelDocument& doc,
                       const ConstructionIslands& islands) {
    scene.clear();
    for (const auto& [key, site] : islands.architectureSites()) {
        riot::paint::appendArchitecture(scene, site.plan);
    }
    // Each approved outline and its contact band share the industrial material pass.
    // Immutable section identities let unaffected GPU buffers survive local edits.
    for (const auto& [id, rock] : islands.rockSections()) {
        for (const auto& layer : rock.layers) {
            riot::paint::Instance item{};
            item.geology = layer;
            item.localRock = riot::paint::RockTreatment::Stratified;
            scene.push_back(std::move(item));
        }
    }
    scene.reserve(scene.size() + islands.assemblies().size());
    for (const auto& [id, assembly] : islands.assemblies()) {
        auto settings = doc.settings.find(id);
        scene.push_back({assembly.world,
                         settings != doc.settings.end() && settings->second.rear,
                         {},
                         1,
                         {},
                         assembly.landingFinishes});
    }
}
} // namespace riot::paint
