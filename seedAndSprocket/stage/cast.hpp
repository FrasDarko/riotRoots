/// @file
/// @brief A play session turned into the model instances of a frame: every batter with her bat, every
/// Crawler and every seed, placed in the level and ready for the renderer's model pass.
/// @details The one implementation of "show a session" shared by the game and Puppetworks. It owns no
/// models: skins come from the `Wardrobe` and `Machines`, seeds from `SeedModels`, all uploaded once. Each
/// frame `dress` reads the session - a batter's solved pose (`Batter::frame`), a Crawler's pose, a seed's
/// drawn place and spin - and fills palettes it keeps, so nothing is allocated from frame to frame once the
/// session has reached its size. What `instances` returns borrows those palettes until the next `dress`.
///
/// Space. The session plays in game units (4 cm, y down) from its arena's top left; the level it stands in
/// is in metres. `originM` is where the arena's unit (0, 0) lies in the level, so a character's feet at
/// unit (x, y) are drawn at `originM + (x, y) / 25` in the gameplay plane (depth 0): the same place the
/// level's walkable line is, which is what the model pass draws feet on.
///
/// @code
///   stage::Cast cast(wardrobe, machines, pods);
///   cast.dress(session, levelArena.originM(), {});           // every drawn frame, after session.step
///   painter.draw(scene, camera, viewport, look, false, rock, cast.instances());
/// @endcode
#pragma once
#include "play/session.hpp"
#include "stage/machines.hpp"
#include "stage/seedModels.hpp"
#include "stage/wardrobe.hpp"

#include "prkos/geometry/shapes.hpp"

#include <span>
#include <vector>

namespace seedAndSprocket::stage {

/// @brief What `Cast::dress` shows.
struct DressOptions {
    bool batters = true;
    bool crawlers = true;
    bool seeds = true;
};

class Cast {
public:
    /// @param wardrobe,machines,pods Borrowed: must outlive the cast.
    Cast(const Wardrobe& wardrobe, Machines& machines, SeedModels& pods);

    /// @brief Place everything the session shows for this frame; replaces the last frame's.
    void dress(const play::Session& session, prkos::WorldPoint originM, const DressOptions& show = {});

    /// @return The instances to draw, batters first (each with her bat), then Crawlers, then seeds.
    std::span<prkos::paint::ModelInstance> instances() {
        return instances_;
    }
    /// @return The index in instances() of batter `batter`'s body (her bat follows it), or -1 when she is not
    /// shown.
    int batterInstance(int batter) const {
        return batter >= 0 && static_cast<std::size_t>(batter) < batterInstances_.size()
                   ? batterInstances_[static_cast<std::size_t>(batter)]
                   : -1;
    }
    /// @return The current skin's eye centres in head-local centimetres.
    const auto& eyeOffsetsCm() const {
        return wardrobe_.eyeOffsetsCm();
    }

    /// @return The characters' placements of the last `dress` (a batter, her bat; or a Crawler), for a view
    /// that transforms their palettes before drawing (Puppetworks' oblique picture). The instances point
    /// into them.
    std::span<Placement> placements() {
        return {placements_.data(), used_};
    }

private:
    const Wardrobe& wardrobe_;
    Machines& machines_;
    SeedModels& pods_;
    std::vector<Placement> placements_;
    std::size_t used_ = 0;
    std::vector<int> batterInstances_; ///< For each batter, the index of her body in instances_ or -1.
    std::vector<int> firstInstances_;  ///< For each placement, the index of its first instance or -1.
    std::vector<prkos::model::JointMatrix> seedPalettes_;
    std::vector<prkos::paint::ModelInstance> instances_;
};

} // namespace seedAndSprocket::stage
