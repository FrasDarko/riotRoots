/// @file
/// @brief Golden-output regression tool for everything the engine derives from authored input.
/// @details A snapshot is a short text file with one line per derived data set: element counts plus a
/// 64-bit FNV-1a digest of every value, with coordinates rounded to one micrometre. Comparing against a
/// committed snapshot proves that a refactor or optimization left generated geometry untouched, and the
/// per-section lines show which generator changed when it did not.
///
/// Usage:
/// @code
///   engine_snapshot write <goldenDir> <catalog.json> level:windows.json level:rock-gallery.json ...
///   engine_snapshot check <goldenDir> <catalog.json> level:windows.json level:rock-gallery.json ...
/// @endcode
/// The only input kind is `level` (Foundry level document).
#include "prkos/level/builtGround.hpp"
#include "prkos/level/levelBuildings.hpp"
#include "prkos/level/spatialSurvey.hpp"
#include "prkos/render/painterlyRenderer.hpp"
#include "prkos/runtime/buildingScene.hpp"
#include "prkos/runtime/levelScene.hpp"

#include <cinttypes>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

namespace {
using namespace prkos;

/// @brief Order-sensitive FNV-1a accumulator with a canonical text encoding for every value type.
class Digest {
public:
    void bytes(std::string_view text) {
        for (unsigned char c : text) {
            state = (state ^ c) * 1099511628211ull;
        }
        // A separator keeps {"ab","c"} distinct from {"a","bc"}.
        state = (state ^ 0xffu) * 1099511628211ull;
    }
    void add(std::string_view text) {
        bytes(text);
    }
    void add(const std::string& text) {
        bytes(text);
    }
    void add(const char* text) {
        bytes(text);
    }
    void add(const std::u16string& id) {
        bytes(idText(id));
    }
    void add(bool value) {
        bytes(value ? "T" : "F");
    }
    void add(double value) {
        // One micrometre absorbs last-bit libm differences between build types and platforms.
        char text[48];
        double rounded = std::round(value * 1e6) / 1e6;
        if (rounded == 0) {
            rounded = 0; // Collapse negative zero.
        }
        std::snprintf(text, sizeof text, "%.6f", rounded);
        bytes(text);
    }
    void add(float value) {
        char text[48];
        double rounded = std::round(double(value) * 1e4) / 1e4;
        if (rounded == 0) {
            rounded = 0;
        }
        std::snprintf(text, sizeof text, "%.4f", rounded);
        bytes(text);
    }
    template <std::integral T> void add(T value) {
        bytes(std::to_string(value));
    }
    template <class E>
        requires std::is_enum_v<E>
    void add(E value) {
        add(static_cast<long long>(value));
    }
    void add(WorldPoint p) {
        add(p.x);
        add(p.y);
    }
    void add(const organic::Bounds& b) {
        add(b.left);
        add(b.right);
        add(b.top);
        add(b.bottom);
    }
    void add(const Mount& m) {
        add(m.id);
        add(m.position);
        add(m.kind);
        add(m.justification);
    }
    template <class T> void add(const std::optional<T>& value) {
        add(value.has_value());
        if (value) {
            add(*value);
        }
    }
    template <class T> void add(const std::vector<T>& items) {
        add(items.size());
        for (const auto& item : items) {
            add(item);
        }
    }
    template <class T, size_t N> void add(const std::array<T, N>& items) {
        for (const auto& item : items) {
            add(item);
        }
    }
    template <class K, class V> void add(const std::map<K, V>& items) {
        add(items.size());
        for (const auto& [key, value] : items) {
            add(key);
            add(value);
        }
    }
    template <class K> void add(const std::set<K>& items) {
        add(items.size());
        for (const auto& key : items) {
            add(key);
        }
    }
    template <class A, class B> void add(const std::pair<A, B>& item) {
        add(item.first);
        add(item.second);
    }

