#include "game/options.hpp"

#include "director/route.hpp"
#include "prkos/platform/graphicsDevice.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <stdexcept>
#include <string_view>

namespace seedAndSprocket {
namespace {
/// The parts `--without` knows.
constexpr std::array<std::pair<std::string_view, bool Features::*>, 12> featureTable{
    {{"resident", &Features::resident},
     {"foresight", &Features::foresight},
     {"elsewhere", &Features::elsewhere},
     {"transition", &Features::transition},
     {"way", &Features::way},
     {"kept-textures", &Features::keptTextures},
     {"interim", &Features::interim},
     {"shadow-depth", &Features::shadowDepth},
     {"shadow-steps", &Features::shadowSteps},
     {"shadow-scale", &Features::shadowScale},
     {"near-buildings", &Features::nearBuildings},
     {"quality", &Features::quality}}};
std::string featureNames() {
    std::string names;
    for (const auto& [name, part] : featureTable) {
        names += (names.empty() ? "" : ", ") + std::string(name);
    }
    return names;
}
} // namespace

std::string usage() {
    return "usage: seed-and-sprocket [level.json] [--detail quarter|half|full] [--focus x y widthM] "
           "[--lantern-hall | --meadow-lab | --grass-lab | --grass-100m] [--grass-mode MODE] [--frames N] "
           "[--capture file.png] [--hidden] [--size W H] [--shadow-detail quarter|half|full] "
           "[--target-fps F] [--least-detail D] [--least-shadow-detail D] [--spawn x y] "
           "[--crawler-spawn x y] [--batters N] [--crawlers N] [--enemies N] "
           "[--skin id] [--crawler-skin id] "
           "[--practice] [--built-in-movement] [--tuning file.json] [--animation file.json] "
           "[--film f.json --film-to f.png] "
           "[--demo] [--day S] "
           "[--day-start F] [--backdrop file.json] [--no-lamps] [--lighting file.json] [--sync] "
           "[--route name] [--report file.csv] "
           "[--require-cover] [--rock-memory M] "
           "[--shadow-step P] [--hand-over W] [--without part,...] [--play-log file.csv] [--version] "
           "[--help]\n"
           "\n"
           "  level.json    a level saved from Foundry (default: the staged example level)\n"
           "  --occlusion off|observe|on|adaptive [--occ-grid 96|128|160] [--occ-4m]  F10 disables at once\n"
           "  --probe CSV [--probe-images DIR] [--sweep]  bounded frame diagnostics\n"
           "  --grass-lab    Nursery / Grass Lab. --grass-100m loads its flat control. F1 shows controls.\n"
           "  --lantern-hall 480 m of lantern-lit mazes. F4 actor shadows, F6 fog shadows.\n"
           "  --meadow-lab   Play the 30 m Nursery meadow with four connected planting zones.\n"
           "  --grass-mode   off, base, one, two, wind, close, wire, mask, seams, joined, cut or fragments\n"
           "  --grass-test   normal, dense, stress, seam, edit or walk\n"
           "  --meadow-style legacy|off|pitoma|bujna|divlja   Apply to Grass Lab or a level with beds\n"
           "  --meadow-layers 111111   Ground, short, edge, tall, rosettes, flowers\n"
           "  --grass-lod 0..3  --meadow-shadow off|vertex|fragment  --meadow-cross  --meadow-single\n"
           "  --no-meadow-contact  --no-meadow-wind   Additional modes: depth, overdraw, cycle, reload\n"

#ifdef PRKOS_ATLAS
           "  --atlas panels|hud|record|scenario|stress|rhizome   F8 toggle, F12 stop diagnostics\n"
           "  --rhizome RECIPE  grow a tip over the buildings, such as "
           "rhizome/recipes/greenhouse-left-arm.json\n"
           "  --rhizome-seconds S  how long it has grown when the level appears\n"
           "  --rhizome-look borders,joints,surfaces,affinity,saturation,plan,candidates,normal,through,\n"
           "                inspector,cost,compare\n"
#endif
           "  --frames N    stop after N frames and print frame timings (no frame limit; play is held\n"
           "                to 120 frames a second)\n"
           "  --capture F   with --frames or --route: save the last frame as a PNG picture\n"
           "  --capture-at S  with --route and --capture: the frame after S seconds instead\n"
           "  --detail D    paint the rock at a quarter, half or the full (default) resolution of the\n"
           "                screen\n"
           "  --no-fog-actors   ignore only character capsules in the fog (F4).\n"
           "  --solo-lamp       isolate the strongest hanging light (F5).\n"
           "  --no-fog-shadows  compare the same lighting without fog occluders.\n"
           "  --focus-shadows  keep fine lamp shadows around the controlled character and depth edges.\n"
           "  --adaptive-smoke  use cheaper transport for distant, faint smoke.\n"
           "  --shadow-detail D  cast the shadows at a quarter, half or the full (default) resolution of "
           "the screen\n"
           "  --target-fps F  the frame rate to hold (default 60) by drawing coarser when frames are late;\n"
           "                a run of --frames keeps its quality unless this is given\n"
           "  --least-detail D, --least-shadow-detail D  how coarse the rock (default full: never coarser) "
           "and\n"
           "                the shadows (default half) may get for that\n"
           "  --size W H    the window's size (default 1280 720)\n"
           "  --focus X Y W start with the free camera on (X, Y) level metres, W metres across\n"
           "  --spawn X Y   the characters start at (X, Y) level metres, dropped onto the ground\n"
           "                (default: the start of the first walkable line)\n"
           "  --crawler-spawn X Y  the first Crawler starts there instead (default: where the level says)\n"
           "  --batters N   batters in the session (default 1); the second is driven by the first gamepad\n"
           "  --crawlers N  Crawlers in the session (default 1)\n"
           "  --enemies N   at most N enemies in the level, 0 to 400 (default 160 with --lantern-hall,\n"
           "                none elsewhere or with --frames or --route)\n"
           "  --practice    practise moves, in three rooms full of enemies unless a level is given: N one\n"
           "                enemy more, T one, five or full, H the aim's angles and distances, P sliders of "
           "the\n"
           "                strike, the flight and the division, Backspace everything back at once, G slow\n"
           "                motion; the same as buttons in the corner, which F3 shows\n"
           "  --built-in-movement  the build's own numbers instead of the default movement, "
           "assets/movement,\n"
           "                which Puppetworks writes with \"Export as default\"\n"
           "  --tuning F    play tunings from F (Puppetworks: Settings for the game) over the default "
           "movement's,\n"
           "                read again whenever it changes (default with --practice: play-tuning.json in "
           "the\n"
           "                current folder, where it is newer than the default movement)\n"
           "  --animation F the batter's layered animation from F (Puppetworks: Layered animation), "
           "likewise\n"
           "                (default with --practice: play-animation.json)\n"
           "  --skin ID     the batter's skin (default model-d)\n"
           "  --crawler-skin ID  the Crawlers' skin (default crawler-j)\n"
           "  --film f.json --film-to f.png  play a film (game/film.hpp) and save its pictures as one sheet\n"
           "  --demo        a script plays the keyboard's part (a pitch, a swing, a run, a jump)\n"
           "  --day S       run a day in S seconds (default fixed moonlight); 0 uses level light\n"
           "  --day-start F start at F of the day: 0 sunrise, .25 noon, .5 sunset, .75 midnight (default "
           ".56)\n"
           "  --backdrop F  the sky and the layers behind the level from F, read again whenever it changes\n"
           "                (default assets/backdrops/default.json)\n"
           "  --fog D       fog density 0 to 3. Adjust with -/+ or F1/F2 in play. Home resets it.\n"
           "  --fog-edges MODE   low, sdf, native or adaptive (default adaptive)\n"
           "  --aether-shadows METHOD   auto, rhrc or local (default auto)\n"
           "  --explode X Y  trigger an explosion at level metres X Y on startup (repeatable).\n"
           "                 In --demo or --lantern-hall right-click for one.\n"
           "  --no-aether   disable game atmosphere and gameplay effects\n"
           "  --no-lamps    disable ground lanterns and the batter's eye beams\n"
           "  --lighting F  light the insides of the buildings by the plan F instead of the level's own\n"
           "                (assets/lighting); F9 reads the plan again\n"
           "  --hidden      do not show the window\n"
           "  --sync        wait for the GPU every frame, so that --frames times its work too\n"
           "  --route NAME  move the camera from --focus on, at the speed of play and without waiting for\n"
           "                the rock, print what the frames were made of and exit: " +
           std::string(director::Route::names) +
           "\n"
           "                (switch plays the demo without --focus and changes characters)\n"
           "  --report F    with --route: write every frame to F\n"
           "  --require-cover  with --route: exit with 3 when a frame had a hole in the rock\n"
           "  --rock-memory M  at most M MiB of rock on the GPU besides the coarse one (default 256); a "
           "view\n"
           "                that needs more takes coarser tiles\n"
           "  --shadow-step P  while the day passes, cast the shadows again once they lie P pixels from "
           "their\n"
           "                place (default 1)\n"
           "  --hand-over W  a character that is changed to takes commands once the view is at most W times "
           "as\n"
           "                wide as it is going to be (default 2.5; for a trial)\n"
           "  --play-log F  write how play stood after every frame it played to F, to compare two runs\n"
           "  --without P   leave out parts of SOKRAT, to compare: " +
           featureNames() +
           "\n"
           "\n"
           "  A D / arrows run, W / up / Z / K / Space jump, J / X swing, B throw, C aerial, Shift walk,\n"
           "  R respawn, Tab switches batter and Crawler; a gamepad plays as well.\n"
           "  A click puts the character you drive there; R and a fall out of the level bring it back "
           "there.\n"
           "  V free camera (arrows / WASD fly it), F frames the level, mouse wheel or Q / E zoom, F3 shows "
           "the frame rate, Esc quits\n";
}

namespace {
std::string_view textAfter(const char* option, const char* what, int argc, char** argv, int& i) {
    if (i + 1 >= argc) {
        throw std::invalid_argument(std::string(option) + " needs " + what);
    }
    return argv[++i];
}

/// Switch off the parts named in `list`, separated by commas.
void leaveOut(std::string_view list, Features& features) {
    while (!list.empty()) {
        const std::string_view name = list.substr(0, list.find(','));
        list.remove_prefix(std::min(list.size(), name.size() + 1));
        bool known = false;
        for (const auto& [part, member] : featureTable) {
            if (part == name) {
                features.*member = false;
                known = true;
            }
        }
        if (!known) {
            throw std::invalid_argument("--without knows " + featureNames() + ", not '" + std::string(name) +
                                        "'");
        }
    }
}

double numberAfter(const char* option, int argc, char** argv, int& i) {
    const std::string_view text = i + 1 < argc ? argv[++i] : "";
    double value = 0;
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value);
    if (text.empty() || parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size() ||
        !std::isfinite(value)) {
        throw std::invalid_argument(std::string(option) + " needs a number, got '" + std::string(text) + "'");
    }
    return value;
}

int countAfter(const char* option, int argc, char** argv, int& i) {
    const double value = numberAfter(option, argc, argv, i);
    if (value < 0 || value > 8 || value != std::floor(value)) {
        throw std::invalid_argument(std::string(option) + " needs a whole number from 0 to 8");
    }
    return static_cast<int>(value);
}

int pixelsAfter(const char* option, int argc, char** argv, int& i) {
    const double value = numberAfter(option, argc, argv, i);
    if (value < 64 || value > 16384 || value != std::floor(value)) {
        throw std::invalid_argument(std::string(option) + " needs whole numbers from 64 to 16384");
    }
    return static_cast<int>(value);
}

prkos::paint::Detail detailAfter(const char* option, int argc, char** argv, int& i) {
    const std::string_view value = i + 1 < argc ? argv[++i] : "";
    for (int d = 0; d < int(prkos::paint::Detail::Count); ++d) {
        if (value == prkos::paint::detailName(prkos::paint::Detail(d))) {
            return prkos::paint::Detail(d);
        }
    }
    throw std::invalid_argument(std::string(option) + " needs quarter, half or full, got '" +
                                std::string(value) + "'");
}
} // namespace

