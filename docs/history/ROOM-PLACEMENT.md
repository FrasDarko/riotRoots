# Room placement and connections

The Region tool already supported creating, moving and resizing an envelope in one undo step. The planner already fitted physical walls, selected one owner for a shared partition and checked lateral passage clearance. Foundry now runs that planner on a temporary copy during the drag. The committed scene changes on release.

**Placement.** Room Snap starts enabled. It prefers structural seams, floors, roofs and nearby walking elevations, then uses a 0.5 m grid. Hold **Alt** to bypass it. Capture reach is 12 display-scaled pixels, capped at 0.75 m. Under Select, drag inside a room to move it or drag its edge to resize it. Group translations retain their existing controls.

**Connections.** The cyan guide marks a snapped coordinate. Green endpoints show a passage, and blue endpoints indicate a window. The inspector identifies the selected boundary, its physical role, the peer and measured opening. Automatic settings display **Auto** separately from resolved dimensions. Corners have no common span. Stacked floors stay continuous unless a shaft is requested. Two shipped examples now request their original shafts explicitly. Older user levels that relied on implicit shafts need an explicit **Shaft** setting to reopen them.

**Window demonstration.** On a surveyed footing, the second drag started 0.13 m east of the first room and snapped to its wall. The preview named the passage destination before release. An Alt-drag separated the rooms, and undo restored the seam. Resizing the far edge to 8 m, undoing, redoing and enabling organic contours preserved the 0.18 m partition and its 2.13 m clear opening. A passage closes when rooms separate. Shared walls require compatible supported profiles.

[First room](../../assets/history/room-placement/before.png) · [Passage preview](../../assets/history/room-placement/preview.png) · [Resized organic room](../../assets/history/room-placement/after.png) · [Editable result](../../assets/levels/rooms/connected.json)

Linux Debug and Release each passed all 27 tests. The native window exercise and project format check passed.

From Native, reproduce the window workflow and the targeted Linux tests with these commands.

```sh
cmake --build --preset linux-release
ctest --preset linux-release -R 'room|passage|mixed-environments|local-edits' --output-on-failure
python3 tools/roomPlacementWindow.py build/room-placement --nested
```
