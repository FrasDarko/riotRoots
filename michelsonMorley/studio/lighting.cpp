#include "studio/lighting.hpp"

#include "studio/sceneEdit.hpp"

#include "prkos/aether/frame.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>

namespace michelsonMorley {
namespace aether = prkos::aether;
namespace {
using V = aether::View;
using C = LightingChannel;

constexpr const char* hdrScale =
    "brightest value to white (automatic) or times a chosen scale; a display scale";

const std::array<ChannelInfo, 13> channelTable = {{
    {C::Final, V::Final, "final", "Final", "Output",
     "Aether over the stand-in scene after bloom, exposure and tone mapping: is the problem in the "
     "composition, the exposure or the effect itself",
     "the Display settings' conversion (bloom, exposure, tone mapping, sRGB), each applied once", "output"},
    {C::LinearHdr, V::Final, "hdr", "HDR before display", "Output",
     "the linear HDR the picture is made from (Aether over the stand-in scene, bloom when on), before "
     "exposure and tone mapping",
     "times a display scale (automatic: the brightest value to white), clipped; no exposure, no tone "
     "mapping",
     "output"},
    {C::Clean, V::Final, "clean", "Clean (no handles)", "Output",
     "the final picture without outlines, handles, the grid or labels: what a clean capture holds",
     "as Final", "output"},
    {C::Emission, V::Emission, "emission", "Emission", "Sources",
     "the light put into the transfer by sources, splats and light particles: is a source missing or "
     "added twice",
     hdrScale, "transfer (extended area)"},
    {C::Coverage, V::Coverage, "coverage", "Coverage (occlusion)", "Obstacles",
     "obstacles as the transfer sees them (the optical mask): a closed slit, a shifted silhouette, a wrong "
     "role",
     "0..1 as it is (white: fully covered)", "transfer (extended area)"},
    {C::Density, V::Density, "density", "Density", "Medium",
     "the medium's and the instant splats' density at the transfer's cells: why smoke does not move or "
     "doubles",
     "rho / (1 + rho), 0..1", "transfer (extended area)"},
    {C::Velocity, V::Velocity, "velocity", "Velocity", "Medium",
     "the medium's flow: red is x, green is y; 0.5 is still, 4 m/s reaches 0 or 1", "0..1 as Aether maps it",
     "transfer (extended area)"},
    {C::Transmittance, V::Transmittance, "transmittance", "Transmittance", "Obstacles",
     "per cell, from coverage and density: how much light a cell lets through",
     "0..1 as it is (white: all through)", "transfer (extended area)"},
    {C::Light, V::Light, "light", "Light (raw R-HRC)", "Lighting",
     "what the transfer delivered, raw, on its own grid 1:1 (nearest sampling, no upsampling): is light "
     "lost in the transfer or only in the display",
     hdrScale, "transfer (extended area), 1:1"},
    {C::Film, V::Film, "film", "Film (lit fog)", "Lighting",
     "the lit fog alone: ambient plus the scattered raw light", hdrScale, "output"},
    {C::Sharp, V::Sharp, "sharp", "Sharp", "Content",
     "the sharp elements alone, in their order: errors of order, alpha and resolution choice", hdrScale,
     "output"},
    {C::Soft, V::Soft, "soft", "Soft", "Content",
     "the soft elements alone, in their order: errors of order, alpha and resolution choice", hdrScale,
     "output"},
    {C::Bloom, V::Bloom, "bloom", "Bloom", "Processing",
     "the bloom share of the output, before the screen's blur: halos", hdrScale, "output"},
}};

const std::array<ContributionSwitch, 14> switchTable = {{
    {"rhrc", "R-HRC (light transfer)",
     "the picture: on, the fog is lit by the transfer; off, ambient fog only", "the preview (never saved)",
     false, true, ""},
    {"fog", "Fog (visible medium)", "the picture: off, no fog is drawn (the medium is still simulated)",
     "the preview; the scene's own Fog > visible is the scene document's", false, true, ""},
    {"emission", "Emission (effect lights, light particles)",
     "the picture: off, effects put no light into the plane (their sprites stay)", "the preview", false, true,
     ""},
    {"sceneLights", "Scene lights", "the picture: off, the scene's own sources put no light into the plane",
     "the preview; each light's Enabled is the scene document's", false, true, ""},
    {"bloom", "Bloom", "the screen conversion only (display.hpp, the one place bloom happens)",
     "the preview's display settings (no game renderer is connected); each element's bloom share is its "
     "effect's or the scene look's",
     false, true, ""},
    {"particles", "Dynamic particles (sprites, trails, beams)",
     "the picture: off, no sprite, trail or beam is drawn (their light and density stay)", "the preview",
     false, true, ""},
    {"prerendered", "Pre-rendered elements (textured sprites)",
     "the picture: off, sprites drawn from atlas or flipbook cells are left out (soft dots stay)",
     "the preview", false, true, ""},
    {"occlusion", "R-HRC occlusion", "the picture: off, obstacles block no light (collisions stay)",
     "the preview", false, true, ""},
    {"obstacles", "Obstacles (master switch)",
     "the history: off, no obstacle enters any mask (light, collision, front); a replay",
     "the preview "
     "(the Scene workspace's switch); each obstacle's roles are the scene document's",
     true, true, ""},
    {"shadows3d", "3D shadows", "", "", false, false,
     "no 3D renderer is connected to the preview (needs a renderer link for SceneObstacle cast3DShadows "
     "geometry and LightDef::alsoIn3D lamps)"},
    {"surfaces3d", "3D surfaces (lit surface)", "", "", false, false,
     "no 3D renderer is connected: there is no surface to light (needs the game renderer's 3D view in the "
     "composition)"},
    {"temporal", "Temporal filter", "", "", false, false,
     "Aether's CPU reference has no temporal filter (prkos::aether::ReferenceSettings has no history "
     "input); needs the GPU path with its filter settings"},
    {"upscaling", "Upscaling", "", "", false, false,
     "not a switch of prkos::aether::ReferenceSettings: the CPU reference always upsamples the light "
     "along edges. Inspect the source 1:1 instead: the Light channel shows the raw grid cell for cell"},
    {"overdraw", "Overdraw", "", "", false, false,
     "the CPU reference counts no overdraw (needs a per-pixel count of drawn elements in "
     "prkos::aether::ReferenceFrame or the telemetry)"},
}};

std::string lower(std::string_view text) {
    std::string out(text);
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c) { return char(std::tolower(c)); });
    return out;
}

