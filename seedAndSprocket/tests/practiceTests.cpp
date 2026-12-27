// game.practice.<rule>: practising in the running game (practice/practice.hpp), without a window.
//   enemies  one more and a hundred more join those that hang there, as many as asked for; each free; all
//   back
//            leaves their number; one or five
//   rooms    where the level says how many live in a room, the slider is that number of the room she is in,
//            and fills it anew; the other rooms stay as they are; it can be undone
//   aim      the picture's zone, angles and distances are those the strikes go by, in the air too
//   numbers  the sliders change the strike and the flight for the next strike; the corner's buttons undo that
//            and write it to the file
//   corner   a click does what its button says, and only on the panel
//   sliders  a press sets a slider and holds it until it is let go; they lie along the bottom, their text cut
// Usage: practice_tests <rule>
#include "play/tuningFile.hpp"
#include "practice/practice.hpp"
#include "prkos/schrodinger/disc.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>

using namespace seedAndSprocket;
using prkos::math::Vec2;
using Act = Practice::Act;

namespace {
void require(bool ok, const std::string& what) {
    if (!ok) {
        throw std::runtime_error(what);
    }
}

// A closed hall 27 m wide and 20 m high.
play::Course hall() {
    play::Course c;
    c.name = "practice";
    c.width = 700;
    c.height = 600;
    c.polygons = {{{0, 560}, {700, 560}, {700, 600}, {0, 600}},
                  {{0, 0}, {700, 0}, {700, 20}, {0, 20}},
                  {{0, 0}, {20, 0}, {20, 600}, {0, 600}},
                  {{680, 0}, {700, 0}, {700, 600}, {680, 600}}};
    c.spawns.batters = {{300, 559}};
    return c;
}

struct Room {
    play::CourseMap map{hall()};
    play::Arena arena = map.arena();
    play::SessionTuning tuning;
    play::SeedBehaviours behaviours;
    play::SeedKinds kinds{behaviours};
    play::Session session{arena, tuning, kinds, behaviours, {.crawlers = 0, .experiment = true}};
    enemies::Enemies foes;
    Practice practice;

