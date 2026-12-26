#include "practice/practice.hpp"

#include "enemies/pollenOrb.hpp"
#include "play/tuningFile.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <span>
#include <string>
#include <string_view>

namespace seedAndSprocket {
namespace {
/// Where she starts in no room they hang about her: so far to either side and up, metres.
constexpr double asideM = 8, upM = 7;
constexpr std::array<double, 4> rates{1, .5, .25, .1};
constexpr std::array<const char*, 4> rateNames{"1", "1/2", "1/4", "1/10"};

/// A slider by its key in the tuning's table, and its text: short, for four columns in a small window, and in
/// the letters SDL has. "x" and "H" stand for times and her height.
struct Shown {
    std::string_view key, label, unit;
};
constexpr std::array swings{Shown{"aimDeg", "Standing aim", "\u00b0"},
                            Shown{"carry", "Her speed", "%"},
                            Shown{"seekDeg", "Auto aim", "\u00b0"},
                            Shown{"airSeekDeg", "Air auto aim", "\u00b0"},
                            Shown{"seekHeights", "Aim reach", " H"},
                            Shown{"aimKeptSeconds", "Aim kept", " ms"},
                            Shown{"loadSeconds", "Get ready", " ms"},
                            Shown{"opensSeconds", "Hits from", " ms"},
                            Shown{"contactSeconds", "Contact", " ms"},
                            Shown{"closesSeconds", "Hits until", " ms"},
                            Shown{"remembersSeconds", "Remember", " ms"},
                            Shown{"endsSeconds", "Ends", " ms"},
                            Shown{"zoneAhead", "Zone ahead", " H"},
                            Shown{"zoneBehind", "Zone behind", " H"},
                            Shown{"zoneAside", "Zone height", " H"},
                            Shown{"zoneInFlight", "Zone flying", "x"},
                            Shown{"recoil", "Recoil", "%"}};
constexpr std::array flights{
    Shown{"speed", "Orb speed", "x"},       Shown{"keeps", "Bounce speed", "%"},
    Shown{"bounces", "Bounces", ""},        Shown{"again", "Hit again", "x"},
    Shown{"mostSpeed", "Orb fastest", "x"}, Shown{"squashSeconds", "Squash", " ms"},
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
    case Act::Sliders:
        sliders_ = !sliders_;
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

void Practice::undo() {
    if (before_) {
        tuning_->batter.swingSettings = before_->swing;
        tuning_->flight = before_->flight;
    }
}

void Practice::save() {
    try {
        play::saveTuning(*tuning_, file_);
        saved_ = now();
        failed_.clear();
    } catch (const std::exception& error) {
        failed_ = error.what();
    }
}

std::vector<PanelSlider> Practice::sliders() {
    std::vector<PanelSlider> out;
    if (!sliders_) {
        return out;
    }
    const auto add = [&]<typename T>(std::span<const Shown> those, std::span<const play::Slider<T>> table,
                                     T& numbers) {
        for (const Shown& one : those) {
            const play::Slider<T>& slider = *std::ranges::find(table, one.key, &play::Slider<T>::key);
            const double shown = slider.shown(numbers), range = slider.maximum - slider.minimum;
            char number[32];
            std::snprintf(number, sizeof number, " %.*f", slider.decimals(), shown);
            out.push_back({.text = std::string(one.label) + number + std::string(one.unit),
                           .share = (shown - slider.minimum) / range,
                           .set = [this, &slider, &numbers, range](double share) {
                               before_ = before_.value_or(now());
                               const double steps = std::round(share * range / slider.step);
                               slider.set(numbers,
                                          std::min(slider.minimum + steps * slider.step, slider.maximum));
                           }});
        }
    };
    add(flights, play::flightSliders(), tuning_->flight);
    add(swings, play::swingSettingsSliders(), tuning_->batter.swingSettings);
    return out;
}

std::vector<CornerRow> Practice::rows() {
    std::vector<CornerRow> out;
    const auto more = [this](int count) { return [this, count] { add(count); }; };
    const auto onOff = [](bool on) { return on ? "on" : "off"; };
    out.push_back({.buttons = {{"N +1", more(1)},
                               {"+10", more(10)},
                               {"+100", more(100)},
                               {"T 1 or 5", [this] { act(Act::Few); }}},
                   .text = "enemies " + std::to_string(foes_->all().size())});
    out.push_back(
        {.buttons = {{std::string("G speed ") + rateNames[std::size_t(rate_)], [this] { act(Act::Slower); }},
                     {"Backspace all back", [this] { act(Act::Reset); }}},
         .text = "click: start here"});
    const bool saved = failed_.empty() && saved_ && *saved_ == now();
    out.push_back({.buttons = {{std::string("H aim ") + onOff(aim_), [this] { act(Act::Aim); }},
                               {std::string("P sliders ") + onOff(sliders_), [this] { act(Act::Sliders); }},
                               {"as before", [this] { undo(); }},
                               {"save", [this] { save(); }}},
                   .text = !failed_.empty() ? "not saved: " + failed_
                           : saved          ? "saved: " + file_.string()
                                            : ""});
    return out;
}
} // namespace seedAndSprocket