    void add(const organic::GuidePoint& p) {
        add(static_cast<const WorldPoint&>(p));
        add(p.s);
    }
    void add(const organic::Part& p) {
        add(p.id);
        add(p.kind);
        add(p.outline);
        add(p.holes);
        add(p.guide);
        add(p.neckY);
    }
    void add(const organic::Node& n) {
        add(n.id);
        add(n.kind);
        add(n.position);
        add(n.required);
        add(n.anchorId);
    }
    void add(const organic::Edge& e) {
        add(e.id);
        add(e.kind);
        add(e.from);
        add(e.to);
        add(e.points);
    }
    void add(const organic::Decision& d) {
        add(d.pathId);
        add(d.rejection);
        add(d.anchors);
        add(d.arches);
        add(d.branches);
        add(d.contacts);
    }
    void add(const organic::Path& p) {
        add(p.id);
        add(p.points);
    }
    void add(const organic::Structure& s) {
        add(s.seed);
        add(s.graph.nodes);
        add(s.graph.edges);
        add(s.parts);
        add(s.contours);
        add(s.built);
        add(s.decisions);
        add(s.gameplay);
    }

    void add(const architecture::Space& s) {
        add(s.owner);
        add(s.parent);
        add(s.fittedBounds);
        add(s.profile);
        add(s.layer);
        add(s.routes);
        add(s.conflict);
    }
    void add(const architecture::Panel& p) {
        add(p.id);
        add(p.room);
        add(p.mount);
        add(p.target);
        add(p.roots);
        add(p.role);
        add(p.reason);
        add(p.outline);
        add(p.rim);
        add(p.seat);
        add(p.depth);
        add(p.recess);
        add(p.daylightEligible);
        add(p.crossing);
    }
    void add(const architecture::Divider& d) {
        add(d.id);
        add(d.mounts);
        add(d.a);
        add(d.b);
    }
    void add(const architecture::Entrance& e) {
        add(e.connection);
        add(e.route);
        add(e.root);
        add(e.receiver);
        add(e.point);
        add(e.right);
        add(e.upperLap);
        add(e.lowerLap);
    }
    void add(const architecture::RoomPiece& p) {
        add(p.id);
        add(p.peer);
        add(p.boundary);
        add(p.role);
        add(p.properties.structural);
        add(p.properties.physical);
        add(p.properties.traversable);
        add(p.properties.shelters);
        add(p.properties.visible);
        add(p.outline);
        add(p.walk);
        add(p.holes);
    }
    void add(const architecture::RoomOpening& o) {
        add(o.owner);
        add(o.peer);
        add(o.boundary);
        add(o.a);
        add(o.b);
        add(o.glazed);
        add(o.window);
    }
    void add(const architecture::Building& b) {
        add(b.id);
        add(b.owner);
        add(b.bounds);
        add(b.roof);
        add(b.floor);
        add(b.roots);
        add(b.deckReceivers);
        add(bool(b.frame));
        if (b.frame) {
            add(*b.frame);
        }
        add(b.panels);
        add(b.dividers);
        add(b.entrances);
        add(b.frameDepth);
        add(b.wallDepth);
        add(b.eye);
        add(b.shell);
        add(b.openings);
        add(b.profiles);
    }
    void add(const architecture::Decision& d) {
        add(d.owner);
        add(d.reason);
        add(d.bounds);
        add(d.source);
        add(d.field);
        add(d.alternatives);
        add(d.optionalOpening);
    }

