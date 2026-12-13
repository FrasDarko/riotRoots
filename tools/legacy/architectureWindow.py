"""Verify Phase N5 through the Linux Foundry window. Record only windows launched by this script."""
from contextlib import contextmanager
from pathlib import Path
import argparse
import json
import os
import secrets
import struct
import subprocess
import tempfile
import threading
import time
from PIL import Image

root = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("output", type=Path)
parser.add_argument("mode", nargs="?", choices=("author", "gallery", "all"), default="all")
parser.add_argument("--nested", action="store_true", help="Use a separate local Xwayland display.")
parser.add_argument("--case", help="Capture one gallery scenario.")
options = parser.parse_args()
isolated = options.nested
out = options.output.resolve()
out.mkdir(parents=True, exist_ok=True)
work = Path(tempfile.mkdtemp(prefix="foundry-n5-"))
tool = root / ".local/tools/usr/bin/xdotool"
xenv = dict(os.environ, LD_LIBRARY_PATH=str(root / ".local/tools/usr/lib/x86_64-linux-gnu"))
app = Path(os.environ.get("RIOT_FOUNDRY_BINARY", root / "build/linux-release/foundry"))


def x(*args):
    return subprocess.check_output([tool, *map(str, args)], env=xenv, text=True,
                                  timeout=15, stderr=subprocess.DEVNULL).strip()


@contextmanager
def window(name, document=None, *, arguments=(), ready_marker="workspace "):
    with (work / (name + ".log")).open("w") as log:
        process = subprocess.Popen([app, "--trace", *arguments, *(["--open", document] if document else [])],
                                   stderr=log, env=dict(os.environ, SDL_VIDEO_DRIVER="x11"))
        try:
            handle = x("search", "--sync", "--onlyvisible", "--all", "--pid", process.pid,
                       "--name", "RIOT ROOTS Foundry").splitlines()[-1]
            x('windowfocus' if isolated else 'windowactivate', '--sync', handle)
            # X11 may map the window before the driver finishes compiling its pipelines.
            # Wait for the actual device selection before sending any editor input.
            for _ in range(150):
                startup=(work / (name + ".log")).read_text()
                if "GPU: vulkan" in startup and ready_marker in startup:
                    break
                if process.poll() is not None:
                    raise RuntimeError("Foundry exited during graphics initialization")
                time.sleep(.2)
            else:
                raise RuntimeError("The verification window did not initialize Vulkan")
            time.sleep(.5)
            yield handle
        finally:
            process.terminate()
            try:
                process.wait(timeout=2)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait(timeout=5)


def shot(w):
    raw = subprocess.check_output(["xwd", "-silent", "-nobdrs", "-id", w], timeout=8)
    header = struct.unpack(">25I", raw[:100])
    return Image.frombytes("RGB", (header[4], header[5]), raw[header[0] + 12 * header[19]:],
                           "raw", "BGRX", header[12])


def require_focus(handle):
    if isolated:
        # The host compositor can clear focus while the nested server starts. Restore it only
        # inside our dedicated display and verify the exact child handle before sending input.
        if x("getwindowfocus", "-f") != handle:
            x("windowfocus", "--sync", handle)
        if x("getwindowfocus", "-f") == handle:
            return
    elif x("getactivewindow") == handle:
        return
    raise RuntimeError("The launched Foundry window lost focus")


def traced_controls(handle, log):
    """Return the current visible controls and canvas transform from the verified SDL window."""
    offset = log.stat().st_size
    require_focus(handle)
    x("keydown", "F12")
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
        x("keyup", "F12")
    items = {}
    viewport = None
    for line in lines:
        if line.startswith("control "):
            _, px, py, label = line.split(" ", 3)
            items[label] = (round(float(px)), round(float(py)))
        elif line.startswith("canvas "):
            viewport = list(map(float, line.split()[1:]))
    if not viewport:
        raise RuntimeError("No viewport trace in " + str(work))
    return items, viewport

