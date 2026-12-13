"""Verify method selection, reversible switching and Why? in an isolated native Foundry window."""
import time

from PIL import ImageChops
import architectureWindow as ui


def settledFrame(window, key):
    ui.key(window, key)
    time.sleep(.45)
    return ui.shot(window)


with ui.dedicated_display():
    study = ui.root / "docs/g1-g2/inputs/tall.json"
    with ui.window("stems", arguments=("--stem-file", study, "--view", "diagnostic", "--no-proxy"),
                   ready_marker="center=(") as window:
        ui.move(window, 950, 600)
        original = settledFrame(window, "1")
        canvas = (460, 190, 1120, 670)
        for key in ("2", "3"):
            current = settledFrame(window, key)
            assert ImageChops.difference(original.crop(canvas), current.crop(canvas)).getbbox()
        restored = settledFrame(window, "1")
        assert not ImageChops.difference(original.crop(canvas), restored.crop(canvas)).getbbox()
        why = settledFrame(window, "F1")
        panel = (15, 40, 440, 330)
        assert ImageChops.difference(restored.crop(panel), why.crop(panel)).getbbox()
        why.save(ui.out / "inspector.png")
