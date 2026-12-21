#include "view/playOverlay.hpp"

#include "play/shot.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

namespace puppetworks {
namespace {
using prkos::math::Vec2;
using prkos::math::Vec3;
namespace sp = seedAndSprocket::play;

constexpr double metre = sp::unitsPerMetre;
constexpr double step = 1.0 / 120;

ImU32 rgba(int r, int g, int b, double a) {
    return IM_COL32(r, g, b, int(std::clamp(a, 0.0, 1.0) * 255 + 0.5));
}

ImVec2 along(ImVec2 from, Vec2 d, float length) {
    return {from.x + float(d.x) * length, from.y + float(d.y) * length};
}

} // namespace

PlayOverlay::PlayOverlay(const PlayView& view, ImDrawList* list)
    : view_(view), list_(list), u_(ImGui::GetFontSize() / 16) {}

void PlayOverlay::ring(ImVec2 c, float radius, ImU32 colour, float width) {
    list_->AddCircle(c, radius, colour, 20, width);
}

void PlayOverlay::dashed(const std::vector<ImVec2>& pts, ImU32 colour, float width, float dash, float gap) {
    float into = 0;
    bool on = true;
    for (std::size_t i = 1; i < pts.size(); ++i) {
        ImVec2 a = pts[i - 1];
        const ImVec2 b = pts[i];
        float left = std::hypot(b.x - a.x, b.y - a.y);
        const ImVec2 d = left > 0 ? ImVec2{(b.x - a.x) / left, (b.y - a.y) / left} : ImVec2{0, 0};
        while (left > 1e-4f) {
            const float run = std::min(left, (on ? dash : gap) - into);
            const ImVec2 e{a.x + d.x * run, a.y + d.y * run};
            if (on) {
                list_->AddLine(a, e, colour, width);
            }
            a = e;
            left -= run;
            into += run;
            if (into >= (on ? dash : gap) - 1e-4f) {
                on = !on;
                into = 0;
            }
        }
    }
}

void PlayOverlay::seed(const sp::Seed& s, const sp::SeedKind& kind) {
    // A husk longer than wide (its length the physics' circle), lit from above, a seam along it and a stem at
    // one end, turned as it tumbles [D].
    const ImVec2 c = at(s.drawnPosition);
    const float r = std::max(float(kind.sizeCm / 8 * view_.zoom()), 3.f * u_);
    const double a = s.drawnRotationRad, ca = std::cos(a), sa = std::sin(a);
    const auto local = [&](double x, double y) {
        return ImVec2{c.x + float((x * ca - y * sa) * r), c.y + float((x * sa + y * ca) * r)};
    };
    const auto ellipse = [&](double cx, double cy, double rx, double ry, ImU32 colour) {
        ImVec2 pts[20];
        for (int i = 0; i < 20; ++i) {
            const double t = 2 * 3.14159265358979 * i / 20;
            pts[i] = local(cx + rx * std::cos(t), cy + ry * std::sin(t));
        }
        list_->AddConvexPolyFilled(pts, 20, colour);
    };
    ellipse(0, 0, 1, 0.66, IM_COL32(111, 97, 39, 255));
    ellipse(-0.18, -0.2, 0.7, 0.42, IM_COL32(166, 147, 74, 255));
    ellipse(-0.3, -0.35, 0.3, 0.18, IM_COL32(201, 180, 106, 255));
    ImVec2 rim[20];
    for (int i = 0; i < 20; ++i) {
        const double t = 2 * 3.14159265358979 * i / 20;
        rim[i] = local(std::cos(t), 0.66 * std::sin(t));
    }
    list_->AddPolyline(rim, 20, IM_COL32(61, 52, 20, 255), ImDrawFlags_Closed, std::max(1.f, 0.8f * u_));
    list_->AddBezierQuadratic(local(-0.86, 0.05), local(0, -0.3), local(0.86, 0.05),
                              IM_COL32(77, 66, 27, 255), std::max(1.f, 0.6f * u_));
    list_->AddBezierQuadratic(local(0.95, 0), local(1.2, -0.05), local(1.32, -0.22),
                              IM_COL32(90, 74, 30, 255), std::max(1.f, 0.12f * r));
}

void PlayOverlay::seeds(const sp::Session& session) {
    const sp::ShotTuning& shot = session.tuning().shot;
    const double longest = shot.pathsDrawnMetres * metre;
    if (shot.showPaths) {
        for (const sp::Seed& s : session.seeds().all()) {
            if (s.ball.atRest || s.path.points.empty()) {
                continue;
            }
            const std::size_t first =
                std::size_t(std::max(1.0, sp::jsRound((s.ball.ageSeconds - s.pathStartSeconds) / step) + 1));
            if (first >= s.path.points.size()) {
                continue;
            }
            const ImU32 colour =
                s.origin == sp::SeedOrigin::Struck ? rgba(255, 200, 120, 0.6) : rgba(170, 220, 255, 0.6);
            const PathCut cut = cutPath(s.path.points, first, s.drawnPosition, longest);
            std::vector<ImVec2> pts;
            for (const Vec2 p : cut.points) {
                pts.push_back(at(p));
            }
            dashed(pts, colour, 1.2f * u_, 3 * u_, 3 * u_);
            for (const auto& b : s.path.bounces) {
                if (std::size_t(b.pointIndex) >= first && std::size_t(b.pointIndex) < cut.next) {
                    ring(at(b.point), 3.3f * u_, colour, 1.2f * u_);
                }
            }
        }
    }
    for (const sp::Seed& s : session.seeds().all()) {
        seed(s, session.seeds().kinds()[s.kind]);
    }
}

void PlayOverlay::arrow(Vec2 from, Vec2 d) {
    // Continuous aiming's arrow: 72 px long at any zoom, yellow on a dark edge.
    const ImVec2 p0 = at(from);
    const float len = 72 * u_, headLength = 15 * u_, headWidth = 8 * u_;
    const ImVec2 e = along(p0, d, len), b = along(p0, d, len - headLength);
    const ImVec2 n{float(-d.y), float(d.x)};
    for (const auto& [colour, width] :
         {std::pair{rgba(14, 22, 28, 0.85), 9.f}, std::pair{rgba(255, 226, 70, 1), 3.f}}) {
        list_->AddLine(p0, b, colour, width * u_);
        const ImVec2 l{b.x + n.x * headWidth, b.y + n.y * headWidth},
            r{b.x - n.x * headWidth, b.y - n.y * headWidth};
        list_->AddTriangleFilled(e, l, r, colour);
        if (width > 3) {
            list_->AddTriangle(e, l, r, colour, 9 * u_);
        }
    }
}

void PlayOverlay::prediction(const sp::Batter& batter, const sp::TimingTuning& timing,
                             const sp::ShotTuning& shot) {
    if (!batter.help.prediction) {
        return;
    }
    const sp::Prediction& pr = *batter.help.prediction;
    if (!timing.discrete) {
        if (pr.direction.x != 0 || pr.direction.y != 0) {
            arrow(pr.at, pr.direction);
        }
        return;
    }
    if (!shot.showPaths) {
        return;
    }
    const double longest = shot.pathsDrawnMetres * metre;
    const ImVec2 hit = at(pr.at);
    const float tx = hit.x + 8 * u_, ty = hit.y - 12 * u_;
    if (!pr.ghosts.empty()) {
        // The window's other ways, faint and finer: their start only, 2 m - on screen no shorter than 40 px -
        // and an arrowhead at its end.
        const double lg = std::min(longest, std::max(2 * metre, 40 / view_.zoom()));
        const float head = 6 * u_;
        for (const sp::PredictedGhost& g : pr.ghosts) {
            const PathCut cut = cutPath(g.path.points, 1, pr.at, lg);
            if (!cut.direction) {
                continue;
            }
            std::vector<ImVec2> pts;
            for (const Vec2 p : cut.points) {
                pts.push_back(at(p));
            }
            const ImU32 colour = rgba(255, 232, 90, 0.5);
            for (std::size_t i = 1; i < pts.size(); ++i) {
                list_->AddLine(pts[i - 1], pts[i], colour, 1.2f * u_);
            }
            const ImVec2 e = at(cut.end);
            const Vec2 d = *cut.direction;
            list_->AddLine({e.x - head * float(d.x + 0.6 * d.y), e.y - head * float(d.y - 0.6 * d.x)}, e,
                           colour, 1.2f * u_);
            list_->AddLine(e, {e.x - head * float(d.x - 0.6 * d.y), e.y - head * float(d.y + 0.6 * d.x)},
                           colour, 1.2f * u_);
        }
    }
    if (!pr.dim && pr.path) {
        const ImU32 colour = rgba(255, 232, 90, 0.9);
        const PathCut cut = cutPath(pr.path->points, 1, pr.at, longest);
        std::vector<ImVec2> pts;
        for (const Vec2 p : cut.points) {
            pts.push_back(at(p));
        }
        dashed(pts, colour, 1.6f * u_, 5 * u_, 3 * u_);
        int bounces = 0;
        for (const auto& b : pr.path->bounces) {
            if (std::size_t(b.pointIndex) < cut.next) {
                ring(at(b.point), 3.3f * u_, colour, 1.6f * u_);
                ++bounces;
            }
        }
        ring(hit, 5.25f * u_, colour, 1.6f * u_);
        char text[96];
        std::snprintf(text, sizeof text, "%s now: %.1f m/s, %d %s", pr.tap ? "tap" : "release", pr.speed,
                      bounces, bounces == 1 ? "bounce" : "bounces");
        const ImVec2 size = ImGui::CalcTextSize(text);
        list_->AddRectFilled({tx - 3 * u_, ty - size.y}, {tx + size.x + 3 * u_, ty + 4 * u_},
                             rgba(14, 22, 28, 0.75));
        list_->AddText({tx, ty - size.y + 1 * u_}, rgba(255, 232, 90, 0.95), text);
    }
    // The window's bar under it: its ways left to right as the releases come, the one drawn lit, and where in
    // it the way drawn is.
    if (timing.ghosts && pr.uShown && pr.levels) {
        const int n = *pr.levels;
        const float bw = 84 * u_, bh = 5 * u_, by = ty + 7 * u_;
        const auto levels = sp::levelsOf(n);
        int lit = -1;
        if (!pr.dim) {
            for (int j = 0; j < int(levels.size()); ++j) {
                if (double(levels[std::size_t(j)]) == pr.level) {
                    lit = j;
                }
            }
        }
        list_->AddRectFilled({tx - 3 * u_, by - 3 * u_}, {tx + bw + 3 * u_, by + bh + 3 * u_},
                             rgba(14, 22, 28, 0.75));
        for (int j = 0; j < n; ++j) {
            list_->AddRectFilled({tx + float(j) * bw / float(n) + 0.5f * u_, by},
                                 {tx + float(j + 1) * bw / float(n) - 0.5f * u_, by + bh},
                                 j == lit ? rgba(255, 232, 90, 0.95) : rgba(255, 232, 90, 0.25));
        }
        const float mark = tx + float(std::max(-0.1, *pr.uShown)) * bw;
        list_->AddRectFilled({mark - 0.75f * u_, by - 2 * u_}, {mark + 0.75f * u_, by + bh + 2 * u_},
                             IM_COL32_WHITE);
    }
}

void PlayOverlay::swing(const SwingTrail& trail, double now) {
    const auto project = [&](Vec3 v) { return at({v.x, v.y}, v.z); };
    const auto segments = trail.segments();
    for (std::size_t i = 1; i < segments.size(); ++i) {
        const TrailSegment &e0 = segments[i - 1], &e1 = segments[i];
        const double age = (now - e1.seconds) / SwingTrail::trailSeconds;
        const double alpha = std::max(0.0, 1 - age) * (e1.hitting ? 0.55 : 0.22);
        if (alpha <= 0.01) {
            continue;
        }
        const ImU32 colour = e1.hitting ? rgba(255, 214, 120, alpha) : rgba(200, 225, 255, alpha);
        list_->AddQuadFilled(project(e0.a), project(e0.b), project(e1.b), project(e1.a), colour);
    }
    if (const auto& contact = trail.contact()) {
        const double k = (now - contact->seconds) / SwingTrail::contactSeconds;
        if (k < 0 || k >= 1) {
            return;
        }
        const ImVec2 c = project(contact->at);
        const double length = contact->speedMps * 1.2 * view_.zoom();
        const ImU32 colour = rgba(255, 240, 180, 1 - k);
        ring(c, float((2 + 6 * k) * view_.zoom()), colour, 1.5f * u_);
        const ImVec2 e{c.x + float(contact->direction.x * length),
                       c.y + float(contact->direction.y * length)};
        list_->AddLine(c, e, colour, 1.5f * u_);
        char text[96];
        std::snprintf(text, sizeof text, "%.1f m/s · %.0f %% · %s", contact->speedMps,
                      std::floor(contact->charge * 100 + 0.5), contact->twoHands ? "two hands" : "one hand");
        list_->AddText({c.x + 3 * u_, c.y - 4 * u_ - ImGui::GetFontSize()}, colour, text);
    }
}

void PlayOverlay::marks(const EventMarks& marks, double now) {
    for (const EventMark& m : marks.marks()) {
        const bool hit = m.kind == EventMark::Kind::Hit;
        const double k = (now - m.seconds) / (hit ? EventMarks::hitSeconds : EventMarks::bounceSeconds);
        if (k < 0 || k >= 1) {
            continue;
        }
        const ImVec2 c = at(m.at);
        if (hit) {
            ring(c, float((3 + 9 * k) * u_ * 2), rgba(255, 226, 70, 1 - k), 2 * u_);
            char text[48];
            std::snprintf(text, sizeof text, "%.1f m/s", m.speedMps);
            list_->AddText({c.x + 8 * u_, c.y - 18 * u_ - float(k) * 14 * u_}, rgba(255, 240, 180, 1 - k),
                           text);
        } else {
            ring(c, float((2 + 5 * k) * u_ * 1.5), rgba(170, 220, 255, 0.8 * (1 - k)), 1.4f * u_);
        }
    }
}

void PlayOverlay::batterBox(const sp::Batter& b, double w, double h) {
    const Vec2 p = b.drawnPosition;
    list_->AddRect(at({p.x - w / 2, p.y - h}), at({p.x + w / 2, p.y}), IM_COL32(232, 82, 63, 255), 0, 0,
                   1 * u_);
}

void PlayOverlay::measuredWays(const std::vector<seedAndSprocket::puppetMaster::Trace>& ways, Vec2 from,
                               int to, bool stale) {
    constexpr std::array<ImU32, 7> colours{IM_COL32(232, 163, 58, 255),  IM_COL32(204, 132, 60, 255),
                                           IM_COL32(126, 200, 227, 255), IM_COL32(141, 211, 150, 255),
                                           IM_COL32(92, 160, 214, 255),  IM_COL32(214, 206, 120, 255),
                                           IM_COL32(206, 140, 210, 255)};
    const ImU32 alpha = stale ? IM_COL32(0, 0, 0, 80) : IM_COL32(0, 0, 0, 230);
    for (std::size_t i = 0; i < ways.size(); ++i) {
        const auto& way = ways[i];
        const ImU32 colour = (colours[i % colours.size()] & ~IM_COL32_A_MASK) | alpha;
        std::vector<ImVec2> line;
        line.reserve(way.points.size());
        double along = 0;
        for (const Vec2 p : way.points) {
            line.push_back(at({from.x + to * p.x * sp::unitsPerMetre, from.y - p.y * sp::unitsPerMetre}));
            along = std::max(along, p.x);
        }
        list_->AddPolyline(line.data(), int(line.size()), colour, ImDrawFlags_None, 1.6f * u_);
        // A jump straight up is named at its top; the others, whose tops are close, each at another place.
        const auto top =
            std::max_element(way.points.begin(), way.points.end(), [](Vec2 a, Vec2 b) { return a.y < b.y; });
        const std::size_t named = along < 1 ? std::size_t(top - way.points.begin())
                                            : (way.points.size() - 1) * (8 + 2 * (i % 5)) / 20;
        const ImVec2 label = line[named];
        list_->AddText({label.x + 6 * u_, label.y - ImGui::GetFontSize()}, colour, way.name.data(),
                       way.name.data() + way.name.size());
    }
}

void PlayOverlay::crawler(const prkos::crawler::Pose& pose, const prkos::crawler::Rig& rig, bool box,
                          bool way) {
    const Vec2 pos{pose.position.x, pose.position.y};
    const auto turned = [&](Vec2 centre, double angle, double x, double y) {
        const double ca = std::cos(angle), sa = std::sin(angle);
        return at({centre.x + x * ca - y * sa, centre.y + x * sa + y * ca});
    };
    if (box) {
        const double w = rig.widthCm / 4, h = rig.heightCm / 4, ride = rig.rideHeightCm / 4;
        const double a = -pose.pitchRad;
        const ImVec2 q[4] = {turned(pos, a, -w / 2, ride - h), turned(pos, a, w / 2, ride - h),
                             turned(pos, a, w / 2, ride), turned(pos, a, -w / 2, ride)};
        list_->AddPolyline(q, 4, IM_COL32(79, 195, 232, 255), ImDrawFlags_Closed, 1 * u_);
    }
    if (way) {
        if (pose.hasWay && pose.wayCount > 1) {
            std::vector<ImVec2> pts;
            for (std::size_t i = 0; i < pose.wayCount; ++i) {
                pts.push_back(at(pose.way[i].centre));
            }
            list_->AddPolyline(pts.data(), int(pts.size()), rgba(255, 214, 90, 0.9), 0, 1 * u_);
            const double w = rig.bodyLengthCm / 4, h = rig.bodyHeightCm / 4;
            for (std::size_t i = 0; i < pose.wayCount; ++i) {
                const Vec2 c = pose.way[i].centre;
                const double a = -pose.way[i].rollRad;
                const ImVec2 q[4] = {turned(c, a, -w / 2, -h / 2), turned(c, a, w / 2, -h / 2),
                                     turned(c, a, w / 2, h / 2), turned(c, a, -w / 2, h / 2)};
                list_->AddPolyline(q, 4, rgba(255, 214, 90, 0.35), ImDrawFlags_Closed, 1 * u_);
            }
        }
        for (const prkos::crawler::LegPose& leg : pose.legs) {
            if (leg.swingTarget) {
                const ImVec2 q = at({leg.swingTarget->x, leg.swingTarget->y});
                const float r = 1.6f * float(view_.zoom());
                list_->AddLine({q.x - r, q.y - r}, {q.x + r, q.y + r}, IM_COL32(255, 90, 122, 255),
                               1.5f * u_);
                list_->AddLine({q.x - r, q.y + r}, {q.x + r, q.y - r}, IM_COL32(255, 90, 122, 255),
                               1.5f * u_);
            }
        }
    }
}

void PlayOverlay::stand(const sp::Session& session) {
    for (int i = 0; i < session.batterCount(); ++i) {
        const sp::Batter& b = session.batter(i);
        const ImVec2 feet = at(b.drawnPosition), head = at({b.drawnPosition.x, b.drawnPosition.y - 44});
        list_->AddLine(feet, head, IM_COL32(240, 200, 140, 255), 4 * u_);
        list_->AddCircleFilled(head, 5 * u_, IM_COL32(240, 200, 140, 255));
    }
    for (int i = 0; i < session.crawlerCount(); ++i) {
        const auto& p = session.crawler(i).drawnPose().position;
        const ImVec2 c = at({p.x, p.y});
        list_->AddRectFilled({c.x - 14 * u_, c.y - 6 * u_}, {c.x + 14 * u_, c.y + 6 * u_},
                             IM_COL32(120, 180, 210, 255));
    }
}

void PlayOverlay::draft(const Polygon& outline, bool closed) {
    if (outline.empty()) {
        return;
    }
    std::vector<ImVec2> pts;
    for (const Vec2 p : outline) {
        pts.push_back(at(p));
    }
    if (pts.size() >= 3) {
        list_->AddConcavePolyFilled(pts.data(), int(pts.size()), rgba(255, 210, 74, 0.15));
    }
    list_->AddPolyline(pts.data(), int(pts.size()), IM_COL32(255, 210, 74, 255),
                       closed ? ImDrawFlags_Closed : 0, 1.5f * u_);
}

void PlayOverlay::reactionTest(const ReactionTest& test) {
    if (!test.running()) {
        return;
    }
    const ImVec2 o = view_.origin(), s = view_.size();
    const ImVec2 c{o.x + s.x / 2, o.y + s.y / 2};
    const float radius = 60 * u_;
    list_->AddRectFilled({c.x - 250 * u_, c.y - 100 * u_}, {c.x + 250 * u_, c.y + 130 * u_},
                         rgba(10, 16, 20, 0.85));
    if (test.flashShown()) {
        list_->AddCircleFilled(
            c, radius, test.flashIsGo() ? IM_COL32(255, 232, 90, 255) : IM_COL32(74, 120, 200, 255), 40);
    } else {
        list_->AddCircle(c, radius, IM_COL32(91, 107, 117, 255), 40, 2 * u_);
    }
    const auto centred = [&](float y, const char* text) {
        const ImVec2 size = ImGui::CalcTextSize(text);
        list_->AddText({c.x - size.x / 2, y}, IM_COL32(207, 216, 220, 255), text);
    };
    centred(c.y + radius + 22 * u_, "Yellow: press J, X or Space at once. Blue: do not.");
    char text[64];
    std::snprintf(text, sizeof text, "%d / %d · Esc stops", test.index() + 1, test.count());
    centred(c.y + radius + 42 * u_, text);
}

void PlayOverlay::hud(const char* text, int row) {
    const ImVec2 o = view_.origin();
    const ImVec2 size = ImGui::CalcTextSize(text);
    const ImVec2 corner{o.x + 8 * u_, o.y + 8 * u_ + float(row) * (size.y + 10 * u_)};
    list_->AddRectFilled({corner.x - 6 * u_, corner.y - 4 * u_},
                         {corner.x + size.x + 6 * u_, corner.y + size.y + 4 * u_}, IM_COL32(30, 42, 50, 220),
                         5 * u_);
    list_->AddText(corner, IM_COL32(207, 216, 220, 255), text);
}

} // namespace puppetworks
