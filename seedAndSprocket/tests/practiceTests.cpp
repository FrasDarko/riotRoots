// game.practice.<rule>: practising in the running game (practice/practice.hpp), without a window.
//   enemies  one more and a hundred more join those that hang there, as many as asked for; each free; all
//   back
//            leaves their number; one or five
//   aim      the picture's zone, angles and distances are those the strikes go by; its buttons change them
//   for the
//            next strike, undo that and write them to the file
//   corner   a click does what its button says, and only on the panel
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
    enemies::Enemies foes{arena, {{{20, 20}, {680, 560}}}};
    Practice practice;

    explicit Room(std::filesystem::path file = "practice.json")
        : practice(session, foes, arena, tuning, std::move(file)) {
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
    /// A button of the row whose text begins so.
    void press(std::string_view row, std::string_view text) {
        for (CornerRow& one : practice.rows()) {
            for (CornerButton& it : one.buttons) {
                if (one.text.starts_with(row) && it.text == text) {
                    it.press();
                    return;
                }
            }
        }
        throw std::runtime_error("no button " + std::string(text) + " at " + std::string(row));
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
}

void aim() {
    const std::filesystem::path file = std::filesystem::temp_directory_path() / "practice-aim-test.json";
    Room room(file);
    room.foes.clear(room.session.strikeables());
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

    require(!room.button("save"), "the numbers come with the picture");
    room.practice.act(Act::Aim);
    require(room.practice.showsAim(), "the picture is on");
    room.press("Goes for another", "+5");
    room.press("Up and down aim", "-5");
    room.press("Up and down aim", "-5");
    require(room.tuning.batter.swingSettings.seekDeg == 20 && room.tuning.batter.swingSettings.aimDeg == 50,
            "the buttons change them");
    require(look(aside).way == 1 && room.session.launchOf(0, 1)->target == aside, "and the strikes at once");
    for (int i = 0; i < 40; ++i) {
        room.press("Goes for another", "+5");
    }
    require(room.tuning.batter.swingSettings.seekDeg == 45, "no further than they go");
    room.button("save")->press();
    play::SessionTuning read;
    play::loadTuning(read, file);
    require(read.batter.swingSettings.seekDeg == 45 && read.batter.swingSettings.aimDeg == 50, "saved");
    room.button("as before")->press();
    require(room.tuning.batter.swingSettings == play::SwingSettings{}, "and undone");
    std::filesystem::remove(file);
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
} // namespace

int main(int argc, char** argv) try {
    const std::string_view rule = argc > 1 ? argv[1] : "";
    if (rule == "enemies") {
        enemiesJoin();
    } else if (rule == "aim") {
        aim();
    } else if (rule == "corner") {
        corner();
    } else {
        std::fprintf(stderr, "usage: practice_tests enemies|aim|corner\n");
        return 2;
    }
    std::printf("game.practice.%s: passed\n", argv[1]);
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "game.practice FAILED: %s\n", error.what());
    return 1;
}
