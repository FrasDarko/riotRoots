#include "pages/coursePage.hpp"

#include "pages/pageWidgets.hpp"
#include "play/tuningFile.hpp"
#include "toolkit/paramPanel.hpp"
#include "view/characterView.hpp"
#include "view/playOverlay.hpp"
#include "workbench/playInfo.hpp"

#include <imgui.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <utility>

namespace puppetworks {
namespace stage = seedAndSprocket::stage;
namespace {
namespace sp = seedAndSprocket::play;
using prkos::math::Vec2;

constexpr toolkit::SliderSpec styleSpec{
    .label = "Style",
    .minimum = 0,
    .maximum = 1,
    .step = 0.05,
    .hint = "0 measured .. 1 cartoon. Stride, climb, bat swing and follow-through."};
constexpr std::array<std::string_view, 3> rateLabels{"1×", "¼×", "1/10×"};
constexpr std::array<double, 3> rates{1, 0.25, 0.1};
constexpr std::array<std::string_view, 3> presetLabels{"Lenient", "Standard", "Demanding"};
constexpr double demoLoopSeconds = 9;
constexpr double stepSeconds = 1.0 / 120;

struct LevelFile {
    const char* label;
    const char* file;
    const char* tip;
};
constexpr std::array<LevelFile, 3> levels{{
    {"Test level", "test-level.json",
     "every feature in a row: steps, a gap, ledges, a drop, a wall-jump chimney, a double-jump platform, "
     "steep ground, a big hill, stairs, a pit"},
    {"Obstacle level", "obstacle-level.json",
     "more obstacles: small and middle stairs, a low and a high chimney, pitches of 30 to 70 degrees with "
     "ledges, a high hill, a pit with floating platforms"},
    {"Crawler level", "crawler-level.json",
     "walls, chimneys and rooms for the Crawler, and the batter's obstacles: a house with a trapdoor up to "
     "an "
     "attic, a well, a wall-jump chimney, a hall of shafts, steep ground, an overhang, a cave"},
}};

constexpr ImVec4 accent{0.91f, 0.64f, 0.23f, 1};

void infoLines(const std::vector<InfoLine>& lines) {
    for (const InfoLine& line : lines) {
        ImGui::PushTextWrapPos(0);
        if (!line.lead.empty()) {
            ImGui::PushStyleColor(ImGuiCol_Text, accent);
            ImGui::TextUnformatted(line.lead.c_str());
            ImGui::PopStyleColor();
            ImGui::SameLine(0, 0);
        }
        ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
        ImGui::TextUnformatted(line.text.c_str());
        ImGui::PopStyleColor();
        ImGui::PopTextWrapPos();
    }
}

std::optional<int> skinChooser(const char* label, std::span<const prkos::character::SkinInfo> skins,
                               int chosen) {
    std::optional<int> picked;
    if (skins.empty()) {
        return picked;
    }
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.6f);
    if (ImGui::BeginCombo(label, chosen >= 0 ? skins[std::size_t(chosen)].label.c_str() : "none")) {
        for (int i = 0; i < int(skins.size()); ++i) {
            if (ImGui::Selectable(skins[std::size_t(i)].label.c_str(), i == chosen)) {
                picked = i;
            }
        }
        ImGui::EndCombo();
    }
    return picked;
}

sp::Course courseFrom(const std::filesystem::path& assets, const std::string& named, std::string& problem) {
    try {
        if (named.empty()) {
            return sp::loadCourse(assets / "courses/default-course.json");
        }
        std::filesystem::path path = named;
        if (!std::filesystem::exists(path)) {
            path = assets / "courses" / (named + (named.ends_with(".json") ? "" : ".json"));
        }
        return sp::loadCourse(path);
    } catch (const std::exception& error) {
        problem = error.what();
        return flatCourse();
    }
}

} // namespace

CoursePage::CoursePage(PageContext& context)
    : context_(context), shared_(*context.tuning), cards_(shared_), layers_(shared_), assets_(context.assets),
      machines_(*context.machines), view_(context.renderer, context.painter, *context.wardrobe, machines_),
      controls_{prkos::input::Controls(actions_.set), prkos::input::Controls(actions_.set)},
      scripted_(actions_.set), demoPlaying_(context.demo) {
    controls_[0].bindings = sp::defaultBindings(actions_, 0);
    controls_[1].bindings = sp::defaultBindings(actions_, 1);
    sp::Course course = courseFrom(assets_, context.course, message_);
    editor_ = CourseEditor(course.polygons);
    seen_ = editor_.revision();
    field_ = std::make_unique<Playfield>(shared_, std::move(course), PlayersSetup::standard());
    machines_.choose(0);
    machines_.rebuild(prkos::crawler::build(shared_.session.crawlerDimensions));
    marks_.clear();
    trails_.resize(std::size_t(field_->session().batterCount()));
    const std::string where = (std::filesystem::current_path() / "course.json").string();
    std::snprintf(path_, sizeof path_, "%s", where.c_str());
    const std::string profile = (std::filesystem::current_path() / "movement-profile.json").string();
    std::snprintf(profilePath_, sizeof profilePath_, "%s", profile.c_str());
    const std::string tuning = (std::filesystem::current_path() / "play-tuning.json").string();
    std::snprintf(tuningPath_, sizeof tuningPath_, "%s", tuning.c_str());
    if (demoPlaying_) {
        analysis_.run(shared_);
    }

    // The demo: a pod is pitched and hit, she runs and jumps; then two shapes are drawn into the course.
    demo_.tap(actions_.throwSeed, 0.6);
    demo_.hold(actions_.swing, 1.0, 0.45);
    demo_.hold(actions_.right, 3.2, 1.6);
    demo_.tap(actions_.jump, 3.7, 0.3);
}

