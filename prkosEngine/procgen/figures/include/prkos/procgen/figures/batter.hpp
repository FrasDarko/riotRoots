/// @file
/// @brief The batter as the animation prototype draws her, generated as a skinned 3D model, and her bat.
/// @details `batterModel` builds the figure from the body's own description (`biped::BodySpec`): the torso
/// lofted through its cross-sections (hips to waist in the trousers' colour, the rest the sleeveless top),
/// the limbs through their rings, the hands' palms, four fingers and a thumb, the shoes and their light
/// soles through the foot's sections, the head as the hull of its sections with the shaved sides as
/// stubble and the face a little forward, the eyes, and the mohawk's spikes along the scalp. Another
/// `BodySpec` gives another figure; nothing is measured twice.
///
/// The model obeys the skin contract (`prkos/character/README.md`): glTF axes and metres, the soles on
/// Y = 0, modelled in the A-pose `biped::bindPose(body)`. Its joints carry the rig's bone names, then the
/// thirty finger joints (`thumb1_R` ... `pinky3_L`, modelled straight) and one crest joint per spike
/// (`crest1` ...) that `character::BipedSkin` drives: the fingers curl and close round the bat, the spikes
/// sweep with the hair's bend. Near a hip, an elbow, a knee, a wrist, the spine's joints and the neck the
/// surface is weighted between the two bones, so it bends without a gap. Colours are flat per part
/// (`BatterLook`); the model has no images.
///
/// Pure and deterministic: the same body and look give the same model, byte for byte. It takes a few
/// milliseconds; make it once, when a character loads.
///
/// @code
///   using namespace prkos;
///   const biped::Body body(biped::defaultBodySpec());
///   auto her = std::make_shared<const model::Model>(figures::batterModel(body));
///   character::BipedSkin skin(her, body);                // as a skin loaded from a file
///   model::Model bat = figures::batModel(body);          // laid along the hand by character::itemPose
/// @endcode
#pragma once
#include "prkos/model/model.hpp"
#include "prkos/motion/biped/body.hpp"

#include <cstdint>

namespace prkos::figures {

/// @brief The batter's colours, as the prototype paints her (sRGB, 0xRRGGBB), and her surfaces.
struct BatterLook {
    std::uint32_t skin = 0xc98d6a;
    std::uint32_t top = 0x33414f;   ///< The sleeveless top.
    std::uint32_t pants = 0x4a4a36; ///< The cargo trousers.
    std::uint32_t shoe = 0x3a2c24;  ///< The trainers.
    std::uint32_t sole = 0xd8d1c2;  ///< Their light soles.
    std::uint32_t hair = 0x6e4a3a;  ///< The shaved sides, as stubble.
    std::uint32_t crest = 0xcf2a1f; ///< The mohawk.
    std::uint32_t eye = 0x1a1410;
    std::uint32_t bat = 0xc79c63;
    float skinRoughness = 0.6f;
    float clothRoughness = 0.9f;
    float batRoughness = 0.55f;
};

/// @brief The batter: a skinned model of the body in its bind pose (see the file comment).
/// @details About 11 000 triangles and 22 + 30 + one per crest spike joints (63 for the measured body).
model::Model batterModel(const biped::Body& body, const BatterLook& look = {});

/// @brief The bat as an item skin: its profile turned about its axis, the origin at its knob, +Y along it,
/// one joint. From the body's bat attachment (the catalogue's bat, `biped::item("bat")`, when it holds
/// none).
model::Model batModel(const biped::Body& body, const BatterLook& look = {});

} // namespace prkos::figures
