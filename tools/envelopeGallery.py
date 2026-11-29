"""Capture four native room studies at matched world coordinates and exposure."""
import argparse
import json
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw, ImageFont

from nativeCapture import capture

root = Path(__file__).resolve().parents[1]
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("stage", choices=("before", "after", "sections", "sheet"))
parser.add_argument("--binary", type=Path, default=root / "build/linux-release/foundry")
parser.add_argument("--phase", choices=("n622", "n623"), default="n622")
args = parser.parse_args()
functional = args.phase == "n623"
work = root / "build" / args.phase / "captures"
work.mkdir(parents=True, exist_ok=True)
studies = [
    ("asymmetric", "Asymmetric forge wing", -.45, 16),
    ("vault", "Wall and ceiling casting", -.40, 16),
    ("connected", "High bay and stores", -.60, 20),
    ("landings", "Two storeys with wall-mounted walks", -2.05, 21),
]
if functional:
    studies = [studies[0], studies[2], studies[3],
               ("switchhouse", "Quarry switchhouse and rock approach", -.85, 23)]


def frame(name, after, section):
    suffix = ("cast" if after else "original") + ("-section" if section else "")
    return work / f"{name}-{suffix}.png"


for name, title, y, width in studies:
    if args.stage == "sheet":
        break
    current = root / f"assets/examples/n622-{name}.json"
    if name == "switchhouse":
        current = root / "assets/examples/n623-switchhouse.json"
    original = work / f"{name}-original.json"
    document = json.loads(current.read_text())
    for area in document["environment"]["areas"]:
        del area["roomEnvelopeV1"]["organicContours"]
    original.write_text(json.dumps(document))
    section = args.stage == "sections"
    for after in ((False, True) if section else (args.stage == "after",)):
        path = frame(name, after, section)
        options = ["--open", current if after else original, "--focus", "0", str(y), str(width), "--trace"]
        if section:
            options.extend(("--channel", "silhouette", "--view", "collision"))
        capture(args.binary.resolve(), options, path, path.with_suffix(".log"))

if args.stage == "sheet":
    cell = 760
    height = 456
    resampling = getattr(Image, "Resampling", Image).LANCZOS
    sheet = Image.new("RGB", (2 * cell, 76 + len(studies) * (2 * height + 66)), "#152026")
    pen = ImageDraw.Draw(sheet)
    font_file = str(root / "build/linux-release/assets/Roboto-Medium.ttf")
    title_font = ImageFont.truetype(font_file, 28)
    label_font = ImageFont.truetype(font_file, 21)
    heading = "N6.2.3   /   Functional organic architecture" if functional else "N6.2.2   /   Organic architectural geometry"
    pen.text((16, 9), heading, font=title_font, fill="#f2ead6")
    labels = (("Conventional", "Selective casting") if functional else
              ("N6.2.1   /   Original envelope", "N6.2.2   /   Cast envelope"))
    for i, label in enumerate(labels):
        pen.text((i * cell + 16, 48), label, font=label_font, fill="#c6d2d3")
    for row, (name, title, _, width) in enumerate(studies):
        offset = 76 + row * (2 * height + 66)
        pen.text((16, offset + 4), f"{title}   ·   {width} m field of view", font=label_font, fill="#f2ead6")
        for section in (False, True):
            tiles = [Image.open(frame(name, after, section)).convert("RGB") for after in (False, True)]
            if not ImageChops.difference(*tiles).getbbox():
                raise ValueError(f"{name}: identical {'silhouettes' if section else 'renders'}")
            for col, tile in enumerate(tiles):
                if tile.size != (1200, 720):
                    raise ValueError(f"Unexpected native viewport {tile.size}")
                top = offset + 34 + int(section) * (height + 30)
                sheet.paste(tile.resize((cell, height), resampling), (col * cell, top))
            if not section:
                pen.text((16, offset + 36 + height), "Physical section   /   untextured", font=label_font, fill="#bdcacc")
    output = root / "docs" / ("n6-2-3" if functional else "n6-2-2") / "comparison.jpg"
    output.parent.mkdir(exist_ok=True)
    sheet.save(output, quality=92)
