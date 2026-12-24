// Tests of the effect model: the outline, field descriptors against Aether's structs (degrees in the file,
// radians in the structs), units and policies, parameters and their bindings, value sources, and the
// structural commands with the rewiring of references. Every new text is checked by Aether's own loader.
#include "studio/effectModel.hpp"
#include "tests/studioFixtures.hpp"

#include <prkos/aether/definition.hpp>
#include <prkos/aether/library.hpp>

#include <algorithm>
#include <numbers>

using namespace michelsonMorley;
using namespace michelsonMorley::testing;

namespace {
JsonText explosion() {
    return *JsonText::parse(readText(aetherFixtures() / "valid/explosion.json"));
}

/// Aether's loader accepts the text.
void requireAccepted(const std::string& text, const std::string& what) {
    const prkos::aether::ParseResult parsed = prkos::aether::parseEffect(text, "effect model test");
    require(parsed.ok(),
            what + ": Aether accepts the new text" +
                (parsed.problems.empty() ? std::string() : ": " + parsed.problems.front().text()));
}

const OutlineNode* nodeAt(const std::vector<OutlineNode>& nodes, std::string_view pointer) {
    const auto found =
        std::find_if(nodes.begin(), nodes.end(), [&](const OutlineNode& n) { return n.pointer == pointer; });
    return found == nodes.end() ? nullptr : &*found;
}

/// The descriptor of a field, which must exist.
const FieldDescriptor* field(NodeKind kind, std::string_view key) {
    const FieldDescriptor* f = fieldOf(kind, key);
    require(f != nullptr, std::string("a descriptor of ") + nodeKindName(kind) + "/" + std::string(key));
    return f;
}

double number(const FieldDescriptor* field) {
    require(field && field->defaultValue.value && field->defaultValue.value->is_number(),
            "a numeric default");
    return field->defaultValue.value->get<double>();
}

constexpr double degreesPerRadian = 180 / std::numbers::pi;
} // namespace

MM_TEST(modelOutline) {
    const std::vector<OutlineNode> nodes = outline(explosion().value());
    require(nodes[0].kind == NodeKind::Effect && nodes[0].label == "Small explosion" && nodes[0].parent < 0,
            "the root is the effect by name");
    const OutlineNode* event = nodeAt(nodes, "/emitters/1/events/0");
    require(event && event->kind == NodeKind::Event && event->label == "death -> embers" &&
                event->identity == "emitters[debris]/events[0]",
            "an event shows its trigger and target, with a stable identity");
    const OutlineNode* animation = nodeAt(nodes, "/emitters/0/render/animation");
    require(animation && animation->present && animation->depth == 4 &&
                nodes[std::size_t(animation->parent)].kind == NodeKind::Render,
            "effect -> emitters -> fire -> render -> animation");
    const OutlineNode* shape = nodeAt(nodes, "/emitters/0/shape");
    require(shape && !shape->present, "a part the file leaves out is listed as absent (its defaults apply)");
    require(nodeAt(nodes, "/medium/1")->label == "shockwave" &&
                nodeAt(nodes, "/lights/0")->label == "flash" &&
                nodeAt(nodes, "/parameters/0")->label == "power" &&
                nodeAt(nodes, "/textures/0")->label == "fireball",
            "items are labelled by id, name or kind");
    require(nodeAt(nodes, "/cost")->present && nodeAt(nodes, "/emitters/2")->identity == "emitters[embers]",
            "the cost and the emitters by identity");
}

