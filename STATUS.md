# Native project status

N6.2.1 is ready for architectural art review on `feature/n6.2.1-wall-supports-and-skins`. From the native checkout, open the editable wall-mounted platform:

```sh
./build/linux-release/foundry --open assets/examples/n621-wall-platform.json
```

Select the inspection walk and open **Bearing** to compare its automatic wall cantilever with a column or a pinned face. **Why?** explains the structural decision. In **Skins**, set a finish on the document, building, room or individual piece. **File → Examples** includes the same platform in smoked nickel, a floor study and a clerestory. [Manual PNG and skin editing](docs/SKIN-AUTHORING.md)

Review the wall socket, ceiling return, floor contact, window and shared passage at 80 px/m. The gallery also includes five whole-building scenes and both finishes on identical geometry. The next decision is the visual treatment of the industrial rooms. [Comparison gallery](docs/n6-2-1/comparison.jpg) · [Verification and limitations](docs/N6.2.1-VERIFICATION.md)

Linux Debug and Release passed 24/24 tests each. All 27 organic outputs, 60 architectural cases and 20 historical industrial images matched. At 1080p on Intel HD 5500, navigation p95 was 10.13 ms in the hall and 12.37 ms in the quarry switchhouse, with zero navigation rebuilds or uploads. Room finish changes took 0.33 ms p95 and platform support reassessment took 1.22 ms p95.

The natural terrain art remains frozen at its previous unapproved state. [Terrain handover](docs/G8.4-VERIFICATION.md)
