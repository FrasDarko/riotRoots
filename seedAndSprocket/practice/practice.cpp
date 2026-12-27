#include "practice/practice.hpp"

#include "enemies/pollenOrb.hpp"
#include "play/tuningFile.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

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
constexpr std::array divisions{
    Shown{"meanSeconds", "Divides every", " s"},
    Shown{"mostInRoom", "Orbs per room", ""},
    Shown{"speed", "Part speed", " m/s"},
    Shown{"apart", "Part to", " m"},
};
/// About where she starts: no enemy hangs too close to it.
prkos::math::Vec2 shoulders(prkos::math::Vec2 spawn) {
    return spawn - prkos::math::Vec2{0, play::unitsPerMetre};
}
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
    if (!full_ && count_ == 5 && roomsHaveNumbers()) {
        full_ = true;
        count_ = 0;
    } else {
        count_ = !full_ && count_ == 1 ? 5 : 1;
        full_ = false;
    }
    ++draw_;
    placeEnemies();
}

void Practice::add(int count) {
    count_ += count;
    addToHers(count);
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
    placeEnemies();
}

bool Practice::roomsHaveNumbers() const {
    return std::ranges::any_of(foes_->rooms(), [](const enemies::Room& room) { return bool(room.most); });
}

enemies::Room Practice::herRoom() const {
    using prkos::math::Vec2;
    const Vec2 her = shoulders(session_->batter(0).spawn);
    return foes_->roomOf(her).value_or(enemies::Room{her - Vec2{asideM, upM} * play::unitsPerMetre,
                                                     her + Vec2{asideM, 1} * play::unitsPerMetre});
}

int Practice::numberedRoom() const {
    if (session_->batterCount() == 0) {
        return -1;
    }
    const int room = foes_->roomAt(play::shouldersOf(session_->batter(0)));
    return room >= 0 && foes_->rooms()[std::size_t(room)].most ? room : -1;
}

void Practice::setMost(int room, std::optional<int> most) {
    if (foes_->rooms()[std::size_t(room)].most == most) {
        return;
    }
    foes_->setMost(room, most);
    if (!full_) {
        return;
    }
    const prkos::math::Vec2 her = shoulders(session_->batter(0).spawn);
    foes_->clear(session_->strikeables(), room);
    enemies::fillRoom(*foes_, room, her, draw_);
    if (room == foes_->roomAt(her)) {
        places_ = most.value_or(0);
        addToHers(count_);
    }
}

/// All of them anew.
void Practice::placeEnemies() {
    foes_->clear(session_->strikeables());
    if (session_->batterCount() == 0) {
        return;
    }
    places_ = 0;
    if (full_) {
        enemies::fillRooms(*foes_, shoulders(session_->batter(0).spawn), draw_);
        places_ = herRoom().most.value_or(0);
    }
    addToHers(count_);
}

void Practice::addToHers(int count) {
    if (session_->batterCount() == 0) {
        return;
    }
    enemies::PollenPlacement placement = enemies::inRoom;
    placement.count = places_ + count;
    const enemies::Room room = herRoom();
    const auto homes = enemies::pollenHomesIn(foes_->wallsIn(room), room,
                                              shoulders(session_->batter(0).spawn), draw_, placement);
    for (; places_ < int(homes.size()); ++places_) {
        foes_->spawn(enemies::EnemyKind::PollenOrb, homes[std::size_t(places_)]);
    }
}

void Practice::undo() {
    if (before_) {
        tuning_->batter.swingSettings = before_->swing;
        tuning_->flight = before_->flight;
        tuning_->division = before_->division;
    }
    for (std::size_t i = 0; i < levels_.size(); ++i) {
        setMost(int(i), levels_[i]);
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
    const auto place = [&]<typename T>(const Shown& one, const play::Slider<T>& slider, const T& numbers,
                                       std::function<void(double)> set) {
        const double shown = slider.shown(numbers), range = slider.maximum - slider.minimum;
        char number[32];
        std::snprintf(number, sizeof number, " %.*f", slider.decimals(), shown);
        out.push_back({.text = std::string(one.label) + number + std::string(one.unit),
                       .share = std::clamp((shown - slider.minimum) / range, 0., 1.),
                       .set = [&slider, range, set = std::move(set)](double share) {
                           const double steps = std::round(share * range / slider.step);
                           set(std::min(slider.minimum + steps * slider.step, slider.maximum));
                       }});
    };
    const auto add = [&]<typename T>(std::span<const Shown> those, std::span<const play::Slider<T>> table,
                                     T& numbers) {
        for (const Shown& one : those) {
            const play::Slider<T>& slider = *std::ranges::find(table, one.key, &play::Slider<T>::key);
            if constexpr (std::is_same_v<T, play::DivisionTuning>) {
                if (const int room = numberedRoom(); room >= 0 && one.key == "mostInRoom") {
                    place(one, slider, T{.mostInRoom = *foes_->rooms()[std::size_t(room)].most},
                          [this, room](double most) { setMost(room, int(most)); });
                    continue;
                }
            }
            place(one, slider, numbers, [this, &slider, &numbers](double shown) {
                before_ = before_.value_or(now());
                slider.set(numbers, shown);
            });
        }
    };
    add(flights, play::flightSliders(), tuning_->flight);
    add(divisions, play::divisionSliders(), tuning_->division);
    add(swings, play::swingSettingsSliders(), tuning_->batter.swingSettings);
    return out;
}

std::vector<CornerRow> Practice::rows() {
    std::vector<CornerRow> out;
    const auto more = [this](int count) { return [this, count] { add(count); }; };
    const auto onOff = [](bool on) { return on ? "on" : "off"; };
    out.push_back(
        {.buttons = {{"N +1", more(1)},
                     {"+10", more(10)},
                     {"+100", more(100)},
                     {roomsHaveNumbers() ? "T 1, 5 or full" : "T 1 or 5", [this] { act(Act::Few); }}},
         .text = "enemies " + std::to_string(foes_->all().size())});
    out.push_back(
        {.buttons = {{std::string("G speed ") + rateNames[std::size_t(rate_)], [this] { act(Act::Slower); }},
                     {"Backspace all back", [this] { act(Act::Reset); }}},
         .text = "click: start here"});
    const bool saved = failed_.empty() && saved_ && *saved_ == now();
    const bool asLevel = std::ranges::equal(foes_->rooms(), levels_, {}, &enemies::Room::most);
    out.push_back({.buttons = {{std::string("H aim ") + onOff(aim_), [this] { act(Act::Aim); }},
                               {std::string("P sliders ") + onOff(sliders_), [this] { act(Act::Sliders); }},
                               {"as before", [this] { undo(); }},
                               {"save", [this] { save(); }}},
                   .text = !failed_.empty() ? "not saved: " + failed_
                           : saved ? "saved: " + file_.string() + (asLevel ? "" : ", rooms' orbs: in Foundry")
                                   : ""});
    return out;
}
} // namespace seedAndSprocket
