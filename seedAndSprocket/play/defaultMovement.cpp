#include "play/defaultMovement.hpp"

#include "play/tuningFile.hpp"
#include "prkos/motion/layers/animation.hpp"

#include <algorithm>
#include <array>
#include <fstream>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace seedAndSprocket::play {
namespace fs = std::filesystem;
namespace {
/// A file as it is to be; without a text it is to be away.
struct File {
    fs::path path;
    std::optional<std::string> text;
};

std::optional<std::string> textOf(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        return {};
    }
    std::ostringstream text;
    text << file.rdbuf();
    return text.str();
}

fs::path partOf(const fs::path& path) {
    fs::path part = path;
    part += ".part";
    return part;
}

/// Copies of all that is there, in a folder of their own.
std::optional<fs::path> backUp(std::span<const File> files, const fs::path& folder,
                               const std::string& stamp) {
    if (std::ranges::none_of(files, [](const File& f) { return fs::exists(f.path); })) {
        return {};
    }
    const fs::path all = folder / "backups";
    fs::path backup = all / stamp;
    for (int n = 2; fs::exists(backup); ++n) {
        backup = all / (stamp + " " + std::to_string(n));
    }
    fs::create_directories(backup);
    for (const File& f : files) {
        if (fs::exists(f.path)) {
            fs::copy_file(f.path, backup / f.path.filename());
        }
    }
    return backup;
}
} // namespace

fs::path defaultMovement(const fs::path& assets) {
    return assets / fs::path(prkos::profile::defaultPlace).parent_path();
}

MovementFiles::MovementFiles(const fs::path& folder)
    : tuning(folder / "play-tuning.json"), animation(folder / "play-animation.json"),
      profile(folder / fs::path(prkos::profile::defaultPlace).filename()) {}

void loadMovement(SessionTuning& tuning, const fs::path& folder) {
    const MovementFiles files(folder);
    SessionTuning next = tuning;
    if (fs::exists(files.tuning)) {
        loadTuning(next, files.tuning);
    }
    if (fs::exists(files.animation)) {
        next.batter.animation = prkos::layers::load(files.animation);
    }
    tuning = std::move(next);
}

MovementExport exportMovement(const SessionTuning& tuning, const prkos::profile::MovementProfile* measured,
                              const fs::path& folder, const std::string& stamp) {
    if (measured) {
        measured->validate();
    }
    const MovementFiles places(folder);
    const std::array files{
        File{places.tuning, toJson(tuning)},
        File{places.animation, prkos::layers::toJson(tuning.batter.animation)},
        File{places.profile, measured ? std::optional(prkos::profile::serialize(*measured)) : std::nullopt}};
    MovementExport done;
    if (std::ranges::all_of(files, [](const File& f) { return textOf(f.path) == f.text; })) {
        return done;
    }
    fs::create_directories(folder);
    done.backup = backUp(files, folder, stamp);
    // All of them beside their places first: a disk that is full leaves the former ones.
    for (const File& f : files) {
        if (f.text) {
            std::ofstream file(partOf(f.path), std::ios::binary);
            file << *f.text;
            if (!file.flush()) {
                throw std::runtime_error(partOf(f.path).string() + ": cannot be written");
            }
        }
    }
    for (const File& f : files) {
        if (f.text) {
            fs::rename(partOf(f.path), f.path);
        } else {
            fs::remove(f.path); // (it is in the backup)
        }
    }
    done.written = true;
    return done;
}
} // namespace seedAndSprocket::play
