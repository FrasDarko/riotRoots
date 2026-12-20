#include "prkos/motion/profile/movementProfile.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <stdexcept>

namespace prkos::profile {
namespace {
constexpr std::string_view reachKey = "jumpReachByHeight";

constexpr std::array<MeasureInfo, measureCount> table{{
    {Measure::H, "H", "characterHeight", "Height", Quantity::Length, true, false},
    {Measure::W, "W", "characterWidth", "Width of the collision box", Quantity::Length, true, false},
    {Measure::WS, "WS", "walkSpeed", "Walking speed", Quantity::Speed, false, true},
    {Measure::RS, "RS", "runSpeed", "Running speed", Quantity::Speed, true, false},
    {Measure::AD, "AD", "accelerationDistance", "Run-up to full speed", Quantity::Length, true, true},
    {Measure::BD, "BD", "brakingDistance", "Stopping distance", Quantity::Length, true, true},
    {Measure::JH, "JH", "jumpHeight", "Jump height, held", Quantity::Length, true, false},
    {Measure::MJH, "MJH", "minimumJumpHeight", "Jump height, shortest press", Quantity::Length, false, true},
    {Measure::JD, "JD", "jumpDistance", "Running jump, distance", Quantity::Length, true, false},
    {Measure::JT, "JT", "jumpDuration", "Running jump, duration", Quantity::Time, true, false},
    {Measure::SJD, "SJD", "standingJumpDistance", "Standing jump, distance", Quantity::Length, false, true},
    {Measure::DJH, "DJH", "doubleJumpHeight", "Double jump, height", Quantity::Length, false, true},
    {Measure::DJD, "DJD", "doubleJumpDistance", "Double jump, distance", Quantity::Length, false, true},
    {Measure::WJH, "WJH", "wallJumpHeight", "Wall jump, height", Quantity::Length, false, true},
    {Measure::WJD, "WJD", "wallJumpDistance", "Wall jump, distance", Quantity::Length, false, true},
    {Measure::GRX, "GRX", "grabReachX", "Ledge grab, reach aside", Quantity::Length, false, true},
    {Measure::GRY, "GRY", "grabReachY", "Ledge grab, reach up", Quantity::Length, false, true},
}};

void ensure(bool test, const std::string& message) {
    if (!test) {
        throw std::invalid_argument(message);
    }
}

double numberAt(const nlohmann::json& value, const std::string& name) {
    ensure(value.is_number(), name + " must be a number");
    return value.get<double>();
}

/// Without the noise of binary fractions (1.7600000000000002), finer than any measurement.
double tidy(double value) {
    return std::round(value * 1e6) / 1e6;
}
} // namespace

std::span<const MeasureInfo, measureCount> measures() {
    return table;
}

const MeasureInfo& info(Measure measure) {
    return table[static_cast<std::size_t>(measure)];
}

std::string_view unitOf(Quantity quantity) {
    return quantity == Quantity::Length ? "m" : quantity == Quantity::Speed ? "m/s" : "s";
}

double MovementProfile::at(Measure measure) const {
    const auto value = (*this)[measure];
    ensure(value.has_value(), "the profile has no " + std::string(info(measure).key));
    return *value;
}

std::optional<double> MovementProfile::reach(double dy) const {
    for (std::size_t i = 0; i < jumpReachByHeight.size(); ++i) {
        const ReachSample& b = jumpReachByHeight[i];
        if (dy == b.dy) {
            return b.dx;
        }
        if (dy < b.dy) {
            if (i == 0) {
                return std::nullopt;
            }
            const ReachSample& a = jumpReachByHeight[i - 1];
            return a.dx + (b.dx - a.dx) * (dy - a.dy) / (b.dy - a.dy);
        }
    }
    return std::nullopt;
}

void MovementProfile::validate() const {
    for (const MeasureInfo& m : table) {
        const std::string name(m.key);
        const auto value = (*this)[m.measure];
        ensure(value || !m.required, name + " is missing");
        if (value) {
            ensure(std::isfinite(*value), name + " must be a finite number");
            ensure(m.mayBeZero ? *value >= 0 : *value > 0,
                   name + (m.mayBeZero ? " must not be negative" : " must be greater than 0"));
        }
    }
    const double jump = at(Measure::JD);
    bool level = false;
    for (std::size_t i = 0; i < jumpReachByHeight.size(); ++i) {
        const std::string name = std::string(reachKey) + "[" + std::to_string(i) + "]";
        const ReachSample& s = jumpReachByHeight[i];
        ensure(std::isfinite(s.dy) && std::isfinite(s.dx), name + " must hold finite numbers");
        ensure(s.dx >= 0, name + ".dx must not be negative");
        ensure(i == 0 || s.dy > jumpReachByHeight[i - 1].dy,
               name + ".dy must be greater than the one before");
        if (s.dy == 0) {
            level = true;
            ensure(std::abs(s.dx - jump) <= std::max(reachToleranceM, .02 * jump),
                   name + ".dx does not agree with jumpDistance");
        }
    }
    ensure(jumpReachByHeight.empty() || level, std::string(reachKey) + " has no sample at dy 0");
}

MovementProfile parse(std::string_view text, std::string_view origin) {
    try {
        const auto json = nlohmann::json::parse(text);
        ensure(json.is_object(), "a profile must be a JSON object");
        MovementProfile out;
        for (const MeasureInfo& m : table) {
            const std::string key(m.key);
            if (const auto value = json.find(key); value != json.end()) {
                out.set(m.measure, numberAt(*value, key));
            }
        }
        const std::string key(reachKey);
        if (const auto samples = json.find(key); samples != json.end()) {
            ensure(samples->is_array(), key + " must be an array");
            for (std::size_t i = 0; i < samples->size(); ++i) {
                const auto& sample = (*samples)[i];
                const std::string name = key + "[" + std::to_string(i) + "]";
                ensure(sample.is_object() && sample.contains("dy") && sample.contains("dx"),
                       name + " must hold dy and dx");
                out.jumpReachByHeight.push_back(
                    {numberAt(sample["dy"], name + ".dy"), numberAt(sample["dx"], name + ".dx")});
            }
        }
        out.validate();
        return out;
    } catch (const std::exception& error) {
        throw std::runtime_error(std::string(origin) + ": " + error.what());
    }
}

std::string serialize(const MovementProfile& profile) {
    nlohmann::ordered_json json = nlohmann::ordered_json::object();
    for (const MeasureInfo& m : table) {
        if (const auto value = profile[m.measure]) {
            json[std::string(m.key)] = tidy(*value);
        }
    }
    if (!profile.jumpReachByHeight.empty()) {
        auto& samples = json[std::string(reachKey)] = nlohmann::ordered_json::array();
        for (const ReachSample& s : profile.jumpReachByHeight) {
            samples.push_back({{"dy", tidy(s.dy)}, {"dx", tidy(s.dx)}});
        }
    }
    return json.dump(2) + "\n";
}

MovementProfile load(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        throw std::runtime_error(path.string() + ": cannot be read");
    }
    const std::string text{std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
    return parse(text, path.string());
}

void save(const MovementProfile& profile, const std::filesystem::path& path) {
    profile.validate();
    auto beside = path;
    beside += ".tmp";
    {
        std::ofstream out(beside, std::ios::binary | std::ios::trunc);
        out << serialize(profile);
        out.close();
        if (!out) {
            std::error_code ignored;
            std::filesystem::remove(beside, ignored);
            throw std::runtime_error(path.string() + ": cannot be written");
        }
    }
    std::error_code failed;
    std::filesystem::rename(beside, path, failed);
    if (failed) {
        std::error_code ignored;
        std::filesystem::remove(beside, ignored);
        throw std::runtime_error(path.string() + ": " + failed.message());
    }
}

} // namespace prkos::profile