MM_TEST(modelDefaultsFollowTheStructs) {
    const prkos::aether::ParticleDef particle{};
    const prkos::aether::LightDef light{};
    requireNear(number(field(NodeKind::Particle, "directionDeg")), particle.directionRad * degreesPerRadian,
                1e-9, "the direction's default is the struct's radians in degrees");
    requireNear(number(field(NodeKind::Particle, "directionDeg")), -90, 1e-9, "up");
    requireNear(number(field(NodeKind::Light, "apertureDeg")), light.apertureRad * degreesPerRadian, 1e-9,
                "the aperture too");
    requireNear(number(field(NodeKind::Light, "apertureDeg")), 180, 1e-9, "a half circle");
    requireNear(number(field(NodeKind::Particle, "restitution")), particle.restitution, 0, "restitution");
    requireNear(number(field(NodeKind::Particle, "friction")), particle.friction, 0, "friction");
    requireNear(number(field(NodeKind::Light, "radius")), light.radius, 0, "a light's radius");
    require(field(NodeKind::Particle, "lifetime")->defaultValue.value == Json(1),
            "a fixed range as one number");
    require(field(NodeKind::Texture, "frames") && !field(NodeKind::Texture, "frames")->defaultValue.value &&
                !field(NodeKind::Texture, "frames")->defaultValue.note.empty(),
            "a default the loader derives is a note");

    const NodeKind kinds[] = {NodeKind::Effect,  NodeKind::Parameter,   NodeKind::Texture,
                              NodeKind::Emitter, NodeKind::Shape,       NodeKind::Particle,
                              NodeKind::Render,  NodeKind::Animation,   NodeKind::Event,
                              NodeKind::Light,   NodeKind::MediumEvent, NodeKind::Cost};
    for (const NodeKind kind : kinds) {
        require(!fieldsOf(kind).empty(), std::string("fields of ") + nodeKindName(kind));
        for (const FieldDescriptor& f : fieldsOf(kind)) {
            require(f.defaultValue.value || !f.defaultValue.note.empty() || f.required || f.child,
                    std::string(nodeKindName(kind)) + "/" + f.key +
                        " shows a default, a note or that it is required");
        }
    }
}

MM_TEST(modelUnitsPoliciesAndSchema) {
    require(field(NodeKind::Particle, "spreadDeg")->unit == "deg" &&
                field(NodeKind::Particle, "spinDeg")->unit == "deg/s" &&
                field(NodeKind::Emitter, "rate")->unit == "1/s" &&
                field(NodeKind::Particle, "lifetime")->unit == "s" &&
                field(NodeKind::Particle, "size")->unit == "m" &&
                field(NodeKind::Parameter, "easeSeconds")->unit == "s",
            "units from the names and the conventions");
    require(field(NodeKind::Particle, "size")->policy == ApplyPolicy::NextBirths &&
                field(NodeKind::Render, "bloomScale")->policy == ApplyPolicy::NextFrame &&
                field(NodeKind::Render, "kind")->policy == ApplyPolicy::NewLayout &&
                field(NodeKind::Emitter, "space")->policy == ApplyPolicy::NewLayout &&
                field(NodeKind::Texture, "path")->policy == ApplyPolicy::NewLayout &&
                field(NodeKind::Parameter, "default")->policy == ApplyPolicy::NewInstances &&
                field(NodeKind::Effect, "name")->policy == ApplyPolicy::NoEffect,
            "when a change applies");
    require(std::string(policyExplanation(ApplyPolicy::NewLayout)).find("restart") != std::string::npos,
            "a new layout says that playing instances restart");
    const FieldDescriptor* collision = field(NodeKind::Particle, "collision");
    require(collision->type == FieldType::Choice &&
                std::find(collision->choices.begin(), collision->choices.end(), "bounce") !=
                    collision->choices.end(),
            "enumerations come from the schema");
    require(field(NodeKind::Event, "emitter")->referenceTo == "emitter" &&
                field(NodeKind::Render, "texture")->referenceTo == "texture",
            "reference fields name what they refer to");
    require(fieldAt("/emitters/1/particle/restitution") ==
                    std::pair{NodeKind::Particle, std::string("restitution")} &&
                fieldAt("/emitters/0/render/animation/fps") ==
                    std::pair{NodeKind::Animation, std::string("fps")} &&
                fieldAt("/lights/0/apertureDeg") == std::pair{NodeKind::Light, std::string("apertureDeg")},
            "a pointer names its node kind and field");
}

