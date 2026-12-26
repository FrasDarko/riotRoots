#include "practice/practice.hpp"

#include "enemies/pollenOrb.hpp"
#include "play/tuningFile.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string_view>
#include <utility>

namespace seedAndSprocket {
namespace {
/// Where she starts in no room they hang about her: so far to either side and up, metres.
constexpr double asideM = 8, upM = 7;
constexpr std::array<double, 4> rates{1, .5, .25, .1};
constexpr std::array<const char*, 4> rateNames{"1", "1/2", "1/4", "1/10"};

/// The aim's numbers that have buttons: a small step and a large one, as shown.
struct Adjusted {
    std::string_view key;
    double play::SwingSettings::* member;
    double little, much;
    bool heights = false, eitherWay = false;
};
constexpr std::array adjusted{
    Adjusted{"aimDeg", &play::SwingSettings::aimDeg, 1, 5},
    Adjusted{"seekDeg", &play::SwingSettings::seekDeg, 1, 5, false, true},
    Adjusted{"seekHeights", &play::SwingSettings::seekHeights, .5, 2, true},
    Adjusted{"zoneAhead", &play::SwingSettings::zoneAhead, .05, .2, true},
    Adjusted{"zoneBehind", &play::SwingSettings::zoneBehind, .05, .2, true},
    Adjusted{"zoneAside", &play::SwingSettings::zoneAside, .05, .2, true},
};
} // namespace

void Practice::act(Act act) {
    switch (act) {
    case Act::More:
        add(1);
        break;
    case Act::Few:
        few();
        break;
    case Act::Aim:
        aim_ = !aim_;
        break;
    case Act::Slower:
        slower();
        break;
    case Act::Reset:
        reset();
        break;
    }
}

void Practice::few() {
    count_ = count_ == 1 ? 5 : 1;
    ++draw_;
    foes_->clear(session_->strikeables());
    placeEnemies();
}

void Practice::add(int count) {
    count_ += count;
    placeEnemies();
}

void Practice::slower() {
    rate_ = (rate_ + 1) % int(rates.size());
    session_->timeScale = rates[std::size_t(rate_)];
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
    foes_->clear(session_->strikeables());
    placeEnemies();
}

/// As many as there are to be: those that are there already stay as they are.
void Practice::placeEnemies() {
    if (session_->batterCount() == 0) {
        return;
    }
    using prkos::math::Vec2;
    const Vec2 her = session_->batter(0).spawn - Vec2{0, play::unitsPerMetre};
    const enemies::Room room = foes_->roomOf(her).value_or(enemies::Room{
        her - Vec2{asideM, upM} * play::unitsPerMetre, her + Vec2{asideM, 1} * play::unitsPerMetre});
    const auto homes = enemies::pollenHomesIn(*arena_, room, her, draw_,
                                              {.count = count_, .spacingM = 1.5, .fromSpawnM = 1.5});
    for (std::size_t i = foes_->all().size(); i < homes.size(); ++i) {
        foes_->spawn(enemies::EnemyKind::PollenOrb, homes[i]);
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

void Practice::save() {
    try {
        play::saveTuning(*tuning_, file_);
        saved_ = tuning_->batter.swingSettings;
        failed_.clear();
    } catch (const std::exception& error) {
        failed_ = error.what();
    }
}

void Practice::aimRows(std::vector<CornerRow>& rows) {
    play::SwingSettings& now = tuning_->batter.swingSettings;
    const double heightM = tuning_->batter.model.params.height / play::unitsPerMetre;
    for (const Adjusted& one : adjusted) {
        const auto& slider = *std::ranges::find(play::swingSettingsSliders(), one.key,
                                                &play::Slider<play::SwingSettings>::key);
        CornerRow row;
        for (const double by : {-one.much, -one.little, one.little, one.much}) {
            char text[16];
            std::snprintf(text, sizeof text, "%+g", by);
            row.buttons.push_back(
                {text, [this, &slider, by] {
                     play::SwingSettings& swing = tuning_->batter.swingSettings;
                     before_ = before_.value_or(swing);
                     slider.set(swing, std::clamp(slider.shown(swing) + by, slider.minimum, slider.maximum));
                 }});
        }
        const double shown = slider.shown(now);
        char text[96];
        const std::string label(slider.label);
        if (one.heights) {
            std::snprintf(text, sizeof text, "%s %.2f x her height = %.2f m", label.c_str(), shown,
                          shown * heightM);
        } else {
            std::snprintf(text, sizeof text, "%s %s%g\u00b0", label.c_str(), one.eitherWay ? "\u00b1" : "",
                          shown);
        }
        row.text = text;
        rows.push_back(std::move(row));
    }
    const std::string saved = saved_ && *saved_ == now ? "saved: " + file_.string() : "";
    rows.push_back({.buttons = {{"as before",
                                 [this] {
                                     if (before_) {
                                         for (const Adjusted& one : adjusted) {
                                             tuning_->batter.swingSettings.*one.member = *before_.*one.member;
                                         }
                                     }
                                 }},
                                {"save", [this] { save(); }}},
                    .text = failed_.empty() ? saved : "not saved: " + failed_});
}

std::vector<CornerRow> Practice::rows() {
    const bool layered = tuning_->batter.layered;
    std::vector<CornerRow> out;
    const auto more = [this](int count) { return [this, count] { add(count); }; };
    out.push_back({.buttons = {{"N +1", more(1)},
                               {"+10", more(10)},
                               {"+100", more(100)},
                               {"T 1 or 5", [this] { act(Act::Few); }}},
                   .text = "enemies " + std::to_string(foes_->all().size())});
    out.push_back(
        {.buttons = {{std::string("G speed ") + rateNames[std::size_t(rate_)], [this] { act(Act::Slower); }},
                     {"Backspace all back", [this] { act(Act::Reset); }}},
         .text = std::string("click: start here  L layers ") + (layered ? "on" : "off")});
    out.push_back({.buttons = {{std::string("H aim ") + (aim_ ? "on" : "off"), [this] { act(Act::Aim); }}},
                   .text = aim_ ? "" : "its angles and distances, to change"});
    if (aim_) { // (and no costs: the picture needs the room)
        aimRows(out);
        return out;
    }
    if (!layered || session_->batterCount() == 0) {
        return out;
    }
    const auto whole = [](double microseconds) { return std::to_string(std::lround(microseconds)); };
    std::string text = "pose " + whole(usual_.microseconds()) + " us:";
    const auto layers = prkos::layers::allLayers();
    for (std::size_t i = 0; i < layers.size(); ++i) {
        if (i == (layers.size() + 1) / 2) {
            out.push_back({.text = std::exchange(text, " ")});
        }
        text += "  " + std::string(prkos::layers::labelOf(layers[i])) + " " + whole(usual_[layers[i]]);
    }
    out.push_back({.text = std::move(text)});
    return out;
}
} // namespace seedAndSprocket
