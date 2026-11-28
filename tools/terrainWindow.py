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
        ui.key(handle, "End")
        ui.key(handle, "Return")
        ui.move(handle, 910, 620)
        time.sleep(.4)
        assert ImageChops.difference(after.crop(area), ui.shot(handle).crop(area)).getbbox() is None


if __name__ == "__main__":
    with ui.dedicated_display():
        inspect()
