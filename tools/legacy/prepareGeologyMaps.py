"""Register the original painterly sources as periodic pigment and linear material-response maps."""
import json
import math
from pathlib import Path

from PIL import Image, ImageEnhance, ImageFilter

root = Path(__file__).resolve().parents[1]
masters = root / "assets/source/geology"
folder = root / "assets/materials/geology"
folder.mkdir(exist_ok=True)
atlas = Image.open(masters / "pigment-master.png").convert("RGB")
sandstone = Image.open(masters / "sandstone-master.png").convert("RGB")
scoured = Image.open(masters / "scoured-face-master.png").convert("RGB")
half = atlas.width // 2
tiles = (
    ("sandstone", sandstone, .075),
    ("weathered-rock", atlas.crop((half, 0, 2 * half, half)), .10),
    ("earth", atlas.crop((0, half, half, 2 * half)), .045),
    ("mineral-stone", atlas.crop((half, half, 2 * half, 2 * half)), .065),
    ("scoured-face", scoured, .043),
    ("stratified-face", Image.open(masters / "stratified-face-master.png").convert("RGB"), .085),
)
extent = 6.4
resolution = 512


def overlapEdges(image):
    # Cross-fade the last edge run into the original first edge. The next tile starts
    # at the next source pixel, with the central paint field untouched.
    width, height = image.size
    overlap = width // 7
    period = width - overlap
    base = image.crop((overlap, 0, width, height))
    border = Image.new("L", (overlap, 1))
    border.putdata([round(255 * (1 - math.cos(math.pi * x / (overlap - 1))) / 2) for x in range(overlap)])
    base.paste(image.crop((0, 0, overlap, height)), (period - overlap, 0), border.resize((overlap, height)))
    return base


def periodicBlur(plane, radius):
    # A tiled halo keeps the filtered height continuous across wrap boundaries.
    width, height = plane.size
    surround = Image.new("L", (3 * width, 3 * height))
    for y in range(3):
        for x in range(3):
            surround.paste(plane, (x * width, y * height))
    return surround.filter(ImageFilter.GaussianBlur(radius)).crop((width, height, 2 * width, 2 * height))


def byte(value):
    return max(0, min(255, round(value)))


def normalMap(height, relief):
    # Central differences have units of metres per metre. Flip the image Y slope
    # for the stored green-up tangent convention and normalize before quantization.
    samples = height.load()
    normals = []
    coefficient = relief * resolution / (2 * extent * 255)
    for y in range(resolution):
        for x in range(resolution):
            nx = -(samples[(x + 1) % resolution, y] - samples[(x - 1) % resolution, y]) * coefficient
            ny = (samples[x, (y + 1) % resolution] - samples[x, (y - 1) % resolution]) * coefficient
            length = math.sqrt(1 + nx * nx + ny * ny)
            normals.append(tuple(byte(127.5 * (1 + component / length)) for component in (nx, ny, 1)))
    normal = Image.new("RGB", height.size)
    normal.putdata(normals)
    return normal


rows = []
for name, source, relief in tiles:
    wrapped = overlapEdges(overlapEdges(source).transpose(Image.TRANSPOSE)).transpose(Image.TRANSPOSE)
    color = ImageEnhance.Color(wrapped).enhance(.85).resize((resolution, resolution), Image.LANCZOS)
    paths = {key: f"geology/{name}.{key}.png" for key in ("albedo", "normal", "height", "roughness")}
    color.save(folder.parent / paths["albedo"])

    # The red-green opponent component separates ferruginous clay from quartz. Local
    # contrast registers fracture edges while keeping broad changes of pigment out of relief.
    luma = color.convert("L")
    background = periodicBlur(luma, 6)
    heights = []
    roughness = []
    for (red, green, blue), value, local in zip(color.getdata(), luma.getdata(), background.getdata()):
        clay = max(0, min(1, (red - green) / 85))
        quartz = max(0, min(1, (blue - green + 30) / 68))
        heights.append(byte(150 - 57 * clay + 44 * quartz + 1.1 * (value - local)))
        roughness.append(byte((225 if name == "earth" else 196) + 21 * clay - 57 * quartz))

    height = Image.new("L", color.size)
    height.putdata(heights)
    height = periodicBlur(height, 1.2)
    height.save(folder.parent / paths["height"])
    response = Image.new("L", color.size)
    response.putdata(roughness)
    response.save(folder.parent / paths["roughness"])
    normalMap(height, relief).save(folder.parent / paths["normal"])
    rows.append(dict(id=name, sizeM=[extent, extent], pivot=[0, 0], repeat="both", capM=0, boltsUV=[],
                     masterPx=[resolution, resolution], reliefM=relief, maps=paths))

(folder.parent / "geology.json").write_text(json.dumps(dict(version="natural-1", materials=rows), indent=2) + "\n")
