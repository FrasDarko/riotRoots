/// @file
/// @brief Helpers for tests that compare the engine with values recorded from the animation prototype.
/// @details A fixture in ../fixtures/motion is JSON written once by a trace script run on the prototype's
/// JavaScript. A test loads it, computes the same values and reports every value that differs by more
/// than a tolerance, with its place in the fixture. Numbers differ in their last digits between the two
/// languages' maths libraries, so the comparison is never bit for bit.
///
/// @code
///   reference::Check check(argv[1]);                        // loads the fixture
///   for (const auto& c : check.doc()["cases"]) {
///       check.near(prkos::math::rotate(reference::quat(c["a"]), reference::vec3(c["v"])), c["rotate"],
///       "rotate");
///   }
///   return check.finish("engine.math.reference");           // prints a summary; non-zero on a mismatch
/// @endcode
#pragma once
#include "prkos/math/quaternion.hpp"
#include "prkos/math/vector.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string>

namespace reference {
using Json = nlohmann::json;

/// @brief A fixture number: a JSON number, or one of the strings "NaN", "Infinity", "-Infinity".
inline double number(const Json& j) {
    if (j.is_string()) {
        const std::string s = j.get<std::string>();
        return s == "NaN"         ? std::numeric_limits<double>::quiet_NaN()
               : s == "-Infinity" ? -std::numeric_limits<double>::infinity()
                                  : std::numeric_limits<double>::infinity();
    }
    return j.get<double>();
}
inline prkos::math::Vec2 vec2(const Json& j) {
    return {number(j[0]), number(j[1])};
}
inline prkos::math::Vec3 vec3(const Json& j) {
    return {number(j[0]), number(j[1]), number(j[2])};
}
inline prkos::math::Quat quat(const Json& j) {
    return {number(j[0]), number(j[1]), number(j[2]), number(j[3])};
}

/// @brief Loads a fixture and counts mismatches.
class Check {
public:
    /// @param tolerance Allowed difference, relative to the larger of 1 and the expected magnitude.
    explicit Check(const char* path, double tolerance = 1e-9) : tolerance_(tolerance) {
        std::ifstream file(path);
        if (!file) {
            throw std::runtime_error(std::string("cannot open fixture ") + path);
        }
        doc_ = Json::parse(file);
    }
    const Json& doc() const {
        return doc_;
    }
    void setTolerance(double tolerance) {
        tolerance_ = tolerance;
    }

    void near(double actual, double expected, const std::string& what) {
        ++compared_;
        if (std::isnan(expected) || std::isinf(expected)) {
            if (!(std::isnan(expected) ? std::isnan(actual) : actual == expected)) {
                fail(actual, expected, what);
            }
            return;
        }
        const double error = std::abs(actual - expected) / std::max(1.0, std::abs(expected));
        worst_ = std::max(worst_, std::isnan(error) ? std::numeric_limits<double>::infinity() : error);
        if (!(error <= tolerance_)) {
            fail(actual, expected, what);
        }
    }
    void near(double actual, const Json& expected, const std::string& what) {
        near(actual, number(expected), what);
    }
    void near(prkos::math::Vec2 actual, const Json& expected, const std::string& what) {
        near(actual.x, expected[0], what + ".x");
        near(actual.y, expected[1], what + ".y");
    }
    void near(prkos::math::Vec3 actual, const Json& expected, const std::string& what) {
        near(actual.x, expected[0], what + ".x");
        near(actual.y, expected[1], what + ".y");
        near(actual.z, expected[2], what + ".z");
    }
    void near(prkos::math::Quat actual, const Json& expected, const std::string& what) {
        near(actual.x, expected[0], what + ".x");
        near(actual.y, expected[1], what + ".y");
        near(actual.z, expected[2], what + ".z");
        near(actual.w, expected[3], what + ".w");
    }
    void equal(int actual, int expected, const std::string& what) {
        ++compared_;
        if (actual != expected) {
            fail(actual, expected, what);
        }
    }
    void equal(bool actual, bool expected, const std::string& what) {
        ++compared_;
        if (actual != expected) {
            fail(actual, expected, what);
        }
    }
    void require(bool condition, const std::string& what) {
        ++compared_;
        if (!condition) {
            ++failures_;
            if (failures_ <= 20) {
                std::fprintf(stderr, "FAILED %s\n", what.c_str());
            }
        }
    }
    /// @brief Print the summary. @return The process exit code.
    int finish(const char* name) const {
        std::printf("%s: %d values compared, %d differ, largest difference %.3g (allowed %.3g)\n", name,
                    compared_, failures_, worst_, tolerance_);
        return failures_ == 0 ? 0 : 1;
    }

private:
    void fail(double actual, double expected, const std::string& what) {
        ++failures_;
        if (failures_ <= 20) {
            std::fprintf(stderr, "MISMATCH %s: got %.17g, expected %.17g\n", what.c_str(), actual, expected);
        }
    }
    Json doc_;
    double tolerance_;
    double worst_ = 0;
    int compared_ = 0;
    int failures_ = 0;
};

} // namespace reference
