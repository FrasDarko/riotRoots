# Native project status

G8.4 is the stable terrain checkpoint for N6.2 industrial architecture. The [comparison gallery](docs/g8-4/comparison.jpg) pairs G8.3 and G8.4 at 80 px/m with a 1.75 m figure. Inspect the plate size on the bank, the west stem's bearing and the exposed front lip under the proxy. Some long diagonal brush marks remain visible on broad rock.

From Native, run `./build/linux-release/foundry --open docs/g6-g7/layouts/01-slender-platforms.json --focus -10 -2.8 15` for the stem. **File → Examples → Mixed quarry crossing** opens the mixed scene. Authored walks and G7 collision contours remain authoritative.

Linux Debug and Release each passed all 23 tests. All 20 native industrial captures matched their locked baselines. The 1080p mixed-quarry benchmark measured 11.98 ms median and 14.57 ms p95 on Intel HD 5500, with 33–36 draws and zero navigation rebuilds or uploads. Local bank field generation took 79.17 ms median on its worker. [Verification and reproduction](docs/G8.4-VERIFICATION.md) · [Raw measurements](docs/g8-4/measurements)
