"""Capture registered industrial comparisons through the native Foundry compositor at 80 px/m."""
import argparse
import csv
import hashlib
import itertools
import json
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw, ImageFont
from nativeCapture import capture

root = Path(__file__).resolve().parents[1]
examples = root / "assets/examples"
studies = root / "docs/n6-2/studies"
output = root / "docs/n6-2-1"
raw = root / "build/n621/captures"
raw.mkdir(parents=True, exist_ok=True)
(output / "measurements").mkdir(parents=True, exist_ok=True)
normal = root / "build/linux-release/foundry"
rows = [
    ("Wall socket", examples / "n621-wall-platform.json", -2.0, .55),
    ("Wall and roof return", studies / "curved-return.json", -1.8, 1.15),
    ("Walking plane and folded nose", examples / "n621-floor.json", 0, 1.10),
    ("Glazed clerestory", examples / "n621-clerestory.json", .0, .45),
    ("Shared passage", studies / "shared-passage.json", 0, 1.72),
    ("Enclosed workshop", examples / "n62-workshop.json", 0, .85),
    ("Connected storeys", examples / "n62-multilevel.json", 0, -1.16),
    ("Open industrial hall", examples / "n62-hall.json", 0, .10),
    ("Asymmetric wing", examples / "n62-asymmetric.json", -1.2, -.20),
    ("Quarry switchhouse", examples / "n62-switchhouse.json", 0, -.38),
]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("stage", choices=("baseline", "components", "buildings", "sheet"))
parser.add_argument("--baseline", type=Path, default=root / "build/n621/baseline/foundry")
parser.add_argument("--only", type=int, help="Recapture one zero-based study.")
args = parser.parse_args()

def frame(index, revision, binary, level, x, y):
    image = raw / f"{index:02}-{revision}.png"
    capture(binary, ["--open", level, "--focus", str(x), str(y), "15"], image, image.with_suffix(".log"))

if args.stage == "baseline":
    for i, (_, level, x, y) in enumerate(rows):
        if args.only is None or args.only == i:
            frame(i, "before", args.baseline, level, x, y)
elif args.stage in ("components", "buildings"):
    for i, (_, level, x, y) in enumerate(rows):
        if (i < 5) == (args.stage == "components") and (args.only is None or args.only == i):
            frame(i, "after", normal, level, x, y)
    if args.stage == "components" and args.only in (None, 0):
        frame(0, "nickel", normal, examples / "n621-nickel-platform.json", *rows[0][2:])
else:
    twins = []
    for name in ("n621-wall-platform", "n621-nickel-platform"):
        document = json.loads((examples / (name + ".json")).read_text())
        document.pop("architecturalSkinsV1", None)
        twins.append(document)
    if twins[0] != twins[1]:
        raise ValueError("The skin comparison must use identical authored geometry")
    pairs = [(name, f"{i:02}-before", f"{i:02}-after", "N6.2", "N6.2.1") for i, (name, *_) in enumerate(rows)]
    pairs.insert(5, ("Same platform, different finishes", "00-after", "00-nickel", "Foundry steel", "Smoked nickel"))
    sheet = Image.new("RGB", (2400, len(pairs)*765), "#19232a")
    pen = ImageDraw.Draw(sheet)
    font = ImageFont.truetype(str(normal.parent / "assets/Roboto-Medium.ttf"), 24)
    records = []
    for i, (title, left, right, before, after) in enumerate(pairs):
        hashes = []
        reference = None
        for column, (filename, revision) in enumerate(((left, before), (right, after))):
            with Image.open(raw / (filename + ".png")) as source:
                image = source.convert("RGB")
            if image.size != (1200, 720):
                raise ValueError(f"{filename}: unexpected native viewport")
            pigment = Image.new("RGB", image.size, (76, 109, 119))
            r, g, b = ImageChops.difference(image, pigment).split()
            mask = ImageChops.lighter(r, ImageChops.lighter(g, b)).point([255]+[0]*255)
            height = max((len(list(run)) for visible, run in itertools.groupby(mask.getprojection()[1])
                          if visible), default=0)
            if height != 140:
                raise ValueError(f"{filename}: scale proxy measures {height} pixels")
            digest = hashlib.sha256(image.convert("RGBA").tobytes()).hexdigest()
            hashes.append(digest)
            changed = ""
            if reference is None:
                reference = image
            else:
                dr, dg, db = ImageChops.difference(reference, image).split()
                changed = 1200*720 - ImageChops.lighter(dr, ImageChops.lighter(dg, db)).histogram()[0]
            records.append((title, revision, filename, 1200, 720, 80, height, digest, changed))
            xy = (column*1200, i*765)
            pen.text((xy[0]+15, xy[1]+7), title+"  /  "+revision, font=font, fill="#e7dfcb")
            sheet.paste(image, (xy[0], xy[1]+45))
        if hashes[0] == hashes[1]:
            raise ValueError(f"{title}: identical comparison frames")
    sheet.save(output / "comparison.jpg", quality=90)
    with (output / "measurements/captures.csv").open("w") as stream:
        writer = csv.writer(stream, lineterminator="\n")
        writer.writerow(("study","revision","frame","width_px","height_px","px_per_m","proxy_px","rgba_sha256","changed_pixels"))
        writer.writerows(records)
