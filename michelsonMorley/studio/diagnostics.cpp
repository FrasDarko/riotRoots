#include "studio/diagnostics.hpp"

#include <cstdlib>
#include <sstream>

namespace michelsonMorley {
namespace {
void replaceAll(std::string& text, const std::string& what, const std::string& with) {
    if (what.empty()) {
        return;
    }
    for (std::size_t at = text.find(what); at != std::string::npos; at = text.find(what, at + with.size())) {
        text.replace(at, what.size(), with);
    }
}

/// @return The spellings of a folder that may appear in messages: generic and native, with and without the
/// trailing separator (longest first, so the longer one is replaced before its prefix).
std::vector<std::string> spellings(const std::filesystem::path& folder) {
    if (folder.empty()) {
        return {};
    }
    const std::filesystem::path normal = normalPath(folder);
    std::vector<std::string> out;
    for (std::string s :
         {normal.generic_string(), normal.string(), folder.generic_string(), folder.string()}) {
        while (s.size() > 1 && (s.back() == '/' || s.back() == '\\')) {
            s.pop_back();
        }
        if (s.size() > 1) {
            out.push_back(s);
        }
    }
    return out;
}

Json problemJson(const Problem& p) {
    return {{"pointer", p.pointer},        {"stablePath", p.stablePath}, {"line", p.position.line},
            {"column", p.position.column}, {"received", p.received},     {"expected", p.expected},
            {"message", p.message},        {"blocking", p.blocking}};
}

void scrubJson(Json& j, const std::filesystem::path& root,
               const std::vector<std::filesystem::path>& folders) {
    if (j.is_string()) {
        j = scrubPaths(j.get<std::string>(), root, folders);
    } else if (j.is_structured()) {
        for (Json& child : j) {
            scrubJson(child, root, folders);
        }
    }
}

std::string flagList(const DocumentFlags& f) {
    std::string out;
    const std::pair<bool, const char*> all[] = {
        {f.loading, "Loading"},       {f.modified, "Modified"},
        {f.validating, "Validating"}, {f.previewOutdated, "Preview outdated"},
        {f.conflict, "Conflict"},     {f.readOnly, "Read only"},
        {f.saving, "Saving"},         {f.missingOnDisk, "Missing on disk"}};
    for (const auto& [on, name] : all) {
        if (on) {
            out += (out.empty() ? "" : ", ") + std::string(name);
        }
    }
    return out.empty() ? "none" : out;
}
} // namespace

std::string scrubPaths(std::string text, const std::filesystem::path& contentRoot,
                       const std::vector<std::filesystem::path>& privateFolders) {
    for (const std::string& s : spellings(contentRoot)) {
        replaceAll(text, s, "<content>");
    }
    for (const std::filesystem::path& folder : privateFolders) {
        for (const std::string& s : spellings(folder)) {
            replaceAll(text, s, "<private>");
        }
    }
    for (const char* variable : {"HOME", "USERPROFILE"}) {
        if (const char* home = std::getenv(variable)) {
            for (const std::string& s : spellings(home)) {
                replaceAll(text, s, "~");
            }
        }
    }
    return text;
}

DiagnosticReport diagnose(const Document& doc, const DiagnosticInputs& in) {
    DiagnosticReport report;
    Json& j = report.json;
    j = Json::object();
    j["format"] = "michelson-morley.diagnostics/1";
    j["schema"] = std::string(schemaOf(doc.kind()));
    j["documentSchema"] = doc.schema();
    j["runtime"] = in.runtimeVersion;
    j["app"] = in.appVersion;
    j["document"] = {
        {"kind", std::string(kindName(doc.kind()))}, {"id", doc.stableId()}, {"path", doc.relativePath()}};
    const auto hash = [](std::optional<ContentHash> h) { return h ? Json(hashText(*h)) : Json(nullptr); };
    j["revisions"] = {
        {"base", doc.base().exists ? hash(doc.base().hash) : Json(nullptr)},
        {"working", hash(doc.textHash())},
        {"active", doc.active() ? hash(doc.active()->hash) : Json(nullptr)},
        {"refused", doc.refused() ? hash(doc.refused()->hash) : Json(nullptr)},
    };
    j["flags"] = flagList(doc.flags());
    j["problems"] = Json::array();
    for (const Problem& p : doc.problems()) {
        j["problems"].push_back(problemJson(p));
    }
    if (doc.refused() && (!doc.validation() || doc.refused()->hash != doc.validation()->hash)) {
        j["refusedProblems"] = Json::array();
        for (const Problem& p : doc.refused()->problems) {
            j["refusedProblems"].push_back(problemJson(p));
        }
    }
    j["unchecked"] = doc.validation() ? Json(doc.validation()->unchecked) : Json::array();
    j["capabilities"] = {{"available", in.capabilities}, {"unavailable", in.unavailable}};
    j["seed"] = in.seed ? Json(*in.seed) : Json(nullptr);
    j["step"] = in.step ? Json(*in.step) : Json(nullptr);
    j["stepSeconds"] = in.stepSeconds;
    j["reproduce"] = in.reproduce;
    scrubJson(j, in.contentRoot, in.privateFolders);

    std::ostringstream t;
    t << "MichelsonMorley diagnostics\n";
    t << kindName(doc.kind()) << ": " << (doc.stableId().empty() ? "(no id)" : doc.stableId()) << " ("
      << doc.relativePath() << ")\n";
    t << "Schema read by this build: " << schemaOf(doc.kind())
      << "; in the document: " << (doc.schema().empty() ? "(none)" : doc.schema()) << "\n";
    t << "Runtime: " << (in.runtimeVersion.empty() ? "unknown" : in.runtimeVersion)
      << "; app: " << (in.appVersion.empty() ? "unknown" : in.appVersion) << "\n";
    const auto shown = [](const Json& v) { return v.is_null() ? std::string("none") : v.get<std::string>(); };
    t << "Revisions: base " << shown(j["revisions"]["base"]) << ", working "
      << shown(j["revisions"]["working"]) << ", active " << shown(j["revisions"]["active"]) << ", refused "
      << shown(j["revisions"]["refused"]) << "\n";
    t << "Flags: " << flagList(doc.flags()) << "\n";
    const auto problems = [&](const char* title, const Json& list) {
        t << title << " (" << list.size() << "):\n";
        for (const Json& p : list) {
            t << "  line " << p["line"].get<int>() << ", column " << p["column"].get<int>() << "  "
              << (p["blocking"].get<bool>() ? "error" : "warning") << "  " << p["message"].get<std::string>();
            if (!p["stablePath"].get<std::string>().empty()) {
                t << "  [" << p["stablePath"].get<std::string>() << "]";
            }
            t << "\n";
        }
    };
    problems("Problems", j["problems"]);
    if (j.contains("refusedProblems")) {
        problems("Problems of the refused revision", j["refusedProblems"]);
    }
    for (const Json& u : j["unchecked"]) {
        t << "Not checked: " << u.get<std::string>() << "\n";
    }
    for (const Json& c : j["capabilities"]["available"]) {
        t << "Available: " << c.get<std::string>() << "\n";
    }
    for (const Json& c : j["capabilities"]["unavailable"]) {
        t << "Unavailable: " << c.get<std::string>() << "\n";
    }
    if (in.seed || in.step) {
        t << "Preview: seed " << (in.seed ? std::to_string(*in.seed) : std::string("unset")) << ", step "
          << (in.step ? std::to_string(*in.step) : std::string("unset"));
        if (in.step && in.stepSeconds > 0) {
            t << " (" << formatNumber(double(*in.step) * in.stepSeconds) << " s at "
              << formatNumber(in.stepSeconds) << " s per step)";
        }
        t << "\n";
    }
    if (!in.reproduce.empty()) {
        t << "To reproduce:\n";
        for (std::size_t k = 0; k < in.reproduce.size(); ++k) {
            t << "  " << (k + 1) << ". " << in.reproduce[k] << "\n";
        }
    }
    report.text = scrubPaths(t.str(), in.contentRoot, in.privateFolders);
    return report;
}
} // namespace michelsonMorley
