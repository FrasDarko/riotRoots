"""Capture native land views and benchmark geometry independently from GPU presentation."""
import argparse
import csv
import gzip
import json
import math
from pathlib import Path
import statistics
import subprocess

root = Path(__file__).resolve().parents[1]
fixture = root / "assets/terrain/land.json"
styles = ("compact", "bridges", "branched", "cavernous", "mixed")
scenarios = ("reference", "long", "platforms", "independent", "connected", "sparse")


def compare_fixture():
    source = root / "references/naturalTerrain/examples/GAMEPLAY_INPUT.json"
    original = json.loads(source.read_text())["walkable_open_polylines"]
    converted = json.loads(fixture.read_text())
    assert len(original) == len(converted["routes"]) == 10 and not converted["reservations"]
    for index, (before, after) in enumerate(zip(original, converted["routes"])):
        assert before["id"] == after["id"]
        assert after["role"] == ("ground" if index < 3 else "elevated")
        assert after["points"] == [[(x - 60) / 25, (y - 287) / 25] for x, y in before["points"]]
    print(f"{sum(len(route['points']) for route in original)} original vertices and 10 owner IDs matched.")


def gallery(build, output):
    import re
    from PIL import Image, ImageDraw, ImageFont

    images = output / "images"
    images.mkdir(parents=True, exist_ok=True)
    log = []
    def capture(label, style, view, *, seed=37, center=None, alternate=None):
        args = [build / "foundry", "--terrain", "--formation", style, "--seed", str(seed), "--view", view]
        if alternate:
            args += ["--terrain-file", root / "assets/terrain" / (alternate + ".json")]
        if center:
            args += ["--focus", *map(str, center)]
        result = subprocess.run([*args, "--capture", images / (label + ".png")],
                                check=True, capture_output=True, text=True)
        with Image.open(images / (label + ".png")) as image:
            assert image.width > 800 and image.height > 400
        log.append(label + "\n" + result.stderr.strip())
        return re.search(r"center=\(.*?\) zoom=[\d.]+", result.stderr).group()

    common = capture("routes", "mixed", "routes")
    assert capture("collision", "mixed", "collision") == common
    for style in styles:
        for view in ("clean", "diagnostic"):
            assert capture(style + "-" + view, style, view) == common
    capture("flat-to-slope", "compact", "diagnostic", center=(8, .3, 16))
    capture("arch", "bridges", "clean", center=(12.5, 1., 13))
    capture("stack", "branched", "diagnostic", center=(17.7, -4.8, 20.8))
    capture("contacts", "mixed", "diagnostic", center=(49.6, -3.4, 15))
    capture("gap", "bridges", "clean", center=(24.6, 1.5, 12))
    capture("recess", "cavernous", "clean", seed=144, center=(13, 1.5, 17))
    capture("other-seed", "mixed", "clean", seed=7)
    capture("ravine", "branched", "clean", seed=144, alternate="ravine")
    capture("ravine-diagnostic", "branched", "diagnostic", seed=144, alternate="ravine")
    capture("protected", "cavernous", "diagnostic", alternate="ravine", center=(-5.2, -3.9, 12))
    capture("escarpment", "mixed", "diagnostic", seed=911, alternate="escarpment")
    (output / "capture.log").write_text("\n".join(log) + "\n")

    # Overview crops use the same rectangle on every native frame. Originals preserve the full viewport.
    rows = [("Walking lines", "routes"), ("Compact", "compact-clean"), ("Natural Bridges", "bridges-clean"),
            ("Branched", "branched-clean"), ("Cavernous", "cavernous-clean"), ("Mixed", "mixed-clean")]
    sheet = Image.new("RGB", (1200, 1788), "#21272a")
    draw = ImageDraw.Draw(sheet)
    font = ImageFont.truetype(str(build / "assets/Roboto-Medium.ttf"), 19)
    for index, (name, file) in enumerate(rows):
        y = index * 298
        with Image.open(images / (file + ".png")) as frame:
            crop = frame.convert("RGB").crop((0, 220, 1200, 490))
            sheet.paste(crop, (0, y + 25))
        draw.text((22, y + 2), name, font=font, fill="#d3d4d0")
    sheet.save(output / "comparison.png", optimize=True)


def benchmark(build, output):
    raw = output / "measurements"
    raw.mkdir(parents=True, exist_ok=True)
    rows = []
    for name in scenarios:
        path = raw / (name + ".csv")
        subprocess.run(["/usr/bin/time", "-f", "%M", "-o", raw / (name + ".rss-kib"),
                        build / "terrain_probe", fixture, name, path], check=True)
        with path.open() as stream:
            samples = list(csv.DictReader(stream))
        (raw / (name + ".csv.gz")).write_bytes(gzip.compress(path.read_bytes(), mtime=0))
        path.unlink()
        for operation in ("cold", "edit"):
            group = [r for r in samples if r["operation"] == operation]
            assert len(group) == 101
            for field in group[0]:
                if field in ("sample", "operation"):
                    continue
                values = sorted(float(r[field]) for r in group)
                rows.append([name, operation, field, len(values), statistics.median(values),
                             values[math.ceil(.95 * len(values))-1], values[math.ceil(.99 * len(values))-1],
                             values[-1]])
    with (output / "distributions.csv").open("w", newline="") as stream:
        writer = csv.writer(stream, lineterminator="\n")
        writer.writerow(["scenario", "operation", "metric", "n", "median", "p95", "p99", "max"])
        writer.writerows(rows)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("action", choices=("fixture", "gallery", "benchmark"))
    parser.add_argument("--build", default=root / "build/linux-release", type=Path)
    parser.add_argument("--output", default=root / "docs/n7a", type=Path)
    args = parser.parse_args()
    if args.action == "fixture":
        compare_fixture()
    elif args.action == "gallery":
        gallery(args.build.resolve(), args.output.resolve())
    else:
        benchmark(args.build.resolve(), args.output.resolve())
