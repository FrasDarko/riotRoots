"""Exercise the Terrain inspector using a private Foundry window. Pass an output folder and --nested."""

import json
import shutil
import subprocess
import sys
import time

from PIL import ImageChops

import architectureWindow as ui


def inspect_window():
    source = ui.root / "docs/g9/levels/03-branches.json"
    level = ui.work / "morphology.json"
    shutil.copyfile(source, level)
    log = ui.work / "author.log"

    with ui.window("author", level) as window:
        screen_w, screen_h = map(int, ui.x("getdisplaygeometry").split())
        width, height = min(1350, screen_w), min(960, screen_h)
        ui.x("windowsize", "--sync", window, width, height)

        def controls():
            return ui.traced_controls(window, log)

        def at(label):
            items, _ = controls()
            if label not in items:
                # The native window may clip the bottom of the inspector on shorter displays.
                ui.move(window, width - 100, height // 2)
                for wheel in (4, 4, 5, 5, 5, 5, 5):
                    ui.x("click", "--repeat", 2, wheel)
                    time.sleep(.15)
                    items, _ = controls()
                    if label in items:
                        break
            if label not in items:
                raise RuntimeError(f"Missing {label} among {list(items)}")
            return items[label]

        def press(label):
            ui.click(window, *at(label))

        def save():
            ui.key(window, "ctrl+s")
            return json.loads(level.read_text())

        press("Terrain")
        press("Document")
        # Keep the mouse down until the canvas changes. Crop out controls, tooltips and cursor.
        x, y = at("Massiveness")
        crop = (20, 160, width // 2, height - 65)
        before = ui.shot(window).crop(crop)
        ui.move(window, x - 64, y)
        ui.x("mousedown", 1)
        try:
            ui.move(window, x - 16, y)
            deadline = time.monotonic() + 5
            while time.monotonic() < deadline:
                time.sleep(.10)
                held = ui.shot(window).crop(crop)
                if ImageChops.difference(before, held).getbbox():
                    break
            else:
                raise RuntimeError("Terrain preview did not appear while the slider was held")
        finally:
            ui.x("mouseup", 1)
        time.sleep(.25)
        document = save()
        mass = document["generation"]["terrainMorphology"]["massiveness"]
        assert mass != .5 and document["paths"] == json.loads(source.read_text())["paths"]
        ui.key(window, "ctrl+z")
        assert "terrainMorphology" not in save()["generation"]
        ui.key(window, "ctrl+shift+z")
        assert save() == document

        press("Surface brush")
        press("Randomize morphology")
        assert "surfaceBrushMorphology" in save()["generation"]
        press("Auto")
        assert "surfaceBrushMorphology" not in save()["generation"]

        _, (px, py, cx, cy, scale) = controls()
        ui.click(window, round(px + (-6 - cx) * scale), round(py + (-2 - cy) * scale))
        press("Terrain")
        press("Selected formation")
        press("Lock selected formation")
        assert any(w.get("formationLocked") for w in save()["paths"])
        press("Lock selected formation")
        press("Next interpretation")
        assert any(w.get("terrainMorphology", {}).get("interpretation") for w in save()["paths"])
        press("Previous interpretation")
        assert all(w.get("terrainMorphology", {}).get("interpretation", 0) == 0 for w in save()["paths"])
        press("Reset to defaults")
        preferences = next(w["terrainMorphology"] for w in save()["paths"] if "terrainMorphology" in w)
        press("Regenerate")
        regenerated = next(w["terrainMorphology"] for w in save()["paths"] if "terrainMorphology" in w)
        assert regenerated.pop("interpretation") != preferences.pop("interpretation", 0)
        assert regenerated == preferences
        ui.move(window, width // 2, 100)
        time.sleep(.35)
        ui.shot(window).save(ui.out / "inspector.png")
        times = [line for line in log.read_text().splitlines() if "edit=terrain-morphology " in line]
        (ui.out / "inspector-timings.txt").write_text("\n".join(times) + "\n")
        print("Passed live slider preview, save, undo/redo, three scopes, inheritance, lock and seed controls.")


if __name__ == "__main__":
    with ui.dedicated_display():
        if ui.options.case == "gallery":
            subprocess.run([sys.executable, str(ui.root / "tools/morphologyGallery.py"), "render"], check=True)
        else:
            inspect_window()
