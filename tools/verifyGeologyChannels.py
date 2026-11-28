"""Measure each registered channel's contribution to the native lit terrain."""
import argparse
import csv
import json
import shutil
import subprocess
import tempfile
from pathlib import Path

from PIL import Image, ImageChops, ImageStat

root = Path(__file__).resolve().parents[1]
build = root / "build/linux-release"
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--study", choices=("refined","wind"), default="refined")
args = parser.parse_args()
out = root / "docs" / ("n7-revision/measurements" if args.study == "wind" else "n7d")
out.mkdir(exist_ok=True, parents=True)
materials = json.loads((build / "assets/materials/geology.json").read_text())["materials"]
flatValues = {"albedo": (128, 128, 128), "normal": (128, 128, 255), "height": 128, "roughness": 30}


def capture(app, localMaterials, channel=None):
    # Stage modifications in the temporary asset tree. Leave every other channel registered
    # against the same original file, so only the selected map varies in each comparison.
    for row in materials:
        for role, relative in row["maps"].items():
            destination = localMaterials / relative
            destination.unlink(missing_ok=True)
            if role == channel:
                value = flatValues[role]
                mode = "RGB" if isinstance(value, tuple) else "L"
                Image.new(mode, tuple(row["masterPx"]), value).save(destination)
            else:
                destination.symlink_to(build / "assets/materials" / relative)

    frame = app.parent / "frame.png"
    subprocess.run([app, "--terrain", "--variation", args.study, "--formation", "compact", "--focus", "3", "0", "8", "--no-proxy",
                    "--light", "right", "--capture", frame], check=True, capture_output=True)
    with Image.open(frame) as image:
        return image.convert("RGB").crop((0, 0, image.width, image.height - 48))


with tempfile.TemporaryDirectory(prefix="riot-map-check-") as folder:
    temp = Path(folder)
    app = Path(shutil.copy2(build / "foundry", temp))
    assets = temp / "assets"
    assets.mkdir()
    for path in (build / "assets").iterdir():
        if path.name != "materials":
            (assets / path.name).symlink_to(path)
    localMaterials = assets / "materials"
    localMaterials.mkdir()
    for path in (build / "assets/materials").iterdir():
        if path.name != "geology":
            (localMaterials / path.name).symlink_to(path)
    (localMaterials / "geology").mkdir()

    reference = capture(app, localMaterials)
    background = Image.new("RGB", reference.size, (33, 39, 42))
    mask = ImageChops.difference(reference, background).convert("L").point(lambda x: 255 if x > 7 else 0)
    covered = mask.histogram()[255]
    rows = []
    for channel in flatValues:
        difference = ImageChops.difference(reference, capture(app, localMaterials, channel))
        changed = sum(1 for pixel, inside in zip(difference.getdata(), mask.getdata()) if inside and any(pixel))
        assert changed > covered * .002, (channel, changed, covered)
        rows.append((channel, changed, covered, *ImageStat.Stat(difference, mask).mean))

with (out / "channel-contributions.csv").open("w") as stream:
    writer = csv.writer(stream, lineterminator="\n")
    writer.writerow(("channel", "changed_pixels", "covered_pixels", "mean_absolute_red",
                     "mean_absolute_green", "mean_absolute_blue"))
    writer.writerows(rows)
