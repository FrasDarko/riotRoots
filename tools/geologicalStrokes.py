"""Draw G9 evaluation layouts in an empty native Foundry window. Pass an output directory and --nested."""
import json
import shutil

import architectureWindow as ui

# Only pointer positions in world metres. No generated parts, contacts or cut orders enter these layouts.
ground = [(-15, 4), (-8, 3), (-2, 4), (5, 3), (15, 4)]
landscapes = {
    "01-bank": [[(-15, 3), (-10, 2), (-5, 3)], [(-5, 3), (1, 2), (6, 3)],
                [(6, 3), (10, 1), (15, 2)]],
    "02-platforms": [ground, [(-11, -3), (-8, -4), (-5, -3)], [(0, -2), (4, -2)], [(8, 0), (14, -1)]],
    "03-branches": [ground, [(-9, -2), (-3, -2)], [(-1, -3), (5, -2)], [(2, -7), (8, -7)]],
    "04-bridge": [ground, [(-12, -1), (-7, -3), (2, -3), (11, -1)], [(-4, -7), (1, -6)]],
    "05-ravine": [[(-15, 2), (-10, 1), (-6, 4)], [(4, 4), (9, 3), (15, 2)],
                  [(-13, -3), (-8, -4), (-3, -3)], [(2, -2), (7, -2)]],
    "06-landscape": [[(-15, 4), (-9, 3), (-3, 6), (3, 3), (8, 5), (15, 3)],
                     [(-13, -1), (-9, -3), (-4, -2), (0, -3), (6, -2), (12, 0)],
                     [(-12, -6), (-8, -7)], [(-6, -7), (-2, -6)], [(7, -6), (14, -6)]],
}

def draw(name, strokes, seed=37):
    folder = ui.out / name
    folder.mkdir(exist_ok=True)
    with ui.window("author") as window:
        ui.key(window, "n")
        ui.key(window, "p")
        log = ui.work / "author.log"
        controls, transform = ui.traced_controls(window, log)
        if "New: industry" in controls:
            ui.click(window, *controls["New: industry"])
        if seed != 37:
            ui.key(window, "s")
            ui.key(window, "ctrl+a")
            ui.x("type", "--clearmodifiers", str(seed))
            ui.key(window, "Return")
        controls, transform = ui.traced_controls(window, log)
        if "New: geology" not in controls:
            raise RuntimeError(f"Geology brush unavailable in {controls}")
        px, py, cx, cy, scale = transform
        while scale > 23:
            ui.move(window, round(px), round(py))
            ui.x("click", 5)
            _, (px, py, cx, cy, scale) = ui.traced_controls(window, log)
        for stage, points in enumerate(strokes, 1):
            for x, y in points:
                ui.click(window, round(px + (x-cx)*scale), round(py + (y-cy)*scale))
            ui.key(window, "Return")
            # The scratch path is unique to this run so the editor never has to
            # replace an earlier save or accept a stale file after a missed click.
            path = ui.work / f"{name}-{stage}.json"
            ui.save(window, path, as_new=True)
            data = json.loads(path.read_text())
            if (len(data["paths"]) != stage or data["generation"]["seed"] != seed
                    or data["generation"].get("geologicalComposition") != 2
                    or any(p.get("surfaceGenerator") != "geological" for p in data["paths"])):
                raise RuntimeError(f"{name} stroke {stage} did not commit: {path}")
            shutil.copyfile(path, folder / f"{stage}.json")
            ui.shot(window).save(folder / f"{stage}-workspace.png")
        shutil.copyfile(path, folder / "finished.json")
        if name == "03-branches":
            ui.key(window, "ctrl+z")
            undo = ui.work / "undo.json"
            ui.save(window, undo, as_new=True)
            assert json.loads(undo.read_text())["paths"] == data["paths"][:-1]
            shutil.copyfile(undo, folder / undo.name)
            ui.key(window, "ctrl+shift+z")
            redo = ui.work / "redo.json"
            ui.save(window, redo, as_new=True)
            assert json.loads(redo.read_text()) == data
            shutil.copyfile(redo, folder / redo.name)
        print(f"{name}: {len(strokes)} Surface strokes, seed {seed}", flush=True)
    draw_times = [line for line in log.read_text().splitlines()
                  if line.startswith(("edit=draw ", "full_edit=draw "))]
    (folder / "draw-timings.txt").write_text("\n".join(draw_times) + "\n")

if __name__ == "__main__":
    with ui.dedicated_display():
        for label, strokes in landscapes.items():
            if ui.options.case in (None, label):
                draw(label, strokes)
        if ui.options.case in (None, "repeats"):
            draw("03-reverse", list(reversed(landscapes["03-branches"])))
            draw("06-seed", landscapes["06-landscape"], 83)
