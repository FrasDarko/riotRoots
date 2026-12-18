#include "play/course.hpp"

#include <nlohmann/json.hpp>

#include <fstream>
#include <sstream>
#include <stdexcept>

namespace seedAndSprocket::play {
namespace {
using Json = nlohmann::json;
using prkos::math::Vec2;

[[noreturn]] void fail(std::string_view origin, std::string_view field, std::string_view what) {
    throw std::runtime_error(std::string(origin) + ": " + std::string(field) + ": " + std::string(what));
}

double number(const Json& j, std::string_view origin, std::string_view field) {
    if (!j.is_number()) {
        fail(origin, field, "a number is expected");
    }
    return j.get<double>();
}

Vec2 point(const Json& j, std::string_view origin, const std::string& field) {
    if (!j.is_array() || j.size() != 2) {
        fail(origin, field, "a point [x, y] is expected");
    }
    return {number(j[0], origin, field + "[0]"), number(j[1], origin, field + "[1]")};
}

std::vector<Vec2> points(const Json& j, std::string_view origin, const std::string& field) {
    if (!j.is_array()) {
        fail(origin, field, "a list of points is expected");
    }
    std::vector<Vec2> out;
    out.reserve(j.size());
    for (std::size_t i = 0; i < j.size(); ++i) {
        out.push_back(point(j[i], origin, field + "[" + std::to_string(i) + "]"));
    }
    return out;
}

Json toJson(Vec2 p) {
    return Json::array({p.x, p.y});
}

} // namespace

Course courseFromJson(std::string_view text, std::string_view origin) {
    Json doc;
    try {
        doc = Json::parse(text);
    } catch (const Json::parse_error& e) {
        fail(origin, "text", e.what());
    }
    if (!doc.is_object()) {
        fail(origin, "document", "an object is expected");
    }
    Course c;
    c.name = doc.value("name", std::string());
    if (doc.contains("width")) {
        c.width = number(doc["width"], origin, "width");
    }
    if (doc.contains("height")) {
        c.height = number(doc["height"], origin, "height");
    }
    if (doc.contains("cellsPerUnit")) {
        c.cellsPerUnit = static_cast<int>(number(doc["cellsPerUnit"], origin, "cellsPerUnit"));
    }
    if (!(c.width > 0) || !(c.height > 0) || c.cellsPerUnit < 1) {
        fail(origin, "width, height, cellsPerUnit", "must be positive");
    }
    if (!doc.contains("polygons") || !doc["polygons"].is_array()) {
        fail(origin, "polygons", "a list of polygons is expected");
    }
    const Json& polys = doc["polygons"];
    for (std::size_t i = 0; i < polys.size(); ++i) {
        c.polygons.push_back(points(polys[i], origin, "polygons[" + std::to_string(i) + "]"));
    }
    if (doc.contains("spawns")) {
        const Json& s = doc["spawns"];
        if (!s.is_object()) {
            fail(origin, "spawns", "an object is expected");
        }
        if (s.contains("batters")) {
            c.spawns.batters = points(s["batters"], origin, "spawns.batters");
        }
        if (s.contains("crawlers")) {
            c.spawns.crawlers = points(s["crawlers"], origin, "spawns.crawlers");
        }
        if (s.contains("seeds")) {
            const Json& seeds = s["seeds"];
            if (!seeds.is_array()) {
                fail(origin, "spawns.seeds", "a list is expected");
            }
            for (std::size_t i = 0; i < seeds.size(); ++i) {
                const std::string field = "spawns.seeds[" + std::to_string(i) + "]";
                if (!seeds[i].is_object() || !seeds[i].contains("at")) {
                    fail(origin, field, "{\"at\": [x, y], \"kind\": name} is expected");
                }
                c.spawns.seeds.push_back({point(seeds[i]["at"], origin, field + ".at"),
                                          seeds[i].value("kind", std::string("pod"))});
            }
        }
    }
    return c;
}

std::string toJson(const Course& c) {
    Json doc;
    doc["about"] =
        "A Seed & Sprocket test course: solid polygons (closed, filled by the non-zero rule) in game "
        "units of 4 cm, x right, y down; the rectangle they live in; where batters, Crawlers and "
        "seeds start. Read by seedAndSprocket/play (course.hpp); Puppetworks edits it.";
    doc["name"] = c.name;
    doc["width"] = c.width;
    doc["height"] = c.height;
    doc["cellsPerUnit"] = c.cellsPerUnit;
    Json spawns;
    spawns["batters"] = Json::array();
    for (const Vec2 p : c.spawns.batters) {
        spawns["batters"].push_back(toJson(p));
    }
    spawns["crawlers"] = Json::array();
    for (const Vec2 p : c.spawns.crawlers) {
        spawns["crawlers"].push_back(toJson(p));
    }
    spawns["seeds"] = Json::array();
    for (const SeedSpawn& s : c.spawns.seeds) {
        spawns["seeds"].push_back({{"at", toJson(s.position)}, {"kind", s.kind}});
    }
    doc["spawns"] = spawns;
    // One polygon a line: the files stay readable and their diffs small.
    std::ostringstream out;
    Json head = doc;
    std::string text = head.dump(2);
    text.erase(text.find_last_of('}'));
    while (!text.empty() && (text.back() == '\n' || text.back() == ' ')) {
        text.pop_back();
    }
    out << text << ",\n  \"polygons\": [";
    for (std::size_t i = 0; i < c.polygons.size(); ++i) {
        Json poly = Json::array();
        for (const Vec2 p : c.polygons[i]) {
            poly.push_back(toJson(p));
        }
        out << (i ? ",\n    " : "\n    ") << poly.dump();
    }
    out << (c.polygons.empty() ? "]\n}\n" : "\n  ]\n}\n");
    return out.str();
}

Course loadCourse(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        throw std::runtime_error(path.string() + ": cannot be read");
    }
    std::ostringstream text;
    text << file.rdbuf();
    return courseFromJson(text.str(), path.string());
}

void saveCourse(const Course& course, const std::filesystem::path& path) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file) {
        throw std::runtime_error(path.string() + ": cannot be written");
    }
    file << toJson(course);
    if (!file) {
        throw std::runtime_error(path.string() + ": writing failed");
    }
}

CourseMap::CourseMap(const Course& course)
    : course_(course), map_(course.width, course.height, course.cellsPerUnit,
                            prkos::collision::SolidOutside{true, true, false, false}) {
    map_.fill(course_.polygons);
}

Arena CourseMap::arena() const {
    return Arena{map_, course_.width, course_.height, course_.cellsPerUnit, course_.spawns};
}

} // namespace seedAndSprocket::play
