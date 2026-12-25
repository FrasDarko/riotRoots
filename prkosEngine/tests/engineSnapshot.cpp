/// @file
/// @brief Golden-output regression tool for everything the engine derives from authored input.
/// @details A snapshot is a short text file with one line per derived data set: element counts plus a
/// 64-bit FNV-1a digest of every value, with coordinates rounded to one micrometre. Comparing against a
/// committed snapshot proves that a refactor or optimization left generated geometry untouched, and the
/// per-section lines show which generator changed when it did not.
///
/// Usage:
/// @code
///   engine_snapshot write <goldenDir> level:windows.json level:rock-gallery.json ...
///   engine_snapshot check <goldenDir> level:windows.json level:rock-gallery.json ...
/// @endcode
/// The only input kind is `level` (Foundry level document).
#include "prkos/level/builtGround.hpp"
#include "prkos/level/levelBuildings.hpp"
#include "prkos/render/painterlyRenderer.hpp"
#include "prkos/runtime/buildingScene.hpp"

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
    void add(const Bounds& b) {
        add(b.left);
        add(b.right);
        add(b.top);
        add(b.bottom);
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

    void add(const Path& p) {
        add(p.id);
        add(p.points);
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
        for (const auto& bay : w.bays) {
            add(bay.top);
            add(bay.ceiling);
        }
        for (const auto& bar : w.bars) {
            for (const double v : {bar.nearM, bar.farM, bar.thickM, bar.bowM}) {
                add(v);
            }
        }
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
                       std::ostream& out) {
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
    const BuiltGround ground(terrain ? terrain->ground : GroundSurvey{}, built);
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

/// @brief Snapshot a Foundry level: document round trip, terrain and buildings.
void snapshotLevel(const std::filesystem::path& file, std::ostream& out) {
    const auto doc = LevelDocument::load(file);
    const auto& rooms = doc.buildingRooms;
    line(out, "document", rooms.size() + doc.buildingTunnels.size() + doc.buildingPlatforms.size(),
         [&](Digest& d) { d.add(doc.serialize()); });

    // The terrain, when the level has one: its description, and its ground as input of the buildings.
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
    if (!rooms.empty() || !doc.buildingTunnels.empty() || !doc.buildingPlatforms.empty()) {
        snapshotBuildings(doc, terrain, out);
    }
}

std::string readFile(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}
} // namespace

int main(int argc, char** argv) {
    if (argc < 4) {
        std::cerr << "Usage: engine_snapshot write|check <goldenDir> <kind>:<file>...\n";
        return 2;
    }
    const std::string_view mode = argv[1];
    const std::filesystem::path golden = argv[2];
    int failures = 0;
    try {
        for (int i = 3; i < argc; ++i) {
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
                snapshotLevel(file, text);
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