def move(w, a, b):
    require_focus(w)
    x("mousemove", "--window", w, a, b)


def key(w, k):
    require_focus(w)
    x("key", k)
    time.sleep(.18)


def click(w, a, b):
    move(w, a, b)
    time.sleep(.10)
    x('mousedown', 1)
    time.sleep(.12)
    x('mouseup', 1)
    time.sleep(.25)


def drag(w, a, b):
    move(w, *a)
    x('mousedown', 1)
    try:
        for i in range(1, 8):
            move(w, *(round(p + (q - p) * i / 7) for (p, q) in zip(a, b)))
            time.sleep(.035)
    finally:
        x('mouseup', 1)
    time.sleep(.25)


def save(w, path, as_new=False):
    if as_new:
        key(w, 'shift+F2')
    else:
        click(w, 1105, 22)
    # Wait for the real Save prompt before sending a path. A cold material upload can delay a frame.
    def saving():
        lines = [line for line in (work / 'author.log').read_text().splitlines() if line.startswith('workspace ')]
        return lines and "prompt=2 " in lines[-1]
    for i in range(24):
        if saving():
            break
        if i == 10:
            key(w, 'shift+F2' if as_new else 'F2')
        time.sleep(.12)
    if not saving():
        raise RuntimeError("Save prompt did not open")
    time.sleep(.18)
    if as_new:
        key(w, 'ctrl+a')
    x('type', '--clearmodifiers', '--delay', 4, str(path))
    key(w, 'Return')
    for attempt in range(15):
        if path.exists():
            return
        time.sleep(.1)
    shot(w).save(work/"save-failure.png")
    raise RuntimeError("Save dialog capture: "+str(work/"save-failure.png"))


def original():
    frames = []
    stop = threading.Event()
    file = out / "bearing-yard.foundry.json"
    with window("author") as w:
        def record():
            while not stop.is_set():
                frames.append((time.monotonic(), shot(w).resize((720, 432), Image.LANCZOS)))
                stop.wait(.20)
        writer = threading.Thread(target=record)
        writer.start()
        try:
            click(w, 106, 60)
            for (a, b) in [(189, 389), (305, 383), (401, 366)]:
                click(w, a, b)
            key(w, 'Return')
            for (a, b) in [(255, 323), (343, 309), (389, 309)]:
                click(w, a, b)
            key(w, 'Return')
            key(w, 'a')
            for (a, b) in [(215, 460), (308, 461), (388, 464)]:
                click(w, a, b)
            key(w, 'b')
            drag(w, (173, 227), (414, 466))
            save(w,work/"sloping-hall.foundry.json")
            drag(w, (213, 300), (383, 453))
            key(w, 'v')
            drag(w, (414, 270), (443, 270))
            drag(w, (173, 227), (157, 218))
            key(w, 'ctrl+z')
            key(w, 'ctrl+shift+z')
            save(w,work/"nested-yard.foundry.json",True)
            # A second independent pitched surface and its asymmetric room use fresh metric gestures.
            key(w, 'p')
            for (a, b) in [(608, 382), (662, 370), (712, 373)]:
                click(w, a, b)
            key(w, 'Return')
            key(w, 'a')
            click(w, 644, 449)
            click(w, 694, 452)
            key(w, 'b')
            drag(w, (601, 269), (729, 456))
            key(w, 'v')
            click(w, 809, 517)
            key(w, 'Home')
            save(w,work/"bearing-yard.foundry.json",True)
            for name in ("sloping-hall","nested-yard","bearing-yard"):
                f = name + '.foundry.json'
                (out / f).write_bytes((work / f).read_bytes())
            key(w, 'g')
            move(w, 805, 518)
            time.sleep(.5)
            shot(w).save(out/"original-clean.webp", quality=94)
            key(w, 'g')
            key(w, 'w')
            click(w, 214, 270)
            move(w, 800, 535)
            time.sleep(.4)
            shot(w).save(out/"original-inspection.webp", quality=94)
        finally:
            stop.set()
            writer.join()
        doc = json.loads(file.read_text())
        assert len(doc['paths']) == 3 and len(doc['supportAnchors']) == 5 and (len(doc['environment']['areas']) == 3)
        log = (work / 'author.log').read_text()
        assert all(('edit=' + kind + ' ' in log for kind in ['region', 'draw', 'reshape', 'undo', 'redo']))
        (out / 'workspace-edits.log').write_text('\n'.join((line for line in log.splitlines() if 'edit=' in line)) + '\n')
    durations = [max(50, round(1000 * (b[0] - a[0]))) for (a, b) in zip(frames, frames[1:])] + [800]
    frames[0][1].save(out/"creation.webp",save_all=True,append_images=[p[1] for p in frames[1:]],
                      duration=durations,loop=0,quality=72,method=3)



