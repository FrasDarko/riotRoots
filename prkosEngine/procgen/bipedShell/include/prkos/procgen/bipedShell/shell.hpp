/// @file
/// @brief Editable elliptical sections for a biped skin. All geometry is made at load or edit time.
/// @code
///   auto design = prkos::bipedShell::read(folder / "sections.json");
///   auto cm = design.cm;
///   cm.waistWidth *= .97f;
///   auto model = prkos::bipedShell::build(body, design, cm);
/// @endcode
#pragma once
#include "prkos/model/model.hpp"
#include "prkos/motion/biped/body.hpp"

#include <cstdint>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace prkos::bipedShell {

/// @brief Visual dimensions in centimetres, independent of bone lengths.
struct Measurements {
    float waistWidth = 0;
    float hipWidth = 0;
    float seatDepth = 0;
    float thighWidth = 0;
    float frontDepth = 0;
    float backDepth = 0;
    float chestWidth = 0;
    float chestDepth = 0;
    float upperArmWidth = 0;
    float forearmWidth = 0;
    float handWidth = 0;
    float handLength = 0;
    float calfWidth = 0;
    float maskWidth = 0;
    float maskHeight = 0;
    float maskDepth = 0;
    float crestHeight = 0;
    float crestFront = 0;
    float crestReach = 0;
    float crestWidth = 0;
    float vestLength = 0;
    float beltRise = 0;
    float shortsLength = 0;
    float bootHeight = 0;
    float bootWidth = 0;
    bool operator==(const Measurements&) const = default;
};

/// @brief One control shared by file import, editors and validation.
struct Dimension {
    const char* key;
    const char* label;
    float Measurements::* value;
};

inline constexpr Dimension dimensions[] = {
    {"waistWidth", "Waist width", &Measurements::waistWidth},
    {"hipWidth", "Hip width", &Measurements::hipWidth},
    {"seatDepth", "Seat depth", &Measurements::seatDepth},
    {"thighWidth", "Thigh width", &Measurements::thighWidth},
    {"frontDepth", "Front depth", &Measurements::frontDepth},
    {"backDepth", "Back depth", &Measurements::backDepth},
    {"chestWidth", "Chest width", &Measurements::chestWidth},
    {"chestDepth", "Chest depth", &Measurements::chestDepth},
    {"upperArmWidth", "Upper arm", &Measurements::upperArmWidth},
    {"forearmWidth", "Forearm", &Measurements::forearmWidth},
    {"handWidth", "Hand width", &Measurements::handWidth},
    {"handLength", "Hand length", &Measurements::handLength},
    {"calfWidth", "Calf width", &Measurements::calfWidth},
    {"maskWidth", "Mask width", &Measurements::maskWidth},
    {"maskHeight", "Mask height", &Measurements::maskHeight},
    {"maskDepth", "Mask depth", &Measurements::maskDepth},
    {"crestHeight", "Crest height", &Measurements::crestHeight},
    {"crestFront", "Crest front", &Measurements::crestFront},
    {"crestReach", "Crest reach", &Measurements::crestReach},
    {"crestWidth", "Crest width", &Measurements::crestWidth},
    {"vestLength", "Vest length", &Measurements::vestLength},
    {"beltRise", "Belt rise", &Measurements::beltRise},
    {"shortsLength", "Shorts length", &Measurements::shortsLength},
    {"bootHeight", "Boot height", &Measurements::bootHeight},
    {"bootWidth", "Boot width", &Measurements::bootWidth},
};

inline constexpr float editLimit = .05f;

/// @brief One horizontal ellipse in the reference stance. X left, Y up, Z forward, in V16 pixels.
struct Section {
    double y, x, radius, back, front;
};

/// @brief A named surface from low to high. Names select anatomical anchors (see README).
struct Part {
    std::string name, material;
    int sides;
    std::vector<Section> rings;
};

/// @brief The editable source, independent of both a pose and the GPU.
struct Design {
    std::map<std::string, std::uint32_t> palette; ///< sRGB 0xRRGGBB.
    std::vector<Part> parts;
    Measurements cm; ///< Authored defaults for the fitted model.

    /// @brief Check ring geometry and palette references after manual edits. Throws std::runtime_error.
    void validate() const;
};

/// @brief Read the V16 section format. Throws std::runtime_error for invalid input.
Design read(const std::filesystem::path& file);

/// @brief Generate the unrigged reference volumes at 180 pixels per metre for inspection.
model::Model study(const Design& design);

/// @brief Build a skin in the body's bind pose. The caller retains the model until the next edit.
model::Model build(const biped::Body& body, const Design& design, Measurements cm);

/// @brief Fit the design at its authored measurements.
inline model::Model build(const biped::Body& body, const Design& design) {
    return build(body, design, design.cm);
}

} // namespace prkos::bipedShell