std::string number(double v) {
    char text[32];
    std::snprintf(text, sizeof text, "%.4g", v);
    return text;
}

std::string rgbText(aether::Rgb c) {
    return number(c.r) + ", " + number(c.g) + ", " + number(c.b);
}

std::string cellText(const char* grid, const ProbeCell& cell) {
    if (!cell.map.valid()) {
        return std::string(grid) + ": no grid";
    }
    std::string text = std::string(grid) + " " + std::to_string(cell.map.size.width) + " x " +
                       std::to_string(cell.map.size.height) + ", cell (" + std::to_string(cell.i) + ", " +
                       std::to_string(cell.j) + "), " + number(cell.map.cellWidth()) + " m";
    if (!cell.inside) {
        text += " (outside the grid)";
    }
    return text;
}

std::optional<ProbeCell> cellAt(const aether::GridMap& map, WorldPoint p) {
    if (!map.valid()) {
        return std::nullopt;
    }
    const WorldPoint c = map.toCells(p);
    ProbeCell cell;
    cell.map = map;
    cell.i = int(std::floor(c.x));
    cell.j = int(std::floor(c.y));
    cell.inside = cell.i >= 0 && cell.j >= 0 && cell.i < map.size.width && cell.j < map.size.height;
    return cell;
}

/// The y-intervals of a shape's parts (bounds of their points and radii), and the x-extent of all.
struct PartSpan {
    double left = 0, right = 0;
    std::vector<std::pair<double, double>> ys{};
};
PartSpan spanOf(const std::vector<SolidPart>& parts) {
    PartSpan s;
    bool first = true;
    for (const SolidPart& part : parts) {
        double top = 1e300, bottom = -1e300;
        for (const WorldPoint& p : part.points) {
            top = std::min(top, p.y - part.radiusM);
            bottom = std::max(bottom, p.y + part.radiusM);
            if (first) {
                s.left = p.x - part.radiusM;
                s.right = p.x + part.radiusM;
                first = false;
            }
            s.left = std::min(s.left, p.x - part.radiusM);
            s.right = std::max(s.right, p.x + part.radiusM);
        }
        if (top <= bottom) {
            s.ys.emplace_back(top, bottom);
        }
    }
    std::sort(s.ys.begin(), s.ys.end());
    return s;
}

