// Tests of the text-preserving JSON edits (studio/jsonText.hpp) and the field diff (studio/fieldDiff.hpp).
#include "studio/fieldDiff.hpp"
#include "studio/jsonText.hpp"
#include "tests/studioFixtures.hpp"

using namespace michelsonMorley;
using namespace michelsonMorley::testing;

namespace {
JsonText parsed(const std::string& text) {
    JsonError error;
    std::optional<JsonText> doc = JsonText::parse(text, &error);
    require(doc.has_value(), "the text parses: " + error.text());
    return *doc;
}

std::string edited(const JsonEdit& edit) {
    require(edit.ok, "the edit is accepted: " + edit.error);
    return edit.text;
}
} // namespace

MM_TEST(jsonOneNumberKeepsEveryOtherByte) {
    const std::string text = readText(aetherFixtures() / "valid/explosion.json");
    const JsonText doc = parsed(text);
    const JsonSpan* at = doc.span("/emitters/1/particle/restitution");
    require(at && doc.slice(at->value) == "0.4", "the span of debris' restitution is its number");
    const std::string after = edited(doc.set("/emitters/1/particle/restitution", 0.55));
    require(after == text.substr(0, at->value.begin) + "0.55" + text.substr(at->value.end),
            "only the edited number changed; every other byte of explosion.json is the same");
    Json expected = doc.value();
    expected["emitters"][1]["particle"]["restitution"] = 0.55;
    require(parsed(after).value() == expected, "and it reads back as the edited document");
}

MM_TEST(jsonAddMemberMatchesItsSiblings) {
    require(edited(parsed(R"({"a": 1, "b": 2})").set("/c", 3)) == R"({"a": 1, "b": 2, "c": 3})",
            "one-line objects stay on one line");
    require(edited(parsed("{\n  \"a\": 1,\n  \"b\": 2\n}\n").set("/c", Json::array({1, 2}))) ==
                "{\n  \"a\": 1,\n  \"b\": 2,\n  \"c\": [1, 2]\n}\n",
            "multi-line objects get a new line with the same indentation");
    require(
        edited(parsed(R"({"emitters": [{"id": "a", "rate": 1}]})").set("/emitters/0/particle/size", 0.2)) ==
            R"({"emitters": [{"id": "a", "rate": 1, "particle": {"size": 0.2}}]})",
        "a missing parent object is created on the way");
    require(edited(parsed("{\"a\": {}}").set("/a/b", true)) == "{\"a\": {\"b\": true}}",
            "into an empty object");
    require(!parsed("{\"a\": [1]}").set("/a/3", 1).ok, "a missing array element is an error");

    // A long value next to multi-line siblings is written one member per line, indented like them.
    Json big = Json::object();
    for (int k = 0; k < 8; ++k) {
        big["member" + std::to_string(k)] = "value number " + std::to_string(k);
    }
    const std::string text = edited(parsed("{\n    \"a\": 1\n}").set("/big", big));
    require(text.find("\n    \"big\": {\n        \"member0\": \"value number 0\",") != std::string::npos,
            "a long new value is indented by the document's step under its member");
    require(parsed(text).value()["big"] == big, "and reads back as the value");

    // A wrapped one-line object (several members per line) continues on a new line past 110 columns.
    const std::string fixture = readText(aetherFixtures() / "valid/explosion.json");
    const std::string map = "effects/textures/fireball-emission-map-with-a-long-name.png";
    const std::string withMap = edited(parsed(fixture).set("/textures/0/emission", map));
    const std::string lineEnd = fixture.find("\r\n") == std::string::npos ? "\n" : "\r\n";
    require(withMap.find("\"padding\": 2," + lineEnd + "     \"emission\": \"" + map + "\"}") !=
                std::string::npos,
            "the new member starts a line with the indentation of the wrapped object's last line");
    require(edited(parsed(fixture).set("/textures/0/maxMip", 3)).find("\"padding\": 2, \"maxMip\": 3}") !=
                std::string::npos,
            "a short one stays on the line");
}

