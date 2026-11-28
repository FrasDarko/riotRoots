"""Capture and assemble the native industrial wall and room studies at 80 pixels per metre."""
import argparse
import csv
import hashlib
import itertools
from pathlib import Path
from PIL import Image, ImageChops, ImageDraw, ImageFont
import nativeCapture

root = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("stage", choices=("walls", "rooms", "sheet"))
args = parser.parse_args()
app = root / "build/linux-release/foundry"
raw = root / "build/n62/captures"
raw.mkdir(parents=True, exist_ok=True)
out = root / "docs/n6-2"
walls = ("broad-wall", "inclined-wall", "curved-return", "shared-passage")
rooms = (("workshop", 0, .85), ("adjacent", 0, .75), ("multilevel", 0, -1.16),
         ("hall", 0, .10), ("asymmetric", 0, .2), ("embedded", -3.2, 1.65),
         ("switchhouse", 0, -.38))


def capture(label, level, x, y, diagnostic=False):
    path = raw / (label + ("-diagnostic" if diagnostic else "") + ".png")
    options = ["--open", level, "--focus", str(x), str(y), "15"]
    if diagnostic:
        options.extend(("--view", "diagnostic"))
    nativeCapture.capture(app, options, path, path.with_suffix(".log"))


def sheet():
    # The art references remain read-only. Every other tile is the same 15 m native viewport.
    tiles = [("references", "Industrial references / R01, R05A, R08"),
             ("historical-hall", "Historical native industrial structure")]
    tiles.extend((label, label.replace("-", " ").capitalize()) for label in walls)
    for label, _, _ in rooms:
        tiles.extend(((label, label.capitalize() + " / painted"),
                      (label + "-diagnostic", label.capitalize() + " / physical boundaries and bearings")))
    page = Image.new("RGB", (2400, 758*((len(tiles)+1)//2)), "#1f292e")
    font = ImageFont.truetype(str(app.parent / "assets/Roboto-Medium.ttf"), 23)
    draw = ImageDraw.Draw(page)
    records = []
    for i, (file, caption) in enumerate(tiles):
        x, y = (i % 2)*1200, (i // 2)*758
        draw.text((x+12, y+5), caption, font=font, fill="#e4e6df")
        if file == "references":
            references = root.parent / "Kovnica/references"
            for row, prefix in enumerate(("R01_", "R05A_", "R08_")):
                source, = references.glob(prefix + "*.png")
                with Image.open(source) as original:
                    # Show one substantial detail at its original proportions.
                    w, h = original.size
                    crop = original.crop((int(.10*w), int(.06*h), int(.88*w), int(.94*h)))
                    crop.thumbnail((1190, 235), getattr(Image, "Resampling", Image).LANCZOS)
                    page.paste(crop.convert("RGB"), (x+(1200-crop.width)//2, y+40+row*239))
            continue
        with Image.open(raw / (file + ".png")) as image:
            if image.size != (1200, 720):
                raise ValueError("Expected a 15 m viewport at 80 px/m")
            digest = hashlib.sha256(image.convert("RGBA").tobytes()).hexdigest()
            if file.endswith("-diagnostic") and digest == records[-1][-1]:
                raise ValueError("Identical clean and diagnostic frames: " + file)
            proxy_height = ""
            if file in {room[0] for room in rooms}:
                # Count consecutive rows with the actual SDL proxy pigment in the clean native frame.
                pigment = Image.new("RGB", image.size, (76, 109, 119))
                r, g, b = ImageChops.difference(image.convert("RGB"), pigment).split()
                delta = ImageChops.lighter(r, ImageChops.lighter(g, b))
                rows = delta.point([255] + [0] * 255).getprojection()[1]
                proxy_height = max((sum(1 for _ in run) for present, run in itertools.groupby(rows)
                                    if present), default=0)
                if proxy_height != 140:
                    raise ValueError(f"{file}: expected a 140 px figure, found {proxy_height}")
            records.append((file, *image.size, 80, proxy_height, digest))
            page.paste(image.convert("RGB"), (x, y+38))
    page.save(out / "comparison.jpg", quality=90)
    with (out / "measurements/captures.csv").open("w") as stream:
        writer = csv.writer(stream, lineterminator="\n")
        writer.writerow(("native_frame", "width_px", "height_px", "pixels_per_metre", "proxy_height_px",
                         "rgba_sha256"))
        writer.writerows(records)


if args.stage == "walls":
    capture("historical-hall", root / "assets/examples/hall.json", -6, -1.5)
    for label in walls:
        capture(label, out / "studies" / (label + ".json"), 0, 1.72)
elif args.stage == "rooms":
    for label, x, y in rooms:
        level = root / "assets/examples" / ("n62-" + label + ".json")
        capture(label, level, x, y)
        capture(label, level, x, y, True)
else:
    sheet()