bool covers(const PartSpan& s, double top, double bottom) {
    double reached = top;
    for (const auto& [a, b] : s.ys) {
        if (a > reached + 1e-9) {
            return false;
        }
        reached = std::max(reached, b);
    }
    return reached >= bottom - 1e-9;
}

void rename(SceneObstacle& o, std::string_view id, std::string name) {
    o.id = std::string(id);
    o.name = std::move(name);
}
} // namespace

// ---- Channels
// -----------------------------------------------------------------------------------------------

std::span<const ChannelInfo> lightingChannels() {
    return channelTable;
}

const ChannelInfo& channelInfo(LightingChannel channel) {
    for (const ChannelInfo& c : channelTable) {
        if (c.channel == channel) {
            return c;
        }
    }
    return channelTable.front();
}

LightingChannel shownChannel(aether::View view, bool linearHdr, bool clean) {
    if (view == aether::View::Final) {
        return linearHdr ? LightingChannel::LinearHdr
               : clean   ? LightingChannel::Clean
                         : LightingChannel::Final;
    }
    for (const ChannelInfo& c : channelTable) {
        if (c.view == view && c.channel != LightingChannel::LinearHdr &&
            c.channel != LightingChannel::Clean) {
            return c.channel;
        }
    }
    return LightingChannel::Final;
}

std::optional<LightingChannel> channelNamed(std::string_view name) {
    const std::string wanted = lower(name);
    for (const ChannelInfo& c : channelTable) {
        const bool viewAlias = c.channel != LightingChannel::LinearHdr &&
                               c.channel != LightingChannel::Clean && wanted == aether::viewName(c.view);
        if (wanted == c.name || viewAlias) {
            return c.channel;
        }
    }
    return std::nullopt;
}

DisplayImage displayLinearHdr(const PreviewFrame& frame, const DisplaySettings& settings,
                              ChannelScale scale) {
    DisplayImage picture;
    picture.map = frame.reference.map;
    const aether::Grid<aether::Rgb> hdr =
        composedHdr(frame.reference, frame.silhouettes, frame.background, settings);
    if (hdr.cells.empty()) {
        picture.label = "HDR before display: no output in this frame";
        return picture;
    }
    float s = scale.scale;
    if (scale.automatic) {
        float peak = 0;
        for (const aether::Rgb& c : hdr.cells) {
            peak = std::max(peak, std::isfinite(c.r) ? std::max({c.r, c.g, c.b}) : 0.f);
        }
        s = peak > 0 ? 1.f / peak : 1.f;
    }
    picture.width = hdr.size.width;
    picture.height = hdr.size.height;
    picture.rgba.resize(hdr.cells.size() * 4);
    for (std::size_t k = 0; k < hdr.cells.size(); ++k) {
        const aether::Rgb c = hdr.cells[k] * s;
        picture.rgba[4 * k + 0] = encodeSrgb(std::min(c.r, 1.f));
        picture.rgba[4 * k + 1] = encodeSrgb(std::min(c.g, 1.f));
        picture.rgba[4 * k + 2] = encodeSrgb(std::min(c.b, 1.f));
        picture.rgba[4 * k + 3] = 255;
    }
    picture.label = "HDR before display x" + number(s) + " (display scale" +
                    (scale.automatic ? ", automatic" : "") + "; not a measurement), linear, clipped, " +
                    (settings.bloom ? "bloom included" : "no bloom") + ", no exposure or tone mapping";
    return picture;
}