void CoursePage::sync() {
    if (editor_.revision() != seen_) {
        seen_ = editor_.revision();
        field_->edit(editor_.polygons());
    }
}

void CoursePage::loadLevel(sp::Course course) {
    editor_.change(course.polygons);
    seen_ = editor_.revision();
    field_->load(std::move(course));
    trails_.assign(std::size_t(field_->session().batterCount()), SwingTrail{});
    marks_.clear();
    camera_.following = true;
}

void CoursePage::loadFile(const std::filesystem::path& path) {
    try {
        loadLevel(sp::loadCourse(path));
        message_ = "loaded " + path.string();
    } catch (const std::exception& error) {
        message_ = error.what();
    }
}

void CoursePage::restartDemo() {
    for (; demoEdits_ > 0; --demoEdits_) {
        editor_.undo();
    }
    sync();
    editor_.setTool(Tool::Rectangle);
    field_->restart();
    trails_.assign(std::size_t(field_->session().batterCount()), SwingTrail{});
    marks_.clear();
    demoSeconds_ = 0;
}

void CoursePage::demoStep(double from, double to) {
    const auto at = [&](double t) { return from < t && to >= t; };
    const double zoom = camera_.zoom;
    // The shapes are drawn ahead of the batter, wherever the script's run has brought her.
    const double x = demoAnchorX_;
    if (at(5.0)) {
        demoAnchorX_ = field_->session().batter(0).body.position.x;
        const double x0 = demoAnchorX_;
        editor_.setTool(Tool::Rectangle);
        editor_.press({x0 + 20, 530}, zoom);
    } else if (at(5.2)) {
        editor_.move({x + 40, 545}, zoom);
    } else if (at(5.4)) {
        editor_.move({x + 60, 559}, zoom);
    } else if (at(5.5)) {
        editor_.release(zoom);
        ++demoEdits_;
    } else if (at(6.0)) {
        editor_.setTool(Tool::Freehand);
        editor_.press({x + 100 + 16, 500}, zoom);
    } else if (to > 6.0 && from >= 6.0 && to < 6.7) {
        const double k = (to - 6.0) / 0.6; // a blob drawn round (x + 100, 500)
        const double a = 2 * 3.14159265358979 * k;
        editor_.move({x + 100 + 16 * std::cos(a), 500 + 14 * std::sin(a)}, zoom);
    } else if (at(6.8)) {
        editor_.release(zoom);
        ++demoEdits_;
    }
}

void CoursePage::run(const PageFrame& frame) {
    static const prkos::input::Devices none{};
    const prkos::input::Devices& devices = frame.devices ? *frame.devices : none;
    sync();
    // (a new size of the Crawler: its skin is made again, once the slider is let go)
    if (!machines_.made(shared_.session.crawlerDimensions) && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        machines_.rebuild(prkos::crawler::build(shared_.session.crawlerDimensions));
    }

    // The reaction test takes the keys that are its own.
    const bool pressed = devices.key(prkos::input::Key::J) || devices.key(prkos::input::Key::X) ||
                         devices.key(prkos::input::Key::Space);
    if (test_.running()) {
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
            test_.stop();
        } else if (pressed && !testKeysWere_) {
            test_.press(clock_);
        }
        test_.advance(clock_);
        if (!test_.running() && test_.hasResult()) {
            shared_.session.timing.reactMs = test_.reactMs(shared_.session.timing.lagMs);
        }
    }
    testKeysWere_ = pressed;

    const bool keys = frame.keyboardFree && !ImGui::GetIO().WantTextInput && !test_.running();
    if (demoPlaying_) {
        if (demoSeconds_ >= demoLoopSeconds) {
            restartDemo();
        }
        frames_[0] = scripted_.update(demo_.valuesAt(demoSeconds_));
        const double before = demoSeconds_;
        if (!field_->session().paused) {
            demoSeconds_ += frame.seconds * field_->session().timeScale;
        }
        demoStep(before, demoSeconds_);
    } else {
        frames_[0] = controls_[0].update(keys ? devices : none);
    }
    frames_[1] = controls_[1].update(devices);
    if (frames_[0].heldBits.any()) {
        camera_.following = true;
    }
    sp::Session& session = field_->session();
    const auto sources = std::size_t(field_->players().sources());
    session.step(frame.seconds, std::span<const prkos::input::ActionFrame>(frames_.data(), sources));
    analysis_.update();
    if (session.batterCount() > 0 && session.batter(0).body.onGround) {
        waysFrom_ = session.batter(0).body.position;
        waysTo_ = session.batter(0).body.facing < 0 ? -1 : 1;
    }
    const double simulated = session.simulatedSeconds();
    marks_.update(session.events(), simulated);
    trails_.resize(std::size_t(session.batterCount()));
    for (int i = 0; i < session.batterCount(); ++i) {
        trails_[std::size_t(i)].update(session.batter(i), session.tuning().batter.swing, simulated);
    }
}

