/// @file
/// @brief The Crawlers' skins for the views: which there are, the one chosen loaded and on the GPU, and a
/// Crawler's placement for a frame.
/// @details The wardrobe's counterpart for the machine (`assets/characters/crawler/skins`): each skin folder
/// is read or generated (`character::skinModel` with the Crawler's rig), uploaded the first time it is
/// chosen and kept. A skin is made for one rig - its generated model follows the legs' and body's lengths -
/// so a change of the Crawler's dimensions (`rebuild`) makes the chosen skin again and lets the old model go
/// a few frames later, when the GPU is done with it. Every Crawler of a session shares the one skin.
///
/// Without a GPU nothing is loaded and the views draw no machine.
///
/// @code
///   seedAndSprocket::stage::Machines machines(prkos::platform::assetRoot(), painter);    // painter may be
///   null machines.rebuild(session.crawler(0).rig());                                // loads the first skin
///   seedAndSprocket::stage::Placement placed;
///   machines.dress(session.crawler(0).drawnPose(), placed);                         // every frame, per
///   Crawler
///   // painter->drawModels(placed.instances(), ...)
/// @endcode
#pragma once
#include "stage/wardrobe.hpp"

#include "prkos/character/crawlerSkin.hpp"
#include "prkos/motion/crawler/rig.hpp"

#include <memory>
#include <optional>
#include <vector>

namespace seedAndSprocket::stage {

class Machines {
public:
    Machines(const std::filesystem::path& assets, prkos::paint::PainterlyRenderer* painter);
    ~Machines();
    Machines(const Machines&) = delete;
    Machines& operator=(const Machines&) = delete;

    std::span<const prkos::character::SkinInfo> skins() const {
        return infos_;
    }
    /// @return The index of the skin with this id (its folder's name), or -1.
    int indexOf(std::string_view id) const;
    int chosen() const {
        return chosen_;
    }
    void choose(int index);
    bool ready() const;
    const std::string& problem() const;

    /// @brief The rig the skins are made for: the chosen one is made again if it differs from the last.
    void rebuild(const prkos::crawler::Rig& rig);
    /// @return Whether the skins were made for these dimensions.
    bool made(const prkos::crawler::Dimensions& dimensions) const;

    /// @brief Place one Crawler for a frame (`count` 1). @pre ready().
    void dress(const prkos::crawler::Pose& pose, Placement& out);

private:
    struct Outfit {
        std::shared_ptr<const prkos::model::Model> model;
        std::optional<prkos::character::CrawlerSkin> skin;
        prkos::paint::ModelHandle handle{};
        std::string problem;
        bool tried = false;
    };
    void load(int index);
    void retire(Outfit& outfit);

    std::filesystem::path assets_;
    prkos::paint::PainterlyRenderer* painter_;
    prkos::crawler::Rig rig_;
    bool hasRig_ = false;
    std::vector<prkos::character::SkinInfo> infos_;
    std::vector<Outfit> outfits_;
    struct Retired {
        prkos::paint::ModelHandle handle;
        int framesLeft;
    };
    std::vector<Retired> retired_;
    int chosen_ = -1;
    std::string noSkin_;
};

} // namespace seedAndSprocket::stage
