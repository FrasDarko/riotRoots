/// @file
/// @brief Shared field names, limits and units for the inspector, level I/O and validation.
/// @code
///   visitFinish(finish, [](Process, const char*, const char*, bool&, auto fields) {
///       fields([](const char* name, const char*, auto& value, double low, double high, bool ordered) {});
///   });
/// @endcode
#pragma once
#include "prkos/procgen/terrain/finish.hpp"

namespace prkos::terrain {
/// Visit each group with its switch and a callback that enumerates scalar and array controls.
template <class Settings, class Visitor> void visitFinish(Settings& s, Visitor visit) {
    visit(Process::Edge, "edge", "A1  Edge erosion", s.edge.enabled, [&](auto field) {
        field("maxInsetM", "Maximum inset (m)", s.edge.maxInsetM, 0, .12, false);
        field("bevelM", "Shoulder depth (m)", s.edge.bevelM, 0, 1, false);
        field("intact", "Intact share", s.edge.intact, 0, 1, false);
        field("density", "Chips per m", s.edge.density, 0, 6, false);
        field("widthM", "Chip width (m)", s.edge.widthM, .02, .4, true);
        field("lengthsM", "Wavelengths (m)", s.edge.lengthsM, .02, 6, false);
        field("amplitudesM", "Amplitudes (m)", s.edge.amplitudesM, 0, .1, false);
    });
    visit(Process::Layers, "layers", "A2  Thin layers", s.layers.enabled, [&](auto field) {
        field("maxCount", "Sheets", s.layers.maxCount, 1, 3, false);
        field("lengthM", "Length (m)", s.layers.lengthM, .1, 3, true);
        field("thicknessM", "Thickness (m)", s.layers.thicknessM, .005, .15, true);
        field("maxRetreatM", "Retreat (m)", s.layers.maxRetreatM, 0, .05, false);
        field("tone", "Tone", s.layers.tone, -1, 1, false);
    });
    visit(Process::Cracks, "cracks", "A3  Fractures", s.cracks.enabled, [&](auto field) {
        field("cellM", "Cell spacing (m)", s.cracks.cellM, .4, 2, false);
        field("keep", "Edge share", s.cracks.keep, 0, .65, false);
        field("widthM", "Width (m)", s.cracks.widthM, .002, .04, false);
        field("depthM", "Depth (m)", s.cracks.depthM, 0, .02, false);
        field("branchDepth", "Branch depth", s.cracks.branchDepth, 0, 2, false);
        field("seed", "Seed offset", s.cracks.seed, 0, 65535, false);
    });
    visit(Process::Fragments, "fragments", "A4  Embedded stones", s.fragments.enabled, [&](auto field) {
        field("densityPerM2", "Stones per square m", s.fragments.densityPerM2, 0, 16, false);
        field("sizeM", "Diameter limits (m)", s.fragments.sizeM, .01, .55, true);
        field("gapM", "Gap (m)", s.fragments.gapM, 0, .15, false);
        field("heightM", "Relief (m)", s.fragments.heightM, 0, .004, false);
        field("contrast", "Contrast", s.fragments.contrast, 0, 1, false);
    });
    visit(Process::Sediment, "sediment", "A5  Sediment", s.sediment.enabled, [&](auto field) {
        field("strength", "Strength", s.sediment.strength, 0, 1, false);
        field("patchM", "Patch (m)", s.sediment.patchM, .08, 2, false);
        field("slope", "Slope sensitivity", s.sediment.slope, 0, 1, false);
        field("wash", "Wash", s.sediment.wash, 0, 1, false);
        field("tone", "Warmth", s.sediment.tone, 0, 1, false);
    });
    visit(Process::Strata, "strata", "B1  Sedimentary beds", s.strata.enabled, [&](auto field) {
        field("dipDeg", "Dip (degrees)", s.strata.dipDeg, -35, 35, false);
        field("thicknessM", "Thickness (m)", s.strata.thicknessM, .15, 3, true);
        field("continuity", "Continuity", s.strata.continuity, 0, 1, false);
        field("lengthsM", "Wavelengths (m)", s.strata.lengthsM, .3, 10, false);
        field("amplitudesM", "Amplitudes (m)", s.strata.amplitudesM, 0, .4, false);
        field("hardness", "Hardness variation", s.strata.hardness, 0, .2, false);
        field("tone", "Tone variation", s.strata.tone, 0, .5, false);
    });
    visit(Process::Erosion, "erosion", "B2  Differential erosion", s.erosion.enabled, [&](auto field) {
        field("intensityM", "Intensity (m)", s.erosion.intensityM, 0, .16, false);
        field("exposure", "Exposure", s.erosion.exposure, 0, 1, false);
        field("limitM", "Depth limit (m)", s.erosion.limitM, 0, .12, false);
    });
    visit(Process::Spalling, "spalling", "B3  Spalling", s.spalling.enabled, [&](auto field) {
        field("seed", "Seed offset", s.spalling.seed, 0, 65535, false);
        field("density", "Density", s.spalling.density, 0, 1, false);
        field("diameterM", "Diameter (m)", s.spalling.diameterM, .1, 1.2, true);
        field("depthM", "Depth (m)", s.spalling.depthM, .001, .08, true);
        field("bevel", "Bevel share", s.spalling.bevel, .08, .25, false);
        field("tone", "Fresh stone warmth", s.spalling.tone, 0, 1, false);
    });
    visit(Process::Runoff, "runoff", "B4  Runoff", s.runoff.enabled, [&](auto field) {
        field("sourceSpacingM", "Source spacing (m)", s.runoff.sourceSpacingM, .6, 4, false);
        field("widthM", "Width (m)", s.runoff.widthM, .012, .12, false);
        field("stepM", "Step (m)", s.runoff.stepM, .04, .12, false);
        field("hardness", "Hardness influence", s.runoff.hardness, 0, 2, false);
        field("decayLengthM", "Decay length (m)", s.runoff.decayLengthM, .5, 8, false);
        field("tone", "Tone", s.runoff.tone, -1, 1, false);
    });
    visit(Process::Inclusions, "inclusions", "B5  Inclusions", s.inclusions.enabled, [&](auto field) {
        field("seed", "Seed offset", s.inclusions.seed, 0, 65535, false);
        field("coverage", "Coverage", s.inclusions.coverage, 0, .4, false);
        field("sizeM", "Size (m)", s.inclusions.sizeM, .08, .6, false);
        field("aspect", "Aspect", s.inclusions.aspect, 1.5, 4, false);
        field("hardnessDelta", "Hardness change", s.inclusions.hardnessDelta, -.3, .3, false);
        field("tone", "Tone", s.inclusions.tone, -1, 1, false);
    });
    visit(Process::Veins, "veins", "B6  Mineral veins", s.veins.enabled, [&](auto field) {
        field("widthM", "Width (m)", s.veins.widthM, .002, .025, false);
        field("coverage", "Coverage", s.veins.coverage, 0, .6, false);
        field("frequency", "Frequency per m", s.veins.frequency, .2, 6, false);
        field("isoCount", "Isolines", s.veins.isoCount, 1, 4, false);
        field("breaks", "Breaks", s.veins.breaks, 0, 1, false);
        field("palette", "Palette index", s.veins.palette, 0, 4, false);
    });
}
} // namespace prkos::terrain
