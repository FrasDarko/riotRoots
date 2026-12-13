"""Exercise the room tool and boundary lock in the native Foundry window. Pass an output folder and --nested."""
import json
import time
import architectureWindow as ui

appRoot = ui.root
source = appRoot / "assets/examples/yard.json"
report = ui.out / "room-window.txt"


def run(handle):
    log = ui.work / "author.log"

    def controls():
        return ui.traced_controls(handle, log)

    def press(label):
        entries, _ = controls()
        for scroll in (4, 4, 4, 5, 5, 5, 5, 5, 5, 5):
            if label in entries:
                break
            ui.move(handle, 1120, 520)
            ui.x("click", "--repeat", 2, scroll)
            time.sleep(.15)
            entries, _ = controls()
        if label not in entries:
            raise RuntimeError(f"Control {label!r} unavailable in {list(entries)}")
        ui.click(handle, *entries[label])

    ui.key(handle, "b")
    press("Room envelope")
    press("Purpose")
    press("Tower")
    press("Framed infill")
    _, (px, py, cx, cy, zoom) = controls()
    screen = lambda x, y: (round(px + (x-cx)*zoom), round(py + (y-cy)*zoom))
    ui.drag(handle, screen(-5, -.5), screen(5, 5))
    ui.key(handle, "v")
    press("Organic contours")
    press("Boundary")
    press("Roof")
    press("Lock profile")
    ui.key(handle, "ctrl+z")
    ui.key(handle, "ctrl+shift+z")
    saved = ui.work / "locked-room.json"
    ui.save(handle, saved, as_new=True)
    regions = json.loads(saved.read_text())["environment"]["areas"]
    room = next(r for r in regions if r.get("roomEnvelopeV1"))
    if room["purpose"] != "hall":
        raise RuntimeError("Switching from a frame-only purpose did not select a valid physical room")
    roof = room["roomEnvelopeV1"]["boundaries"]["roof"]
    if not room["roomEnvelopeV1"].get("organicContours") or len(roof["lockedProfile"]) < 2 or "lockOrigin" not in roof:
        raise RuntimeError("Saved room lacks the locked profile")
    return saved, room["id"]


with ui.dedicated_display():
    with ui.window("author", source) as handle:
        saved, owner = run(handle)
    with ui.window("reopened", saved) as handle:
        _, (px, py, cx, cy, zoom) = ui.traced_controls(handle, ui.work / "reopened.log")
        ui.click(handle, round(px-cx*zoom), round(py+(1-cy)*zoom))
        ui.key(handle, "w")
        entries, _ = ui.traced_controls(handle, ui.work / "reopened.log")
        if "Boundary" not in entries:
            raise RuntimeError("Reopened room inspector is missing")
    cliff = json.loads((ui.root / "assets/examples/n62-embedded.json").read_text())
    cliff["environment"]["areas"].clear()
    uncut = ui.work / "uncut-cliff.json"
    uncut.write_text(json.dumps(cliff))
    with ui.window("author", uncut) as handle:
        log = ui.work / "author.log"
        ui.key(handle, "b")
        entries, _ = ui.traced_controls(handle, log)
        ui.click(handle, *entries["Excavate rock"])
        _, (px, py, cx, cy, zoom) = ui.traced_controls(handle, log)
        def pixel(x, y):
            return round(px + (x - cx) * zoom), round(py + (y - cy) * zoom)
        ui.drag(handle, pixel(-8, -.65), pixel(.85, 3.7))
        # The Skins tab lists only supported rooms. A saved excavation flag alone cannot prove the cut.
        entries, _ = ui.traced_controls(handle, log)
        ui.click(handle, *entries["Skins"])
        entries, _ = ui.traced_controls(handle, log)
        if "Room finish" not in entries:
            raise RuntimeError("The excavated room did not produce an editable shell")
        chamber = ui.work / "drawn-chamber.json"
        ui.save(handle, chamber, as_new=True)
        areas = json.loads(chamber.read_text())["environment"]["areas"]
        if len(areas) != 1 or not areas[0]["roomEnvelopeV1"]["excavate"]:
            raise RuntimeError("Drawing the chamber did not persist its excavation intent")
report.write_text(f"Native Vulkan Foundry window, authenticated nested X11 display.\n"
                  "Selected the historical Tower purpose, switched to room envelopes and verified Hall on save.\n"
                  f"Created {owner} using B and a rectangular drag on the yard footing.\n"
                  "Enabled Organic contours, locked its generated roof profile, undid and redid the transaction.\n"
                  "Saved to a new v3 file. Verified the persisted samples and original metric lock origin.\n"
                  "Reopened that file, selected the room and enabled Why?.\n"
                  "Drew a chamber inside the cliff using Excavate rock, inspected the supported shell "
                  "and verified the saved excavation intent.\n")