std::string CoursePage::hudLine() const {
    const sp::Session& session = field_->session();
    const double simulated = session.simulatedSeconds();
    const auto who = field_->driven(0);
    char line[256];
    const size_t polygons = editor_.polygons().size();
    if (who && who->kind == sp::CharacterKind::Crawler && who->index < session.crawlerCount()) {
        const prkos::crawler::Pose& pose = session.crawler(who->index).drawnPose();
        const double ca = std::cos(pose.pitchRad);
        const char* on = ca > 0.7 ? "" : ca < -0.7 ? " on the ceiling" : " on a wall";
        const char* kind = crawlerGaitName(pose.gait.kind);
        if (pose.air) {
            std::snprintf(line, sizeof line, "Crawler %.1f m/s  in the air   %zu obstacles",
                          pose.speed / sp::unitsPerMetre, polygons);
        } else {
            std::snprintf(line, sizeof line,
                          "Crawler %.1f m/s  %s (duty %.2f, cycle %.2f s, Fr %.2f)%s   %zu obstacles",
                          pose.speed / sp::unitsPerMetre, kind, pose.gait.dutyFactor, pose.gait.cycleSeconds,
                          pose.gait.froude, on, polygons);
        }
        return line;
    }
    if (!who || who->index >= session.batterCount()) {
        std::snprintf(line, sizeof line, "%zu obstacles", polygons);
        return line;
    }
    const sp::Batter& b = session.batter(who->index);
    std::string text;
    char piece[128];
    std::snprintf(piece, sizeof piece, "%.1f m/s  %s%s", std::abs(b.drawnVelocity.x) / sp::unitsPerMetre,
                  b.frame ? moveName(b.frame->move) : "idle", b.body.onGround ? "" : "  in the air");
    text = piece;
    const prkos::biped::SwingState& swing = b.animator().swingState();
    const SwingTrail& trail = trails_[std::size_t(who->index)];
    if (swing.phase == prkos::biped::SwingPhase::Wind) {
        std::snprintf(piece, sizeof piece, "   swing: charging %.0f %%%s", std::floor(swing.c * 100 + 0.5),
                      swing.tw > 0.5 ? ", two hands" : "");
        text += piece;
    } else if (swing.phase == prkos::biped::SwingPhase::Strike) {
        text += "   swing: strike";
    } else if (trail.contact() && simulated - trail.contact()->seconds < SwingTrail::contactKeepSeconds) {
        std::snprintf(piece, sizeof piece, "   swing: %.1f m/s at contact", trail.contact()->speedMps);
        text += piece;
    }
    if (b.help.prediction && !b.help.prediction->dim) {
        std::snprintf(piece, sizeof piece, "   %s now: a hit, %.1f m/s",
                      b.help.prediction->tap ? "tap" : "release", b.help.prediction->speed);
        text += piece;
    } else if (const auto hit = marks_.recentHit(simulated, 2)) {
        std::snprintf(piece, sizeof piece, "   pod hit: %.1f m/s", *hit);
        text += piece;
    } else if (const std::string refused = marks_.message(simulated); !refused.empty()) {
        text += "   " + refused;
    }
    std::snprintf(piece, sizeof piece, "   %zu obstacles", polygons);
    return text + piece;
}

