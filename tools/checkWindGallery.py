"""Verify coverage and the isolated effects of successive native geological composition stages."""
import csv
from pathlib import Path
from PIL import Image, ImageChops

out = Path(__file__).resolve().parents[1] / "docs/n7-revision"
rows = []


def scene(folder, name):
    with Image.open(out / folder / (name + ".png")) as image:
        return image.convert("RGB").crop((0, 0, image.width, image.height - 48))


def mask(image):
    return ImageChops.difference(image, Image.new("RGB", image.size, (33, 39, 42))).convert("L").point(
        lambda level: 255 if level > 7 else 0)


for label in ("fork", "cavern", "span"):
    cpu = mask(scene("paint", "neutral-mask-" + label))
    gpu = mask(scene("paint", "gpu-mask-" + label))
    different = ImageChops.difference(cpu, gpu).histogram()[255]
    rows.append((label, "neutral vs GPU coverage", different, cpu.histogram()[255]))
    # Triangle rasterizers may disagree at an exact subpixel tie. A displaced
    # contour or missing section produces a difference much larger than this.
    assert different <= 3, (label, different)
for label in ("cape", "cavern"):
    stages = ("base", "beds", "faces", "edges", "soil", "recess", "complete")
    for earlier, later in zip(stages, stages[1:]):
        first, second = [scene("composition", stage + "-" + label) for stage in (earlier, later)]
        delta = ImageChops.difference(first, second)
        changed = ImageChops.lighter(ImageChops.lighter(*delta.split()[:2]), delta.getchannel("B")).histogram()
        pixels = sum(changed[1:])
        if label == "cavern" or later != "recess":
            assert pixels > 25, (label, later, pixels)
        rows.append((label, earlier + " to " + later, pixels, mask(first).histogram()[255]))
with (out / "measurements/gallery-pixels.csv").open("w") as stream:
    writer = csv.writer(stream, lineterminator="\n")
    writer.writerow(("camera", "comparison", "changed_pixels", "covered_pixels"))
    writer.writerows(rows)
