#include "prkos/input/bindings.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace prkos::input {
namespace {

// A source's value on one gamepad, 0..1.
double padValue(const Gamepad& pad, const Source& source, double deadZone) {
    if (!pad.connected) {
        return 0;
    }
    if (source.kind == Source::Kind::GamepadButton) {
        return pad.buttons.test(index(source.buttonCode)) ? 1 : 0;
    }
    const double along = pad.axes[index(source.axisCode)] * source.direction;
    if (along <= deadZone || deadZone >= 1) {
        return 0;
    }
    return std::min(1.0, (along - deadZone) / (1 - deadZone));
}

double sourceValue(const Devices& devices, const Bindings& bindings, const Source& source) {
    if (source.kind == Source::Kind::Key) {
        return devices.key(source.keyCode) ? 1 : 0;
    }
    if (bindings.gamepad >= 0) {
        return bindings.gamepad < maxGamepads
                   ? padValue(devices.gamepads[static_cast<std::size_t>(bindings.gamepad)], source,
                              bindings.deadZone)
                   : 0;
    }
    double strongest = 0;
    for (const Gamepad& pad : devices.gamepads) {
        strongest = std::max(strongest, padValue(pad, source, bindings.deadZone));
    }
    return strongest;
}

} // namespace

std::string name(const Source& source) {
    switch (source.kind) {
    case Source::Kind::Key:
        return "Key:" + std::string(name(source.keyCode));
    case Source::Kind::GamepadButton:
        return "Pad:" + std::string(name(source.buttonCode));
    case Source::Kind::GamepadAxis:
        return "Pad:" + std::string(name(source.axisCode)) + (source.direction < 0 ? "-" : "+");
    }
    return {};
}

Source sourceNamed(std::string_view text) {
    const auto fail = [&]() -> Source {
        throw std::runtime_error("input: unknown source '" + std::string(text) + "'");
    };
    if (text.starts_with("Key:")) {
        const std::optional<Key> key = keyNamed(text.substr(4));
        return key && *key != Key::Unknown ? Source::key(*key) : fail();
    }
    if (text.starts_with("Pad:")) {
        const std::string_view rest = text.substr(4);
        if (const std::optional<GamepadButton> button = gamepadButtonNamed(rest)) {
            return Source::button(*button);
        }
        if (!rest.empty() && (rest.back() == '+' || rest.back() == '-')) {
            if (const std::optional<GamepadAxis> axis = gamepadAxisNamed(rest.substr(0, rest.size() - 1))) {
                return Source::axis(*axis, rest.back() == '-' ? -1 : 1);
            }
        }
    }
    return fail();
}

void Bindings::bind(ActionId action, Source source) {
    entries.push_back({action, source});
}

void Bindings::clear(ActionId action) {
    std::erase_if(entries, [&](const Entry& e) { return e.action == action; });
}

std::vector<Source> Bindings::sources(ActionId action) const {
    std::vector<Source> out;
    for (const Entry& e : entries) {
        if (e.action == action) {
            out.push_back(e.source);
        }
    }
    return out;
}

std::array<double, maxActions> Bindings::values(const Devices& devices) const {
    std::array<double, maxActions> out{};
    for (const Entry& e : entries) {
        if (e.action.index < 0 || e.action.index >= maxActions) {
            continue;
        }
        double& value = out[static_cast<std::size_t>(e.action.index)];
        value = std::max(value, sourceValue(devices, *this, e.source));
    }
    return out;
}

std::string toJson(const ActionSet& actions, const Bindings& bindings) {
    nlohmann::ordered_json doc;
    doc["gamepad"] = bindings.gamepad;
    doc["deadZone"] = bindings.deadZone;
    doc["pressThreshold"] = bindings.pressThreshold;
    nlohmann::ordered_json& list = doc["actions"] = nlohmann::ordered_json::object();
    for (int i = 0; i < actions.count(); ++i) {
        nlohmann::ordered_json names = nlohmann::ordered_json::array();
        for (const Source& source : bindings.sources({i})) {
            names.push_back(name(source));
        }
        list[actions.name({i})] = std::move(names);
    }
    return doc.dump(2) + "\n";
}

Bindings bindingsFromJson(const ActionSet& actions, std::string_view json) {
    nlohmann::json doc;
    try {
        doc = nlohmann::json::parse(json);
    } catch (const nlohmann::json::exception& error) {
        throw std::runtime_error(std::string("input: bindings are not valid JSON: ") + error.what());
    }
    Bindings out;
    try {
        out.gamepad = doc.value("gamepad", -1);
        out.deadZone = doc.value("deadZone", out.deadZone);
        out.pressThreshold = doc.value("pressThreshold", out.pressThreshold);
        if (doc.contains("actions")) {
            for (const auto& [actionName, names] : doc.at("actions").items()) {
                const std::optional<ActionId> action = actions.find(actionName);
                if (!action) {
                    continue;
                }
                for (const auto& sourceName : names) {
                    out.bind(*action, sourceNamed(sourceName.get<std::string>()));
                }
            }
        }
    } catch (const nlohmann::json::exception& error) {
        throw std::runtime_error(std::string("input: bindings have the wrong shape: ") + error.what());
    }
    return out;
}

} // namespace prkos::input
