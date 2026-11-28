"""Exercise N6 in a dedicated Foundry window through ordinary SDL pointer and keyboard input.

Run python3 tools/advancedWindow.py OUTPUT --nested. F12 reports visible native widget bounds.
The capture includes only the launched window. Geometry, roles and corrections use the normal UI.
"""
import json
import threading
import time

import architectureWindow as ui


def demonstrate():
    frames = []
    stop = threading.Event()
    log = ui.work / "author.log"
    output = ui.out / "foundry-yard.foundry.json"
    with ui.window("author") as handle:
        def record():
            while not stop.is_set():
                frame = ui.shot(handle).resize((720, 432), ui.Image.LANCZOS)
                frames.append((time.monotonic(), frame))
                stop.wait(.4)

        def controls():
            offset = log.stat().st_size
            ui.require_focus(handle)
            ui.x("keydown", "F12")
            try:
                deadline=time.monotonic()+8
                lines=[]
                # Device initialization, readback and a cold edit may postpone the next SDL frame.
                # Wait for a complete traced frame rather than assuming a fixed wall-clock delay.
                while time.monotonic()<deadline:
                    with log.open() as stream:
                        stream.seek(offset)
                        trace=stream.read()
                    canvas=trace.find("canvas ")
                    if canvas>=0 and trace.find("workspace ",canvas)>=0:
                        lines=trace.splitlines()
                        break
                    time.sleep(.04)
            finally:
                ui.x("keyup", "F12")
            items = {}
            viewport = None
            for line in lines:
                if line.startswith("control "):
                    _, x, y, label = line.split(" ", 3)
                    items[label] = (round(float(x)), round(float(y)))
                elif line.startswith("canvas "):
                    viewport = list(map(float, line.split()[1:]))
            if not viewport:
                raise RuntimeError("No viewport trace in " + str(ui.work))
            return items, viewport

        def press(label=None, predicate=None):
            items, _ = controls()
            match = next((name for name in items if predicate and predicate(name)), label)
            if match not in items and label:
                # Shorter windows may clip lower field actions. Scroll only the inspector, then
                # query visible native items again, just as a user would inspect the extended panel.
                ui.move(handle,1080,460)
                for direction in (4,4,5,5,5,5):
                    ui.x("click","--repeat",2,direction)
                    time.sleep(.16)
                    items,_=controls()
                    if label in items:
                        break
            if match not in items:
                raise RuntimeError(f"Missing control {label}: {list(items)}")
            ui.click(handle, *items[match])
            return match

        def select_property(name, value):
            press(name)
            press(value)

        def key(value):
            ui.key(handle, value)

        def screen(x, y):
            _, (px, py, cx, cy, scale) = controls()
            return round(px + (x-cx)*scale), round(py + (y-cy)*scale)

        def pan_to(x, y):
            for _ in range(8):
                _, (px, py, cx, cy, scale) = controls()
                dx, dy = (cx-x)*scale, (cy-y)*scale
                if abs(dx) < 2 and abs(dy) < 2:
                    return
                ui.move(handle, round(px), round(py))
                ui.x("mousedown", 2)
                time.sleep(.12)
                ui.move(handle, round(px + max(-320,min(320,dx))), round(py + max(-165,min(165,dy))))
                time.sleep(.15)
                ui.x("mouseup", 2)
                time.sleep(.12)
            raise RuntimeError("Could not pan to authored area")

        def line(*points):
            key("p")
            for x, y in points:
                ui.click(handle, *screen(x, y))
            key("Return")

        def mounts(*points):
            key("a")
            for x, y in points:
                ui.click(handle, *screen(x, y))

        def room(a,b,purpose=None):
            key("b")
            ui.drag(handle, screen(*a), screen(*b))
            if purpose:
                select_property("Purpose", purpose)

        def photo(name):
            ui.move(handle, 780, 520)
            time.sleep(.45)
            ui.shot(handle).save(ui.out / (name+".webp"),quality=94)

        writer=threading.Thread(target=record)
        writer.start()
        try:
            # Two endpoints on the same supported connecting route. The east landing is drawn backwards.
            line((-19,0),(-12,0))
            line((19,0),(12,0))
            line((-15,0),(15,0))
            mounts((-13,5),(0,5),(13,5))
            room((-19,-10),(-11,5))
            room((11,-13),(19,5),"Workshop")
            # An independent tall hall contains two levels and a nested functional workshop.
            pan_to(64,-3)
            line((50,0),(63,0),(79,0))
            line((56,-5),(64,-5),(74,-6))
            mounts((53,5),(61,5),(69,5),(77,5))
            room((49,-15),(80,5))
            room((50,-7),(79,2),"Workshop")
            key("v")
            ui.click(handle,*screen(50,0))
            press("Insert midpoint")
            press("Remove vertex")
            ui.click(handle,*screen(51,0))
            ui.x("keydown","ctrl")
            try:
                ui.click(handle,*screen(53,5))
            finally:
                ui.x("keyup","ctrl")
            photo("move-group")
            ui.drag(handle,screen(53,5),screen(54,5))
            key("ctrl+z")
            ui.click(handle,*screen(83,6))
            key("v")
            ui.click(handle,*screen(51,0))
            press("Regenerate structure")
            key("w")
            ui.click(handle,*screen(50,-13))
            # Select by the generator's recorded field keys, rather than a guessed screen-space bay.
            press("Inspect bay")
            press(predicate=lambda label: label.startswith("["))
            press("Override")
            press("glass")
            press("Regenerate opening")
            press("Lock current role")
            photo("locked-field")
            key("s")
            key("ctrl+a")
            ui.x("type","--clearmodifiers","38")
            key("Return")
            ui.save(handle,ui.work/"locked.foundry.json")
            photo("changed-seed")
            # At seed 431 the hall selects another bounding column. The saved key becomes unresolved.
            key("s")
            key("ctrl+a")
            ui.x("type","--clearmodifiers","431")
            key("Return")
            photo("changed-axis")
            key("ctrl+z")
            press("Suppress opening")
            photo("suppressed-opening")
            ui.save(handle,ui.work/"suppressed.foundry.json",True)
            press("Reset to Auto")
            key("ctrl+z")
            key("ctrl+shift+z")
            press("Lock current role")
            offset=log.stat().st_size
            press("Back to region")
            with log.open() as stream:
                stream.seek(offset)
                overlay=[s for s in stream if s.startswith("workspace scene_repaint=1") and "material_draws=0" in s]
            if not overlay:
                raise RuntimeError("Selection unexpectedly submitted another material pass")
            (ui.out/"overlay.log").write_text("".join(overlay))
            select_property("Purpose","Passage")
            ui.save(handle,ui.work/"conflict.foundry.json",True)
            press("Inspect bay")
            field=next(iter(json.loads((ui.work/"locked.foundry.json").read_text())["nativeFieldChoicesV1"]))
            items,_=controls()
            press(field if field in items else next(label for label in items if label.startswith("[")))
            photo("conflict")
            press("Back to region")
            key("ctrl+z")
            key("Delete")
            ui.save(handle,ui.work/"absent.foundry.json",True)
            photo("absent-owner")
            key("ctrl+z")
            key("ctrl+shift+z")
            key("ctrl+z")
            ui.save(handle,output,True)
            ui.click(handle,*screen(83,6))
            key("g")
            photo("gallery-hall")
            key("g")
            key("Home")
            ui.click(handle,860,590)
            key("g")
            photo("yard")
            offset=log.stat().st_size
            key("o")
            ui.x("type","--clearmodifiers",str(output))
            key("Return")
            photo("reopened")
            with log.open() as stream:
                stream.seek(offset)
                workspace=[s for s in stream if s.startswith("workspace ")]
            assert any("prompt=1" in s for s in workspace) and "prompt=0" in workspace[-1]
            revisions={s.split("revision=")[1].split()[0] for s in workspace}
            assert len(revisions)>=2,"Open did not publish a new document revision"
            (ui.out/"reopen.log").write_text(workspace[0]+workspace[-1])
        except Exception:
            ui.shot(handle).save(ui.work/"advanced-failure.png")
            print("Capture diagnostics:",ui.work,flush=True)
            raise
        finally:
            stop.set()
            writer.join()
    for state in ("locked","suppressed","conflict","absent"):
        name=state+".foundry.json"
        (ui.out/name).write_bytes((ui.work/name).read_bytes())
    data=json.loads(output.read_text())
    assert data["generation"]["seed"]==38 and len(data["paths"])==5
    assert len(data["environment"]["areas"])==4 and data["nativeFieldChoicesV1"]
    assert json.loads((ui.out/"suppressed.foundry.json").read_text())["nativeFieldChoicesV1"]=={next(iter(data["nativeFieldChoicesV1"])):{"suppressOpening":True}}
    assert json.loads((ui.out/"absent.foundry.json").read_text())["nativeFieldChoicesV1"]==data["nativeFieldChoicesV1"]
    events=[s for s in log.read_text().splitlines() if s.startswith(("edit=","material=","full_edit=")) or
            (s.startswith("workspace scene_repaint=1") and "material_draws=0" in s)]
    (ui.out/"editing.log").write_text("\n".join(events)+"\n")
    durations=[max(50,round((b[0]-a[0])*1000)) for a,b in zip(frames,frames[1:])]+[800]
    frames[0][1].save(ui.out/"editing.webp",save_all=True,append_images=[f[1] for f in frames[1:]],
                       duration=durations,loop=0,quality=74,method=2)


if __name__=="__main__":
    with ui.dedicated_display():
        demonstrate()
