// The runner of MichelsonMorley's head-less tests (see testing.hpp).
#include "tests/testing.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <fstream>
#include <map>
#include <sstream>
#include <stdexcept>

namespace michelsonMorley::testing {
namespace {
std::map<std::string, void (*)()>& cases() {
    static std::map<std::string, void (*)()> all;
    return all;
}
std::string currentCase;
} // namespace

bool add(const char* name, void (*run)()) {
    cases()[name] = run;
    return true;
}

void require(bool condition, std::string_view message) {
    if (!condition) {
        throw std::runtime_error(std::string(message));
    }
}

void requireNear(double a, double b, double tolerance, std::string_view message) {
    if (!(std::abs(a - b) <= tolerance)) {
        std::ostringstream text;
        text.precision(17);
        text << message << " (" << a << " vs " << b << ", tolerance " << tolerance << ")";
        throw std::runtime_error(text.str());
    }
}

std::filesystem::path scratchFolder() {
    const char* root = std::getenv("MICHELSON_MORLEY_TEST_SCRATCH");
    const std::filesystem::path base =
        root ? std::filesystem::path(root)
             : std::filesystem::temp_directory_path() / "michelson-morley-tests";
    const std::filesystem::path folder = base / currentCase;
    static std::string prepared;
    if (prepared != currentCase) {
        std::filesystem::remove_all(folder);
        std::filesystem::create_directories(folder);
        prepared = currentCase;
    }
    return folder;
}

std::filesystem::path dataFolder() {
    return MICHELSON_MORLEY_TEST_DATA;
}

std::filesystem::path aetherFixtures() {
    return MICHELSON_MORLEY_AETHER_FIXTURES;
}

std::string readText(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        throw std::runtime_error("cannot read " + file.string());
    }
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}
std::string readCanonicalText(const std::filesystem::path& file) {
    std::string text = readText(file);
    for (std::size_t at = 0; (at = text.find("\r\n", at)) != std::string::npos; ++at) {
        text.erase(at, 1);
    }
    return text;
}
} // namespace michelsonMorley::testing

int main(int argc, char** argv) {
    using namespace michelsonMorley::testing;
    int failed = 0, ran = 0;
    for (const auto& [name, run] : cases()) {
        if (argc > 1 && name != argv[1]) {
            continue;
        }
        currentCase = name;
        ++ran;
        try {
            run();
        } catch (const std::exception& error) {
            std::fprintf(stderr, "%s: FAILED: %s\n", name.c_str(), error.what());
            ++failed;
        }
    }
    if (ran == 0) {
        std::fprintf(stderr, "no case named %s\n", argc > 1 ? argv[1] : "(any)");
        return 2;
    }
    std::printf("%d of %d passed\n", ran - failed, ran);
    return failed == 0 ? 0 : 1;
}
