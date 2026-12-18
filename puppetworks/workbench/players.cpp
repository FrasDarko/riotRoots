#include "workbench/players.hpp"

#include <algorithm>

namespace puppetworks {
namespace sp = seedAndSprocket::play;
using sp::CharacterKind;
using sp::CharacterRef;

PlayersSetup PlayersSetup::standard(int batters, int crawlers, int sources) {
    PlayersSetup p;
    p.sources_ = std::clamp(sources, 1, maxSources);
    p.setCounts(batters, crawlers);
    return p;
}

void PlayersSetup::setCounts(int batters, int crawlers) {
    const auto resize = [&](std::vector<int>& owners, int count) {
        count = std::clamp(count, 0, maxPerKind);
        for (int i = int(owners.size()); i < count; ++i) {
            owners.push_back(i < sources_ ? i : -1);
        }
        owners.resize(std::size_t(count));
    };
    resize(batterOwner_, batters);
    resize(crawlerOwner_, crawlers);
}

int PlayersSetup::ownerOf(CharacterRef c) const {
    const auto& owners = c.kind == CharacterKind::Batter ? batterOwner_ : crawlerOwner_;
    return c.index >= 0 && c.index < int(owners.size()) ? owners[std::size_t(c.index)] : -1;
}

void PlayersSetup::setOwner(CharacterRef c, int source) {
    auto& owners = c.kind == CharacterKind::Batter ? batterOwner_ : crawlerOwner_;
    if (c.index >= 0 && c.index < int(owners.size())) {
        owners[std::size_t(c.index)] = source >= 0 && source < sources_ ? source : -1;
    }
}

std::vector<std::vector<CharacterRef>> PlayersSetup::owned() const {
    std::vector<std::vector<CharacterRef>> out(static_cast<std::size_t>(sources_));
    for (int i = 0; i < batters(); ++i) {
        if (const int s = batterOwner_[std::size_t(i)]; s >= 0) {
            out[std::size_t(s)].push_back({CharacterKind::Batter, i});
        }
    }
    for (int i = 0; i < crawlers(); ++i) {
        if (const int s = crawlerOwner_[std::size_t(i)]; s >= 0) {
            out[std::size_t(s)].push_back({CharacterKind::Crawler, i});
        }
    }
    return out;
}

void PlayersSetup::apply(sp::ControlAssignment& controls) const {
    const auto lists = owned();
    for (std::size_t s = 0; s < lists.size(); ++s) {
        controls.assign(int(s), lists[s]);
    }
}

sp::SessionSetup PlayersSetup::sessionSetup() const {
    return {batters(), crawlers(), sources_};
}

std::string characterName(CharacterRef c) {
    return std::string(c.kind == CharacterKind::Batter ? "Batter " : "Crawler ") +
           std::to_string(c.index + 1);
}

std::string sourceName(int source) {
    return source == 0 ? "Keyboard" : "Gamepad " + std::to_string(source);
}

} // namespace puppetworks
