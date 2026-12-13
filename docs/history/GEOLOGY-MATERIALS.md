# Natural material catalog

Two original AI-painted masters supply four registered pigment fields. Registration and mip generation happen offline or during device upload. The Foundry and runtime consume local assets. The masters, preparation script, map registration and source checksums are preserved. [Masters and provenance](../../assets/source/geology/PROVENANCE.md) · [Runtime catalog](../../assets/materials/geology.json) · [Original PNG checksums](../../assets/source/geology/SHA256SUMS)

| Slot | Artistic use | Source | Height range |
|---|---|---|---:|
| sandstone | Broad warm beds and the exposed bridge face | Dedicated full-frame sandstone gouache | 0.075 m |
| weathered-rock | Russet and muted violet-grey fractured faces | Upper-right master field | 0.100 m |
| earth | Compacted sienna sediment on locally broad or sheltered walking surfaces | Lower-left field | 0.045 m |
| mineral-stone | Occasional grey-blue inclusions in warm stone | Lower-right field | 0.065 m |

Each 512 × 512 runtime tile covers **6.4 × 6.4 m**. Opposite edges overlap before resampling. Repetition uses linear sampling and trilinear mipmaps. Coordinates are registered in the plane of the face. Rear relief and soil turn at contact, exposing a different cross-section of the material. Stacked bodies, supports and locally replaced sections share the same global phase. The shader bends beds over a repeating 16-tile domain. The larger pattern and pigment mix reduce visible repetition, though a long cliff can still reveal recurring brush marks.

## Numerical maps

The N7 revision stores sRGB pigment and linear roughness in a single RGBA8 sRGB device texture for opaque geology. Normal RGB and height alpha occupy the second, linear RGBA8 texture. N7D used a separate roughness texture. Industrial materials retain their own opacity and mask channels. The normal map stores a unit normal with green up. Offline material registration estimates relief from clay and quartz colour relationships plus local fracture contrast. A periodic blur and central differences relate local slope to the registered height in metres. A separate colour-dependent roughness represents rougher earth and smoother exposed mineral. These are authored response estimates, not scanned geology. The shaders sample the registered maps at a common phase and blend two complete responses in linear light. Inspection modes expose albedo, world normal, height, roughness and the metric grid. [Native channel gallery](../../assets/history/n7d/channels.jpg) · [Single-channel replacement measurements](../../assets/history/n7d/channel-contributions.csv)

## Painter order and treatments

The body supplies exposed rock and backed recesses. Open intervals emit no painted triangles. The rear relief changes surface orientation and ambient response. The front deposit has variable opacity and thickness derived from available soil depth, roof thickness and local slope. It feathers into rock at the outer edge. Soil and contact depth have no collision representation. Vegetation stays independent.

Golden combines pale sandstone with small weathered patches and lighter soil coverage. Weathered uses fractured stone as its main pigment, sandstone inclusions and greater sediment coverage. Mineral uses a sandstone host with a greater share of blue-grey inclusions. Explicit directional light is independent of seed, material, camera and world state. An optional local mineral sample follows its original section ID. [Native comparisons](../../assets/history/n7d/GALLERY.md)

## Wind-carved exposures

The fifth registration, **scoured-face**, supplies broad quiet buff and grey-violet planes with a smaller physical relief range of 0.043 m. Golden uses it as the host of warm sandstone outcrops. Weathered uses the fractured source as host and reveals the pale face in resistant beds. Mineral exposes cool inclusions along selected lips and faces of the scoured host. Earth accumulates independently on sheltered upper benches. The former full-face sandstone looked repetitive on a large unbroken wall. Its brushwork remains useful locally and the four N7D registrations still reproduce the historical study. [New source and registration](../../assets/source/geology/PROVENANCE.md) · [Composition](N7-REVISION-COMPOSITION.md)
