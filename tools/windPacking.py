"""Compare geological texture packing on the same camera, material controls and Vulkan device."""
import argparse
import csv
import gzip
import statistics
import subprocess
import tempfile
from pathlib import Path

from PIL import Image, ImageChops

root = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("original", type=Path, help="Foundry with separate geological roughness textures")
parser.add_argument("packed", type=Path, help="Foundry with roughness in the linear alpha channel")
parser.add_argument("output", type=Path)
args = parser.parse_args()
args.output.mkdir(exist_ok=True, parents=True)
runs = (("separate", args.original), ("packed", args.packed),
        ("packed", args.packed), ("separate", args.original))
report = []
pixels = []
with tempfile.TemporaryDirectory(prefix="riot-packing-") as directory:
    temp = Path(directory)
    for scene, source, formation, focus in (("face", "land", "compact", (3, 0, 8)),
                                          ("level", "land", "mixed", (29.6, 5, 74))):
        options = ["--terrain-file", root / f"assets/terrain/{source}.json", "--formation", formation,
                   "--variation", "wind", "--focus", *map(str, focus)]
        for mode in ("lit", "roughness", "albedo", "normal", "height"):
            for label, binary in runs[:2]:
                subprocess.run([binary, *options, "--channel", mode, "--capture", temp / (label + ".png")],
                               check=True, capture_output=True)
            with Image.open(temp / "separate.png") as a, Image.open(temp / "packed.png") as b:
                diff = ImageChops.difference(a.convert("RGBA"), b.convert("RGBA"))
                maximum = max(hi for _, hi in diff.getextrema())
                changed = sum(any(pixel) for pixel in diff.getdata())
                pixels.append((scene, mode, changed, maximum))
                if changed:
                    raise RuntimeError(f"Packing changed {changed} pixels in {scene}/{mode} by up to {maximum} levels")
        for i, (label, binary) in enumerate(runs):
            raw = temp / "frames.csv"
            subprocess.run([binary, *options, "--terrain-benchmark", raw], check=True, capture_output=True)
            (args.output / f"{scene}-{i}-{label}.csv.gz").write_bytes(gzip.compress(raw.read_bytes(), mtime=0))
            with raw.open() as stream:
                warm = [r for r in csv.DictReader(stream) if r["operation"] == "navigate"
                        and r["pending"] == "0" and r["builds"] == "0"]
            report.append((scene, i, label, len(warm),
                           *(statistics.median(float(r[k]) for r in warm) for k in
                             ("total_ms", "fence_ms", "encode_ms", "texture_bytes", "draws", "vertices"))))

for name, columns, rows in (
        ("packing", ("scene", "trial", "layout", "n", "median_ms", "fence_ms", "encode_ms",
                     "texture_bytes", "draws", "vertices"), report),
        ("pixels", ("scene", "channel", "changed_pixels", "max_channel_error"), pixels)):
    with (args.output / (name + ".csv")).open("w") as stream:
        writer = csv.writer(stream, lineterminator="\n")
        writer.writerow(columns)
        writer.writerows(rows)
