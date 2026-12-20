// A character's measured abilities as a file (prkos/motion/profile/movementProfile.hpp): what is written is
// read back, what is missing or wrong is named, what is optional may be missing, and the reach by height is
// read only between its samples. Usage: movement_profile_tests <file to write>
#include "prkos/motion/profile/movementProfile.hpp"

#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string>

namespace {
using namespace prkos::profile;

void require(bool condition, const std::string& message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

const std::string sample = R"({
  "characterHeight": 1.75, "characterWidth": 0.55, "walkSpeed": 2.0, "runSpeed": 6.0,
  "accelerationDistance": 0.65, "brakingDistance": 0.45, "jumpHeight": 1.4, "minimumJumpHeight": 0.6,
  "jumpDistance": 4.2, "jumpDuration": 0.7, "standingJumpDistance": 2.8, "doubleJumpHeight": 2.6,
  "doubleJumpDistance": 7.5, "wallJumpHeight": 1.6, "wallJumpDistance": 3.2, "grabReachX": 0.3,
  "grabReachY": 0.4,
  "jumpReachByHeight": [
    {"dy": -0.7, "dx": 4.67}, {"dy": 0.0, "dx": 4.2}, {"dy": 0.35, "dx": 3.92},
    {"dy": 0.7, "dx": 3.58}, {"dy": 1.05, "dx": 3.15}, {"dy": 1.26, "dx": 2.76}
  ]
})";

/// The sample with one piece of its text replaced.
std::string with(const std::string& what, const std::string& by) {
    std::string out = sample;
    const auto at = out.find(what);
    require(at != std::string::npos, "the sample holds " + what);
    return out.replace(at, what.size(), by);
}

void refused(const std::string& text, const std::string& field) {
    try {
        parse(text, "her.json");
    } catch (const std::runtime_error& error) {
        const std::string said = error.what();
        require(said.starts_with("her.json: ") && said.find(field) != std::string::npos,
                "the message names the file and " + field + ": " + said);
        return;
    }
    throw std::runtime_error("a profile with a wrong " + field + " is refused");
}

void checkSample() {
    const MovementProfile her = parse(sample);
    require(her.at(Measure::H) == 1.75 && her.at(Measure::JD) == 4.2 && her[Measure::GRY] == .4,
            "every key reaches its measure");
    require(her.jumpReachByHeight.size() == 6 && her.jumpReachByHeight[0] == ReachSample{-.7, 4.67},
            "the reach by height is read");
    require(parse(serialize(her)) == her, "what is written is read back");
    for (const MeasureInfo& m : measures()) {
        require(her[m.measure].has_value(), "the sample holds " + std::string(m.key));
        require(info(m.measure).symbol == m.symbol, "the table is in the order of the measures");
    }
    require(her.reach(0) == 4.2 && std::abs(*her.reach(.525) - 3.75) < 1e-12 && her.reach(1.26) == 2.76,
            "between two samples the reach is interpolated");
    require(!her.reach(-.71) && !her.reach(1.27), "and nothing is said beyond them");
}

void checkRefusals() {
    refused("{", "parse error");
    refused("[]", "object");
    refused(with("\"jumpDistance\": 4.2", "\"jumpDistance\": 0"), "jumpDistance");
    refused(with("\"jumpDistance\": 4.2, ", ""), "jumpDistance is missing");
    refused(with("\"runSpeed\": 6.0", "\"runSpeed\": \"fast\""), "runSpeed");
    refused(with("\"runSpeed\": 6.0", "\"runSpeed\": -6.0"), "runSpeed");
    refused(with("\"brakingDistance\": 0.45", "\"brakingDistance\": -0.1"), "brakingDistance");
    refused(with("\"wallJumpDistance\": 3.2", "\"wallJumpDistance\": null"), "wallJumpDistance");
    refused(with("\"dy\": 0.35", "\"dy\": 0.7"), "jumpReachByHeight[3].dy");
    refused(with("\"dx\": 3.58", "\"dx\": -1"), "jumpReachByHeight[3].dx");
    refused(with("\"dy\": 0.0, \"dx\": 4.2", "\"dy\": 0.0, \"dx\": 5.2"), "jumpReachByHeight[1].dx");
    refused(with("\"dy\": 0.0, ", "\"dy\": 0.01, "), "jumpReachByHeight");
    refused(with("{\"dy\": 0.35, \"dx\": 3.92}", "3.92"), "jumpReachByHeight[2]");
}

void checkOptional() {
    const MovementProfile her = parse(with("\"wallJumpDistance\": 3.2, ", ""));
    require(!her[Measure::WJD] && her[Measure::WJH] == 1.6, "an ability she lacks takes only its measure");
    require(serialize(her).find("wallJumpDistance") == std::string::npos, "and is not written either");
    bool said = false;
    try {
        her.at(Measure::WJD);
    } catch (const std::invalid_argument& error) {
        said = std::string(error.what()).find("wallJumpDistance") != std::string::npos;
    }
    require(said, "asked for all the same, it is named");
    const MovementProfile at = parse(with("\"accelerationDistance\": 0.65", "\"accelerationDistance\": 0"));
    require(at.at(Measure::AD) == 0, "a character may be at full speed at once");
    require(parse(with("\"walkSpeed\": 2.0", "\"walkSpeed\": 2.0, \"mood\": \"calm\"")) == parse(sample),
            "a key it does not know is passed over");
}

void checkFile(const std::filesystem::path& path) {
    MovementProfile her = parse(sample);
    save(her, path);
    require(load(path) == her, "a file is read back");
    her.set(Measure::JD, std::numeric_limits<double>::quiet_NaN());
    bool refusedToSave = false;
    try {
        save(her, path);
    } catch (const std::invalid_argument& error) {
        refusedToSave = std::string(error.what()).find("jumpDistance") != std::string::npos;
    }
    require(refusedToSave && load(path) == parse(sample), "an invalid profile leaves the file as it was");
    std::filesystem::remove(path);
    bool missing = false;
    try {
        load(path);
    } catch (const std::runtime_error& error) {
        missing = std::string(error.what()).find(path.string()) != std::string::npos;
    }
    require(missing, "a missing file is named");
}
} // namespace

int main(int argc, char** argv) {
    try {
        require(argc == 2, "usage: movement_profile_tests <file to write>");
        checkSample();
        checkRefusals();
        checkOptional();
        checkFile(argv[1]);
        std::puts("profile: all checks passed");
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "FAILED: %s\n", error.what());
        return 1;
    }
}