// ---- Switches
// -----------------------------------------------------------------------------------------------

aether::FogMode fogModeFor(bool shown, bool transfer) {
    if (!shown) {
        return aether::FogMode::None;
    }
    return transfer ? aether::FogMode::Transfer : aether::FogMode::Ambient;
}

std::span<const ContributionSwitch> contributionSwitches() {
    return switchTable;
}

const ContributionSwitch& contributionSwitch(std::string_view id) {
    for (const ContributionSwitch& s : switchTable) {
        if (id == s.id) {
            return s;
        }
    }
    return switchTable.front();
}

// ---- Probe
// --------------------------------------------------------------------------------------------------

std::string probeUnavailable(bool playing, const PreviewFrame* frame, std::int64_t clockStep, bool current) {
    if (playing) {
        return "the clock plays: a reading belongs to one paused frame (pause to read the grids; the CPU "
               "reference keeps them only for a paused render)";
    }
    if (!frame) {
        return "no picture yet";
    }
    if (!current) {
        return "the picture is being updated: the reading waits for the frame of the newest request";
    }
    if (frame->step != clockStep) {
        return "the picture is of step " + std::to_string(frame->step) + ", the clock is at step " +
               std::to_string(clockStep);
    }
    return {};
}

ProbeReading probeFrame(const PreviewFrame& frame, WorldPoint at) {
    ProbeReading r;
    r.world = at;
    r.step = frame.step;
    r.frame = frame.probe ? frame.probe->frame : 0;
    const aether::ReferenceFrame& ref = frame.reference;
    if (auto c = cellAt(ref.map, at)) {
        r.output = *c;
        if (c->inside && ref.output.size.cells() != 0) {
            r.outputValue = ref.output.at(c->i, c->j);
        }
    }
    if (auto c = cellAt(ref.transfer.map, at)) {
        r.transfer = *c;
        if (c->inside && ref.transfer.image.size().cells() != 0) {
            r.emission = ref.transfer.image.emission.at(c->i, c->j);
            r.transmittance = ref.transfer.image.transmittance.at(c->i, c->j);
            r.coverage = ref.transfer.coverage.at(c->i, c->j);
            r.transferDensity = ref.transfer.density.at(c->i, c->j);
            r.instantDensity = ref.transfer.instant.at(c->i, c->j);
            if (ref.light.size == ref.transfer.map.size) {
                r.light = ref.light.at(c->i, c->j);
            }
        }
    }
    if (auto c = cellAt(frame.maskMap, at)) {
        r.mask = *c;
    }
    return r;
}

