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


def gallery(build, output, advanced=False):
    import re
    from PIL import Image, ImageDraw, ImageFont

    images = output / "images"
    images.mkdir(parents=True, exist_ok=True)
    log = []
    def capture(label, style, view, *, seed=37, center=None, alternate=None, variation="baseline"):
        args = [build / "foundry", "--terrain", "--formation", style, "--seed", str(seed), "--view", view,
                "--variation", variation]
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

    if advanced:
        # Both comparison families share exact authored input, projection and scale.
        focus = (29.6, 5, 74)
        cameras = {capture("study-" + v, "bridges", "clean", center=focus, variation=v)
                   for v in ("baseline", "double", "deep", "adaptive")}
        cameras.update(capture("adaptive-" + style, style, "clean", center=focus, variation="adaptive")
                       for style in styles if style != "bridges")
        assert len(cameras) == 1
        capture("baseline-parity", "bridges", "clean")
        from PIL import ImageChops
        with Image.open(images / "baseline-parity.png") as actual, Image.open(root / "docs/n7a/images/bridges-clean.png") as expected:
            # The last 30 pixels contain the caption, which now names the selected study.
            area = (0, 0, actual.width, actual.height - 30)
            assert ImageChops.difference(actual.convert("RGB").crop(area),
                                         expected.convert("RGB").crop(area)).getbbox() is None
        log.append("Baseline N7A pixel comparison: identical above the study caption.")
        for label, style, view, source, seed, center in (
            ("gameplay-bridge", "bridges", "clean", "land", 37, (11, 1, 24)),
            ("gameplay-cliff", "compact", "clean", "rift", 37, (13, 7, 22)),
            ("cavern", "cavernous", "clean", "land", 7, (12, 5, 26)),
            ("geological-arch", "mixed", "clean", "land", 37, (11, 5, 23)),
            ("recess", "cavernous", "clean", "land", 144, (30, 5, 25)),
            ("rift-overview", "mixed", "diagnostic", "rift", 37, (14, 4, 108)),
            ("rift-crossing", "bridges", "diagnostic", "rift", 37, (0, .8, 42)),
            ("needles", "branched", "diagnostic", "needles", 37, (3, 5, 80)),
            ("fork-detail", "branched", "clean", "needles", 37, (0, -6, 24)),
            ("cantilever", "mixed", "clean", "needles", 7, (-4, -8, 17)),
            ("collision", "mixed", "collision", "rift", 37, (14, 4, 108)),
            ("seed-7", "mixed", "clean", "land", 7, focus),
            ("seed-144", "mixed", "clean", "land", 144, focus),
        ):
            capture(label, style, view, alternate=source, seed=seed, center=center, variation="adaptive")
        (output / "capture.log").write_text("\n".join(log) + "\n")
        # Downscale whole captures so every row retains its native scale ruler and full-world context.
        sheet = Image.new("RGB", (1200, 720))
        for i, name in enumerate(("baseline", "double", "deep", "adaptive")):
            with Image.open(images / ("study-" + name + ".png")) as frame:
                sheet.paste(frame.convert("RGB").resize((600, 360), Image.LANCZOS),
                            (i % 2 * 600, i // 2 * 360))
        sheet.save(output / "comparison.png")
        return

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


def benchmark(build, output, advanced=False, refined=False):
    raw = output / "measurements"
    raw.mkdir(parents=True, exist_ok=True)
    rows = []
    runs = [(name, name, fixture, "baseline") for name in scenarios]
    if advanced:
        runs = [(variation + "-" + name, scenario, source, variation)
                for name, scenario, source in ([(n, n, fixture) for n in scenarios] +
                    [(n, "reference", root / "assets/terrain" / (n + ".json")) for n in ("rift", "needles")])
                for variation in (("adaptive", "refined") if refined else ("baseline", "adaptive"))]
    for name, scenario, source, variation in runs:
        path = raw / (name + ".csv")
        subprocess.run(["/usr/bin/time", "-f", "%M", "-o", raw / (name + ".rss-kib"),
                        build / "terrain_probe", source, scenario, path, variation], check=True)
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
    parser.add_argument("action", choices=("fixture", "gallery", "benchmark", "geology-gallery", "geology-benchmark", "depth-benchmark"))
    parser.add_argument("--build", default=root / "build/linux-release", type=Path)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    advanced = args.action.startswith(("geology-", "depth-"))
    output = (args.output or root / "docs" / ("n7c" if args.action == "depth-benchmark" else "n7b" if advanced else "n7a")).resolve()
    if args.action == "fixture":
        compare_fixture()
    elif args.action.endswith("gallery"):
        gallery(args.build.resolve(), output, advanced)
    else:
        benchmark(args.build.resolve(), output, advanced, args.action == "depth-benchmark")
