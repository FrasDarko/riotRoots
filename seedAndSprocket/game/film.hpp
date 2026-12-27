/// @file
/// @brief Films: pictures of play made without a player, by the game's own renderer.
/// @details A film is a short JSON file: where the character starts, which keys are pressed when, and which
/// fixed steps are photographed. The game plays it from its first step at 120 steps a second, whatever the
/// machine does, and lays the pictures out in one sheet (Options::film, `--film`). It is off unless asked
/// for.
///
/// @code
///   { "spawn": [4, 0], "widthM": 8, "columns": 4,
///     "keys": [ {"key": "right", "at": 0.1, "for": 1.5}, {"key": "jump", "at": 0.6, "for": 0.3} ],
///     "from": 0.6, "to": 1.4, "pictures": 12,
///     "enemies": [[7, -1.2]], "ways": true, "silhouette": false, "above": false }
///
///   seed-and-sprocket level.json --film jump.json --film-to jump.png --hidden
/// @endcode
///
/// `keys` name the actions of play (`play::PlayActions`), times are seconds. Without `focus` the camera
/// follows the character. `ways` draws how the enemies flew, `path` how she went. `silhouette` paints the
/// characters black on a plain ground. `above` shows them from above, on a plain ground with the plane of
/// play as a line across it, the viewer's side at the bottom. `"climb": {"from": 0.2, "to": 3, "walls": 2}`
/// has her jump up between two walls by herself in that time (or up one wall, holding toward it): presses
/// that no list of times would hit.
#pragma once
#include "prkos/geometry/shapes.hpp"
#include "prkos/platform/sdl.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace seedAndSprocket {
struct Film {
    struct Press {
        std::string key;
        double at = 0, seconds = .05;
    };
    struct Climb {
        double from = 0, to = 0; ///< Seconds; nothing while they are equal.
        int walls = 2;
        int first = 1; ///< The side of the first wall she goes for.
    };
    std::vector<Press> keys;
    Climb climb;
    std::optional<prkos::WorldPoint> spawn, focus;
    double widthM = 8;      ///< How much of the level a picture shows, across.
    std::vector<int> steps; ///< The fixed steps photographed, in order.
    int columns = 4;
    int cellWidth = 480, cellHeight = 270; ///< Of one picture in the sheet, pixels.
    int crawlers = 0;
    std::vector<prkos::WorldPoint> enemies; ///< They stay where they are put.
    bool ways = false;
    bool path = false;
    bool silhouette = false;
    bool above = false;
    bool drivesCrawler = false;
    std::string look = "layered"; ///< Which animation is shown: "layered" or "earlier".
};

/// @brief Read a film. @throws std::runtime_error naming the file and what is wrong with it.
Film loadFilm(const std::filesystem::path& path);

/// @brief The pictures of a film, laid out in rows.
class FilmSheet {
public:
    explicit FilmSheet(const Film& film);
    /// @brief The next picture, scaled to its place.
    void add(SDL_Surface* picture);
    /// @brief Paint what stands out from `ground` black, for a silhouette. Returns a picture of its own.
    static prkos::platform::SdlOwner<SDL_Surface, SDL_DestroySurface> blackened(SDL_Surface* picture,
                                                                                SDL_Color ground);
    void save(const std::filesystem::path& path) const;

private:
    int columns_, cellWidth_, cellHeight_, next_ = 0;
    prkos::platform::SdlOwner<SDL_Surface, SDL_DestroySurface> sheet_;
};
} // namespace seedAndSprocket
