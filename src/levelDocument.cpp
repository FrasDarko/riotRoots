#include "riot/levelDocument.hpp"
#include <algorithm>
#include <cmath>
#include <codecvt>
#include <fstream>
#include <limits>
#include <locale>
#include <nlohmann/json.hpp>
#include <stdexcept>

namespace riot {
organic::Id idFromText(const std::string& text) {
    return std::wstring_convert<std::codecvt_utf8_utf16<char16_t>, char16_t>{}.from_bytes(text);
}
namespace {
using Json = nlohmann::json;
using organic::Id;
void ensure(bool test, std::string message) {
    if (!test) {
        throw std::invalid_argument(std::move(message));
    }
}
Id owner(const Json& object) {
    return idFromText(object.at("id").get<std::string>());
}
std::uint32_t seedValue(const Json& value) {
    ensure(value.is_number_unsigned() && value.get<std::uint64_t>() <= UINT32_MAX,
           "Seed must be an unsigned 32-bit integer");
    return value.get<std::uint32_t>();
}
void validateMorphology(const TerrainMorphology& prefs) {
    for (auto axis : morphologyAxes) {
        const double value = prefs.*axis.value;
        ensure(value >= 0. && value <= 1., std::string("Invalid terrain morphology: ") + axis.key);
    }
}
std::optional<TerrainMorphology> readMorphology(const Json& parent, const char* key) {
    if (!parent.contains(key)) {
        return {};
    }
    const auto& record = parent.at(key);
    ensure(record.is_object(), "Expected terrain morphology object");
    TerrainMorphology prefs;
    for (auto axis : morphologyAxes) {
        prefs.*axis.value = record.value(axis.key, prefs.*axis.value);
    }
    if (record.contains("interpretation")) {
        prefs.interpretation = seedValue(record.at("interpretation"));
    }
    validateMorphology(prefs);
    return prefs;
}
void writeMorphology(Json& parent, const char* key, const std::optional<TerrainMorphology>& prefs) {
    if (!prefs) {
        parent.erase(key);
        return;
    }
    auto& record = parent[key];
    for (auto axis : morphologyAxes) {
        record[axis.key] = (*prefs).*axis.value;
    }
    record["interpretation"] = prefs->interpretation;
}
WorldPoint point(const Json& value) {
    return {value.at("x").get<double>(), value.at("y").get<double>()};
}
organic::Bounds bounds(const Json& value) {
    return {value.at("left"), value.at("right"), value.at("top"), value.at("bottom")};
}
const Json& array(const Json& object, const char* name) {
    static const Json empty = Json::array();
    if (!object.contains(name)) {
        return empty;
    }
    const auto& result = object.at(name);
    ensure(result.is_array(), std::string(name) + " must be an array");
    return result;
}
bool activeReservation(const Json& value) {
    const auto kind = value.at("kind").get<std::string>();
    return kind == "GameplayClearance" || kind == "MechanismReservedSpace";
}
void collectOwners(const Json& object, std::set<Id>& ids) {
    if (object.is_object() && object.contains("id") && object.at("id").is_string()) {
        ids.insert(owner(object));
    }
    if (object.is_structured()) {
        for (const auto& value : object) {
            collectOwners(value, ids);
        }
    }
}
Json parseObject(std::string_view text) {
    // Reject ambiguous input before the JSON DOM can replace an earlier property with the same name.
    std::vector<std::set<std::string>> keys;
    return Json::parse(text, [&](int, Json::parse_event_t event, Json& value) {
        if (event == Json::parse_event_t::object_start) {
            keys.emplace_back();
        } else if (event == Json::parse_event_t::key) {
            ensure(keys.back().insert(value.get<std::string>()).second, "Duplicate JSON property");
        } else if (event == Json::parse_event_t::object_end) {
            keys.pop_back();
        }
        return true;
    });
}
// Inactive records keep both their contents and relative order. An active owner disappears only on deletion.
template <class Records, class Active, class Update>
void patchRecords(Json& object, const char* key, const Records& records, Active active, Update update) {
    if (!object.contains(key) && records.empty()) {
        return;
    }
    const auto& original = array(object, key);
    std::map<Id, const Json*> originals;
    for (const auto& item : original) {
        if (active(item)) {
            originals.emplace(owner(item), &item);
        }
    }
    // Keep opaque records in their slots and emit active records in the current typed order.
    // Original fields always follow their stable owner even when an API caller reorders the array.
    Json output = Json::array();
    auto next = records.begin();
    auto append = [&] {
        const auto found = originals.find(next->id);
        Json value = found == originals.end() ? Json{{"id", idText(next->id)}} : *found->second;
        update(value, *next);
        output.push_back(std::move(value));
        ++next;
    };
    for (const auto& item : original) {
        if (!active(item)) {
            output.push_back(item);
        } else if (next != records.end()) {
            append();
        }
    }
    while (next != records.end()) {
        append();
    }
    object[key] = std::move(output);
}
} // namespace
std::string idText(const organic::Id& id) {
    return std::wstring_convert<std::codecvt_utf8_utf16<char16_t>, char16_t>{}.to_bytes(id);
}
organic::Id LevelDocument::allocateId(std::string_view prefix) {
    auto used = [&](const Id& id) {
        auto has = [&](const auto& group) {
            return std::any_of(group.begin(), group.end(), [&](const auto& item) { return item.id == id; });
        };
        return retainedIds.contains(id) || has(authored.paths) || has(authored.anchors) ||
               has(authored.reservations) || has(regions) || has(beds) || has(placedMounts);
    };
    for (;;) {
        ensure(nextId < UINT64_MAX, "Object ID range exhausted");
        auto id = idFromText(std::string(prefix) + "-" + std::to_string(nextId++));
        if (!used(id)) {
            return id;
        }
    }
}
void LevelDocument::editVertex(const Id& owner, size_t index, std::optional<WorldPoint> position) {
    auto path = std::find_if(authored.paths.begin(), authored.paths.end(),
                             [&](const auto& p) { return p.id == owner; });
    ensure(path != authored.paths.end() && index <= path->points.size(), "Unknown surface vertex");
    ensure(position || (index < path->points.size() && path->points.size() > 2),
           "A surface needs two vertices");
    auto& links = vertexSources[owner];
    if (links.empty()) {
        for (size_t i = 0; i < path->points.size(); ++i) {
            links.emplace_back(i);
        }
    }
    if (position) {
        path->points.insert(path->points.begin() + index, *position);
        links.insert(links.begin() + index, std::nullopt);
    } else {
        path->points.erase(path->points.begin() + index);
        links.erase(links.begin() + index);
    }
}
bool LevelDocument::canVarySurface(const Id& id) const {
    if (preservedFields.empty()) {
        return true;
    }
    const auto protectedOwner = "elementOverrides." + idText(id);
    return std::none_of(preservedFields.begin(), preservedFields.end(), [&](const auto& field) {
        return field == "Unsupported structural override table" || field == protectedOwner;
    });
}
std::string LevelDocument::ownerName(const organic::Id& id) const {
    const auto it = names.find(id);
    return it == names.end() ? idText(id) : it->second;
}
SurfaceGenerator LevelDocument::generatorFor(const Id& id) const {
    const auto it = settings.find(id);
    if (it != settings.end() && it->second.generator) {
        return *it->second.generator;
    }
    return geological ? SurfaceGenerator::Geological : SurfaceGenerator::Industrial;
}
void LevelDocument::validate() const {
    if (morphology) {
        validateMorphology(*morphology);
    }
    if (brushMorphology) {
        validateMorphology(*brushMorphology);
    }
    ensure(std::abs(bedrockY) < 1e6, "Invalid geological bedrock elevation");
    ensure(std::isfinite(foundationY) && std::abs(foundationY) <= 1000000, "Invalid survey datum");
    // The core owns the metric and identity checks. Its budget applies to each connected island.
    organic::validateGeometry(authored, false);
    for (const auto& entry : fieldCorrections) {
        ensure(canCorrectField(entry.first), "The original field correction uses an unsupported format");
    }
    for (const auto& [id, choice] : fieldChoices) {
        ensure(hasArchitecture() && !opaqueChoices && !opaqueChoiceIds.contains(id) &&
                   !(choice.suppressOpening && !choice.lockedRole.empty()),
               "Unsupported or conflicting field choice");
    }
    std::set<Id> ids;
    for (const auto& p : authored.paths) {
        ids.insert(p.id);
    }
    for (const auto& [id, options] : settings) {
        if (options.lockedDefaults) {
            validateMorphology(*options.lockedDefaults);
        }
        ensure(options.formationLocked || (!options.lockedDefaults && !options.lockedSeed),
               "Unexpected unlocked formation settings");
        if (options.morphology) {
            validateMorphology(*options.morphology);
        }
        ensure(!options.variant || canVarySurface(id),
               "The source structural override uses an unsupported format");
        ensure(ids.contains(id) && options.roundingM >= 0 && options.roundingM <= 6 &&
                   (!options.seed || *options.seed <= 999999),
               "Invalid surface settings");
    }
    for (const auto& a : authored.anchors) {
        ids.insert(a.id);
    }
    std::set<Id> reservations;
    for (const auto& r : authored.reservations) {
        ids.insert(r.id);
        reservations.insert(r.id);
        ensure(r.bounds.right - r.bounds.left >= minimumPointSpacingM &&
                   r.bounds.bottom - r.bounds.top >= minimumPointSpacingM,
               "Reserved space must be at least 0.025 m on each axis");
    }
    for (const auto& [id, layer] : reservationLayers) {
        ensure(reservations.contains(id) && (layer == "gameplay" || layer == "background" ||
                                             layer == "background-architecture" || layer == "foreground"),
               "Invalid reservation owner or depth layer");
    }
    for (const auto& region : regions) {
        const auto& b = region.bounds;
        ensure(!region.id.empty() && ids.insert(region.id).second && std::isfinite(b.left) &&
                   std::isfinite(b.right) && std::isfinite(b.top) && std::isfinite(b.bottom) &&
                   b.right - b.left >= minimumPointSpacingM && b.bottom - b.top >= minimumPointSpacingM,
               "Invalid or duplicate functional region");
        if (region.envelope) {
            const auto& design = *region.envelope;
            ensure(design.organicStrength >= 0 && design.organicStrength <= 1,
                   "Organic strength must be between zero and one");
            ensure(design.depthM >= 0 && design.depthM <= 16, "Room depth must be between zero and 16 m");
            std::set<std::pair<Id, std::string>> joints;
            for (const auto& joint : design.passages) {
                ensure(!joint.peer.empty() && joint.peer != region.id &&
                           (joint.side == "right" || joint.side == "floor") && joint.clearanceM > 0. &&
                           joint.clearanceM <= 100. && joints.emplace(joint.peer, joint.side).second,
                       "Invalid or duplicate room passage intent");
            }
            for (const auto& [side, edit] : design.boundaries) {
                ensure(side == "left" || side == "right" || side == "floor" || side == "roof" ||
                           side == "rear",
                       "Unknown architectural boundary");
                ensure((edit.expansionM == -1. ||
                        (edit.expansionM >= 0. && edit.expansionM <= architecture::organicReachM)) &&
                           (edit.junctionM == -1. || (edit.junctionM >= 0 && edit.junctionM <= 64.)),
                       "Invalid local cast expansion or junction length");
                ensure(std::abs(edit.riseM) <= 64 && std::abs(edit.bowM) <= 64 && edit.thicknessM >= 0 &&
                           edit.thicknessM <= 3 && std::abs(edit.openingOffsetM) <= 100 &&
                           edit.openingSizeM >= 0 && edit.openingSizeM <= 100,
                       "Room boundary dimensions outside metric range");
                ensure(edit.opening == "auto" || edit.opening == "closed" || edit.opening == "passage" ||
                           edit.opening == "open-window" || edit.opening == "glazed" ||
                           edit.opening == "shaft" ||
                           ((side == "left" || side == "right") && edit.opening == "absent"),
                       "Unknown room opening treatment");
                ensure(edit.lockedProfile.empty() ||
                           (edit.lockedProfile.size() >= 2 && edit.lockedProfile.size() <= 1024),
                       "Invalid boundary lock");
                ensure(!edit.lockOrigin ||
                           (!edit.lockedProfile.empty() && std::isfinite(edit.lockOrigin->x) &&
                            std::isfinite(edit.lockOrigin->y)),
                       "Invalid profile lock origin");
                double last = -INFINITY;
                for (auto p : edit.lockedProfile) {
                    const double along = side == "left" || side == "right" ? p.y : p.x;
                    ensure(std::abs(p.x) < 1e6 && std::abs(p.y) < 1e6 && along > last,
                           "Invalid locked profile");
                    last = along;
                }
            }
        }
    }
    for (const auto& bed : beds) {
        ensure(!bed.id.empty() && ids.insert(bed.id).second && std::abs(bed.left) < 1e6 &&
                   std::abs(bed.right) < 1e6 && std::abs(bed.top) < 1e6 && bed.left < bed.right &&
                   std::isfinite(bed.depth) && bed.depth > 0,
               "Invalid or duplicate foundation bed");
    }
    for (const auto& m : placedMounts) {
        ensure(!m.id.empty() && ids.insert(m.id).second && std::abs(m.position.x) < 1e6 &&
                   std::abs(m.position.y) < 1e6,
               "Invalid or duplicate module socket");
    }
}
LevelDocument LevelDocument::parse(std::string_view json) {
    const auto raw = parseObject(json);
    ensure(raw.is_object(), "Expected a Foundry level object");
    ensure(raw.at("version").is_number_integer() && raw.at("version") == GeneratorVersions::document,
           "Unsupported level version (expected 3)");
    ensure(raw.at("units") == "m", "Unsupported coordinate units (expected m)");
    const auto& generation = raw.at("generation");
    ensure(generation.at("structure") == std::string(GeneratorVersions::structure),
           "Unsupported structural generator (expected 4.2)");
    LevelDocument doc;
    if (raw.contains("architecturalSkinsV1")) {
        const auto& skins = raw.at("architecturalSkinsV1");
        doc.skins.assign(SkinScope::Document, {}, skins.value("default", std::string{}));
        for (auto [key, scope] : {std::pair{"buildings", SkinScope::Building},
                                  {"rooms", SkinScope::Room},
                                  {"elements", SkinScope::Element}}) {
            if (skins.contains(key)) {
                ensure(skins.at(key).is_object(), "Expected an architectural skin override map");
                for (const auto& [id, name] : skins.at(key).items()) {
                    doc.skins.assign(scope, idFromText(id), name.get<std::string>());
                }
            }
        }
    }
    doc.versions.space = generation.at("space").get<std::string>();
    doc.versions.assets = generation.at("assets").get<std::string>();
    doc.versions.architecture = generation.value("architecture", std::string("none"));
    if (generation.contains("geology")) {
        ensure(generation.at("geology") == "contour-1", "Unsupported geological generator");
        doc.geological = true;
    }
    if (generation.contains("geologicalComposition")) {
        ensure(generation.at("geologicalComposition") == 2, "Unsupported geological composition version");
    }
    doc.morphology = readMorphology(generation, "terrainMorphology");
    doc.brushMorphology = readMorphology(generation, "surfaceBrushMorphology");
    doc.bedrockY = generation.value("bedrockY", 12.);
    doc.source = std::make_shared<const std::string>(json);
    collectOwners(raw, doc.retainedIds);
    // Older files may omit the allocation cursor. A saved, currently absent room or column still
    // owns its historical field key; a newly drawn owner must never acquire that correction by accident.
    for (const auto* name : {"organicFields", "nativeFieldChoicesV1"}) {
        if (!raw.contains(name) || !raw.at(name).is_object()) {
            continue;
        }
        for (const auto& record : raw.at(name).items()) {
            const auto field = Json::parse(record.key(), nullptr, false);
            if (!field.is_array() || field.size() != 3 || !field[0].is_string()) {
                continue;
            }
            const auto host = Json::parse(field[0].get<std::string>(), nullptr, false);
            if (host.is_array() && !host.empty() && host[0].is_string()) {
                doc.retainedIds.insert(idFromText(host[0]));
            }
            for (size_t axis = 1; axis < 3; ++axis) {
                if (!field[axis].is_string()) {
                    continue;
                }
                const auto key = field[axis].get<std::string>();
                doc.retainedIds.insert(idFromText(key));
                // Synthetic deck/foundation seats additionally name their physical receiver.
                const auto seat = Json::parse(key, nullptr, false);
                if (seat.is_array() && seat.size() > 1 && seat[1].is_string()) {
                    doc.retainedIds.insert(idFromText(seat[1]));
                }
            }
        }
    }
    doc.authored.seed = seedValue(generation.at("seed"));
    if (raw.contains("nextObjectId")) {
        ensure(raw.at("nextObjectId").is_number_unsigned(), "Invalid next object ID");
        doc.nextId = raw.at("nextObjectId");
    }
    ensure(raw.contains("paths"), "Missing paths array");
    const auto overrides = raw.value("elementOverrides", Json::object());
    if (!overrides.is_object()) {
        doc.preservedFields.push_back("Unsupported structural override table");
    } else {
        for (const auto& [key, record] : overrides.items()) {
            doc.retainedIds.insert(idFromText(key));
            if (!record.is_object() ||
                (record.contains("variant") &&
                 (!record["variant"].is_number_unsigned() || record["variant"] > UINT32_MAX))) {
                doc.preservedFields.push_back("elementOverrides." + key);
            }
        }
    }
    // The reference uses one owner namespace across authored records. Nested module sockets are
    // local to their module and have composite IDs after placement.
    std::set<Id> owners;
    auto claim = [&](const Json& object, const char* key) {
        for (const auto& item : array(object, key)) {
            const auto id = owner(item);
            ensure(!id.empty() && owners.insert(id).second, "Duplicate or empty authored owner");
        }
    };
    for (const char* key : {"paths", "supportAnchors", "foundationBeds", "externalModules"}) {
        claim(raw, key);
    }
    if (raw.contains("environment")) {
        for (const char* key : {"solids", "areas", "reservations", "infill"}) {
            claim(raw.at("environment"), key);
        }
    }
    for (const auto& item : array(raw, "paths")) {
        organic::Path path{owner(item), {}};
        for (const auto& q : array(item, "points")) {
            path.points.push_back(point(q));
        }
        auto& settings = doc.settings[path.id];
        const auto depth = item.value("depth", std::string("front"));
        ensure(depth == "front" || depth == "back", "Unsupported surface depth");
        if (item.contains("surfaceGenerator")) {
            const auto& value = item.at("surfaceGenerator");
            ensure(value == "industrial" || value == "geological", "Unsupported surface generator");
            settings.generator =
                value == "industrial" ? SurfaceGenerator::Industrial : SurfaceGenerator::Geological;
        }
        settings.morphology = readMorphology(item, "terrainMorphology");
        settings.lockedDefaults = readMorphology(item, "lockedTerrainDefaults");
        if (item.contains("lockedTerrainSeed")) {
            settings.lockedSeed = seedValue(item.at("lockedTerrainSeed"));
        }
        settings.formationLocked = item.value("formationLocked", false);
        settings.separateStem = item.value("separateGeologicalStem", false);
        settings.rear = depth == "back";
        settings.roundingM = item.value("rounding", 0.);
        ensure(settings.roundingM >= 0 && settings.roundingM <= 6, "Invalid rounding radius");
        if (item.contains("seed")) {
            settings.seed = seedValue(item.at("seed"));
        }
        settings.columnsOnly = item.value("columnSupportOnly", false);
        if (item.contains("anchorId")) {
            settings.requiredAnchor = idFromText(item.at("anchorId"));
            doc.retainedIds.insert(settings.requiredAnchor);
        }
        if (doc.canVarySurface(path.id) && overrides.contains(idText(path.id)) &&
            overrides.at(idText(path.id)).contains("variant")) {
            settings.variant = seedValue(overrides.at(idText(path.id)).at("variant"));
        }
        doc.authored.paths.push_back(std::move(path));
    }
    for (const auto& item : array(raw, "supportAnchors")) {
        const auto kind = item.at("kind").get<std::string>();
        if (kind == "exception") {
            const auto justification = item.at("justification").get<std::string>();
            ensure(justification.find_first_not_of(" \t\n\r") != std::string::npos,
                   "Exceptional supports require a justification");
            static_cast<void>(point(item));
            doc.preservedFields.push_back("Exceptional supports");
            continue;
        }
        ensure(kind == "mount" || kind == "foundation", "Unsupported anchor kind");
        doc.authored.anchors.push_back({owner(item), point(item)});
    }
    for (const auto& item : array(raw, "foundationBeds")) {
        doc.beds.push_back(
            {owner(item), item.at("left"), item.at("right"), item.at("top"), item.at("depth")});
    }
    if (!array(raw, "externalModules").empty()) {
        doc.preservedFields.push_back("externalModules (sockets active; artwork retained)");
    }
    for (const auto& item : array(raw, "externalModules")) {
        ensure(!item.at("resource").get<std::string>().empty() && item.contains("anchors"),
               "Expected module resource and socket array");
        ModulePlacement module{owner(item), point(item.at("positionM")), item.at("rotationRad"), {}};
        for (const auto& socket : array(item, "anchors")) {
            module.sockets.push_back({owner(socket), point(socket)});
        }
        auto mounts = placedAnchors({}, std::span{&module, 1});
        doc.placedMounts.insert(doc.placedMounts.end(), mounts.begin(), mounts.end());
    }
    for (const auto& path : array(raw, "paths")) {
        if (path.contains("name") && path.at("name").is_string()) {
            doc.names.emplace(owner(path), path.at("name").get<std::string>());
        }
    }
    const auto environment = raw.value("environment", Json::object());
    ensure(environment.is_object(), "Invalid environment");
    doc.foundationY = raw.value("foundationY", 0.);
    if (doc.hasArchitecture() && environment.contains("overrides")) {
        const auto& entries = environment.at("overrides");
        doc.opaqueClassifications = !entries.is_object();
        if (!doc.opaqueClassifications) {
            for (const auto& [key, value] : entries.items()) {
                if (value.is_string()) {
                    doc.spatialOverrides.emplace(key, value.get<std::string>());
                } else {
                    doc.opaqueSpaceIds.insert(key);
                }
            }
        }
    }
    for (const auto& item : array(environment, "reservations")) {
        if (!activeReservation(item)) {
            doc.preservedFields.push_back("Other reservation kinds");
            continue;
        }
        const auto id = owner(item);
        if (item.at("kind") == "MechanismReservedSpace") {
            doc.mechanismReservations.insert(id);
        }
        doc.reservationLayers[id] = item.value("layer", std::string("gameplay"));
        doc.authored.reservations.push_back({id, bounds(item.at("bounds"))});
    }
    if (doc.hasArchitecture()) {
        for (const char* collection : {"infill", "reservations"}) {
            for (const auto& item : array(environment, collection)) {
                // Opaque extensions remain round-trippable. Only known metric evidence participates.
                if (!item.contains("bounds") || !item.at("bounds").is_object()) {
                    continue;
                }
                const auto kind = item.value("kind", std::string{});
                if (kind != "GrowthSpace" && kind != "MountingSpace" &&
                    std::string_view(collection) == "reservations") {
                    continue;
                }
                if (std::string_view(collection) == "infill" && kind != "background-wall" && kind != "roof" &&
                    kind != "ceiling" && kind != "side-wall" && kind != "partition" && kind != "window" &&
                    kind != "door" && kind != "bearing") {
                    continue;
                }
                doc.marks.push_back({owner(item), bounds(item.at("bounds")), kind,
                                     item.value("layer", std::string("gameplay")),
                                     item.value("blocksView", false), item.value("shelters", false)});
            }
        }
        for (const auto& item : array(environment, "solids")) {
            const auto kind = item.value("kind", std::string{});
            if (kind != "rock" && kind != "soil" && kind != "barrier" && kind != "slab") {
                continue;
            }
            const auto b = bounds(item.at("bounds"));
            ensure(std::abs(b.left) < 1e6 && std::abs(b.right) < 1e6 && std::abs(b.top) < 1e6 &&
                       std::abs(b.bottom) < 1e6 && b.right - b.left >= minimumPointSpacingM &&
                       b.bottom - b.top >= minimumPointSpacingM,
                   "Invalid surveyed solid bounds");
            doc.solids.push_back({owner(item), b, kind, kind == "rock" || kind == "soil"});
        }
        for (const auto& item : array(environment, "areas")) {
            architecture::Region region{owner(item),
                                        bounds(item.at("bounds")),
                                        item.value("purpose", std::string("auto")),
                                        item.value("openness", std::string("auto")),
                                        item.value("depthLayer", std::string{}),
                                        item.value("snap", true),
                                        item.value("reservationOnly", false),
                                        item.value("constraints", std::vector<std::string>{})};
            if (item.contains("roomEnvelopeV1")) {
                const auto& data = item.at("roomEnvelopeV1");
                ensure(data.is_object(), "Expected room envelope object");
                auto& design = region.envelope.emplace();
                design.depthM = data.value("depthM", 0.);
                design.organicStrength = data.value("organicStrength", 1.);
                design.organicContours = data.value("organicContours", false);
                design.excavate = data.value("excavate", false);
                if (data.contains("passages")) {
                    ensure(data.at("passages").is_array(), "Expected room passage list");
                    for (const auto& joint : data.at("passages")) {
                        design.passages.push_back({idFromText(joint.at("peer").get<std::string>()),
                                                   joint.at("side").get<std::string>(),
                                                   joint.at("clearanceM").get<double>()});
                    }
                }
                if (data.contains("boundaries")) {
                    ensure(data.at("boundaries").is_object(), "Expected named room boundaries");
                    for (const auto& [side, record] : data.at("boundaries").items()) {
                        auto& edit = design.boundaries[side];
                        if (record.contains("lockOrigin")) {
                            const auto& point = record.at("lockOrigin");
                            edit.lockOrigin =
                                WorldPoint{point.at("x").get<double>(), point.at("y").get<double>()};
                        }
                        edit.riseM = record.value("riseM", 0.);
                        edit.expansionM = record.value("expansionM", -1.);
                        edit.junctionM = record.value("junctionM", -1.);
                        edit.bowM = record.value("bowM", 0.);
                        edit.thicknessM = record.value("thicknessM", 0.);
                        edit.opening = record.value("opening", std::string("auto"));
                        edit.openingOffsetM = record.value("openingOffsetM", 0.);
                        edit.openingSizeM = record.value("openingSizeM", 0.);
                        for (const auto& vertex : array(record, "lockedProfile")) {
                            edit.lockedProfile.push_back(point(vertex));
                        }
                    }
                }
            }
            doc.regions.push_back(std::move(region));
        }
        if (raw.contains("nativeFieldChoicesV1")) {
            const auto& table = raw.at("nativeFieldChoicesV1");
            doc.opaqueChoices = !table.is_object();
            if (table.is_object()) {
                for (const auto& [key, record] : table.items()) {
                    // Treat a future record atomically. Editing recognised members could contradict
                    // constraints encoded by an unknown sibling, so preserve the original bytes' values.
                    architecture::FieldChoice choice;
                    bool understood = record.is_object();
                    for (const auto& [name, value] : record.items()) {
                        if (name == "lock" && value.is_string()) {
                            choice.lockedRole = value.get<std::string>();
                        } else if (name == "suppressOpening" && value.is_boolean()) {
                            choice.suppressOpening = value.get<bool>();
                        } else if (name == "variation" && value.is_number_unsigned() && value <= UINT32_MAX) {
                            choice.variation = value.get<std::uint32_t>();
                        } else {
                            understood = false;
                        }
                    }
                    if (understood && !(choice.suppressOpening && !choice.lockedRole.empty())) {
                        doc.fieldChoices.emplace(idFromText(key), std::move(choice));
                    } else {
                        doc.opaqueChoiceIds.insert(idFromText(key));
                    }
                }
            }
        }
        if (raw.contains("organicFields") && raw.at("organicFields").is_object()) {
            for (const auto& [field, role] : raw.at("organicFields").items()) {
                if (role.is_string()) {
                    doc.fieldCorrections.emplace(idFromText(field), role.get<std::string>());
                } else {
                    doc.opaqueFieldIds.insert(idFromText(field));
                    doc.preservedFields.push_back("organicFields." + field);
                }
            }
        } else if (raw.contains("organicFields")) {
            doc.opaqueCorrectionTable = true;
            doc.preservedFields.push_back("Unsupported organic field correction table");
        }
    }
    // Inventory the remaining fields for the Why inspector. The immutable source retains their values.
    for (auto it = environment.begin(); it != environment.end(); ++it) {
        if (it.key() != "reservations" && !(doc.hasArchitecture() && it.key() == "areas") &&
            !it.value().empty()) {
            doc.preservedFields.push_back("environment." + it.key());
        }
    }
    for (auto it = raw.begin(); it != raw.end(); ++it) {
        static const std::set<std::string> interpreted{"version",        "units",          "generation",
                                                       "paths",          "supportAnchors", "externalModules",
                                                       "foundationBeds", "environment",    "nextObjectId"};
        if (!interpreted.contains(it.key()) &&
            !(doc.hasArchitecture() &&
              (it.key() == "organicFields" ||
               (it.key() == "nativeFieldChoicesV1" && !doc.opaqueChoices && doc.opaqueChoiceIds.empty())))) {
            doc.preservedFields.push_back(it.key());
        }
    }
    for (auto it = generation.begin(); it != generation.end(); ++it) {
        if (it.key() != "seed" && it.key() != "structure" && it.key() != "geology" &&
            it.key() != "terrainMorphology" && it.key() != "surfaceBrushMorphology" &&
            it.key() != "bedrockY" && it.key() != "geologicalComposition") {
            doc.preservedFields.push_back("generation." + it.key());
        }
    }
    for (const auto& item : array(raw, "paths")) {
        static const std::set<std::string> supported{"id",
                                                     "points",
                                                     "name",
                                                     "depth",
                                                     "rounding",
                                                     "seed",
                                                     "anchorId",
                                                     "terrainMorphology",
                                                     "formationLocked",
                                                     "lockedTerrainDefaults",
                                                     "lockedTerrainSeed",
                                                     "separateGeologicalStem",
                                                     "surfaceGenerator"};
        for (auto it = item.begin(); it != item.end(); ++it) {
            if (!supported.contains(it.key())) {
                doc.preservedFields.push_back("paths." + it.key());
            }
        }
    }
    std::sort(doc.preservedFields.begin(), doc.preservedFields.end());
    doc.preservedFields.erase(std::unique(doc.preservedFields.begin(), doc.preservedFields.end()),
                              doc.preservedFields.end());
    // Preserve saved geological levels. An industrial or empty document acquires the
    // current planner on its first natural stroke, including after a save and reopen.
    doc.versions.contextualGeology =
        generation.contains("geologicalComposition") ||
        (!doc.geological && std::ranges::none_of(doc.authored.paths, [&](const auto& p) {
            return doc.generatorFor(p.id) == SurfaceGenerator::Geological;
        }));
    doc.validate();
    return doc;
}
std::string LevelDocument::serialize() const {
    validate();
    auto raw = source ? Json::parse(*source)
                      : Json{{"version", GeneratorVersions::document},
                             {"units", "m"},
                             {"paths", Json::array()},
                             {"foundationY", 0}};
    if (skins != ArchitectureSkins{} || raw.contains("architecturalSkinsV1")) {
        auto& layer = raw["architecturalSkinsV1"];
        layer["default"] = skins.document;
        auto write = [&](const char* key, const auto& entries) {
            auto& map = layer[key];
            map = Json::object();
            for (const auto& [id, name] : entries) {
                map[idText(id)] = name;
            }
        };
        write("buildings", skins.buildings);
        write("rooms", skins.rooms);
        write("elements", skins.elements);
    }
    if (foundationY != 0 || raw.contains("foundationY")) {
        raw["foundationY"] = foundationY;
    }
    if (hasArchitecture() && (!spatialOverrides.empty() ||
                              (raw.contains("environment") && raw["environment"].contains("overrides") &&
                               raw["environment"]["overrides"].is_object()))) {
        auto& entries = raw["environment"]["overrides"];
        if (entries.is_null()) {
            entries = Json::object();
        }
        for (auto it = entries.begin(); it != entries.end();) {
            if (it.value().is_string() && !spatialOverrides.contains(it.key())) {
                it = entries.erase(it);
            } else {
                ++it;
            }
        }
        for (const auto& [key, value] : spatialOverrides) {
            entries[key] = value;
        }
    }
    auto& generation = raw["generation"];
    generation["structure"] = std::string(GeneratorVersions::structure);
    generation["assets"] = versions.assets;
    generation["space"] = versions.space;
    if (versions.architecture != "none" || generation.contains("architecture")) {
        generation["architecture"] = versions.architecture;
    }
    if (geological) {
        generation["geology"] = "contour-1";
    } else {
        generation.erase("geology");
    }
    writeMorphology(generation, "terrainMorphology", morphology);
    writeMorphology(generation, "surfaceBrushMorphology", brushMorphology);
    if (versions.contextualGeology && (geological || std::ranges::any_of(authored.paths, [&](const auto& p) {
                                           return generatorFor(p.id) == SurfaceGenerator::Geological;
                                       }))) {
        generation["geologicalComposition"] = 2;
    } else {
        generation.erase("geologicalComposition");
    }
    if (bedrockY != 12. || generation.contains("bedrockY")) {
        generation["bedrockY"] = bedrockY;
    }
    generation["seed"] = authored.seed;
    raw["nextObjectId"] = nextId;
    patchRecords(
        raw, "paths", authored.paths, [](const auto&) { return true; },
        [&](Json& item, const organic::Path& path) {
            if (!item.contains("name")) {
                item["name"] = idText(path.id);
            }
            const auto original = item.value("points", Json::array());
            auto vertices = Json::array();
            const auto links = vertexSources.find(path.id);
            for (size_t i = 0; i < path.points.size(); ++i) {
                auto previous = links == vertexSources.end() ? std::optional<size_t>(i) : links->second.at(i);
                vertices.push_back(previous && *previous < original.size() ? original[*previous]
                                                                           : Json::object());
                vertices[i]["x"] = path.points[i].x;
                vertices[i]["y"] = path.points[i].y;
            }
            item["points"] = std::move(vertices);
            const auto it = settings.find(path.id);
            const SurfaceSettings defaults{};
            const auto& options = it == settings.end() ? defaults : it->second;
            writeMorphology(item, "terrainMorphology", options.morphology);
            writeMorphology(item, "lockedTerrainDefaults", options.lockedDefaults);
            if (options.lockedSeed) {
                item["lockedTerrainSeed"] = *options.lockedSeed;
            } else {
                item.erase("lockedTerrainSeed");
            }
            if (options.formationLocked) {
                item["formationLocked"] = true;
            } else {
                item.erase("formationLocked");
            }
            if (options.generator) {
                item["surfaceGenerator"] =
                    *options.generator == SurfaceGenerator::Industrial ? "industrial" : "geological";
            } else {
                item.erase("surfaceGenerator");
            }
            if (options.separateStem) {
                item["separateGeologicalStem"] = true;
            } else {
                item.erase("separateGeologicalStem");
            }
            if (options.rear || item.contains("depth")) {
                item["depth"] = options.rear ? "back" : "front";
            }
            if (options.roundingM || item.contains("rounding")) {
                item["rounding"] = options.roundingM;
            }
            if (options.seed) {
                item["seed"] = *options.seed;
            } else {
                item.erase("seed");
            }
            if (options.columnsOnly) {
                item["columnSupportOnly"] = true;
            } else {
                item.erase("columnSupportOnly");
            }
            if (!options.requiredAnchor.empty()) {
                item["anchorId"] = idText(options.requiredAnchor);
            } else {
                item.erase("anchorId");
            }
            const auto key = idText(path.id);
            if (options.variant) {
                raw["elementOverrides"][key]["variant"] = *options.variant;
            } else if (canVarySurface(path.id) && raw.contains("elementOverrides") &&
                       raw.at("elementOverrides").contains(key) &&
                       raw.at("elementOverrides").at(key).contains("variant")) {
                auto& overrides = raw["elementOverrides"];
                overrides[key].erase("variant");
                if (overrides[key].empty()) {
                    overrides.erase(key);
                }
            }
        });
    patchRecords(
        raw, "supportAnchors", authored.anchors,
        [](const Json& value) { return value.at("kind") != "exception"; },
        [](Json& item, const Mount& a) {
            if (!item.contains("kind")) {
                item["kind"] = "mount";
            }
            item["x"] = a.position.x;
            item["y"] = a.position.y;
        });
    patchRecords(
        raw, "foundationBeds", beds, [](const Json&) { return true; },
        [](Json& item, const FoundationBed& bed) {
            item["left"] = bed.left;
            item["right"] = bed.right;
            item["top"] = bed.top;
            item["depth"] = bed.depth;
        });
    if (!authored.reservations.empty() || raw.contains("environment")) {
        patchRecords(raw["environment"], "reservations", authored.reservations, activeReservation,
                     [&](Json& item, const organic::Reservation& r) {
                         if (!item.contains("kind")) {
                             item["kind"] = "GameplayClearance";
                             item["layer"] = "gameplay";
                         }
                         const auto layer = reservationLayers.find(r.id);
                         if (layer != reservationLayers.end() &&
                             (layer->second != "gameplay" || item.contains("layer"))) {
                             item["layer"] = layer->second;
                         } else if (layer == reservationLayers.end() && item.contains("layer")) {
                             item["layer"] = "gameplay";
                         }
                         auto& b = item["bounds"];
                         b["left"] = r.bounds.left;
                         b["right"] = r.bounds.right;
                         b["top"] = r.bounds.top;
                         b["bottom"] = r.bounds.bottom;
                     });
    }
    if (hasArchitecture() && (!regions.empty() || raw.contains("environment"))) {
        patchRecords(
            raw["environment"], "areas", regions, [](const Json&) { return true; },
            [](Json& item, const architecture::Region& r) {
                const bool fresh = !item.contains("bounds");
                auto& b = item["bounds"];
                b["left"] = r.bounds.left;
                b["right"] = r.bounds.right;
                b["top"] = r.bounds.top;
                b["bottom"] = r.bounds.bottom;
                if (r.envelope) {
                    auto& envelope = item["roomEnvelopeV1"];
                    if (envelope.is_null()) {
                        envelope = Json::object();
                    }
                    if (r.envelope->organicContours || envelope.contains("organicContours")) {
                        envelope["organicContours"] = r.envelope->organicContours;
                    }
                    if (r.envelope->organicStrength != 1. || envelope.contains("organicStrength")) {
                        envelope["organicStrength"] = r.envelope->organicStrength;
                    }
                    envelope["depthM"] = r.envelope->depthM;
                    envelope["excavate"] = r.envelope->excavate;
                    if (!r.envelope->passages.empty()) {
                        // Preserve extension fields on the same pair when editing another joint.
                        auto prior = envelope.value("passages", Json::array());
                        auto& joints = envelope["passages"] = Json::array();
                        for (const auto& joint : r.envelope->passages) {
                            const auto peer = idText(joint.peer);
                            const auto old = std::ranges::find_if(prior, [&](const auto& entry) {
                                return entry.at("peer") == peer && entry.at("side") == joint.side;
                            });
                            auto record = old == prior.end() ? Json::object() : *old;
                            record["peer"] = peer;
                            record["side"] = joint.side;
                            record["clearanceM"] = joint.clearanceM;
                            joints.push_back(std::move(record));
                        }
                    } else {
                        envelope.erase("passages");
                    }
                    auto& records = envelope["boundaries"];
                    if (records.is_null()) {
                        records = Json::object();
                    }
                    for (auto it = records.begin(); it != records.end();) {
                        if (!r.envelope->boundaries.contains(it.key())) {
                            it = records.erase(it);
                        } else {
                            ++it;
                        }
                    }
                    for (const auto& [side, edit] : r.envelope->boundaries) {
                        auto& record = records[side];
                        if (record.is_null()) {
                            record = Json::object();
                        }
                        if (edit.lockOrigin) {
                            record["lockOrigin"] = {{"x", edit.lockOrigin->x}, {"y", edit.lockOrigin->y}};
                        } else {
                            record.erase("lockOrigin");
                        }
                        record["riseM"] = edit.riseM;
                        if (edit.expansionM >= 0. || record.contains("expansionM")) {
                            record["expansionM"] = edit.expansionM;
                        }
                        if (edit.junctionM >= 0. || record.contains("junctionM")) {
                            record["junctionM"] = edit.junctionM;
                        }
                        record["bowM"] = edit.bowM;
                        record["thicknessM"] = edit.thicknessM;
                        record["opening"] = edit.opening;
                        record["openingOffsetM"] = edit.openingOffsetM;
                        record["openingSizeM"] = edit.openingSizeM;
                        record["lockedProfile"] = Json::array();
                        for (auto p : edit.lockedProfile) {
                            record["lockedProfile"].push_back({{"x", p.x}, {"y", p.y}});
                        }
                    }
                } else {
                    item.erase("roomEnvelopeV1");
                }
                if (fresh || r.purpose != "auto" || item.contains("purpose")) {
                    item["purpose"] = r.purpose;
                }
                if (fresh || r.openness != "auto" || item.contains("openness")) {
                    item["openness"] = r.openness;
                }
                if (!r.layer.empty()) {
                    item["depthLayer"] = r.layer;
                } else {
                    item.erase("depthLayer");
                }
                if (!r.snap || item.contains("snap")) {
                    item["snap"] = r.snap;
                }
                if (r.reservationOnly || item.contains("reservationOnly")) {
                    item["reservationOnly"] = r.reservationOnly;
                }
                if (!r.constraints.empty() || item.contains("constraints")) {
                    item["constraints"] = r.constraints;
                }
            });
    }
    if (hasArchitecture() && !opaqueChoices &&
        (!fieldChoices.empty() || raw.contains("nativeFieldChoicesV1"))) {
        auto previous = raw.value("nativeFieldChoicesV1", Json::object());
        auto table = Json::object();
        for (const auto& id : opaqueChoiceIds) {
            table[idText(id)] = previous.at(idText(id));
        }
        for (const auto& [id, choice] : fieldChoices) {
            auto record = Json::object();
            if (!choice.lockedRole.empty()) {
                record["lock"] = choice.lockedRole;
            }
            if (choice.suppressOpening) {
                record["suppressOpening"] = true;
            }
            if (choice.variation) {
                record["variation"] = *choice.variation;
            }
            table[idText(id)] = std::move(record);
        }
        if (table.empty()) {
            raw.erase("nativeFieldChoicesV1");
        } else {
            raw["nativeFieldChoicesV1"] = std::move(table);
        }
    }
    if (hasArchitecture() && (!fieldCorrections.empty() || raw.contains("organicFields"))) {
        if (raw.contains("organicFields") && !raw.at("organicFields").is_object()) {
            ensure(fieldCorrections.empty(),
                   "Cannot merge field edits into an unsupported correction format");
            return raw.dump(2) + "\n";
        }
        auto& stored = raw["organicFields"];
        if (stored.is_null()) {
            stored = Json::object();
        }
        for (auto it = stored.begin(); it != stored.end();) {
            if (it.value().is_string()) {
                it = stored.erase(it);
            } else {
                ++it;
            }
        }

        for (const auto& [field, role] : fieldCorrections) {
            raw["organicFields"][idText(field)] = role;
        }
    }
    return raw.dump(2) + "\n";
}
LevelDocument LevelDocument::load(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    ensure(bool(stream), "Cannot open level for reading");
    std::string bytes(std::istreambuf_iterator<char>(stream), {});
    ensure(!stream.bad(), "Failed to read level");
    return parse(bytes);
}
void LevelDocument::save(const std::filesystem::path& path) const {
    auto bytes = serialize();
    // Reserve a unique sibling directory so concurrent saves cannot share a temporary file.
    std::filesystem::path directory;
    for (size_t index = 0;; ++index) {
        directory = path;
        directory += ".saving-" + std::to_string(index);
        if (std::filesystem::create_directory(directory)) {
            break;
        }
    }
    struct Cleanup {
        std::filesystem::path directory;
        ~Cleanup() {
            std::error_code ignored;
            std::filesystem::remove(directory / "level", ignored);
            std::filesystem::remove(directory, ignored);
        }
    } cleanup{directory};
    const auto temporary = directory / "level";
    std::ofstream stream(temporary, std::ios::binary);
    stream.exceptions(std::ios::badbit | std::ios::failbit);
    stream << bytes;
    stream.close();
    std::filesystem::rename(temporary, path);
}
} // namespace riot
