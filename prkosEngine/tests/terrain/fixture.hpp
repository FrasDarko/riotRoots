// The fixtures of the terrain tests: what the generator gave for fixed inputs, recorded by the tests
// themselves.
//
// A fixture (prkosEngine/tests/fixtures/terrain) holds inputs and fingerprints: hashes, counts and
// values. A test program recomputes every fingerprint and compares it with the fixture. Started with
// `--record` before its other arguments, it stores what it computed in the fixture instead (the inputs
// stay as they are) and writes the file back:
//
//     terrain_pipeline_tests --record prkosEngine/tests/fixtures/terrain/pipeline-reference.json
//
// Record only after a deliberate change of the generator's output, then read the fixture's diff before
// committing it: every changed fingerprint is a changed terrain. A recording of an unchanged generator
// rewrites every file byte for byte.
#pragma once
#include "prkos/procgen/terrain/jsFormat.hpp"

#include <nlohmann/json.hpp>

#include <cstring>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>

namespace terrainTest {
/// Fixtures keep the order of their members, so a recorded file differs from the old one only where a
/// value changed.
using json = nlohmann::ordered_json;

/// True when the program was started with `--record`: the checks store what they computed.
inline bool recording = false;

/// Take a leading `--record` from the arguments: afterwards argv[1] is the first real argument.
inline void takeRecordFlag(int& argc, char**& argv) {
    if (argc > 1 && std::strcmp(argv[1], "--record") == 0) {
        recording = true;
        argv[1] = argv[0];
        argv++;
        argc--;
    }
}

inline std::string readText(const std::string& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) {
        throw std::runtime_error("cannot read " + path);
    }
    return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}
inline json readFixture(const std::string& path) {
    return json::parse(readText(path));
}

/// Any JSON value as compact text, every number formatted by JsonWriter (as the generator writes its
/// own JSON), so that a fixture recorded again from unchanged values is the same text.
inline void writeValue(prkos::terrain::JsonWriter& out, const json& value) {
    if (value.is_object()) {
        out.beginObject();
        for (const auto& [key, member] : value.items()) {
            out.key(key);
            writeValue(out, member);
        }
        out.endObject();
    } else if (value.is_array()) {
        out.beginArray();
        for (const json& element : value) {
            writeValue(out, element);
        }
        out.endArray();
    } else if (value.is_number()) {
        out.number(value.get<double>());
    } else if (value.is_string()) {
        out.string(value.get_ref<const std::string&>());
    } else if (value.is_boolean()) {
        out.boolean(value.get<bool>());
    } else {
        out.null();
    }
}
inline std::string stringify(const json& value) {
    prkos::terrain::JsonWriter out;
    writeValue(out, value);
    return out.text();
}

/// Write a recorded fixture: one line of compact JSON and a line break.
inline void writeFixture(const std::string& path, const json& value) {
    std::ofstream file(path, std::ios::binary);
    if (!file || !(file << stringify(value) << '\n')) {
        throw std::runtime_error("cannot write " + path);
    }
}
} // namespace terrainTest
