#include "prkos/character/skins.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <fstream>
#include <stdexcept>

namespace prkos::character {

SkinInfo readSkinInfo(const std::filesystem::path& folder) {
    const std::filesystem::path file = folder / "skin.json";
    std::ifstream in(file);
    if (!in) {
        throw std::runtime_error("skin: cannot open " + file.string());
    }
    SkinInfo info;
    info.id = folder.filename().string();
    info.folder = folder;
    try {
        const nlohmann::json doc = nlohmann::json::parse(in);
        if (doc.value("format", 0) != 1) {
            throw std::runtime_error("skin: " + file.string() + " is not format 1");
        }
        info.label = doc.value("label", info.id);
        info.generator = doc.value("generator", std::string{});
        info.model = doc.value("model", info.generator.empty() ? info.model : std::string{});
        if (doc.contains("facing")) {
            const auto& turn = doc.at("facing");
            info.facing = {turn.at("clip").get<std::string>(), turn.at("fromSeconds").get<double>(),
                           turn.at("toSeconds").get<double>()};
            if (info.facing.name.empty() || !info.generator.empty()) {
                throw std::runtime_error("skin: " + file.string() + " needs a GLB and a named facing clip");
            }
        }
        info.pulseEmission = doc.value("pulseEmission", false);
        if (doc.contains("bones")) {
            info.jointOfBone = doc.at("bones").get<std::map<std::string, std::string>>();
        }
        if (doc.contains("hide")) {
            info.hide = doc.at("hide").get<std::vector<std::string>>();
        }
        if (doc.contains("items")) {
            info.items = doc.at("items").get<std::map<std::string, std::string>>();
        }
    } catch (const nlohmann::json::exception& error) {
        throw std::runtime_error("skin: " + file.string() + ": " + error.what());
    }
    return info;
}

std::vector<SkinInfo> listSkins(const std::filesystem::path& skinsFolder) {
    std::vector<SkinInfo> out;
    std::error_code ignored;
    for (const auto& entry : std::filesystem::directory_iterator(skinsFolder, ignored)) {
        if (!entry.is_directory()) {
            continue;
        }
        try {
            out.push_back(readSkinInfo(entry.path()));
        } catch (const std::runtime_error&) {
            // not a skin: left out
        }
    }
    std::sort(out.begin(), out.end(), [](const SkinInfo& a, const SkinInfo& b) { return a.id < b.id; });
    return out;
}

} // namespace prkos::character
