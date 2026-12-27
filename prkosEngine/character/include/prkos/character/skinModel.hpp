/// @file
/// @brief A skin's model, wherever it comes from: the file its folder holds, or the generator it names.
/// @details A skin's `skin.json` either names a model file (`"model": "model.glb"`) or a generator
/// that makes the model when the skin is loaded (`"generator": "batter"`). Either way the
/// model obeys the same skin contract (README.md) and goes through the same `BipedSkin`, `CrawlerSkin` or
/// `itemPose`; the game asks for it with one call. The generators:
///
/// | `generator` | Makes | Needs |
/// | --- | --- | --- |
/// | `batter` | the batter as the animation prototype draws her (`figures::batterModel`) | `body` |
/// | `biped-shell` | editable sections in the skin folder (`bipedShell::build`) | `body` |
/// | `bat` | her bat, as long as the body's bat attachment (`figures::batModel`) | `body` |
/// | `crawler` | the Crawler (`figures::crawlerModel`) | `crawler` |
///
/// A model read from a file has the parts the descriptor's `hide` patterns match taken out (and the
/// vertices only they used), so nothing of them reaches the renderer.
///
/// Generating takes a few milliseconds: do it once, when the character loads.
///
/// @code
///   using namespace prkos;
///   const biped::Body body(biped::defaultBodySpec());
///   const character::SkinInfo info = character::readSkinInfo(assets / "characters/batter/skins/prototype");
///   auto model = std::make_shared<const model::Model>(character::skinModel(info, {.body = &body}));
///   character::BipedSkin skin(model, body, {.jointOfBone = info.jointOfBone});
/// @endcode
#pragma once
#include "prkos/character/skins.hpp"
#include "prkos/model/model.hpp"
#include "prkos/motion/biped/body.hpp"
#include "prkos/motion/crawler/rig.hpp"
#include "prkos/procgen/bipedShell/shell.hpp"

#include <optional>

namespace prkos::character {

/// @brief What a generated model is made for: the body of a biped (and of the hands that hold its items),
/// the rig of a Crawler. Borrowed for the call.
struct SkinSubject {
    const biped::Body* body = nullptr;
    const crawler::Rig* crawler = nullptr;
};

/// @brief Read an editable section skin once. Returns no design for other generators.
std::optional<bipedShell::Design> shellDesign(const SkinInfo& skin);

/// @brief The skin's model: its file read, or its generator run for the subject.
/// @throws std::runtime_error when the file cannot be read, the generator is unknown, or the subject it
/// needs is not given.
model::Model skinModel(const SkinInfo& skin, const SkinSubject& subject = {});

} // namespace prkos::character
