#include "stage/wardrobe.hpp"

#include "stage/eyeLights.hpp"

#include "prkos/character/skinModel.hpp"

#include <memory>
#include <stdexcept>

namespace seedAndSprocket::stage {
namespace ch = prkos::character;

Wardrobe::Wardrobe(const std::filesystem::path& assets, prkos::paint::PainterlyRenderer* painter)
    : assets_(assets), painter_(painter), body_(prkos::biped::defaultBodySpec()) {
    infos_ = ch::listSkins(assets / "characters/batter/skins");
    outfits_.resize(infos_.size());
    noSkin_ = !painter_        ? "No GPU: the software renderer draws her skeleton only."
              : infos_.empty() ? "No skins in " + (assets / "characters/batter/skins").string()
                               : "";
}

Wardrobe::~Wardrobe() {
    if (painter_) {
        for (const Outfit& o : outfits_) {
            painter_->releaseModel(o.model);
            painter_->releaseModel(o.bat);
        }
    }
}

int Wardrobe::indexOf(std::string_view id) const {
    for (std::size_t i = 0; i < infos_.size(); ++i) {
        if (infos_[i].id == id) {
            return int(i);
        }
    }
    return -1;
}

void Wardrobe::choose(int index) {
    if (index < 0 || index >= int(infos_.size())) {
        return;
    }
    chosen_ = index;
    if (painter_ && !outfits_[std::size_t(index)].tried) {
        load(index);
    }
}

const std::array<prkos::math::Vec3, 2>& Wardrobe::eyeOffsetsCm() const {
    return ready() ? outfits_[std::size_t(chosen_)].eyes : body_.spec().eyes;
}

prkos::bipedShell::Measurements* Wardrobe::shape() {
    if (!ready() || !outfits_[std::size_t(chosen_)].design) {
        return nullptr;
    }
    return &outfits_[std::size_t(chosen_)].draft;
}

const prkos::bipedShell::Measurements& Wardrobe::defaults() const {
    return outfits_.at(std::size_t(chosen_)).design.value().cm;
}

void Wardrobe::applyShape() {
    if (const auto* draft = shape(); draft && *draft != outfits_[std::size_t(chosen_)].applied) {
        load(chosen_);
    }
}

void Wardrobe::load(int index) {
    Outfit& o = outfits_[std::size_t(index)];
    const ch::SkinInfo& info = infos_[std::size_t(index)];
    o.tried = true;
    try {
        if (!o.design) {
            o.design = ch::shellDesign(info);
            if (o.design) {
                o.applied = o.draft = o.design->cm;
            }
        }
        auto model = std::make_shared<const prkos::model::Model>(
            o.design ? prkos::bipedShell::build(body_, *o.design, o.draft)
                     : ch::skinModel(info, {.body = &body_}));
        ch::BipedSkin skin(model, body_, ch::BindingOptions{.jointOfBone = info.jointOfBone});
        if (const auto item = info.items.find("bat"); !o.bat && item != info.items.end()) {
            const ch::SkinInfo bat = ch::readSkinInfo(assets_ / "items/bat/skins" / item->second);
            o.bat = painter_->uploadModel(ch::skinModel(bat, {.body = &body_}));
        }
        const auto eyes = o.design ? eyeOffsets(*model, body_) : body_.spec().eyes;
        const auto next = painter_->uploadModel(*model, skin.shadowJoints());
        painter_->releaseModel(o.model);
        o.skin = std::move(skin);
        o.model = next;
        o.eyes = eyes;
        o.applied = o.draft;
        o.problem.clear();
    } catch (const std::exception& error) {
        o.draft = o.applied;
        o.problem = info.label + ": " + error.what();
    }
}

bool Wardrobe::ready() const {
    return chosen_ >= 0 && bool(outfits_[std::size_t(chosen_)].model);
}

const std::string& Wardrobe::problem() const {
    if (!noSkin_.empty() || chosen_ < 0) {
        return noSkin_;
    }
    return outfits_[std::size_t(chosen_)].problem;
}

const prkos::model::Model* Wardrobe::model() const {
    if (chosen_ < 0 || !outfits_[std::size_t(chosen_)].skin) {
        return nullptr;
    }
    return &outfits_[std::size_t(chosen_)].skin->model();
}

void Wardrobe::dress(const prkos::biped::Body& body, const prkos::biped::Solved& solved, bool bat,
                     Placement& out) const {
    out.count = 0;
    if (!ready()) {
        return;
    }
    const Outfit& o = outfits_[std::size_t(chosen_)];
    const auto add = [&](prkos::paint::ModelHandle handle) {
        const ch::SkinPose& p = out.poses[out.count];
        out.drawn[out.count++] = {.model = handle,
                                  .origin = {p.originM.x, p.originM.y},
                                  .depthM = p.originM.z,
                                  .palette = p.palette};
    };
    o.skin->pose(body, solved, out.poses[0]);
    add(o.model);
    const int attachment = body.attachment("bat");
    if (bat && o.bat && attachment >= 0) {
        const double unitsPerMetre = solved.unitsPerCm * 100;
        ch::itemPose(solved.attachments[std::size_t(attachment)], solved.bones[prkos::biped::HandR].rotation,
                     unitsPerMetre, out.poses[1]);
        add(o.bat);
    }
}

} // namespace seedAndSprocket::stage
