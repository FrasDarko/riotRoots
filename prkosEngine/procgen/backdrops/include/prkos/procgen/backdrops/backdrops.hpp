/// @file
/// @brief Pictures of what lies far behind a level, painted from a recipe: stars, a nebula, a galaxy, a
/// bright star, clouds and ranges of mountains.
/// @details A recipe is a kind, a seed, a size and the kind's numbers; the same recipe gives the same
/// picture. Pictures hold no hour of the day. Those that shine (Channels::Light) are colour on black, to be
/// added to what is behind them. Those that are lit (Channels::Relief) hold how the light falls on them, so
/// that whoever draws them can colour them for any hour: red the light from the left, green the light from
/// the right, blue the snow, alpha the coverage. Stars, nebulae, clouds and mountains join at their left and
/// right edges, stars at the top and bottom too.
///
/// @code
///   prkos::backdrops::Recipe recipe{.kind = "mountains", .seed = 7, .width = 2048, .height = 512};
///   recipe.numbers["peaks"] = 9;                              // what is not given has its usual value
///   if (auto wrong = prkos::backdrops::problem(recipe); !wrong.empty()) { ... }
///   prkos::backdrops::Picture range = prkos::backdrops::paint(recipe);
/// @endcode
#pragma once
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace prkos::backdrops {
/// @brief What the four channels of a picture mean.
enum class Channels {
    Light, ///< Colour that shines; alpha: a number per star for its twinkling.
    Relief ///< Light from the left, light from the right, snow, coverage.
};
/// @brief RGBA with 8 bits each, rows from the top.
struct Picture {
    int width = 0, height = 0;
    std::vector<std::uint8_t> rgba;
};
/// @brief One number of a kind of picture.
struct Number {
    std::string_view name;
    double usual, least, most;
    std::string_view meaning;
};
/// @brief One kind of picture.
struct Kind {
    std::string_view name;
    Channels channels;
    std::span<const Number> numbers;
};
/// @return All kinds, with the numbers each understands.
std::span<const Kind> kinds();
/// @return The kind of that name, or null.
const Kind* kindOf(std::string_view name);

/// @brief What to paint.
struct Recipe {
    std::string kind;
    std::uint32_t seed = 1;
    int width = 1024, height = 512; ///< Pixels, 16 to 8192 each.
    std::map<std::string, double> numbers{};
    bool operator==(const Recipe&) const = default;
};
/// @return What is wrong with the recipe, naming the value and what is allowed; empty when it can be painted.
std::string problem(const Recipe& recipe);
/// @brief Paint a recipe. Takes 0.05 to 0.5 s; safe to call from several threads.
/// @throws std::invalid_argument with the text of problem().
Picture paint(const Recipe& recipe);
} // namespace prkos::backdrops
