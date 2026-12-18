/// @file
/// @brief The skins on disk: which exist for a character or an item, and what each one's descriptor says.
/// @details A skin is a folder with a model and a `skin.json`:
///
///     assets/characters/<character>/skins/<skin>/   model.glb  skin.json  README.md
///     assets/items/<item>/skins/<skin>/             model.glb  skin.json  README.md
///
/// `skin.json`: `{"format": 1, "label": "Design B", "model": "model.glb", "bones": {"shank_R": "calf_r"},
/// "items": {"bat": "design-b"}}`. `bones` renames joints of a model that was not made on the engine's
/// skeleton; `items` says which skin of each item goes with a character's skin. Instead of a model file a
/// skin may name a generator that makes its model (`"generator": "batter"`; see skinModel.hpp), and then
/// the folder holds no model. Adding a skin is adding a folder: nothing is registered in code.
///
/// @code
///   namespace ch = prkos::character;
///   for (const ch::SkinInfo& skin : ch::listSkins(assets / "characters/batter/skins")) {
///       std::printf("%s (%s)\n", skin.id.c_str(), skin.label.c_str());
///   }
///   ch::SkinInfo chosen = ch::readSkinInfo(assets / "characters/batter/skins/design-b");
///   prkos::model::Model model = ch::skinModel(chosen, {.body = &body});   // read or generated
/// @endcode
#pragma once
#include <filesystem>
#include <map>
#include <string>
#include <vector>

namespace prkos::character {

/// @brief One skin's descriptor.
struct SkinInfo {
    std::string id;    ///< The folder's name.
    std::string label; ///< For people; the id when the descriptor has none.
    std::filesystem::path folder;
    std::string model = "model.glb";                ///< File name inside the folder; empty: generated.
    std::string generator;                          ///< The generator that makes the model, if any.
    std::map<std::string, std::string> jointOfBone; ///< Bone id to the model's joint name.
    std::map<std::string, std::string> items;       ///< Item to the id of its skin that goes with this one.

    std::filesystem::path modelFile() const {
        return folder / model;
    }
};

/// @brief Read a skin folder's descriptor. @throws std::runtime_error when `skin.json` is missing,
/// malformed or of an unknown format.
SkinInfo readSkinInfo(const std::filesystem::path& folder);

/// @brief The skins in a `skins` folder, by id. Folders without a readable `skin.json` are left out;
/// a missing folder gives none.
std::vector<SkinInfo> listSkins(const std::filesystem::path& skinsFolder);

} // namespace prkos::character
