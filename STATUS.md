# Native project status

G9 is ready for visual evaluation on `feature/g9-automatic-geological-composition`. The gallery follows six levels from the first Surface stroke through the completed landscape. Two further runs compare a reversed drawing order and a second seed. [Comparison gallery](docs/g9/comparison.jpg) · [Verification and measurements](docs/G9-VERIFICATION.md) · [Editable levels](docs/g9/levels)

Open **File → Examples → Geology from Surface strokes**, or run the command below from Native. In an empty level choose **Surface (P)** and **New: geology**. Draw a lower route, then add a ledge. Select either walk and enable **Why?** to inspect its bearing.

```sh
./build/linux-release/foundry --open docs/g9/levels/06-landscape.json
```

Linux Debug and Release each passed 26/26 tests. Across eight layouts the highest p95 for a local geological mesh edit was 0.385 ms. The next decision is whether the silhouette diversity and negative space meet the N01–N04 art direction. The previous industrial checkpoint is [N6.2.3](docs/N6.2.3-VERIFICATION.md).
