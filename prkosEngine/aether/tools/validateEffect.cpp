// aether-validate: the runtime's own checks for effect files, for authors and for tools that write them.
//
//     aether-validate [--assets <folder>] <effect.json>...
//
// Every file is read by the same loader the game uses (prkos::aether::EffectLibrary). Effects that start one
// another may be given in any order. With --assets the pictures are found below that folder and their
// pixel sizes checked against each atlas's grid (only the PNG header is read); without it those checks are
// listed as not done. Prints one line per problem: effect, field (a JSON pointer), what was there, what was
// expected. Exit status 0 when every file is valid, 1 otherwise.
#include "prkos/aether/library.hpp"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

namespace {
namespace fs = std::filesystem;
using prkos::aether::GridSize;

/// The pixel size from a PNG's header, without decoding it.
std::optional<GridSize> pngSize(const fs::path& file) {
    std::ifstream in(file, std::ios::binary);
    unsigned char header[24] = {};
    if (!in.read(reinterpret_cast<char*>(header), sizeof header)) {
        return std::nullopt;
    }
    static constexpr unsigned char signature[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    for (int i = 0; i < 8; i++) {
        if (header[i] != signature[i]) {
            return std::nullopt;
        }
    }
    if (header[12] != 'I' || header[13] != 'H' || header[14] != 'D' || header[15] != 'R') {
        return std::nullopt;
    }
    const auto big = [&](int at) {
        return int(header[at]) << 24 | int(header[at + 1]) << 16 | int(header[at + 2]) << 8 |
               int(header[at + 3]);
    };
    return GridSize{big(16), big(20)};
}
} // namespace

int main(int argc, char** argv) {
    fs::path assets;
    std::vector<fs::path> files;
    for (int i = 1; i < argc; i++) {
        const std::string arg = argv[i];
        if (arg == "--assets" && i + 1 < argc) {
            assets = argv[++i];
        } else {
            files.emplace_back(arg);
        }
    }
    if (files.empty()) {
        std::fprintf(stderr, "usage: aether-validate [--assets <folder>] <effect.json>...\n");
        return 2;
    }
    prkos::aether::ImageProbe probe;
    if (!assets.empty()) {
        probe = [assets](const std::string& path) -> std::optional<GridSize> {
            const fs::path file = assets / path;
            // Below the asset folder only: an effect may not read files elsewhere.
            const fs::path relative = file.lexically_normal().lexically_relative(assets.lexically_normal());
            if (relative.empty() || *relative.begin() == "..") {
                return std::nullopt;
            }
            return pngSize(file);
        };
    }
    prkos::aether::EffectLibrary library(assets, probe);
    // Two passes: an effect that starts another one given later is accepted once that one is known.
    std::vector<prkos::aether::StageReport> reports(files.size());
    std::vector<bool> done(files.size(), false);
    for (int pass = 0; pass < 2; pass++) {
        for (std::size_t i = 0; i < files.size(); i++) {
            if (done[i]) {
                continue;
            }
            reports[i] = library.stageFile(files[i]);
            done[i] = reports[i].accepted;
        }
        library.commit();
    }
    bool valid = true;
    for (std::size_t i = 0; i < files.size(); i++) {
        const prkos::aether::StageReport& r = reports[i];
        std::printf("%s: %s\n", files[i].string().c_str(), r.accepted ? "valid" : "refused");
        for (const prkos::aether::Problem& p : r.problems) {
            std::printf("  %s\n", p.text().c_str());
        }
        for (const std::string& u : r.unchecked) {
            std::printf("  not checked: %s\n", u.c_str());
        }
        valid = valid && r.accepted;
    }
    return valid ? 0 : 1;
}
