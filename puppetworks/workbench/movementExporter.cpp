#include "workbench/movementExporter.hpp"

#include "play/defaultMovement.hpp"
#include "puppetMaster/measurement.hpp"

#include <chrono>
#include <ctime>
#include <exception>
#include <memory>
#include <stdexcept>

namespace puppetworks {
namespace {
namespace pm = seedAndSprocket::puppetMaster;
namespace sp = seedAndSprocket::play;

/// @return Date and time here, to name a folder by: "2026-12-26 16.30.12".
std::string stampNow() {
    const std::time_t now = std::time(nullptr);
    char text[32];
    std::strftime(text, sizeof text, "%Y-%m-%d %H.%M.%S", std::localtime(&now));
    return text;
}

std::string exported(const sp::SessionTuning& tuning, const std::filesystem::path& folder,
                     const std::string& stamp) {
    const pm::Analysis found = pm::analyse(tuning);
    std::string missing;
    try {
        found.profile.validate();
    } catch (const std::invalid_argument& error) {
        missing = error.what();
    }
    const auto done = sp::exportMovement(tuning, missing.empty() ? &found.profile : nullptr, folder, stamp);
    std::string said = done.written ? "Exported as default." : "The default has these numbers already.";
    if (done.backup) {
        said += " The former one: backups/" + done.backup->filename().string();
    }
    if (!missing.empty()) {
        said += " Without measures for Foundry: " + missing;
    }
    return said;
}
} // namespace

void MovementExporter::start(const SharedTuning& tuning) {
    if (running()) {
        return;
    }
    failed_ = false;
    message_ = "Measuring what she can do ...";
    auto now = std::make_shared<const sp::SessionTuning>(tuning.session);
    pending_ = std::async(std::launch::async, [now, folder = folder_, stamp = stampNow()] {
        return exported(*now, folder, stamp);
    });
}

void MovementExporter::update() {
    if (running() && pending_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        finish();
    }
}

void MovementExporter::finish() {
    if (!running()) {
        return;
    }
    try {
        message_ = pending_.get();
    } catch (const std::exception& error) {
        message_ = std::string("Not exported: ") + error.what();
        failed_ = true;
    }
}

} // namespace puppetworks