MM_TEST(jsonRemoveTakesItsComma) {
    const JsonText doc = parsed(R"({"a": 1, "b": 2, "c": 3})");
    require(edited(doc.remove("/a")) == R"({"b": 2, "c": 3})", "first member");
    require(edited(doc.remove("/b")) == R"({"a": 1, "c": 3})", "middle member");
    require(edited(doc.remove("/c")) == R"({"a": 1, "b": 2})", "last member");
    require(edited(parsed(R"({"only": [1]})").remove("/only")) == "{}", "the only member");
    require(edited(parsed("[1, 2, 3]").remove("/1")) == "[1, 3]", "an array element");
    require(edited(parsed("{\n  \"a\": 1,\n  \"b\": 2\n}").remove("/b")) == "{\n  \"a\": 1\n}",
            "the last member of a multi-line object, with the comma before it");

    const std::string fixture = readText(aetherFixtures() / "valid/explosion.json");
    const std::string withoutEmbers = edited(parsed(fixture).remove("/emitters/2"));
    Json expected = parsed(fixture).value();
    expected["emitters"].erase(2);
    require(parsed(withoutEmbers).value() == expected,
            "removing an emitter of explosion.json removes just it");
    require(withoutEmbers.find("\"id\": \"embers\"") == std::string::npos, "the embers emitter is gone");
}

MM_TEST(jsonInsertAndMoveElements) {
    const JsonText doc = parsed("[1, 2]");
    require(edited(doc.insert("", 0, 0)) == "[0, 1, 2]", "before the first");
    require(edited(doc.insert("", 1, 9)) == "[1, 9, 2]", "between");
    require(edited(doc.append("", 3)) == "[1, 2, 3]", "after the last");
    require(edited(parsed("{\"a\": []}").append("/a", Json::object({{"at", 0}}))) == R"({"a": [{"at": 0}]})",
            "into an empty array");
    require(edited(parsed("{\"a\": 1}").append("/list", 5)) == R"({"a": 1, "list": [5]})",
            "append creates a missing array");
    require(edited(parsed("[\n  1,\n  2\n]").append("", 3)) == "[\n  1,\n  2,\n  3\n]", "multi-line arrays");
    const JsonText ids = parsed(R"([{"id": "a"}, {"id": "b"}, {"id": "c"}])");
    require(edited(ids.move("", 0, 2)) == R"([{"id": "b"}, {"id": "c"}, {"id": "a"}])", "move to the end");
    require(edited(ids.move("", 2, 0)) == R"([{"id": "c"}, {"id": "a"}, {"id": "b"}])", "move to the front");
}

MM_TEST(jsonNumbersAreShortest) {
    require(formatNumber(0.1) == "0.1", "0.1");
    require(formatNumber(1e-7) == "1e-07", "small numbers in exponent form");
    require(formatNumber(40.0) == "40", "whole doubles without a fraction");
    require(std::stod(formatNumber(0.1 + 0.2)) == 0.1 + 0.2, "round trip of 0.30000000000000004");
    require(edited(parsed("{\"n\": 1.50}").set("/n", 3)) == "{\"n\": 3}", "integers stay integers");
    require(edited(parsed("{\"n\": 1}").set("/n", 2.5)) == "{\"n\": 2.5}", "doubles");
    require(!parsed("{\"n\": 1}").set("/n", std::nan("")).ok, "NaN cannot be written");
    JsonError error;
    require(!JsonText::parse("{\"n\": 1e400}", &error), "a number beyond double is refused");
}

MM_TEST(jsonErrorsHaveLineAndColumn) {
    JsonError error;
    require(!JsonText::parse("{\"a\": 1,\n  \"b\": }", &error), "a missing value is an error");
    require(error.position.line == 2 && error.position.column == 8, "at line 2, column 8: " + error.text());
    require(!JsonText::parse(R"({"a": 1, "a": 2})", &error), "duplicate keys are refused");
    require(error.message.find("twice") != std::string::npos, "and say so");
    require(!JsonText::parse("{\"a\": \"\x01\"}", &error), "control characters in strings are refused");
    const JsonText doc = parsed("{\"name\": \"caf\\u00e9 \\ud83d\\ude00\"}");
    require(doc.value()["name"] == "caf\xC3\xA9 \xF0\x9F\x98\x80", "escapes become UTF-8");
    const JsonText lines = parsed("{\n  \"x\": {\n    \"\xC3\xA9\": 5\n  }\n}");
    require(lines.positionOf("/x/\xC3\xA9").line == 3 && lines.positionOf("/x/\xC3\xA9").column == 5,
            "positions of members are their keys'");
    require(lines.positionOf("/x/missing").line == 2, "a missing member is reported where its object is");
}

