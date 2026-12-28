#include "atlas/rhizome/catalog.hpp"
#include <algorithm>
#include <array>
#include <charconv>
#include <iterator>
#include <set>
#include <stdexcept>

namespace atlas::rhizome {
namespace {
constexpr std::array groupList{
    Group{"MOVE", "Basic paths"},
    Group{"NAV", "Finding a way"},
    Group{"STAB", "Stability and the same again"},
    Group{"BRANCH", "Side branches"},
    Group{"PREF", "Surfaces it prefers"},
    Group{"PERF", "Cost"},
    Group{"GEO", "Recognising what is built"},
};
std::vector<TestSpec> made() {
    std::vector<TestSpec> all;
    addPaths(all);
    addStability(all);
    addBranching(all);
    addPreferences(all);
    addGeometry(all);
    for (auto& test : all) {
        if (test.variants.empty()) {
            test.variants.emplace_back();
        }
    }
    return all;
}
/// The parts of a text between commas or slashes, without the spaces around them.
std::vector<std::string_view> split(std::string_view text, char at) {
    std::vector<std::string_view> out;
    while (true) {
        const auto end = text.find(at);
        auto part = text.substr(0, end);
        while (!part.empty() && part.front() == ' ') {
            part.remove_prefix(1);
        }
        while (!part.empty() && part.back() == ' ') {
            part.remove_suffix(1);
        }
        out.push_back(part);
        if (end == std::string_view::npos) {
            return out;
        }
        text.remove_prefix(end + 1);
    }
}
std::optional<std::uint64_t> seedOf(std::string_view part) {
    constexpr std::string_view name = "seed=";
    std::uint64_t seed = 0;
    if (!part.starts_with(name)) {
        return {};
    }
    const auto digits = part.substr(name.size());
    const auto read = std::from_chars(digits.data(), digits.data() + digits.size(), seed);
    if (read.ec != std::errc{} || read.ptr != digits.data() + digits.size()) {
        return {};
    }
    return seed;
}
} // namespace

std::span<const Group> groups() {
    return groupList;
}
std::span<const TestSpec> catalog() {
    static const auto all = made();
    return all;
}
const TestSpec* findTest(std::string_view id) {
    const auto all = catalog();
    const auto found = std::ranges::find(all, id, &TestSpec::id);
    return found == all.end() ? nullptr : &*found;
}
std::vector<CaseKey> casesOf(const TestSpec& test) {
    std::vector<CaseKey> out;
    for (const auto& variant : test.variants) {
        out.push_back({.test = std::string(test.id), .variant = variant, .rules = {}});
    }
    return out;
}
std::vector<CaseKey> mainCases() {
    std::vector<CaseKey> out;
    for (const auto& test : catalog()) {
        if (test.main) {
            std::ranges::move(casesOf(test), std::back_inserter(out));
        }
    }
    return out;
}
std::vector<CaseKey> filtered(std::string_view filter) {
    std::vector<CaseKey> out;
    std::set<std::string> taken;
    for (const auto part : split(filter, ',')) {
        if (part.empty()) {
            continue;
        }
        const auto pieces = split(part, '/');
        bool any = false;
        for (const auto& test : catalog()) {
            for (auto& key : casesOf(test)) {
                bool matches = true;
                for (const auto piece : pieces) {
                    if (const auto seed = seedOf(piece)) {
                        key.seed = *seed;
                    } else {
                        matches &= piece == test.id || piece == test.group ||
                                   (!key.variant.empty() && piece == key.variant);
                    }
                }
                if (matches) {
                    any = true;
                    if (taken.insert(key.text()).second) {
                        out.push_back(std::move(key));
                    }
                }
            }
        }
        if (!any) {
            throw std::invalid_argument("no test matches \"" + std::string(part) + "\"");
        }
    }
    return out;
}
CaseKey keyFrom(std::string_view text) {
    const auto pieces = split(text, '/');
    CaseKey key;
    key.test = pieces.front();
    const auto* test = findTest(key.test);
    if (!test) {
        throw std::invalid_argument("there is no test " + key.test);
    }
    for (std::size_t k = 1; k < pieces.size(); ++k) {
        if (const auto seed = seedOf(pieces[k])) {
            key.seed = *seed;
        } else if (std::ranges::find(test->variants, pieces[k]) != test->variants.end()) {
            key.variant = pieces[k];
        } else {
            throw std::invalid_argument(key.test + " has no variant " + std::string(pieces[k]));
        }
    }
    if (std::ranges::find(test->variants, key.variant) == test->variants.end()) {
        throw std::invalid_argument(key.test + " needs a variant");
    }
    return key;
}
} // namespace atlas::rhizome
