/// @file
/// @brief The preview's picture for the screen: the stand-in scene, Aether's HDR over it, bloom, exposure,
/// tone mapping and sRGB; diagnostic channels with a labelled display scale; where the picture sits in a
/// panel and which plane point is under the pointer.
/// @details No game renderer is connected to the preview, so it owns the final picture (work order 06.1,
/// "Aether only"). Per pixel of Aether's output grid, once and in this order:
///
/// 1. the stand-in scene: the background colour and the visible obstacles' flat silhouettes in their
///    material colour (supersampled, in the scene's order);
/// 2. `out = aether + (1 - aether.a) * scene` (Aether's output is premultiplied linear HDR);
/// 3. bloom from Aether's bloom share (`Paint::bloom`): blurred by `bloomRadiusM` (a Gaussian approximated by
///    three box passes; metres, so the halo does not change with the preview's resolution) and added with
///    `bloomStrength`; this is the one place bloom happens;
/// 4. exposure: times 2^EV;
/// 5. tone mapping: Reinhard `x / (1 + x)` per channel by default, or a plain clip;
/// 6. sRGB encoding to RGBA8.
///
/// Overlays (outlines, handles, the grid, the probe's cross) are the UI's and are drawn after this; clean
/// captures never contain them. Diagnostic channels (`displayChannel`) are shown with a display scale that is
/// labelled as such: it is for seeing, not a measurement.
///
/// These CPU conversions require a frame with HDR pixels. During GPU playback the worker can return
/// the finished picture as a texture, in which case the UI uses the frame's map and texture directly.
///
/// @code
///   using namespace michelsonMorley;
///   DisplayImage picture = displayFinal(*result->frame, {.exposureEv = 0.5f});
///   uploadTexture(picture.width, picture.height, picture.rgba.data());      // RGBA8, sRGB, row 0 at the top
///   DisplayImage light = displayChannel(result->frame->channel, View::Light, {});   // label: "light x3.2
///   ..." ImageFit fit = fitImage(panelX, panelY, panelW, panelH, picture.width, picture.height, zoom, pan);
///   std::optional<WorldPoint> at = panelToWorld(fit, mouseX, mouseY, result->frame->reference.map);
/// @endcode
#pragma once
#include "studio/previewRun.hpp"

#include "prkos/aether/reference.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace michelsonMorley {
enum class ToneMap {
    Reinhard, ///< x / (1 + x) per channel.
    Clip      ///< min(x, 1): the HDR as it is, cut at white.
};

struct DisplaySettings {
    float exposureEv = 0;
    bool bloom = true;
    float bloomStrength = .6f;
    double bloomRadiusM = .2; ///< Standard deviation of the halo, metres in the plane.
    ToneMap toneMap = ToneMap::Reinhard;
    bool standInScene = true; ///< Background and silhouettes behind Aether (off: black).
    bool operator==(const DisplaySettings&) const = default;
};
/// @return "reinhard" or "clip".
const char* toneMapName(ToneMap toneMap);

/// @brief An 8-bit sRGB picture, row 0 at the top, and the plane rectangle it covers.
struct DisplayImage {
    int width = 0, height = 0;
    std::vector<std::uint8_t> rgba{}; ///< width * height * 4 bytes.
    prkos::aether::GridMap map{};     ///< Where it lies in the plane (the output's, or the channel's grid).
    std::string label{};              ///< What it shows and with which display scale or conversion.
    bool empty() const {
        return rgba.empty();
    }
};

/// @return The linear scene behind the effects, including coverage at obstacle edges.
prkos::aether::Grid<prkos::aether::Rgb> standInImage(const prkos::aether::GridMap& map,
                                                     std::span<const Silhouette> silhouettes,
                                                     prkos::aether::Rgb background);
/// @return The radius of each of the three box filters approximating the requested Gaussian.
int bloomBoxRadius(double sigma);

/// @return The finished picture of a frame (steps 1 to 6 of the file comment).
DisplayImage displayFinal(const PreviewFrame& frame, const DisplaySettings& settings);
/// @overload For any Aether output with its own stand-in scene.
DisplayImage displayFinal(const prkos::aether::ReferenceFrame& reference,
                          std::span<const Silhouette> silhouettes, prkos::aether::Rgb background,
                          const DisplaySettings& settings);
/// @return The linear HDR the picture was made from, before exposure and tone mapping: Aether over the
/// stand-in scene, with bloom when on (for captures and the comparison of linear images).
prkos::aether::Grid<prkos::aether::Rgb> composedHdr(const prkos::aether::ReferenceFrame& reference,
                                                    std::span<const Silhouette> silhouettes,
                                                    prkos::aether::Rgb background,
                                                    const DisplaySettings& settings);

/// @brief How a diagnostic channel is scaled for the screen.
struct ChannelScale {
    bool automatic = true; ///< Brightest value to white (HDR channels); 0..1 channels stay at 1.
    float scale = 1;       ///< When not automatic.
};
/// @return A diagnostic image for the screen, labelled with its display scale ("an empty image" with a reason
/// when the frame did not keep it).
DisplayImage displayChannel(const prkos::aether::ViewImage& image, prkos::aether::View view,
                            ChannelScale scale);

/// @return A linear value 0..1 encoded as sRGB, 0..255.
std::uint8_t encodeSrgb(float linear);

/// @brief Where a picture is drawn inside a panel: letterboxed to keep its aspect, then zoomed and panned
/// as a finished picture (the gameplay camera is not touched). All values in one set of units: the UI's
/// logical window coordinates (convert a physical pixel position with prkos::Viewport first).
struct ImageFit {
    double left = 0, top = 0, width = 0, height = 0; ///< The picture's rectangle.
    int imageWidth = 0, imageHeight = 0;
};
/// @param viewZoom Magnification of the picture (1: fits the panel). @param viewPan Offset of its centre.
ImageFit fitImage(double panelLeft, double panelTop, double panelWidth, double panelHeight, int imageWidth,
                  int imageHeight, double viewZoom = 1, WorldPoint viewPan = {});
/// @return The plane point under a panel position, or nothing outside the picture (a click there places
/// nothing). @param imageMap The plane rectangle and size of the picture shown (e.g. frame->reference.map).
std::optional<WorldPoint> panelToWorld(const ImageFit& fit, double x, double y,
                                       const prkos::aether::GridMap& imageMap);
/// @return The panel position of a plane point (for handles and outlines over the picture).
WorldPoint worldToPanel(const ImageFit& fit, WorldPoint world, const prkos::aether::GridMap& imageMap);
} // namespace michelsonMorley
