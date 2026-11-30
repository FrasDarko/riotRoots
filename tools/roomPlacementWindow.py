"""Draw two rooms on a surveyed footing and capture the proposed and finished connection."""
import json
import math
import time

import architectureWindow as ui


def demonstrate():
    doc = json.loads((ui.root / "assets/examples/n62-adjacent.json").read_text())
    doc["environment"]["areas"] = []
    level = ui.work / "placement.json"
    level.write_text(json.dumps(doc))
    with ui.window("author", level) as window:
        def controls():
            return ui.traced_controls(window, ui.work / "author.log")

        def press(name):
            entries, _ = controls()
            if name not in entries:
                ui.move(window, 1100, 495)
                for direction in (4, 4, 5, 5, 5, 5, 5):
                    ui.x("click", "--repeat", 2, direction)
                    time.sleep(.15)
                    entries, _ = controls()
                    if name in entries:
                        break
            ui.click(window, *entries[name])

        def pixel(x, y):
            _, (px, py, cx, cy, scale) = controls()
            return round(px + (x - cx) * scale), round(py + (y - cy) * scale)

        def save():
            ui.key(window, "ctrl+s")
            return json.loads(level.read_text())["environment"]["areas"]

        def capture(name):
            time.sleep(.4)
            ui.shot(window).save(ui.out / (name + ".png"))

        ui.move(window, *pixel(0, .45))
        ui.x("click", "--repeat", 4, 4)
        time.sleep(.3)
        ui.key(window, "b")
        ui.drag(window, pixel(-7, -2), pixel(0, 2.9))
        rooms = save()
        assert len(rooms) == 1 and rooms[0]["bounds"]["bottom"] == 2.9
        capture("before")
        first, last = pixel(.13, 2.88), pixel(7.11, -1.93)
        ui.move(window, *first)
        ui.x("mousedown", 1)
        try:
            time.sleep(.15)
            ui.move(window, *last)
            capture("preview")
            controls()
            assert "room-preview Passage to " in (ui.work / "author.log").read_text()
        finally:
            ui.x("mouseup", 1)
        time.sleep(.3)
        rooms = save()
        assert len(rooms) == 2 and rooms[1]["bounds"]["left"] == rooms[0]["bounds"]["right"]
        shared = rooms[1]["bounds"]
        ui.key(window, "v")
        # Move the room off the seam without quantizing its one-metre translation.
        start, end = pixel(4, .45), pixel(5.23, .45)
        ui.x("keydown", "Alt_L")
        try:
            ui.drag(window, start, end)
        finally:
            ui.x("keyup", "Alt_L")
        detached = save()[1]["bounds"]
        assert .98 < detached["left"] < 1.45 and abs(detached["left"] * 2 - round(detached["left"] * 2)) > .1
        ui.key(window, "ctrl+z")
        assert save() == rooms
        ui.drag(window, pixel(shared["right"], .5), pixel(8.13, .5))
        resized = save()
        assert math.isclose(resized[1]["bounds"]["right"], 8) and resized[1]["bounds"]["left"] == shared["left"]
        ui.key(window, "ctrl+z")
        assert save() == rooms
        ui.key(window, "ctrl+shift+z")
        assert save() == resized
        press("Organic contours")
        assert save()[1]["roomEnvelopeV1"]["organicContours"]
        press("Boundary")
        press("Left wall")
        controls()
        state = "room-boundary " + resized[1]["id"] + " left Passage to " + resized[0]["id"]
        assert state in (ui.work / "author.log").read_text()
        ui.move(window, 250, 140)
        capture("after")
        (ui.out / "connected.json").write_bytes(level.read_bytes())


with ui.dedicated_display():
    demonstrate()
