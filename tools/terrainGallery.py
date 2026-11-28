"""Capture matched terrain comparisons from the release Foundry. Preserve original PNGs and device logs."""
import argparse
import csv
import math
import statistics
import subprocess
from pathlib import Path
from PIL import Image, ImageChops, ImageDraw

root = Path(__file__).resolve().parents[1]
app = root / "build/linux-release/foundry"
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("phase", choices=("n7c",))
args = parser.parse_args()
out = root / "docs" / args.phase
images = out / "images"
images.mkdir(parents=True, exist_ok=True)
log = []
entries = []
overview = (29.6, 5, 74)


def invoke(arguments):
    result = subprocess.run([app, *map(str, arguments)], check=True, capture_output=True, text=True)
    log.append(" ".join(map(str, arguments)) + "\n" + result.stderr.strip())
    assert "GPU: vulkan" in result.stderr, result.stderr


def capture(label, style, focus, *, source="land", seed=37, extra=(), depth="adaptive", study="refined",
            view="clean"):
    target = images / (label + ".png")
    invoke(["--terrain-file", root / "assets/terrain" / (source + ".json"), "--formation", style,
            "--variation", study, "--depth", depth, "--seed", seed, "--view", view, "--focus", *focus,
            *extra, "--capture", target])
    with Image.open(target) as frame:
        assert frame.size == (1200, 720)
    entries.append((label, style, source, seed, focus, view))


def sheet(labels, target):
    board = Image.new("RGB", (960, math.ceil(len(labels) / 2) * 316), "#21272a")
    draw = ImageDraw.Draw(board)
    for index, label in enumerate(labels):
        x, y = index % 2 * 480, index // 2 * 316
        with Image.open(images / (label + ".png")) as frame:
            board.paste(frame.convert("RGB").resize((480, 288), Image.LANCZOS), (x, y))
        draw.text((x+8,y+293),label.replace("-", " "),fill="white")
    board.save(out / target)


def frameRun(label, style, source, focus, extra=()):
    path = out / (label + "-frames.csv")
    invoke(["--terrain-file", root / "assets/terrain" / (source + ".json"), "--formation", style,
            "--focus", *focus, *extra, "--terrain-benchmark", path])
    with path.open() as stream:
        samples = list(csv.DictReader(stream))
    assert len(samples) == 121 and all((r["width"],r["height"]) == ("1920","1080") for r in samples)
    return samples


for name, focus in (("overview",overview), ("crossing",(11,1,24)), ("slope",(8,-.4,9))):
    for mode in ("n7b", "none", "minimal", "moderate", "adaptive"):
        capture(name + "-" + mode,"bridges",focus,study="adaptive" if mode=="n7b" else "refined",
                depth="none" if mode=="n7b" else mode,
                extra=("--no-proxy",) if mode in ("none","n7b") else ())
for label, style, src, seed, focus in (
    ("fork","branched","needles",37,(0,-6,24)), ("cantilever","mixed","needles",7,(-4,-8,17)),
    ("arch","mixed","land",37,(11,5,23)), ("cavern","cavernous","land",7,(12,5,26)),
    ("cliff","compact","rift",37,(13,7,22)), ("shelf","branched","needles",37,(-4.2,-9.5,8)),
    ("chamber-floor","compact","shelter",37,(0,3,13)), ("flat","compact","land",37,(3,0,8)), ("rift","bridges","rift",37,(0,.8,42))):
    capture(label,style,focus,source=src,seed=seed)
    if label in ("fork","cantilever","rift","flat"):
        capture(label+"-diagnostic",style,focus,source=src,seed=seed,view="diagnostic")
capture("neutral-collision","bridges",(0,.8,42),source="rift",view="collision")
# Pixel parity applies to the rock canvas above the original versioned footer.
with Image.open(images / "overview-n7b.png") as new, Image.open(root / "docs/n7b/images/study-adaptive.png") as old:
    crop=(0,0,new.width,new.height-30)
    assert ImageChops.difference(old.convert("RGB").crop(crop),new.convert("RGB").crop(crop)).getbbox() is None
sheet(["overview-n7b","overview-none","crossing-minimal","crossing-adaptive","slope-moderate","slope-adaptive"],
      "comparison.jpg")
rows=[]
for name,style,source,focus in (("bank","compact","land",overview),("junction","branched","needles",(0,-6,24)),
                               ("span","bridges","rift",(0,.8,42))):
    samples=frameRun(name,style,source,focus)
    for field in ("draw_ms","present_ms","total_ms","vertices"):
        values=sorted(float(s[field]) for s in samples[1:])
        rows.append((name,field,len(values),statistics.median(values),values[113],values[118],values[-1]))
with (out/"frame-distributions.csv").open("w") as stream:
    writer=csv.writer(stream,lineterminator="\n")
    writer.writerow(("scene","metric","n","median","p95","p99","max"))
    writer.writerows(rows)
(out / "capture.log").write_text("\n".join(log)+"\n")
(out / "GALLERY.md").write_text("# Native terrain gallery · "+args.phase.upper()+"\n\n"
    "Original 1200 × 720 Foundry captures. Focus lists centre X, centre Y and visible width in metres. "
    "Depth and silhouette comparisons use matching cameras. Blue and rose in diagnostics mark rear relief "
    "and the front edge. Gold marks authored contact, teal marks supports and orange marks reservations "
    "and bearing witnesses. The neutral figure is 1.75 m tall.\n\n![Matched views](comparison.jpg)\n\n"
    "| Capture | Formation | Source | Seed | Focus (m) | View |\n|---|---|---|---:|---|---|\n"
    +"".join(f"| [{label}](images/{label}.png) | {style} | {source} | {seed} | {focus} | {view} |\n"
             for label,style,source,seed,focus,view in entries))
