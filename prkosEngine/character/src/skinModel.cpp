#include "prkos/character/skinModel.hpp"

#include "prkos/model/gltf.hpp"
#include "prkos/procgen/bipedShell/shell.hpp"
#include "prkos/procgen/figures/batter.hpp"
#include "prkos/procgen/figures/crawler.hpp"

#include <algorithm>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace prkos::character {
namespace {
// `*` matches any run of characters, `?` one.
bool matches(std::string_view pattern, std::string_view text) {
    if (pattern.empty()) {
        return text.empty();
    }
    if (pattern[0] == '*') {
        for (std::size_t skip = 0; skip <= text.size(); ++skip) {
            if (matches(pattern.substr(1), text.substr(skip))) {
                return true;
            }
        }
        return false;
    }
    return !text.empty() && (pattern[0] == '?' || pattern[0] == text[0]) &&
           matches(pattern.substr(1), text.substr(1));
}

// The model without the parts whose names match, and without the vertices only those used.
model::Model withoutParts(const model::Model& in, const std::vector<std::string>& patterns) {
    const auto hidden = [&](const model::Part& part) {
        return std::any_of(patterns.begin(), patterns.end(),
                           [&](const std::string& pattern) { return matches(pattern, part.name); });
    };
    model::Model out;
    out.name = in.name;
    out.materials = in.materials;
    out.images = in.images;
    out.joints = in.joints;
    constexpr std::uint32_t none = ~std::uint32_t{0};
    std::vector<std::uint32_t> newIndex(in.vertices.size(), none);
    for (const model::Part& part : in.parts) {
        if (hidden(part)) {
            continue;
        }
        model::Part kept = part;
        kept.firstIndex = static_cast<std::uint32_t>(out.indices.size());
        for (std::uint32_t i = part.firstIndex; i < part.firstIndex + part.indexCount; ++i) {
            std::uint32_t& mapped = newIndex[in.indices[i]];
            if (mapped == none) {
                mapped = static_cast<std::uint32_t>(out.vertices.size());
                out.vertices.push_back(in.vertices[in.indices[i]]);
            }
            out.indices.push_back(mapped);
        }
        out.parts.push_back(std::move(kept));
    }
    model::measure(out);
    return out;
}
} // namespace

std::optional<bipedShell::Design> shellDesign(const SkinInfo& skin) {
    if (skin.generator == "biped-shell") {
        return bipedShell::read(skin.folder / "sections.json");
    }
    return std::nullopt;
}

model::Model skinModel(const SkinInfo& skin, const SkinSubject& subject) {
    if (skin.generator.empty()) {
        model::Model loaded = model::loadGlb(skin.modelFile(), skin.facing);
        return skin.hide.empty() ? loaded : withoutParts(loaded, skin.hide);
    }
    const auto needs = [&](const void* given, const char* what) {
        if (given == nullptr) {
            throw std::runtime_error("skin " + skin.id + ": the generator '" + skin.generator + "' needs " +
                                     what);
        }
    };
    if (const auto design = shellDesign(skin)) {
        needs(subject.body, "a body");
        return bipedShell::build(*subject.body, *design);
    }
    if (skin.generator == "batter") {
        needs(subject.body, "a body");
        return figures::batterModel(*subject.body);
    }
    if (skin.generator == "bat") {
        needs(subject.body, "the body that holds it");
        return figures::batModel(*subject.body);
    }
    if (skin.generator == "crawler") {
        needs(subject.crawler, "a Crawler's rig");
        return figures::crawlerModel(*subject.crawler);
    }
    throw std::runtime_error("skin " + skin.id + ": no generator named '" + skin.generator + "'");
}

} // namespace prkos::character
