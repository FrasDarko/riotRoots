#include "grassJson.hpp"
#include <cmath>
#include <set>
namespace prkos {
namespace {
using Json = nlohmann::json;
void check(bool ok, const char* key) {
    if (!ok) {
        throw std::invalid_argument(std::string("Invalid grass ") + key);
    }
}
unsigned integer(const Json& j, const char* key) {
    auto& value = j.at(key);
    check(value.is_number_unsigned() && value.get<std::uint64_t>() <= UINT32_MAX, key);
    return value;
}
} // namespace
void validateGrass(const std::vector<grass::Bed>& beds) {
    std::set<std::string> ids;
    for (auto& bed : beds) {
        check(!bed.id.empty() && ids.insert(bed.id).second && !bed.walk.empty() && !bed.plane.empty(),
              "surface");
        check(bed.style.ends_with(".grass.json") && bed.style.find_first_of("/\\:") == std::string::npos,
              "style");
        check(bed.palette.empty() || (bed.palette.ends_with(".palette.json") &&
                                      bed.palette.find_first_of("/\\:") == std::string::npos),
              "palette");
        check(bed.right > bed.left && std::abs(bed.left) < 1e6 && std::abs(bed.right) < 1e6 &&
                  bed.depth >= .0625 && bed.depth <= 256 && bed.front >= 0 && bed.front <= 1,
              "bounds");
        check(!bed.region || grass::valid(*bed.region), "meadow");
        double last = -1;
        for (auto w : bed.widths) {
            check(w[0] > last && w[0] < 1e6 && w[1] >= .0625 && w[1] <= 256, "widths");
            last = w[0];
        }
        for (auto g : bed.gaps) {
            check(g.end > g.start && g.back > g.front, "gap");
        }
        std::set<unsigned> strokes;
        for (auto& stroke : bed.strokes) {
            check(strokes.insert(stroke.id).second, "stroke id");
            auto b = stroke.brush;
            check(b.length >= .125 && b.length <= 32 && b.width >= .125 && b.width <= 8 &&
                      std::abs(b.angle) <= 180 && b.irregularity >= 0 && b.irregularity <= .4 &&
                      b.lobes >= 2 && b.lobes <= 9,
                  "brush");
            for (auto v : stroke.phases) {
                check(v >= 0 && v < 6.284, "phases");
            }
            check(stroke.path.size() >= (stroke.polygon ? 3u : 1u), "path");
            for (auto p : stroke.path) {
                check(std::abs(p.s) <= 1e5 && std::abs(p.d) <= 1e5 && p.scale >= .05 && p.scale <= 32 &&
                          std::abs(p.twist) <= 360,
                      "sample");
            }
        }
        for (auto& other : beds) {
            if (&other != &bed && other.walk == bed.walk && other.plane == bed.plane) {
                check(other.right <= bed.left || other.left >= bed.right, "overlapping surfaces on one walk");
            }
        }
    }
}
Json grassJson(const std::vector<grass::Bed>& beds) {
    Json list = Json::array();
    for (auto& bed : beds) {
        Json gaps = Json::array(), strokes = Json::array();
        for (auto g : bed.gaps) {
            gaps.push_back({g.start, g.end, g.front, g.back});
        }
        for (auto& stroke : bed.strokes) {
            auto b = stroke.brush;
            Json points = Json::array();
            for (auto p : stroke.path) {
                points.push_back({p.s, p.d, p.scale, p.twist});
            }
            strokes.push_back({{"id", stroke.id},
                               {"erase", stroke.erase},
                               {"polygon", stroke.polygon},
                               {"brush", {b.length, b.width, b.angle, b.irregularity}},
                               {"lobes", b.lobes},
                               {"seed", b.brushSeed},
                               {"phases", stroke.phases},
                               {"path", points}});
        }
        list.push_back({{"version", 1},
                        {"id", bed.id},
                        {"walk", bed.walk},
                        {"plane", bed.plane},
                        {"style", bed.style},
                        {"left", bed.left},
                        {"right", bed.right},
                        {"depth", bed.depth},
                        {"fine", bed.fine},
                        {"flowers", bed.flowers},
                        {"widths", bed.widths},
                        {"gaps", gaps},
                        {"strokes", strokes}});
        if (bed.front != 0) {
            list.back()["front"] = bed.front;
        }
        if (!bed.palette.empty()) {
            list.back()["palette"] = bed.palette;
        }
        if (bed.region) {
            list.back()["version"] = 2;
            list.back()["meadow"] = grass::regionRecord<Json>(*bed.region);
        }
    }
    return list;
}
std::vector<grass::Bed> grassBeds(const Json& items) {
    std::vector<grass::Bed> beds;
    check(items.is_array(), "patches");
    for (auto& j : items) {
        auto version = integer(j, "version");
        check(version == 1 || version == 2, "version");
        auto& bed = beds.emplace_back();
        if (version == 2)
            check(grass::readRegion(j.at("meadow"), bed.region.emplace()), "meadow");
        bed.id = j.at("id");
        bed.walk = j.at("walk");
        bed.plane = j.at("plane");
        bed.style = j.at("style");
        bed.palette = j.value("palette", "");
        bed.left = j.at("left");
        bed.right = j.at("right");
        bed.depth = j.at("depth");
        bed.front = j.value("front", 0.);
        bed.fine = j.at("fine");
        bed.flowers = j.value("flowers", false);
        j.at("widths").get_to(bed.widths);
        for (auto& g : j.at("gaps")) {
            bed.gaps.push_back({g.at(0), g.at(1), g.at(2), g.at(3)});
        }
        for (auto& s : j.at("strokes")) {
            auto& stroke = bed.strokes.emplace_back();
            stroke.id = integer(s, "id");
            stroke.erase = s.at("erase");
            stroke.polygon = s.at("polygon");
            auto& b = s.at("brush");
            stroke.brush = {b.at(0), b.at(1), b.at(2), b.at(3), int(integer(s, "lobes")), integer(s, "seed")};
            s.at("phases").get_to(stroke.phases);
            for (auto& p : s.at("path")) {
                stroke.path.push_back({p.at(0), p.at(1), p.at(2), p.at(3)});
            }
        }
    }
    validateGrass(beds);
    return beds;
}
} // namespace prkos
