/// @file
/// @brief What a designer sets of a layered animation, as one plain value, and its file.
/// @details The file is JSON with a version of its own and lists only what differs from the numbers built in,
/// so that saving, loading and saving again gives the same text. A file of an earlier version is converted as
/// it is read and is itself left as it was; one of a later version is refused.
///
/// @code
///   layers::Animation animation;                                   // the built-in numbers
///   animation.layers[layers::Layer::Spin].weight = .5;
///   layers::save(animation, "batter.animation.json");
///   animation = layers::load("batter.animation.json");
/// @endcode
#pragma once
#include "prkos/motion/layers/layerList.hpp"

#include <filesystem>
#include <string>
#include <string_view>

namespace prkos::layers {

struct Animation {
    LayerSettings layers;
    bool operator==(const Animation&) const = default;
};

inline constexpr int animationFileVersion = 1;

/// @return The text of the file.
std::string toJson(const Animation& animation);
/// @param origin Names the text in an error. @throws std::runtime_error naming what is wrong.
Animation animationFromJson(std::string_view text, std::string_view origin = "text");

/// @brief Write the file in one go. @throws std::runtime_error when it cannot be written.
void save(const Animation& animation, const std::filesystem::path& path);
/// @throws std::runtime_error as `animationFromJson`, and when the file cannot be read.
Animation load(const std::filesystem::path& path);

} // namespace prkos::layers
