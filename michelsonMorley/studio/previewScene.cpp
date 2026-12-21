#include "studio/previewScene.hpp"

#include "studio/hashing.hpp"

#include "prkos/aether/random.hpp"

#include <algorithm>
#include <cmath>
#include <functional>
#include <limits>
#include <map>
#include <set>
#include <tuple>

namespace michelsonMorley {
namespace {
using Json = nlohmann::ordered_json;
using fields::Reader;
using prkos::aether::Rgb;
using prkos::aether::SourceShape;

constexpr double big = std::numeric_limits<double>::max();

const char* endRuleName(EndRule r) {
    switch (r) {
    case EndRule::Natural:
        return "natural";
    case EndRule::StopAt:
        return "stopAt";
    case EndRule::KillAt:
        return "killAt";
    }
    return "natural";
}
const char* detachName(DetachRule r) {
    switch (r) {
    case DetachRule::Stay:
        return "stay";
    case DetachRule::Stop:
        return "stop";
    case DetachRule::Kill:
        return "kill";
    }
    return "stay";
}
const char* sourceShapeName(SourceShape s) {
    switch (s) {
    case SourceShape::Disc:
        return "disc";
    case SourceShape::Segment:
        return "segment";
    case SourceShape::Box:
        return "box";
    }
    return "disc";
}
const char* targetName(TrackTarget t) {
    switch (t) {
    case TrackTarget::Obstacle:
        return "obstacle";
    case TrackTarget::Light:
        return "light";
    case TrackTarget::Instance:
        return "instance";
    case TrackTarget::Camera:
        return "camera";
    case TrackTarget::Fog:
        return "fog";
    }
    return "obstacle";
}
const char* propertyName(TrackProperty p) {
    switch (p) {
    case TrackProperty::Position:
        return "position";
    case TrackProperty::RotationDeg:
        return "rotationDeg";
    case TrackProperty::Scale:
        return "scale";
    case TrackProperty::Intensity:
        return "intensity";
    case TrackProperty::Zoom:
        return "zoom";
    case TrackProperty::Atmosphere:
        return "atmosphere";
    case TrackProperty::Wind:
        return "wind";
    case TrackProperty::Parameter:
        return "parameter";
    }
    return "position";
}
const char* easeName(TrackEase e) {
    switch (e) {
    case TrackEase::Linear:
        return "linear";
    case TrackEase::Step:
        return "step";
    case TrackEase::Smooth:
        return "smooth";
    }
    return "linear";
}
const char* eventName(SceneEventKind k) {
    switch (k) {
    case SceneEventKind::Start:
        return "start";
    case SceneEventKind::Stop:
        return "stop";
    case SceneEventKind::Kill:
        return "kill";
    case SceneEventKind::CameraCut:
        return "cameraCut";
    }
    return "start";
}
bool vectorProperty(TrackProperty p) {
    return p == TrackProperty::Position || p == TrackProperty::Wind;
}

/// Unknown members of a nested object, kept under its key in the owner's extras.
void keepNested(Json& extras, std::string_view key, const Reader& nested) {
    Json unknown = nested.unknown();
    if (!unknown.empty()) {
        extras[std::string(key)] = std::move(unknown);
    }
}

struct ReadContext {
    std::vector<ReadProblem>& problems;
    std::vector<std::string>& unknown;
    void collect(const Reader& r) {
        const std::vector<std::string> paths = r.unknownPaths();
        unknown.insert(unknown.end(), paths.begin(), paths.end());
    }
};

ScenePose readPose(Reader& r) {
    return {r.point("position", {}), r.number("rotationDeg", 0, -big, big)};
}

Shape readShape(const Json& json, const std::string& at, ReadContext& c, Json& ownerExtras) {
    Shape s;
    Reader r(json, at, c.problems);
    s.kind = r.choice<ShapeKind>("kind",
                                 {{"block", ShapeKind::Block},
                                  {"disc", ShapeKind::Disc},
                                  {"segment", ShapeKind::Segment},
                                  {"polygon", ShapeKind::Polygon},
                                  {"grating", ShapeKind::Grating},
                                  {"slitWall", ShapeKind::SlitWall}},
                                 ShapeKind::Block);
    switch (s.kind) {
    case ShapeKind::Block:
        s.widthM = r.number("widthM", s.widthM, -big, big, true);
        s.heightM = r.number("heightM", s.heightM, -big, big, true);
        s.anchor = r.point("anchor", s.anchor);
        break;
    case ShapeKind::Disc:
        s.radiusM = r.number("radiusM", s.radiusM, -big, big, true);
        break;
    case ShapeKind::Segment:
        s.from = r.point("from", s.from, true);
        s.to = r.point("to", s.to, true);
        s.thicknessM = r.number("thicknessM", s.thicknessM, -big, big, true);
        break;
    case ShapeKind::Polygon:
        if (const Json* v = r.member("vertices", true)) {
            if (!v->is_array()) {
                r.problem("vertices", fields::shortText(*v), "an array of [x, y] points");
            } else {
                for (std::size_t i = 0; i < v->size(); ++i) {
                    const Json& p = (*v)[i];
                    if (p.is_array() && p.size() == 2 && p[0].is_number() && p[1].is_number()) {
                        s.vertices.push_back({p[0].get<double>(), p[1].get<double>()});
                    } else {
                        c.problems.push_back({r.pointerOf("vertices") + "/" + std::to_string(i),
                                              fields::shortText(p), "[x, y]"});
                    }
                }
            }
        }
        break;
    case ShapeKind::Grating:
        s.bars = r.integer("bars", s.bars, -1000000, 1000000, true);
        s.barThicknessM = r.number("barThicknessM", s.barThicknessM, -big, big, true);
        s.spacingM = r.number("spacingM", s.spacingM, -big, big, true);
        s.lengthM = r.number("lengthM", s.lengthM, -big, big, true);
        s.frameM = r.number("frameM", s.frameM, -big, big);
        s.barDirection = r.choice<BarDirection>(
            "direction", {{"vertical", BarDirection::Vertical}, {"horizontal", BarDirection::Horizontal}},
            BarDirection::Vertical);
        s.anchor = r.point("anchor", s.anchor);
        break;
    case ShapeKind::SlitWall:
        s.widthM = r.number("widthM", s.widthM, -big, big, true);
        s.heightM = r.number("heightM", s.heightM, -big, big, true);
        s.slits = r.integer("slits", s.slits, -1000000, 1000000, true);
        s.gapM = r.number("gapM", s.gapM, -big, big);
        s.slitOrientation = r.choice<SlitOrientation>(
            "orientation",
            {{"horizontal", SlitOrientation::Horizontal}, {"vertical", SlitOrientation::Vertical}},
            SlitOrientation::Horizontal);
        s.anchor = r.point("anchor", s.anchor);
        break;
    }
    c.collect(r);
    keepNested(ownerExtras, "shape", r);
    return s;
}

Json shapeJson(const Shape& s) {
    Json j = Json::object();
    j["kind"] = shapeKindName(s.kind);
    switch (s.kind) {
    case ShapeKind::Block:
        j["widthM"] = s.widthM;
        j["heightM"] = s.heightM;
        j["anchor"] = fields::pointJson(s.anchor);
        break;
    case ShapeKind::Disc:
        j["radiusM"] = s.radiusM;
        break;
    case ShapeKind::Segment:
        j["from"] = fields::pointJson(s.from);
        j["to"] = fields::pointJson(s.to);
        j["thicknessM"] = s.thicknessM;
        break;
    case ShapeKind::Polygon: {
        Json v = Json::array();
        for (const WorldPoint& p : s.vertices) {
            v.push_back(fields::pointJson(p));
        }
        j["vertices"] = std::move(v);
        break;
    }
    case ShapeKind::Grating:
        j["bars"] = s.bars;
        j["barThicknessM"] = s.barThicknessM;
        j["spacingM"] = s.spacingM;
        j["lengthM"] = s.lengthM;
        j["frameM"] = s.frameM;
        j["direction"] = s.barDirection == BarDirection::Vertical ? "vertical" : "horizontal";
        j["anchor"] = fields::pointJson(s.anchor);
        break;
    case ShapeKind::SlitWall:
        j["widthM"] = s.widthM;
        j["heightM"] = s.heightM;
        j["slits"] = s.slits;
        j["gapM"] = s.gapM;
        j["orientation"] = s.slitOrientation == SlitOrientation::Horizontal ? "horizontal" : "vertical";
        j["anchor"] = fields::pointJson(s.anchor);
        break;
    }
    return j;
}

template <class F> void readArray(Reader& r, std::string_view key, ReadContext& c, F&& each) {
    const Json* v = r.member(key);
    if (!v) {
        return;
    }
    if (!v->is_array()) {
        r.problem(key, fields::shortText(*v), "an array");
        return;
    }
    for (std::size_t i = 0; i < v->size(); ++i) {
        each((*v)[i], r.pointerOf(key) + "/" + std::to_string(i));
    }
    (void)c;
}

SceneInstance readInstance(const Json& json, const std::string& at, ReadContext& c) {
    SceneInstance in;
    Reader r(json, at, c.problems);
    in.id = r.text("id", "", true);
    in.effect = r.text("effect", "", true);
    in.pose = readPose(r);
    in.scale = r.number("scale", 1, 1e-6, 1e6);
    if (const Json* start = r.member("startSeconds")) {
        if (start->is_null()) {
            in.startSeconds.reset();
        } else if (start->is_number() && start->get<double>() >= 0 && std::isfinite(start->get<double>())) {
            in.startSeconds = start->get<double>();
        } else {
            r.problem("startSeconds", fields::shortText(*start),
                      "seconds from 0, or null (started by events)");
        }
    }
    if (const Json* end = r.member("end")) {
        Reader e(*end, r.pointerOf("end"), c.problems);
        in.end = e.choice<EndRule>(
            "rule", {{"natural", EndRule::Natural}, {"stopAt", EndRule::StopAt}, {"killAt", EndRule::KillAt}},
            EndRule::Natural);
        in.endSeconds = e.number("seconds", 0, 0, big);
        c.collect(e);
        keepNested(in.extras, "end", e);
    }
    if (const Json* seed = r.member("seed"); seed && !seed->is_null()) {
        in.seed = r.unsigned32("seed", 0);
    }
    if (const Json* params = r.member("parameters")) {
        if (!params->is_object()) {
            r.problem("parameters", fields::shortText(*params), "an object of parameter names and numbers");
        } else {
            for (auto it = params->begin(); it != params->end(); ++it) {
                if (it.value().is_number() && std::isfinite(it.value().get<double>())) {
                    in.parameters.emplace_back(it.key(), it.value().get<double>());
                } else {
                    c.problems.push_back({r.pointerOf("parameters") + "/" + fields::escapePointer(it.key()),
                                          fields::shortText(it.value()), "a number"});
                }
            }
        }
    }
    in.parent = r.text("parent", "");
    in.onParentEnd = r.choice<DetachRule>(
        "onParentEnd", {{"stay", DetachRule::Stay}, {"stop", DetachRule::Stop}, {"kill", DetachRule::Kill}},
        DetachRule::Stay);
    if (const Json* repeat = r.member("repeat")) {
        Reader e(*repeat, r.pointerOf("repeat"), c.problems);
        in.repeat.count = e.integer("count", 1, 1, maxRepeats);
        in.repeat.intervalSeconds = e.number("intervalSeconds", 1, 0, big);
        in.repeat.offset = e.point("offset", {});
        c.collect(e);
        keepNested(in.extras, "repeat", e);
    }
    c.collect(r);
    Json unknown = r.unknown();
    fields::appendExtras(in.extras, unknown);
    return in;
}

Json instanceJson(const SceneInstance& in) {
    Json j = Json::object();
    j["id"] = in.id;
    j["effect"] = in.effect;
    j["position"] = fields::pointJson(in.pose.position);
    j["rotationDeg"] = in.pose.rotationDeg;
    j["scale"] = in.scale;
    j["startSeconds"] = in.startSeconds ? Json(*in.startSeconds) : Json(nullptr);
    j["end"] = Json{{"rule", endRuleName(in.end)}, {"seconds", in.endSeconds}};
    if (in.seed) {
        j["seed"] = *in.seed;
    }
    Json params = Json::object();
    for (const auto& [name, value] : in.parameters) {
        params[name] = value;
    }
    j["parameters"] = std::move(params);
    if (!in.parent.empty()) {
        j["parent"] = in.parent;
        j["onParentEnd"] = detachName(in.onParentEnd);
    }
    if (in.repeat.count != 1) {
        j["repeat"] = Json{{"count", in.repeat.count},
                           {"intervalSeconds", in.repeat.intervalSeconds},
                           {"offset", fields::pointJson(in.repeat.offset)}};
    }
    fields::appendExtras(j, in.extras);
    return j;
}

SceneObstacle readObstacle(const Json& json, const std::string& at, ReadContext& c) {
    SceneObstacle o;
    Reader r(json, at, c.problems);
    o.id = r.text("id", "", true);
    o.name = r.text("name", "");
    if (const Json* shape = r.member("shape", true)) {
        o.shape = readShape(*shape, r.pointerOf("shape"), c, o.extras);
    }
    o.pose = readPose(r);
    o.parent = r.text("parent", "");
    o.visible = r.boolean("visible", true);
    o.enabled = r.boolean("enabled", true);
    o.locked = r.boolean("locked", false);
    if (const Json* roles = r.member("roles")) {
        Reader e(*roles, r.pointerOf("roles"), c.problems);
        o.roles.rhrcOccluder = e.boolean("rhrcOccluder", true);
        o.roles.transmission = e.number("transmission", 0, 0, 1);
        o.roles.collision = e.boolean("collision", true);
        o.roles.frontMask = e.boolean("frontMask", false);
        o.roles.cast3DShadows = e.boolean("cast3DShadows", false);
        c.collect(e);
        keepNested(o.extras, "roles", e);
    }
    o.colour = r.colour("colour", o.colour);
    o.note = r.text("note", "");
    c.collect(r);
    fields::appendExtras(o.extras, r.unknown());
    return o;
}

Json obstacleJson(const SceneObstacle& o) {
    Json j = Json::object();
    j["id"] = o.id;
    j["name"] = o.name;
    j["shape"] = shapeJson(o.shape);
    j["position"] = fields::pointJson(o.pose.position);
    j["rotationDeg"] = o.pose.rotationDeg;
    if (!o.parent.empty()) {
        j["parent"] = o.parent;
    }
    j["visible"] = o.visible;
    j["enabled"] = o.enabled;
    j["locked"] = o.locked;
    j["roles"] = Json{{"rhrcOccluder", o.roles.rhrcOccluder},
                      {"transmission", o.roles.transmission},
                      {"collision", o.roles.collision},
                      {"frontMask", o.roles.frontMask},
                      {"cast3DShadows", o.roles.cast3DShadows}};
    j["colour"] = fields::colourJson(o.colour);
    if (!o.note.empty()) {
        j["note"] = o.note;
    }
    fields::appendExtras(j, o.extras);
    return j;
}

SceneLight readLight(const Json& json, const std::string& at, ReadContext& c) {
    SceneLight l;
    Reader r(json, at, c.problems);
    l.id = r.text("id", "", true);
    l.name = r.text("name", "");
    l.shape = r.choice<SourceShape>(
        "shape", {{"disc", SourceShape::Disc}, {"segment", SourceShape::Segment}, {"box", SourceShape::Box}},
        SourceShape::Disc);
    l.pose = readPose(r);
    l.to = r.point("to", l.to);
    l.radiusM = r.number("radiusM", l.radiusM, 1e-6, big);
    l.halfSize = r.point("halfSize", l.halfSize);
    l.colour = r.colour("colour", l.colour);
    l.intensity = r.number("intensity", l.intensity, 0, big);
    l.directional = r.boolean("directional", false);
    l.apertureDeg = r.number("apertureDeg", l.apertureDeg, 0, 360);
    l.housingM = r.number("housingM", l.housingM, 0, big);
    l.opaque = r.boolean("opaque", false);
    l.enabled = r.boolean("enabled", true);
    l.parent = r.text("parent", "");
    c.collect(r);
    fields::appendExtras(l.extras, r.unknown());
    return l;
}

Json lightJson(const SceneLight& l) {
    Json j = Json::object();
    j["id"] = l.id;
    j["name"] = l.name;
    j["shape"] = sourceShapeName(l.shape);
    j["position"] = fields::pointJson(l.pose.position);
    j["rotationDeg"] = l.pose.rotationDeg;
    if (l.shape == SourceShape::Segment) {
        j["to"] = fields::pointJson(l.to);
    }
    if (l.shape == SourceShape::Box) {
        j["halfSize"] = fields::pointJson(l.halfSize);
    }
    j["radiusM"] = l.radiusM;
    j["colour"] = fields::colourJson(l.colour);
    j["intensity"] = l.intensity;
    j["directional"] = l.directional;
    j["apertureDeg"] = l.apertureDeg;
    j["housingM"] = l.housingM;
    j["opaque"] = l.opaque;
    j["enabled"] = l.enabled;
    if (!l.parent.empty()) {
        j["parent"] = l.parent;
    }
    fields::appendExtras(j, l.extras);
    return j;
}

SceneFog readFog(const Json& json, const std::string& at, ReadContext& c) {
    SceneFog f;
    Reader r(json, at, c.problems);
    f.visible = r.boolean("visible", true);
    f.simulate = r.boolean("simulate", true);
    if (const Json* medium = r.member("medium")) {
        Reader m(*medium, r.pointerOf("medium"), c.problems);
        prkos::aether::MediumSettings& s = f.medium;
        s.wind = m.point("wind", s.wind);
        s.swirl = m.number("swirl", s.swirl, 0, big);
        s.swirlSizeM = m.number("swirlSizeM", s.swirlSizeM, 1e-6, big);
        s.swirlSeconds = m.number("swirlSeconds", s.swirlSeconds, 1e-6, big);
        s.pushFade = m.number("pushFade", s.pushFade, 0, big);
        s.decay = m.number("decay", s.decay, 0, big);
        s.maxDensity = m.number("maxDensity", s.maxDensity, 0, big);
        s.atmosphere = m.number("atmosphere", s.atmosphere, 0, big);
        s.atmosphereGradient = m.number("atmosphereGradient", s.atmosphereGradient, -big, big);
        s.atmosphereReferenceY = m.number("atmosphereReferenceY", s.atmosphereReferenceY, -big, big);
        s.seed = m.unsigned32("seed", s.seed);
        c.collect(m);
        keepNested(f.extras, "medium", m);
    }
    if (const Json* look = r.member("look")) {
        Reader m(*look, r.pointerOf("look"), c.problems);
        prkos::aether::FogLook& l = f.look;
        l.sigmaView = float(m.number("sigmaView", l.sigmaView, 0, big));
        l.depthM = float(m.number("depthM", l.depthM, 0, big));
        l.sigmaPlane = float(m.number("sigmaPlane", l.sigmaPlane, 0, big));
        l.ambient = m.colour("ambient", l.ambient);
        l.scatterColour = m.colour("scatterColour", l.scatterColour);
        l.scatterGain = float(m.number("scatterGain", l.scatterGain, 0, big));
        l.bloomScale = float(m.number("bloomScale", l.bloomScale, 0, big));
        c.collect(m);
        keepNested(f.extras, "look", m);
    }
    c.collect(r);
    fields::appendExtras(f.extras, r.unknown());
    return f;
}

Json fogJson(const SceneFog& f) {
    const prkos::aether::MediumSettings& s = f.medium;
    const prkos::aether::FogLook& l = f.look;
    Json j = Json::object();
    j["visible"] = f.visible;
    j["simulate"] = f.simulate;
    j["medium"] = Json{{"wind", fields::pointJson(s.wind)},
                       {"swirl", s.swirl},
                       {"swirlSizeM", s.swirlSizeM},
                       {"swirlSeconds", s.swirlSeconds},
                       {"pushFade", s.pushFade},
                       {"decay", s.decay},
                       {"maxDensity", s.maxDensity},
                       {"atmosphere", s.atmosphere},
                       {"atmosphereGradient", s.atmosphereGradient},
                       {"atmosphereReferenceY", s.atmosphereReferenceY},
                       {"seed", s.seed}};
    j["look"] = Json{{"sigmaView", fields::floatAsDouble(l.sigmaView)},
                     {"depthM", fields::floatAsDouble(l.depthM)},
                     {"sigmaPlane", fields::floatAsDouble(l.sigmaPlane)},
                     {"ambient", fields::colourJson(l.ambient)},
                     {"scatterColour", fields::colourJson(l.scatterColour)},
                     {"scatterGain", fields::floatAsDouble(l.scatterGain)},
                     {"bloomScale", fields::floatAsDouble(l.bloomScale)}};
    fields::appendExtras(j, f.extras);
    return j;
}

SceneTrack readTrack(const Json& json, const std::string& at, ReadContext& c) {
    SceneTrack t;
    Reader r(json, at, c.problems);
    t.id = r.text("id", "", true);
    t.target = r.choice<TrackTarget>("target",
                                     {{"obstacle", TrackTarget::Obstacle},
                                      {"light", TrackTarget::Light},
                                      {"instance", TrackTarget::Instance},
                                      {"camera", TrackTarget::Camera},
                                      {"fog", TrackTarget::Fog}},
                                     TrackTarget::Obstacle);
    t.object = r.text("object", "");
    t.property = r.choice<TrackProperty>("property",
                                         {{"position", TrackProperty::Position},
                                          {"rotationDeg", TrackProperty::RotationDeg},
                                          {"scale", TrackProperty::Scale},
                                          {"intensity", TrackProperty::Intensity},
                                          {"zoom", TrackProperty::Zoom},
                                          {"atmosphere", TrackProperty::Atmosphere},
                                          {"wind", TrackProperty::Wind},
                                          {"parameter", TrackProperty::Parameter}},
                                         TrackProperty::Position);
    t.parameter = r.text("parameter", "");
    t.loopSeconds = r.number("loopSeconds", 0, 0, big);
    readArray(r, "keys", c, [&](const Json& k, const std::string& kat) {
        TrackKey key;
        Reader kr(k, kat, c.problems);
        key.atSeconds = kr.number("at", 0, 0, big, true);
        if (const Json* v = kr.member("value", true)) {
            if (vectorProperty(t.property)) {
                key.value = kr.point("value", {});
            } else if (v->is_number() && std::isfinite(v->get<double>())) {
                key.value = {v->get<double>(), 0};
            } else {
                kr.problem("value", fields::shortText(*v), "a number");
            }
        }
        key.ease = kr.choice<TrackEase>(
            "ease", {{"linear", TrackEase::Linear}, {"step", TrackEase::Step}, {"smooth", TrackEase::Smooth}},
            TrackEase::Linear);
        key.jump = kr.boolean("jump", false);
        c.collect(kr);
        key.extras = kr.unknown();
        t.keys.push_back(std::move(key));
    });
    c.collect(r);
    fields::appendExtras(t.extras, r.unknown());
    return t;
}

Json trackJson(const SceneTrack& t) {
    Json j = Json::object();
    j["id"] = t.id;
    j["target"] = targetName(t.target);
    if (!t.object.empty()) {
        j["object"] = t.object;
    }
    j["property"] = propertyName(t.property);
    if (t.property == TrackProperty::Parameter) {
        j["parameter"] = t.parameter;
    }
    if (t.loopSeconds > 0) {
        j["loopSeconds"] = t.loopSeconds;
    }
    Json keys = Json::array();
    for (const TrackKey& k : t.keys) {
        Json kj = Json::object();
        kj["at"] = k.atSeconds;
        kj["value"] = vectorProperty(t.property) ? fields::pointJson(k.value) : Json(k.value.x);
        if (k.ease != TrackEase::Linear) {
            kj["ease"] = easeName(k.ease);
        }
        if (k.jump) {
            kj["jump"] = true;
        }
        fields::appendExtras(kj, k.extras);
        keys.push_back(std::move(kj));
    }
    j["keys"] = std::move(keys);
    fields::appendExtras(j, t.extras);
    return j;
}

SceneEvent readEvent(const Json& json, const std::string& at, ReadContext& c) {
    SceneEvent e;
    Reader r(json, at, c.problems);
    e.id = r.text("id", "", true);
    e.atSeconds = r.number("atSeconds", 0, 0, big, true);
    e.kind = r.choice<SceneEventKind>("kind",
                                      {{"start", SceneEventKind::Start},
                                       {"stop", SceneEventKind::Stop},
                                       {"kill", SceneEventKind::Kill},
                                       {"cameraCut", SceneEventKind::CameraCut}},
                                      SceneEventKind::Start);
    e.instance = r.text("instance", "");
    c.collect(r);
    fields::appendExtras(e.extras, r.unknown());
    return e;
}

Json eventJson(const SceneEvent& e) {
    Json j = Json::object();
    j["id"] = e.id;
    j["atSeconds"] = e.atSeconds;
    j["kind"] = eventName(e.kind);
    if (e.kind != SceneEventKind::CameraCut) {
        j["instance"] = e.instance;
    }
    fields::appendExtras(j, e.extras);
    return j;
}

/// Where an id lives in the scene.
struct ObjectRef {
    char kind = 0; ///< 'o' obstacle, 'l' light, 'i' instance.
    int index = -1;
};
std::map<std::string, ObjectRef, std::less<>> objectsById(const PreviewScene& scene) {
    std::map<std::string, ObjectRef, std::less<>> all;
    for (std::size_t i = 0; i < scene.obstacles.size(); ++i) {
        all.emplace(scene.obstacles[i].id, ObjectRef{'o', int(i)});
    }
    for (std::size_t i = 0; i < scene.lights.size(); ++i) {
        all.emplace(scene.lights[i].id, ObjectRef{'l', int(i)});
    }
    for (std::size_t i = 0; i < scene.instances.size(); ++i) {
        all.emplace(scene.instances[i].id, ObjectRef{'i', int(i)});
    }
    return all;
}
const std::string& parentOf(const PreviewScene& scene, ObjectRef r) {
    switch (r.kind) {
    case 'o':
        return scene.obstacles[std::size_t(r.index)].parent;
    case 'l':
        return scene.lights[std::size_t(r.index)].parent;
    default:
        return scene.instances[std::size_t(r.index)].parent;
    }
}
std::string pointerOfObject(ObjectRef r) {
    const char* list = r.kind == 'o' ? "/obstacles/" : r.kind == 'l' ? "/lights/" : "/instances/";
    return list + std::to_string(r.index);
}
} // namespace

SceneReadResult readScene(std::string_view text) {
    Json json;
    try {
        json = Json::parse(text.begin(), text.end());
    } catch (const nlohmann::json::exception& error) {
        SceneReadResult result;
        result.problems.push_back({"", "text that is not JSON (" + std::string(error.what()) + ")",
                                   "a michelson-morley.scene/1 JSON document"});
        return result;
    }
    return readSceneJson(json);
}

SceneReadResult readSceneJson(const Json& json) {
    SceneReadResult result;
    ReadContext c{result.problems, result.unknownFields};
    PreviewScene& s = result.scene;
    Reader r(json, "", result.problems);
    s.schema = r.text("schema", "", true);
    if (r.has("schema") && s.schema != sceneSchema) {
        r.problem("schema", "\"" + s.schema + "\"",
                  "\"" + std::string(sceneSchema) + "\" (no other version is read; nothing migrates it)");
    }
    s.id = r.text("id", "", true);
    s.name = r.text("name", "");
    s.seed = r.unsigned32("seed", s.seed);
    s.stepSeconds = r.number("stepSeconds", s.stepSeconds, 1e-4, 1);
    s.durationSeconds = r.number("durationSeconds", s.durationSeconds, 0, 3600);
    s.marginM = r.number("marginM", s.marginM, 0, 50);
    s.background = r.colour("background", s.background);
    s.scaleNote = r.text("scaleNote", "");
    if (const Json* camera = r.member("camera")) {
        Reader cr(*camera, r.pointerOf("camera"), result.problems);
        s.camera.centre = cr.point("centre", {});
        s.camera.zoom = cr.number("zoom", 1, 1e-3, 1e3);
        if (const Json* v = cr.member("viewport")) {
            if (v->is_array() && v->size() == 2 && (*v)[0].is_number_integer() &&
                (*v)[1].is_number_integer() && (*v)[0].get<int>() > 0 && (*v)[1].get<int>() > 0) {
                s.camera.viewportWidth = (*v)[0].get<int>();
                s.camera.viewportHeight = (*v)[1].get<int>();
            } else {
                cr.problem("viewport", fields::shortText(*v), "[width, height] in pixels, both above 0");
            }
        }
        c.collect(cr);
        keepNested(s.extras, "camera", cr);
    }
    readArray(r, "instances", c,
              [&](const Json& j, const std::string& at) { s.instances.push_back(readInstance(j, at, c)); });
    readArray(r, "obstacles", c,
              [&](const Json& j, const std::string& at) { s.obstacles.push_back(readObstacle(j, at, c)); });
    readArray(r, "lights", c,
              [&](const Json& j, const std::string& at) { s.lights.push_back(readLight(j, at, c)); });
    if (const Json* fog = r.member("fog")) {
        s.fog = readFog(*fog, r.pointerOf("fog"), c);
    }
    readArray(r, "tracks", c,
              [&](const Json& j, const std::string& at) { s.tracks.push_back(readTrack(j, at, c)); });
    readArray(r, "events", c,
              [&](const Json& j, const std::string& at) { s.events.push_back(readEvent(j, at, c)); });
    c.collect(r);
    fields::appendExtras(s.extras, r.unknown());
    if (result.problems.empty()) {
        result.problems = checkScene(s);
    }
    return result;
}

Json sceneJson(const PreviewScene& s) {
    Json j = Json::object();
    j["schema"] = s.schema;
    j["id"] = s.id;
    j["name"] = s.name;
    j["seed"] = s.seed;
    j["stepSeconds"] = s.stepSeconds;
    j["durationSeconds"] = s.durationSeconds;
    j["marginM"] = s.marginM;
    j["background"] = fields::colourJson(s.background);
    if (!s.scaleNote.empty()) {
        j["scaleNote"] = s.scaleNote;
    }
    j["camera"] = Json{{"centre", fields::pointJson(s.camera.centre)},
                       {"zoom", s.camera.zoom},
                       {"viewport", Json::array({s.camera.viewportWidth, s.camera.viewportHeight})}};
    Json list = Json::array();
    for (const SceneInstance& in : s.instances) {
        list.push_back(instanceJson(in));
    }
    j["instances"] = std::move(list);
    list = Json::array();
    for (const SceneObstacle& o : s.obstacles) {
        list.push_back(obstacleJson(o));
    }
    j["obstacles"] = std::move(list);
    list = Json::array();
    for (const SceneLight& l : s.lights) {
        list.push_back(lightJson(l));
    }
    j["lights"] = std::move(list);
    j["fog"] = fogJson(s.fog);
    list = Json::array();
    for (const SceneTrack& t : s.tracks) {
        list.push_back(trackJson(t));
    }
    j["tracks"] = std::move(list);
    list = Json::array();
    for (const SceneEvent& e : s.events) {
        list.push_back(eventJson(e));
    }
    j["events"] = std::move(list);
    fields::appendExtras(j, s.extras);
    return j;
}

std::string writeScene(const PreviewScene& scene) {
    return sceneJson(scene).dump(2) + "\n";
}

std::vector<ReadProblem> checkScene(const PreviewScene& s) {
    std::vector<ReadProblem> problems;
    if (s.id.empty()) {
        problems.push_back({"/id", "\"\"", "a stable id"});
    }
    if (!(s.stepSeconds > 0)) {
        problems.push_back({"/stepSeconds", std::to_string(s.stepSeconds), "seconds above 0"});
    }
    // Ids: one namespace for everything a parent or a track may name.
    std::set<std::string, std::less<>> seen;
    auto unique = [&](const std::string& id, const std::string& at) {
        if (id.empty()) {
            problems.push_back({at + "/id", "\"\"", "a stable id"});
        } else if (!seen.insert(id).second) {
            problems.push_back({at + "/id", "\"" + id + "\"", "an id no other object of the scene has"});
        }
    };
    for (std::size_t i = 0; i < s.obstacles.size(); ++i) {
        unique(s.obstacles[i].id, "/obstacles/" + std::to_string(i));
    }
    for (std::size_t i = 0; i < s.lights.size(); ++i) {
        unique(s.lights[i].id, "/lights/" + std::to_string(i));
    }
    for (std::size_t i = 0; i < s.instances.size(); ++i) {
        unique(s.instances[i].id, "/instances/" + std::to_string(i));
        const SceneInstance& in = s.instances[i];
        const std::string at = "/instances/" + std::to_string(i);
        if (in.effect.empty()) {
            problems.push_back({at + "/effect", "\"\"", "the id of an effect"});
        }
        if (in.repeat.count > 1 && !(in.repeat.intervalSeconds > 0)) {
            problems.push_back({at + "/repeat/intervalSeconds", std::to_string(in.repeat.intervalSeconds),
                                "seconds above 0 between repeated starts"});
        }
        if (in.end != EndRule::Natural && !(in.endSeconds >= 0)) {
            problems.push_back({at + "/end/seconds", std::to_string(in.endSeconds), "seconds from 0"});
        }
    }
    std::set<std::string, std::less<>> trackIds, eventIds;
    for (std::size_t i = 0; i < s.tracks.size(); ++i) {
        if (!trackIds.insert(s.tracks[i].id).second || s.tracks[i].id.empty()) {
            problems.push_back({"/tracks/" + std::to_string(i) + "/id", "\"" + s.tracks[i].id + "\"",
                                "an id no other track has"});
        }
    }
    for (std::size_t i = 0; i < s.events.size(); ++i) {
        if (!eventIds.insert(s.events[i].id).second || s.events[i].id.empty()) {
            problems.push_back({"/events/" + std::to_string(i) + "/id", "\"" + s.events[i].id + "\"",
                                "an id no other event has"});
        }
    }

    // Shapes: their own local messages, at their fields.
    for (std::size_t i = 0; i < s.obstacles.size(); ++i) {
        for (const ShapeIssue& issue : checkShape(s.obstacles[i].shape)) {
            if (issue.error) {
                problems.push_back({"/obstacles/" + std::to_string(i) + "/shape/" + issue.field,
                                    issue.message, "a valid shape"});
            }
        }
    }

    // Parents: they must exist, and no chain may come back to where it began.
    const auto byId = objectsById(s);
    for (const auto& [id, ref] : byId) {
        const std::string& parent = parentOf(s, ref);
        if (parent.empty()) {
            continue;
        }
        if (byId.find(parent) == byId.end()) {
            problems.push_back({pointerOfObject(ref) + "/parent", "\"" + parent + "\"",
                                "the id of an obstacle, a light or an instance of this scene"});
            continue;
        }
        std::set<std::string, std::less<>> chain{id};
        std::string at = parent;
        while (!at.empty()) {
            if (!chain.insert(at).second) {
                problems.push_back({pointerOfObject(ref) + "/parent",
                                    "\"" + parent + "\" (a loop of parents)", "a parent chain that ends"});
                break;
            }
            const auto next = byId.find(at);
            at = next == byId.end() ? std::string() : parentOf(s, next->second);
        }
    }

    // Tracks: what they animate must exist and have that property.
    for (std::size_t i = 0; i < s.tracks.size(); ++i) {
        const SceneTrack& t = s.tracks[i];
        const std::string at = "/tracks/" + std::to_string(i);
        bool fits = false;
        switch (t.target) {
        case TrackTarget::Obstacle:
            fits = t.property == TrackProperty::Position || t.property == TrackProperty::RotationDeg;
            if (obstacleIndex(s, t.object) < 0) {
                problems.push_back({at + "/object", "\"" + t.object + "\"", "the id of an obstacle"});
            }
            break;
        case TrackTarget::Light:
            fits = t.property == TrackProperty::Position || t.property == TrackProperty::RotationDeg ||
                   t.property == TrackProperty::Intensity;
            if (lightIndex(s, t.object) < 0) {
                problems.push_back({at + "/object", "\"" + t.object + "\"", "the id of a light"});
            }
            break;
        case TrackTarget::Instance:
            fits = t.property == TrackProperty::Position || t.property == TrackProperty::RotationDeg ||
                   t.property == TrackProperty::Scale ||
                   (t.property == TrackProperty::Parameter && !t.parameter.empty());
            if (instanceIndex(s, t.object) < 0) {
                problems.push_back({at + "/object", "\"" + t.object + "\"", "the id of an instance"});
            }
            break;
        case TrackTarget::Camera:
            fits = t.property == TrackProperty::Position || t.property == TrackProperty::Zoom;
            break;
        case TrackTarget::Fog:
            fits = t.property == TrackProperty::Atmosphere || t.property == TrackProperty::Wind;
            break;
        }
        if (!fits) {
            problems.push_back({at + "/property", std::string("\"") + propertyName(t.property) + "\"",
                                std::string("a property a ") + targetName(t.target) + " has"});
        }
        if (t.keys.empty()) {
            problems.push_back({at + "/keys", "[]", "at least one key"});
        }
        for (std::size_t k = 1; k < t.keys.size(); ++k) {
            if (t.keys[k].atSeconds < t.keys[k - 1].atSeconds) {
                problems.push_back({at + "/keys/" + std::to_string(k) + "/at",
                                    std::to_string(t.keys[k].atSeconds), "keys in time order"});
            }
        }
    }
    for (std::size_t i = 0; i < s.events.size(); ++i) {
        const SceneEvent& e = s.events[i];
        if (e.kind != SceneEventKind::CameraCut && instanceIndex(s, e.instance) < 0) {
            problems.push_back({"/events/" + std::to_string(i) + "/instance", "\"" + e.instance + "\"",
                                "the id of an instance"});
        }
    }
    return problems;
}

std::uint32_t instanceSeed(const PreviewScene& scene, const SceneInstance& instance) {
    return instance.seed ? *instance.seed : derivedSeed(scene.seed, instance.id);
}

std::uint32_t activationSeed(std::uint32_t seed, int activation) {
    return activation <= 0 ? seed : prkos::aether::instanceSeed(seed, std::uint32_t(activation));
}

bool hasObject(const PreviewScene& scene, std::string_view id) {
    return obstacleIndex(scene, id) >= 0 || lightIndex(scene, id) >= 0 || instanceIndex(scene, id) >= 0;
}

int obstacleIndex(const PreviewScene& scene, std::string_view id) {
    for (std::size_t i = 0; i < scene.obstacles.size(); ++i) {
        if (scene.obstacles[i].id == id) {
            return int(i);
        }
    }
    return -1;
}
int lightIndex(const PreviewScene& scene, std::string_view id) {
    for (std::size_t i = 0; i < scene.lights.size(); ++i) {
        if (scene.lights[i].id == id) {
            return int(i);
        }
    }
    return -1;
}
int instanceIndex(const PreviewScene& scene, std::string_view id) {
    for (std::size_t i = 0; i < scene.instances.size(); ++i) {
        if (scene.instances[i].id == id) {
            return int(i);
        }
    }
    return -1;
}

std::string uniqueId(const PreviewScene& scene, std::string_view base) {
    std::string stem(base.empty() ? "object" : base);
    // "wall-2" duplicated again becomes "wall-3", not "wall-2-2".
    const auto dash = stem.rfind('-');
    if (dash != std::string::npos && dash + 1 < stem.size() &&
        std::all_of(stem.begin() + long(dash) + 1, stem.end(), [](char c) { return c >= '0' && c <= '9'; })) {
        stem.resize(dash);
    }
    if (!hasObject(scene, base) && !base.empty()) {
        return std::string(base);
    }
    for (int n = 2;; ++n) {
        const std::string candidate = stem + "-" + std::to_string(n);
        if (!hasObject(scene, candidate)) {
            return candidate;
        }
    }
}

std::string duplicateObstacle(PreviewScene& scene, std::string_view id, WorldPoint offset) {
    const int i = obstacleIndex(scene, id);
    if (i < 0) {
        return {};
    }
    SceneObstacle copy = scene.obstacles[std::size_t(i)];
    copy.id = uniqueId(scene, copy.id);
    copy.pose.position = {copy.pose.position.x + offset.x, copy.pose.position.y + offset.y};
    const std::string made = copy.id;
    scene.obstacles.insert(scene.obstacles.begin() + i + 1, std::move(copy));
    return made;
}

std::string duplicateLight(PreviewScene& scene, std::string_view id, WorldPoint offset) {
    const int i = lightIndex(scene, id);
    if (i < 0) {
        return {};
    }
    SceneLight copy = scene.lights[std::size_t(i)];
    copy.id = uniqueId(scene, copy.id);
    copy.pose.position = {copy.pose.position.x + offset.x, copy.pose.position.y + offset.y};
    const std::string made = copy.id;
    scene.lights.insert(scene.lights.begin() + i + 1, std::move(copy));
    return made;
}

std::string duplicateInstance(PreviewScene& scene, std::string_view id, WorldPoint offset) {
    const int i = instanceIndex(scene, id);
    if (i < 0) {
        return {};
    }
    SceneInstance copy = scene.instances[std::size_t(i)];
    copy.id = uniqueId(scene, copy.id);
    copy.seed.reset(); // a copy gets its own derived seed, or it would replay the original exactly
    copy.pose.position = {copy.pose.position.x + offset.x, copy.pose.position.y + offset.y};
    const std::string made = copy.id;
    scene.instances.insert(scene.instances.begin() + i + 1, std::move(copy));
    return made;
}

int instancesUsing(const PreviewScene& scene, std::string_view effectId) {
    return int(std::count_if(scene.instances.begin(), scene.instances.end(),
                             [&](const SceneInstance& in) { return in.effect == effectId; }));
}

PreviewScene soloScene(const PreviewScene& base, std::string_view effectId) {
    PreviewScene solo = base;
    solo.instances.clear();
    solo.events.clear();
    std::erase_if(solo.tracks, [](const SceneTrack& t) { return t.target == TrackTarget::Instance; });
    // Obstacles and lights attached to instances that are gone stay where their own pose puts them.
    for (SceneObstacle& o : solo.obstacles) {
        if (instanceIndex(base, o.parent) >= 0) {
            o.parent.clear();
        }
    }
    for (SceneLight& l : solo.lights) {
        if (instanceIndex(base, l.parent) >= 0) {
            l.parent.clear();
        }
    }
    SceneInstance only;
    only.id = "solo";
    only.effect = std::string(effectId);
    solo.instances.push_back(std::move(only));
    return solo;
}

PreviewScene newScene(std::string id, std::string name) {
    PreviewScene scene;
    scene.id = std::move(id);
    scene.name = std::move(name);
    scene.scaleNote = "1 m grid";
    return scene;
}

WorldPoint sampleTrack(const SceneTrack& track, double seconds) {
    const std::vector<TrackKey>& keys = track.keys;
    if (keys.empty()) {
        return {};
    }
    double t = seconds;
    if (track.loopSeconds > 0) {
        t = std::fmod(t, track.loopSeconds);
        t = t < 0 ? t + track.loopSeconds : t;
    }
    if (t <= keys.front().atSeconds) {
        return keys.front().value;
    }
    if (t >= keys.back().atSeconds) {
        return keys.back().value;
    }
    std::size_t i = 0;
    while (i + 1 < keys.size() && keys[i + 1].atSeconds <= t) {
        ++i;
    }
    const TrackKey& a = keys[i];
    const TrackKey& b = keys[i + 1];
    const double span = b.atSeconds - a.atSeconds;
    if (a.ease == TrackEase::Step || b.jump || !(span > 0)) {
        return a.value; // a jump holds until its key, then the value is there at once
    }
    double f = (t - a.atSeconds) / span;
    if (a.ease == TrackEase::Smooth) {
        f = f * f * (3 - 2 * f);
    }
    return {a.value.x + (b.value.x - a.value.x) * f, a.value.y + (b.value.y - a.value.y) * f};
}

bool trackJumps(const SceneTrack& track, double fromSeconds, double toSeconds) {
    for (const TrackKey& k : track.keys) {
        if (!k.jump) {
            continue;
        }
        if (track.loopSeconds > 0) {
            const auto first = std::int64_t(std::floor(fromSeconds / track.loopSeconds));
            const auto last = std::int64_t(std::floor(toSeconds / track.loopSeconds));
            for (std::int64_t p = first; p <= last; ++p) {
                const double t = double(p) * track.loopSeconds + k.atSeconds;
                if (t > fromSeconds && t <= toSeconds) {
                    return true;
                }
            }
        } else if (k.atSeconds > fromSeconds && k.atSeconds <= toSeconds) {
            return true;
        }
    }
    return false;
}

SceneState sceneStateAt(const PreviewScene& scene, double seconds) {
    SceneState state;
    state.seconds = seconds;
    state.camera = scene.camera;
    state.medium = scene.fog.medium;
    std::vector<ScenePose> obstacleLocal, lightLocal, instanceLocal;
    for (const SceneObstacle& o : scene.obstacles) {
        obstacleLocal.push_back(o.pose);
    }
    for (const SceneLight& l : scene.lights) {
        lightLocal.push_back(l.pose);
        state.lightIntensity.push_back(l.intensity);
    }
    for (const SceneInstance& in : scene.instances) {
        instanceLocal.push_back(in.pose);
        state.instanceScale.push_back(in.scale);
    }

    // Tracks replace the local value they animate.
    for (const SceneTrack& t : scene.tracks) {
        if (t.keys.empty()) {
            continue;
        }
        const WorldPoint v = sampleTrack(t, seconds);
        ScenePose* pose = nullptr;
        if (t.target == TrackTarget::Obstacle) {
            const int i = obstacleIndex(scene, t.object);
            pose = i >= 0 ? &obstacleLocal[std::size_t(i)] : nullptr;
        } else if (t.target == TrackTarget::Light) {
            const int i = lightIndex(scene, t.object);
            pose = i >= 0 ? &lightLocal[std::size_t(i)] : nullptr;
            if (i >= 0 && t.property == TrackProperty::Intensity) {
                state.lightIntensity[std::size_t(i)] = std::max(0., v.x);
            }
        } else if (t.target == TrackTarget::Instance) {
            const int i = instanceIndex(scene, t.object);
            pose = i >= 0 ? &instanceLocal[std::size_t(i)] : nullptr;
            if (i >= 0 && t.property == TrackProperty::Scale) {
                state.instanceScale[std::size_t(i)] = std::max(1e-6, v.x);
            }
            if (i >= 0 && t.property == TrackProperty::Parameter) {
                state.parameters.push_back({i, {t.parameter, v.x}});
            }
        } else if (t.target == TrackTarget::Camera) {
            if (t.property == TrackProperty::Position) {
                state.camera.centre = v;
            } else if (t.property == TrackProperty::Zoom) {
                state.camera.zoom = std::max(1e-3, v.x);
            }
        } else if (t.target == TrackTarget::Fog) {
            if (t.property == TrackProperty::Atmosphere) {
                state.medium.atmosphere = std::max(0., v.x);
            } else if (t.property == TrackProperty::Wind) {
                state.medium.wind = v;
            }
        }
        if (pose && t.property == TrackProperty::Position) {
            pose->position = v;
        } else if (pose && t.property == TrackProperty::RotationDeg) {
            pose->rotationDeg = v.x;
        }
    }

    // Parents: world = parent's world composed with the local pose. Loops (refused by checkScene) are cut.
    const auto byId = objectsById(scene);
    std::map<std::pair<char, int>, ScenePose> done;
    std::set<std::pair<char, int>> visiting;
    std::function<ScenePose(ObjectRef)> world = [&](ObjectRef r) -> ScenePose {
        const auto key = std::make_pair(r.kind, r.index);
        if (const auto it = done.find(key); it != done.end()) {
            return it->second;
        }
        const ScenePose local = r.kind == 'o'   ? obstacleLocal[std::size_t(r.index)]
                                : r.kind == 'l' ? lightLocal[std::size_t(r.index)]
                                                : instanceLocal[std::size_t(r.index)];
        ScenePose result = local;
        const std::string& parent = parentOf(scene, r);
        const auto p = byId.find(parent);
        if (!parent.empty() && p != byId.end() && visiting.insert(key).second) {
            result = composePose(world(p->second), local);
            visiting.erase(key);
        }
        done[key] = result;
        return result;
    };
    for (std::size_t i = 0; i < scene.obstacles.size(); ++i) {
        state.obstacles.push_back(world({'o', int(i)}));
    }
    for (std::size_t i = 0; i < scene.lights.size(); ++i) {
        state.lights.push_back(world({'l', int(i)}));
    }
    for (std::size_t i = 0; i < scene.instances.size(); ++i) {
        state.instances.push_back(world({'i', int(i)}));
    }
    return state;
}

std::int64_t stepOfSeconds(double seconds, double stepSeconds) {
    if (!(seconds > 0) || !(stepSeconds > 0)) {
        return 0;
    }
    // A moment that lies on a step boundary within rounding belongs to the step it starts.
    return std::int64_t(std::floor(seconds / stepSeconds + 1e-9));
}

std::vector<ScheduledAction> sceneSchedule(const PreviewScene& scene, std::int64_t endStep) {
    std::vector<ScheduledAction> actions;
    const double dt = scene.stepSeconds;
    auto add = [&](ScheduledAction a) {
        a.step = stepOfSeconds(a.atSeconds, dt);
        if (a.step < endStep) {
            actions.push_back(std::move(a));
        }
    };
    for (std::size_t i = 0; i < scene.instances.size(); ++i) {
        const SceneInstance& in = scene.instances[i];
        // Every start of the instance, ordered by time and then by a key that does not depend on rows:
        // the activation ordinals (and so the activations' seeds) stay put when the document is reordered.
        std::vector<std::tuple<double, std::string, std::string>> starts;
        if (in.startSeconds) {
            for (int n = 0; n < std::clamp(in.repeat.count, 1, maxRepeats); ++n) {
                starts.emplace_back(*in.startSeconds + n * in.repeat.intervalSeconds, "",
                                    "instance " + in.id);
            }
        }
        for (const SceneEvent& e : scene.events) {
            if (e.kind == SceneEventKind::Start && e.instance == in.id) {
                starts.emplace_back(e.atSeconds, e.id, "event " + e.id);
            }
        }
        std::sort(starts.begin(), starts.end());
        for (std::size_t n = 0; n < starts.size(); ++n) {
            const double at = std::get<0>(starts[n]);
            add({ScheduledAction::Kind::Start, 0, at, int(i), int(n), std::get<2>(starts[n])});
            if (in.end != EndRule::Natural) {
                add({in.end == EndRule::StopAt ? ScheduledAction::Kind::Stop : ScheduledAction::Kind::Kill, 0,
                     at + in.endSeconds, int(i), int(n), "end rule " + in.id + "#" + std::to_string(n)});
            }
        }
    }
    for (const SceneEvent& e : scene.events) {
        if (e.kind == SceneEventKind::Stop || e.kind == SceneEventKind::Kill) {
            const int i = instanceIndex(scene, e.instance);
            if (i >= 0) {
                add({e.kind == SceneEventKind::Stop ? ScheduledAction::Kind::Stop
                                                    : ScheduledAction::Kind::Kill,
                     0, e.atSeconds, i, -1, "event " + e.id});
            }
        } else if (e.kind == SceneEventKind::CameraCut) {
            add({ScheduledAction::Kind::CameraCut, 0, e.atSeconds, -1, -1, "event " + e.id});
        }
    }
    auto idOf = [&](const ScheduledAction& a) -> std::string_view {
        return a.instance >= 0 ? std::string_view(scene.instances[std::size_t(a.instance)].id)
                               : std::string_view();
    };
    std::stable_sort(actions.begin(), actions.end(), [&](const ScheduledAction& a, const ScheduledAction& b) {
        return std::make_tuple(a.step, a.atSeconds, idOf(a), a.activation, int(a.kind),
                               std::string_view(a.source)) < std::make_tuple(b.step, b.atSeconds, idOf(b),
                                                                             b.activation, int(b.kind),
                                                                             std::string_view(b.source));
    });
    return actions;
}
} // namespace michelsonMorley
