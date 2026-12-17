/// @file Verify the shipped native examples and measure the requested, independent spatial inspection pass.
#include "prkos/level/spatialSurvey.hpp"
#include <algorithm>
#include <chrono>
#include <iostream>
#include <stdexcept>
namespace {
using Clock = std::chrono::steady_clock;
void probe(const std::filesystem::path& file, bool report, bool benchmark) {
    const auto doc = prkos::LevelDocument::load(file);
    prkos::ConstructionIslands islands;
    islands.update(doc);
    if (file.stem() == "tower") {
        bool built = false;
        for (const auto& [id, site] : islands.architectureSites()) {
            built |= !site.plan->buildings.empty();
        }
        if (!built) {
            throw std::runtime_error("Tower example lacks a seated crown");
        }
    }
    prkos::SpatialSurvey survey;
    std::vector<double> samples;
    for (int i = 0; i < (benchmark ? 21 : 1); ++i) {
        const auto start = Clock::now();
        survey = prkos::SpatialSurvey::measure(doc, islands);
        samples.push_back(std::chrono::duration<double, std::milli>(Clock::now() - start).count());
    }
    if (report) {
        std::cout << survey.report();
        return;
    }
    std::sort(samples.begin(), samples.end());
    std::cout << file.stem().string() << ',' << survey.spaces.size() << ',' << survey.faces.size() << ','
              << survey.conflicts.size() << ',' << samples[samples.size() / 2] << ','
              << samples[(samples.size() - 1) * 95 / 100] << '\n';
}
} // namespace
int main(int argc, char** argv) try {
    if (argc < 3) {
        throw std::invalid_argument("spatial_probe --check|--bench|--report level.json ...");
    }
    const std::string_view mode = argv[1];
    if (mode != "--report") {
        std::cout << "sample,regions,mounts,conflicts,median_ms,p95_ms\n";
    }
    for (int i = 2; i < argc; ++i) {
        probe(argv[i], mode == "--report", mode == "--bench");
    }
    return 0;
} catch (const std::exception& error) {
    std::cerr << error.what() << '\n';
    return 1;
}
