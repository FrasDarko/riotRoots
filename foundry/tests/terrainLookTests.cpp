// The Rock look section without a window: the edits of a look (style, parameters, palette, colours), and what
// they cost and leave behind in an EditSession - one undo step each, and no piece of the rock generated again
// by an edit that only paints it.
//
//   terrain_look_tests
#include "editing/editSession.hpp"
#include "editing/terrainLook.hpp"

#include <cstdio>
#include <functional>
#include <stdexcept>
#include <string>

namespace {
using foundry::RockStyle;
using prkos::TerrainLook;
using prkos::terrain::PaletteRole;
using prkos::terrain::PALETTES;
using prkos::terrain::Rgb8;

void require(bool ok, const std::string& message) {
    if (!ok) {
        throw std::runtime_error(message);
    }
}

const prkos::LookControl& control(std::string_view name) {
    for (const auto& c : prkos::terrainLookControls) {
        if (c.name == name) {
            return c;
        }
    }
    throw std::runtime_error("no such control");
}

void looks() {
    TerrainLook look;
    require(foundry::rockStyle(look) == RockStyle::Legacy, "a level from before OchreV1 is Legacy");
    foundry::setRockStyle(look, RockStyle::Ochre);
    require(look == TerrainLook::ochre(), "OchreV1 starts with every parameter at its default");

    // Every slider: each default lies on the slider's lattice, so moving away and back gives the very same
    // look; a value is snapped to the step and held within the range.
    for (const auto& c : prkos::terrainLookControls) {
        const std::string name(c.name);
        foundry::setLookParameter(look, c, c.maximum + 100);
        require(look.params.*c.field == c.maximum, name + ": held at the largest value");
        foundry::setLookParameter(look, c, c.minimum - 100);
        require(look.params.*c.field == c.minimum, name + ": held at the smallest value");
        foundry::setLookParameter(look, c, float(foundry::lookDefault(c)) + c.step * 0.3);
        require(look == TerrainLook::ochre(), name + ": moved back to the default it is the default");
    }

    // Choosing the style it has keeps what was tuned; leaving OchreV1 drops it, as a Legacy look has none.
    foundry::setLookParameter(look, control("peel"), 0.6);
    foundry::setRockStyle(look, RockStyle::Ochre);
    require(look.params.peel == 0.6, "choosing OchreV1 again keeps its parameters");
    foundry::setRockStyle(look, RockStyle::Legacy);
    require(look == TerrainLook{}, "the Legacy look has one form");

    // Colours: a preset by name, single roles over it, the preset's colour again.
    look = TerrainLook::ochre();
    foundry::setLookPalette(look, "slate");
    const Rgb8 own{10, 20, 30};
    foundry::setLookColour(look, PaletteRole::Oxide, own);
    foundry::setLookPalette(look, "olive");
    require(look.colour(PaletteRole::Oxide) == own && look.colour(PaletteRole::Body) == PALETTES[3].roles[0],
            "another preset leaves the designer's own colours");
    foundry::setLookColour(look, PaletteRole::Body, PALETTES[3].roles[0]);
    require(!look.colours[0], "the preset's colour is not an override");
    foundry::setLookColour(look, PaletteRole::Oxide, look.colour(PaletteRole::Light));
    require(look.colours[size_t(PaletteRole::Oxide)].has_value(), "another role's colour is one");
    foundry::resetLookColour(look, PaletteRole::Oxide);
    TerrainLook olive = TerrainLook::ochre();
    olive.params.paletteId = 3;
    require(look == olive, "a reset role has the preset's colour again");
    try {
        foundry::setLookPalette(look, "chrome");
        require(false, "an unknown preset is refused");
    } catch (const std::invalid_argument&) {
        require(look == olive, "and changes nothing");
    }
}

// Two levels of rock far apart, so that the terrain has several pieces.
prkos::TerrainBrief twoRocks() {
    prkos::TerrainBrief brief;
    brief.groundY = 24;
    brief.look = TerrainLook::ochre();
    brief.curves = {{u"walk-1", {{0, 16}, {14, 15}, {28, 16}}}, {u"walk-2", {{70, 15}, {84, 14}, {98, 15}}}};
    return brief;
}

void sessionEdits() {
    foundry::EditSession session;
    session.setTerrain(twoRocks());
    const size_t pieces = session.terrain()->pieces.size();
    require(pieces > 2 && session.terrain()->scene.visual.version == prkos::terrain::ochreVisualVersion,
            "the rock has the OchreV1 look and several pieces");

    // One edit of the section: one undo step, and what it generates is what rebuildsRock() says.
    const auto edit = [&](const std::string& what, bool rebuilds,
                          const std::function<void(TerrainLook&)>& change) {
        const auto before = *session.document().terrain;
        auto after = before;
        change(after.look);
        require(after != before, what + " changes the look");
        require(foundry::rebuildsRock(before.look, after.look) == rebuilds, what + ": what it costs");
        const auto plates = prkos::terrain::toJson(session.terrain()->description);
        session.setTerrain(after);
        const auto& terrain = *session.terrain();
        require(terrain.brief == after, what + " reaches the rock");
        if (rebuilds) {
            require(terrain.piecesBuilt > 0, what + " generates rock");
        } else {
            require(terrain.piecesBuilt == 0, what + " generates no piece");
            require(prkos::terrain::toJson(terrain.description) == plates,
                    what + " leaves the rock as it was");
        }
        require(terrain.scene.visual.params == after.look.params &&
                    terrain.scene.colours == after.look.colours,
                what + " reaches the painter");
        require(session.undo() && *session.document().terrain == before && session.terrain()->brief == before,
                what + " is one undo step");
        require(session.redo() && *session.document().terrain == after, what + " can be redone");
    };
    for (const auto& c : prkos::terrainLookControls) {
        edit(std::string(c.name), c.built, [&](TerrainLook& look) {
            foundry::setLookParameter(look, c, look.params.*c.field < c.maximum ? c.maximum : c.minimum);
        });
        edit(std::string(c.name) + " reset", c.built,
             [&](TerrainLook& look) { foundry::setLookParameter(look, c, foundry::lookDefault(c)); });
    }
    require(session.document().terrain->look == TerrainLook::ochre(), "every reset took its edit back");
    for (const char* palette : {"slate", "terracotta", "olive"}) {
        edit(palette, false, [&](TerrainLook& look) { foundry::setLookPalette(look, palette); });
    }
    for (size_t role = 0; role < prkos::terrain::paletteRoleCount; ++role) {
        const auto name = std::string(prkos::terrain::roleName(PaletteRole(role)));
        edit(name, false, [&](TerrainLook& look) {
            foundry::setLookColour(look, PaletteRole(role), {200, 30, std::uint8_t(role)});
        });
    }
    edit("body reset", false, [](TerrainLook& look) { foundry::resetLookColour(look, PaletteRole::Body); });
    edit("Legacy", true, [](TerrainLook& look) { foundry::setRockStyle(look, RockStyle::Legacy); });
    edit("OchreV1", true, [](TerrainLook& look) { foundry::setRockStyle(look, RockStyle::Ochre); });
}
} // namespace

int main() {
    try {
        looks();
        sessionEdits();
        std::puts("terrain look: looks, undo steps and reused rock pass");
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "terrain look: %s\n", error.what());
        return 1;
    }
}
