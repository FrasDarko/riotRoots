# G8 mixed environments and painterly terrain

[Comparison gallery](../../assets/history/g8/comparison.jpg) · [Six full-resolution Foundry captures](../../assets/history/g8/native) · [Raw measurements](../../assets/history/g8/measurements)

**Try it.** Open **File → Examples → Mixed quarry crossing**. With the Surface tool active, the **New** button changes the generator for the next walk. Select an existing walk, or Ctrl+click several, then choose **Industrial** or **Geological** under **Surface generator**. **Why?** identifies the accepted supports or the reason for a draft. **Display → Human scale (1.75 m)** places a figure at contact.

**Ownership and compatibility.** A v3 path can carry `surfaceGenerator` with value `industrial` or `geological`. Omission inherits the historical document default, including `contour-1`. One transaction can reassign a group while retaining its points, IDs, local settings and foreign properties. Changing the drawing tool affects future strokes. Meshes, paint bands and derived sockets are rebuilt from authored data on load.

**Support and space.** The G7 planner still owns rock contours. Only published rock offers industrial seats, sampled on the actual rounded upper face within reach of industrial paths or rooms. Castings keep their original load graph. Obstructed columns can try another local bearing. A failed route remains editable. Neighbouring rock identity and local clearance participate in invalidation. The shared spatial survey sweeps the upper and lower boundaries of each occupied rock interval, including pierced formations. A sloping or narrow ledge may offer insufficient clearance for the flared industrial foot.

**Art and depth.** The first three studies exposed weak separation between the arch roof and the opening, along with stretched strata on broad banks. The final pass splits a recessed rim from the existing mass, reduces paint distortion and interrupts the dipping beds at cross joints. An independent ImageGen painting supplies pale fracture planes. Weathered pigment and locally retained earth supply the darker faces and deposits. Height, normal and roughness are registered estimates derived from the paintings. Soil retention varies with slope and location. Tread thickness tapers at tips and near protected air. Each bank and stem retains the G7 silhouette beneath its walking band. The six native figures measure within two pixels of their projected 1.75 m height. The broad bank has smoother breaks than N01; the relative scale of its plates and soil lip is a visual review item. [Source art and preparation](../../assets/source/geology/PROVENANCE.md) · [Measured contacts](../../assets/history/g8/measurements/proxies.csv)

**Regression evidence.** The mixed fixture checks a physically seated deck, an obstructed neighbour, grouped reassignment, undo/redo, JSON reload, local mesh identity, exact walking heights and occupied contour area. An isolated Vulkan window exercised the normal inspector, saved the type assignment and restored the previous file through undo. All 20 historical industrial GPU images matched their reference hashes. [Workspace result](../../assets/history/g8/measurements/workspace.txt) · [Industrial fingerprints](../../assets/history/g8/measurements/industrial.csv)

**Frame cost.** At 1920 × 1080 on Intel HD 5500, 291 navigation frames in the mixed quarry measured 13.80 ms median, 16.43 ms p95 and 17.99 ms p99. They used 36 draws and zero mesh builds or texture uploads. Median CPU draw time was 0.69 ms. The present call took 12.94 ms median; five explicitly synchronized frames waited 20.95 ms median for outstanding GPU work. These timings include queue behaviour. Three deck edits took 3.68–8.50 ms and rebuilt one casting each. Resident map allocation was 47.82 MiB. Cold mixed capture spent 639 ms decoding maps on the worker and 73 ms on upload. First material publication and presentation dominate different stages. Optimized and source draw orders produced identical pixels. [300 raw frames](../../assets/history/g8/measurements/pacing.csv) · [Distributions](../../assets/history/g8/measurements/pacing-summary.csv) · [Cold captures](../../assets/history/g8/measurements/native-draws.csv) · [Geology trials](../../assets/history/g8/measurements/generation.csv) · [Spatial survey](../../assets/history/g8/measurements/spatial.csv)

**Linux checkpoint.** Both warnings-as-errors builds and formatting checks passed. Debug passed 23/23 tests in 210.59 s. Release passed all 23 tests across two invocations; the process was interrupted after test 21 and CTest resumed the final two from its checkpoint. [Debug](../../assets/history/g8/measurements/linux-debug.txt) · [Release](../../assets/history/g8/measurements/linux-release.txt)

**Reproduce** from the Native checkout, using the release executable and a local Vulkan display for graphics runs.

```sh
./build/linux-release/foundry --open docs/g8/layouts/05-quarry-crossing.json
python3 tools/stemGallery.py mixed
python3 tools/geologyWindow.py build/geology-window --nested
./build/linux-release/window_pacing /tmp/g8-frames.csv 300 docs/g8/layouts/05-quarry-crossing.json
python3 tools/stemMeasurements.py mixed /tmp/g8-frames.csv --output /tmp/g8-measurements
ctest --test-dir build/linux-debug --output-on-failure
ctest --test-dir build/linux-release --output-on-failure
```
