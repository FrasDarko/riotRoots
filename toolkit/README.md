# Toolkit

What the desktop tools - [Foundry](../foundry/README.md) and [Puppetworks](../puppetworks/README.md) -
share on top of the engine: the Dear ImGui lifetime, a numeric field, a graph editor and a parameter
panel. The engine and the game never use it.

```
toolkit/
  include/toolkit/  public headers, included as "toolkit/<name>.hpp"
  src/              their implementations
  tests/            unit tests of the head-less part (toolkit.*)
```

| Header | Library | What |
| --- | --- | --- |
| `fileDialog.hpp` | `prkos::toolkit` | `PathPicker` opens the system file chooser and returns the selected UTF-8 path on a later frame. |
| `grassPlan.hpp` | `prkos::toolkit` | Shared local plan, stroke editing and exclusion rectangles for Nursery and Foundry. |
| `uiContext.hpp` | `prkos::toolkit` | `UiContext`: Dear ImGui on a window's SDL renderer - context, both SDL backends, the staged font at the window's density, the workspace's style; `UiOptions::keyboardNavigation` |
| `numericInput.hpp` | `prkos::toolkit` | `inputNumber`: a compact drag-and-type number field |
| `graph.hpp` | `prkos::toolkit_core` | a graph as plain data (`Graph`: axes, traces, rules, lanes, handles with drag limits, labels, a live marker), `GraphBuilder` to describe it again each frame in the same storage, and the head-less logic: layout, value/pixel mapping, hit-testing, grid steps, value text, dashes |
| `graphEditor.hpp` | `prkos::toolkit` | `graphEditor`: draws a `Graph` as an ImGui item and reports grabs, drags (in plot units, held to the handle's limits; the axes stay still meanwhile), releases and the hover readout |
| `params.hpp` | `prkos::toolkit_core` | `SliderSpec` and the rules of a tuning slider: stepping, comparing with the default at the shown precision, the value's text; reading tables of sliders over a struct's members (`specOf`, `shownValue`, `setShownValue`, `resetValue`) |
| `paramPanel.hpp` | `prkos::toolkit` | `paramSlider` (a row: changed mark, label with hint, slider with unit, reset arrow), `paramGroup` (a collapsible group over a table of sliders, "· N changed", "Defaults") |

`prkos::toolkit_core` has no SDL and no ImGui, so a tool's head-less, unit-tested core (Puppetworks'
`workbench/`) may describe graphs and slider tables with it. `prkos_toolkit_assets` stages the interface
font and Dear ImGui's licence into the asset folder; both tools depend on it.

The font has the glyphs of Latin-1 and Latin Extended-A and the general punctuation block (· … • – —
×, ° ² ¼); arrows and mathematical signs (≥, ↑) are not in it - write them out.

Usage examples are at the top of every header. Tests: `toolkit.graph-*`, `toolkit.params-*`.
