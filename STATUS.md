# Native project status

N6.2.2 is ready for architectural geometry review on `feature/n6.2.2-organic-architecture`. Compare the four original and cast envelopes with identical skins and untextured physical sections. [Gallery](docs/n6-2-2/comparison.jpg) · [Verification, limits and reproduction](docs/N6.2.2-VERIFICATION.md)

Open **File → Examples → Cast wall landings** or run the study directly.

```sh
./build/linux-release/foundry --open assets/examples/n622-landings.json
```

Select a room and toggle **Organic contours** to compare its physical boundaries. Linux Debug and Release passed 24/24 tests each. The two-storey Vulkan study measured 14.99 ms p95 at 1080p. The next decision is the user's evaluation of the four shapes.

The natural terrain art remains frozen at its previous unapproved state. [Terrain handover](docs/G8.4-VERIFICATION.md)