void CoursePage::drawView(const PageFrame& frame, ImVec2 size) {
    sp::Session& session = field_->session();
    // The camera follows the one the keys drive.
    if (const auto who = field_->driven(0)) {
        Vec2 target{};
        bool have = false;
        if (who->kind == sp::CharacterKind::Crawler && who->index < session.crawlerCount()) {
            const auto& p = session.crawler(who->index).drawnPose().position;
            target = {p.x, p.y};
            have = true;
        } else if (who->kind == sp::CharacterKind::Batter && who->index < session.batterCount()) {
            const sp::Batter& b = session.batter(who->index);
            target = {b.drawnPosition.x, b.drawnPosition.y - shared_.model().params.height / 2};
            have = true;
        }
        if (have) {
            camera_.follow(target, {size.x, size.y}, std::min(0.05, frame.seconds));
        }
    }
    const sp::BatterTuning& bt = session.tuning().batter;
    const PlayScene scene{.polygons = &editor_.polygons(),
                          .revision = editor_.revision(),
                          .width = field_->course().width,
                          .height = field_->course().height,
                          .session = &session,
                          .shearX = bt.projection.shearX,
                          .shearY = bt.projection.shearY,
                          .light = light_};
    view_.draw("##course view", size, camera_, scene);

    // The mouse.
    const ImGuiIO& io = ImGui::GetIO();
    const double zoom = camera_.zoom;
    const Vec2 local = view_.localMouse();
    const Vec2 world = camera_.toWorld(local);
    const bool over = view_.hovered();
    if (!demoPlaying_) {
        if (over && (ImGui::IsMouseClicked(ImGuiMouseButton_Right) ||
                     ImGui::IsMouseClicked(ImGuiMouseButton_Middle))) {
            camera_.beginPan(local);
        }
        if (camera_.panning()) {
            camera_.dragPan(local);
            if (!ImGui::IsMouseDown(ImGuiMouseButton_Right) && !ImGui::IsMouseDown(ImGuiMouseButton_Middle)) {
                camera_.endPan();
            }
        } else {
            if (over && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
                if (const auto place = editor_.press(world, zoom)) {
                    auto who = field_->driven(0);
                    if (!who && session.batterCount() > 0) {
                        who = sp::CharacterRef{sp::CharacterKind::Batter, 0};
                    }
                    if (who) {
                        field_->placeCharacter(*who, *place);
                    }
                }
                if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                    editor_.doubleClick();
                }
            }
            if (over || editor_.draft().kind != Draft::Kind::None) {
                editor_.move(world, zoom);
            }
            if (ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
                editor_.release(zoom);
            }
        }
        if (over && io.MouseWheel != 0) {
            camera_.zoomAt(std::exp(double(io.MouseWheel) * 0.15), local);
        }
    }

    // The overlay, on the same transform, kept inside the picture.
    ImDrawList* list = ImGui::GetWindowDrawList();
    const ImVec2 o = view_.origin();
    list->PushClipRect(o, {o.x + size.x, o.y + size.y}, true);
    PlayOverlay overlay(view_, list);
    const double simulated = session.simulatedSeconds();
    if (!view_.modelsDrawn()) {
        overlay.stand(session);
    }
    for (std::size_t i = 0; i < trails_.size() && shared_.session.batter.swingSettings.showTrail; ++i) {
        overlay.swing(trails_[i], simulated);
    }
    if (ways_ && analysis_.result() && session.batterCount() > 0) {
        overlay.measuredWays(analysis_.result()->traces, waysFrom_, waysTo_, analysis_.stale(shared_));
    }
    overlay.seeds(session);
    for (int i = 0; i < session.batterCount(); ++i) {
        overlay.prediction(session.batter(i), shared_.session.timing, shared_.session.shot);
        if (boxes_) {
            overlay.batterBox(session.batter(i), shared_.model().params.width, shared_.model().params.height);
        }
    }
    for (int i = 0; i < session.crawlerCount(); ++i) {
        overlay.crawler(session.crawler(i).drawnPose(), session.crawler(i).rig(), boxes_, crawlerWay_);
    }
    overlay.marks(marks_, simulated);
    bool closed = true;
    const Polygon draftShape = editor_.draftOutline(closed);
    overlay.draft(draftShape, closed);
    overlay.hud(hudLine().c_str());
    if (!message_.empty()) {
        overlay.hud(message_.c_str(), 1);
    }
    overlay.reactionTest(test_);
    list->PopClipRect();
}

void CoursePage::toolbar() {
    constexpr std::array<std::pair<Tool, const char*>, 5> tools{{{Tool::Rectangle, "Rectangle"},
                                                                 {Tool::Corners, "Polygon"},
                                                                 {Tool::Freehand, "Freehand"},
                                                                 {Tool::Erase, "Erase"},
                                                                 {Tool::PlacePlayer, "Place player"}}};
    constexpr std::array<const char*, 5> tips{
        "1: drag a rectangle",
        "2: click the corners; click the first one, double-click or Enter to close; Backspace removes the "
        "last",
        "3: draw an outline, it closes itself", "4: click an obstacle to remove it",
        "5: click to put the player the keys drive there (the batter or the Crawler)"};
    for (std::size_t i = 0; i < tools.size(); ++i) {
        if (i > 0) {
            ImGui::SameLine();
        }
        if (toggleButton(tools[i].second, editor_.tool() == tools[i].first)) {
            editor_.setTool(tools[i].first);
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
            ImGui::SetTooltip("%s", tips[i]);
        }
    }
    ImGui::SameLine();
    ImGui::Checkbox("snap to 4 cm", &editor_.wholeUnits);
    ImGui::SameLine();
    ImGui::BeginDisabled(editor_.historySize() == 0);
    if (ImGui::Button("Undo")) {
        editor_.undo();
    }
    ImGui::EndDisabled();

    if (ImGui::Button("Default course")) {
        std::string problem;
        loadLevel(courseFrom(assets_, "", problem));
        message_ = problem;
    }
    for (const LevelFile& level : levels) {
        ImGui::SameLine();
        if (ImGui::Button(level.label)) {
            loadFile(assets_ / "courses" / level.file);
        }
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
            ImGui::SetTooltip("%s", level.tip);
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Flat floor only")) {
        loadLevel(flatCourse());
    }

    ImGui::SetNextItemWidth(
        std::max(ImGui::GetContentRegionAvail().x - 250 * ImGui::GetFontSize() / 16, 120.f));
    ImGui::InputText("##course path", path_, sizeof path_);
    ImGui::SameLine();
    if (ImGui::Button("Export JSON")) {
        try {
            sp::Course course = field_->course();
            course.polygons = editor_.polygons();
            sp::saveCourse(course, path_);
            message_ = std::string("wrote ") + path_;
        } catch (const std::exception& error) {
            message_ = error.what();
        }
    }
    ImGui::SameLine();
    if (ImGui::Button("Import JSON")) {
        loadFile(path_);
    }
}

