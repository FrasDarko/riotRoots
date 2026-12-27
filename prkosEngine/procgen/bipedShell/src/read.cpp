#include "prkos/procgen/bipedShell/shell.hpp"

#include <nlohmann/json.hpp>

#include <charconv>
#include <cmath>
#include <fstream>
#include <set>
#include <stdexcept>

namespace prkos::bipedShell {

void Design::validate() const {
    if (parts.empty()) {
        throw std::runtime_error("expected at least one part");
    }
    std::set<std::string> seen;
    for (const auto& part : parts) {
        if (part.name.empty() || !seen.insert(part.name).second || !palette.contains(part.material)) {
            throw std::runtime_error(part.name + ": invalid name or material");
        }
        if (part.sides < 3 || part.sides > 128 || part.rings.size() < 2) {
            throw std::runtime_error(part.name + ": expected 3..128 sides and at least two rings");
        }
        const Section* previous = nullptr;
        for (const auto& s : part.rings) {
            if (!std::isfinite(s.x) || !std::isfinite(s.y) || !std::isfinite(s.radius) ||
                !std::isfinite(s.back) || !std::isfinite(s.front) || s.radius <= 0 || s.back >= s.front ||
                (previous && s.y <= previous->y)) {
                throw std::runtime_error(part.name + ": invalid ring dimensions or order");
            }
            previous = &s;
        }
    }
}

Design read(const std::filesystem::path& file) try {
    std::ifstream in(file);
    if (!in) {
        throw std::runtime_error("cannot open file");
    }
    const auto json = nlohmann::json::parse(in);
    if (json.at("units") != "V16 px" || !json.at("parts").is_array() || !json.at("palette").is_object()) {
        throw std::runtime_error("expected V16 px, a palette and a parts array");
    }
    Design design;
    if (json.contains("measurementsCm")) {
        const auto& cm = json.at("measurementsCm");
        for (const auto& d : dimensions) {
            design.cm.*d.value = cm.at(d.key).get<float>();
        }
    }
    for (const auto& [key, value] : json.at("palette").items()) {
        const auto hex = value.get<std::string>();
        std::uint32_t rgb{};
        const auto end = hex.data() + hex.size();
        const auto parsed = std::from_chars(hex.data(), end, rgb, 16);
        if (hex.size() != 6 || parsed.ec != std::errc{} || parsed.ptr != end) {
            throw std::runtime_error("palette." + key + " needs RRGGBB");
        }
        design.palette.emplace(key, rgb);
    }
    for (const auto& p : json.at("parts")) {
        auto& part = design.parts.emplace_back();
        part.name = p.at("name").get<std::string>();
        part.material = p.at("material").get<std::string>();
        if (!p.at("sides").is_number_integer() || !p.at("rings").is_array()) {
            throw std::runtime_error(part.name + ": expected integer sides and a rings array");
        }
        part.sides = p.at("sides").get<int>();
        for (const auto& row : p.at("rings")) {
            if (!row.is_array() || row.size() != 5) {
                throw std::runtime_error(part.name + ": ring must have five coordinates");
            }
            part.rings.push_back({row[0], row[1], row[2], row[3], row[4]});
        }
    }
    design.validate();
    return design;
} catch (const std::exception& e) {
    throw std::runtime_error(file.string() + ": " + e.what());
}
} // namespace prkos::bipedShell