MM_TEST(modelParametersAndValueSources) {
    const JsonText fx = explosion();
    const std::vector<ArtistParameter> parameters = artistParameters(fx.value());
    require(parameters.size() == 1 && parameters[0].name == "power" && parameters[0].maximum == 4 &&
                parameters[0].interpolation == "linear" && parameters[0].pointer == "/parameters/0",
            "the parameter with its range");
    require(parameters[0].bindings.size() == 2 &&
                parameters[0].bindings[0].stablePath == "emitters[fire]/particle/size" &&
                parameters[0].bindings[0].scale == 1.2 && parameters[0].bindings[0].offset == 0.4 &&
                parameters[0].bindings[1].stablePath == "lights[flash]/intensity" &&
                parameters[0].bindings[1].scale == 40,
            "and every field bound to it");

    const ValueChain plain = parameterValueChain(fx.value(), "power", std::nullopt, std::nullopt);
    require(plain.source == ValueSource::Definition && plain.value == Json(1) &&
                plain.afterReset == ValueSource::Definition,
            "the definition's default, nothing to reset");
    const ValueChain both = parameterValueChain(fx.value(), "power", 2.0, 3.0);
    require(both.source == ValueSource::PreviewOverride && both.value == Json(3.0) &&
                both.afterReset == ValueSource::InstanceOverride && both.resetValue == Json(2.0),
            "a preview override over an instance's: Reset goes back to the instance's");
    const ValueChain instance = parameterValueChain(fx.value(), "power", 2.0, std::nullopt);
    require(instance.afterReset == ValueSource::Definition && instance.resetValue == Json(1),
            "then the definition's");

    const ValueChain restitution = fieldValueChain(fx.value(), "/emitters/1/particle/restitution");
    require(restitution.source == ValueSource::Definition && restitution.value == Json(0.4) &&
                restitution.afterReset == ValueSource::SchemaDefault && restitution.resetValue == Json(0.3),
            "a field set in the file resets to Aether's default");
    const ValueChain friction = fieldValueChain(fx.value(), "/emitters/1/particle/friction");
    require(friction.source == ValueSource::SchemaDefault && friction.value == Json(0.2),
            "an absent field: the default");

    const ModelEdit promoted = promoteToDefinition(fx, "power", 2.5);
    require(promoted && JsonText::parse(promoted.text)->value()["parameters"][0]["default"] == Json(2.5),
            "Promote writes the definition's default");
    require(promoted.diff.changes.size() == 1 && promoted.diff.changes[0].path == "parameters[power]/default",
            "with the diff of exactly that field");
    requireAccepted(promoted.text, "promote");
}

MM_TEST(modelRenameRewiresReferences) {
    const JsonText fx = explosion();
    JsonEditor follow(fx);
    follow.set("/lights/0/followEmitter", "fire");
    require(follow.ok(), "the flash follows the fire");
    const ModelEdit core = renameItem(*follow.document(), ItemKind::Emitter, "fire", "core");
    require(core && core.description == "Rename emitter fire to core" && core.target == "emitters[core]",
            "one command with its description and target");
    const Json renamed = JsonText::parse(core.text)->value();
    require(renamed["emitters"][0]["id"] == "core" && renamed["lights"][0]["followEmitter"] == "core",
            "followEmitter follows the rename");
    requireAccepted(core.text, "rename fire");

    const ModelEdit cinders = renameItem(fx, ItemKind::Emitter, "embers", "cinders");
    require(cinders.text ==
                replaced(replaced(fx.text(), "\"emitter\": \"embers\"", "\"emitter\": \"cinders\""),
                         "\"id\": \"embers\"", "\"id\": \"cinders\""),
            "the event follows, and no other byte of the file changes");
    requireAccepted(cinders.text, "rename embers");

    const ModelEdit flame = renameItem(fx, ItemKind::Texture, "fireball", "flame");
    require(JsonText::parse(flame.text)->value()["emitters"][0]["render"]["texture"] == "flame",
            "a texture's users");
    requireAccepted(flame.text, "rename texture");
    const ModelEdit strength = renameItem(fx, ItemKind::Parameter, "power", "strength");
    const Json bound = JsonText::parse(strength.text)->value();
    require(bound["emitters"][0]["particle"]["size"]["param"] == "strength" &&
                bound["lights"][0]["intensity"]["param"] == "strength",
            "a parameter's bindings");
    requireAccepted(strength.text, "rename parameter");

    require(!renameItem(fx, ItemKind::Emitter, "embers", "debris") &&
                !renameItem(fx, ItemKind::Emitter, "embers", "Not An Id") &&
                !renameItem(fx, ItemKind::Emitter, "ghost", "spirit"),
            "a taken name, a malformed id and an unknown item are refused");
}

