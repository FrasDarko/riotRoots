/// @file
/// @brief An effect seen as a tree and as fields: the outline of the hierarchy (MM_07.1), the field
/// descriptors of the Advanced inspector, the parameters of the Artist view with their bindings, the chain of
/// value sources, and the structural commands (add, duplicate, rename, delete) with reference rewiring.
/// @details Everything works on the effect's JSON (`Json`, or `JsonText` for commands, which return a new
/// text); nothing here holds state or runs Aether.
///
/// **Outline.** Root -> Parameters, Textures, Emitters (each with Shape, Particle, Render -> Animation,
/// Events -> Event), Lights, Medium, Cost. Nodes carry their stable identity (`emitters[fire]/render`), their
/// JSON pointer now, a label and their kind. Optional parts the file leaves out are listed with
/// `present == false` (their defaults apply; setting a field creates them).
///
/// **Fields.** Types, ranges, enumerations and descriptions come from Aether's JSON Schema compiled in
/// (`effectSchema.hpp`), so there is no second table of them. Defaults come from Aether's C++ structs
/// (`prkos::aether::ParticleDef{}` and the others), converted to the file's units: the file writes degrees
/// (`directionDeg`) where the structs hold radians (`directionRad`). Where the loader derives a default
/// from other fields (a texture's `frames`, a segment's `to`, a parameter's `default`) the default is a note
/// instead of a number. Units are read from the field names (`...Deg` degrees, `...Seconds` and times s,
/// `rate` 1/s, sizes m, ...).
///
/// **When a change applies** (`ApplyPolicy`): a parameter's value tuned on an instance is live (eased per
/// its `interpolation` over `easeSeconds`); particle and emission fields apply to particles born from then
/// on (Replay to Current Time shows them on living ones); render, light, medium, event and cost numbers
/// apply from the next frame (the playing instance switches to the new definition: same layout); a
/// change of layout (adding or removing parameters, emitters, textures, lights, medium events or events,
/// an id, a render kind, trail points, a space, a texture's path or grid) gives a new layout: playing
/// instances restart in the preview (`SystemSettings::restartChangedLayouts`; in the game they would finish
/// with the old one). `name` and `origin` change nothing that plays.
///
/// **Value sources** (work order 2): schema default -> definition value -> instance override (scene) ->
/// temporary preview override. `fieldValueChain` and `parameterValueChain` say which one is in effect and
/// what Reset would do (remove the top layer). `promoteToDefinition` writes an override into the
/// definition, only as an explicit command (with its diff; the caller records it as one history entry).
///
/// **Structural commands** return the new text, a description and a target for one history entry. Rename
/// rewrites every reference (events' `emitter`, lights' and medium events' `followEmitter`, renders'
/// `texture`, bindings' `param`); delete lists the references that would dangle and either refuses
/// (`DanglingReferences::Report`) or changes them together (`Remove`: events to it are removed,
/// `followEmitter` and `texture` members dropped, channels that read a deleted texture set to `alpha`,
/// bindings frozen at the parameter's default).
///
/// @code
///   using namespace michelsonMorley;
///   for (const OutlineNode& n : outline(doc.json()->value())) { tree.row(n.depth, n.label, n.present); }
///   for (const FieldDescriptor& f : fieldsOf(NodeKind::Particle)) {
///       inspector.row(f.key, f.unit, f.defaultValue.value, f.minimum, f.maximum, policyName(f.policy));
///   }
///   ModelEdit rename = renameItem(*doc.json(), ItemKind::Emitter, "debris", "rubble");
///   if (rename) { doc.edit(rename.description, rename.target, rename.text); }
///   ModelEdit del = deleteItem(*doc.json(), ItemKind::Emitter, "embers");
///   if (!del && !del.dangling.empty()) { ask("Remove the references too?", del.dangling); }
/// @endcode
#pragma once
#include "studio/fieldDiff.hpp"
#include "studio/jsonText.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace michelsonMorley {
enum class NodeKind {
    Effect,
    Parameters,
    Parameter,
    Textures,
    Texture,
    Emitters,
    Emitter,
    Shape,
    Particle,
    Render,
    Animation,
    Events,
    Event,
    Lights,
    Light,
    Medium,
    MediumEvent,
    Cost
};
/// @return "effect", "parameters", "parameter", ... (lower case, for logs and tests).
const char* nodeKindName(NodeKind kind);

