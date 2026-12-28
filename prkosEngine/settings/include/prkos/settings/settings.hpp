/// @file
/// @brief Files of numbers and switches that a designer sets: read by their names, checked, and written back.
/// @details A module lists its values once as `Field`s. In the file (JSON) the parts of a field's path are
/// objects in one another: "jump.height" is `{"jump": {"height": 2}}`. Values are in the fields' own units.
///
/// @code
///   Tuning tuning;
///   const std::vector<settings::Field> fields{{"jump.height", &tuning.jumpHeight, 0, 10}};
///   settings::read(fields, settings::readText(path), path.string(), {"my-game.tuning", 1});
/// @endcode
#pragma once
#include <filesystem>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>

namespace prkos::settings {

/// @brief A value a file may name.
struct Field {
    std::string path;                                        ///< Its place, parts joined by dots.
    std::variant<double*, int*, bool*> value;                ///< Borrowed.
    double least = -std::numeric_limits<double>::infinity(); ///< A number in a file is no less than this,
    double most = std::numeric_limits<double>::infinity();   ///< and no more than this.
};

/// @brief What the head of a file says it is. Without a name the file has no head.
struct Format {
    std::string_view name{};
    int version = 1; ///< The latest this build knows.
};

/// @brief Take in what a file lists; the other fields keep their values.
/// @param origin The file's name, for the errors.
/// @throws std::runtime_error saying what is wrong with it and where; no field has changed then.
void read(std::span<const Field> fields, std::string_view text, std::string_view origin, Format format = {});
/// @return The file with every field that differs from `plain`, in the order of the fields.
/// @param plain The build's own values: the same fields in the same order.
std::string write(std::span<const Field> fields, std::span<const Field> plain, Format format = {});
/// @brief Give the fields the values of others. @pre The same fields in the same order.
void assign(std::span<const Field> to, std::span<const Field> from);

/// @return A file's text; none when it cannot be read.
std::optional<std::string> textOf(const std::filesystem::path& path);
/// @throws std::runtime_error when it cannot be read.
std::string readText(const std::filesystem::path& path);
/// @brief Write a file; the former one stays until this one is whole.
/// @throws std::runtime_error when it cannot be written.
void writeText(const std::filesystem::path& path, std::string_view text);
/// @brief Write it beside its place only. @return Where: rename it to `path` when all that go with it are
/// there.
/// @throws std::runtime_error when it cannot be written.
std::filesystem::path writeBeside(const std::filesystem::path& path, std::string_view text);

} // namespace prkos::settings
