/// @file
/// @brief Where characters play: a course of solid polygons with its size and spawn points, the
/// bitmap it is rasterised into once, and the `Arena` a session plays in.
/// @details A `Course` is authored data, the test courses of the animation prototype and whatever
/// Puppetworks draws: closed polygons (filled by the non-zero rule), the rectangle they live in and where
/// batters, Crawlers and seeds start. It is saved as JSON (`assets/courses/*.json`). `CourseMap`
/// rasterises it once into a `collision::SolidMap` of `cellsPerUnit` cells per unit (2: the prototype's
/// 2 cm cells), walls beyond the left and right edges, open sky above and an open pit below.
///
/// An `Arena` is what a session plays in: any solid query, the rectangle and the spawn points. A course
/// gives one (`CourseMap::arena`); a level made elsewhere (a Foundry level's collision) makes its own.
///
/// Units are game units: 1 unit = 4 cm (25 to a metre), x to the right, y downwards.
///
/// @code
///   using namespace seedAndSprocket::play;
///   Course course = loadCourse("assets/courses/test-level.json");
///   CourseMap map(course);                        // rasterised once
///   Arena arena = map.arena();                    // borrows the map: keep it alive
///   Session session(arena);
///
///   Arena foundry{levelCollision, widthUnits, heightUnits, 2, {{{60, 559}}, {{130, 559}}, {}}};   // or any
///   solid
/// @endcode
#pragma once
#include "prkos/collision/solidMap.hpp"
#include "prkos/collision/solidQuery.hpp"
#include "prkos/math/vector.hpp"

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace seedAndSprocket::play {

/// Game units in a metre: the play library's lengths are units of 4 cm.
inline constexpr double unitsPerMetre = 25;

/// @brief A seed lying ready on a course, of a kind named in `assets/seeds/kinds.json`.
struct SeedSpawn {
    prkos::math::Vec2 position{};
    std::string kind = "pod";
    bool operator==(const SeedSpawn&) const = default;
};

/// @brief Where characters and seeds start. A session's n-th batter starts at `batters[n % size]`.
struct Spawns {
    /// The bottom centre of a batter's box (the prototype's `spawn`: 60, FLOOR - 1).
    std::vector<prkos::math::Vec2> batters{{60, 559}};
    /// A point the Crawler is put above the ground under (the prototype's `crSpawn`: 130, FLOOR - 1).
    std::vector<prkos::math::Vec2> crawlers{{130, 559}};
    std::vector<SeedSpawn> seeds;

    bool operator==(const Spawns&) const = default;
};

/// @brief A course as it is drawn and saved.
struct Course {
    std::string name;
    double width = 3200; ///< Units (128 m): x in [0, width).
    double height = 700; ///< Units (28 m): y in [0, height).
    int cellsPerUnit = 2;
    /// Closed outlines (the last point joins the first), filled by the non-zero rule; fewer than three
    /// points are ignored.
    std::vector<std::vector<prkos::math::Vec2>> polygons;
    Spawns spawns;

    bool operator==(const Course&) const = default;
};

/// @brief A course from its JSON text.
/// @param origin Named in the error messages (a file's path).
/// @throws std::runtime_error for text that is not a course, naming `origin` and the field.
Course courseFromJson(std::string_view json, std::string_view origin = "course");
/// @brief A course as JSON text: what `courseFromJson` reads back to the same course.
std::string toJson(const Course& course);
/// @brief Read a course file. @throws std::runtime_error for a missing or malformed file.
Course loadCourse(const std::filesystem::path& path);
/// @brief Write a course file. @throws std::runtime_error when it cannot be written.
void saveCourse(const Course& course, const std::filesystem::path& path);

/// @brief What a session plays in: a solid, the rectangle characters and seeds live in, the spawns.
/// @warning `solid` is borrowed: what it refers to must outlive the arena and every session made with it.
struct Arena {
    prkos::collision::SolidQuery solid;
    double width = 0;  ///< Units: batters are kept inside [0, width]; seeds and Crawlers far beyond it go.
    double height = 0; ///< Units: below it is the pit (a batter that falls 60 units below is put back).
    /// Cells per unit of the solid's bitmap, for the animation's smoothed slope surface (2 for 2 cm cells;
    /// a solid that is not a bitmap may give 2 as well).
    int solidCellsPerUnit = 2;
    Spawns spawns;
};

/// @brief A course rasterised once into a bitmap, and the arena on it.
class CourseMap {
public:
    explicit CourseMap(const Course& course);

    const Course& course() const {
        return course_;
    }
    const prkos::collision::SolidMap& solid() const {
        return map_;
    }
    /// @return An arena on this map (borrows it: the map must outlive the arena).
    Arena arena() const;

    CourseMap(const CourseMap&) = delete;
    CourseMap& operator=(const CourseMap&) = delete;

private:
    Course course_;
    prkos::collision::SolidMap map_;
};

} // namespace seedAndSprocket::play
