"""Exercise the native geology inspector in an isolated Foundry window and capture the bearing evidence."""
import time
from PIL import ImageChops
import architectureWindow as ui


def inspect():
    terrain = ui.root / "assets/terrain/needles.json"
    args = ("--terrain-file", terrain, "--variation", "adaptive", "--formation", "compact",
            "--view", "diagnostic", "--focus", "3", "4", "68")
    with ui.window("geology", arguments=args, ready_marker="center=(") as handle:
        ui.move(handle, 910, 620)
        before = ui.shot(handle)
        ui.key(handle, "3")
        time.sleep(.45)
        after = ui.shot(handle)
        # Exclude controls and footer to assert that switching interpretations changed visible geometry.
        area = (80, 170, 1150, 650)
        assert ImageChops.difference(before.crop(area), after.crop(area)).getbbox()
        ui.key(handle, "F1")
        time.sleep(.4)
        why = ui.shot(handle)
        assert ImageChops.difference(after.crop((15, 55, 460, 360)), why.crop((15, 55, 460, 360))).getbbox()
        why.save(ui.out / "inspector.png")
        ui.key(handle, "F1")
        time.sleep(.35)
        closed = ui.shot(handle)
        assert ImageChops.difference(after.crop(area), closed.crop(area)).getbbox() is None

        # The isolated 1200 x 720 Linux window uses 1x display scale. Navigate its actual combo;
        # the opening screenshot shows all four trials and the current selection.
        ui.click(handle, 88, 92)
        time.sleep(.3)
        ui.shot(handle).save(ui.out / "study-selector.png")
        ui.key(handle, "Home")
        ui.key(handle, "Return")
        ui.move(handle, 910, 620)
        time.sleep(.4)
        baseline = ui.shot(handle)
        assert ImageChops.difference(after.crop(area), baseline.crop(area)).getbbox()
        ui.click(handle, 88, 92)
        ui.key(handle, "Home")
        for _ in range(3):
            ui.key(handle, "Down")
        ui.key(handle, "Return")
        ui.move(handle, 910, 620)
        time.sleep(.4)
        assert ImageChops.difference(after.crop(area), ui.shot(handle).crop(area)).getbbox() is None


def painted(study):
    args = ("--terrain", "--variation", study, "--formation", "compact", "--focus", "3", "0", "12")
    area = (605, 360, 1100, 625)

    def waitForCanvas(handle, predicate, name):
        # The SDL event, asynchronous map upload and window presentation each cross a
        # separate boundary. Wait for the requested pixels on two consecutive captures.
        deadline = time.monotonic() + 9
        previous = None
        while time.monotonic() < deadline:
            frame = ui.shot(handle)
            crop = frame.crop(area)
            if predicate(frame, crop) and previous is not None:
                if ImageChops.difference(crop, previous).getbbox() is None:
                    return frame
            previous = crop
            time.sleep(.18)
        frame.save(ui.work / (name + ".png"))
        raise RuntimeError(f"Timed out waiting for {name}. Last window capture in {ui.work}")

    def paintedPixel(frame):
        # A painted crop contains a continuous range of pigments even in the mineral
        # treatment. A pending silhouette or empty cut has only a few flat colours.
        return frame.crop(area).resize((60, 36)).getcolors(96) is None

    with ui.window("painted", arguments=args, ready_marker="center=(") as handle:
        ui.move(handle, 900, 640)
        before = waitForCanvas(handle, lambda frame, crop: paintedPixel(frame), "painted-control")
        before.save(ui.out / "controls.png")
        control = before.crop(area)

        def changed(frame, crop):
            return paintedPixel(frame) and bool(ImageChops.difference(control, crop).getbbox())

        def restored(frame, crop):
            return ImageChops.difference(control, crop).getbbox() is None

        # Apply a section-local palette through the actual controls, then remove it.
        ui.click(handle, 88, 189)
        ui.move(handle, 900, 640)
        waitForCanvas(handle, changed, "mineral").save(ui.out / "local-sample.png")
        ui.click(handle, 220, 189)
        ui.move(handle, 900, 640)
        waitForCanvas(handle, restored, "clear-sample")
        lightRow = 285 if study == "wind" else 253
        ui.click(handle, 150, lightRow)
        ui.move(handle, 900, 640)
        waitForCanvas(handle, changed, "right-light")
        ui.click(handle, 60, lightRow)
        ui.move(handle, 900, 640)
        waitForCanvas(handle, restored, "left-light")
        ui.key(handle, "F1")
        time.sleep(.35)
        ui.shot(handle).save(ui.out / "why.png")
        ui.key(handle, "F1")
        ui.key(handle, "2")
        waitForCanvas(handle, lambda frame, crop: not restored(frame, crop), "bridge")
        ui.key(handle, "1")
        waitForCanvas(handle, restored, "compact")
        if study == "refined":
            return

        # The composition menu keeps the current geometry and metric camera. Home/End
        # exercise its individual choices using the same keyboard navigation as the editor.
        ui.click(handle, 95, 220)
        ui.key(handle, "Home")
        ui.key(handle, "Return")
        ui.move(handle, 900, 640)
        waitForCanvas(handle, changed, "base-stage").save(ui.out / "base-composition.png")
        ui.click(handle, 95, 220)
        ui.key(handle, "End")
        ui.key(handle, "Return")
        ui.move(handle, 900, 640)
        waitForCanvas(handle, restored, "complete-stage")


if __name__ == "__main__":
    with ui.dedicated_display():
        if ui.options.case in ("painted", "wind"):
            painted("wind" if ui.options.case == "wind" else "refined")
        else:
            inspect()