Options parseOptions(int argc, char** argv) {
    Options options;
    bool explicitDay = false, explicitMethod = false, explicitEnemies = false;
    for (int i = 1; i < argc; ++i) {
        const std::string_view argument = argv[i];
        if (argument == "--version") {
            options.version = true;
        } else if (argument == "--help" || argument == "-h") {
            options.help = true;
        } else if (argument == "--lantern-hall") {
            options.lanternHall = true;
        } else if (argument == "--meadow-lab") {
            options.meadowLab = true;
        } else if (argument == "--grass-lab" || argument == "--grass-100m") {
            options.grassLab = true;
            options.fullGrass = argument == "--grass-100m";
        } else if (argument == "--meadow-style") {
            auto& style = options.meadowStyle;
            style = textAfter("--meadow-style", "a style", argc, argv, i);
            if (style != "legacy" && style != "pitoma" && style != "bujna" && style != "divlja" &&
                style != "off")
                throw std::invalid_argument("Unknown meadow style");
            options.grassLab = true;
        } else if (argument == "--meadow-layers") {
            auto& layers = options.meadowLayers;
            layers = textAfter("--meadow-layers", "six bits", argc, argv, i);
            if (layers.size() != 6 || layers.find_first_not_of("01") != std::string::npos)
                throw std::invalid_argument("Expected six layer bits");
        } else if (argument == "--meadow-shadow") {
            auto& mode = options.meadowShadow;
            mode = textAfter("--meadow-shadow", "a method", argc, argv, i);
            if (mode != "off" && mode != "vertex" && mode != "fragment")
                throw std::invalid_argument("Unknown shadow receiver");
        } else if (argument == "--meadow-cross") {
            options.grassLab = options.demo = options.meadowCross = true;
        } else if (argument == "--meadow-single") {
            options.meadowSingle = true;
        } else if (argument == "--no-meadow-contact") {
            options.meadowContact = false;
        } else if (argument == "--no-meadow-wind") {
            options.meadowWind = false;
        } else if (argument == "--grass-lod") {
            options.grassLod = countAfter("--grass-lod", argc, argv, i);
            if (options.grassLod > 3)
                throw std::invalid_argument("Expected grass LOD 0 to 3");
        } else if (argument == "--grass-test") {
            options.grassLab = true;
            options.grassTest = textAfter("--grass-test", "a route", argc, argv, i);
        } else if (argument == "--grass-mode") {
            options.grassMode = textAfter("--grass-mode", "a mode", argc, argv, i);
        } else if (argument == "--hidden") {
            options.hidden = true;
        } else if (argument == "--occlusion") {
            auto& m = options.occlusion;
            m = textAfter("--occlusion", "off, observe or on", argc, argv, i);
            if (m != "off" && m != "observe" && m != "on" && m != "adaptive") {
                throw std::invalid_argument("Invalid occlusion mode");
            }
        } else if (argument == "--occ-grid") {
            const auto grid = textAfter("--occ-grid", "96, 128 or 160", argc, argv, i);
            if (grid == "96") {
                options.grid = 96;
            } else if (grid == "128") {
                options.grid = 128;
            } else if (grid != "160") {
                throw std::invalid_argument("Invalid grid");
            }
        } else if (argument == "--occ-4m") {
            options.segment = 4;
        } else if (argument == "--probe") {
            options.probe = textAfter("--probe", "a CSV file", argc, argv, i);
        } else if (argument == "--probe-images") {
            options.probeImages = textAfter("--probe-images", "an existing directory", argc, argv, i);
        } else if (argument == "--sweep") {
            options.sweep = true;

#ifdef PRKOS_ATLAS
        } else if (argument == "--atlas") {
            if (++i >= argc) {
                throw std::invalid_argument("--atlas needs a mode");
            }
            options.atlasMode = argv[i];
            if (options.atlasMode != "panels" && options.atlasMode != "hud" &&
                options.atlasMode != "record" && options.atlasMode != "scenario" &&
                options.atlasMode != "stress" && options.atlasMode != "rhizome") {
                throw std::invalid_argument("Unknown ATLAS mode");
            }
        } else if (argument == "--rhizome") {
            options.rhizome = textAfter("--rhizome", "a recipe below the assets", argc, argv, i);
        } else if (argument == "--rhizome-look") {
            options.rhizomeLook = textAfter("--rhizome-look", "names with commas between", argc, argv, i);
        } else if (argument == "--rhizome-seconds") {
            options.rhizomeSeconds = numberAfter("--rhizome-seconds", argc, argv, i);
#endif
        } else if (argument == "--frames") {
            if (i + 1 >= argc) {
                throw std::invalid_argument("--frames needs a number");
            }
            const std::string_view value = argv[++i];
            const auto parsed = std::from_chars(value.data(), value.data() + value.size(), options.frames);
            if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size() || options.frames < 1) {
                throw std::invalid_argument("--frames needs a positive whole number, got '" +
                                            std::string(value) + "'");
            }
        } else if (argument == "--size") {
            options.width = pixelsAfter("--size", argc, argv, i);
            options.height = pixelsAfter("--size", argc, argv, i);
        } else if (argument == "--detail") {
            options.detail = detailAfter("--detail", argc, argv, i);
        } else if (argument == "--no-fog-actors") {
            options.fogActors = false;
        } else if (argument == "--solo-lamp") {
            options.soloLamp = true;
        } else if (argument == "--no-fog-shadows") {
            options.fogShadows = false;
        } else if (argument == "--focus-shadows") {
            options.focusShadows = true;
        } else if (argument == "--adaptive-smoke") {
            options.adaptiveSmoke = true;
        } else if (argument == "--shadow-detail") {
            options.shadowDetail = detailAfter("--shadow-detail", argc, argv, i);
        } else if (argument == "--least-detail") {
            options.leastDetail = detailAfter("--least-detail", argc, argv, i);
        } else if (argument == "--least-shadow-detail") {
            options.leastShadowDetail = detailAfter("--least-shadow-detail", argc, argv, i);
        } else if (argument == "--target-fps") {
            options.targetFps = numberAfter("--target-fps", argc, argv, i);
            if (!(*options.targetFps >= 10 && *options.targetFps <= 1000)) {
                throw std::invalid_argument("--target-fps needs a number from 10 to 1000");
            }
        } else if (argument == "--focus") {
            double values[3]{};
            for (double& value : values) {
                const std::string_view text = i + 1 < argc ? argv[++i] : "";
                const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value);
                if (text.empty() || parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size() ||
                    !std::isfinite(value)) {
                    throw std::invalid_argument("--focus needs x, y and a width in metres, got '" +
                                                std::string(text) + "'");
                }
            }
            if (values[2] <= 0) {
                throw std::invalid_argument("--focus needs a positive width");
            }
            options.focus = prkos::WorldPoint{values[0], values[1]};
            options.focusWidthM = values[2];
        } else if (argument == "--explode") {
            const char* option = argv[i];
            const double x = numberAfter(option, argc, argv, i);
            options.explosions.push_back({x, numberAfter(option, argc, argv, i)});
        } else if (argument == "--spawn") {
            const double x = numberAfter("--spawn", argc, argv, i);
            options.spawn = prkos::WorldPoint{x, numberAfter("--spawn", argc, argv, i)};
        } else if (argument == "--crawler-spawn") {
            const double x = numberAfter("--crawler-spawn", argc, argv, i);
            options.crawlerSpawn = prkos::WorldPoint{x, numberAfter("--crawler-spawn", argc, argv, i)};
        } else if (argument == "--batters") {
            options.batters = countAfter("--batters", argc, argv, i);
        } else if (argument == "--crawlers") {
            options.crawlers = countAfter("--crawlers", argc, argv, i);
        } else if (argument == "--enemies") {
            const double count = numberAfter("--enemies", argc, argv, i);
            if (count < 0 || count > 400 || count != std::floor(count)) {
                throw std::invalid_argument("--enemies needs a whole number from 0 to 400");
            }
            options.enemies = static_cast<int>(count);
            explicitEnemies = true;
        } else if (argument == "--skin" || argument == "--crawler-skin") {
            if (i + 1 >= argc) {
                throw std::invalid_argument(std::string(argument) + " needs a skin's name");
            }
            auto& skin = argument == "--skin" ? options.skin : options.crawlerSkin;
            skin = argv[++i];
        } else if (argument == "--demo") {
            options.demo = true;
        } else if (argument == "--day") {
            options.daySeconds = numberAfter("--day", argc, argv, i);
            if (*options.daySeconds < 0) {
                throw std::invalid_argument("--day needs zero or more seconds");
            }
        } else if (argument == "--day-start") {
            explicitDay = true;
            options.dayStart = numberAfter("--day-start", argc, argv, i);
            if (options.dayStart < 0 || options.dayStart >= 1) {
                throw std::invalid_argument("--day-start needs a share of the day from 0 up to 1");
            }
        } else if (argument == "--rock-memory") {
            const double value = numberAfter("--rock-memory", argc, argv, i);
            if (value < 16 || value > 65536 || value != std::floor(value)) {
                throw std::invalid_argument("--rock-memory needs a whole number of MiB from 16 to 65536");
            }
            options.rockMemoryMiB = static_cast<int>(value);
        } else if (argument == "--shadow-step") {
            options.shadowStepPixels = numberAfter("--shadow-step", argc, argv, i);
            if (options.shadowStepPixels <= 0) {
                throw std::invalid_argument("--shadow-step needs more than zero pixels");
            }
        } else if (argument == "--backdrop") {
            options.backdrop = textAfter("--backdrop", "a file", argc, argv, i);
        } else if (argument == "--fog") {
            options.fog = numberAfter("--fog", argc, argv, i);
            if (!(*options.fog >= 0 && *options.fog <= 3)) {
                throw std::invalid_argument("--fog needs a density from 0 to 3");
            }
        } else if (argument == "--no-aether") {
            options.aether = false;
        } else if (argument == "--fog-edges") {
            const auto mode = textAfter("--fog-edges", "a mode", argc, argv, i);
            const auto& choices = prkos::aether::fogEdgeModes;
            const auto choice = std::ranges::find(choices, mode, &prkos::aether::FogEdgeChoice::key);
            if (choice == choices.end()) {
                throw std::invalid_argument("--fog-edges needs low, sdf, native or adaptive");
            }
            options.fogEdges = choice->mode;
        } else if (argument == "--aether-shadows") {
            const auto method = textAfter("--aether-shadows", "a method", argc, argv, i);
            const auto& choices = prkos::aether::shadowMethods;
            const auto choice = std::ranges::find(choices, method, &prkos::aether::ShadowChoice::key);
            if (choice == choices.end()) {
                throw std::invalid_argument("--aether-shadows needs auto, rhrc or local");
            }
            explicitMethod = true;
            options.shadowMethod = choice->method;
        } else if (argument == "--no-lamps") {
            options.lamps = false;
        } else if (argument == "--lighting") {
            options.lighting = textAfter("--lighting", "a plan's file", argc, argv, i);
        } else if (argument == "--sync") {
            options.synchronize = true;
        } else if (argument == "--route") {
            options.route = textAfter("--route", "a route's name", argc, argv, i);
            if (!director::Route::named(options.route, {})) {
                throw std::invalid_argument("--route knows " + std::string(director::Route::names) +
                                            ", not '" + options.route + "'");
            }
        } else if (argument == "--report") {
            options.report = textAfter("--report", "a file name", argc, argv, i);
        } else if (argument == "--practice") {
            options.practice = true;
        } else if (argument == "--built-in-movement") {
            options.builtInMovement = true;
        } else if (argument == "--tuning") {
            options.tuning = textAfter("--tuning", "a file name", argc, argv, i);
        } else if (argument == "--animation") {
            options.animation = textAfter("--animation", "a file name", argc, argv, i);
        } else if (argument == "--film") {
            options.film = textAfter("--film", "a file name", argc, argv, i);
        } else if (argument == "--film-to") {
            options.filmTo = textAfter("--film-to", "a file name", argc, argv, i);
        } else if (argument == "--play-log") {
            options.playLog = textAfter("--play-log", "a file name", argc, argv, i);
        } else if (argument == "--require-cover") {
            options.requireCover = true;
        } else if (argument == "--hand-over") {
            options.handOverWidths = numberAfter("--hand-over", argc, argv, i);
            if (!(options.handOverWidths >= 1)) {
                throw std::invalid_argument("--hand-over needs a number of 1 or more");
            }
        } else if (argument == "--without") {
            leaveOut(textAfter("--without", "a part's name", argc, argv, i), options.features);
        } else if (argument == "--capture-at") {
            options.captureAt = numberAfter("--capture-at", argc, argv, i);
        } else if (argument == "--capture") {
            if (i + 1 >= argc) {
                throw std::invalid_argument("--capture needs a file name");
            }
            options.capture = argv[++i];
        } else if (argument.starts_with("-")) {
            throw std::invalid_argument("unknown option '" + std::string(argument) + "'");
        } else if (options.level.empty()) {
            options.level = argument;
        } else {
            throw std::invalid_argument("only one level can be given, got a second: '" +
                                        std::string(argument) + "'");
        }
    }
    if (options.batters == 0 && options.crawlers == 0) {
        throw std::invalid_argument("--batters 0 --crawlers 0: nobody plays");
    }
    if (!options.capture.empty() && options.frames == 0 && options.route.empty()) {
        throw std::invalid_argument(
            "--capture needs --frames or --route, so the game knows which frame to save");
    }
    if (options.film.empty() != options.filmTo.empty()) {
        throw std::invalid_argument("--film and --film-to go together: the film and where its pictures go");
    }
    if (options.route.empty() && (options.requireCover || options.captureAt || !options.report.empty())) {
        throw std::invalid_argument("--report, --require-cover and --capture-at need --route");
    }
    if (!options.route.empty()) {
        const bool leads = director::Route::named(options.route, {})->leads();
        if (options.frames > 0 || leads != options.focus.has_value()) {
            throw std::invalid_argument("--route ends by itself, without --frames, and needs --focus, where "
                                        "it starts; switch follows the characters and takes none");
        }
        options.demo = options.demo || !leads; // the script changes the characters
    }
    if (options.meadowCross && (options.crawlers != 1 || options.batters != 1))
        throw std::invalid_argument("--meadow-cross needs one batter and one Crawler");
    if (options.crawlerSpawn && options.crawlers == 0) {
        throw std::invalid_argument("--crawler-spawn needs a Crawler");
    }
    if (options.level.filename() == "nursery_grass_lab.json" ||
        options.level.filename() == "nursery_grass_lab_100m.json") {
        options.grassLab = true;
        options.fullGrass = options.level.filename() == "nursery_grass_lab_100m.json";
    }
    if (options.lanternHall || options.level.filename() == "lantern-hall.json") {
        if (options.grassLab || options.meadowLab || (options.lanternHall && !options.level.empty())) {
            throw std::invalid_argument("--lantern-hall already selects a level");
        }
        if (!explicitDay)
            options.dayStart = .72;
        if (!explicitMethod)
            options.shadowMethod = prkos::aether::ShadowMethod::Rhrc;
        if (!options.spawn) {
            options.spawn = prkos::WorldPoint{23, -.25};
            if (options.crawlers > 0 && !options.crawlerSpawn) {
                options.crawlerSpawn = prkos::WorldPoint{26, -.25};
            }
        }
    }
    if (options.practice) {
        if (options.grassLab || options.meadowLab || options.lanternHall) {
            throw std::invalid_argument("--practice goes with a level's file, not with a laboratory");
        }
        if (options.level.empty() && !options.spawn) {
            options.spawn = prkos::WorldPoint{4, 0};
        }
    }
    if (options.meadowLab && (options.grassLab || !options.level.empty())) {
        throw std::invalid_argument("--meadow-lab already selects a level");
    }
    if (options.meadowLab) {
        if (!explicitDay) {
            options.dayStart = .22;
        }
        if (!options.spawn) {
            options.spawn = prkos::WorldPoint{3.8, -1};
            if (options.crawlers > 0 && !options.crawlerSpawn) {
                options.crawlerSpawn = prkos::WorldPoint{6.2, -1};
            }
        }
    }
    if (!options.grassTest.empty()) {
        auto& t = options.grassTest;
        if (t == "walk") {
            options.frames = 4000;
            options.demo = true;
        } else {
            if (t != "normal" && t != "dense" && t != "stress" && t != "seam" && t != "edit") {
                throw std::invalid_argument("Unknown grass test");
            }
            options.frames = 1800;
            options.focus = prkos::WorldPoint{t == "normal" ? 4.
                                              : t == "seam" ? 76.
                                              : t == "edit" ? 17.
                                                            : 100.,
                                              0};
            options.focusWidthM = t == "stress" ? 2 : 8;
        }
    }
    if ((!options.probe.empty() || !options.probeImages.empty() || options.sweep) &&
        (options.frames < 1 ||
         options.frames > (options.probeImages.empty() && !options.sweep ? 120000 : 12000) ||
         (options.sweep && !options.focus))) {
        throw std::invalid_argument(
            "Profiling needs --frames 1..120000 (12000 with images or sweep) and --sweep needs --focus");
    }
    constexpr std::string_view modes[]{"off",   "base",  "one",      "two",    "wind",  "close",
                                       "wire",  "mask",  "seams",    "joined", "cut",   "fragments",
                                       "cycle", "depth", "overdraw", "reload", "reveal"};
    if (!options.grassMode.empty() && std::ranges::find(modes, options.grassMode) == std::end(modes)) {
        throw std::invalid_argument("Unknown grass mode");
    }
    if (!explicitEnemies && (!options.lanternHall || options.frames > 0 || !options.route.empty())) {
        options.enemies = 0;
    }
    if (options.grassLab && !explicitDay) {
        options.dayStart = .19;
    }
    if (options.grassLab && !options.spawn) {
        options.spawn = prkos::WorldPoint{1.5, -1};
        if (options.crawlers > 0 && !options.crawlerSpawn) {
            options.crawlerSpawn = prkos::WorldPoint{4.5, -1};
        }
    }
    if (!options.aether && !options.explosions.empty()) {
        throw std::invalid_argument("--explode needs Aether, remove --no-aether");
    }
    return options;
}

std::filesystem::path levelToLoad(const Options& options) {
    if (options.lanternHall) {
        return prkos::platform::assetRoot() / "levels/demos/lantern-hall.json";
    }
    if (options.meadowLab) {
        return prkos::platform::assetRoot() / "levels/examples/nursery_meadow_lab.json";
    }
    if (options.practice && options.level.empty()) {
        return prkos::platform::assetRoot() / "levels/demos/three-rooms.json";
    }
    if (options.grassLab && options.level.empty()) {
        return prkos::platform::assetRoot() / "levels" / "examples" /
               (options.fullGrass ? "nursery_grass_lab_100m.json" : "nursery_grass_lab.json");
    }
    return options.level.empty() ? prkos::platform::assetRoot() / "levels" / "examples" / "rock-gallery.json"
                                 : options.level;
}
} // namespace seedAndSprocket
