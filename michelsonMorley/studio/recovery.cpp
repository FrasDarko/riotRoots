#include "studio/recovery.hpp"

#include <algorithm>
#include <chrono>
#include <system_error>

namespace michelsonMorley {
namespace {
constexpr const char* draftFormat = "michelson-morley.draft/1";
constexpr const char* draftExtension = ".draft.json";

/// @return The relative path as one file name: "effects/explosion.json" -> "effects~explosion.json".
std::string flattened(std::string_view relativePath) {
    std::string name;
    for (char c : relativePath) {
        name += (c == '/' || c == '\\' || c == ':' || c == '<' || c == '>') ? '~' : c;
    }
    return name;
}

std::optional<DocumentKind> kindNamed(std::string_view name) {
    for (DocumentKind kind : {DocumentKind::Effect, DocumentKind::Scene, DocumentKind::Profile}) {
        if (kindName(kind) == name) {
            return kind;
        }
    }
    return std::nullopt;
}

std::optional<ContentHash> hashFrom(const Json& value) {
    if (!value.is_string()) {
        return std::nullopt;
    }
    const std::string& text = value.get_ref<const std::string&>();
    if (text.size() != 16) {
        return std::nullopt;
    }
    try {
        return ContentHash(std::stoull(text, nullptr, 16));
    } catch (const std::exception&) {
        return std::nullopt;
    }
}
} // namespace

std::filesystem::path Recovery::draftPath(const Draft& draft) const {
    const std::string base = flattened(draft.relativePath);
    if (draft.reason == "periodic") {
        return root / (base + (draft.recoveredCopy ? ".recovered" : "") + draftExtension);
    }
    return root / (base + "." + draft.reason + "-" + hashText(contentHash(draft.text)) + draftExtension);
}

std::string Recovery::write(Draft& draft) const {
    draft.savedAtSeconds =
        std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch())
            .count();
    draft.file = draftPath(draft);
    return writeOwnFile(draft.file, encode(draft));
}

std::vector<Draft> Recovery::list() const {
    std::vector<Draft> drafts;
    std::error_code error;
    for (const auto& item : std::filesystem::directory_iterator(root, error)) {
        const std::string name = item.path().filename().string();
        if (name.size() <= std::string_view(draftExtension).size() ||
            name.compare(name.size() - std::string_view(draftExtension).size(), std::string::npos,
                         draftExtension) != 0) {
            continue;
        }
        const ReadResult read = readWholeFile(item.path());
        if (!read.ok) {
            continue;
        }
        if (std::optional<Draft> draft = decode(read.bytes)) {
            draft->file = item.path();
            drafts.push_back(std::move(*draft));
        }
    }
    std::sort(drafts.begin(), drafts.end(), [](const Draft& a, const Draft& b) {
        return a.relativePath != b.relativePath ? a.relativePath < b.relativePath
                                                : a.savedAtSeconds > b.savedAtSeconds;
    });
    return drafts;
}

void Recovery::removeStale(std::string_view relativePath, bool recoveredCopy) const {
    Draft periodic;
    periodic.relativePath = std::string(relativePath);
    periodic.recoveredCopy = recoveredCopy;
    std::error_code error;
    std::filesystem::remove(draftPath(periodic), error);
}

bool Recovery::discard(const Draft& draft) const {
    std::error_code error;
    return std::filesystem::remove(draft.file.empty() ? draftPath(draft) : draft.file, error);
}

std::filesystem::path Recovery::copyPath(std::string_view relativePath, std::string_view text) const {
    const std::filesystem::path name(std::string{relativePath});
    std::string stem = name.filename().string();
    std::string extension;
    if (const std::size_t dot = stem.find('.'); dot != std::string::npos) {
        extension = stem.substr(dot);
        stem = stem.substr(0, dot);
    }
    return root / "copies" / (stem + "-" + hashText(contentHash(text)).substr(0, 8) + extension);
}

std::string Recovery::writeCopy(std::string_view relativePath, std::string_view text,
                                std::filesystem::path* written) const {
    const std::filesystem::path file = copyPath(relativePath, text);
    if (written) {
        *written = file;
    }
    return writeOwnFile(file, text);
}

std::string Recovery::encode(const Draft& draft) {
    Json j = Json::object();
    j["format"] = draftFormat;
    j["kind"] = std::string(kindName(draft.kind));
    j["relativePath"] = draft.relativePath;
    j["reason"] = draft.reason;
    j["savedAt"] = draft.savedAtSeconds;
    j["base"] = Json::object();
    j["base"]["exists"] = draft.base.exists;
    j["base"]["hash"] = hashText(draft.base.hash);
    j["base"]["text"] = draft.base.text;
    j["text"] = draft.text;
    return j.dump(2, ' ', false, Json::error_handler_t::replace) + "\n";
}

std::optional<Draft> Recovery::decode(std::string_view text, std::string* error) {
    const auto fail = [&](std::string why) -> std::optional<Draft> {
        if (error) {
            *error = std::move(why);
        }
        return std::nullopt;
    };
    const std::optional<JsonText> doc = JsonText::parse(std::string(text));
    if (!doc || !doc->value().is_object()) {
        return fail("not a JSON object");
    }
    const Json& j = doc->value();
    if (valueOr(j, "format", std::string()) != draftFormat) {
        return fail("not a draft of this format (expected \"" + std::string(draftFormat) + "\")");
    }
    Draft draft;
    const std::optional<DocumentKind> kind = kindNamed(valueOr(j, "kind", std::string()));
    if (!kind || !j.contains("text") || !j["text"].is_string() || !j.contains("base") ||
        !j["base"].is_object()) {
        return fail("a draft needs kind, text and base");
    }
    draft.kind = *kind;
    draft.relativePath = valueOr(j, "relativePath", std::string());
    draft.reason = valueOr(j, "reason", std::string("periodic"));
    draft.savedAtSeconds = valueOr(j, "savedAt", std::int64_t(0));
    draft.text = j["text"].get<std::string>();
    const Json& base = j["base"];
    draft.base.exists = valueOr(base, "exists", false);
    draft.base.text = valueOr(base, "text", std::string());
    const std::optional<ContentHash> hash = base.contains("hash") ? hashFrom(base["hash"]) : std::nullopt;
    draft.base.hash = hash ? *hash : contentHash(draft.base.text);
    return draft;
}
} // namespace michelsonMorley
