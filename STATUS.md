# Native project status

G8.1 is ready for visual evaluation. The [comparison gallery](docs/g8-1/comparison.jpg) pairs G8 and the new plate relief on a broad bank, slender stem and natural arch at two scales. Review the sharpness of the long breaks on the bank and how the stem's vertical beds turn into its crown. The approved gameplay contours, mixed generator ownership and existing soil/tread remain in use.

From Native, run `./build/linux-release/foundry --open docs/g6-g7/layouts/02-broad-bridge.json` to inspect the arch. **File → Examples → Mixed quarry crossing** opens the mixed environment.

Linux Debug and Release each passed eight targeted tests. All 20 industrial image hashes matched. At 1080p the mixed quarry used 36 draws, zero navigation rebuilds or texture uploads and 10.07 / 12.60 ms median / p95 on Intel HD 5500. The verification report records CPU and GPU memory cost, channel checks and up to three changed sky-mask pixels per comparison. [Verification and reproduction](docs/G8.1-VERIFICATION.md) · [Raw measurements](docs/g8-1/measurements)