std::vector<ProbeLine> probeLines(const ProbeReading& r, bool fromRun) {
    std::vector<ProbeLine> lines;
    const std::string notKept =
        "the frame did not keep its diagnostic images (a diagnostic channel or a click probe keeps them)";
    const std::string runOnly = "read by the run only: click to probe this point (a new paused render)";
    auto add = [&](std::string name, std::optional<std::string> value, std::string where,
                   const std::string& reason) {
        ProbeLine line{.name = std::move(name), .where = std::move(where)};
        line.available = value.has_value();
        line.value = value ? std::move(*value) : std::string("not available");
        if (!line.available) {
            line.reason = reason;
        }
        lines.push_back(std::move(line));
    };
    add("World position", "(" + number(r.world.x) + ", " + number(r.world.y) + ") m", "plane, y down", "");
    add("Belongs to",
        "step " + std::to_string(r.step) + (r.frame ? ", paused frame #" + std::to_string(r.frame) : ""),
        fromRun ? "read by the run at its render" : "read from the kept frame (no new render)", "");
    std::optional<std::string> out;
    if (r.outputValue) {
        const aether::Rgba c = r.outputValue->colour;
        out = "rgba " + number(c.r) + ", " + number(c.g) + ", " + number(c.b) + ", " + number(c.a) +
              "; bloom " + rgbText(r.outputValue->bloom);
    }
    add("Output (HDR, premultiplied)", out, cellText("output", r.output),
        r.output.inside ? "no output image" : "outside the output (in the margin)");
    const std::string transferWhere = cellText("transfer", r.transfer);
    const std::string transferReason = !r.transfer.map.valid() ? "the transfer did not run for this frame"
                                       : !r.transfer.inside    ? "outside the transfer grid"
                                                               : notKept;
    add("Emission S", r.emission ? std::optional(rgbText(*r.emission)) : std::nullopt, transferWhere,
        transferReason);
    add("Coverage (optical)", r.coverage ? std::optional(number(*r.coverage)) : std::nullopt, transferWhere,
        transferReason);
    add("Transmittance", r.transmittance ? std::optional(number(*r.transmittance)) : std::nullopt,
        transferWhere, transferReason);
    add("Density (medium + splats)",
        r.transferDensity ? std::optional(number(*r.transferDensity)) : std::nullopt, transferWhere,
        transferReason);
    add("Instant density (splats)",
        r.instantDensity ? std::optional(number(*r.instantDensity)) : std::nullopt, transferWhere,
        transferReason);
    add("Raw light (R-HRC)", r.light ? std::optional(rgbText(*r.light)) : std::nullopt, transferWhere,
        r.emission && !r.light ? "the raw field was not kept on the transfer's grid" : transferReason);
    add("Medium density", r.mediumDensity ? std::optional(number(*r.mediumDensity)) : std::nullopt,
        cellText("medium", r.density), runOnly);
    add("Velocity",
        r.velocity ? std::optional("(" + number(r.velocity->x) + ", " + number(r.velocity->y) + ") m/s")
                   : std::nullopt,
        cellText("medium", r.density), runOnly);
    const std::string maskWhere = cellText("masks", r.mask);
    add("Light mask", r.lightMask ? std::optional(number(*r.lightMask)) : std::nullopt, maskWhere,
        fromRun ? "no obstacle mask this frame" : runOnly);
    add("Collision mask", r.collisionMask ? std::optional(number(*r.collisionMask)) : std::nullopt, maskWhere,
        fromRun ? "no obstacle mask this frame" : runOnly);
    add("Front mask", r.frontMask ? std::optional(number(*r.frontMask)) : std::nullopt, maskWhere,
        fromRun ? "no obstacle mask this frame" : runOnly);
    add("Sample ID", std::nullopt, "",
        "the CPU reference does not record which particle, splat or source wrote a cell (needs a per-cell "
        "id in prkos::aether::ReferenceFrame)");
    return lines;
}

// ---- The full-wall check
// ------------------------------------------------------------------------------------

aether::PlaneRect extendedArea(const PreviewScene& scene) {
    aether::PlaneRect r = aether::visibleRect(sceneView(scene.camera));
    r.left -= scene.marginM;
    r.top -= scene.marginM;
    r.right += scene.marginM;
    r.bottom += scene.marginM;
    return r;
}

