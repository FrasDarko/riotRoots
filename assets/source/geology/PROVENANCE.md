# Painterly geological sources

Both original PNGs were generated offline for RIOT ROOTS using OpenAI ImageGen during N7D. They remain at the service's original resolution of 1254 × 1254. Neither the application nor the build calls any image generation service. Source art and native rendering evidence have separate directories.

| Master | Direction | Registered use |
|---|---|---|
| pigment-master.png | Four front-on gouache fields with calm warm sandstone, violet-grey weathering, compacted sienna earth and cool mineral inclusions. Diffuse pigment, restrained fissures and soft brush marks. | The upper-right, lower-left and lower-right quadrants provide weathered-rock, earth and mineral-stone. Each original quadrant is 627 × 627. The alternate upper-left sandstone remains in the master. |
| sandstone-master.png | Dedicated full-bleed honey sandstone. Broad warm cream facets, selective small fissures, occasional grey-blue flecks and visible brushwork. | The entire high-resolution image supplies the main sandstone. |

N01 guided the palette and the size of calm painted areas. N02, N03 and N04 guided evaluation on several formations. H01 guided scale and surface depth. R02 and R08 informed continuity. Neither master contains reference-image pixels, vegetation, a level illustration or an authored collision boundary. Artistic review is pending.

The offline preparation tool crops the registered sources, overlaps opposite edges, moderates saturation and produces a 512 × 512 runtime representation. All maps of each material occupy the same 6.4 × 6.4 m period, with U increasing right and V down. The master image dimensions are recorded here; the existing runtime schema's masterPx field describes the dimensions decoded by the loader. Source and runtime checksums are in SHA256SUMS. [Preparation tool](../../../tools/prepareGeologyMaps.py)
