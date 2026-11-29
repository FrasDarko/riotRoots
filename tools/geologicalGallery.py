"""Compare native captures of actual Surface tool saves at a fixed metric camera."""
import argparse
import json
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont
from nativeCapture import capture

root = Path(__file__).resolve().parents[1]
work = root / "build/g9/captures"
filtering = getattr(Image, "Resampling", Image).LANCZOS
studies = [
    ("01-bank", "Continuous ground", "Three adjoining strokes share one bank."),
    ("02-platforms", "Platforms over ground", "High ledges stand on stems. The low east shelf continues the cliff face."),
    ("03-branches", "Branching levels", "Two arms share a stem. The east arm carries the summit."),
    ("04-bridge", "Passage beneath a bridge", "A continuous raised walk spans an opening above the lower route."),
    ("05-ravine", "Cliffs and cantilevers", "Opposed banks carry overhangs on either side of the ravine."),
    ("06-landscape", "Asymmetric landscape", "A ridge, eroded bank and upper walks share a load path."),
    ("03-reverse", "Branching levels · reverse order", "The summit is drawn first. Compare the final shape with row three."),
    ("06-seed", "Asymmetric landscape · seed 83", "The same strokes admit a different bearing and erosion pattern."),
]


def snapshot(name, view):
    return work / f"{name}-{view}.png"


def render(binary, saves, previous):
    for name, _, _ in studies:
        folder = saves / name
        stages = sorted(folder.glob("[0-9]*.json"), key=lambda path: int(path.stem))
        if len(stages) != len(json.loads((folder / "finished.json").read_text())["paths"]):
            raise ValueError(f"Incomplete interactive history in {folder}")
        if previous:
            legacy = json.loads(stages[-1].read_text())
            del legacy["generation"]["geologicalComposition"]
            document = work / f"{name}-contour-1.json"
            document.write_text(json.dumps(legacy))
            views = [("previous", document)]
        else:
            views = [("first", stages[0]), ("middle", stages[len(stages) // 2]),
                     ("final", stages[-1]), ("material", stages[-1])]
        for view, document in views:
            path = snapshot(name, view)
            options = ["--open", document, "--focus", "0", "2", "34", "--no-proxy"]
            if view != "material":
                options.extend(("--view", "collision", "--channel", "silhouette"))
            capture(binary.resolve(), options, path, path.with_suffix(".log"))


def gallery(saves):
    cell, tile = 480, 288
    row_height = tile + 62
    sheet = Image.new("RGB", (cell * 5, 340 + row_height * len(studies) + 320), "#172128")
    pen = ImageDraw.Draw(sheet)

    def font(size):
        return ImageFont.truetype(str(root / "build/linux-release/assets/Roboto-Medium.ttf"), size)

    pen.text((18, 8), "G9   /   Geological composition from Surface strokes", font=font(38), fill="#fff2d7")
    refs = [("G05", "N01   Broad arch"), ("G07", "N02   Shared haunches"),
            ("G03", "N03   Inclined bearing"), ("G09", "N04   Stacked ledges")]
    for index, (crop, label) in enumerate(refs):
        reference = Image.open(root / f"docs/g1-g2/reference/{crop}-crop.png").convert("RGB")
        scale = min((cell - 18) / reference.width, 175 / reference.height)
        x = 12 + index * cell
        sheet.paste(reference.resize((round(reference.width * scale), round(reference.height * scale)),
                                     filtering), (x, 70))
        pen.text((x, 249), label, font=font(22), fill="#d8c7aa")
    pen.multiline_text((4 * cell + 15, 78), "Reference crops\n\nNative views below\n34 m across each frame",
                       font=font(23), fill="#c5d1d1", spacing=7)
    headings = ("Previous planner · complete", "G9 · first stroke", "G9 · intermediate",
                "G9 · complete", "G9 · gameplay render")
    for index, label in enumerate(headings):
        pen.text((index * cell + 12, 300), label, font=font(23), fill="#ebdfca")
    for row, (name, title, caption) in enumerate(studies):
        top = 340 + row * row_height
        count = len(json.loads((saves / name / "finished.json").read_text())["paths"])
        pen.text((12, top + 2), title, font=font(26), fill="#f3dec0")
        pen.text((640, top + 6), caption, font=font(21), fill="#d3dddd")
        pen.text((4 * cell + 15, top + 8), f"Strokes 1 / {count // 2 + 1} / {count}",
                 font=font(19), fill="#bbc8c8")
        for index, view in enumerate(("previous", "first", "middle", "final", "material")):
            image = Image.open(snapshot(name, view)).convert("RGB")
            sheet.paste(image.resize((cell - 3, tile - 2), filtering), (index * cell, top + 43))
    top = 340 + len(studies) * row_height
    pen.text((12, top), "Native editor   /   drawing the branching study", font=font(25), fill="#f3dec0")
    for index in range(4):
        image = Image.open(saves / f"03-branches/{index + 1}-workspace.png").convert("RGB")
        image.thumbnail((cell - 3, 260), filtering)
        sheet.paste(image, (index * cell, top + 43))
    pen.multiline_text((4 * cell + 14, top + 65), "Each stage is an editor save.\nThe planner chose every\nbearing and opening.",
                       font=font(22), fill="#d3dddd", spacing=8)
    sheet.save(root / "docs/g9/comparison.jpg", quality=92)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("stage", choices=("previous", "current", "sheet"))
    parser.add_argument("--binary", type=Path, default=root / "build/linux-release/foundry")
    parser.add_argument("--saves", type=Path, default=root / "build/g9/interactive")
    args = parser.parse_args()
    work.mkdir(parents=True, exist_ok=True)
    if args.stage == "sheet":
        gallery(args.saves)
    else:
        render(args.binary, args.saves, args.stage == "previous")
