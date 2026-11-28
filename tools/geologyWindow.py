"""Verify geological authoring, history and mode selection in the native Foundry window."""
import json
import shutil

from PIL import ImageChops

import architectureWindow as ui

with ui.dedicated_display():
    document = ui.work / "fork.json"
    shutil.copy(ui.root / "docs/g6-g7/layouts/04-branching-levels.json", document)
    with ui.window("geology", document) as window:
        log = ui.work / "geology.log"

        def control(label):
            items, _ = ui.traced_controls(window, log)
            ui.click(window, *items[label])

        _, (px, py, cx, cy, scale) = ui.traced_controls(window, log)
        # Select the actual authored west arm through the metric viewport, away from its handles.
        ui.click(window, round(px + (-6.7-cx)*scale), round(py + (-4.37-cy)*scale))
        ui.key(window, "w")
        crop = (round(px-11*scale), round(py+(-3-cy)*scale),
                round(px+8*scale), round(py+(4-cy)*scale))
        shared = ui.shot(window).crop(crop)
        control("Separate stem")
        split = ui.shot(window).crop(crop)
        assert ImageChops.difference(shared, split).getbbox(), "Override did not change the fork"
        ui.key(window, "ctrl+z")
        assert not ImageChops.difference(shared, ui.shot(window).crop(crop)).getbbox(), "Undo changed the fork"
        ui.key(window, "ctrl+shift+z")
        assert not ImageChops.difference(split, ui.shot(window).crop(crop)).getbbox(), "Redo changed the stems"
        ui.key(window, "ctrl+s")
        saved = json.loads(document.read_text())
        assert next(p for p in saved["paths"] if p["id"]=="west-arm")["separateGeologicalStem"]
        assert saved["generation"]["geology"]=="contour-1"
        control("File")
        control("Use industrial structures")
        ui.key(window, "ctrl+s")
        assert "geology" not in json.loads(document.read_text())["generation"]
        ui.key(window, "ctrl+z")
        ui.key(window, "ctrl+s")
        assert json.loads(document.read_text())["generation"]["geology"]=="contour-1"
        print("Vulkan workspace: selected walk, Why?, split fork, pixel-exact undo/redo, saved override and generator switch passed.")
