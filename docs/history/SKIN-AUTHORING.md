# Architectural skin authoring

Open **File → Examples → Wall-mounted platform**, then the inspector's **Skins** tab. Select the document default, or choose a room and set its building, room or individual element finish. The most specific explicit assignment wins. **Inherit** clears that one assignment. Undo, redo and v3 level saves include these choices.

Rooms sharing physical pieces, passages, shafts or containment form a building. Its earliest authored member supplies the group ID shown in the inspector. Splitting a building or deleting its representative can change the applicable building override. Room and element choices retain their stable owners. An organic assembly carried entirely by rooms with the same finish borrows it. Assemblies spanning different finishes use the document default.

## Edit a finish

The editable masters and metric catalog live in [assets/materials](../../assets/materials). Skin JSON files live in [assets/materials/skins](../../assets/materials/skins). A packaged Foundry reads the materials directory beside its executable. During development, point it at your working copy so **Reload skin assets** reads the files you edit.

```sh
RIOT_MATERIALS_DIR="$PWD/assets/materials" ./build/linux-release/foundry --open assets/examples/n621-wall-platform.json
```

1. Duplicate `foundry-steel.json`. Give it a unique `id` and a display `label`.
2. Edit a role and click **Reload skin assets**. Newly discovered skins appear in the selectors.
3. To replace one texture, copy a PNG under the materials directory and reference its relative path. Keep the registered dimensions for channels inherited from the base material. A new resolution uses a matching `masterPx` pair and maps of that exact size.
4. A missing skin displays Foundry steel. The Skins tab lists invalid files. A failed custom upload uses the registered material. A failed reload of a resident base texture keeps its last usable image. Restore the file and reload again.

This example replaces the wall pigment while retaining the registration of its master.

```json
{
    "version": 1,
    "id": "maintenance-blue",
    "label": "Maintenance blue",
    "roles": {
        "wall": {
            "material": "hall-wall",
            "maps": { "albedo": "maintenance/wall.albedo.png" },
            "masterPx": [700, 1000],
            "scale": [1.25, 1.0],
            "rotationDeg": 0,
            "tint": [0.82, 0.94, 1.02],
            "relief": 1.0,
            "wear": 0.15
        }
    }
}
```

Roles are `structural`, `wall`, `rear`, `floor`, `ceiling`, `edge`, `trim`, `frame`, `glass`, `seam` and `detail`. Use `detail` to replace a registered fixing or spring. Omit `material` to preserve the source material of each batch. A `maps` entry requires a base `material`. Omit a channel to inherit it or set an optional channel to `null` to remove it.

## Registration and channels

World X points right, world Y and image V point down. The catalog records master dimensions in pixels, size in metres, repeat policy, pivot, bolt positions and relief amplitude. Cast steel spans 1.2 × 1.2 m at 1254 × 1254 pixels, the rear wall spans 1.12 × 1.6 m at 700 × 1000 pixels and the rivet spans 0.15 × 0.15 m at 77 × 77 pixels. The GPU builds mip levels from full-resolution PNG masters. [Complete registrations](../../assets/materials/catalog.json)

| Map | Convention |
|---|---|
| `albedo` | sRGB pigment, linear alpha for coverage. |
| `normal` | Linear tangent-space RGB, neutral near (128,128,255). Positive green points up the image. |
| `height` | Linear red channel. Brighter stands higher. Amplitude uses registered metres. |
| `roughness` | Linear red channel. White gives a rough response. |
| `brass-mask` | Linear red channel. White selects the metallic brass response. |
| `transmission` | Linear red channel. White admits more light through registered glass. |

`scale` multiplies the metric repeat length on each local axis (0.1–12). `rotationDeg` turns the sample axes through ±360°. Start with unrotated, unit-scale registration for machined fixtures. `tint` multiplies linear RGB (0–3). `relief` controls normal and height response (0–3). `wear` adjusts roughness and pigment together (0–1). `opacity` controls coverage (0–1). `transmission` adjusts rear-window daylight (0–2). `returnShade` sets the width of rear-wall return shading as a fraction of the sheet (0.02–0.5). `daylightReach` sets the vertical transition across a rear pane (0.1–1). Physical door and slab widths remain room edits.

The library accepts up to 32 skin definitions, 64 KiB per JSON file and 4096 pixels per axis for custom maps. Custom GPU map sets share a 128 MiB budget. Multiple finishes referencing the same channels share a texture set. The two shipped finishes share the existing industrial masters.
