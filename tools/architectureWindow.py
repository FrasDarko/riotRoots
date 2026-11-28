"""Verify Phase N5 through the Linux Foundry window. Record only windows launched by this script."""
from contextlib import contextmanager
from pathlib import Path
import json
import os
import re
import struct
import subprocess
import sys
import tempfile
import threading
import time
from PIL import Image

root = Path(__file__).resolve().parents[1]
out = Path(sys.argv[1]).resolve()
out.mkdir(parents=True, exist_ok=True)
work = Path(tempfile.mkdtemp(prefix="foundry-n5-"))
tool = root / ".local/tools/usr/bin/xdotool"
xenv = dict(os.environ, LD_LIBRARY_PATH=str(root / ".local/tools/usr/lib/x86_64-linux-gnu"))
app = root / "build/linux-release/foundry"


def x(*args):
    return subprocess.check_output([tool, *map(str, args)], env=xenv, text=True,
                                  timeout=15, stderr=subprocess.DEVNULL).strip()


@contextmanager
def window(name, document=None):
    with (work / (name + ".log")).open("w") as log:
        process = subprocess.Popen([app, "--trace", *(["--open", document] if document else [])],
                                   stderr=log, env=dict(os.environ, SDL_VIDEO_DRIVER="x11"))
        try:
            handle = x("search", "--sync", "--onlyvisible", "--all", "--pid", process.pid,
                       "--name", "RIOT ROOTS Foundry").splitlines()[-1]
            x("windowactivate", "--sync", handle)
            time.sleep(.7)
            yield handle
        finally:
            process.terminate()
            try:
                process.wait(timeout=2)
            except subprocess.TimeoutExpired:
                process.kill();process.wait(timeout=5)


def shot(w):
    raw = subprocess.check_output(["xwd", "-silent", "-nobdrs", "-id", w], timeout=8)
    header = struct.unpack(">25I", raw[:100])
    return Image.frombytes("RGB", (header[4], header[5]), raw[header[0] + 12 * header[19]:],
                           "raw", "BGRX", header[12])


def move(w, a, b):
    if x("getactivewindow") != w:
        raise RuntimeError("The launched Foundry window lost focus")
    x("mousemove", "--window", w, a, b)


def key(w, k):
    if x("getactivewindow") != w:
        raise RuntimeError("The launched Foundry window lost focus")
    x("key", k)
    time.sleep(.18)


def click(w, a, b):
    move(w, a, b)
    x("click", 1)
    time.sleep(.17)


def drag(w, a, b):
    move(w, *a)
    x("mousedown", 1)
    try:
        for i in range(1, 8):
            move(w, *(round(p + (q-p)*i/7) for p, q in zip(a, b)))
            time.sleep(.035)
    finally:
        x("mouseup", 1)
    time.sleep(.25)


def save(w, path):
    click(w,1105,22)
    time.sleep(.35)
    x("type", "--clearmodifiers", "--delay", 4, str(path))
    key(w, "Return")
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
            key(w, "p")
            for a,b in [(189,389),(305,383),(401,366)]:
                click(w,a,b)
            key(w,"Return")
            for a,b in [(255,323),(343,309),(389,309)]:
                click(w,a,b)
            key(w,"Return")
            key(w,"a")
            for a,b in [(215,460),(308,461),(388,464)]:
                click(w,a,b)
            key(w,"b")
            drag(w,(173,227),(414,466))
            drag(w,(213,300),(383,453))
            key(w,"v")
            drag(w,(414,270),(443,270))
            drag(w,(173,227),(157,218))
            key(w,"ctrl+z")
            key(w,"ctrl+shift+z")
            # A second independent pitched surface and its asymmetric room use fresh metric gestures.
            key(w,"p")
            for a,b in [(608,382),(662,370),(712,373)]:
                click(w,a,b)
            key(w,"Return")
            key(w,"a");click(w,644,449);click(w,694,452)
            key(w,"b");drag(w,(601,269),(729,456))
            key(w,"v");click(w,809,517);key(w,"Home")
            save(w,file)
            key(w,"g");move(w,805,518);time.sleep(.5)
            shot(w).save(out/"original-clean.webp", quality=94)
            key(w,"g");key(w,"w")
            click(w,214,270);move(w,800,535);time.sleep(.4)
            shot(w).save(out/"original-inspection.webp", quality=94)
        finally:
            stop.set();writer.join()
        doc=json.loads(file.read_text())
        assert len(doc["paths"])==3 and len(doc["supportAnchors"])==5 and len(doc["environment"]["areas"])==3
        log=(work/"author.log").read_text()
        assert all("edit="+kind+" " in log for kind in ["region","draw","reshape","undo","redo"])
        (out/"workspace-edits.log").write_text("\n".join(line for line in log.splitlines() if "edit=" in line)+"\n")
    durations=[max(50,round(1000*(b[0]-a[0]))) for a,b in zip(frames,frames[1:])]+[800]
    frames[0][1].save(out/"creation.webp",save_all=True,append_images=[p[1] for p in frames[1:]],
                      duration=durations,loop=0,quality=72,method=3)


def gallery():
    cases=json.loads((root/"tests/fixtures/architecture.json").read_text())
    originals=[name for name in cases if name.endswith("-37")]
    for name in originals+["passage","sky","rear","unsupported","unseated","independent"]:
        if name=="independent":
            doc=json.loads((out/"bearing-yard.foundry.json").read_text())
        elif name in ("unsupported","unseated"):
            doc=json.loads(json.dumps(cases["01-platforma-37"]["doc"]))
            if name=="unsupported":
                doc["foundationBeds"]=[]
            else:
                doc["environment"]["areas"]=[{"id":"Upper bay","purpose":"workshop","bounds":{"left":22,"right":32,"top":-12,"bottom":-4}}]
        else:
            doc=cases[name]["doc"]
        f=work/(name+".json");f.write_text(json.dumps(doc))
        with window(name,f) as w:
            key(w,"g");move(w,810,548);time.sleep(.4)
            shot(w).save(out/(name+"-clean.webp"),quality=91)
            key(w,"g");key(w,"w");click(w,449,340);move(w,810,548);time.sleep(.35)
            shot(w).save(out/(name+"-diagnostic.webp"),quality=91)
            if name=="07-radionica-37":
                move(w,452,360);x("click","--repeat",4,4);key(w,"g");time.sleep(.4)
                shot(w).save(out/"workshop-close.webp",quality=95)
        print(name,flush=True)

if __name__=="__main__":
    if len(sys.argv)<3 or sys.argv[2]=="author":
        original()
    if len(sys.argv)<3 or sys.argv[2]=="gallery":
        gallery()
