#include "workbench/movementAnalysis.hpp"

#include <chrono>
#include <cstdio>
#include <exception>
#include <memory>
#include <stdexcept>

namespace puppetworks {
namespace pm = seedAndSprocket::puppetMaster;

void MovementAnalysis::run(const SharedTuning& tuning) {
    if (running()) {
        return;
    }
    pendingRevision_ = tuning.movementRevision;
    auto measured = std::make_shared<const seedAndSprocket::play::SessionTuning>(tuning.session);
    pending_ = std::async(std::launch::async, [measured] { return pm::analyse(*measured); });
}

void MovementAnalysis::update() {
    if (running() && pending_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        finish();
    }
}

void MovementAnalysis::finish() {
    if (!running()) {
        return;
    }
    try {
        result_ = pending_.get();
        resultRevision_ = pendingRevision_;
        problem_.clear();
    } catch (const std::exception& error) {
        problem_ = error.what();
    }
}

std::string MovementAnalysis::obstacle(const SharedTuning& tuning) const {
    if (running()) {
        return "the measurement is still running";
    }
    if (!result_) {
        return "nothing is measured yet: Run Analysis";
    }
    if (stale(tuning)) {
        return "the movement was changed since: Run Analysis again";
    }
    for (const pm::Result& r : result_->results) {
        const auto& m = prkos::profile::info(r.measure);
        if (m.required && r.outcome != pm::Outcome::Measured) {
            return std::string(m.symbol) + " was not measured: " + r.note;
        }
    }
    return {};
}

void MovementAnalysis::save(const SharedTuning& tuning, const std::filesystem::path& path) const {
    if (const std::string why = obstacle(tuning); !why.empty()) {
        throw std::runtime_error("not exported: " + why);
    }
    prkos::profile::save(result_->profile, path);
}

std::string shownValue(const pm::Result& result) {
    if (result.outcome != pm::Outcome::Measured) {
        return result.outcome == pm::Outcome::Unavailable ? "not available" : "failed";
    }
    const std::string unit(prkos::profile::unitOf(prkos::profile::info(result.measure).quantity));
    char text[32];
    std::snprintf(text, sizeof text, "%.2f %s", result.value, unit.c_str());
    return text;
}

std::vector<InfoLine> crawlerAbilities(const pm::Capabilities& machine) {
    char jump[48] = "no jump";
    if (machine.jumpHeightM) {
        std::snprintf(jump, sizeof jump, "%.2f m running jump", *machine.jumpHeightM);
    }
    char text[160];
    std::snprintf(text, sizeof text, "%.2f m high, %.2f m wide, %.1f m/s (%.1f m/s slow), %s, %s.",
                  machine.heightM, machine.widthM, machine.speed, machine.slowSpeed,
                  machine.clingDeg >= 180  ? "holds to walls and ceilings"
                  : machine.clingDeg >= 90 ? "holds to walls"
                                           : "walks slopes",
                  jump);
    return {{"Crawler: ", text}};
}

} // namespace puppetworks
