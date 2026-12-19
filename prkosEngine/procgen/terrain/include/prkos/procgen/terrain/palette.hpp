/// @file
/// @brief The colour presets of the OchreV1 look: seven roles in four palettes.
/// @details The rock is described by masks (numbers without colour); a preset maps the seven roles to sRGB.
/// Changing the preset therefore changes colours and the final picture and nothing that was built. The
/// painter converts the colours to linear light on input and back once on output.
///
/// The palettes are indexed from 0 to 3 as they appear from left to right in the specification's table;
/// a level stores the preset by NAME (`ochre`, `slate`, `terracotta`, `olive`) and may override single
/// roles, which are named as in roleName().
///
/// @code
///   using namespace prkos::terrain;
///   const Palette& slate = PALETTES[*paletteIndex("slate")];
///   const Rgb8 body = slate.roles[static_cast<std::size_t>(PaletteRole::Body)];   // #567488
/// @endcode
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace prkos::terrain {
/// @brief An sRGB colour, 8 bits per channel.
struct Rgb8 {
    std::uint8_t r{}, g{}, b{};
    bool operator==(const Rgb8&) const = default;
};

/// @brief What a colour of a palette is for, in the order of the specification's table.
enum class PaletteRole : std::uint8_t {
    Body,      ///< The mass of the rock.
    Light,     ///< Where the rock catches light: the other end of the body's tone.
    Shadow,    ///< The dark of grooves and cavities.
    WalkPlate, ///< The walkable plates.
    Oxide,     ///< Stains of oxidation.
    OldPaint,  ///< The old coat showing through.
    Exposed    ///< Fresh rock: the light end of what shows where the outer layer broke away.
};
inline constexpr std::size_t paletteRoleCount = 7;

/// @return The name of a role in level files: `body`, `light`, `shadow`, `walkPlate`, `oxide`, `oldPaint`,
/// `exposed`.
constexpr std::string_view roleName(PaletteRole role) {
    constexpr std::array<std::string_view, paletteRoleCount> names{"body",  "light",    "shadow", "walkPlate",
                                                                   "oxide", "oldPaint", "exposed"};
    return names[static_cast<std::size_t>(role)];
}
/// @return The role with this name, or nothing.
constexpr std::optional<PaletteRole> roleByName(std::string_view name) {
    for (std::size_t i = 0; i < paletteRoleCount; i++) {
        if (roleName(static_cast<PaletteRole>(i)) == name) {
            return static_cast<PaletteRole>(i);
        }
    }
    return std::nullopt;
}

namespace detail {
/// @return The colour of "#RRGGBB" (checked at compile time: a malformed literal does not build).
consteval Rgb8 hex(const char (&text)[8]) {
    const auto digit = [](char c) -> std::uint8_t {
        if (c >= '0' && c <= '9') {
            return static_cast<std::uint8_t>(c - '0');
        }
        if (c >= 'A' && c <= 'F') {
            return static_cast<std::uint8_t>(c - 'A' + 10);
        }
        throw "a palette colour must be #RRGGBB in capitals";
    };
    if (text[0] != '#') {
        throw "a palette colour must start with #";
    }
    const auto byte = [&](int at) {
        return static_cast<std::uint8_t>(digit(text[at]) * 16 + digit(text[at + 1]));
    };
    return {byte(1), byte(3), byte(5)};
}
} // namespace detail

/// @brief A named colour preset: one sRGB colour per role, indexed by PaletteRole.
struct Palette {
    std::string_view name;
    std::array<Rgb8, paletteRoleCount> roles;
};

/// @brief The four presets, by VisualParamsV2::paletteId. Index 0 is the original ochre.
inline constexpr std::array<Palette, 4> PALETTES{{
    {"ochre",
     {detail::hex("#AD703B"), detail::hex("#DA9951"), detail::hex("#573628"), detail::hex("#F2C787"),
      detail::hex("#728571"), detail::hex("#AE5032"), detail::hex("#E9AA64")}},
    {"slate",
     {detail::hex("#567488"), detail::hex("#91ABB8"), detail::hex("#263F4B"), detail::hex("#F4E7C8"),
      detail::hex("#BC943F"), detail::hex("#D9AA4B"), detail::hex("#A5BECA")}},
    {"terracotta",
     {detail::hex("#BC6550"), detail::hex("#EB9875"), detail::hex("#673540"), detail::hex("#FFD4A0"),
      detail::hex("#A29A79"), detail::hex("#993E39"), detail::hex("#EBA37F")}},
    {"olive",
     {detail::hex("#79804B"), detail::hex("#ADB075"), detail::hex("#39452C"), detail::hex("#F0DB99"),
      detail::hex("#43705A"), detail::hex("#CE874A"), detail::hex("#C3B478")}},
}};

/// @return The index in PALETTES of the preset with this name, or nothing.
constexpr std::optional<std::uint32_t> paletteIndex(std::string_view name) {
    for (std::size_t i = 0; i < PALETTES.size(); i++) {
        if (PALETTES[i].name == name) {
            return static_cast<std::uint32_t>(i);
        }
    }
    return std::nullopt;
}
} // namespace prkos::terrain