def gallery_document(name, cases):
    if name == "independent":
        return json.loads((out / "bearing-yard.foundry.json").read_text())
    if name == "shaft":
        doc = json.loads(json.dumps(cases["04-hala-37"]["doc"]))
        doc["environment"]["areas"].append({
            "id": "Vertical route", "purpose": "auto", "openness": "auto", "snap": False,
            "reservationOnly": True, "constraints": ["route", "keep-open"],
            "bounds": {"left": -3, "right": 3, "top": -21, "bottom": 5},
        })
        return doc
    if name in ("unsupported", "unseated"):
        doc = json.loads(json.dumps(cases["01-platforma-37"]["doc"]))
        if name == "unsupported":
            doc["foundationBeds"] = []
        else:
            doc["environment"]["areas"] = [{
                "id": "Upper bay", "purpose": "workshop",
                "bounds": {"left": 22, "right": 32, "top": -12, "bottom": -4},
            }]
        return doc
    return cases[name]["doc"]


def inspection_point(doc, picked=None):
    # Reconstruct the production Fit transform to select the actual requested region,
    # including the intentionally unseated bay far from the centre of the canvas.
    areas = doc.get("environment", {}).get("areas", [])
    points = [point for path in doc["paths"] for point in path["points"]]
    xs = [point["x"] for point in points]
    ys = [point["y"] for point in points]
    for bed in doc.get("foundationBeds", []):
        xs.extend((bed["left"], bed["right"]))
        ys.append(bed["top"])
    for anchor in doc.get("supportAnchors", []):
        xs.append(anchor["x"])
        ys.append(anchor["y"])
    for region in areas:
        bounds = region["bounds"]
        xs.extend((bounds["left"], bounds["right"]))
        ys.extend((bounds["top"], bounds["bottom"]))
    if picked is not None:
        x, y = picked
    elif areas:
        bounds = areas[-1]["bounds"]
        x = bounds["left"] + .30 * (bounds["right"] - bounds["left"])
        y = bounds["top"] + .16 * (bounds["bottom"] - bounds["top"])
    else:
        x, y = points[0]["x"], points[0]["y"]
    ppm = min(913 * .85 / max(2, max(xs) - min(xs)), 598 * .68 / max(2, max(ys) - min(ys)))
    return (round(12 + 913 / 2 + (x - (min(xs) + max(xs)) / 2) * ppm),
            round(81 + 598 / 2 + (y - (min(ys) + max(ys)) / 2) * ppm))


