// game.enemies.shown: every enemy near the view has its effect and nothing else has one: not one that was
// taken away (`Enemies::clear`), of which a picture would hang in the air that no bat can hit. Usage:
// enemy_effects_tests <assets folder>
#include "arena/levelArena.hpp"
#include "enemies/enemies.hpp"
#include "view/followingEffects.hpp"

#include <cstdio>
#include <exception>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <vector>

using namespace seedAndSprocket;
using prkos::math::Vec2;

namespace {
void require(bool ok, const std::string& what) {
    if (!ok) {
        throw std::runtime_error(what);
    }
}

void shown(const std::filesystem::path& assets) {
    const prkos::BuiltGround ground{prkos::GroundSurvey{}, {}};
    const arena::LevelArena level(ground, {0, 40, 0, 20});
    prkos::aether::EffectLibrary library(assets);
    library.stageFolder(assets / "effects");
    library.commit();
    prkos::aether::EffectSystem effects(library);
    enemies::Enemies foes(level.arena());
    play::Strikeables things;
    FollowingEffects looks;
    prkos::aether::FrameContext time;
    const auto playing = [&] {
        std::vector<Followed> followed;
        for (const auto& enemy : foes.all()) {
            followed.push_back({.id = enemy.id,
                                .effect = "pollen-orb",
                                .place = {.position = level.toMetres(enemy.drawnPosition)},
                                .present = enemy.present()});
        }
        looks.follow(followed, effects, {0, 0, 40, 20});
        ++time.frame;
        time.elapsedSeconds = 1. / 60;
        effects.beginFrame(time, {});
        return effects.telemetry().instances;
    };
    const auto spawn = [&](int count) {
        foes.clear(things);
        for (int i = 0; i < count; ++i) {
            foes.spawn(enemies::EnemyKind::PollenOrb, Vec2{100. + 60 * i, 200});
        }
    };
    for (const int count : {1, 5, 1, 3, 0, 5}) {
        spawn(count);
        require(playing() == count, "as many are shown as there are, " + std::to_string(count) + ": " +
                                        std::to_string(effects.telemetry().instances));
        require(playing() == count, "and stay so");
    }
}
} // namespace

int main(int argc, char** argv) try {
    if (argc != 2) {
        std::fprintf(stderr, "usage: enemy_effects_tests <assets folder>\n");
        return 2;
    }
    shown(argv[1]);
    std::puts("ok   shown");
    return 0;
} catch (const std::exception& error) {
    std::fprintf(stderr, "FAIL shown: %s\n", error.what());
    return 1;
}
