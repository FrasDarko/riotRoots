#include "prkos/motion/layers/animation.hpp"

#include "prkos/settings/settings.hpp"

#include <string>
#include <vector>

namespace prkos::layers {
namespace {
constexpr settings::Format format{"prkos.layered-animation", animationFileVersion};

/// Everything a file may name: how the layers are set, then every number.
std::vector<settings::Field> fieldsOf(Animation& animation) {
    std::vector<settings::Field> fields;
    for (const Layer layer : allLayers()) {
        LayerSetting& set = animation.layers[layer];
        const std::string at = "layers." + std::string(nameOf(layer));
        fields.push_back({at + ".mute", &set.mute});
        fields.push_back({at + ".solo", &set.solo});
        fields.push_back({at + ".weight", &set.weight});
    }
    for (const Number& n : numbersOf(animation)) {
        std::string path(n.section);
        for (const std::string_view part : {n.group, n.key}) {
            if (!part.empty()) {
                path.append(".").append(part);
            }
        }
        fields.push_back({std::move(path), n.value});
    }
    return fields;
}
} // namespace

std::string toJson(const Animation& animation) {
    Animation own = animation, plain;
    return settings::write(fieldsOf(own), fieldsOf(plain), format);
}

Animation animationFromJson(std::string_view text, std::string_view origin) {
    Animation animation;
    settings::read(fieldsOf(animation), text, origin, format);
    return animation;
}

void save(const Animation& animation, const std::filesystem::path& path) {
    settings::writeText(path, toJson(animation));
}

Animation load(const std::filesystem::path& path) {
    return animationFromJson(settings::readText(path), path.string());
}
} // namespace prkos::layers
