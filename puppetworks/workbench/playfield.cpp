#include "workbench/playfield.hpp"

#include <cmath>
#include <limits>

namespace puppetworks {
namespace sp = seedAndSprocket::play;

sp::Course flatCourse() {
    sp::Course course;
    course.name = "flat floor";
    course.polygons.push_back(rectangle(0, 560, course.width, course.height));
    return course;
}

Playfield::Playfield(SharedTuning& tuning, sp::Course course, PlayersSetup players)
    : tuning_(tuning), course_(std::move(course)), map_(std::make_unique<sp::CourseMap>(course_)),
      live_{&map_->solid()},
      arena_{live_, course_.width, course_.height, course_.cellsPerUnit, course_.spawns},
      players_(std::move(players)) {
    makeSession();
}

void Playfield::makeSession() {
    arena_.width = course_.width;
    arena_.height = course_.height;
    arena_.solidCellsPerUnit = course_.cellsPerUnit;
    arena_.spawns = course_.spawns;
    // (slow motion and a pause stay as they were)
    const double scale = session_ ? session_->timeScale : 1;
    const bool paused = session_ ? session_->paused : false;
    session_.reset();
    session_ = std::make_unique<sp::Session>(arena_, tuning_.session, tuning_.kinds, tuning_.behaviours,
                                             players_.sessionSetup());
    session_->timeScale = scale;
    session_->paused = paused;
    players_.apply(session_->controls());
}

void Playfield::rasterise() {
    auto next = std::make_unique<sp::CourseMap>(course_);
    live_.map = &next->solid();
    map_ = std::move(next);
}

void Playfield::edit(Polygons polygons) {
    course_.polygons = std::move(polygons);
    rasterise();
}

void Playfield::load(sp::Course course) {
    course_ = std::move(course);
    const double scale = session_->timeScale;
    const bool paused = session_->paused;
    session_.reset();
    rasterise();
    makeSession();
    session_->timeScale = scale;
    session_->paused = paused;
}

void Playfield::setPlayers(const PlayersSetup& players) {
    players_ = players;
    makeSession();
}

void Playfield::restart() {
    makeSession();
}

std::optional<sp::CharacterRef> Playfield::driven(int source) const {
    return session_->controls().driven(source);
}

void Playfield::placeCharacter(sp::CharacterRef who, prkos::math::Vec2 at) {
    if (who.kind == sp::CharacterKind::Batter && who.index < session_->batterCount()) {
        session_->batter(who.index).respawn(arena_, at);
    } else if (who.kind == sp::CharacterKind::Crawler && who.index < session_->crawlerCount()) {
        session_->crawler(who.index).place(arena_, at);
    }
}

void Playfield::respawn(sp::CharacterRef who) {
    if (who.kind == sp::CharacterKind::Batter && who.index < session_->batterCount()) {
        placeCharacter(who, session_->batter(who.index).spawn);
    } else if (who.kind == sp::CharacterKind::Crawler && who.index < session_->crawlerCount()) {
        placeCharacter(who, session_->crawler(who.index).spawn);
    }
}

std::uint32_t Playfield::pitch(int crawler) {
    if (crawler < 0 || crawler >= session_->crawlerCount() || session_->batterCount() == 0) {
        return 0;
    }
    const auto& from = session_->crawler(crawler).pose().position;
    int target = 0;
    double nearest = std::numeric_limits<double>::max();
    for (int i = 0; i < session_->batterCount(); ++i) {
        const prkos::math::Vec2 p = session_->batter(i).body.position;
        const double d = std::hypot(p.x - from.x, p.y - from.y);
        if (d < nearest) {
            nearest = d;
            target = i;
        }
    }
    return session_->throwSeed(crawler, target);
}

void Playfield::clearSeeds() {
    for (sp::Seed& seed : session_->seeds().all()) {
        seed.gone = true;
    }
    std::vector<sp::PlayEvent> discarded;
    session_->seeds().removeGone(discarded);
}

} // namespace puppetworks
