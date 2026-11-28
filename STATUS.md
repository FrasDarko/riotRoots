# Native project status

Revised G8.1 is ready for visual evaluation. The [comparison gallery](docs/g8-1/comparison.jpg) pairs the original G8 bank, stem and arch with their SDF-guided Voronoi relief at gameplay and close-up scales. Review fracture width on the bank, vertical flow through the stem and relief around the arch against N01–N04.

From Native, run `./build/linux-release/foundry --open docs/g6-g7/layouts/02-broad-bridge.json` to inspect the arch. **File → Examples → Mixed quarry crossing** opens the mixed environment.

Linux Debug and Release each passed all 11 targeted tests. Six sky masks and 20 industrial pixel hashes matched their baselines. On Intel HD 5500 at 1080p, mixed-quarry navigation measured 12.24 ms median and 15.59 ms p95 with 36 draws and zero rebuilds or texture uploads. First-time field generation runs on the material worker in Foundry. [Verification and reproduction](docs/G8.1-VERIFICATION.md) · [Raw measurements](docs/g8-1/measurements)
