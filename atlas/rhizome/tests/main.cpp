// The tests of RHIZOME without a window: the same list, the same cases and the same growth as in ATLAS.
//
//   rhizome-tests ASSETS --list
//   rhizome-tests ASSETS --run MOVE-09/lower-left [-v]
//   rhizome-tests ASSETS --main -j 8
//   rhizome-tests ASSETS --scenes
//
// It returns 0 when every case that ran has passed. What was blocked or skipped is counted and named.
#include "atlas/rhizome/runner.hpp"
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

using namespace atlas::rhizome;
namespace {
void print(const RunResult& result, bool everything) {
    std::printf("%-8s %-34s %7.2f s  %s\n", std::string(nameOf(result.status)).c_str(),
                result.key.text().c_str(), result.seconds, result.brief().c_str());
    const bool all = everything || result.status == Status::Failed;
    for (const auto& a : result.assertions) {
        if (all && (everything || !a.passed)) {
            std::printf("         %s %s: %.6g, expected %.6g +- %.3g %s (%llu times%s)%s%s\n",
                        a.passed ? "ok " : "NOT", a.name.c_str(), a.actual, a.expected, a.tolerance,
                        a.unit.c_str(), static_cast<unsigned long long>(a.made),
                        a.firstTick >= 0 ? (", first at tick " + std::to_string(a.firstTick)).c_str() : "",
                        a.note.empty() ? "" : " - ", a.note.c_str());
        }
    }
    if (result.first && result.first->placed) {
        std::printf("         first at %.3f %.3f %.3f, %.3f m along: %s\n", result.first->at.x,
                    result.first->at.y, result.first->at.z, result.first->alongM,
                    result.first->assertion.c_str());
    }
    if (everything) {
        for (const auto& m : result.metrics) {
            std::printf("         %s = %.6g %s\n", m.name.c_str(), m.value, m.unit.c_str());
        }
    }
    if (all) {
        for (const auto& text : result.events) {
            std::printf("         - %s\n", text.c_str());
        }
    }
    for (const auto& text : result.warnings) {
        std::printf("         ! %s\n", text.c_str());
    }
    for (const auto& text : result.unavailable) {
        std::printf("         ? %s\n", text.c_str());
    }
}
void list() {
    std::string_view group;
    std::size_t count = 0;
    for (const auto& test : catalog()) {
        if (test.group != group) {
            group = test.group;
            std::printf("%s\n", std::string(group).c_str());
        }
        const auto cases = casesOf(test);
        count += cases.size();
        std::printf("  %-9s %-44s %5zu", std::string(test.id).c_str(), std::string(test.title).c_str(),
                    cases.size());
        for (const auto& variant : test.variants) {
            std::printf(" %s", variant.c_str());
        }
        std::printf("\n");
    }
    std::printf("%zu tests, %zu cases\n", catalog().size(), count);
}
int scenes(const Library& library) {
    int wrong = 0;
    for (const auto id : Library::ids()) {
        const auto scene = library.make(id);
        std::printf("%s  %s\n", std::string(id).c_str(), scene->title.c_str());
        for (const auto& thing : scene->things) {
            const auto& shape = scene->surfaces.shape(thing.instance);
            if (id == "S5" && thing.instance.index > 1) {
                continue;
            }
            std::printf("  %-14s %4zu patches %6zu borders %5zu portals %8zu B\n", thing.name.c_str(),
                        shape.patches.size(), shape.borders.size(), shape.portals.size(), shape.report.bytes);
            for (const auto& problem : shape.report.problems) {
                std::printf("    problem: %s\n", problem.c_str());
            }
        }
        for (const auto& [name, anchor] : scene->anchors) {
            const auto at = scene->inLevel(anchor.at);
            std::printf("  %-10s %8.3f %8.3f %6.3f  normal %5.2f %5.2f %5.2f  patch %u  %s\n", name.c_str(),
                        at.at.x, at.at.y, at.at.z, at.normal.x, at.normal.y, at.normal.z, anchor.at.patch,
                        anchor.what.c_str());
        }
        for (const auto& name : scene->missing) {
            std::printf("  MISSING %s\n", name.c_str());
            ++wrong;
        }
    }
    return wrong;
}
int run(const Library& library, const std::vector<CaseKey>& keys, int threads, bool everything) {
    std::array<std::size_t, statusCount> count{};
    std::mutex lock;
    std::atomic<std::size_t> next{};
    const auto work = [&] {
        Control control;
        for (std::size_t k = next++; k < keys.size(); k = next++) {
            const auto result = runCase(library, keys[k], control);
            const std::lock_guard guard(lock);
            ++count[std::size_t(result.status)];
            print(result, everything);
            std::fflush(stdout);
        }
    };
    std::vector<std::thread> pool;
    for (int k = 1; k < threads; ++k) {
        pool.emplace_back(work);
    }
    work();
    for (auto& one : pool) {
        one.join();
    }
    std::printf("%zu cases:", keys.size());
    for (std::size_t s = 0; s < statusCount; ++s) {
        if (count[s]) {
            std::printf(" %zu %s", count[s], std::string(nameOf(Status(s))).c_str());
        }
    }
    std::printf("\n");
    return count[std::size_t(Status::Failed)] ? 1 : 0;
}
} // namespace

int main(int argc, char** argv) {
    try {
        if (argc < 3) {
            std::fprintf(stderr,
                         "rhizome-tests ASSETS --list | --scenes | --main | --run FILTER [-j N] [-v]\n");
            return 2;
        }
        const Library library(argv[1]);
        std::vector<CaseKey> keys;
        int threads = 1;
        bool everything = false;
        for (int k = 2; k < argc; ++k) {
            const std::string_view what = argv[k];
            const auto value = [&]() -> const char* {
                if (k + 1 >= argc) {
                    throw std::invalid_argument(std::string(what) + " needs a value");
                }
                return argv[++k];
            };
            const auto take = [&](std::vector<CaseKey> more) {
                keys.insert(keys.end(), more.begin(), more.end());
            };
            if (what == "--list") {
                list();
                return 0;
            }
            if (what == "--scenes") {
                return scenes(library) ? 1 : 0;
            }
            if (what == "--run") {
                take(filtered(value()));
            } else if (what == "--main") {
                take(mainCases());
            } else if (what == "-j") {
                threads = std::clamp(std::atoi(value()), 1, 64);
            } else if (what == "-v") {
                everything = true;
            } else {
                throw std::invalid_argument("unknown option " + std::string(what));
            }
        }
        return run(library, keys, threads, everything);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "rhizome-tests: %s\n", e.what());
        return 2;
    }
}
