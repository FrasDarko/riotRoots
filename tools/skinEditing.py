"""Exercise the native skin inspector, scoped assignments, reload and history on a private display."""
import json
import architectureWindow as ui

source = ui.root / "assets/examples/n621-wall-platform.json"
with ui.dedicated_display():
    with ui.window("author", source) as handle:
        log = ui.work / "author.log"
        def press(label):
            controls, _ = ui.traced_controls(handle, log)
            if label not in controls:
                raise RuntimeError(f"Missing control {label!r}: {list(controls)}")
            x, y = controls[label]
            # ImGui includes the caption in the traced width. Aim inside the actual preview field.
            if label in {"Document default", "Room to inspect", "Building finish", "Room finish",
                         "Element", "Element finish"}:
                x -= 65
            ui.click(handle, x, y)

        press("Skins")
        press("Document default")
        press("Smoked nickel")
        press("Room to inspect")
        press("pump-workshop")
        press("Building finish")
        press("Foundry steel")
        press("Room finish")
        press("Smoked nickel")
        press("Element")
        controls, _ = ui.traced_controls(handle, log)
        element = next(name for name in controls if name.startswith("rear ("))
        ui.click(handle, *controls[element])
        press("Element finish")
        press("Foundry steel")
        ui.key(handle, "ctrl+z")
        ui.key(handle, "ctrl+shift+z")
        press("Reload skin assets")
        saved = ui.work / "skin-history.json"
        ui.save(handle, saved, as_new=True)
        assignments = json.loads(saved.read_text())["architecturalSkinsV1"]
        assert assignments["default"] == "smoked-nickel"
        assert assignments["buildings"]["pump-workshop"] == "foundry-steel"
        assert assignments["rooms"]["pump-workshop"] == "smoked-nickel"
        assert list(assignments["elements"].values()) == ["foundry-steel"]
    with ui.window("reopen", saved) as handle:
        ui.traced_controls(handle, ui.work / "reopen.log")
    (ui.out / "skin-window.txt").write_text(
        "Native Vulkan window on a dedicated authenticated display. Selected document, building, room "
        "and rear-element finishes. Undid and redid the last assignment, reloaded assets, saved, "
        "verified all four serialized owners and reopened the level.\n")
