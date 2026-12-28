/// @file
/// @brief What the tests of play begin with: a course, all that a session borrows, and a session on it.
///
/// @code
///   Course course = flatCourse();
///   course.spawns.batters = {{400, 559}};
///   const Field field(course);                                  // the default tuning, the prototype's pod
///   Session s = field.session({.crawlers = 0});                 // as many of them as are needed
///
///   struct Play : Stage { ... };                                // a course and one session of its own
/// @endcode
#pragma once
#include "play/course.hpp"
#include "play/seeds.hpp"
#include "play/session.hpp"

#include <utility>
#include <vector>

namespace seedAndSprocket::play::testing {
using Polygons = std::vector<std::vector<prkos::math::Vec2>>;

/// @brief A floor all along a course of the usual size.
/// @param floorY Its top. @param more What stands on it.
inline Course flatCourse(double floorY = 560, const Polygons& more = {}) {
    Course course;
    course.name = "flat";
    course.polygons = {{{0, floorY}, {3200, floorY}, {3200, 700}, {0, 700}}};
    course.polygons.insert(course.polygons.end(), more.begin(), more.end());
    return course;
}

/// @brief A course to play on and what every session there borrows. It stays where it was made.
struct Field {
    CourseMap map;
    Arena arena = map.arena();
    SessionTuning tuning;
    SeedBehaviours behaviours;
    SeedKinds kinds{behaviours};

    explicit Field(const Course& course, SessionTuning tuned = {}) : map(course), tuning(std::move(tuned)) {}
    Field(const Field&) = delete;
    Field& operator=(const Field&) = delete;

    /// @return A new session here; the field must outlive it.
    Session session(SessionSetup setup = {}) const {
        return Session(arena, tuning, kinds, behaviours, setup);
    }
};

/// @brief A field with one session: by default a batter alone that a test may command
/// (`CommandSource::Test`).
struct Stage : Field {
    Session session;

    explicit Stage(const Course& course, SessionTuning tuned = {},
                   SessionSetup setup = {.crawlers = 0, .experiment = true})
        : Field(course, std::move(tuned)), session(arena, tuning, kinds, behaviours, setup) {}
};

/// @return The course with a batter's start there.
inline Course startingAt(Course course, prkos::math::Vec2 start) {
    course.spawns.batters = {start};
    return course;
}
} // namespace seedAndSprocket::play::testing
