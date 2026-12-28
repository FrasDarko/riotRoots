/// @file
/// @brief The lamps cast into rooms (prkos/procgen/lightFixtures) in the editor: hung with the Building
/// tool's Lamp mode, chosen, dragged and removed there and with the Select tool, the inspector's lamp
/// section, and the views that show how a lamp came to be. The rules are those of editing/lampEditing.hpp:
/// what cannot be cast is not taken, and the canvas says why where it is.
#include "editor/levelEditor.hpp"
#include "prkos/procgen/lightFixtures/sockets.hpp"
#include "toolkit/numericInput.hpp"
#include "ui/workspaceControls.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <imgui.h>
#include <numbers>
#include <utility>

namespace foundry {
namespace {
using prkos::WorldPoint;
using namespace prkos::lightFixtures;
using prkos::paint::FittingView;

constexpr SDL_Color lampColour{236, 214, 160, 255}, chosenColour{255, 213, 128, 255},
    refusedColour{235, 96, 96, 255}, previewColour{140, 255, 160, 255}, blockedColour{150, 150, 150, 255},
    crossingColour{255, 255, 255, 255};
/// One for every mount of a lamp, by its place among them.
constexpr std::array<SDL_Color, mostMounts> mountColours{
    {{255, 176, 64, 255}, {100, 210, 247, 255}, {186, 140, 255, 255}, {140, 230, 140, 255}}};
constexpr double hangReachM = .8;       // a click this near a side of a room means that side
constexpr double gameWidthM = 8;        // the game shows a room this wide across its window
constexpr std::uint32_t mostSeeds = 24; // tried for a lamp that is hung

struct SideText {
    const char *label, *where;
};
constexpr std::array<SideText, sideCount> sides{{{"Left wall", "on the left wall"},
                                                 {"Right wall", "on the right wall"},
                                                 {"Ceiling", "on the ceiling"},
                                                 {"Floor", "on the floor"}}};

SDL_Color colourOf(std::size_t mount) {
    return mountColours[mount % mountColours.size()];
}
ImVec4 shade(SDL_Color c, float alpha = 1) {
    return {c.r / 255.f, c.g / 255.f, c.b / 255.f, alpha};
}
/// Whether another seed may help: the seed decides about the glass and the branches, not about the walls.
bool dependsOnSeed(LampProblem::Kind kind) {
    using enum LampProblem::Kind;
    return kind == GlassOverlaps || kind == GlassTooSmall || kind == NoWay || kind == TouchesGlass;
}
prkos::Bounds boxOf(const prkos::Ring& ring) {
    const auto [left, right] = std::ranges::minmax(ring, {}, &WorldPoint::x);
    const auto [top, bottom] = std::ranges::minmax(ring, {}, &WorldPoint::y);
    return {left.x, right.x, top.y, bottom.y};
}
/// A convex ring with everything within `by` of it.
prkos::Ring widened(const prkos::Ring& ring, double by) {
    double area = 0;
    for (std::size_t k = 0; k < ring.size(); ++k) {
        const auto a = ring[k], b = ring[(k + 1) % ring.size()];
        area += a.x * b.y - a.y * b.x;
    }
    const double turn = area > 0 ? 1 : -1;
    prkos::Ring wide;
    for (std::size_t k = 0; k < ring.size(); ++k) {
        const auto before = ring[(k + ring.size() - 1) % ring.size()], at = ring[k],
                   after = ring[(k + 1) % ring.size()];
        double from = std::atan2(-(at.x - before.x) * turn, (at.y - before.y) * turn);
        double to = std::atan2(-(after.x - at.x) * turn, (after.y - at.y) * turn);
        if (at == before || at == after) {
            continue;
        }
        double sweep = std::remainder(to - from, 2 * std::numbers::pi);
        const int steps = std::max(1, int(std::abs(sweep) / .3));
        for (int s = 0; s <= steps; ++s) {
            const double angle = from + sweep * s / steps;
            wide.push_back({at.x + by * std::cos(angle), at.y + by * std::sin(angle)});
        }
    }
    return wide;
}
std::uint32_t freshSeed(const prkos::LevelDocument& doc) {
    std::uint32_t last = 0;
    for (const auto& lamp : doc.fixtures) {
        last = std::max(last, lamp.seed);
    }
    return last + 1;
}
} // namespace

// ---- what is there

const Lamp* LevelEditor::selectedLamp() const {
    const auto& lamps = session.document().fixtures;
    const auto lamp = std::ranges::find(lamps, selected, &Lamp::id);
    return kind == Kind::BuildingLamp && lamp != lamps.end() ? &*lamp : nullptr;
}
std::size_t LevelEditor::selectedLampIndex() const {
    return std::size_t(selectedLamp() - session.document().fixtures.data());
}
std::vector<Lamp> LevelEditor::shownFixtures() const {
    auto lamps = session.document().fixtures;
    for (auto& lamp : lamps) {
        if (lampDraft && lampDraft->id == lamp.id) {
            lamp = *lampDraft;
        }
    }
    return lamps;
}
const prkos::buildings::Hollow* LevelEditor::hollowOf(const prkos::Id& room) const {
    for (const auto& building : session.buildings()) {
        for (const auto& hollow : building.hollows) {
            if (std::ranges::find(hollow.rooms, room) != hollow.rooms.end()) {
                return &hollow;
            }
        }
    }
    return nullptr;
}

// ---- the pointer

bool LevelEditor::pickLamp(WorldPoint point, double tolerance, const prkos::Id& previous) {
    const auto& lamps = session.document().fixtures;
    const auto& cast = session.lamps();
    const auto inPlane = [&](std::size_t k) { return WorldPoint{point.x, point.y + liftM(cast[k].depthM)}; };
    const auto choose = [&](std::size_t k, std::optional<LampPart> part) {
        selected = lamps[k].id;
        kind = Kind::BuildingLamp;
        resizeEdges = 0;
        lampGrab = dragging = part.has_value();
        lampPart = std::move(part);
        origin = pointer = point;
        inspector = true;
        (tool == Tool::Building ? focusBuildings : focusSelection) = true;
        dirtyCanvas = true;
        message = !lampPart                           ? "Lamp chosen. Drag its mounts, contacts and balloons."
                  : lampPart->kind == LampPart::Mount ? "Mount chosen. Drag it along the sides of the room."
                  : lampPart->kind == LampPart::Contact
                      ? "Contact chosen. Drag it to shape its balloon."
                      : "Balloon chosen. Drag it to move it with all it holds.";
        return true;
    };
    for (std::size_t k = 0; k < lamps.size(); ++k) {
        if (lamps[k].id == previous) {
            if (auto part = lampPartAt(lamps[k], cast[k], inPlane(k), tolerance)) {
                return choose(k, std::move(part));
            }
        }
    }
    for (std::size_t k = lamps.size(); k-- > 0;) {
        const auto at = inPlane(k);
        const auto* room = hollowOf(lamps[k].room);
        // What the front edge of the ceiling hides cannot be meant.
        if (room && at.y > boxOf(room->box).top + visibleView().rise * cast[k].depthM &&
            liesOn(cast[k], at, tolerance / 3)) {
            return choose(k, lampPartAt(lamps[k], cast[k], at, 0));
        }
    }
    return false;
}

std::optional<LevelEditor::HangPlace> LevelEditor::hangAt(WorldPoint point) const {
    const auto* lamp = ImGui::GetIO().KeyShift ? nullptr : selectedLamp();
    if (lamp && lamp->mounts.size() >= mostMounts) {
        lamp = nullptr;
    }
    const auto& doc = session.document();
    const auto view = visibleView();
    // Where a new lamp of the usual size would lie.
    const double depthM = lamp ? session.lamps()[selectedLampIndex()].depthM
                               : std::max(doc.buildingStyle.depthM - Lamp{}.beforeWallM,
                                          view.gameplayDepthM() + charactersReachM + Lamp{}.glassM / 2);
    const double hiddenM = view.rise * depthM;
    const WorldPoint at{point.x, point.y + liftM(depthM)};
    std::optional<HangPlace> nearest;
    for (const auto& building : session.buildings()) {
        for (const auto& hollow : building.hollows) {
            const auto box = boxOf(hollow.box);
            const bool here = !lamp || std::ranges::find(hollow.rooms, lamp->room) != hollow.rooms.end();
            if (!here || at.x < box.left - hangReachM / 2 || at.x > box.right + hangReachM / 2 ||
                at.y < box.top + hiddenM - hangReachM || at.y > box.bottom + hangReachM / 2) {
                continue;
            }
            const auto place = placeNear(hollow.box, at, hiddenM);
            if (place.farM > (nearest ? nearest->place.farM : hangReachM)) {
                continue;
            }
            // Of the rooms that share the space, the one it is in.
            auto room = lamp ? lamp->room : hollow.rooms.front();
            for (const auto& r : doc.buildingRooms) {
                if (!lamp && at.x >= r.bounds.left && at.x <= r.bounds.right && at.y >= r.bounds.top &&
                    at.y <= r.bounds.bottom && std::ranges::find(hollow.rooms, r.id) != hollow.rooms.end()) {
                    room = r.id;
                }
            }
            nearest =
                HangPlace{room, place, pointOf(hollow.box, place.side, place.at), depthM, lamp != nullptr};
        }
    }
    return nearest;
}

void LevelEditor::pressLamp(WorldPoint point, double tolerance) {
    const auto previous = selected;
    cancelGesture();
    chosenOpening.reset();
    chosenWindow.reset();
    group.clear();
    lampRefusal.reset();
    dirtyCanvas = true;
    if (pickLamp(point, tolerance, previous)) {
        return;
    }
    const auto place = hangAt(point);
    if (!place) {
        selected.clear();
        kind = Kind::None;
        lampPart.reset();
        message = "Click near a wall, the ceiling or the floor of a room to hang a lamp there.";
        return;
    }
    if (place->mount) {
        auto next = *selectedLamp();
        const auto mount = addMount(next, place->place);
        if (changeLamp(next, "Mount added: the mounts take turns to hold the balloons.")) {
            lampPart = LampPart{LampPart::Mount, mount};
        }
        return;
    }
    hangLamp(newLamp(place->room, place->place, freshSeed(session.document())),
             "Lamp hung. Click another side of the room to add a mount to it.");
}

void LevelEditor::followLampGesture(WorldPoint point) {
    if (!lampGrab) {
        const auto next = hangAt(point);
        if (next.has_value() != hangPlace.has_value() || (next && next->at != hangPlace->at)) {
            dirtyCanvas = true;
        }
        hangPlace = next;
        return;
    }
    const auto* lamp = selectedLamp();
    // A press only changes the lamp once the pointer moves: a click chooses.
    if (!lamp || !lampPart || !ImGui::IsMouseDragging(ImGuiMouseButton_Left, 1.f)) {
        return;
    }
    const auto k = selectedLampIndex();
    const auto& cast = session.lamps()[k];
    const WorldPoint by{point.x - origin.x, point.y - origin.y};
    Lamp next = *lamp;
    if (lampPart->kind == LampPart::Mount) {
        const auto* room = hollowOf(lamp->room);
        const auto mount = std::ranges::find(lamp->mounts, lampPart->id, &Mount::id);
        if (!room || mount == lamp->mounts.end()) {
            return;
        }
        const auto from = cast.feet[std::size_t(mount - lamp->mounts.begin())].at;
        next = withMountAt(
            *lamp, lampPart->id,
            placeNear(room->box, {from.x + by.x, from.y + by.y}, visibleView().rise * cast.depthM));
    } else {
        next = dragged(*lamp, *lampPart, by);
    }
    if (lampWish == next) {
        return;
    }
    lampWish = next;
    dirtyCanvas = true;
    auto draft = session.draftLamp(next);
    if (const auto why = newProblem(cast, draft.lamps[k])) {
        refuseLamp(*why, next, draft.lamps[k]); // the last that could be cast stays in sight
        return;
    }
    lampRefusal.reset();
    lampDraft = std::move(next);
    draftCast = std::move(draft);
}

void LevelEditor::finishLampGesture() {
    const auto next = std::exchange(lampDraft, std::nullopt);
    const bool moved = std::exchange(lampWish, std::nullopt).has_value();
    lampGrab = false;
    draftCast = {};
    dirtyCanvas = true;
    if (!moved || lampRefusal || !next || !lampPart) {
        return; // a click chooses; what could not be cast leaves the lamp as it was, and the reason in sight
    }
    changeLamp(*next, lampPart->kind == LampPart::Mount     ? "Mount moved."
                      : lampPart->kind == LampPart::Contact ? "Contact moved."
                                                            : "Balloon moved.");
}

// ---- changes

void LevelEditor::refuseLamp(const LampProblem& why, const Lamp& lamp, const CastLamp& tried) {
    lampRefusal = LampRefusal{placeOf(why, lamp, tried), tried.depthM, inWords(why)};
    message = "Not possible: " + lampRefusal->why + ".";
    dirtyCanvas = true;
}

bool LevelEditor::changeLamp(const Lamp& next, const char* said, bool amend) {
    const auto k = selectedLampIndex();
    editStart = SDL_GetTicksNS();
    lampRefusal.reset();
    dirtyCanvas = true;
    if (!next.valid()) {
        message = "A lamp value is outside its range.";
        return false;
    }
    const auto draft = session.draftLamp(next);
    if (const auto why = newProblem(session.lamps()[k], draft.lamps[k])) {
        refuseLamp(*why, next, draft.lamps[k]);
        return false;
    }
    const auto supply = selectedLamp()->supply;
    session.setLamp(next, amend);
    editName = "lamp";
    message = said;
    if (std::ranges::find(next.mounts, supply, &Mount::id) == next.mounts.end()) {
        message += " Its supply is now behind " + nameOf(next.supply) + ".";
    }
    return true;
}

bool LevelEditor::hangLamp(Lamp lamp, const char* said) {
    editStart = SDL_GetTicksNS();
    // With the identifier it will get, so that what is tried is what is hung.
    auto copy = session.document();
    lamp.id = copy.allocateId("lamp");
    const auto wanted = lamp;
    std::optional<LampProblem> first;
    std::optional<CastLamp> tried;
    for (std::uint32_t n = 0; n < mostSeeds; ++n) {
        lamp.seed = wanted.seed + n;
        const auto draft = session.draftLamp(lamp);
        const auto& made = draft.lamps.back();
        if (made.problems.empty()) {
            selected = session.addLamp(lamp);
            kind = Kind::BuildingLamp;
            lampPart.reset();
            lampRefusal.reset();
            inspector = true;
            focusBuildings = tool == Tool::Building;
            editName = "lamp";
            message = said;
            dirtyCanvas = true;
            return true;
        }
        if (!first) {
            first = made.problems.front();
            tried = made;
        }
        if (!dependsOnSeed(made.problems.front().kind)) {
            break;
        }
    }
    refuseLamp(*first, wanted, *tried);
    return false;
}

void LevelEditor::copyLamp(const prkos::Id& room) {
    auto copy = copyFor(*selectedLamp(), room);
    auto doc = session.document();
    copy.id = doc.allocateId("lamp"); // the one it will get
    const auto stands = [&](std::size_t mount) {
        return session.draftLamp(copy).lamps.back().feet[mount].stands;
    };
    std::string moved;
    for (std::size_t m = 0; m < copy.mounts.size() && hollowOf(room); ++m) {
        const double wanted = copy.mounts[m].at;
        for (int step = 1; !stands(m); ++step) {
            // A twentieth of the side further off each time, to either side in turn.
            copy.mounts[m].at = wanted + (step % 2 ? 1 : -1) * .05 * ((step + 1) / 2);
            if (step > 40) {
                copy.mounts[m].at = wanted; // the refusal says what is wrong with it
                break;
            }
            copy.mounts[m].at = std::clamp(copy.mounts[m].at, 0., 1.);
        }
        if (copy.mounts[m].at != wanted) {
            moved += (moved.empty() ? "" : ", ") + nameOf(copy.mounts[m].id);
        }
    }
    hangLamp(copy, moved.empty()
                       ? "Lamp copied."
                       : ("Lamp copied. Moved along the side, off an opening: " + moved + ".").c_str());
}

void LevelEditor::leaveMount(const prkos::Id& mount) {
    const auto* lamp = selectedLamp();
    if (!lamp) {
        return;
    }
    if (lamp->mounts.size() == 1) {
        message = "A lamp needs a mount. Add another first, or delete the lamp.";
        return;
    }
    if (!heldByHand(*lamp, mount).empty()) {
        lampQuestion = LampQuestion{mount, 0};
        return;
    }
    auto next = *lamp;
    removeMount(next, mount, std::nullopt);
    if (changeLamp(next, "Mount removed: the others hold its balloons.")) {
        lampPart.reset();
    }
}

void LevelEditor::deleteLamp() {
    const auto* lamp = selectedLamp();
    if (!lamp) {
        return;
    }
    auto next = *lamp;
    if (lampPart && lampPart->kind == LampPart::Mount) {
        leaveMount(prkos::Id(lampPart->id));
        return;
    }
    if (lampPart && lampPart->kind == LampPart::Balloon) {
        if (lamp->balloons.size() == 1) {
            message = "A lamp needs a balloon. Choose the lamp itself to delete it.";
            return;
        }
        removeBalloon(next, lampPart->id);
        if (changeLamp(next, "Balloon removed.")) {
            lampPart.reset();
        }
        return;
    }
    if (lampPart) {
        for (auto& balloon : next.balloons) {
            if (std::ranges::find(balloon.contacts, lampPart->id, &Contact::id) == balloon.contacts.end()) {
                continue;
            }
            if (balloon.contacts.size() == 1) {
                message = "A balloon needs a contact. Choose the balloon to remove it.";
                return;
            }
            std::erase_if(balloon.contacts,
                          [&](const Contact& contact) { return contact.id == lampPart->id; });
        }
        if (changeLamp(next, "Contact removed.")) {
            lampPart.reset();
        }
        return;
    }
    session.erase(prkos::Id(lamp->id));
    selected.clear();
    kind = Kind::None;
    editName = "lamp";
    message = "Lamp removed.";
    dirtyCanvas = true;
}

void LevelEditor::lampDialog() {
    constexpr const char* title = "Change the lamp";
    if (lampQuestion && !ImGui::IsPopupOpen(title)) {
        ImGui::OpenPopup(title);
    }
    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing, {.5f, .5f});
    ImGui::SetNextWindowSize({std::min(420.f * ui.scale(), ImGui::GetIO().DisplaySize.x - 20.f), 0});
    if (!ImGui::BeginPopupModal(title, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        return;
    }
    const auto* lamp = selectedLamp();
    std::optional<Lamp> next;
    const char* said = "";
    bool done = !lampQuestion || !lamp || ImGui::IsKeyPressed(ImGuiKey_Escape, false);
    if (!done && !lampQuestion->mount.empty()) {
        const auto leaving = lampQuestion->mount;
        const auto held = heldByHand(*lamp, leaving).size();
        ImGui::TextWrapped("%s holds %zu %s you gave it. Who holds %s when it is gone?",
                           nameOf(leaving).c_str(), held, held == 1 ? "contact" : "contacts",
                           held == 1 ? "it" : "them");
        said = "Mount removed.";
        const auto answer = [&](const std::optional<prkos::Id>& instead) {
            next = *lamp;
            removeMount(*next, leaving, instead);
        };
        if (button("The mounts in turn", "What it held goes back to the automatic assignment.")) {
            answer(std::nullopt);
        }
        for (const auto& mount : lamp->mounts) {
            if (mount.id != leaving) {
                const auto label = nameOf(mount.id) + ", " + sides[std::size_t(mount.side)].where;
                if (button(label.c_str(), "This mount holds them, as if you had given them to it.")) {
                    answer(mount.id);
                }
            }
        }
        done = button(("Keep " + nameOf(leaving)).c_str(), "Change nothing. Escape");
    } else if (!done) {
        const auto lost = lostByHand(*lamp, lampQuestion->balloons);
        ImGui::TextWrapped("%zu of the balloons that would go %s changed by hand.", lost,
                           lost == 1 ? "was" : "were");
        said = "Balloons removed.";
        if (button("Remove them", "Undo brings them back.")) {
            next = *lamp;
            setBalloonCount(*next, lampQuestion->balloons);
        }
        ImGui::SameLine();
        done = button("Keep them", "Change nothing. Escape");
    }
    if (next && changeLamp(*next, said)) {
        lampPart.reset();
    }
    if (done || next) {
        lampQuestion.reset();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

// ---- the canvas

void LevelEditor::drawLampGuides(SDL_Renderer* renderer, const prkos::Camera& camera,
                                 const prkos::Viewport& view, float scale) {
    const double px = scale / camera.pixelsPerMeter(view); // a display point in metres
    double lift = 0;                                       // of the lamp being drawn
    const auto line = [&](WorldPoint a, WorldPoint b) {
        const auto p = camera.project({a.x, a.y - lift}, view), q = camera.project({b.x, b.y - lift}, view);
        checkSdl(SDL_RenderLine(renderer, float(p.x), float(p.y), float(q.x), float(q.y)), "Draw a lamp");
    };
    const auto path = [&](const auto& points, bool closed, std::size_t every = 1) {
        for (std::size_t k = 0; k + 1 < points.size() + std::size_t(closed); ++k) {
            if (k / every % 2 == 0 || every == 1) {
                line(points[k], points[(k + 1) % points.size()]);
            }
        }
    };
    const auto circle = [&](WorldPoint at, double radius) {
        std::array<WorldPoint, 16> ring;
        for (std::size_t k = 0; k < ring.size(); ++k) {
            const double a = double(k) * std::numbers::pi / 8;
            ring[k] = {at.x + radius * std::cos(a), at.y + radius * std::sin(a)};
        }
        path(ring, true);
    };
    const auto note = [&](WorldPoint at, double right, double down, std::string text, SDL_Color colour) {
        auto pixel = camera.project({at.x, at.y - lift}, view);
        pixel.x += right * scale;
        pixel.y += down * scale;
        canvasNotes.push_back({pixel, std::move(text), colour});
    };
    const auto cross = [&](WorldPoint at, double size) {
        line({at.x - size, at.y - size}, {at.x + size, at.y + size});
        line({at.x + size, at.y - size}, {at.x - size, at.y + size});
    };

    const bool lampMode = tool == Tool::Building && buildingMode == BuildingMode::Lamp;
    const auto lamps = shownFixtures();
    const auto& cast = shownLamps();
    const bool any = kind == Kind::BuildingLamp;
    for (std::size_t k = 0; k < std::min(lamps.size(), cast.size()); ++k) {
        const auto& lamp = lamps[k];
        const auto& made = cast[k];
        const auto& plan = made.plan;
        const bool chosen = any && lamp.id == selected;
        lift = liftM(made.depthM);
        if (lampDiagnostics && (chosen || !any)) {
            // What stands in the way and how far the branches keep from it and from glass.
            for (const auto& ring : made.blocked) {
                color(renderer, blockedColour);
                path(ring, true);
                path(widened(ring, made.clearM), true, 2);
            }
            for (const auto& glass : plan.glass) {
                color(renderer, blockedColour);
                path(widened({glass.rim.begin(), glass.rim.end()}, made.clearM), true, 2);
            }
            for (const auto& branch : plan.branches) {
                color(renderer, colourOf(branch.mount));
                path(branch.points, false);
                if (branch.rerouted) {
                    color(renderer, refusedColour);
                    path(branch.straight, false, 2);
                }
            }
            color(renderer, crossingColour);
            for (const auto& crossing : plan.crossings) {
                circle(crossing.at, 5 * px);
            }
            for (const auto& glass : plan.glass) {
                for (const auto& contact : glass.contacts) {
                    color(renderer, colourOf(contact.mount));
                    line(contact.point, {contact.point.x + contact.normal.x * 14 * px,
                                         contact.point.y + contact.normal.y * 14 * px});
                }
            }
            char text[160];
            std::snprintf(text, sizeof text, "%s: depth %.2f to %.2f m, material %zu, %zu triangles",
                          prkos::idText(lamp.id).c_str(), made.depthM - lamp.glassM / 2,
                          made.depthM + lamp.glassM / 2, k,
                          made.surfaces ? (made.surfaces->wall.size() + made.surfaces->metal.size() +
                                           made.surfaces->glass.size()) /
                                              3
                                        : 0);
            if (!made.feet.empty()) {
                note(made.feet.front().at, 14, 14, text, crossingColour);
            }
        }
        if (overlays || chosen || lampMode) {
            for (std::size_t m = 0; m < made.feet.size(); ++m) {
                if (!made.feet[m].stands) {
                    color(renderer, refusedColour);
                    cross(made.feet[m].at, 6 * px);
                }
            }
        }
        if (!chosen && !lampMode) {
            continue;
        }
        for (std::size_t b = 0; b < plan.glass.size(); ++b) {
            const bool balloon = chosen && lampPart == LampPart{LampPart::Balloon, lamp.balloons[b].id};
            color(renderer, balloon ? chosenColour : lampColour);
            path(plan.glass[b].rim, true);
            if (balloon) { // a second outline inside the first
                prkos::Ring inner(plan.glass[b].rim.begin(), plan.glass[b].rim.end());
                for (auto& p : inner) {
                    const auto c = plan.glass[b].center;
                    const double size = std::max(std::hypot(p.x - c.x, p.y - c.y), 1e-9),
                                 t = 1 - 2 * px / size;
                    p = {c.x + (p.x - c.x) * t, c.y + (p.y - c.y) * t};
                }
                path(inner, true);
            }
            if (!chosen) {
                continue;
            }
            if (plan.glass.size() > 1) {
                const auto top = *std::ranges::min_element(plan.glass[b].rim, {}, &WorldPoint::y);
                note(top, -8, -24, nameOf(lamp.balloons[b].id), balloon ? chosenColour : lampColour);
            }
            for (std::size_t c = 0; c < plan.glass[b].contacts.size(); ++c) {
                const auto& contact = plan.glass[b].contacts[c];
                const auto& wanted = lamp.balloons[b].contacts[c];
                color(renderer, colourOf(contact.mount));
                const bool held = lampPart == LampPart{LampPart::Contact, wanted.id};
                circle(contact.point, (held ? 6 : 4) * px);
                if (wanted.mount) { // given by hand
                    circle(contact.point, 2 * px);
                }
            }
        }
        if (!chosen) {
            continue;
        }
        for (std::size_t m = 0; m < made.feet.size(); ++m) {
            const auto& foot = made.feet[m];
            const auto& mount = lamp.mounts[m];
            const auto colour = foot.stands ? colourOf(m) : refusedColour;
            color(renderer, colour);
            const bool held = lampPart == LampPart{LampPart::Mount, mount.id};
            for (const double radius : {8., 7., held ? 11. : 7.}) {
                circle(foot.at, radius * px);
            }
            line(foot.at, {foot.at.x + foot.inward.x * 22 * px, foot.at.y + foot.inward.y * 22 * px});
            note(foot.at, foot.inward.x < -.5 ? 12 : -30, -26,
                 nameOf(mount.id) + (mount.id == lamp.supply && lamp.mounts.size() > 1 ? ", supply" : ""),
                 colour);
        }
    }
    const bool refusedHere =
        lampRefusal && hangPlace &&
        std::hypot(lampRefusal->at.x - hangPlace->at.x, lampRefusal->at.y - hangPlace->at.y) < .5;
    if (hangPlace && lampMode && !lampGrab && !refusedHere) {
        lift = liftM(hangPlace->depthM);
        color(renderer, previewColour);
        circle(hangPlace->at, 8 * px);
        circle(hangPlace->at, 7 * px);
        const std::string what = hangPlace->mount ? "click adds a mount " : "click hangs a lamp ";
        note(hangPlace->at, hangPlace->place.side == Side::Right ? -210 : 14, -8,
             what + sides[std::size_t(hangPlace->place.side)].where, previewColour);
    }
    if (lampRefusal) {
        lift = liftM(lampRefusal->depthM);
        color(renderer, refusedColour);
        cross(lampRefusal->at, 8 * px);
        circle(lampRefusal->at, 12 * px);
        note(lampRefusal->at, 16, -8, lampRefusal->why, refusedColour);
    }
}

// ---- the inspector

void LevelEditor::inspectLamp(prkos::Camera& camera) {
    const auto* lamp = selectedLamp();
    if (!lamp) {
        return;
    }
    const Lamp before = *lamp;
    Lamp next = before;
    const auto k = selectedLampIndex();
    section("LAMP");
    value("ID", prkos::idText(lamp->id) + ", in " + prkos::idText(lamp->room));
    for (const auto& problem : session.lamps()[k].problems) {
        ImGui::PushStyleColor(ImGuiCol_Text, shade(refusedColour));
        ImGui::TextWrapped("%s.", inWords(problem).c_str());
        ImGui::PopStyleColor();
    }
    if (lampRefusal) {
        ImGui::PushStyleColor(ImGuiCol_Text, shade(refusedColour));
        ImGui::TextWrapped("The latest change was not made: %s.", lampRefusal->why.c_str());
        ImGui::PopStyleColor();
    }
    const auto slider = [&](const char* label, double& field, double least, double most, const char* format,
                            const char* hint) {
        float shown = float(field);
        if (ImGui::SliderFloat(label, &shown, float(least), float(most), format,
                               ImGuiSliderFlags_AlwaysClamp)) {
            field = std::clamp(double(shown), least, most);
        }
        traceItem(label);
        tip(hint);
    };
    slider("Glass (m)##lamp", next.glassM, leastGlassM, mostGlassM, "%.2f",
           "About how long one balloon is. The whole lamp's measures follow from it.");
    slider(
        "From the wall (m)##lamp", next.beforeWallM, leastBeforeWallM, mostBeforeWallM, "%.2f",
        "How far in front of the rear wall the lamp hangs, as far as there is room behind the characters.");
    toolkit::inputNumber("Seed##lamp", next.seed);
    traceItem("Seed##lamp");
    tip("Enter applies it. Every seed is another lamp of the same design, always the same one.");
    ImGui::SameLine();
    if (button("Next##lamp", "The next seed with which this lamp can be cast.")) {
        const auto was = next.seed;
        for (std::uint32_t n = 1; n <= mostSeeds; ++n) {
            next.seed = was + n;
            if (!newProblem(session.lamps()[k], session.draftLamp(next).lamps[k])) {
                break;
            }
        }
    }
    inspectLampParts(next);
    inspectLampLook(next);
    if (next != before && selectedLamp()) {
        if (changeLamp(next, "Lamp updated.", amending)) {
            amending = ImGui::IsAnyItemActive();
        }
    } else {
        amending = amending && ImGui::IsAnyItemActive();
    }
    inspectLampView(camera);

    const auto& doc = session.document();
    std::optional<prkos::Id> into;
    ImGui::BeginDisabled(doc.buildingRooms.size() < 2);
    if (ImGui::BeginCombo("Copy into##lamp", "Choose a room...")) {
        for (const auto& room : doc.buildingRooms) {
            if (room.id != before.room &&
                option(prkos::idText(room.id).c_str(), "Hang the same lamp in this room.")) {
                into = room.id;
            }
        }
        ImGui::EndCombo();
    } else {
        traceItem("Copy into##lamp");
        tip("Hang the same lamp in another room, its mounts at the same share of the sides.");
    }
    ImGui::EndDisabled();
    if (into) {
        copyLamp(*into);
        return;
    }
    if (button("Focus lamp", "Fit this lamp in the canvas.")) {
        fit(camera, canvasView, true);
    }
    ImGui::SameLine();
    if (button("Delete lamp", "Remove this lamp.")) {
        lampPart.reset();
        deleteLamp();
    }
}

void LevelEditor::inspectLampParts(Lamp& next) {
    const auto choose = [&](LampPart part) {
        lampPart = lampPart == part ? std::nullopt : std::optional(std::move(part));
        dirtyCanvas = true;
    };
    section("MOUNTS");
    std::optional<prkos::Id> leaving;
    for (std::size_t m = 0; m < next.mounts.size(); ++m) {
        auto& mount = next.mounts[m];
        const auto name = nameOf(mount.id);
        ImGui::PushID(name.c_str());
        ImGui::PushStyleColor(ImGuiCol_Text, shade(colourOf(m)));
        const LampPart part{LampPart::Mount, mount.id};
        if (ImGui::Selectable(name.c_str(), lampPart == part, 0, {ImGui::GetFontSize() * 2.2f, 0})) {
            choose(part);
        }
        ImGui::PopStyleColor();
        traceItem(("Mount " + name).c_str());
        tip("Choose this mount. Drag it on the canvas along the sides of the room; Delete removes it.");
        ImGui::SameLine();
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 6.f);
        if (ImGui::BeginCombo("##side", sides[std::size_t(mount.side)].label)) {
            for (std::size_t s = 0; s < sides.size(); ++s) {
                if (option(sides[s].label, "The mount stands on this side of the room.",
                           std::size_t(mount.side) == s)) {
                    mount.side = Side(s);
                }
            }
            ImGui::EndCombo();
        } else {
            traceItem(("Side " + name).c_str());
            tip("On which side of the room it stands.");
        }
        ImGui::SameLine();
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 4.5f);
        float share = float(mount.at * 100);
        if (ImGui::SliderFloat("##at", &share, 0, 100, "%.0f %%", ImGuiSliderFlags_AlwaysClamp)) {
            mount.at = std::clamp(share / 100., 0., 1.);
        }
        traceItem(("Place " + name).c_str());
        tip("How far along the side: down a wall, along a ceiling or a floor to the right.");
        ImGui::SameLine();
        if (button("x", "Remove this mount.", next.mounts.size() > 1, "A lamp needs a mount.")) {
            leaving = mount.id;
        }
        traceItem(("Remove " + name).c_str());
        ImGui::PopID();
    }
    if (button("Add mount", "Another mount on a side that has none yet.", next.mounts.size() < mostMounts,
               "A lamp has at most four mounts.")) {
        // On the first side without one where it can stand.
        constexpr std::array<Side, sideCount> order{Side::Ceiling, Side::Left, Side::Right, Side::Floor};
        const auto k = selectedLampIndex();
        std::optional<Lamp> last;
        for (const auto side : order) {
            if (std::ranges::find(next.mounts, side, &Mount::side) != next.mounts.end()) {
                continue;
            }
            last = next;
            addMount(*last, {side, .5});
            if (!newProblem(session.lamps()[k], session.draftLamp(*last).lamps[k])) {
                break;
            }
        }
        if (!last) {
            last = next;
            addMount(*last, {Side::Ceiling, .25});
        }
        next = *last;
    }
    if (next.mounts.size() > 1) {
        ImGui::SameLine();
        ImGui::SetNextItemWidth(ImGui::GetFontSize() * 4.f);
        if (ImGui::BeginCombo("Supply##lamp", nameOf(next.supply).c_str())) {
            for (const auto& mount : next.mounts) {
                if (option(nameOf(mount.id).c_str(), "Its power comes in behind this mount.",
                           mount.id == next.supply)) {
                    next.supply = mount.id;
                }
            }
            ImGui::EndCombo();
        } else {
            traceItem("Supply##lamp");
            tip("Behind which mount its power would come in. It stays with that mount whatever becomes of "
                "the others.");
        }
    }

    section("BALLOONS");
    int count = int(next.balloons.size());
    if (ImGui::SliderInt("Balloons##lamp", &count, 1, int(mostBalloons), "%d",
                         ImGuiSliderFlags_AlwaysClamp)) {
        if (lostByHand(next, std::size_t(count)) > 0) {
            lampQuestion = LampQuestion{{}, std::size_t(count)};
        } else {
            setBalloonCount(next, std::size_t(count));
        }
    }
    traceItem("Balloons##lamp");
    tip("How many balloons the lamp has. Fewer: the last ones go.");
    const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    for (std::size_t b = 0; b < next.balloons.size(); ++b) {
        auto& balloon = next.balloons[b];
        const auto name = nameOf(balloon.id);
        ImGui::PushID(name.c_str());
        const LampPart part{LampPart::Balloon, balloon.id};
        if (ImGui::Selectable(name.c_str(), lampPart == part, 0, {ImGui::GetFontSize() * 2.2f, 0})) {
            choose(part);
        }
        traceItem(("Balloon " + name).c_str());
        tip("Choose this balloon. Drag it on the canvas to move it; Delete removes it.");
        ImGui::SameLine();
        if (ImGui::SmallButton("-") && balloon.contacts.size() > 1) {
            setContactCount(balloon, next, balloon.contacts.size() - 1);
        }
        traceItem(("Fewer " + name).c_str());
        tip("Hold it in one place fewer.");
        ImGui::SameLine(0, 3);
        ImGui::Text("%zu", balloon.contacts.size());
        ImGui::SameLine(0, 3);
        if (ImGui::SmallButton("+") && balloon.contacts.size() < mostContacts) {
            setContactCount(balloon, next, balloon.contacts.size() + 1);
        }
        traceItem(("More " + name).c_str());
        tip("Hold it in one place more: two make it long, three and more wide.");
        for (std::size_t c = 0; c < balloon.contacts.size(); ++c) {
            auto& contact = balloon.contacts[c];
            const auto mount = mountOf(next, b, c);
            const auto label = nameOf(next.mounts[mount].id) + "##" + prkos::idText(contact.id);
            ImGui::SameLine();
            if (ImGui::GetCursorScreenPos().x + ImGui::GetFontSize() * 2.2f > right) {
                ImGui::NewLine();
                ImGui::Dummy({ImGui::GetFontSize() * 2.2f, 1});
                ImGui::SameLine();
            }
            const auto colour = colourOf(mount);
            const bool byHand = contact.mount.has_value();
            ImGui::PushStyleColor(ImGuiCol_Button, shade(colour, byHand ? .55f : .14f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, shade(colour, .4f));
            ImGui::PushStyleColor(ImGuiCol_Text, byHand ? ImVec4{1, 1, 1, 1} : shade(colour));
            const bool pressed = ImGui::SmallButton(label.c_str());
            ImGui::PopStyleColor(3);
            traceItem(("Contact " + nameOf(contact.id)).c_str());
            tip("Which mount holds this contact. Pale: whose turn it is; filled: given to it by hand.");
            const auto menu = "holder " + prkos::idText(contact.id);
            if (pressed) {
                lampPart = LampPart{LampPart::Contact, contact.id};
                dirtyCanvas = true;
                ImGui::OpenPopup(menu.c_str());
            }
            if (ImGui::BeginPopup(menu.c_str())) {
                if (option("In turn", "The mount whose turn it is holds it.", !byHand)) {
                    contact.mount.reset();
                }
                for (const auto& holder : next.mounts) {
                    const auto text = nameOf(holder.id) + ", " + sides[std::size_t(holder.side)].where;
                    if (option(text.c_str(), "This mount holds it, whatever becomes of the others.",
                               contact.mount == holder.id)) {
                        contact.mount = holder.id;
                    }
                }
                if (contact.moveM != WorldPoint{} &&
                    option("Put back", "Where it would lie had you not moved it.")) {
                    contact.moveM = {};
                }
                ImGui::EndPopup();
            }
        }
        ImGui::PopID();
    }
    const auto anyContact = [&](auto&& what) {
        return std::ranges::any_of(next.balloons, [&](const Balloon& balloon) {
            return std::ranges::any_of(balloon.contacts, what);
        });
    };
    if (button("Reset places", "Put every contact back where it would lie. Who holds them stays.",
               anyContact([](const Contact& c) { return c.moveM != WorldPoint{}; }),
               "Nothing was moved by hand.")) {
        resetMoves(next);
    }
    ImGui::SameLine();
    if (button("Reset holders", "Let the mounts take turns again. What was moved stays moved.",
               anyContact([](const Contact& c) { return c.mount.has_value(); }),
               "No contact was given to a mount.")) {
        resetHolders(next);
    }
    if (leaving) {
        leaveMount(*leaving);
    }
}

void LevelEditor::inspectLampLook(Lamp& next) {
    const auto slider = [&](const char* label, double& field, float most, const char* format,
                            const char* hint) {
        float shown = float(field);
        if (ImGui::SliderFloat(label, &shown, 0, most, format, ImGuiSliderFlags_AlwaysClamp)) {
            field = std::clamp(double(shown), 0., double(most));
        }
        traceItem(label);
        tip(hint);
    };
    const auto colour = [&](const char* label, Colour& field, const char* hint) {
        float rgb[3] = {field[0] / 255.f, field[1] / 255.f, field[2] / 255.f};
        if (ImGui::ColorEdit3(label, rgb, ImGuiColorEditFlags_DisplayHex)) {
            for (std::size_t k = 0; k < field.size(); ++k) {
                field[k] = std::uint8_t(std::lround(std::clamp(rgb[k], 0.f, 1.f) * 255));
            }
        }
        traceItem(label);
        tip(hint);
    };
    section("LIGHT");
    ImGui::Checkbox("On##lamp", &next.light.on);
    traceItem("On##lamp");
    tip("Whether the lamp burns. Off, its glass still shows its shape, its edge and what it mirrors.");
    slider("Power##lamp", next.light.power, 1, "%.2f", "How strongly it burns. 0 is as good as off.");
    slider("Light strength##lamp", next.light.strength, 4, "%.2f", "How much light it throws into the room.");
    colour("Light colour##lamp", next.light.colour, "Of the light and of the glass that gives it.");
    section("LAMP MATERIAL");
    colour("Metal##lamp", next.metal.colour,
           "The colour of the branches. The boss they grow out of is the wall's own.");
    slider("Metallic##lamp", next.metal.metallic, 1, "%.2f",
           "How much the branches shine as bare metal does.");
    slider("Metal roughness##lamp", next.metal.roughness, 1, "%.2f", "How dull the branches are.");
    colour("Glass colour##lamp", next.glass.colour, "The colour of the balloons.");
    slider("Glass roughness##lamp", next.glass.roughness, 1, "%.2f", "How dull the glass is.");
    slider("Glass edge##lamp", next.glass.fresnel, 1, "%.2f", "How bright the edge of the glass is.");
    if (ImGui::CollapsingHeader("Shape##lamp", ImGuiTreeNodeFlags_DefaultOpen)) {
        auto& s = next.shape;
        const auto part = [&](const char* label, double& field, const char* hint) {
            slider(label, field, 100, "%.0f", hint);
        };
        part("Glass size##lamp", s.size, "How wide the glass is round its contacts.");
        part("Glass shape##lamp", s.shape,
             "How far the contacts reach towards the mounts, and so how long it is.");
        part("Variation##lamp", s.variation, "How unlike one another balloons and contacts are.");
        part("Length##lamp", s.length, "How far from its mounts the lamp hangs.");
        part("Spread##lamp", s.spread, "How far apart the contacts of one mount lie on a balloon.");
        part("Bend##lamp", s.bend, "How far the branches swing out.");
        part("Fork at##lamp", s.forkAt, "How far along to the nearest contact a branch forks.");
        part("Thickness##lamp", s.thick, "How thick the branches are.");
        part("Wrap##lamp", s.wrap, "How far the end of a branch spreads along the glass.");
        part("Gravity##lamp", s.gravity, "How much lower than its mounts aim the lamp hangs.");
        if (button("Restore shape", "The shape a new lamp has.", s != Shape{},
                   "It has the shape of a new lamp.")) {
            s = {};
        }
    }
    traceItem("Shape##lamp");
}

void LevelEditor::inspectLampView(prkos::Camera& camera) {
    section("LAMP VIEW");
    const std::tuple<FittingView, const char*, const char*> views[] = {
        {FittingView::All, "Finished", "Metal and glass, as in the game."},
        {FittingView::WithoutGlass, "Only branches", "Without the glass, to see how the branches hold it."},
        {FittingView::OneStuff, "One grey",
         "Metal and glass in one grey, lit from the front, to judge the shape alone."}};
    for (const auto& [mode, label, hint] : views) {
        if (ImGui::RadioButton(label, lampView == mode) && lampView != mode) {
            lampView = mode;
            dirtyCanvas = true;
        }
        traceItem(label);
        tip(hint);
        if (mode == FittingView::All) {
            ImGui::SameLine();
        }
    }
    if (ImGui::Checkbox("How it was made", &lampDiagnostics)) {
        dirtyCanvas = true;
    }
    traceItem("How it was made");
    tip("Show the way of every branch (red and broken: the way it would have gone through glass), what they "
        "keep "
        "clear of and how far, where branches of two mounts meet, and the lamp's depth.");
    if (button("Game distance", "As large as in the game: eight metres across the canvas.")) {
        const auto& cast = session.lamps()[selectedLampIndex()];
        WorldPoint middle{};
        for (const auto& glass : cast.plan.glass) {
            middle.x += glass.center.x / double(cast.plan.glass.size());
            middle.y += (glass.center.y - liftM(cast.depthM)) / double(cast.plan.glass.size());
        }
        if (!cast.plan.glass.empty()) {
            camera.center = middle;
        }
        camera.zoom = 1;
        camera.zoom = canvasView.pixelWidth / (gameWidthM * camera.pixelsPerMeter(canvasView));
    }
    if (lampDiagnostics) {
        const auto& cast = session.lamps()[selectedLampIndex()];
        const auto& branches = cast.plan.branches;
        ImGui::Text("%zu branches, %td go round, %zu crossings", branches.size(),
                    std::ranges::count(branches, true, &Branch::rerouted), cast.plan.crossings.size());
        ImGui::Text("%.2f m behind the front, walkers to %.2f m", cast.depthM,
                    visibleView().gameplayDepthM() + charactersReachM);
        const auto* lamp = selectedLamp();
        const auto& rooms = session.document().buildingRooms;
        const auto room = std::ranges::find(rooms, lamp->room, &prkos::buildings::Room::id);
        if (const auto port =
                room == rooms.end() ? std::nullopt : powerPortOf(*lamp, cast, session.buildings(), *room)) {
            ImGui::Text(port->resolved ? "Supply behind %s, in %.2f m of wall"
                                       : "No place for a cable behind %s: %.2f m of wall",
                        nameOf(port->mount).c_str(), port->wallM);
        }
        ImGui::Text("Latest edit: %.1f ms for the lamps", session.lampsMs());
    }
}
} // namespace foundry
