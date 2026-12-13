"""Verify N6.1 using ordinary SDL input and record only the isolated Foundry window."""
import json
import threading
import time
import architectureWindow as ui


def demonstrate():
    frames = []
    stop = threading.Event()
    log = ui.work / "author.log"
    with ui.window("author") as handle:
        def items():
            return ui.traced_controls(handle, log)[0]

        def press(label, offset=0):
            controls = items()
            if label not in controls:
                ui.move(handle, 1100, 500)
                for direction in (4,4,5,5,5,5):
                    ui.x("click", "--repeat", 2, direction)
                    time.sleep(.15)
                    controls = items()
                    if label in controls:
                        break
            if label not in controls:
                raise RuntimeError(f"Cannot see {label}: {list(controls)}")
            x, y = controls[label]
            ui.click(handle, x + offset, y)

        def photo(name):
            ui.move(handle, 790, 570)
            time.sleep(.45)
            ui.shot(handle).save(ui.out / (name + ".webp"), quality=94)

        def world(x, y):
            _, (px, py, cx, cy, scale) = ui.traced_controls(handle, log)
            return round(px + (x-cx)*scale), round(py + (y-cy)*scale)

        def record():
            while not stop.is_set():
                frames.append((time.monotonic(), ui.shot(handle).resize((800,480), ui.Image.LANCZOS)))
                stop.wait(.45)

        thread = threading.Thread(target=record)
        thread.start()
        try:
            press("File")
            press("Examples")
            press("Rounded viaduct")
            photo("rounded-example")
            sx, sy = items()["Rounding (m)"]
            ui.drag(handle, (sx-45,sy), (sx-74,sy))
            ui.save(handle, ui.work / "rounded.json", as_new=True)
            changed = json.loads((ui.work / "rounded.json").read_text())
            assert changed["paths"][0]["rounding"] != 3, changed["paths"]
            ui.key(handle, "ctrl+z")
            ui.save(handle, ui.work / "undo.json", as_new=True)
            assert json.loads((ui.work / "undo.json").read_text())["paths"][0]["rounding"] == 3
            ui.click(handle, *world(15, 7.18))
            assert "Rounding (m)" in items(), "Rounded hit-test missed the visible tread"
            photo("curve-selection")
            ui.key(handle, "ctrl+shift+z")
            press("Region")
            press("Purpose", -18)
            press("Tower")
            photo("tower-tool")
            ui.drag(handle, world(10, 5), world(23, 13))
            photo("tower-region")
            ui.save(handle, ui.work / "tower.json", as_new=True)
            tower = json.loads((ui.work / "tower.json").read_text())
            assert tower["environment"]["areas"][-1]["purpose"] == "tower"
            press("Survey")
            press("Volume", -18)
            choice = next(label for label in items() if label.startswith("1. "))
            press(choice)
            photo("measured-space")
            press("File")
            press("Export spatial survey...")
            ui.key(handle, "ctrl+a")
            export = ui.work / "survey.json"
            ui.x("type", "--clearmodifiers", str(export))
            ui.key(handle, "Return")
            evidence = json.loads(export.read_text())
            assert evidence["regions"] and evidence["mountingSurfaces"]
            press("File")
            press("Examples")
            press("Gallery tower")
            ui.key(handle,"v")
            time.sleep(2.5)
            photo("built-tower")
            press("File")
            press("Export canvas PNG...")
            capture = ui.work / "export.png"
            ui.key(handle, "ctrl+a")
            ui.x("type", "--clearmodifiers", str(capture))
            ui.key(handle, "Return")
            canvas = ui.Image.open(capture)
            assert canvas.width > 600 and canvas.height > 300

            # Exercise the newly accessible editing gestures independently of any generator fixture.
            press("File")
            press("Examples")
            press("Empty bearing yard")
            press("Surface")
            ui.drag(handle, world(-4,1), world(4,1))
            press("Select")
            ui.x("keydown", "Alt_L")
            try:
                ui.click(handle, *world(0,1))
            finally:
                ui.x("keyup","Alt_L")
            press("Place required mount")
            ui.click(handle,*world(0,4))
            authored = ui.work / "authored.json"
            ui.save(handle,authored,as_new=True)
            result = json.loads(authored.read_text())
            assert len(result["paths"]) == 1 and len(result["paths"][0]["points"]) == 3
            assert result["paths"][0]["anchorId"] == result["supportAnchors"][0]["id"]
            ui.key(handle,"ctrl+z")
            restored = ui.work / "before-mount.json"
            ui.save(handle,restored,as_new=True)
            previous = json.loads(restored.read_text())
            assert not previous.get("supportAnchors") and not previous["paths"][0].get("anchorId")

            # Open a surveyed soil ledge through the normal file dialog and follow a real conflict.
            ui.key(handle, "ctrl+o")
            time.sleep(.3)
            ui.key(handle, "ctrl+a")
            ui.x("type", "--clearmodifiers", str(ui.root / "tests/fixtures/levels/survey-yard.json"))
            ui.key(handle, "Return")
            time.sleep(.6)
            press("Survey")
            press("Evidence", -18)
            press("Growth candidates")
            photo("soil-growth")
            press("Evidence", -18)
            press("Reserved and free")
            photo("reservation-conflicts")
            press("Inspect reservation")
            time.sleep(.3)
            controls, (_, _, cx, cy, _) = ui.traced_controls(handle, log)
            assert "Find owner" in controls, controls
            # Both possible owners have the same centre in this fixture.
            assert abs(cx - 1.5) < .02 and min(abs(cy - 2.25), abs(cy - 2.5)) < .02, (cx, cy)
        finally:
            stop.set()
            thread.join()
    durations = [max(50,round((b[0]-a[0])*1000)) for a,b in zip(frames,frames[1:])] + [800]
    frames[0][1].save(ui.out/"parity-demo.webp", save_all=True, append_images=[f[1] for f in frames[1:]],
                      duration=durations, loop=0, quality=74, method=2)
    (ui.out/"interaction.json").write_text(json.dumps({"roundedMetres": changed["paths"][0]["rounding"],
        "undoMetres": 3, "regionPurpose": tower["environment"]["areas"][-1]["purpose"],
        "measuredSpaces": len(evidence["regions"]), "mountingFaces": len(evidence["mountingSurfaces"]),
        "capturedFrames":len(frames), "canvasPngPixels":list(canvas.size), "draggedSurfaces":len(result["paths"]),
        "insertedVertexCount":len(result["paths"][0]["points"]), "pinUndoneTogether":True,
        "conflictOwnerCenterM":[cx, cy]}, indent=2)+"\n")


if __name__ == "__main__":
    with ui.dedicated_display():
        demonstrate()