OcclusionCheck checkFullWall(const PreviewFrame& frame, const PreviewScene& scene, std::string_view lightId,
                             std::string_view wallId, const RenderRequest& request) {
    OcclusionCheck c;
    c.tolerance = std::ldexp(1.0, -10);
    c.format = "one step of the light image's format on the GPU path (" +
               std::to_string(frame.plan.light.bytesPerCell) +
               " bytes per cell, RGBA16F: 2^-10 of the value); the CPU reference holds floats";
    const int li = lightIndex(scene, lightId);
    const int wi = obstacleIndex(scene, wallId);
    if (li < 0 || !scene.lights[std::size_t(li)].enabled) {
        c.unavailable = "the source '" + std::string(lightId) + "' is not in the scene or is off";
        return c;
    }
    if (wi < 0 || !scene.obstacles[std::size_t(wi)].enabled) {
        c.unavailable = "the wall '" + std::string(wallId) + "' is not in the scene or is off";
        return c;
    }
    if (!request.sceneLights) {
        c.unavailable = "the scene lights are switched off in the preview";
        return c;
    }
    if (!frame.reference.transferRan) {
        c.unavailable = "the transfer did not run (" +
                        (frame.plan.transferOff.empty() ? std::string("the fog mode is not R-HRC")
                                                        : frame.plan.transferOff) +
                        "): there is no raw field";
        return c;
    }
    const aether::GridMap& map = frame.reference.transfer.map;
    const aether::Grid<aether::Rgb>& light = frame.reference.light;
    if (!map.valid() || light.size != map.size || light.cells.empty()) {
        c.unavailable = "the frame did not keep the raw field (show the Light channel or probe a point)";
        return c;
    }

    // What else could light the field, and whether the wall closes the extended area.
    for (std::size_t i = 0; i < scene.lights.size(); ++i) {
        if (int(i) != li && scene.lights[i].enabled) {
            c.notIsolated.push_back("another scene light is on: " + scene.lights[i].id);
        }
    }
    if (request.effectLights) {
        for (const SceneInstance& in : scene.instances) {
            c.notIsolated.push_back("instance " + in.id + " (" + in.effect +
                                    ") may put light into the plane: its effect's lights and emission");
        }
    }
    const SceneObstacle& wall = scene.obstacles[std::size_t(wi)];
    if (!request.rhrcOcclusion) {
        c.notIsolated.push_back("R-HRC occlusion is switched off: obstacles block no light");
    }
    if (!wall.roles.rhrcOccluder || wall.roles.transmission > 0) {
        c.notIsolated.push_back("the wall is not opaque to light (occluder " +
                                std::string(wall.roles.rhrcOccluder ? "on" : "off") + ", transmission " +
                                number(wall.roles.transmission) + ")");
    }
    const SceneState state = sceneStateAt(scene, frame.seconds);
    const ScenePose wallPose = state.obstacles[std::size_t(wi)];
    const PartSpan span = spanOf(solidParts(wall.shape, wallPose));
    const aether::PlaneRect area = extendedArea(scene);
    if (std::abs(std::remainder(wallPose.rotationDeg, 180.0)) > 1e-6) {
        c.notIsolated.push_back("the wall is turned: the check needs it upright across the area");
    } else if (!covers(span, area.top, area.bottom)) {
        c.notIsolated.push_back("the wall does not close the extended area across (" + number(area.top) +
                                " to " + number(area.bottom) + " m): light can pass it");
    }

    // Front: between the source and the wall, near the source's line; behind: everything past the wall.
    const ScenePose source = state.lights[std::size_t(li)];
    const double radius = scene.lights[std::size_t(li)].radiusM;
    const double wallMid = (span.left + span.right) / 2;
    const double dir = wallMid >= source.position.x ? 1 : -1;
    const double clear = std::max(2 * map.cellWidth(), .1);
    const double nearWall = dir > 0 ? span.left - clear : span.right + clear;
    const double farWall = dir > 0 ? span.right + clear : span.left - clear;
    const double fromSource = source.position.x + dir * (radius + clear);
    c.frontArea = {std::min(fromSource, nearWall), std::max(area.top, source.position.y - 2),
                   std::max(fromSource, nearWall), std::min(area.bottom, source.position.y + 2)};
    c.behindArea = dir > 0 ? aether::PlaneRect{farWall, area.top, area.right, area.bottom}
                           : aether::PlaneRect{area.left, area.top, farWall, area.bottom};
    double sum = 0;
    for (int j = 0; j < map.size.height; ++j) {
        for (int i = 0; i < map.size.width; ++i) {
            const WorldPoint p = map.cellCentre(i, j);
            const double v = light.at(i, j).peak();
            if ((dir > 0 ? fromSource < nearWall : nearWall < fromSource) && p.x >= c.frontArea.left &&
                p.x <= c.frontArea.right && p.y >= c.frontArea.top && p.y <= c.frontArea.bottom) {
                sum += v;
                ++c.frontCells;
            } else if (p.x >= c.behindArea.left && p.x <= c.behindArea.right && p.y >= c.behindArea.top &&
                       p.y <= c.behindArea.bottom) {
                c.behind = std::max(c.behind, v);
                ++c.behindCells;
            }
        }
    }
    if (c.frontCells == 0 || c.behindCells == 0) {
        c.unavailable = c.frontCells == 0 ? "no cells of the raw field lie between the source and the wall"
                                          : "no cells of the raw field lie behind the wall";
        return c;
    }
    c.front = sum / c.frontCells;
    if (!(c.front > 0)) {
        c.unavailable = "no light reaches the space in front of the wall";
        return c;
    }
    c.measured = true;
    c.isolated = c.notIsolated.empty();
    c.passed = c.isolated && c.behind <= c.front * c.tolerance;
    return c;
}

