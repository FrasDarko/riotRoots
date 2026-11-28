# Native project status

G8.2 awaits visual evaluation. The [comparison gallery](docs/g8-2/comparison.jpg) shows the G8.1 baseline, the new walking rim and fracture relief, and the final contour and lighting treatment at gameplay scale and in detail. The bottom pairs isolate five-band lighting on the same surfaces. Inspect the capstone thickness on the bank, the tips of the slender stem and the chipped underside of the arch.

From Native, open the arch with `./build/linux-release/foundry --open docs/g6-g7/layouts/02-broad-bridge.json`. **File → Examples → Mixed quarry crossing** opens the mixed scene. The G7 geometry remains authoritative for collision and walking.

Linux Debug and Release each passed 11 targeted tests. All 20 industrial captures matched their baselines. No chips entered the tested walking corridors in the six registered views. Mixed-quarry navigation on Intel HD 5500 at 1080p measured 10.62 ms median and 13.21 ms p95 with 36 draws and zero rebuilds or texture uploads. [Verification and reproduction](docs/G8.2-VERIFICATION.md) · [Raw measurements](docs/g8-2/measurements)
