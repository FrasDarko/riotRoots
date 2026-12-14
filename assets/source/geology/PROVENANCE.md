# Painterly geological sources

> **Unused.** These masters fed the material maps of the retired rock terrain. The maps
> (`assets/materials/geology`) were removed when the terrain from the `terrainGen` prototype
> replaced it, so nothing in the build reads these files any more. They are kept as source art.

Both original PNGs were generated offline for RIOT ROOTS using OpenAI ImageGen during N7D. They remain at the service's original resolution of 1254 × 1254. Neither the application nor the build calls any image generation service. Source art and native rendering evidence have separate directories.

| Master | Direction | Registered use |
|---|---|---|
| pigment-master.png | Four front-on gouache fields with calm warm sandstone, violet-grey weathering, compacted sienna earth and cool mineral inclusions. Diffuse pigment, restrained fissures and soft brush marks. | The upper-right, lower-left and lower-right quadrants provide weathered-rock, earth and mineral-stone. Each original quadrant is 627 × 627. The alternate upper-left sandstone remains in the master. |
| sandstone-master.png | Dedicated full-bleed honey sandstone. Broad warm cream facets, selective small fissures, occasional grey-blue flecks and visible brushwork. | The entire high-resolution image supplies the main sandstone. |

N01 guided the palette and the size of calm painted areas. N02, N03 and N04 guided evaluation on several formations. H01 guided scale and surface depth. R02 and R08 informed continuity. Neither master contains reference-image pixels, vegetation, a level illustration or an authored collision boundary. Artistic review is pending.

The offline preparation tool crops the registered sources, overlaps opposite edges, moderates saturation and produces a 512 × 512 runtime representation. All maps of each material occupy the same 6.4 × 6.4 m period, with U increasing right and V down. The master image dimensions are recorded here; the existing runtime schema's masterPx field describes the dimensions decoded by the loader. Source and runtime checksums are in SHA256SUMS. The preparation tool was
`tools/legacy/prepareGeologyMaps.py`; it was deleted with the rest of the old tooling and can be
recovered from git history (it exists up to commit `0302efd`).

## Wind-carved revision

The new full-frame **scoured-face-master.png** is a separate 1254 × 1254 original generated offline with OpenAI ImageGen for this revision. The direction was a straight-on, unlit field of wind-abraded buff limestone in gouache, with elongated pale beds, cool mauve pigment and a few interrupted quartz whiskers. The master depicts material only. The registered working tile uses the complete painting, opposite-edge blending, 512 × 512 pixels, U to the right, V down, 6.4 m square and 0.043 m relief. The original master and four derived maps are included in SHA256SUMS. The generation service is outside the build and both executables. The user retains artistic approval.

## G8 stratified faces

OpenAI ImageGen produced the independent 1254 × 1254 stratified-face master for G8. Warm ochre planes, broken directional beds and cooler fracture pigment follow the N01–N04 studies. The offline preparation registers the entire master at 6.4 m per tile, with 0.085 m nominal relief. Albedo retains the painted pigment. Normal, height and roughness are correlated estimates derived from that painting. Runtime lighting and deposition use the face orientation and the authored contact profile.
