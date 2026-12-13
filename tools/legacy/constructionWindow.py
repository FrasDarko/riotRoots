"""Author the N6.3 quay from an empty native Foundry, then recapture its saved geometry."""
import json
import subprocess
import time

from PIL import Image, ImageDraw, ImageFont
import architectureWindow as ui
from nativeCapture import capture


def demonstrate():
    level = ui.work / "quay.foundry.json"
    frames = []
    with ui.window("author") as window:
        log = ui.work / "author.log"

        def controls():
            return ui.traced_controls(window, log)

        def press(name):
            if name in ("Skins", "Display", "Selection"):
                ui.move(window, 1080, 480)
                ui.x("click", "--repeat", 24, 4)
                time.sleep(.35)
            items, _ = controls()
            def match():
                if name in items and 12 <= items[name][1] <= 650:
                    return name
                return next((label for label in items if label.startswith(name) and 12 <= items[label][1] <= 650), None)
            if not match():
                ui.move(window, 1080, 480)
                for direction in (4, 4, 4, 4, 5, 5, 5, 5, 5, 5, 5, 5):
                    ui.x("click", "--repeat", 2, direction)
                    time.sleep(.35)
                    items, _ = controls()
                    if match():
                        break
            if not match():
                raise RuntimeError(f"Missing {name} in {list(items)}; trace in {ui.work}")
            x, y = items[match()]
            if name in {"Room grid (m)", "Document default", "Room to inspect", "Building finish", "Room finish", "Element", "Element finish"}:
                x -= 65  # The traced ImGui rectangle includes the caption beside the preview.
            ui.click(window, x, y)

        def screen(x, y):
            _, (px, py, cx, cy, scale) = controls()
            return round(px + (x-cx)*scale), round(py + (y-cy)*scale)

        def key(name):
            ui.key(window, name)

        def saved():
            key("ctrl+s")
            return json.loads(level.read_text())

        def rooms():
            return saved()["environment"]["areas"]

        def line(a, b):
            ui.click(window, *screen(*a))
            ui.click(window, *screen(*b))
            key("Return")

        def room(a, b):
            key("b")
            ui.drag(window, screen(*a), screen(*b))

        def photo(label):
            time.sleep(.35)
            frames.append((label, ui.shot(window)))

        ui.save(window, level, as_new=True)
        assert not json.loads(level.read_text())["paths"]

        def grid(value):
            press("Display")
            press("Room grid (m)")
            key("ctrl+a")
            ui.x("type", "--clearmodifiers", value)
            key("Return")
            press("Selection")

        grid("1")
        room((11.3, -2.3), (15.7, 2.7))
        assert rooms()[0]["bounds"] == {"left": 11, "right": 16, "top": -2, "bottom": 3}
        key("ctrl+z")
        grid("0.5")
        key("p")
        items, _ = controls()
        if "New: industry" in items:
            press("New: industry")
        line((-16, 3), (15, 3))
        assert len(saved()["paths"]) == 1
        room((-10, -3), (0, 3))
        first = rooms()[0]
        assert first["bounds"]["left"] == -10
        ui.move(window, *screen(0, 0))
        ui.x("click", "--repeat", 3, 4)
        time.sleep(.30)
        start, end = screen(.1, 3), screen(8.12, -3)
        ui.move(window, *start)
        ui.x("mousedown", 1)
        try:
            time.sleep(.15)
            ui.move(window, *end)
            controls()
            photo("Second room / passage preview")
        finally:
            ui.x("mouseup", 1)
        time.sleep(.35)
        paired = rooms()
        assert len(paired) == 2 and paired[0]["roomEnvelopeV1"].get("passages"), paired
        key("v")
        # Translate the second room, undo and resize its far edge while the seam stays seated.
        ui.drag(window, screen(4, 0), screen(6, 0))
        assert rooms()[1]["bounds"]["left"] > 1
        key("ctrl+z")
        assert rooms() == paired
        ui.drag(window, screen(8, 0), screen(9, 0))
        assert rooms()[1]["bounds"]["right"] == 9
        press("Purpose")
        press("Workshop")
        room((.1, -3), (9, -7.5))
        press("Boundary")
        press("Floor")
        press("Opening")
        press("Shaft")
        assert any(p["side"] == "floor" for r in rooms() for p in r["roomEnvelopeV1"].get("passages", []))
        press("Organic contours")
        press("Boundary")
        press("Right wall")
        press("Next wall profile")
        press("Lock profile")
        time.sleep(.35)
        locked = rooms()[2]["roomEnvelopeV1"]["boundaries"]["right"]
        assert locked.get("lockedProfile") and locked["bowM"] and locked["riseM"], locked
        key("p")
        if "New: geology" in controls()[0]:
            press("New: geology")
        line((-10, -.25), (-5.5, -.25))
        key("v")
        ui.click(window, *screen(-7, -.25))
        press("Support receiver")
        press("Wall: " + paired[0]["id"])
        pinned = saved()
        # Try the other room's wall with the same deck. Restore the original receiver and
        # placement before drawing the permanent east platform.
        press("Support receiver")
        press("Automatic")
        ui.drag(window, screen(-7, -.25), screen(7.5, -.25))
        press("Support receiver")
        press("Wall: " + paired[1]["id"])
        moved = saved()
        assert moved["paths"][1]["anchorId"] != pinned["paths"][1]["anchorId"]
        survey = json.loads(subprocess.check_output(
            [ui.app.parent / "spatial_probe", "--report", level], text=True))
        assert not survey["unsupported"] and not survey["conflicts"]
        for _ in range(3):
            key("ctrl+z")
        assert saved() == pinned
        key("p")
        line((4.75, -.25), (9, -.25))
        key("v")
        ui.click(window, *screen(-7, -.25))
        press("Regenerate structure")
        state = saved()
        assert any("anchorId" in p for p in state["paths"]), state["paths"]
        assert rooms()[2]["roomEnvelopeV1"]["boundaries"]["right"] == locked
        key("w")
        ui.move(window, 280, 160)
        photo("Hall platform / pinned wall receiver")
        press("Skins")
        press("Document default")
        press("Foundry steel")
        press("Room to inspect")
        press(paired[1]["id"])
        press("Building finish")
        press("Foundry steel")
        press("Room finish")
        press("Smoked nickel")
        press("Element")
        press("rear (")
        press("Element finish")
        press("Foundry steel")
        doc = saved()
        assert {k:v for k,v in doc.items() if k != "architecturalSkinsV1"} == state
        assert doc["architecturalSkinsV1"] and len(doc["paths"]) == 3
        level_out = ui.out / level.name
        level_out.write_bytes(level.read_bytes())

    with ui.window("reopened", level_out) as window:
        # Undo a new edit after reload through normal keyboard input.
        ui.key(window, "s")
        ui.key(window, "ctrl+a")
        ui.x("type", "--clearmodifiers", "113")
        ui.key(window, "Return")
        ui.key(window, "ctrl+s")
        assert json.loads(level_out.read_text())["generation"]["seed"] == 113
        ui.key(window, "ctrl+z")
        ui.key(window, "ctrl+s")
        assert json.loads(level_out.read_text()) == doc

    for label, x, y, mode in [
            ("Hall / cast platform and geological footing", -6, .2, "clean"),
            ("Workshop and upper storey / inherited and local finishes", 5, -2.7, "clean"),
            ("Passage and shaft / physical sections", 4, -1.6, "collision"),
            ("Hall / receiver and walking surfaces", -6, .2, "diagnostic")]:
        png = ui.work / (mode + str(x) + ".png")
        capture(ui.app, ["--open", level_out, "--trace", "--view", mode, "--focus", str(x), str(y), "15"], png, png.with_suffix(".log"))
        frames.append((label, Image.open(png).convert("RGB")))
    width, height = frames[0][1].size
    sheet = Image.new("RGB", (2*width, 3*(height+42)), "#182128")
    pen = ImageDraw.Draw(sheet)
    font = ImageFont.truetype(str(ui.app.parent / "assets/Roboto-Medium.ttf"), 22)
    for index, (label, frame) in enumerate(frames):
        x, y = (index%2)*width, (index//2)*(height+42)
        pen.text((x+15, y+7), label, font=font, fill="#e1dfd4")
        sheet.paste(frame, (x, y+42))
    sheet.save(ui.out / "comparison.webp", quality=94, method=5)


with ui.dedicated_display():
    demonstrate()
