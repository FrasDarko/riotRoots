#include "studio/session.hpp"

#include "studio/files.hpp"

#include <algorithm>

namespace michelsonMorley {
Json sessionToJson(const EditorSession& s) {
    Json j = Json::object();
    j["format"] = sessionFormat;
    j["contentRoot"] = s.contentRoot;
    j["openDocuments"] = s.openDocuments;
    j["activeDocument"] = s.activeDocument;
    j["activeDocuments"] = s.activeDocuments;
    j["previewMode"] = s.previewMode;
    j["soloEffect"] = s.soloEffect;
    j["workspace"] = s.workspace;
    j["panels"] = Json::array();
    for (const PanelState& p : s.panels) {
        j["panels"].push_back({{"panel", p.panel}, {"size", p.size}, {"collapsed", p.collapsed}});
    }
    j["selection"] = Json::object();
    for (const auto& [tree, path] : s.selection) {
        j["selection"][tree] = path;
    }
    j["timelineStep"] = s.timelineStep;
    j["view"] = {{"centre", {s.viewCentreX, s.viewCentreY}}, {"zoom", s.viewZoom}};
    j["debugChannel"] = s.debugChannel;
    j["recentFiles"] = s.recentFiles;
    j["preview"] = {{"width", s.previewWidth}, {"height", s.previewHeight}};
    j["seed"] = {{"value", s.seed}, {"locked", s.seedLocked}};
    return j;
}

namespace {
template <class T> void read(const Json& j, const char* key, T& out, std::vector<std::string>* problems) {
    const auto found = j.find(key);
    if (found == j.end()) {
        return;
    }
    try {
        out = found->get<T>();
    } catch (const Json::exception&) {
        if (problems) {
            problems->push_back(std::string("session ") + key + ": " + compactJson(*found).substr(0, 40) +
                                " is not of the expected type; the default is kept");
        }
    }
}
} // namespace

EditorSession sessionFromJson(const Json& j, std::vector<std::string>* problems) {
    EditorSession s;
    if (!j.is_object()) {
        if (problems) {
            problems->push_back("the session is not a JSON object; defaults are used");
        }
        return s;
    }
    if (valueOr(j, "format", std::string()) != sessionFormat && problems) {
        problems->push_back("the session has another format; what can be read is used");
    }
    read(j, "contentRoot", s.contentRoot, problems);
    read(j, "openDocuments", s.openDocuments, problems);
    read(j, "activeDocument", s.activeDocument, problems);
    read(j, "activeDocuments", s.activeDocuments, problems);
    read(j, "previewMode", s.previewMode, problems);
    read(j, "soloEffect", s.soloEffect, problems);
    read(j, "workspace", s.workspace, problems);
    if (j.contains("panels") && j["panels"].is_array()) {
        for (const Json& p : j["panels"]) {
            PanelState panel;
            if (p.is_object()) {
                read(p, "panel", panel.panel, problems);
                read(p, "size", panel.size, problems);
                read(p, "collapsed", panel.collapsed, problems);
                s.panels.push_back(panel);
            }
        }
    }
    if (j.contains("selection") && j["selection"].is_object()) {
        for (const auto& [tree, path] : j["selection"].items()) {
            if (path.is_string()) {
                s.selection[tree] = path.get<std::string>();
            }
        }
    }
    read(j, "timelineStep", s.timelineStep, problems);
    if (j.contains("view") && j["view"].is_object()) {
        const Json& v = j["view"];
        if (v.contains("centre") && v["centre"].is_array() && v["centre"].size() == 2 &&
            v["centre"][0].is_number() && v["centre"][1].is_number()) {
            s.viewCentreX = v["centre"][0].get<double>();
            s.viewCentreY = v["centre"][1].get<double>();
        }
        read(v, "zoom", s.viewZoom, problems);
    }
    read(j, "debugChannel", s.debugChannel, problems);
    read(j, "recentFiles", s.recentFiles, problems);
    if (s.recentFiles.size() > recentLimit) {
        s.recentFiles.resize(recentLimit);
    }
    if (j.contains("preview") && j["preview"].is_object()) {
        read(j["preview"], "width", s.previewWidth, problems);
        read(j["preview"], "height", s.previewHeight, problems);
    }
    if (j.contains("seed") && j["seed"].is_object()) {
        read(j["seed"], "value", s.seed, problems);
        read(j["seed"], "locked", s.seedLocked, problems);
    }
    return s;
}

std::optional<EditorSession> loadSession(const std::filesystem::path& file,
                                         std::vector<std::string>* problems) {
    const ReadResult read = readWholeFile(file);
    if (!read.ok) {
        if (problems) {
            problems->push_back(read.exists ? "the session could not be read: " + read.error
                                            : "no session yet");
        }
        return std::nullopt;
    }
    JsonError error;
    const std::optional<JsonText> doc = JsonText::parse(read.bytes, &error);
    if (!doc) {
        if (problems) {
            problems->push_back("the session is not JSON (" + error.text() + "); defaults are used");
        }
        return std::nullopt;
    }
    return sessionFromJson(doc->value(), problems);
}

std::string saveSession(const EditorSession& session, const std::filesystem::path& file) {
    return writeOwnFile(file,
                        sessionToJson(session).dump(2, ' ', false, Json::error_handler_t::replace) + "\n");
}

void noteRecent(EditorSession& session, const std::string& relativePath) {
    std::erase(session.recentFiles, relativePath);
    session.recentFiles.insert(session.recentFiles.begin(), relativePath);
    if (session.recentFiles.size() > recentLimit) {
        session.recentFiles.resize(recentLimit);
    }
}
} // namespace michelsonMorley
