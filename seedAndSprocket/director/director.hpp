/// @file
/// @brief The director: decides what leads the camera and is all the game asks about its view.
/// @details One of three leads it:
/// - **play** (`ActiveGameplay`): it follows the character in play, and travels in one movement to another,
///   or to where that one was put;
/// - **the player**, who flies it while the characters stand (`fly`, until `land`);
/// - **a staged shot** (`stage`): a measured trip, a directed scene.
///
/// @code
///   director::Director director;
///   director.begin(her, 25);                              // a cut to play, 25 m across
///   director.follow(her, ahead);                          // every frame, with where she is now
///   director.step(1. / 120, {});                          // every simulation step
///   const prkos::Camera view = director.view(alpha);      // to draw with
///
///   director.stage(std::make_shared<Route>(route));       // a shot leads it,
///   director.stage(nullptr);                              // and play again: the view travels back
/// @endcode
#pragma once
#include "director/activeGameplay.hpp"
#include "director/rig.hpp"

#include <memory>
#include <optional>

namespace seedAndSprocket::director {
class Director {
public:
    /// @param travels To somebody else the view goes in one movement, out, across and in again; without, it
    /// eases there.
    explicit Director(bool travels = true) : travels_(travels) {}
    /// @brief The numbers of the camera of play from now on; the view eases to them.
    void tune(const ActiveGameplay::Tuning& tuning) {
        play_.tuning = tuning;
    }
    const ActiveGameplay::Tuning& tuning() const {
        return play_.tuning;
    }

    // ---- play
    /// @brief Show somebody at once, `widthM` metres across, and follow them.
    void begin(const Subject& subject, double widthM);
    /// @brief Whom play is about, once a frame; nobody when no character is driven. The view stays where it
    /// is while the player flies it; a staged shot is told as well (Moment::subject).
    /// @param ahead How much later than the last step() the subject is there, seconds: a frame has several
    /// steps, or none, and each of them follows where the subject was at its time.
    void follow(const std::optional<Subject>& subject, double ahead = 0);
    /// @return How many metres across the player wants play shown, also while something else leads.
    double playWidth() const {
        return playWidthM_;
    }
    /// @return What play would show of somebody once the view rests on them.
    prkos::Camera restingOn(const Subject& subject) const;

    // ---- the player's own flight
    /// @brief The player flies it from where it is.
    void fly();
    /// @brief The same, from this view on.
    void fly(const Framing& from);
    /// @brief The same, on its way to all of a rectangle.
    void flyTo(const prkos::Bounds& bounds);
    /// @brief Back to play, as wide as before; the next follow() says where.
    void land();
    bool flying() const {
        return flies_;
    }

    // ---- a shot
    /// @brief This leads the camera, beginning with a cut; none: whatever led it before does.
    void stage(std::shared_ptr<Shot> shot);
    /// @brief Be here at once, for something that leads the camera from outside, view by view. Play travels
    /// back from there when it goes on.
    void place(const Framing& framing);

    // ---- the view
    /// @brief Advance by `seconds` of simulated time. `input` zooms play and flies the free camera.
    void step(double seconds, const CameraInput& input);
    /// @brief Zoom by wheel notches, positive in.
    void zoomBy(double notches);
    /// @param alpha Between the previous (0) and the latest (1) simulation step.
    prkos::Camera view(double alpha) const {
        return rig_.interpolated(alpha);
    }
    /// The way the view is on (see CameraRig): for the hand-over of a character and for what has to be
    /// painted.
    const CameraRig& rig() const {
        return rig_;
    }

private:
    CameraRig rig_;
    ActiveGameplay play_;
    std::shared_ptr<Shot> staged_;
    /// @return The subject at the time of a step.
    Subject subjectNow() const;
    std::optional<Subject> subject_; ///< Whom play is about, as last told,
    double ahead_ = 0;               ///< and so many seconds after the last step.
    bool away_ = true;               ///< Play does not have the view: it travels back with the next follow().
    double playWidthM_ = 8;
    double elapsed_ = 0; ///< Of the staged shot.
    bool travels_, flies_ = false;
};
} // namespace seedAndSprocket::director
