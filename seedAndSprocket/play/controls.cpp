#include "play/controls.hpp"

#include <algorithm>

namespace seedAndSprocket::play {
namespace input = prkos::input;
using input::GamepadAxis;
using input::GamepadButton;
using input::Key;
using input::Source;

PlayActions::PlayActions()
    : left(set.add("left")), right(set.add("right")), up(set.add("up")), down(set.add("down")),
      jump(set.add("jump")), letGo(set.add("letGo")), walk(set.add("walk")), aerial(set.add("aerial")),
      swing(set.add("swing")), throwSeed(set.add("throw")), respawn(set.add("respawn")),
      switchCharacter(set.add("switch")) {}

input::Bindings keyboardBindings(const PlayActions& a) {
    // (the prototype's KEYMAP and UDMAP - the up arrow and W are up, and up jumps -, Space, Shift, C, J / X,
    // B, R, Tab)
    input::Bindings b;
    b.bind(a.left, Source::key(Key::Left));
    b.bind(a.left, Source::key(Key::A));
    b.bind(a.right, Source::key(Key::Right));
    b.bind(a.right, Source::key(Key::D));
    b.bind(a.up, Source::key(Key::Up));
    b.bind(a.up, Source::key(Key::W));
    b.bind(a.down, Source::key(Key::Down));
    b.bind(a.down, Source::key(Key::S));
    b.bind(a.jump, Source::key(Key::Z));
    b.bind(a.jump, Source::key(Key::K));
    b.bind(a.jump, Source::key(Key::Space));
    b.bind(a.letGo, Source::key(Key::Space));
    b.bind(a.walk, Source::key(Key::LeftShift));
    b.bind(a.walk, Source::key(Key::RightShift));
    b.bind(a.aerial, Source::key(Key::C));
    b.bind(a.swing, Source::key(Key::J));
    b.bind(a.swing, Source::key(Key::X));
    b.bind(a.throwSeed, Source::key(Key::B));
    b.bind(a.respawn, Source::key(Key::R));
    b.bind(a.switchCharacter, Source::key(Key::Tab));
    return b;
}

input::Bindings gamepadBindings(const PlayActions& a, int pad) {
    input::Bindings b;
    b.gamepad = pad;
    b.bind(a.left, Source::button(GamepadButton::DpadLeft));
    b.bind(a.left, Source::axis(GamepadAxis::LeftX, -1));
    b.bind(a.right, Source::button(GamepadButton::DpadRight));
    b.bind(a.right, Source::axis(GamepadAxis::LeftX, 1));
    b.bind(a.up, Source::button(GamepadButton::DpadUp));
    b.bind(a.up, Source::axis(GamepadAxis::LeftY, -1));
    b.bind(a.down, Source::button(GamepadButton::DpadDown));
    b.bind(a.down, Source::axis(GamepadAxis::LeftY, 1));
    b.bind(a.jump, Source::button(GamepadButton::South));
    b.bind(a.letGo, Source::button(GamepadButton::East));
    b.bind(a.walk, Source::button(GamepadButton::LeftShoulder));
    b.bind(a.aerial, Source::button(GamepadButton::North));
    b.bind(a.swing, Source::button(GamepadButton::West));
    b.bind(a.swing, Source::axis(GamepadAxis::RightTrigger, 1));
    b.bind(a.throwSeed, Source::button(GamepadButton::RightShoulder));
    b.bind(a.respawn, Source::button(GamepadButton::Back));
    b.bind(a.switchCharacter, Source::button(GamepadButton::Start));
    return b;
}

input::Bindings defaultBindings(const PlayActions& a, int source) {
    return source == 0 ? keyboardBindings(a) : gamepadBindings(a, source - 1);
}

void ControlAssignment::assign(int source, std::vector<CharacterRef> characters) {
    for (auto& list : owned_) {
        std::erase_if(list, [&](const CharacterRef& c) {
            return std::find(characters.begin(), characters.end(), c) != characters.end();
        });
    }
    if (source >= sources()) {
        owned_.resize(static_cast<std::size_t>(source) + 1);
        driven_.resize(static_cast<std::size_t>(source) + 1, 0);
    }
    owned_[static_cast<std::size_t>(source)] = std::move(characters);
    driven_[static_cast<std::size_t>(source)] = 0;
    for (std::size_t s = 0; s < owned_.size(); ++s) {
        if (driven_[s] >= static_cast<int>(owned_[s].size())) {
            driven_[s] = 0;
        }
    }
}

void ControlAssignment::drive(int source, CharacterRef character) {
    if (source < 0 || source >= sources()) {
        return;
    }
    const auto& list = owned_[static_cast<std::size_t>(source)];
    const auto at = std::find(list.begin(), list.end(), character);
    if (at != list.end()) {
        driven_[static_cast<std::size_t>(source)] = static_cast<int>(at - list.begin());
    }
}

void ControlAssignment::switchNext(int source) {
    if (source < 0 || source >= sources() || owned_[static_cast<std::size_t>(source)].empty()) {
        return;
    }
    auto& d = driven_[static_cast<std::size_t>(source)];
    d = (d + 1) % static_cast<int>(owned_[static_cast<std::size_t>(source)].size());
}

std::optional<CharacterRef> ControlAssignment::driven(int source) const {
    if (source < 0 || source >= sources() || owned_[static_cast<std::size_t>(source)].empty()) {
        return std::nullopt;
    }
    return owned_[static_cast<std::size_t>(source)]
                 [static_cast<std::size_t>(driven_[static_cast<std::size_t>(source)])];
}

std::optional<CharacterRef> ControlAssignment::next(int source) const {
    ControlAssignment after = *this;
    after.switchNext(source);
    return after.driven(source);
}

std::optional<int> ControlAssignment::driverOf(CharacterRef character) const {
    for (int s = 0; s < sources(); ++s) {
        if (driven(s) == character) {
            return s;
        }
    }
    return std::nullopt;
}

std::optional<int> ControlAssignment::ownerOf(CharacterRef character) const {
    for (int s = 0; s < sources(); ++s) {
        const auto& list = owned_[static_cast<std::size_t>(s)];
        if (std::find(list.begin(), list.end(), character) != list.end()) {
            return s;
        }
    }
    return std::nullopt;
}

const std::vector<CharacterRef>& ControlAssignment::owned(int source) const {
    static const std::vector<CharacterRef> none;
    return source >= 0 && source < sources() ? owned_[static_cast<std::size_t>(source)] : none;
}

CharacterButtons ControlReader::read(const input::ActionFrame& f, const PlayActions& a, bool drivingBatter) {
    // (the prototype's keyboard handler: up jumps, unless the swing is held while she is driven; a jump's
    // press counts only when the jump was up before - one jump state for all its keys)
    if (f.pressed(a.up)) {
        upJump_ = !(f.held(a.swing) && drivingBatter);
    }
    if (!f.held(a.up)) {
        upJump_ = false;
    }
    const bool jump = f.held(a.jump) || upJump_;
    const bool aerial = f.held(a.aerial);
    CharacterButtons b;
    b.left = f.held(a.left);
    b.right = f.held(a.right);
    b.up = f.held(a.up);
    b.down = f.held(a.down);
    b.jumpHeld = jump;
    b.jumpPressed = jump && !jumpHeld_;
    b.letGo = f.held(a.letGo);
    b.walk = f.held(a.walk);
    b.aerialPressed = aerial && !aerialHeld_;
    b.swing = f.held(a.swing);
    jumpHeld_ = jump;
    aerialHeld_ = aerial;
    throwPressed = f.pressed(a.throwSeed);
    respawnPressed = f.pressed(a.respawn);
    switchPressed = f.pressed(a.switchCharacter);
    return b;
}

void CommandGate::close(const input::ActionFrame& frame) {
    closed_ = true;
    spent_ = frame.heldBits;
}

input::ActionFrame CommandGate::pass(const input::ActionFrame& frame, const PlayActions& a) {
    const auto bit = [](input::ActionId action) { return static_cast<std::size_t>(action.index); };
    if (!closed_) {
        spent_ &= frame.heldBits & ~frame.pressedBits; // (let go and pressed again within one frame)
    } else {
        spent_ &= frame.heldBits;
        for (std::size_t i = 0; i < static_cast<std::size_t>(a.set.count()); ++i) {
            const bool direction = i == bit(a.left) || i == bit(a.right) || i == bit(a.up) ||
                                   i == bit(a.down) || i == bit(a.walk);
            if (frame.heldBits.test(i) && !direction) {
                spent_.set(i);
            }
        }
    }
    std::bitset<input::maxActions> passes;
    if (!closed_) {
        passes = ~spent_;
    }
    passes.set(bit(a.switchCharacter));
    input::ActionFrame out = frame;
    out.heldBits &= passes;
    out.pressedBits &= passes;
    out.releasedBits &= passes;
    for (std::size_t i = 0; i < out.values.size(); ++i) {
        out.values[i] = passes.test(i) ? out.values[i] : 0;
    }
    return out;
}

} // namespace seedAndSprocket::play