    explicit Room(std::filesystem::path file = "practice.json",
                  std::vector<enemies::Room> rooms = {{{20, 20}, {680, 560}}})
        : foes(arena, std::move(rooms)), practice(session, foes, arena, tuning, std::move(file)) {
        practice.reset();
    }
    /// @return The button that says so, or none.
    std::optional<CornerButton> button(std::string_view text) {
        for (CornerRow& row : practice.rows()) {
            for (CornerButton& one : row.buttons) {
                if (one.text.find(text) != std::string::npos) {
                    return one;
                }
            }
        }
        return {};
    }
    /// @return The slider whose label it is, before its number; they are shown for it.
    PanelSlider slider(std::string_view label) {
        if (auto show = button("P sliders off")) {
            show->press();
        }
        for (PanelSlider& one : practice.sliders()) {
            if (one.text.starts_with(std::string(label) + " ")) {
                return one;
            }
        }
        throw std::runtime_error("no slider " + std::string(label));
    }
};

void enemiesJoin() {
    Room room;
    const auto count = [&] { return room.foes.all().size(); };
    require(count() == 1, "one at first");
    const Vec2 first = room.foes.all()[0].position;
    room.practice.act(Act::More);
    room.practice.act(Act::More);
    require(count() == 3, "one more each time");
    room.button("+10")->press();
    require(count() == 13, "ten more");
    for (int i = 0; i < 10; ++i) {
        room.button("+100")->press();
    }
    require(count() == 1013, "there can be as many as one likes: " + std::to_string(count()));
    require(length(room.foes.all()[0].position - first) == 0, "those that were there stay");
    for (const enemies::Enemy& one : room.foes.all()) {
        require(!prkos::schrodinger::discTouches(room.arena.solid, one.position, .25 * play::unitsPerMetre),
                "one in the rock");
        require(length(one.position - room.session.batter(0).body.position) > play::unitsPerMetre,
                "one on top of her");
    }
    room.practice.act(Act::Reset);
    require(count() == 1013 && length(room.foes.all()[0].position - first) == 0, "all back where they were");
    room.practice.act(Act::Few);
    require(count() == 1, "one again");
    room.practice.act(Act::Few);
    require(count() == 5, "or five");

    // They multiply by themselves; one more is still one more, and all back leaves those that were placed.
    room.tuning.division = {.meanSeconds = 1, .mostInRoom = 9};
    room.session.eachStep = [&](double seconds, std::span<const play::PlayEvent> hits) {
        room.foes.step(seconds, room.session.strikeables(), hits, room.tuning.flight.rules({}),
                       room.tuning.division);
    };
    for (int i = 0; i < 6 * 60; ++i) {
        room.session.step(1. / 60, {});
    }
    require(count() == 9, "as many as a room takes: " + std::to_string(count()));
    room.practice.act(Act::More);
    require(count() == 10, "one more than that by hand");
    room.practice.act(Act::Reset);
    require(count() == 6, "all back: five and the one");
}

/// Two rooms with numbers of their own: the slider is that of the one she is in.
void rooms() {
    const std::filesystem::path file = std::filesystem::temp_directory_path() / "practice-rooms-test.json";
    Room room(file, {{{20, 20}, {400, 560}, 6}, {{400, 20}, {680, 560}, 10}});
    const auto in = [&](int which) {
        std::vector<Vec2> places;
        for (const enemies::Enemy& one : room.foes.all()) {
            if (one.room == which) {
                places.push_back(one.position);
            }
        }
        return places;
    };
    const auto shown = [&] { return room.slider("Orbs per room").text; };
    require(in(0).size() == 6 && in(1).size() == 10, "full at the start");
    require(shown() == "Orbs per room 6", "hers: " + shown());
    const auto first = in(0), others = in(1);
    room.slider("Orbs per room").set(11. / 39);
    require(in(0).size() == 12 && in(1) == others, "as many as it says, and the other room as it was");
    require(shown() == "Orbs per room 12" && room.tuning.division == play::DivisionTuning{}, "hers alone");
    room.practice.act(Act::Reset);
    require(in(0).size() == 12 && in(1) == others, "all back: as many");

    room.session.moveSpawn({play::CharacterKind::Batter, 0}, {600, 559});
    require(shown() == "Orbs per room 10", "in the other room it is the other's: " + shown());
    room.slider("Orbs per room").set(0);
    require(in(0).size() == 12 && in(1).size() == 1, "one at least");
    room.practice.act(Act::More);
    require(in(1).size() == 2, "one more by hand");
    room.slider("Orbs per room").set(2. / 39);
    require(in(1).size() == 4, "three, and the one by hand");

    room.button("save")->press();
    require(room.practice.rows().back().text.find("Foundry") != std::string::npos,
            "it says what is not saved here");
    room.button("as before")->press();
    require(in(0) == first && in(1).size() == 11, "as the level has it, and the one by hand");
    require(room.practice.rows().back().text.find("Foundry") == std::string::npos, "nothing else is left");
    std::filesystem::remove(file);

    // One orb in her room: the number is only the most there can be.
    room.practice.act(Act::Few);
    require(room.foes.all().size() == 1, "one");
    room.slider("Orbs per room").set(1);
    require(room.foes.all().size() == 1 && shown() == "Orbs per room 40", "it stays one");
}

void aim() {
    Room room;
    room.foes.clear(room.session.strikeables());
    room.session.step(.1, {}); // (she stands)
    const double height = room.tuning.batter.model.params.height;
    const Vec2 middle = room.session.batter(0).body.position - Vec2{0, height / 2};
    const auto at = [&](Vec2 from, double deg, double far) {
        const double a = deg * std::numbers::pi / 180;
        return from + Vec2{std::cos(a), -std::sin(a)} * far;
    };
    auto& things = room.session.strikeables();
    const auto nothing = room.session.aimPictureOf(0);
    require(nothing.thing == 0 && length(nothing.from - middle) < 1e-9 && nothing.others.empty(), "nobody");
    require(std::abs(nothing.zoneMost.x - middle.x - 1.4 * height) < 1e-9 &&
                std::abs(middle.x - nothing.zoneLeast.x - .28 * height) < 1e-9 &&
                std::abs(nothing.zoneMost.y - middle.y - .63 * height) < 1e-9,
            "the zone");
    const Vec2 orb = middle + Vec2{30, 0};
    const auto struck = things.add({.position = orb, .radius = 3});
    const auto up = things.add({.position = at(orb, 52, 180), .radius = 3});
    const auto beyond = things.add({.position = at(orb, 63, 260), .radius = 3});
    const auto aside = things.add({.position = at(orb, 32, 150), .radius = 3});
    things.add({.position = at(orb, 0, 9 * height), .radius = 3}); // (out of reach)
    const auto look = [&](std::uint32_t id) {
        const auto picture = room.session.aimPictureOf(0);
        const auto found = std::ranges::find(picture.others, id, &play::AimPicture::Other::thing);
        require(found != picture.others.end(), "one that is within reach is missing");
        return *found;
    };
    require(room.session.aimPictureOf(0).thing == struck && room.session.aimPictureOf(0).others.size() == 3,
            "what is struck, and those within reach");
    require(std::abs(look(up).deg - 52) < 1e-6 && std::abs(look(up).far - 180) < 1e-6, "angle and distance");
    require(look(up).way == 1 && look(up).sentAt && !look(beyond).sentAt && look(beyond).way == 1,
            "the nearest by the way up is the one");
    require(!look(aside).way && !look(aside).sentAt, "32 degrees lie by no way");
    require(room.session.launchOf(0, 1)->target == up, "as the strike has it");

    room.practice.act(Act::Aim);
    require(room.practice.showsAim(), "the picture is on");
    room.slider("Auto aim").set(20. / 45);
    room.slider("Standing aim").set(50. / 90);
    require(look(aside).way == 1 && room.session.launchOf(0, 1)->target == aside,
            "the sliders change them for the strikes at once");

    // In the air the ways up and down are others, here a fall to the right.
    auto& body = room.session.batter(0).body;
    body.onGround = false;
    body.velocity = {100, 300};
    const auto falling = room.session.aimPictureOf(0);
    const double lean =
        std::asin(100 / room.tuning.flight.rules(room.tuning.batter.model.params).launchSpeed) * 180 /
        std::numbers::pi;
    require(std::abs(falling.way(-1).deg - (lean - 90)) < 1e-9 && falling.way(-1).seekDeg == 5,
            "down, with her speed sideways");
    require(std::abs(falling.way(1).deg - (90 - lean)) < 1e-9 && falling.way(0).deg == 0, "up the same");
    for (const int way : {-1, 0, 1}) {
        const Vec2 off = room.session.launchOf(0, way)->direction - falling.direction(falling.way(way).deg);
        require(room.session.launchOf(0, way)->target != 0 || length(off) < 1e-9, "as the strike has it");
    }
}

void numbers() {
    const std::filesystem::path file = std::filesystem::temp_directory_path() / "practice-numbers-test.json";
    Room room(file);
    const play::SwingSettings& swing = room.tuning.batter.swingSettings;
    require(room.practice.sliders().empty(), "none are shown until they are asked for");
    const auto shown = [&](std::string_view label) { return room.slider(label).text; };
    require(shown("Orb speed") == "Orb speed 2.2x", shown("Orb speed"));
    require(shown("Air auto aim") == "Air auto aim 5\u00b0", shown("Air auto aim"));
    room.slider("Orb speed").set(1);
    room.slider("Bounce speed").set(.5);
    room.slider("Bounces").set(.5);
    room.slider("Contact").set((90. - 20) / 280);
    room.slider("Air auto aim").set(8.2 / 45);
    require(room.tuning.flight.speed == 5 && room.tuning.flight.keeps == .75 &&
                room.tuning.flight.bounces == 10,
            "the flight's");
    room.slider("Divides every").set(.5);
    room.slider("Orbs per room").set(1); // (a room without a number of its own)
    room.slider("Part to").set(0);
    require(room.tuning.division.meanSeconds == 60 && room.tuning.division.mostInRoom == 40 &&
                room.tuning.division.apart == .5 * play::unitsPerMetre,
            "the division's");
    require(std::abs(swing.contactSeconds - .09) < 1e-9 && swing.airSeekDeg == 8, "the strike's, in steps");
    for (const PanelSlider& one : room.practice.sliders()) {
        require(one.share >= 0 && one.share <= 1, one.text);
        const play::SwingSettings before = swing;
        const play::FlightTuning flight = room.tuning.flight;
        one.set(one.share);
        const double off = std::abs(before.contactSeconds - swing.contactSeconds);
        require(off < 1e-9 && flight.bounces == room.tuning.flight.bounces, "where it is it changes nothing");
    }
    room.button("save")->press();
    play::SessionTuning read;
    play::loadTuning(read, file);
    require(read.batter.swingSettings == swing && read.flight == room.tuning.flight &&
                read.division == room.tuning.division,
            "saved");
    room.button("as before")->press();
    require(swing == play::SwingSettings{} && room.tuning.flight == play::FlightTuning{} &&
                room.tuning.division == play::DivisionTuning{},
            "and undone");
    std::filesystem::remove(file);

    room.button("P sliders on")->press();
    require(room.practice.sliders().empty() && room.button("P sliders off"), "they can be put away");
}

void corner() {
    CornerPanel panel;
    int less = 0, more = 0;
    panel.place({{.text = "60 fps"}});
    require(!panel.press({10, 10}), "a panel without buttons takes no click");
    panel.place({{.text = "60 fps"},
                 {.buttons = {{"-", [&] { ++less; }}, {"+", [&] { ++more; }}}, .text = "of them"}});
    int own = 0;
    for (int x = 0; x < 400; ++x) {
        own += panel.press({double(x), 34}) ? 1 : 0;
    }
    // Two buttons 16 letters' points wide, twice as large; the rest of the panel is the panel's too.
    require(less > 28 && less < 36 && more == less, "each button by itself: " + std::to_string(less));
    require(own > 150 && own < 260, "the panel ends where its text does: " + std::to_string(own));
    require(!panel.press({20, 200}), "below it is the game");
}

void sliders() {
    SliderPanel panel;
    require(!panel.press({5, 1075}), "nothing there without sliders");
    std::vector<double> numbers(9, .5);
    const auto place = [&](std::size_t count, double width) {
        std::vector<PanelSlider> all;
        for (std::size_t i = 0; i < count; ++i) {
            all.push_back({"100\u00b0 " + std::string(60, 'x'), numbers[i],
                           [&numbers, i](double share) { numbers[i] = share; }});
        }
        panel.place(std::move(all), width, 1080);
    };
    place(9, 1920);
    const auto& back = panel.back();
    require(back.x == 0 && back.width == 1920 && back.y + back.height == 1080, "along the bottom");
    for (std::size_t i = 0; i < 9; ++i) {
        const auto& one = panel.placed()[i];
        require(one.box.x > 0 && one.box.x + one.box.width < 1920 && one.box.y >= back.y &&
                    one.box.y + one.box.height <= 1080,
                "all of them in the picture");
        const double letters = double(one.slider.text.size()) - 1; // (the degree sign has two bytes)
        require(letters >= 18 && one.textAt.x + 16 * letters <= one.box.x + one.box.width,
                "the text on its bar");
        for (std::size_t j = 0; j < i; ++j) {
            const auto& other = panel.placed()[j].box;
            require(one.box.x >= other.x + other.width || one.box.y >= other.y + other.height, "apart");
        }
    }
    const auto box = panel.placed()[4].box;
    const auto at = [&](double share) { return box.x + share * box.width; };
    require(panel.press({at(.25), box.y + 3}) && std::abs(numbers[4] - .25) < 1e-9, "a press sets it");
    place(9, 1920); // (the next frame)
    panel.drag({at(.75), 20});
    require(std::abs(numbers[4] - .75) < 1e-9, "held wherever the pointer goes");
    panel.drag({at(3), 20});
    require(numbers[4] == 1, "as far as it goes");
    panel.release();
    panel.drag({at(.1), box.y + 3});
    require(numbers[4] == 1, "let go");
    require(panel.press({1, 1079}) && !panel.press({at(.5), back.y - 1}), "beside the bars, and above them");
    for (std::size_t i = 0; i < 9; ++i) {
        require(numbers[i] == (i == 4 ? 1 : .5), "no other one");
    }
    place(0, 1920);
    require(!panel.press({5, 1075}), "put away");
}
} // namespace

int main(int argc, char** argv) try {
    const std::string_view rule = argc > 1 ? argv[1] : "";
    if (rule == "enemies") {
        enemiesJoin();
    } else if (rule == "rooms") {
        rooms();
    } else if (rule == "aim") {
        aim();
    } else if (rule == "numbers") {
        numbers();
    } else if (rule == "corner") {
        corner();
    } else if (rule == "sliders") {
        sliders();
    } else {
        std::fprintf(stderr, "usage: practice_tests enemies|rooms|aim|numbers|corner|sliders\n");
        return 2;
    }
    std::printf("game.practice.%s: passed\n", argv[1]);
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "game.practice FAILED: %s\n", error.what());
    return 1;
}
