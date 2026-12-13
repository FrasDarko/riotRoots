"""Compare real GPU captures from painter_probe proof against an independent pixel-centre parity fill."""
import math
from pathlib import Path
import sys

from PIL import Image, ImageChops, ImageFilter


def read_rings(path):
    values = iter(path.read_text().split())
    rings = []
    for count in values:
        rings.append([(float(next(values)), float(next(values))) for _ in range(int(count))])
    return rings


def rasterize(points, width, height):
    mask = Image.new("1", (width, height))
    edges = list(zip(points, points[1:] + points[:1]))
    for row in range(height):
        y = row + 0.5
        cuts = sorted(ax + (y - ay) * (bx - ax) / (by - ay)
                      for (ax, ay), (bx, by) in edges if (ay > y) != (by > y))
        for left, right in zip(cuts[::2], cuts[1::2]):
            left, right = max(0, math.ceil(left - 0.5)), min(width, math.ceil(right - 0.5))
            if right > left:
                mask.paste(1, (left, row, right, row + 1))
    return mask


def coverage(path):
    image = Image.open(path).convert("RGB")
    diff = ImageChops.difference(image, Image.new("RGB", image.size, (18, 27, 33)))
    red, green, blue = diff.split()
    return ImageChops.lighter(red, ImageChops.lighter(green, blue)).point(lambda x: 255 if x else 0, "1")


def verify(folder, width):
    height = width // 2
    cx, cy, scale = map(float, (folder / f"projection-{width}.txt").read_text().split())
    rings = read_rings(folder / "contours.txt")
    expected = Image.new("1", (width, height))
    for ring in rings:
        projected = [((x - cx) * scale + width / 2, (y - cy) * scale + height / 2) for x, y in ring]
        expected = ImageChops.logical_xor(expected, rasterize(projected, width, height))
    actual = coverage(folder / f"proof-{width}-1.png")
    errors = ImageChops.logical_xor(expected, actual).convert("L")
    interior = expected.convert("L")
    edges = ImageChops.difference(interior.filter(ImageFilter.MaxFilter(3)),
                                 interior.filter(ImageFilter.MinFilter(3)))
    wrong = errors.histogram()[255]
    pixels = interior.histogram()[255]
    if pixels < 1000 or wrong > max(5, pixels * .0003) or ImageChops.subtract(errors, edges).getbbox():
        raise ValueError(f"Structural coverage mismatch at {width} px")
    for mode in range(9):
        if ImageChops.logical_xor(actual, coverage(folder / f"proof-{width}-{mode}.png")).getbbox():
            raise ValueError(f"Material escaped or failed to cover the casting in mode {mode}")
    print(f"{width} x {height}: {pixels} covered pixel centres, {wrong} boundary differences")


if __name__ == "__main__":
    for resolution in (480, 900):
        verify(Path(sys.argv[1]), resolution)