// ---- The first experiment
// -----------------------------------------------------------------------------------

const std::vector<ExperimentStep>& firstExperimentSteps() {
    using F = aether::FogMode;
    static const std::vector<ExperimentStep> steps = {
        {.number = 1,
         .title = "Uniform medium, one small source",
         .doThis = "An empty scene with an even, still medium; a small finite source (0.1 m disc) 5 m left "
                   "of the centre; no other source, bloom off. Camera, exposure, time (step 9) and seed are "
                   "locked.",
         .expect = "Final and Film: a round glow around the source in the fog, falling off with distance. "
                   "Light: the raw field brightest at the source, smooth and symmetric; nothing else lights "
                   "the fog.",
         .channels = {C::Final, C::Light, C::Film},
         .fog = F::Transfer},
        {.number = 2,
         .title = "A full opaque wall",
         .doThis =
             "An opaque wall at x = 0 across the whole extended area (the view and its margin), between "
             "the source and the right half.",
         .expect = "Coverage (occlusion): one white bar from top to bottom of the grid. Light (raw R-HRC): "
                   "dark behind the wall; the measured raw light behind it stays within the format's "
                   "tolerance of nothing (ambient and bloom are not part of the raw field).",
         .channels = {C::Coverage, C::Light},
         .fog = F::Transfer,
         .measuresWall = true},
        {.number = 3,
         .title = "The matching Slit Wall",
         .doThis = "The wall replaced by a Slit Wall of the same size with three openings of 0.5 m (many "
                   "cells of the transfer grid, so each is resolved).",
         .expect = "Coverage: three openings. Light: three beams fanning out behind them. Film: the lit fog "
                   "in three shafts. Move the wall while paused: Inspect Lighting shows the beams follow the "
                   "openings at once, with no new births.",
         .channels = {C::Coverage, C::Light, C::Film},
         .fog = F::Transfer},
        {.number = 4,
         .title = "The explosion at the flash",
         .doThis = "furnace-burst at the source's place (the small source off), looked at at its flash "
                   "(step 9).",
         .expect =
             "The wide emission of the explosion gives wider, softer beams than the small source. Judge "
             "accuracy with Emission, Coverage and Light, not with the final look.",
         .channels = {C::Emission, C::Coverage, C::Light, C::Final},
         .fog = F::Transfer},
        {.number = 5,
         .title = "A: ambient fog, B: R-HRC",
         .doThis = "The same state captured three times through the comparison: A with ambient fog (the "
                   "transfer off), B with the transfer on, and a view without medium. Direct particles stay "
                   "visible; no 3D light is connected, so it cannot differ.",
         .expect = "A: the fog evenly lit, no shafts. B: shafts behind the openings. No medium: only the "
                   "direct particles. The particles look the same in all three.",
         .channels = {C::Final},
         .fog = F::Transfer,
         .compares = true},
        {.number = 6,
         .title = "When the result is off: the channels in order",
         .doThis = "Look at the diagnostic channels in this order before changing any parameter.",
         .expect = "Emission (is the source there, once), Coverage (the mask), Transmittance, Light (the raw "
                   "field), Density, Film (the lit fog), Final (the composition).",
         .channels = {C::Emission, C::Coverage, C::Transmittance, C::Light, C::Density, C::Film, C::Final},
         .fog = F::Transfer},
    };
    return steps;
}

