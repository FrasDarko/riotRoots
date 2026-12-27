#include "prkos/motion/layers/layerList.hpp"

#include <algorithm>

namespace prkos::layers {
namespace {
struct Name {
    std::string_view key, label;
};
constexpr std::array<Name, layerCount> names{{{"base", "Base pose"},
                                              {"swingBody", "Swing body"},
                                              {"alive", "Always moving"},
                                              {"transition", "Transition"},
                                              {"facing", "Facing"},
                                              {"spin", "Spin"},
                                              {"bat", "Bat and arm"},
                                              {"contacts", "Contacts"},
                                              {"secondary", "Hair and clothes"},
                                              {"limits", "Joint limits"}}};
} // namespace

std::string_view nameOf(Layer layer) {
    return names[static_cast<std::size_t>(layer)].key;
}
std::string_view labelOf(Layer layer) {
    return names[static_cast<std::size_t>(layer)].label;
}
std::optional<Layer> layerNamed(std::string_view name) {
    const auto found = std::ranges::find(names, name, &Name::key);
    if (found == names.end()) {
        return std::nullopt;
    }
    return static_cast<Layer>(found - names.begin());
}

std::span<const Layer> allLayers() {
    static constexpr auto all = [] {
        std::array<Layer, layerCount> out{};
        for (std::size_t i = 0; i < layerCount; ++i) {
            out[i] = static_cast<Layer>(i);
        }
        return out;
    }();
    return all;
}

double LayerSettings::weight(Layer layer) const {
    if (layer == Layer::Base) {
        return 1;
    }
    const LayerSetting& own = (*this)[layer];
    const bool someSolo = std::ranges::any_of(settings_, &LayerSetting::solo);
    return own.mute || (someSolo && !own.solo) ? 0 : std::clamp(own.weight, 0., 1.);
}
} // namespace prkos::layers
