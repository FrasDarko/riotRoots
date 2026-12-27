/// @file
/// @brief The batter's skins for the character views: which there are, the one chosen loaded and on the
/// GPU with the bat that goes with it, and her placement for a frame.
/// @details The skins are the folders of `assets/characters/batter/skins` (`character::listSkins`); each
/// names the skin of her bat in its `items` (`"bat": "design-b"`), found in `assets/items/bat/skins`. A
/// skin's model is read or generated (`character::skinModel`) and uploaded the first time it is chosen,
/// and kept: going back to it costs nothing. Every page shares one wardrobe, so the choice is the same on
/// all of them. Applying a change of shape replaces only the body mesh.
///
/// Her placement for a frame (`dress`) is the game's: `BipedSkin::pose` for her, `character::itemPose` on
/// the body's bat attachment for the bat, written into a `Placement` the caller keeps, so the palettes'
/// storage is reused from frame to frame.
///
/// Without a GPU (the software renderer) nothing is loaded: the views draw her skeleton only.
///
/// @code
///   seedAndSprocket::stage::Wardrobe wardrobe(prkos::platform::assetRoot(), painter);
///   wardrobe.choose(wardrobe.indexOf("model-d"));
///   seedAndSprocket::stage::Placement placed;
///   if (wardrobe.ready()) {
///       wardrobe.dress(body, solved, true, placed);    // every frame
///       painter->drawModels(placed.instances(), camera, viewport, light);
///   }
/// @endcode
#pragma once
#include "prkos/character/bipedSkin.hpp"
#include "prkos/character/skins.hpp"
#include "prkos/procgen/bipedShell/shell.hpp"
#include "prkos/render/painterlyRenderer.hpp"

#include <array>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace seedAndSprocket::stage {

/// @brief Her and her bat placed for one frame; kept by the caller, refilled every frame.
struct Placement {
    std::array<prkos::character::SkinPose, 2> poses{};
    std::array<prkos::paint::ModelInstance, 2> drawn{};
    std::size_t count = 0;
    /// @return The instances to draw; their palettes point into `poses`.
    std::span<prkos::paint::ModelInstance> instances() {
        return {drawn.data(), count};
    }
};

class Wardrobe {
public:
    /// @param assets The staged assets folder.
    /// @param painter The GPU renderer the skins are uploaded to; null without a GPU.
    Wardrobe(const std::filesystem::path& assets, prkos::paint::PainterlyRenderer* painter);
    ~Wardrobe();
    Wardrobe(const Wardrobe&) = delete;
    Wardrobe& operator=(const Wardrobe&) = delete;

    /// @return The batter's skins, by id.
    std::span<const prkos::character::SkinInfo> skins() const {
        return infos_;
    }
    /// @return The index of the skin with this id (its folder's name), or -1.
    int indexOf(std::string_view id) const;
    /// @return The chosen skin's index, -1 before one is chosen.
    int chosen() const {
        return chosen_;
    }
    /// @brief Choose a skin: loaded and uploaded the first time.
    void choose(int index);
    /// @return Whether the chosen skin is on the GPU and can be drawn.
    bool ready() const;
    /// @return Why the chosen skin could not be loaded, or why none can be drawn; empty when it is ready.
    const std::string& problem() const;
    /// @return The chosen skin's model, for its numbers; null when it is not loaded.
    const prkos::model::Model* model() const;

    /// @return Centres of the eyes in head-local centimetres, anatomical right then left.
    const std::array<prkos::math::Vec3, 2>& eyeOffsetsCm() const;

    /// @return A draft shared by the views while this editable skin is chosen, else null.
    prkos::bipedShell::Measurements* shape();
    /// @return Authored centre of each slider for the editable skin.
    const prkos::bipedShell::Measurements& defaults() const;
    /// @brief Commit a draft on the render thread between draws. No work for an unchanged draft.
    /// On failure the previous skin remains active and problem() describes the error.
    void applyShape();

    /// @brief Place her for a frame, and her bat if `bat` and the body has a bat attachment.
    /// @pre ready().
    void dress(const prkos::biped::Body& body, const prkos::biped::Solved& solved, bool bat,
               Placement& out) const;

private:
    struct Outfit {
        std::optional<prkos::character::BipedSkin> skin;
        prkos::paint::ModelHandle model{}, bat{};
        std::string problem;
        bool tried = false;
        std::array<prkos::math::Vec3, 2> eyes{};
        std::optional<prkos::bipedShell::Design> design;
        prkos::bipedShell::Measurements draft{}, applied{};
    };
    void load(int index);

    std::filesystem::path assets_;
    prkos::paint::PainterlyRenderer* painter_;
    prkos::biped::Body body_; ///< The skins are bound to it; every page's batter has its proportions.
    std::vector<prkos::character::SkinInfo> infos_;
    std::vector<Outfit> outfits_;
    int chosen_ = -1;
    std::string noSkin_;
};

} // namespace seedAndSprocket::stage
