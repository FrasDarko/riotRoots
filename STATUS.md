# Native project status

Room placement is ready for interaction review. Open [the two-room industrial scene](docs/room-placement/connected.json), choose **Select** and drag either room or its outer edge. The shared passage is visible during placement and remains inspectable from either room. The next review is snap capture at normal authoring zoom. [Before, preview, after and Linux reproduction](docs/ROOM-PLACEMENT.md)


G9.1 is ready for visual evaluation on `feature/g9-automatic-geological-composition`. Foundry uses the soft terrain relief from `test/stylized-terrain-relief`. The Terrain inspector fits eight geometric preferences for the document, the Surface brush or a selected formation. [32 native comparisons](docs/g9-1/comparison.jpg) · [Editable variations](docs/g9-1/editable-variations.zip) · [G9.1 results and timings](docs/G9.1-VERIFICATION.md)

Open **File → Examples → Geology from Surface strokes**, select a geological walk and open **Inspector → Terrain**. To review how the same strokes behave at low and high settings, open the corresponding JSON files from the editable variations. To start with the five-stroke asymmetric landscape, run this from Native.

```sh
./build/linux-release/foundry --open docs/g9/levels/06-landscape.json
```

Linux Debug and Release each passed 27/27 tests. On the five-stroke landscape, the p95 for validated geometry was 0.963 ms for one selected mass and 3.071 ms for document defaults. The next decision is whether the default proportions, shared bearings and erosion openings meet the N01–N04 direction. [Incremental authoring from empty levels](docs/G9-VERIFICATION.md) · [Industrial checkpoint](docs/N6.2.3-VERIFICATION.md)

Use **Region (B) → Room envelope** to build on or inside natural ground. Draw the floor close to a continuous crest for surface placement. For a buried room, enable **Excavate rock** before drawing, or **Excavate local rock** in the selected room. The cut must preserve authored walks and footing. **File → Examples → Cliff workshop** shows a working chamber.