    void add(const buildings::Hollow& h) {
        add(h.rooms);
        add(h.box);
    }
    void add(const buildings::Boundary& b) {
        add(b.first);
        add(b.second);
        add(b.joint);
        add(b.a);
        add(b.b);
    }
    void add(const buildings::Side& s) {
        add(s.room);
        add(s.a);
        add(s.b);
    }
    void add(const buildings::Cut& c) {
        add(c.opening.kind);
        add(c.opening.room);
        add(c.opening.other);
        add(c.opening.wall);
        add(c.opening.closed);
        add(c.opening.at);
        add(c.opening.size);
        add(c.proposed);
        add(c.authored);
        add(c.track);
        add(c.box);
        add(c.blocked);
    }
    void add(const buildings::SectionRing& r) {
        add(r.ring);
        add(r.inner);
        add(r.depth);
    }
    void add(const buildings::Interior& i) {
        add(i.rings);
        add(i.depthM);
    }
    void add(const buildings::CutPart& p) {
        add(p.rings);
        add(p.depthM);
        add(p.contactM);
        add(p.covered);
        add(p.of);
    }
    void add(const buildings::SurfaceVertex& v) {
        add(v.x);
        add(v.y);
        add(v.depth);
        add(v.normal);
    }
    void add(const buildings::Support& s) {
        add(s.platform);
        add(s.layout);
        add(s.graph.nodes);
        add(s.graph.edges.size());
        for (const auto& edge : s.graph.edges) {
            add(edge.from);
            add(edge.to);
            add(edge.widthM);
        }
        add(s.graph.contacts);
        add(s.graph.feet.size());
        for (const auto& foot : s.graph.feet) {
            add(foot.node);
            add(foot.surface);
            add(foot.sinkM);
        }
        add(s.outline);
        add(s.standsOn);
        add(s.surface);
    }
    void add(const buildings::Unsupported& u) {
        add(u.platform);
        add(u.at);
    }
    void add(const buildings::CastWindow& w) {
        add(w.owner);
        add(w.index);
        add(w.faceM);
        add(w.thicknessM);
        add(w.blind);
        add(w.roundM);
        add(w.grooveM);
        add(w.frames.size());
        for (const auto& frame : w.frames) {
            add(frame.outer);
            add(frame.mouth);
            add(frame.panes.size());
            for (const auto& pane : frame.panes) {
                add(pane.ring);
                add(pane.rimM);
            }
        }
        add(w.ribs);
        add(w.area);
        add(w.limited);
    }
    /// What is cast of a building but its supports and windows, which have lines of their own.
    void add(const buildings::Building& b) {
        add(b.rooms);
        add(b.tunnels);
        add(b.platforms);
        add(b.footprint);
        add(b.outline);
        add(b.hollows);
        add(b.boundaries);
        add(b.sides);
        add(b.openings);
        add(b.floors);
        add(b.solid);
        add(b.tunnelSpace);
        add(b.section);
        add(b.interior);
        add(b.cut);
        add(b.taken);
        add(b.masksTerrain);
        add(b.bounds);
    }
    void add(const paint::BuildingVertex& v) {
        add(v.x);
        add(v.y);
        add(v.depthM);
        add(v.normal);
        add(v.settled);
    }
    void add(const terrain::contact::Masks& m) {
        add(m.excavation);
        add(m.sediment);
        add(m.erosion);
        add(m.minerals);
    }
    void add(const terrain::contact::Slope& s) {
        add(s.u);
        add(s.v);
    }
    void add(const terrain::contact::Block& b) {
        add(b.x);
        add(b.y);
        for (const auto& face : b.faces) {
            add(face.prism);
            add(face.slot);
            add(face.masks);
            add(face.slopes);
        }
        for (const auto& ledge : b.ledges) {
            add(ledge.owner);
            for (const auto& column : ledge.columns) {
                add(column.x);
                add(column.y);
            }
            add(ledge.firstRow);
            add(ledge.rows);
            add(ledge.masks);
            add(ledge.slopes);
        }
        for (const auto& triangle : b.loose) {
            for (const auto& corner : triangle.corners) {
                add(corner.x);
                add(corner.y);
                add(corner.depthM);
                add(corner.normal);
            }
            add(triangle.kind);
            add(triangle.shade);
        }
        for (const auto& gone : b.gone) {
            add(gone.prism);
            add(gone.slot);
            add(gone.corners);
        }
    }

    void add(const paint::Mesh& m) {
        add(m.origin);
        add(m.bounds);
        add(m.maskCount);
        add(m.vertices.size());
        for (const auto& v : m.vertices) {
            for (float f :
                 {v.x, v.y, v.u, v.v, v.tx, v.ty, v.slope, v.weight, v.capShift, v.capBlend, v.depth}) {
                add(f);
            }
        }
        add(m.batches.size());
        for (const auto& b : m.batches) {
            add(b.material);
            add(b.first);
            add(b.count);
            add(b.element);
            add(b.role);
        }
    }

