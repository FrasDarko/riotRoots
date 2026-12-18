#include "prkos/character/skinModel.hpp"

#include "prkos/model/gltf.hpp"
#include "prkos/procgen/figures/batter.hpp"
#include "prkos/procgen/figures/crawler.hpp"

#include <stdexcept>
#include <string>

namespace prkos::character {

model::Model skinModel(const SkinInfo& skin, const SkinSubject& subject) {
    if (skin.generator.empty()) {
        return model::loadGlb(skin.modelFile());
    }
    const auto needs = [&](const void* given, const char* what) {
        if (given == nullptr) {
            throw std::runtime_error("skin " + skin.id + ": the generator '" + skin.generator + "' needs " +
                                     what);
        }
    };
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
