#include "prkos/input/actions.hpp"

#include <stdexcept>

namespace prkos::input {

ActionId ActionSet::add(std::string name) {
    if (find(name)) {
        throw std::runtime_error("input: action '" + name + "' is already defined");
    }
    if (count() >= maxActions) {
        throw std::runtime_error("input: more than " + std::to_string(maxActions) + " actions");
    }
    names_.push_back(std::move(name));
    return {count() - 1};
}

std::optional<ActionId> ActionSet::find(std::string_view name) const {
    for (std::size_t i = 0; i < names_.size(); ++i) {
        if (names_[i] == name) {
            return ActionId{static_cast<int>(i)};
        }
    }
    return std::nullopt;
}

} // namespace prkos::input
