#include "game/practice.hpp"

#include "prkos/schrodinger/disc.hpp"

#include <array>
#include <cmath>

namespace seedAndSprocket {
namespace {
/// Where they hang from where she starts, metres: three in a row for a strike on the ground, two for one in
/// a jump.
constexpr std::array<prkos::WorldPoint, 5> places{{{3, -1.}, {4.6, -1.}, {6.2, -1.}, {4.4, -3.8}, {7, -4.6}}};
constexpr std::array<double, 4> rates{1, .5, .25, .1};
constexpr std::array<const char*, 4> rateNames{"1", "1/2", "1/4", "1/10"};
/// Free space round a place, metres.
constexpr double clearM = .3;
constexpr Uint64 betweenLooks = 250'000'000;
} // namespace

bool Practice::key(SDL_Keycode key) {
    switch (key) {
    case SDLK_T:
        five_ = !five_;
        placeEnemies();
        return true;
    case SDLK_G:
        rate_ = (rate_ + 1) % int(rates.size());
        session_->timeScale = rates[std::size_t(rate_)];
        return true;
    case SDLK_BACKSPACE:
        reset();
        return true;
    default:
        return false;
    }
}

void Practice::reset() {
    for (int i = 0; i < session_->batterCount(); ++i) {
        session_->moveSpawn({play::CharacterKind::Batter, i}, session_->batter(i).spawn);
    }
    for (int i = 0; i < session_->crawlerCount(); ++i) {
        session_->moveSpawn({play::CharacterKind::Crawler, i}, session_->crawler(i).spawn);
    }
    for (play::Seed& seed : session_->seeds().all()) {
        seed.gone = true;
    }
    std::vector<play::PlayEvent> discarded;
    session_->seeds().removeGone(discarded);
    placeEnemies();
}

void Practice::placeEnemies() {
    foes_->clear(session_->strikeables());
    if (session_->batterCount() == 0) {
        return;
    }
    const prkos::math::Vec2 start = session_->batter(0).spawn;
    for (std::size_t i = 0; i < (five_ ? places.size() : 1); ++i) {
        const prkos::math::Vec2 at =
            start + prkos::math::Vec2{places[i].x, places[i].y} * play::unitsPerMetre;
        if (!prkos::schrodinger::discTouches(level_->arena().solid, at, clearM * play::unitsPerMetre)) {
            foes_->spawn(enemies::EnemyKind::PollenOrb, at);
        }
    }
}

Practice::~Practice() {
    if (session_->batterCount() > 0) {
        session_->batter(0).measureLayers(nullptr);
    }
}

void Practice::measure() {
    if (session_->batterCount() > 0) {
        usual_.follow(latest_, .05);
        session_->batter(0).measureLayers(&latest_);
    }
}

std::vector<std::string> Practice::lines() const {
    const bool layered = session_->tuning().batter.layered;
    std::vector<std::string> out{
        std::string("T enemies ") + (five_ ? "5" : "1") + "  G speed " + rateNames[std::size_t(rate_)] +
        "  Backspace all back  click: start here  L layers " + (layered ? "on" : "off")};
    if (!layered || session_->batterCount() == 0) {
        return out;
    }
    const auto whole = [](double microseconds) { return std::to_string(std::lround(microseconds)); };
    out.push_back("pose " + whole(usual_.microseconds()) + " us:");
    const auto layers = prkos::layers::allLayers();
    for (std::size_t i = 0; i < layers.size(); ++i) {
        if (i == (layers.size() + 1) / 2) {
            out.emplace_back(" ");
        }
        out.back() += "  " + std::string(prkos::layers::labelOf(layers[i])) + " " + whole(usual_[layers[i]]);
    }
    return out;
}

bool FileWatch::follow(Uint64 now) {
    if (now < next_) {
        return false;
    }
    next_ = now + betweenLooks;
    std::error_code missing;
    const auto written = std::filesystem::last_write_time(path_, missing);
    if (missing || written == seen_) {
        return false;
    }
    seen_ = written;
    try {
        read_(path_);
    } catch (const std::exception& error) {
        SDL_Log("Everything stays as it is. %s", error.what());
        return false;
    }
    SDL_Log("Read again: %s", path_.string().c_str());
    return true;
}
} // namespace seedAndSprocket
