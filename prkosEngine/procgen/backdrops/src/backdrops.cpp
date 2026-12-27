#include "prkos/procgen/backdrops/backdrops.hpp"

#include "noise.hpp"
#include "painters.hpp"

#include <array>
#include <sstream>
#include <stdexcept>

namespace prkos::backdrops {
namespace {
constexpr std::array starNumbers{
    Number{"count", 2600, 0, 20000, "stars in the picture"},
    Number{"faint", 4.5, 1, 12, "how much more frequent faint stars are than bright ones"},
    Number{"size", 1, .4, 4, "radius of the stars, pixels"},
    Number{"colour", .6, 0, 1, "how much their colours differ from white"},
};
constexpr std::array nebulaNumbers{
    Number{"scale", 3, 1, 16, "large wisps across the picture"},
    Number{"swirl", 1.1, 0, 4, "how far the wisps are drawn out"},
    Number{"cover", .72, 0, 1, "share of the sky that glows"},
    Number{"dust", .6, 0, 1, "strength of the dark lanes"},
    Number{"hue", 285, 0, 360, "colour of the thin parts, degrees"},
    Number{"hue2", 185, 0, 360, "colour of the dense parts, degrees"},
    Number{"saturation", .7, 0, 1, "strength of both colours"},
    Number{"slant", .25, -1, 1, "how far the band rises or falls, picture heights"},
};
constexpr std::array galaxyNumbers{
    Number{"arms", 2, 1, 6, "spiral arms"},
    Number{"twist", 3.4, 0, 10, "turns of the arms, radians per e-fold of the radius"},
    Number{"tilt", 62, 0, 85, "how far it is turned from being seen face on, degrees"},
    Number{"angle", -24, -180, 180, "how its long axis lies, degrees"},
    Number{"core", .11, .02, .4, "radius of the bright middle, shares of the picture"},
    Number{"dust", .6, 0, 1, "strength of the dark lanes"},
    Number{"hue", 215, 0, 360, "colour of the arms, degrees"},
};
constexpr std::array brightStarNumbers{
    Number{"core", .018, .002, .2, "radius of the disc, shares of the picture"},
    Number{"glow", .55, 0, 2, "strength of the halo"},
    Number{"rays", 4, 0, 12, "rays about it"},
    Number{"hue", 195, 0, 360, "colour of the halo, degrees"},
    Number{"companion", .45, 0, 1, "brightness of a second, warm star beside it"},
};
constexpr std::array cloudNumbers{
    Number{"scale", 5, 1, 24, "clouds across the picture"},
    Number{"flat", 3, 1, 10, "how much wider than high they are"},
    Number{"cover", .45, 0, 1, "share of the picture they cover"},
    Number{"soft", .35, .02, 1, "softness of their edges"},
};
constexpr std::array mountainNumbers{
    Number{"peaks", 7, 1, 40, "large peaks across the picture"},
    Number{"low", .35, 0, .95, "height of the lowest pass, shares of the highest peak"},
    Number{"sharp", .7, 0, 1, "0: rounded hills, 1: sharp ridges"},
    Number{"rough", .43, .2, .7, "strength of every finer fold against the coarser one"},
    Number{"relief", 1, .1, 4, "how strongly the slopes turn from the light"},
    Number{"snow", .62, 0, 1, "height above which snow lies; 1: none"},
};
constexpr std::array<Kind, 6> table{{{"stars", Channels::Light, starNumbers},
                                     {"nebula", Channels::Light, nebulaNumbers},
                                     {"galaxy", Channels::Light, galaxyNumbers},
                                     {"star", Channels::Light, brightStarNumbers},
                                     {"clouds", Channels::Relief, cloudNumbers},
                                     {"mountains", Channels::Relief, mountainNumbers}}};
constexpr int leastSide = 16, mostSide = 8192;
} // namespace

std::span<const Kind> kinds() {
    return table;
}

const Kind* kindOf(std::string_view name) {
    for (const Kind& kind : table) {
        if (kind.name == name) {
            return &kind;
        }
    }
    return nullptr;
}

std::string problem(const Recipe& recipe) {
    std::ostringstream text;
    const Kind* kind = kindOf(recipe.kind);
    if (!kind) {
        text << "no kind \"" << recipe.kind << "\"; known:";
        for (const Kind& known : table) {
            text << ' ' << known.name;
        }
        return text.str();
    }
    if (std::min(recipe.width, recipe.height) < leastSide ||
        std::max(recipe.width, recipe.height) > mostSide) {
        text << "size " << recipe.width << " x " << recipe.height << ", not " << leastSide << " to "
             << mostSide;
        return text.str();
    }
    for (const auto& [name, value] : recipe.numbers) {
        const auto known = std::ranges::find(kind->numbers, std::string_view(name), &Number::name);
        if (known == kind->numbers.end()) {
            text << "no number \"" << name << "\" in " << recipe.kind << "; known:";
            for (const Number& number : kind->numbers) {
                text << ' ' << number.name;
            }
            return text.str();
        }
        if (!(value >= known->least && value <= known->most)) {
            text << name << " " << value << ", not " << known->least << " to " << known->most;
            return text.str();
        }
    }
    return {};
}

float Numbers::operator[](std::string_view name) const {
    if (const auto given = recipe_.numbers.find(std::string(name)); given != recipe_.numbers.end()) {
        return float(given->second);
    }
    return float(std::ranges::find(kind_.numbers, name, &Number::name)->usual);
}

void put(Picture& picture, int x, int y, float r, float g, float b, float a) {
    std::uint8_t* pixel = &picture.rgba[4 * (std::size_t(y) * std::size_t(picture.width) + std::size_t(x))];
    int channel = 0;
    for (const float value : {r, g, b, a}) {
        const float grain = chance(977U + std::uint32_t(channel), x, y);
        pixel[channel++] =
            std::uint8_t(std::clamp(value, 0.F, 1.F) * 255 + (value > 0 && value < 1 ? grain : 0));
    }
}

Picture paint(const Recipe& recipe) {
    if (const std::string wrong = problem(recipe); !wrong.empty()) {
        throw std::invalid_argument(wrong);
    }
    const Kind& kind = *kindOf(recipe.kind);
    Picture picture{recipe.width, recipe.height, {}};
    picture.rgba.resize(4 * std::size_t(recipe.width) * std::size_t(recipe.height));
    using Painter = void (*)(Picture&, std::uint32_t, const Numbers&);
    constexpr std::array<Painter, table.size()> painters{paintStars, paintNebula, paintGalaxy,
                                                         paintStar,  paintClouds, paintMountains};
    painters[std::size_t(&kind - table.data())](picture, mixed(recipe.seed + 1), Numbers(kind, recipe));
    return picture;
}
} // namespace prkos::backdrops
