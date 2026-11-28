# Native project status

G8.3 awaits visual evaluation. The [comparison gallery](docs/g8-3/comparison.jpg) shows G8.2 B, overlapping polygon plates, and the complete cap, cavity and bedrock treatment. Inspect the projecting bank ledges, the narrow neck of the stem and the cooler underside of the arch. The final row reverses the light.

From Native, open the arch with `./build/linux-release/foundry --open docs/g6-g7/layouts/02-broad-bridge.json`. **File → Examples → Mixed quarry crossing** opens the mixed scene. Gameplay uses the approved G7 contours.

Linux Debug and Release each passed 11 targeted tests. All 20 industrial captures matched their locked references. The six geological views preserved the authored walking corridor. Mixed-quarry navigation measured 16.22 ms median and 21.61 ms p95 at 1080p on Intel HD 5500, with 36 draws and zero navigation uploads. The higher-resolution bank bake takes a median 67.25 ms on its worker. [Verification and reproduction](docs/G8.3-VERIFICATION.md) · [Raw measurements](docs/g8-3/measurements)
