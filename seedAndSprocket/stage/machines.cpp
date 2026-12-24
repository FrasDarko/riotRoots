#include "stage/machines.hpp"

#include "prkos/character/skinModel.hpp"

#include <cmath>

namespace seedAndSprocket::stage {
namespace ch = prkos::character;

namespace {
constexpr int framesToRetire = 12;
}

Machines::Machines(const std::filesystem::path& assets, prkos::paint::PainterlyRenderer* painter)
    : assets_(assets), painter_(painter), rig_(prkos::crawler::build({})) {
    infos_ = ch::listSkins(assets / "characters/crawler/skins");
    outfits_.resize(infos_.size());
    noSkin_ = !painter_        ? "No GPU: the Crawler is not drawn as a model."
              : infos_.empty() ? "No skins in " + (assets / "characters/crawler/skins").string()
                               : "";
}

Machines::~Machines() {
    if (painter_) {
        for (const Retired& r : retired_) {
            painter_->releaseModel(r.handle);
        }
        for (const Outfit& o : outfits_) {
            painter_->releaseModel(o.handle);
        }
    }
}

void Machines::retire(Outfit& o) {
    if (o.handle) {
        retired_.push_back({o.handle, framesToRetire});
    }
    o = {};
}

int Machines::indexOf(std::string_view id) const {
    for (std::size_t i = 0; i < infos_.size(); ++i) {
        if (infos_[i].id == id) {
            return int(i);
        }
    }
    return -1;
}

void Machines::choose(int index) {
    if (index < 0 || index >= int(infos_.size())) {
        return;
    }
    chosen_ = index;
    if (painter_ && hasRig_ && !outfits_[std::size_t(index)].tried) {
        load(index);
    }
}

void Machines::load(int index) {
    Outfit& o = outfits_[std::size_t(index)];
    const ch::SkinInfo& info = infos_[std::size_t(index)];
    o.tried = true;
    try {
        o.model = std::make_shared<const prkos::model::Model>(ch::skinModel(info, {.crawler = &rig_}));
        o.skin.emplace(o.model, rig_);
        o.handle = painter_->uploadModel(*o.model, o.skin->shadowJoints());
    } catch (const std::exception& error) {
        o.skin.reset();
        o.problem = info.label + ": " + error.what();
    }
}

bool Machines::made(const prkos::crawler::Dimensions& d) const {
    const prkos::crawler::Dimensions& m = rig_.dimensions;
    return hasRig_ && m.size == d.size && m.femurCm == d.femurCm && m.tibiaCm == d.tibiaCm &&
           m.coxaCm == d.coxaCm && m.ankleCm == d.ankleCm && m.bodyLengthCm == d.bodyLengthCm &&
           m.bodyWidthCm == d.bodyWidthCm && m.bodyHeightCm == d.bodyHeightCm && m.massKg == d.massKg;
}

void Machines::rebuild(const prkos::crawler::Rig& rig) {
    if (hasRig_ && made(rig.dimensions)) {
        return;
    }
    rig_ = rig;
    hasRig_ = true;
    for (Outfit& o : outfits_) {
        retire(o);
    }
    if (painter_ && chosen_ >= 0) {
        load(chosen_);
    }
}

bool Machines::ready() const {
    return chosen_ >= 0 && outfits_[std::size_t(chosen_)].handle && outfits_[std::size_t(chosen_)].skin;
}

const std::string& Machines::problem() const {
    if (!noSkin_.empty() || chosen_ < 0) {
        return noSkin_;
    }
    return outfits_[std::size_t(chosen_)].problem;
}

void Machines::dress(const prkos::crawler::Pose& pose, Placement& out) {
    out.count = 0;
    for (std::size_t i = 0; i < retired_.size();) {
        if (--retired_[i].framesLeft <= 0) {
            painter_->releaseModel(retired_[i].handle);
            retired_.erase(retired_.begin() + std::ptrdiff_t(i));
        } else {
            ++i;
        }
    }
    if (!ready()) {
        return;
    }
    const auto index = std::size_t(chosen_);
    const Outfit& o = outfits_[index];
    ch::SkinPose& p = out.poses[0];
    o.skin->pose(pose, p);
    out.drawn[0] = {.model = o.handle,
                    .origin = {p.originM.x, p.originM.y},
                    .depthM = p.originM.z,
                    .palette = p.palette,
                    .glassGlow =
                        infos_[index].pulseEmission ? static_cast<float>(o.skin->intensity(pose)) : 0.f};
    out.count = 1;
}

} // namespace seedAndSprocket::stage
