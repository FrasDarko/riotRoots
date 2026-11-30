# Native project status

G9.1 is ready for visual evaluation on `feature/g9-automatic-geological-composition`. Foundry uses the soft terrain relief from `test/stylized-terrain-relief`. The Terrain inspector fits eight geometric preferences for the document, the Surface brush or a selected formation. [32 native comparisons](docs/g9-1/comparison.jpg) · [Editable variations](docs/g9-1/editable-variations.zip) · [G9.1 results and timings](docs/G9.1-VERIFICATION.md)

Open **File → Examples → Geology from Surface strokes**, select a geological walk and open **Inspector → Terrain**. To review how the same strokes behave at low and high settings, open the corresponding JSON files from the editable variations. To start with the five-stroke asymmetric landscape, run this from Native.

```sh
./build/linux-release/foundry --open docs/g9/levels/06-landscape.json
```

Linux Debug and Release each passed 27/27 tests. On the five-stroke landscape, the p95 for validated geometry was 0.963 ms for one selected mass and 3.071 ms for document defaults. The next decision is whether the default proportions, shared bearings and erosion openings meet the N01–N04 direction. [Incremental authoring from empty levels](docs/G9-VERIFICATION.md) · [Industrial checkpoint](docs/N6.2.3-VERIFICATION.md)