void CoursePage::playback(const PageFrame&) {
    if (!ImGui::CollapsingHeader("Movement and playback", ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }
    sp::Session& session = field_->session();
    toolkit::paramSlider(styleSpec, shared_.session.batter.styleLevel, 0.5);
    if (toggleButton("Pause", session.paused)) {
        session.paused = !session.paused;
    }
    ImGui::SameLine();
    int on = -1;
    for (int i = 0; i < int(rates.size()); ++i) {
        on = std::abs(rates[std::size_t(i)] - session.timeScale) < 1e-9 ? i : on;
    }
    if (const auto picked = segment("rate", rateLabels, on)) {
        session.timeScale = rates[std::size_t(*picked)];
    }
    if (ImGui::Button("Follow player")) {
        camera_.following = true;
    }
    ImGui::SameLine();
    if (ImGui::Button("Respawn")) {
        if (const auto who = field_->driven(0)) {
            field_->respawn(*who);
        }
    }
    ImGui::SameLine();
    if (toggleButton("Demo", demoPlaying_)) {
        demoPlaying_ = !demoPlaying_;
        restartDemo();
    }
    ImGui::Checkbox("collision boxes", &boxes_);
    ImGui::SameLine();
    ImGui::Checkbox("Crawler's way", &crawlerWay_);
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
        ImGui::SetTooltip(
            "the Crawler's way ahead: where its body will be (a ghost every 20 cm) and where its "
            "swinging feet go");
    }
}