MM_TEST(modelDeleteReportsOrRemovesReferences) {
    const JsonText fx = explosion();
    const ModelEdit refused = deleteItem(fx, ItemKind::Emitter, "embers");
    require(!refused && refused.dangling.size() == 1 &&
                refused.dangling[0].pointer == "/emitters/1/events/0/emitter" &&
                refused.dangling[0].stablePath == "emitters[debris]/events[0]/emitter",
            "a delete that would leave an event without a target is refused and says which");
    const ModelEdit removed = deleteItem(fx, ItemKind::Emitter, "embers", DanglingReferences::Remove);
    const Json after = JsonText::parse(removed.text)->value();
    require(removed && after["emitters"].size() == 2 && after["emitters"][1]["events"].empty(),
            "with Remove, the event goes with it");
    requireAccepted(removed.text, "delete embers");

    const ModelEdit power = deleteItem(fx, ItemKind::Parameter, "power", DanglingReferences::Remove);
    const Json frozen = JsonText::parse(power.text)->value();
    require(power && frozen["parameters"].empty() && power.dangling.size() == 2,
            "the parameter and its two bindings");
    requireNear(frozen["emitters"][0]["particle"]["size"].get<double>(), 0.4 + 1.2 * 1, 1e-12,
                "a binding is frozen at the value it has by default");
    requireNear(frozen["lights"][0]["intensity"].get<double>(), 40, 1e-12, "the flash too");
    requireAccepted(power.text, "delete parameter");

    const ModelEdit texture = deleteItem(fx, ItemKind::Texture, "fireball", DanglingReferences::Remove);
    const Json render = JsonText::parse(texture.text)->value()["emitters"][0]["render"];
    require(texture && !render.contains("texture") && render["emission"]["from"] == "alpha" &&
                texture.dangling.size() == 2 &&
                texture.dangling[1].stablePath == "emitters[fire]/render/emission/from",
            "a deleted texture's users fall back to the soft dot, and so does the emission read from it");
    requireAccepted(texture.text, "delete texture");
    const ModelEdit light = deleteItem(fx, ItemKind::Light, "flash");
    require(light && light.dangling.empty() && JsonText::parse(light.text)->value()["lights"].empty(),
            "nothing refers to a light");
    requireAccepted(light.text, "delete light");
}

MM_TEST(modelAddEffectLight) {
    const auto sparks = JsonText::parse(readText(aetherFixtures() / "valid/sparks.json"));
    const auto first = addEffectLight(*sparks);
    require(first && first.target == "lights[flash]", "add the first light in a new array");
    const auto parsed = prkos::aether::parseEffect(first.text, "added light");
    require(parsed.ok() && parsed.definition->lights.size() == 1, "light needs no parameters or textures");
    const auto& light = parsed.definition->lights.front();
    require(light.alsoIn3D && !light.directional && light.shape == prkos::aether::SourceShape::Disc &&
                light.intensity.constant > 0 && light.radius > 0 && light.duration > 0,
            "a disc flash eligible for game surfaces");
    require(light.overTime.at(0, 0) > light.overTime.at(.5f, 0) && light.overTime.at(1, 1) == 0,
            "the flash fades to zero");
    const auto fx = explosion();
    const auto next = addEffectLight(fx);
    require(next && next.target == "lights[flash-2]", "an existing flash keeps its id");
    requireAccepted(next.text, "second light");
    const auto edited = JsonText::parse(next.text);
    const auto nodes = outline(edited->value());
    const auto* added = nodeAt(nodes, "/lights/1");
    require(added && added->identity == next.target &&
                edited->value()["lights"][0] == fx.value()["lights"][0],
            "select the new light without changing the existing binding");
    require(!addEffectLight(*JsonText::parse(R"({"lights":{}})")), "preserve malformed light lists");
}

MM_TEST(modelAddAndDuplicate) {
    const JsonText fx = explosion();
    const ModelEdit added = addEmitter(fx);
    const Json one = JsonText::parse(added.text)->value();
    require(added && one["emitters"][3] == Json::parse(R"({"id": "emitter", "rate": 10})") &&
                added.target == "emitters[emitter]",
            "the smallest valid emitter with a free id");
    const ModelEdit second = addEmitter(*JsonText::parse(added.text));
    require(JsonText::parse(second.text)->value()["emitters"][4]["id"] == "emitter-2", "ids stay unique");
    require(!addEmitter(fx, "fire"), "a taken id is refused");
    requireAccepted(second.text, "add emitters");

    const ModelEdit copy = duplicateEmitter(fx, "debris");
    const Json two = JsonText::parse(copy.text)->value();
    require(copy && two["emitters"].size() == 5 && two["emitters"][3]["id"] == "debris-copy" &&
                two["emitters"][4]["id"] == "embers-copy" &&
                two["emitters"][3]["events"][0]["emitter"] == "embers-copy" &&
                two["emitters"][1]["events"][0]["emitter"] == "embers",
            "the spawned-only emitter goes with its copy, which is rewired; the original is untouched");
    require(copy.description == "Duplicate emitter debris with embers" &&
                copy.target == "emitters[debris-copy]",
            "one command");
    requireAccepted(copy.text, "duplicate");
    const ModelEdit alone = duplicateEmitter(fx, "debris", false);
    require(JsonText::parse(alone.text)->value()["emitters"][3]["events"][0]["emitter"] == "embers",
            "without its targets the copy starts the same embers");
}