MM_TEST(jsonStablePaths) {
    const JsonText doc = parsed(readText(aetherFixtures() / "valid/explosion.json"));
    const Json& root = doc.value();
    require(stablePathOf(root, "/emitters/1/particle/restitution") == "emitters[debris]/particle/restitution",
            "emitters by id");
    require(stablePathOf(root, "/parameters/0/default") == "parameters[power]/default", "parameters by name");
    require(stablePathOf(root, "/medium/1/amount") == "medium[1]/amount", "medium events by index");
    require(stablePathOf(root, "/emitters/1/events/0/count/1") == "emitters[debris]/events[0]/count[1]",
            "nested arrays");
    require(pointerOf(root, "emitters[debris]/particle/restitution") == "/emitters/1/particle/restitution",
            "and back");
    require(pointerOf(root, "emitters[embers]/particle/colourOverLife[1][1]") ==
                "/emitters/2/particle/colourOverLife/1/1",
            "through arrays of arrays");
    require(!pointerOf(root, "emitters[gone]/particle").has_value(), "a missing element gives nothing");
    JsonEditor editor(doc);
    editor.move("/emitters", 0, 2);
    require(pointerOf(editor.document()->value(), "emitters[debris]/particle/restitution") ==
                "/emitters/0/particle/restitution",
            "a stable path follows its emitter when the order changes");
}

MM_TEST(fieldDiffThreeWay) {
    const Json base = parsed(readText(aetherFixtures() / "valid/explosion.json")).value();
    Json local = base, external = base;
    local["emitters"][1]["particle"]["restitution"] = 0.5; // both change one field differently
    external["emitters"][1]["particle"]["restitution"] = 0.7;
    local["cost"]["maxParticles"] = 80;    // local only
    external["emitters"].erase(2);         // external removes an emitter
    external["name"] = "Bigger explosion"; // external only
    const FieldDiff diff = threeWayDiff(base, local, external);
    const auto change = [&](const std::string& path) -> const FieldChange* {
        for (const FieldChange& c : diff.changes) {
            if (c.path == path) {
                return &c;
            }
        }
        return nullptr;
    };
    const FieldChange* both = change("emitters[debris]/particle/restitution");
    require(both && both->conflict, "the same field changed on both sides is a conflict");
    require(both->local == Json(0.5) && both->external == Json(0.7) && both->base == Json(0.4),
            "with all values");
    require(change("cost/maxParticles") && !change("cost/maxParticles")->conflict &&
                change("cost/maxParticles")->externalChange == ChangeKind::None,
            "a local-only change");
    const FieldChange* removed = change("emitters[embers]");
    require(removed && removed->externalChange == ChangeKind::Removed && !removed->conflict,
            "a removed emitter is one change at its identity");
    require(change("name") && change("name")->externalChange == ChangeKind::Changed,
            "an external-only change");
    require(diff.conflicts() == 1 && diff.changes.size() == 4, "nothing else differs");
    require(describe(*both).find("(conflict)") != std::string::npos, "described for people");
    require(twoWayDiff(base, base).empty(), "equal documents have no differences");
}

MM_TEST(jsonKeepsCrlfAndRefusesMissingElements) {
    const std::string text = "{\r\n  \"a\": 1\r\n}\r\n";
    const std::string one = edited(parsed(text).set("/b", Json{{"c", 1}}));
    const std::string many = edited(
        parsed(text).set("/d", Json{{"long", std::string(100, 'x')}, {"other", std::string(20, 'y')}}));
    for (const std::string& out : {one, many}) {
        for (std::size_t k = 0; k < out.size(); ++k) {
            require(out[k] != '\n' || (k > 0 && out[k - 1] == '\r'), "every line break stays CRLF: " + out);
        }
    }
    const JsonEdit missing = parsed("{}").set("/textures/0/path", "x.png");
    require(!missing.ok, "a missing array element is an error, not an object named \"0\"");
    require(edited(parsed("{}").set("/emitter/particle/size", 1)) ==
                R"({"emitter": {"particle": {"size": 1}}})",
            "missing objects are still created");
}
