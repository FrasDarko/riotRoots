#include "prkos/settings/settings.hpp"

#include <fstream>
#include <sstream>
#include <stdexcept>

namespace prkos::settings {
namespace fs = std::filesystem;

std::optional<std::string> textOf(const fs::path& path) {
    std::ifstream file(path, std::ios::binary);
    std::ostringstream text;
    text << file.rdbuf();
    return file ? std::optional(text.str()) : std::nullopt;
}

std::string readText(const fs::path& path) {
    auto text = textOf(path);
    if (!text) {
        throw std::runtime_error(path.string() + ": cannot be read");
    }
    return *std::move(text);
}

fs::path writeBeside(const fs::path& path, std::string_view text) {
    fs::path part = path;
    part += ".part";
    std::ofstream file(part, std::ios::binary);
    file << text;
    if (!file.flush()) {
        throw std::runtime_error(part.string() + ": cannot be written");
    }
    return part;
}

void writeText(const fs::path& path, std::string_view text) {
    const fs::path part = writeBeside(path, text);
    std::error_code error;
    fs::rename(part, path, error);
    if (error) {
        throw std::runtime_error(path.string() + ": cannot be written: " + error.message());
    }
}

} // namespace prkos::settings
