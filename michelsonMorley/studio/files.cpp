#include "studio/files.hpp"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <system_error>

namespace michelsonMorley {
std::string_view kindName(DocumentKind kind) {
    switch (kind) {
    case DocumentKind::Effect:
        return "effect";
    case DocumentKind::Scene:
        return "scene";
    case DocumentKind::Profile:
        return "profile";
    }
    return "effect";
}

DocumentKind kindOfFile(const std::filesystem::path& file) {
    const std::string name = file.filename().string();
    const auto endsWith = [&](std::string_view tail) {
        return name.size() >= tail.size() && name.compare(name.size() - tail.size(), tail.size(), tail) == 0;
    };
    if (endsWith(".scene.json")) {
        return DocumentKind::Scene;
    }
    if (endsWith(".profile.json")) {
        return DocumentKind::Profile;
    }
    return DocumentKind::Effect;
}

std::string_view schemaOf(DocumentKind kind) {
    switch (kind) {
    case DocumentKind::Effect:
        return "prkos.aether.effect/1";
    case DocumentKind::Scene:
        return "michelson-morley.scene/1";
    case DocumentKind::Profile:
        return "michelson-morley.profile/1";
    }
    return "";
}

std::filesystem::path normalPath(const std::filesystem::path& path) {
    std::error_code error;
    std::filesystem::path absolute = std::filesystem::absolute(path, error);
    if (error) {
        absolute = path;
    }
    return absolute.lexically_normal();
}

bool insideContent(const std::filesystem::path& file, const std::filesystem::path& contentRoot) {
    if (contentRoot.empty()) {
        return false;
    }
    const std::filesystem::path relative = normalPath(file).lexically_relative(normalPath(contentRoot));
    return !relative.empty() && *relative.begin() != "..";
}

std::string contentRelative(const std::filesystem::path& file, const std::filesystem::path& contentRoot) {
    if (insideContent(file, contentRoot)) {
        return normalPath(file).lexically_relative(normalPath(contentRoot)).generic_string();
    }
    return "<outside content>/" + file.filename().generic_string();
}

ReadResult readWholeFile(const std::filesystem::path& file) {
    ReadResult result;
    std::error_code error;
    if (!std::filesystem::exists(file, error)) {
        result.error = "no such file";
        return result;
    }
    result.exists = true;
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        result.error = "cannot open the file for reading";
        return result;
    }
    std::ostringstream bytes;
    bytes << in.rdbuf();
    if (in.bad()) {
        result.error = "reading the file failed";
        return result;
    }
    result.bytes = std::move(bytes).str();
    result.hash = contentHash(result.bytes);
    result.ok = true;
    return result;
}

namespace {
/// @return A name for a temporary file beside `target` that no other writer uses at the same time.
std::filesystem::path temporaryBeside(const std::filesystem::path& target) {
    static std::atomic<std::uint64_t> counter{0};
    const auto now = std::uint64_t(std::chrono::steady_clock::now().time_since_epoch().count());
    const std::uint64_t unique = Hasher{}.add(now).add(counter.fetch_add(1)).add(target.string()).value();
    return target.parent_path() / ("." + target.filename().string() + ".mm-" + hashText(unique) + ".tmp");
}

/// @return Whether the target is in the expected state; fills the conflict fields of `result` when not.
bool stillExpected(const std::filesystem::path& target, std::optional<ContentHash> expected,
                   WriteResult& result) {
    const ReadResult disk = readWholeFile(target);
    if (disk.exists && !disk.ok) {
        result.status = WriteStatus::Failed;
        result.error = "cannot read the file on disk to check its revision: " + disk.error;
        return false;
    }
    const bool matches = expected ? (disk.ok && disk.hash == *expected) : !disk.exists;
    if (!matches) {
        result.status = WriteStatus::Conflict;
        result.diskExists = disk.exists;
        result.diskHash = disk.ok ? disk.hash : 0;
        result.error = expected ? (disk.exists ? "the file on disk changed since it was read"
                                               : "the file on disk was removed since it was read")
                                : "a file of that name already exists";
    }
    return matches;
}

/// @return Empty when the bytes are in `temporary`, else what failed (the temporary file is then removed).
std::string writeTemporary(const std::filesystem::path& temporary, std::string_view bytes) {
    {
        std::ofstream out(temporary, std::ios::binary | std::ios::trunc);
        if (!out) {
            return "cannot create a temporary file in " + temporary.parent_path().filename().string();
        }
        out.write(bytes.data(), std::streamsize(bytes.size()));
        out.flush();
        if (!out) {
            out.close();
            std::error_code ignored;
            std::filesystem::remove(temporary, ignored);
            return "writing the temporary file failed";
        }
    }
    return {};
}
} // namespace

WriteResult replaceFile(const std::filesystem::path& target, std::string_view bytes,
                        std::optional<ContentHash> expected) {
    WriteResult result;
    if (!stillExpected(target, expected, result)) {
        return result;
    }
    std::error_code error;
    std::filesystem::create_directories(target.parent_path(), error);
    const std::filesystem::path temporary = temporaryBeside(target);
    if (std::string failed = writeTemporary(temporary, bytes); !failed.empty()) {
        result.status = WriteStatus::Failed;
        result.error = std::move(failed);
        return result;
    }
    // Checked once more right before the rename: an editor may have saved while we wrote.
    if (!stillExpected(target, expected, result)) {
        std::filesystem::remove(temporary, error);
        return result;
    }
    std::filesystem::rename(temporary, target, error);
    if (error) {
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        result.status = WriteStatus::Failed;
        result.error = "replacing the file failed: " + error.message();
        return result;
    }
    result.status = WriteStatus::Written;
    return result;
}

std::string writeOwnFile(const std::filesystem::path& target, std::string_view bytes) {
    std::error_code error;
    std::filesystem::create_directories(target.parent_path(), error);
    const std::filesystem::path temporary = temporaryBeside(target);
    if (std::string failed = writeTemporary(temporary, bytes); !failed.empty()) {
        return failed;
    }
    std::filesystem::rename(temporary, target, error);
    if (error) {
        std::error_code ignored;
        std::filesystem::remove(temporary, ignored);
        return "replacing the file failed: " + error.message();
    }
    return {};
}

std::string hashText(ContentHash hash) {
    char text[17];
    std::snprintf(text, sizeof text, "%016llx", static_cast<unsigned long long>(hash));
    return text;
}
} // namespace michelsonMorley