PreviewScene experimentScene(int step) {
    PreviewScene scene = newScene(std::string(experimentSceneId), "First experiment");
    scene.seed = 1;
    scene.marginM = 2;
    scene.durationSeconds = 2;
    scene.background = {.01f, .01f, .012f};
    scene.scaleNote = "the source is 5 m left of the wall; the walls span the whole extended area";
    addFog(scene, .3); // an even, still medium
    scene.fog.look.bloomScale = 0;
    const std::string light = addLight(scene, {-5, 0});
    for (SceneLight& l : scene.lights) {
        if (l.id == light) {
            l.id = std::string(experimentLight);
            l.name = "Small source";
            l.intensity = 20;
        }
    }
    if (step < 2) {
        return scene;
    }
    const aether::PlaneRect area = extendedArea(scene);
    const WorldPoint from{-.2, area.top - 1}, to{.2, area.bottom + 1};
    const bool slits = step >= 3;
    SceneObstacle wall = obstacleFromDrag(slits ? ShapeKind::SlitWall : ShapeKind::Block, from, to, true);
    if (slits) {
        wall.shape.slits = 3;
        wall.shape.gapM = .5;
    }
    wall.roles.rhrcOccluder = true;
    wall.roles.transmission = 0;
    wall.roles.collision = true;
    const std::string id = addObstacle(scene, wall);
    for (SceneObstacle& o : scene.obstacles) {
        if (o.id == id) {
            rename(o, slits ? experimentSlits : experimentWall, slits ? "Slit wall" : "Full wall");
        }
    }
    if (step < 4) {
        return scene;
    }
    const std::string burst = addInstance(scene, experimentEffect, {-5, 0});
    for (SceneInstance& in : scene.instances) {
        if (in.id == burst) {
            in.id = std::string(experimentBurst);
            in.startSeconds = 0.0;
        }
    }
    for (SceneLight& l : scene.lights) {
        l.enabled = false; // the beams come from the explosion's emission alone
    }
    return scene;
}

double openingCells(const PreviewScene& scene, double transferCellM) {
    const int i = obstacleIndex(scene, experimentSlits);
    if (i < 0 || !(transferCellM > 0)) {
        return 0;
    }
    return scene.obstacles[std::size_t(i)].shape.gapM / transferCellM;
}

std::vector<std::string> brokenLocks(const ExperimentLocks& locks, const SceneCamera& camera,
                                     const DisplaySettings& display, std::int64_t step, std::uint32_t seed) {
    std::vector<std::string> broken;
    if (!(camera == locks.camera)) {
        broken.push_back("the camera moved");
    }
    if (display.exposureEv != locks.exposureEv) {
        broken.push_back("exposure " + number(display.exposureEv) + " EV (locked at " +
                         number(locks.exposureEv) + ")");
    }
    if (display.bloom != locks.bloom) {
        broken.push_back(std::string("bloom ") + (display.bloom ? "on" : "off") + " (locked " +
                         (locks.bloom ? "on" : "off") + ")");
    }
    if (step != locks.step) {
        broken.push_back("the clock is at step " + std::to_string(step) + " (locked at " +
                         std::to_string(locks.step) + ")");
    }
    if (seed != locks.seed) {
        broken.push_back("seed " + std::to_string(seed) + " (locked at " + std::to_string(locks.seed) + ")");
    }
    return broken;
}
} // namespace michelsonMorley