    std::uint64_t value() const {
        return state;
    }

private:
    std::uint64_t state = 14695981039346656037ull;
};

/// @brief Append one `name count=N hash=H` line. The count locates gross changes at a glance.
template <class Fill> void line(std::ostream& out, const char* name, size_t count, Fill fill) {
    Digest digest;
    fill(digest);
    char text[32];
    std::snprintf(text, sizeof text, "%016" PRIx64, digest.value());
    out << name << " count=" << count << " hash=" << text << '\n';
}

/// @brief The buildings cast in a level: their shapes, what characters meet of them, and what is drawn.
void snapshotBuildings(const LevelDocument& doc, const std::shared_ptr<const LevelTerrain>& terrain,
                       const GroundSurvey& survey, std::ostream& out) {
    const auto built = castBuildings(doc, terrain);
    line(out, "buildings", built.size(), [&](Digest& d) { d.add(built); });
    size_t supports = 0, windows = 0;
    for (const auto& building : built) {
        supports += building.supports.size();
        windows += building.windows.size();
    }
    line(out, "building-supports", supports, [&](Digest& d) {
        for (const auto& building : built) {
            d.add(building.supports);
            d.add(building.unsupported);
        }
    });
    line(out, "building-windows", windows, [&](Digest& d) {
        for (const auto& building : built) {
            d.add(building.windows);
        }
    });
    const BuiltGround ground(survey, built, doc.authored.paths);
    line(out, "built-ground", ground.walks.size(), [&](Digest& d) {
        d.add(ground.walks);
        d.add(ground.taken);
        d.add(ground.structures);
    });
    const auto scene = paint::prepareBuildingScene(doc, built, terrain.get(), ground.walks);
    const auto count = [](const auto& vertices) { return vertices ? vertices->size() : 0; };
    line(out, "building-mesh", count(scene.front) + count(scene.behind), [&](Digest& d) {
        for (const auto& vertices : {scene.front, scene.behind}) {
            d.add(bool(vertices));
            if (vertices) {
                d.add(*vertices);
            }
        }
    });
    line(out, "building-cut", scene.cut ? scene.cut->distance.size() : 0, [&](Digest& d) {
        if (scene.cut) {
            d.add(scene.cut->origin);
            d.add(scene.cut->perMetre);
            d.add(scene.cut->distance);
            d.add(scene.cut->envelope);
            d.add(scene.cut->depth);
        }
    });
    line(out, "building-contact", scene.contact ? scene.contact->blocks.size() : 0, [&](Digest& d) {
        if (scene.contact) {
            for (const auto& block : scene.contact->blocks) {
                d.add(*block);
            }
        }
        d.add(scene.skipped);
    });
}

/// @brief Snapshot a Foundry level: document round trip, terrain, islands, architecture, buildings, survey
/// and paint.
void snapshotLevel(const std::filesystem::path& file, const paint::Catalog& catalog, std::ostream& out) {
    const auto doc = LevelDocument::load(file);
    line(out, "document", doc.authored.paths.size(), [&](Digest& d) { d.add(doc.serialize()); });

    // The terrain, when the level has one: its description, and its ground as input of the structures.
    std::shared_ptr<const LevelTerrain> terrain;
    if (doc.terrain) {
        terrain = generateTerrain(*doc.terrain, TerrainDetail::Full, nullptr, {}, doc.contentBounds());
        line(out, "terrain", terrain->description.parts.plates.size(),
             [&](Digest& d) { d.add(terrain::toJson(terrain->description)); });
        line(out, "terrain-ground", terrain->ground.walks.size(), [&](Digest& d) {
            for (const auto& [id, region] : terrain->ground.solids) {
                d.add(id);
                d.add(region->exterior);
                d.add(region->holes);
            }
            d.add(terrain->ground.walks);
        });
    }
    ConstructionIslands islands;
    islands.update(doc, terrain ? terrain->ground : GroundSurvey{});
    if (!doc.buildingRooms.empty() || !doc.buildingTunnels.empty() || !doc.buildingPlatforms.empty()) {
        snapshotBuildings(doc, terrain, islands.ground(), out);
    }

    size_t parts = 0;
    for (const auto& [id, assembly] : islands.assemblies()) {
        parts += assembly.world->parts.size();
    }
    line(out, "structures", islands.assemblies().size(), [&](Digest& d) {
        for (const auto& [id, assembly] : islands.assemblies()) {
            d.add(id);
            d.add(*assembly.world);
        }
    });
    line(out, "structure-parts", parts, [&](Digest& d) {
        for (const auto& [id, assembly] : islands.assemblies()) {
            d.add(assembly.world->parts);
        }
    });

    size_t buildings = 0, pieces = 0;
    for (const auto& [id, site] : islands.architectureSites()) {
        buildings += site.plan->buildings.size();
        for (const auto& b : site.plan->buildings) {
            pieces += b.shell.size();
        }
    }
    line(out, "architecture-buildings", buildings, [&](Digest& d) {
        for (const auto& [id, site] : islands.architectureSites()) {
            d.add(id);
            d.add(site.plan->spaces);
            d.add(site.plan->occupiedRoutes);
            d.add(site.plan->buildings);
        }
    });
    line(out, "architecture-pieces", pieces, [&](Digest& d) {
        for (const auto& [id, site] : islands.architectureSites()) {
            for (const auto& b : site.plan->buildings) {
                d.add(b.shell);
                d.add(b.openings);
            }
        }
    });
    line(out, "architecture-decisions", islands.openRoutes().size(), [&](Digest& d) {
        for (const auto& [id, site] : islands.architectureSites()) {
            d.add(site.plan->decisions);
        }
        d.add(islands.openRoutes());
    });

    const auto survey = SpatialSurvey::measure(doc, islands);
    line(out, "survey-spaces", survey.spaces.size(), [&](Digest& d) { d.add(survey.report()); });

    std::vector<paint::Instance> scene;
    paint::prepareLevelScene(scene, doc, islands);
    size_t vertices = 0;
    Digest paintDigest;
    for (const auto& instance : scene) {
        paint::Mesh mesh;
        if (instance.facade) {
            mesh = paint::prepareFacade(*instance.facade, catalog, instance.rearEnvelope);
        } else if (instance.world) {
            std::span<const architecture::Entrance> landings;
            if (instance.landingFinishes) {
                landings = *instance.landingFinishes;
            }
            mesh = paint::prepareMesh(*instance.world, catalog, std::nullopt, landings);
        }
        vertices += mesh.vertices.size();
        paintDigest.add(mesh);
        paintDigest.add(instance.rear);
        paintDigest.add(instance.skinNames);
        paintDigest.add(instance.variation);
    }
    char text[32];
    std::snprintf(text, sizeof text, "%016" PRIx64, paintDigest.value());
    out << "paint-instances count=" << scene.size() << " hash=" << text << '\n';
    out << "paint-vertices count=" << vertices << " hash=" << text << '\n';
}

std::string readFile(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}
} // namespace