struct OutlineNode {
    NodeKind kind = NodeKind::Effect;
    std::string identity; ///< Stable path: "emitters[fire]/render"; empty for the root.
    std::string pointer;  ///< JSON pointer now: "/emitters/0/render".
    std::string label;    ///< "fire", "Render", "death -> embers", "shockwave".
    int parent = -1;      ///< Index of the parent node; -1 for the root.
    int depth = 0;
    bool present = true; ///< false: left out of the file (defaults apply).
};
/// @return The nodes in tree order (a parent before its children).
std::vector<OutlineNode> outline(const Json& effect);

enum class FieldType {
    Number,
    Integer,
    Boolean,
    String,
    Choice,      ///< One of `choices`.
    Id,          ///< The item's own id or name.
    Reference,   ///< The id of another item (`referenceTo`).
    Point,       ///< [x, y] metres.
    Colour,      ///< [r, g, b] linear light, HDR above 1 (show display and linear values apart).
    Scalar,      ///< A number or a binding {"param", "scale", "offset"}.
    Range,       ///< A number, [low, high] drawn per particle, or a binding.
    FloatCurve,  ///< A constant, [[t, v], ...] over normalised age, or {keys, interpolation}.
    ColourCurve, ///< The same with colours.
    Channel,     ///< A channel name or {"from", "scale"}.
    Object,      ///< A part shown as its own node (`child`).
    List,        ///< An array edited as rows (bursts, events).
};
/// @return "number", "integer", ... (lower case).
const char* fieldTypeName(FieldType type);

enum class ApplyPolicy { Live, NewInstances, NextBirths, NextFrame, NewLayout, NoEffect };
/// @return "live", "new instances", "next births", "next frame", "new layout", "no effect".
const char* policyName(ApplyPolicy policy);
/// @return One sentence for the inspector's tooltip: when the preview shows a change.
const char* policyExplanation(ApplyPolicy policy);

/// @brief A field's default in the file's units, from Aether's structs.
struct FieldDefault {
    std::optional<Json> value; ///< None: required, or derived from other fields (see note).
    std::string note;          ///< "empty: 1", "the same as offset", "all cells from first", ...
};

struct FieldDescriptor {
    std::string key;
    FieldType type = FieldType::Number;
    std::string schemaType; ///< What the schema says, for the tooltip ("$defs/range", "number").
    std::optional<double> minimum, maximum;
    bool exclusiveMinimum = false;
    std::vector<std::string> choices;
    bool required = false;
    std::string referenceTo; ///< Reference fields: "emitter", "texture", "parameter", "effect".
    std::string description; ///< From the schema, when it has one.
    FieldDefault defaultValue;
    std::string unit; ///< "deg", "s", "m", "1/s", "m/s", "linear RGB", ... ; empty for plain numbers.
    ApplyPolicy policy = ApplyPolicy::NextFrame;
    std::optional<NodeKind> child; ///< Object fields: the node that shows their fields.
};
/// @return The fields of a node kind, in the schema's order (none for groups).
const std::vector<FieldDescriptor>& fieldsOf(NodeKind kind);
/// @return One field of a node kind, or null.
const FieldDescriptor* fieldOf(NodeKind kind, std::string_view key);
/// @return The node kind and field key a JSON pointer of an effect names ("/emitters/0/particle/size" ->
/// Particle, "size"), or nothing when it is not a field of the format.
std::optional<std::pair<NodeKind, std::string>> fieldAt(std::string_view pointer);

