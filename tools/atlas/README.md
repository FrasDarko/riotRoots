# ATLAS build monitor and measurements

Run these commands from the repository root. See [ATLAS](../../atlas/README.md) for the UI
and controls. The scripts use Python 3 and its standard library.

## Build monitor

```sh
python3 tools/atlas/monitor.py --port 8792
```

Open the full URL printed at startup in a browser on the same host. Keep its temporary key
private. The fragment is moved into tab storage and sent in the Authorization header.
The default server listens on 127.0.0.1 for 12 hours. Stop it with Ctrl+C. A restart
generates a different key. If a local monitoring process is interrupted, `--resume` prompts
for the previous key without putting it on the command line. Run the build in another terminal.

```sh
python3 tools/atlas/build.py --jobs 4
```

Use `--imgui /path/to/imgui-1.91.9b` for an offline build. The wrapper configures the preset,
builds the game and test executables and runs the ATLAS tests. The page shows stage notes and
recent Ninja and CTest counters from `build/atlas`. A standalone project build updates the
validation stage. The other rows describe development milestones. To publish a short local
milestone or select logs, run for example

```sh
python3 tools/atlas/monitor.py --phase 10 --state running --note "Testing on the iGPU" --track compile tests
```

Run `python3 tools/atlas/test_monitor.py -v` for the in-memory API tests.
Only GET / and authenticated GET /status are served. Raw logs, commands and arbitrary files are
inaccessible. Keep notes free of secrets. Layout adapts to narrow screens. The server checks Host
and Origin and rejects wildcard addresses. Binding a specific private LAN address requires an
explicit local choice and authorization. Everyone with the link on that network could read build
status over unencrypted HTTP. Keep the loopback default for local-only use.

An optional game feed needs all three opt-ins. Configure with `-DPRKOS_ATLAS_BRIDGE=ON`, run
the server with `--runtime` on loopback and launch the game with
`PRKOS_ATLAS_LIVE=1 build/atlas/bin/seed-and-sprocket --atlas panels`. A worker publishes the
latest numerical snapshot to `atlas-captures/live.json` up to five times per second. Old frames
are discarded. The dashboard hides the feed after two seconds without updates. The game opens
no sockets. There is no remote write API.

## Comparable Linux runs

Build from the same revision, with the same compiler, using the release and atlas presets.
The Vulkan SDK headers are optional. If needed, append
`-DATLAS_VULKAN_HEADERS=/path/to/include` to the atlas configuration.

```sh
cmake --preset release -B build/plain -DPRKOS_ATLAS=OFF -DPRKOS_BUILD_PUPPETWORKS=OFF -DPRKOS_BUILD_FOUNDRY=OFF -DPRKOS_BUILD_MICHELSON_MORLEY=OFF -DPRKOS_BUILD_NURSERY=OFF -DBUILD_TESTING=OFF
cmake --build build/plain --target seed-and-sprocket -j4
cmake --preset atlas
cmake --build --preset atlas -j4 --target seed-and-sprocket atlas_timer
export VK_DRIVER_FILES=/usr/share/vulkan/icd.d/radeon_icd.json
python3 tools/atlas/bench.py --timer build/atlas/timer
python3 tools/atlas/bench.py --timer build/atlas/timer --scene buildings --modes panels occlusion-on
python3 tools/atlas/bench.py --timer build/atlas/timer --scene meadow --modes hud panels
python3 tools/atlas/bench.py --timer build/atlas/timer --scene effects --modes auto
```

Choose the installed ICD for your machine. Verify both the SDL device string and the layer's
physical device report. Without compatible headers, omit the timer target and `--timer`.
To use the timer interactively, set `VK_LAYER_PATH="$PWD/build/atlas/timer"` and
`VK_INSTANCE_LAYERS=VK_LAYER_PRKOS_atlas` only on the game process. The layer is specific to
the single SDL graphics queue with 64-bit timestamps on a Vulkan integrated device. It uses
existing command buffers and polls asynchronously. A missing, incomplete or untrusted interval
is unavailable. There is no installation of a global Vulkan layer.

The harness needs GNU time at `/usr/bin/time`. Each mode runs five alternating AB/BA pairs,
with 30 s warm-up and up to 60 s of sampling each. The safety cap is 120,000 probe rows.
Use `--pairs 1 --warmup 1 --seconds 2` for a smoke run. Inspect `duration` and `truncated` in
the summary. `skippedFrames` counts gaps in the probe IDs while waiting for complete terrain.
The interval statistics and missed deadlines refer to consecutive complete pictures. A gap
can span several presentations. The raw CSV, query timestamps and logs remain beside `summary.json`.
Use a new output directory for each run. Keep compilation and other GPU work outside the
measurement window. Record power source, frequency policy and driver alongside the results.

Noise compares two plain launches. Dormant compares the ATLAS executable to plain. Active
panels, HUD and numeric recording compare to dormant. The effects comparison uses the same
seeded scenario in both runs. AUTO enables the frame governor, and its reference disables
quality adjustment. The occlusion comparison reports savings as off minus on. Other pairs
report active minus reference. Compare the median and range of p95 differences against the
noise range. CPU work includes presentation, so GPU time can overlap it. RSS is the whole
process peak. Logical allocation estimates and upload counts cannot establish UMA residency.

## Distribution and longer tests

```sh
cmake --preset shipping -DPRKOS_ATLAS=ON -DCMAKE_EXE_LINKER_FLAGS="-Wl,-Map=$PWD/build/atlas/ship.map"
cmake --build --preset shipping --target seed-and-sprocket -j4
python3 tools/atlas/audit.py
ctest --preset atlas -R '^atlas[.]' -V
timeout --signal=INT 1800s build/atlas/bin/seed-and-sprocket --demo --hidden --size 1920 1080 --atlas panels
```

The shipping command deliberately requests ATLAS to check the exclusion. Build the game alone
so that the last link map belongs to the game. The last command is a separate 30-minute
stability run. Record process memory and device errors during it. A timeout exit of 124 is
expected at the deadline.
