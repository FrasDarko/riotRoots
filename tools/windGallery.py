"""Capture the wind-erosion review using the native Release inspector and fixed metric cameras."""
import argparse
import csv
import math
import os
from pathlib import Path
import subprocess

from PIL import Image, ImageDraw, ImageFont

root = Path(__file__).resolve().parents[1]
output = root / "docs/n7-revision"
app = Path(os.environ.get("RIOT_FOUNDRY_BINARY", root / "build/linux-release/foundry")).resolve()
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("stage", choices=("geometry", "selected", "depth", "composition", "paint"))
parser.add_argument("--baseline", type=Path, help="Isolated e24c36a Release foundry and sibling assets")
options = parser.parse_args()
stage = options.stage
if stage in ("selected", "depth", "paint") and options.baseline is None:
    parser.error("these comparisons require --baseline /path/to/e24c36a/foundry")
folder = output / stage
folder.mkdir(parents=True, exist_ok=True)
records = []

# The original fixture, two authored stress fixtures and the sheltered floor are shared
# with N7B–D. All comparative exposures use the same seed, viewport and focus width.
scenes = {
    "level": ("land", "mixed", (29.6, 1, 72)),
    "needles": ("needles", "branched", (2, -4, 39)),
    "fork": ("needles", "branched", (0, -6, 23)),
    "span": ("rift", "bridges", (0, 2, 44)),
    "cavern": ("land", "cavernous", (10, 2.5, 19)),
    "cape": ("land", "mixed", (4, .4, 13)),
    "bank": ("land", "compact", (9, 2, 25)),
    "shelf": ("needles", "branched", (-5, -9.3, 12)),
    "cliff": ("rift", "mixed", (17, 3.5, 21)),
    "overlap": ("shelter", "compact", (0, 3, 13)),
}


def capture(label, scene, study="wind", *, seed=37, depth="none", view="clean", args=()):
    source, style, focus = scenes[scene]
    path = folder / (label + ".png")
    binary = options.baseline.resolve() if study in ("baseline", "adaptive", "refined") and options.baseline else app
    command = [binary, "--terrain-file", root / f"assets/terrain/{source}.json", "--formation", style,
               "--variation", study, "--depth", depth, "--seed", str(seed), "--view", view,
               "--focus", *map(str, focus), *args, "--capture", path]
    result = subprocess.run(command, capture_output=True, check=True, text=True)
    assert "GPU: vulkan" in result.stderr
    with Image.open(path) as frame:
        assert frame.size == (1200, 720)
    records.append((label, source, style, study, seed, depth, view, *focus, " ".join(args)))
    return label


def sheet(name, labels, columns=3):
    width, height = 380, 228
    board = Image.new("RGB", (width * columns, (height + 28) * math.ceil(len(labels) / columns)), "#20262a")
    draw = ImageDraw.Draw(board)
    font = ImageFont.truetype(str(app.parent / "assets/Roboto-Medium.ttf"), 14)
    for i, label in enumerate(labels):
        x, y = (i % columns) * width, (i // columns) * (height + 28)
        with Image.open(folder / (label + ".png")) as frame:
            board.paste(frame.convert("RGB").resize((width, height), Image.LANCZOS), (x, y))
        draw.text((x + 9, y + height + 4), label.replace("-", " "), font=font, fill="#e8dfce")
    board.save(folder / (name + ".jpg"), quality=90)


if stage == "geometry":
    studies = (("N7A", "baseline"), ("N7B", "adaptive"), ("N7C", "refined"), ("N7D", "refined"),
               ("A-open", "open"), ("B-scour", "scour"), ("C-network", "network"), ("D-wind", "wind"))
    for scene in ("level", "needles", "span", "cavern"):
        labels = [capture(name + "-" + scene, scene, study, args=("--no-proxy",)) for name, study in studies]
        sheet(scene, labels, 2)
    sheet("formations", [capture("selected-" + s, s, args=("--no-proxy",))
                         for s in ("cliff", "fork", "shelf", "bank", "cape", "overlap")])
elif stage == "selected":
    scenes["extent"] = ("land", "mixed", (29.6, 21, 155))
    sheet("full-extent", [capture(revision + "-whole", "extent", study, args=("--no-proxy",)) for revision, study
                          in (("N7A", "baseline"), ("N7B", "adaptive"), ("N7C-D", "refined"), ("Final", "wind"))], 2)
    sheet("final-geometry", [capture("wind-" + scene, scene, args=("--no-proxy",))
                             for scene in scenes], 2)
elif stage == "depth":
    for scene in ("cape", "shelf", "span", "bank"):
        labels = [capture("previous-" + scene, scene, "refined", depth="adaptive")]
        labels.extend(capture(strength + "-" + scene, scene, depth=strength)
                      for strength in ("minimal", "moderate", "adaptive"))
        sheet(scene, labels, 2)
    sheet("diagnostics", [capture("diagnostic-" + s, s, depth="adaptive", view="diagnostic")
                          for s in ("fork", "shelf", "bank", "span")], 2)
elif stage == "composition":
    for scene in ("cavern", "cape"):
        labels = [capture("silhouette-" + scene, scene, depth="adaptive")]
        labels.extend(capture(mode + "-" + scene, scene, depth="adaptive", view="painted",
                              args=("--composition", mode)) for mode in
                      ("base", "beds", "faces", "edges", "soil", "recess", "complete"))
        sheet(scene, labels, 2)
else:
    for scene in ("level", "fork", "cape"):
        labels = [capture("N7D-" + scene, scene, "refined", depth="adaptive", view="painted"),
                  capture("geometry-" + scene, scene, depth="adaptive")]
        labels.extend(capture(rock + "-" + scene, scene, depth="adaptive", view="painted", args=("--rock", rock))
                      for rock in ("golden", "weathered", "mineral"))
        sheet(scene, labels, 2)
    sheet("landforms", [capture("painted-" + s, s, depth="adaptive", view="painted", seed=seed)
                        for s, seed in (("span", 37), ("bank", 7), ("cavern", 144),
                                        ("cliff", 37), ("shelf", 7), ("overlap", 144))])
    for scene in ("fork", "cavern", "span"):
        capture("neutral-mask-" + scene, scene, depth="adaptive", args=("--no-proxy",))
        capture("gpu-mask-" + scene, scene, depth="adaptive", view="painted", args=("--no-proxy","--channel","silhouette"))
    sheet("lighting", [capture(light + "-face", "cape", depth="adaptive", view="painted", args=("--light", light))
                       for light in ("left", "right", "front")])

with (folder / "cameras.csv").open("w") as stream:
    writer = csv.writer(stream, lineterminator="\n")
    writer.writerow(("capture", "document", "formation", "study", "seed", "depth", "view",
                     "center_x_m", "center_y_m", "width_m", "options"))
    writer.writerows(records)