/// @brief A binding of a parameter: a field whose value is `offset + scale * parameter`.
struct ParameterBinding {
    std::string pointer;    ///< Of the binding object ("/emitters/0/particle/size").
    std::string stablePath; ///< "emitters[fire]/particle/size".
    double scale = 1, offset = 0;
};
/// @brief A parameter as the Artist view shows it.
struct ArtistParameter {
    std::string name, unit;
    double defaultValue = 0, minimum = 0, maximum = 1;
    std::string interpolation = "step";
    double easeSeconds = 0;
    bool tunable = true;
    std::string pointer; ///< "/parameters/0".
    std::vector<ParameterBinding> bindings;
};
std::vector<ArtistParameter> artistParameters(const Json& effect);

enum class ValueSource { SchemaDefault, Definition, InstanceOverride, PreviewOverride };
/// @return "schema default", "definition", "instance override", "preview override".
const char* valueSourceName(ValueSource source);
struct ValueChain {
    std::optional<Json> schemaDefault, definition, instance, preview;
    ValueSource source = ValueSource::SchemaDefault; ///< The layer in effect.
    std::optional<Json> value;                       ///< Its value (none: no value at all).
    ValueSource afterReset = ValueSource::SchemaDefault;
    std::optional<Json> resetValue;
    std::string resetText; ///< "Reset removes the preview override: back to the definition's 1".
};
/// @brief Schema default -> definition value of a field of an effect.
ValueChain fieldValueChain(const Json& effect, std::string_view pointer);
/// @brief The whole chain of a parameter's value on one instance: definition `default` (required, so the
/// bottom layer) -> instance override -> preview override.
ValueChain parameterValueChain(const Json& effect, std::string_view parameter, std::optional<double> instance,
                               std::optional<double> preview);

/// @brief A reference to an item from elsewhere in the effect.
struct Reference {
    std::string pointer;     ///< The referring value ("/emitters/1/events/0/emitter").
    std::string stablePath;  ///< "emitters[debris]/events[0]/emitter".
    std::string description; ///< "event death of debris", "light flash follows it".
};

/// @brief A command's result: a new text for one history entry, or why not.
struct ModelEdit {
    bool ok = false;
    std::string text;
    std::string description; ///< "Rename emitter debris to rubble".
    std::string target;      ///< Stable path of what changed (after the change).
    std::string error;
    std::vector<Reference> dangling; ///< Delete: references that would dangle (refused) or that were changed.
    FieldDiff diff;                  ///< promoteToDefinition: what changes in the definition.
    explicit operator bool() const {
        return ok;
    }
};

enum class ItemKind { Parameter, Texture, Emitter, Light };
/// @return Every reference to an item.
std::vector<Reference> referencesTo(const Json& effect, ItemKind kind, std::string_view id);
/// @brief Add an emitter from the smallest valid template: {"id": <unique>, "rate": 10}.
ModelEdit addEmitter(const JsonText& effect, std::string id = {});
/// @brief Add a warm disc flash at the effect origin, with its own intensity and fade curve.
ModelEdit addEffectLight(const JsonText& effect);
/// @brief Duplicate an emitter with a new id. With `withSpawnedTargets`, the spawned-only emitters its
/// events start are duplicated too and the copy's events are rewired to the copies (one command).
ModelEdit duplicateEmitter(const JsonText& effect, std::string_view id, bool withSpawnedTargets = true);
/// @brief Rename an item and rewrite every reference to it.
ModelEdit renameItem(const JsonText& effect, ItemKind kind, std::string_view oldId, std::string_view newId);
enum class DanglingReferences { Report, Remove };
/// @brief Delete an item; references to it are reported (and the delete refused) or changed together.
ModelEdit deleteItem(const JsonText& effect, ItemKind kind, std::string_view id,
                     DanglingReferences dangling = DanglingReferences::Report);
/// @brief Write a parameter value into the definition as its `default` (Promote Override to Definition).
ModelEdit promoteToDefinition(const JsonText& effect, std::string_view parameter, double value);
} // namespace michelsonMorley
