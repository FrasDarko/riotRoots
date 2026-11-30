"""Build the G9.1 fixed-seed comparison from editable Surface saves and native gameplay captures."""
import argparse
import csv
import json
from zipfile import ZipFile, ZipInfo, ZIP_DEFLATED
from pathlib import Path

from PIL import Image, ImageChops, ImageDraw, ImageFont

from nativeCapture import capture

root = Path(__file__).resolve().parents[1]
work = root / "build/g91/variations"
rows = [
    ("Complexity", "complexity", "06-landscape"),
    ("Elegance", "elegance", "03-branches"),
    ("Roundness", "roundness", "06-landscape"),
    ("Massiveness", "massiveness", "02-platforms"),
    ("Perforation", "perforation", "06-landscape"),
    ("Asymmetry", "asymmetry", "03-branches"),
    ("Connection freedom", "connectionFreedom", "03-branches"),
    ("Guide adherence", "guideAdherence", "06-landscape"),
]
combinations = [
    ("Broad haunches", dict(massiveness=.88, elegance=.85, asymmetry=.78)),
    ("Eroded ridge", dict(complexity=.86, perforation=.95, massiveness=.35)),
    ("Close to the guide", dict(guideAdherence=.98, roundness=.88, complexity=.25)),
    ("Swept banks", dict(elegance=.9, roundness=.96, guideAdherence=.15)),
]


def studies():
    for title, key, source in rows:
        for index, value in enumerate((0., .5, 1.)):
            prefs = {key: value}
            if key == "roundness":
                prefs["guideAdherence"] = .25
            yield f"{key}-{index}", title, f"{value:.2f}", source, prefs
    for source in ("05-ravine", "06-landscape"):
        for index, (caption, prefs) in enumerate(combinations):
            yield f"{source}-{index}", source, caption, source, prefs


def write_inputs(output):
    # Keep the distributed input set reproducible, including the ZIP entry metadata.
    with ZipFile(output / "editable-variations.zip", "w") as archive:
        for name, _, _, source, prefs in studies():
            doc = json.loads((root / f"docs/g9/levels/{source}.json").read_text())
            doc["generation"]["terrainMorphology"] = prefs
            data = json.dumps(doc, indent=2) + "\n"
            level = work / f"{name}.json"
            level.write_text(data)
            archive.writestr(ZipInfo(level.name), data, compress_type=ZIP_DEFLATED)


def render():
    app = root / "build/linux-release/foundry"
    for i, (name, _, _, _, _) in enumerate(studies()):
        camera = ["--open", work / f"{name}.json", "--focus", "0", "2", "34"]
        capture(app, camera, work / f"{name}.png", work / f"{name}.log")
        if i < 24 and i % 3 != 1:
            capture(app, [*camera, "--view", "collision", "--channel", "silhouette"],
                    work / f"{name}-section.png")


def physical_difference(key):
    sections = [Image.open(work / f"{key}-{k}-section.png").convert("RGB").getchannel("R") for k in (0, 2)]
    # 166 marks rock in the native collision silhouette. Exclude the standing figure in either view.
    visible = ImageChops.darker(*[s.point(lambda v: 0 if v == 76 else 255) for s in sections])
    low, high = [ImageChops.darker(s.point(lambda v: 255 if v == 166 else 0), visible) for s in sections]
    union = ImageChops.lighter(low, high)
    count = ImageChops.difference(low, high).histogram()[255]
    total = union.histogram()[255]
    if not total or not count:
        raise ValueError(f"No visible physical difference for {key}")
    overlay = Image.new("RGB", low.size, "#121b21")
    overlay.paste("#667078", mask=union)
    overlay.paste("#f0ac5c", mask=ImageChops.subtract(low, high))
    overlay.paste("#6ad3cc", mask=ImageChops.subtract(high, low))
    return overlay, (key, count, total, round(100 * count / total, 3))


def write_sheet(output):
    font_path = root / "build/linux-release/assets/Roboto-Medium.ttf"

    def font(size):
        return ImageFont.truetype(str(font_path), size)

    sheet = Image.new("RGB", (1720, 2990), "#19232a")
    pen = ImageDraw.Draw(sheet)
    pen.text((20, 10), "Terrain morphology   /   32 native interpretations", fill="#fff0d8", font=font(36))
    pen.text((20, 62), "Seed 37 throughout. Within each row the authored strokes and camera are identical.",
             fill="#ced8d7", font=font(23))
    sampler = getattr(Image, "Resampling", Image).LANCZOS
    metrics = []
    for i, (name, title, caption, source, _) in enumerate(studies()):
        row, col = divmod(i, 3) if i < 24 else (8 + (i - 24) // 4, (i - 24) % 4)
        top = 105 + row * 285
        x = 8 + col * 425
        label = title if i < 24 else source[3:]
        pen.text((x + 4, top), f"{label} · {caption}", fill="#d4e3de", font=font(21))
        with Image.open(work / f"{name}.png") as frame:
            sheet.paste(frame.convert("RGB").resize((421, 250), sampler), (x, top + 30))
        if i < 24 and col == 2:
            overlay, values = physical_difference(rows[row][1])
            metrics.append(values)
            x = 8 + 3 * 425
            pen.text((x + 4, top), "Gold · low only     Teal · high only", fill="#ead6af", font=font(19))
            sheet.paste(overlay.resize((421, 250), sampler), (x, top + 30))
    with (output / "measurements/silhouettes.csv").open("w") as stream:
        table = csv.writer(stream, lineterminator="\n")
        table.writerow(("axis", "different_pixels", "union_pixels", "difference_percent"))
        table.writerows(metrics)
    sheet.save(output / "comparison.jpg", quality=91)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("stage", choices=("inputs", "render", "sheet"))
    stage = parser.parse_args().stage
    work.mkdir(exist_ok=True, parents=True)
    output = root / "docs/g9-1"
    (output / "measurements").mkdir(exist_ok=True, parents=True)
    if stage == "inputs":
        write_inputs(output)
    elif stage == "render":
        render()
    else:
        write_sheet(output)
