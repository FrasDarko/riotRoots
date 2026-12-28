// engine.settings: files of numbers and switches, read by their names and written back.
#include "prkos/settings/settings.hpp"

#include <cstdio>
#include <stdexcept>
#include <vector>

namespace settings = prkos::settings;

namespace {
void require(bool ok, const std::string& what) {
    if (!ok) {
        throw std::runtime_error(what);
    }
}

struct Tuning {
    double height = 2, speed = .1;
    int bounces = 5;
    bool held = false;
    bool operator==(const Tuning&) const = default;
};
std::vector<settings::Field> fieldsOf(Tuning& t) {
    return {{"jump.up.height", &t.height, 0, 10},
            {"jump.held", &t.held},
            {"speed", &t.speed},
            {"orb.bounces", &t.bounces, 0, 9}};
}
constexpr settings::Format format{"test.tuning", 2};

void roundTrip() {
    Tuning plain, tuning{.height = 1. / 3, .speed = .1, .bounces = 7, .held = true};
    const std::string text = settings::write(fieldsOf(tuning), fieldsOf(plain), format);
    require(text.find("speed") == std::string::npos, "what is as the build has it is not listed");
    Tuning again;
    settings::read(fieldsOf(again), text, "a file", format);
    require(again == tuning, "read back, every value is the same to the last bit");
    settings::assign(fieldsOf(again), fieldsOf(plain));
    require(again == plain, "values given back");
    settings::read(fieldsOf(tuning), R"({"speed": 3})", "a file");
    require(tuning.speed == 3 && tuning.bounces == 7, "without a head; what is not listed stays");
}

void wrongFiles() {
    const std::string head = R"({"format": "test.tuning", "version": )";
    for (const std::string& wrong : {
             std::string("{"),
             std::string("[]"),
             std::string(R"({"version": 1})"),
             head + "3}",
             head + "0}",
             head + R"(1, "spede": 1})",
             head + R"(1, "leap": {}})",
             head + R"(1, "jump": 1})",
             head + R"(1, "jump": {"up": {"hieght": 1}}})",
             head + R"(1, "speed": 2, "jump": {"held": 1}})",
             head + R"(1, "speed": 2, "orb": {"bounces": 1.5}})",
             head + R"(1, "speed": 2, "orb": {"bounces": 10}})",
             head + R"(1, "speed": 2, "jump": {"up": {"height": -1}}})",
             head + R"(1, "speed": "fast"})",
         }) {
        Tuning tuning;
        try {
            settings::read(fieldsOf(tuning), wrong, "a file", format);
        } catch (const std::runtime_error& error) {
            require(std::string(error.what()).starts_with("a file: "), "the error names the file");
            require(tuning == Tuning{}, "nothing is taken from a file that is wrong: " + wrong);
            continue;
        }
        throw std::runtime_error("accepted: " + wrong);
    }
}

void files() {
    const auto path = std::filesystem::temp_directory_path() / "prkos-settings-test.json";
    settings::writeText(path, "one");
    const auto beside = settings::writeBeside(path, "two");
    require(settings::readText(path) == "one" && settings::readText(beside) == "two",
            "a file written beside its place leaves the former one");
    std::filesystem::rename(beside, path);
    require(settings::textOf(path) == "two", "and takes it when it is told to");
    std::filesystem::remove(path);
    require(!settings::textOf(path), "a file that is not there has no text");
    try {
        settings::readText(path);
    } catch (const std::runtime_error&) {
        return;
    }
    throw std::runtime_error("read a file that is not there");
}
} // namespace

int main() try {
    roundTrip();
    wrongFiles();
    files();
    std::puts("engine.settings: ok");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "engine.settings: %s\n", error.what());
    return 1;
}