void CoursePage::playersPanel() {
    if (!ImGui::CollapsingHeader("Players", ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }
    PlayersSetup next = field_->players();
    int batters = next.batters(), crawlers = next.crawlers();
    ImGui::SliderInt("Batters", &batters, 0, PlayersSetup::maxPerKind);
    ImGui::SliderInt("Crawlers", &crawlers, 0, PlayersSetup::maxPerKind);
    next.setCounts(batters, crawlers);
    const auto ownerCombo = [&](sp::CharacterRef who) {
        const int owner = next.ownerOf(who);
        const std::string label = characterName(who);
        ImGui::PushID(label.c_str());
        ImGui::AlignTextToFramePadding();
        ImGui::TextUnformatted(label.c_str());
        ImGui::SameLine(110 * ImGui::GetFontSize() / 16);
        ImGui::SetNextItemWidth(130 * ImGui::GetFontSize() / 16);
        if (ImGui::BeginCombo("##owner", owner >= 0 ? sourceName(owner).c_str() : "nobody")) {
            if (ImGui::Selectable("nobody", owner < 0)) {
                next.setOwner(who, -1);
            }
            for (int s = 0; s < next.sources(); ++s) {
                if (ImGui::Selectable(sourceName(s).c_str(), owner == s)) {
                    next.setOwner(who, s);
                }
            }
            ImGui::EndCombo();
        }
        ImGui::PopID();
    };
    for (int i = 0; i < next.batters(); ++i) {
        ownerCombo({sp::CharacterKind::Batter, i});
    }
    for (int i = 0; i < next.crawlers(); ++i) {
        ownerCombo({sp::CharacterKind::Crawler, i});
    }
    if (!(next == field_->players())) {
        field_->setPlayers(next);
        trails_.assign(std::size_t(field_->session().batterCount()), SwingTrail{});
        marks_.clear();
    }
    // Who each source drives now: its characters, the one driven lit (Tab switches).
    const auto owned = field_->players().owned();
    for (int s = 0; s < int(owned.size()); ++s) {
        if (owned[std::size_t(s)].empty()) {
            continue;
        }
        ImGui::PushID(s);
        ImGui::AlignTextToFramePadding();
        ImGui::Text("%s drives", sourceName(s).c_str());
        const auto driven = field_->driven(s);
        for (const sp::CharacterRef who : owned[std::size_t(s)]) {
            ImGui::SameLine();
            const std::string label = characterName(who);
            if (toggleButton(label.c_str(), driven && *driven == who)) {
                field_->session().controls().drive(s, who);
            }
        }
        ImGui::PopID();
    }
    const bool pad = context_.tuning && field_->players().sources() > 1;
    if (pad) {
        hint("Tab switches the character a source drives. Gamepad 1 plays what it owns when one is "
             "connected.");
    }
}

void CoursePage::crawlerPanel() {
    if (!ImGui::CollapsingHeader("Crawler (second player)", ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }
    sp::SessionTuning& T = shared_.session;
    const sp::SessionTuning& D = shared_.sessionDefaults;
    toolkit::paramGroup("Walking", T.crawler, D.crawler, sp::crawlerSliders());
    if (toolkit::paramGroup("Body", T.crawlerDimensions, D.crawlerDimensions,
                            sp::crawlerDimensionSliders())) {
        field_->session().rebuildCrawlers();
    }
    infoLines(crawlerInfo(T.crawlerDimensions, T.crawler, shared_.model().params.width));
}

void CoursePage::swingPanel() {
    if (!ImGui::CollapsingHeader("Bat swing", ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }
    sp::SessionTuning& T = shared_.session;
    toolkit::paramGroup("Swing", T.batter.swingSettings, shared_.sessionDefaults.batter.swingSettings,
                        sp::swingSettingsSliders());
    ImGui::Checkbox("show the strike (trail, contact)", &T.batter.swingSettings.showTrail);
    hint(swingInfo(T.batter.swingSettings));
    toolkit::paramGroup("Flight of a struck enemy", T.flight, shared_.sessionDefaults.flight,
                        sp::flightSliders());
    for (const sp::Toggle<sp::FlightTuning>& toggle : sp::flightToggles()) {
        ImGui::Checkbox(toggle.label.data(), &(T.flight.*toggle.member));
    }
}

void CoursePage::settingsPanel() {
    if (!ImGui::CollapsingHeader("Settings for the game", ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }
    const auto attempt = [&](const auto& what, const char* done) {
        try {
            what();
            tuningWritten_ = sp::toJson(shared_.session);
            tuningMessage_ = std::string(done) + tuningPath_;
        } catch (const std::exception& error) {
            tuningMessage_ = error.what();
            tuningFollows_ = false;
        }
    };
    const auto save = [&] { sp::saveTuning(shared_.session, tuningPath_); };
    if (ImGui::Button("Save##settings")) {
        attempt(save, "wrote ");
    }
    ImGui::SameLine();
    if (ImGui::Button("Open##settings")) {
        attempt([&] { shared_.open(tuningPath_); }, "opened ");
    }
    ImGui::SameLine();
    ImGui::Checkbox("save every change", &tuningFollows_);
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
        ImGui::SetTooltip("a game started with --practice in this folder, or with --tuning and this file, "
                          "follows");
    }
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputText("##tuning path", tuningPath_, sizeof tuningPath_);
    if (tuningFollows_ && !ImGui::IsMouseDown(ImGuiMouseButton_Left) &&
        sp::toJson(shared_.session) != tuningWritten_) {
        attempt(save, "wrote ");
    }
    hint(tuningMessage_);
}

void CoursePage::podPanel() {
    if (!ImGui::CollapsingHeader("Seed pod (the Crawler pitches)", ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }
    sp::SessionTuning& T = shared_.session;
    const sp::SessionTuning& D = shared_.sessionDefaults;
    if (ImGui::Button("Pitch a pod (B)")) {
        const auto who = field_->driven(0);
        field_->pitch(who && who->kind == sp::CharacterKind::Crawler ? who->index : 0);
    }
    ImGui::SameLine();
    if (ImGui::Button("Clear the pods")) {
        field_->clearSeeds();
    }
    // The kind the Crawler throws.
    sp::SeedKinds& kinds = shared_.kinds;
    int kind = std::max(0, kinds.find(T.throwing.kind));
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.5f);
    if (ImGui::BeginCombo("Throws", kinds[kind].name.c_str())) {
        for (int i = 0; i < kinds.count(); ++i) {
            if (ImGui::Selectable(kinds[i].name.c_str(), i == kind)) {
                T.throwing.kind = kinds[i].name;
                kind = i;
            }
        }
        ImGui::EndCombo();
    }
    toolkit::paramGroup("Pitch", T.throwing, D.throwing, sp::throwSliders());
    sp::SeedKind edited = kinds[kind];
    const sp::SeedKind& original = shared_.kindsDefaults.find(edited.name) >= 0
                                       ? shared_.kindsDefaults[shared_.kindsDefaults.find(edited.name)]
                                       : edited;
    if (toolkit::paramGroup("Pod", edited, original, sp::seedKindSliders())) {
        kinds.set(kind, edited);
    }
    toolkit::paramGroup("Hit", T.shot, D.shot, sp::shotSliders());
    toolkit::paramGroup("Meet", T.meet, D.meet, sp::meetSliders(), false);
    ImGui::Checkbox("show the paths", &T.shot.showPaths);
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
        ImGui::SetTooltip("the pitch's, a hit's; discrete aiming: a release or a tap now's");
    }
    hint(podInfo(T.throwing, T.shot, T.timing));
}

void CoursePage::timingPanel() {
    if (!ImGui::CollapsingHeader("Hit timing", ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }
    sp::SessionTuning& T = shared_.session;
    const auto preset = presetOf(T.timing);
    constexpr std::array<sp::TimingPreset, 3> presets{sp::TimingPreset::Lenient, sp::TimingPreset::Standard,
                                                      sp::TimingPreset::Demanding};
    for (std::size_t i = 0; i < presets.size(); ++i) {
        if (i > 0) {
            ImGui::SameLine(0, 1);
        }
        if (toggleButton(std::string(presetLabels[i]).c_str(), preset == presets[i])) {
            sp::applyTimingPreset(T.timing, presets[i]);
        }
    }
    if (preset) {
        const std::string_view text = sp::timingPresetText(*preset);
        const std::string_view name = sp::timingPresetName(*preset);
        hint(std::string(name) + ": " + std::string(text));
    } else {
        hint("Your own settings.");
    }
    toolkit::paramGroup("Timing", T.timing, shared_.sessionDefaults.timing, sp::timingSliders());
    for (const sp::Toggle<sp::TimingTuning>& toggle : sp::timingToggles()) {
        const bool dependent = toggle.member != &sp::TimingTuning::discrete;
        ImGui::BeginDisabled(dependent && !T.timing.discrete);
        ImGui::Checkbox(std::string(toggle.label).c_str(), &(T.timing.*toggle.member));
        ImGui::EndDisabled();
    }
    if (ImGui::Button(test_.running() ? "Stop the test" : "Measure my reaction")) {
        if (test_.running()) {
            test_.stop();
        } else {
            test_.start(clock_);
        }
    }
    const std::string status = test_.status(T.timing.lagMs);
    if (!status.empty()) {
        hint(status);
    }
    const sp::Session& session = field_->session();
    std::optional<sp::WindowStat> window;
    const auto who = field_->driven(0);
    const int batter = who && who->kind == sp::CharacterKind::Batter ? who->index : 0;
    if (batter < session.batterCount()) {
        window = session.batter(batter).help.lastWindow;
    }
    infoLines(timingInfo(T.timing, T.shot, window, session.timeScale, test_.spreadMs()));
}

void CoursePage::analysisPanel() {
    if (!ImGui::CollapsingHeader("Movement Analysis", ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }
    ImGui::BeginDisabled(analysis_.running());
    if (ImGui::Button(analysis_.running() ? "Measuring ..." : "Run Analysis")) {
        analysis_.run(shared_);
        profileMessage_.clear();
    }
    ImGui::EndDisabled();
    ImGui::SameLine();
    const std::string obstacle = analysis_.obstacle(shared_);
    ImGui::BeginDisabled(!obstacle.empty());
    if (ImGui::Button("Export JSON##profile")) {
        try {
            analysis_.save(shared_, profilePath_);
            profileMessage_ = std::string("wrote ") + profilePath_;
        } catch (const std::exception& error) {
            profileMessage_ = error.what();
        }
    }
    ImGui::EndDisabled();
    if (!obstacle.empty() && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
        ImGui::SetTooltip("%s", obstacle.c_str());
    }
    ImGui::SameLine();
    ImGui::Checkbox("show the ways", &ways_);
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
        ImGui::SetTooltip("the measured ways of her feet, from where she last stood on the ground");
    }
    ImGui::SetNextItemWidth(-FLT_MIN);
    ImGui::InputText("##profile path", profilePath_, sizeof profilePath_);
    constexpr ImVec4 warning{1, .6f, .48f, 1};
    const bool stale = analysis_.stale(shared_);
    const auto line = [](const ImVec4& colour, const std::string& text) {
        if (!text.empty()) {
            ImGui::PushTextWrapPos(0);
            ImGui::TextColored(colour, "%s", text.c_str());
            ImGui::PopTextWrapPos();
        }
    };
    line(warning, analysis_.problem());
    line(warning, stale ? "Out of date: " + obstacle + "." : std::string());
    line(accent, profileMessage_);
    if (const auto* found = analysis_.result()) {
        constexpr ImGuiTableFlags flags = ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp;
        if (ImGui::BeginTable("##measures", 3, flags)) {
            ImGui::PushStyleVar(ImGuiStyleVar_Alpha, ImGui::GetStyle().Alpha * (stale ? .5f : 1.f));
            for (const auto& r : found->results) {
                using seedAndSprocket::puppetMaster::Outcome;
                const auto& m = prkos::profile::info(r.measure);
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(m.symbol.data(), m.symbol.data() + m.symbol.size());
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(m.label.data(), m.label.data() + m.label.size());
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayShort)) {
                    ImGui::SetTooltip("%s", r.note.c_str());
                }
                ImGui::TableNextColumn();
                const std::string value = shownValue(r);
                if (r.outcome == Outcome::Measured) {
                    ImGui::TextUnformatted(value.c_str());
                } else if (r.outcome == Outcome::Unavailable) {
                    ImGui::TextDisabled("%s", value.c_str());
                } else {
                    ImGui::TextColored(warning, "%s", value.c_str());
                }
            }
            for (const auto& s : found->profile.jumpReachByHeight) {
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::TableNextColumn();
                ImGui::Text("Reach to %+.2f m", s.dy);
                ImGui::TableNextColumn();
                ImGui::Text("%.2f m", s.dx);
            }
            ImGui::PopStyleVar();
            ImGui::EndTable();
        }
    } else {
        hint("Measures the batter as tuned now, through her real controller on courses of its own; the "
             "course here is not touched. The exported profile is what Foundry's rulers and playgrounds "
             "read.");
    }
    infoLines(crawlerAbilities(seedAndSprocket::puppetMaster::capabilitiesOf(
        shared_.session, seedAndSprocket::play::CharacterKind::Crawler)));
}

void CoursePage::viewPanel() {
    if (!ImGui::CollapsingHeader("Skins and light", ImGuiTreeNodeFlags_DefaultOpen)) {
        return;
    }
    stage::Wardrobe& wardrobe = *context_.wardrobe;
    if (const auto picked = skinChooser("Batter skin", wardrobe.skins(), wardrobe.chosen())) {
        wardrobe.choose(*picked);
    }
    if (const auto picked = skinChooser("Crawler skin", machines_.skins(), machines_.chosen())) {
        machines_.choose(*picked);
    }
    for (const std::string* problem : {&wardrobe.problem(), &machines_.problem()}) {
        if (!problem->empty()) {
            ImGui::PushTextWrapPos(0);
            ImGui::TextColored({1, .6f, .48f, 1}, "%s", problem->c_str());
            ImGui::PopTextWrapPos();
        }
    }
    lightControls(light_, ViewSettings{}, false);
}

void CoursePage::frame(const PageFrame& frame) {
    clock_ += frame.seconds;
    shortcuts(frame);
    run(frame);

    const float u = ImGui::GetFontSize() / 16;
    const ImVec2 room = ImGui::GetContentRegionAvail();
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    const float left = std::min(450 * u, room.x * 0.30f);
    const float right = std::min(430 * u, room.x * 0.30f);

    ImGui::BeginChild("##session", {left, room.y});
    playback(frame);
    playersPanel();
    crawlerPanel();
    swingPanel();
    layers_.draw();
    settingsPanel();
    podPanel();
    timingPanel();
    ImGui::EndChild();

    ImGui::SameLine();
    ImGui::BeginChild("##course", {std::max(room.x - left - right - 2 * spacing, 8.f), room.y},
                      ImGuiChildFlags_None,
                      ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    toolbar();
    const ImVec2 size{std::max(ImGui::GetContentRegionAvail().x, 8.f),
                      std::max(ImGui::GetContentRegionAvail().y, 8.f)};
    viewSize_ = size;
    drawView(frame, size);
    ImGui::EndChild();

    ImGui::SameLine();
    ImGui::BeginChild("##movement", {right, room.y});
    analysisPanel();
    const sp::Session& session = field_->session();
    const auto who = field_->driven(0);
    const int batter = who && who->kind == sp::CharacterKind::Batter ? who->index : 0;
    const prkos::platformer::Body* live =
        batter < session.batterCount() ? &session.batter(batter).body : nullptr;
    const prkos::biped::Tuning& motion = shared_.session.batter.motion;
    cards_.speedCurve(live);
    cards_.jumpCurve(live);
    cards_.climbRhythm(live, motion.slope.handLead);
    cards_.physics(motion.roll.v);
    viewPanel();
    if (ImGui::CollapsingHeader("Keys", ImGuiTreeNodeFlags_DefaultOpen)) {
        hint("Left / right or A D: run; hold Shift: walk; Space, Z, K or up / W: jump; hold down or S: "
             "crouch; "
             "C: front aerial; J or X: the bat swing (hold to wind up, release to strike; aim with up / "
             "down); "
             "B: the Crawler pitches a pod; Tab: the keys drive the other character; R: back to the start. "
             "The Crawler jumps from a run. Space releases its grip on a wall or ceiling. "
             "A gamepad's stick and buttons work too.");
        hint(
            "Mouse: tools 1-5 (Rectangle, Polygon, Freehand, Erase, Place player); Enter closes a polygon, "
            "Backspace takes a corner back, Esc drops a shape, Ctrl+Z undoes, P pauses. Right or middle drag "
            "pans, the wheel zooms at the cursor. 1 grid square = 1 m.");
    }
    ImGui::EndChild();
}

void CoursePage::shortcuts(const PageFrame& frame) {
    if (!frame.keyboardFree || ImGui::GetIO().WantTextInput) {
        return;
    }
    const ImGuiIO& io = ImGui::GetIO();
    constexpr std::array<std::pair<ImGuiKey, Tool>, 5> digits{{{ImGuiKey_1, Tool::Rectangle},
                                                               {ImGuiKey_2, Tool::Corners},
                                                               {ImGuiKey_3, Tool::Freehand},
                                                               {ImGuiKey_4, Tool::Erase},
                                                               {ImGuiKey_5, Tool::PlacePlayer}}};
    for (const auto& [key, tool] : digits) {
        if (ImGui::IsKeyPressed(key, false)) {
            editor_.setTool(tool);
        }
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Enter, false)) {
        editor_.enter();
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Backspace)) {
        editor_.backspace();
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false) && !test_.running()) {
        editor_.escape();
    }
    if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_Z)) {
        editor_.undo();
    }
    if (ImGui::IsKeyPressed(ImGuiKey_P, false)) {
        field_->session().paused = !field_->session().paused;
    }
}

} // namespace puppetworks
