/// @file
/// @brief The layers a pose is put together from, in their order, and how a tool turns each up, down or off.
/// @details A layer reads what the ones before it made and never a later one. The first, the base pose, is
/// always there; the place of the body is the controller's and no layer.
///
/// @code
///   layers::LayerSettings settings;
///   settings[layers::Layer::Spin].mute = true;
///   if (settings.weight(layers::Layer::Bat) > 0) { ... }     // 0 when muted, or when another one is solo
/// @endcode
#pragma once
#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <string_view>

namespace prkos::layers {

enum class Layer {
    Base,       ///< The shape of the body, by its state, speed and vertical speed.
    SwingBody,  ///< Torso, free arm and, in the air, legs of a strike.
    Alive,      ///< No part of her is ever quite still.
    Transition, ///< Takes the jumps out between two shapes.
    Facing,     ///< The turn about her own up axis.
    Spin,       ///< The turn over in the plane of play.
    Bat,        ///< The bat on its way through the world, and the arm that follows it.
    Contacts,   ///< Feet on the ground, hand and foot on a wall.
    Secondary,  ///< What follows the body late: hair, jacket.
    Limits,     ///< Every joint within its range.
};
inline constexpr std::size_t layerCount = 10;

/// @return The layer's name for files and tests ("swingBody").
std::string_view nameOf(Layer layer);
/// @return What a tool calls it ("Swing body").
std::string_view labelOf(Layer layer);
std::optional<Layer> layerNamed(std::string_view name);

/// @return All of them, in their order.
std::span<const Layer> allLayers();

struct LayerSetting {
    bool mute = false;
    bool solo = false; ///< Only the base and the layers that are solo act, when any is.
    double weight = 1; ///< How much of the layer is laid on, 0..1.
    bool operator==(const LayerSetting&) const = default;
};

class LayerSettings {
public:
    LayerSetting& operator[](Layer layer) {
        return settings_[static_cast<std::size_t>(layer)];
    }
    const LayerSetting& operator[](Layer layer) const {
        return settings_[static_cast<std::size_t>(layer)];
    }
    /// @return How much of the layer acts, 0..1. The base always acts in full.
    double weight(Layer layer) const;
    bool operator==(const LayerSettings&) const = default;

private:
    std::array<LayerSetting, layerCount> settings_{};
};

} // namespace prkos::layers
