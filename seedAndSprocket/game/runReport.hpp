/// @file
/// @brief What a run of the game was like to watch: every frame's time and what its rock was made of.
/// @details Frames are kept in memory, up to a limit, and written when the run is over: measuring neither
/// writes files nor waits while the level plays. No frame is left out of the sums, the first ones included.
///
/// @code
///   RunReport report(1280. * 720, 1000. / 60);
///   report.add({.atMs = now, .intervalMs = sinceLast, .workMs = work, .rock = stats.coverage});   // a frame
///   report.log(terrainLayer.pace());
///   report.save("run.csv");
/// @endcode
#pragma once
#include "prkos/render/painterlyRenderer.hpp"
#include "prkos/render/terrainLayer.hpp"

#include <filesystem>
#include <vector>

namespace seedAndSprocket {
/// @brief One presented frame.
struct FrameRecord {
    double atMs{};              ///< When it was presented, since the first.
    double simSeconds{};        ///< How far the camera and the route had come, in steps of 1/120 s.
    double playSeconds{};       ///< How far play had come (play::Session::simulatedSeconds).
    double intervalMs{};        ///< From the frame before to this one: as long as that one was seen.
    double workMs{};            ///< Making it, without the wait for the frame limit.
    double prepareMs{};         ///< Of that, the rock's tiles: planning and uploads (TerrainLayer::prepare).
    std::size_t uploaded{};     ///< Tiles uploaded for it.
    std::size_t textureBytes{}; ///< What the rock's tiles take on the GPU.
    std::size_t texturesMade{}; ///< How many textures were made for them so far.
    prkos::paint::TerrainMemory memory{}; ///< The same by what it is kept for.
    std::size_t coarser{};                ///< Levels the rock is coarser than the view would take.
    prkos::paint::RenderStats drawn{};    ///< What drawing it took, the sun's shadows among it.
    prkos::paint::TerrainCoverage rock{};
    bool switched = false; ///< Another character was taken in this frame.
    /// How far the turning light moved the shadow of something a metre nearer in this frame; 0 when the
    /// shadows kept their direction.
    double shadowsMovedPx{};
};
/// @brief The frames of a run.
class RunReport {
public:
    /// @param viewPixels The pixels of the picture. @param targetMs The longest a frame should take.
    RunReport(double viewPixels, double targetMs) : view(viewPixels), target(targetMs) {}
    void add(const FrameRecord& frame);
    /// @return How many frames had a place where rock may be and nothing was shown.
    std::size_t framesWithHoles() const;
    std::size_t frames() const {
        return records.size() + lost;
    }
    /// @brief Write the sums to the log: the frames, the holes, what stood in for how long, the tiles.
    void log(const prkos::paint::TilePace& pace) const;
    /// @brief Write every kept frame as a line of comma separated values.
    void save(const std::filesystem::path& file) const;

private:
    static constexpr std::size_t most = 60000; ///< Eight minutes at 120 frames a second.
    /// Less than so many square pixels is the rounding of a tile's edge, not a hole.
    static constexpr double nothing = .5;
    double view, target;
    std::size_t lost = 0; ///< Frames after the store was full.
    std::vector<FrameRecord> records;
};
} // namespace seedAndSprocket