def gallery():
    cases = json.loads((root / "tests/fixtures/architecture.json").read_text())
    names = [name for name in cases if name.endswith("-37")]
    names.extend(("passage", "sky", "shaft", "rear", "connection", "unsupported", "unseated", "independent"))
    if options.case:
        if options.case not in names:
            raise ValueError("Unknown architectural verification case " + options.case)
        names = [options.case]
    for name in names:
        doc = gallery_document(name, cases)
        file = work / (name + ".json")
        file.write_text(json.dumps(doc))
        with window(name, file) as handle:
            key(handle, "g")
            move(handle, 810, 548)
            time.sleep(.4)
            shot(handle).save(out / (name + "-clean.webp"), quality=91)
            key(handle, "g")
            key(handle, "w")
            click(handle, *inspection_point(doc))
            if name == "rear":
                # Both authored footprints are identical. Explicitly inspect the rear space.
                x("keydown", "Shift_L")
                try:
                    click(handle, *inspection_point(doc))
                finally:
                    x("keyup", "Shift_L")
            move(handle, 810, 548)
            time.sleep(.35)
            shot(handle).save(out / (name + "-diagnostic.webp"), quality=91)
            if name == "rear":
                # On equal footprints a drag must retain the explicitly chosen owner. Check this
                # through ordinary Save and Undo against the authored JSON, then restore our test file.
                key(handle, "w")
                areas = doc["environment"]["areas"]
                bounds = areas[-1]["bounds"]
                edge = (bounds["left"], bounds["top"] + .24 * (bounds["bottom"] - bounds["top"]))
                start_x, start_y = inspection_point(doc, edge)
                drag(handle, (start_x, start_y), (start_x - 24, start_y))
                key(handle, "ctrl+s")
                edited = json.loads(file.read_text())["environment"]["areas"]
                assert edited[0]["bounds"] == areas[0]["bounds"], "Front room changed during rear resize"
                assert edited[-1]["bounds"]["left"] < bounds["left"], "Rear room could not be resized"
                key(handle, "ctrl+z")
                key(handle, "ctrl+s")
                restored = json.loads(file.read_text())["environment"]["areas"]
                assert all(a["bounds"] == b["bounds"] for a, b in zip(restored, areas))
                (out / "depth-selection.log").write_text(
                    f"Selected rear owner: {areas[-1]['id']}\n"
                    f"Rear left edge before / after / undo (m): {bounds['left']} / "
                    f"{edited[-1]['bounds']['left']} / {restored[-1]['bounds']['left']}\n"
                    f"Front bounds preserved: {areas[0]['bounds']}\n")
            if name == "07-radionica-37":
                move(handle, 452, 360)
                x("click", "--repeat", 4, 4)
                key(handle, "g")
                time.sleep(.4)
                shot(handle).save(out / "workshop-close.webp", quality=95)
            if name == "connection":
                end = cases[name]["joins"][0]
                move(handle, *inspection_point(doc, (end["x"], end["y"])))
                x("click", "--repeat", 6, 4)
                key(handle, "g")
                time.sleep(.4)
                shot(handle).save(out / "connection-close.webp", quality=95)
        print(name, flush=True)


@contextmanager
def dedicated_display():
    # A separate, authenticated local display keeps test keystrokes and captures on our window.
    if not isolated:
        yield
        return
    display = next(":" + str(n) for n in range(80, 100) if not Path("/tmp/.X11-unix/X" + str(n)).exists())
    auth = work / "xauthority"
    auth.touch(mode=0o600)
    subprocess.run(["xauth", "-f", auth, "add", display, ".", secrets.token_hex(16)], check=True,
                   stdout=subprocess.DEVNULL)
    with (work / "xwayland.log").open("w") as log:
        server = subprocess.Popen(["Xwayland", display, "-auth", auth, "-nolisten", "tcp", "-noreset"],
                                  stderr=log)
        try:
            os.environ.update(DISPLAY=display, XAUTHORITY=str(auth))
            xenv.update(DISPLAY=display, XAUTHORITY=str(auth))
            for attempt in range(70):
                if server.poll() is not None:
                    raise RuntimeError("Isolated display failed. See " + str(work / "xwayland.log"))
                if subprocess.run(["xdpyinfo"], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL).returncode == 0:
                    break
                time.sleep(.1)
            else:
                raise RuntimeError("The isolated display did not become ready")
            yield
        finally:
            server.terminate()
            server.wait(timeout=5)


if __name__ == "__main__":
    with dedicated_display():
        if options.mode in ("all", "author"):
            original()
        if options.mode in ("all", "gallery"):
            gallery()