int main(int argc, char** argv) {
    if (argc < 5) {
        std::cerr << "Usage: engine_snapshot write|check <goldenDir> <catalog.json> <kind>:<file>...\n";
        return 2;
    }
    const std::string_view mode = argv[1];
    const std::filesystem::path golden = argv[2];
    int failures = 0;
    try {
        const auto catalog = paint::loadCatalog(argv[3]);
        for (int i = 4; i < argc; ++i) {
            const std::string_view spec = argv[i];
            const auto colon = spec.find(':');
            if (colon == std::string_view::npos) {
                throw std::invalid_argument("Expected <kind>:<file>, got " + std::string(spec));
            }
            const std::string kind(spec.substr(0, colon));
            const std::filesystem::path file(spec.substr(colon + 1));
            std::ostringstream text;
            try {
                if (kind != "level") {
                    throw std::invalid_argument("Unknown snapshot kind " + kind);
                }
                snapshotLevel(file, catalog, text);
            } catch (const std::exception& error) {
                // A rejected input is itself a stable, comparable outcome.
                text.str({});
                text << "error " << error.what() << '\n';
            }
            // The parent folder disambiguates equally named studies from different collections.
            const auto name =
                kind + "." + file.parent_path().filename().string() + "." + file.stem().string() + ".txt";
            if (mode == "write") {
                std::filesystem::create_directories(golden);
                std::ofstream(golden / name, std::ios::binary) << text.str();
            } else if (readFile(golden / name) != text.str()) {
                ++failures;
                std::cerr << "Snapshot differs: " << name << "\n--- expected\n"
                          << readFile(golden / name) << "--- actual\n"
                          << text.str();
            }
        }
    } catch (const std::exception& error) {
        std::cerr << "engine_snapshot: " << error.what() << '\n';
        return 1;
    }
    if (failures) {
        std::cerr << failures << " snapshot(s) differ\n";
        return 1;
    }
    return 0;
}
