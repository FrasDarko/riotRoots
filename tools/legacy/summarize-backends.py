"""Summarize fresh N3C processes and compare verification-only captures (Python 3, Pillow)."""
import argparse
import csv
import gzip
import math
from collections import defaultdict
from pathlib import Path
from statistics import median

from PIL import Image, ImageChops, ImageDraw, ImageStat


def quantiles(values):
    ordered = sorted(values)
    return (median(ordered), *(ordered[math.ceil(len(ordered) * p) - 1] for p in (.95, .99)), ordered[-1])


def summarize(source, output):
    groups = defaultdict(list)
    expected = {f"{run}-{api}" for run in (1, 2, 3) for api in ("gl", "sdl", "legacy")}
    paths = sorted(source.glob("[1-3]-*/frames.csv"))
    if {path.parent.name for path in paths} != expected:
        raise ValueError("Expected three complete GL, SDL and legacy process runs")
    with gzip.open(output / "frames.csv.gz", "wt", newline="") as raw:
        writer = None
        for path in paths:
            run = path.parent.name.split("-")[0]
            with path.open() as stream:
                rows = csv.DictReader(stream)
                if writer is None:
                    writer = csv.DictWriter(raw, ["run", *rows.fieldnames], lineterminator="\n")
                    writer.writeheader()
                for row in rows:
                    writer.writerow(dict(run=run, **row))
                    for group in ("all", run):
                        groups[group, row["backend"], row["case"], row["op"]].append(row)
    for run in ("1", "2", "3"):
        for (group, backend, case, op), rows in groups.items():
            if group != run or backend != "sdl":
                continue
            paired = groups.get((run, "gl", case, op), [])
            if len(rows) != len(paired):
                raise ValueError(f"Missing matched samples for {run}/{case}/{op}")
            for left, right in zip(rows, paired):
                for field in ("index", "width", "height", "total", "visible", "vertices", "draws"):
                    if left[field] != right[field]:
                        raise ValueError(f"Unequal {field} for {run}/{case}/{op}")
    with gzip.open(output / "distributions.csv.gz", "wt", newline="") as stream:
        writer = csv.writer(stream, lineterminator="\n")
        writer.writerow(("run", "backend", "case", "op", "metric", "samples", "median", "p95", "p99", "max"))
        for key, rows in sorted(groups.items()):
            for metric in rows[0]:
                if not metric.endswith("_ms"):
                    continue
                values = [float(row[metric]) for row in rows if float(row[metric]) >= 0]
                if values:
                    writer.writerow((*key, metric, len(values), *(round(x, 6) for x in quantiles(values))))
    with (output / "processes.csv").open("w", newline="") as stream:
        writer = csv.writer(stream, lineterminator="\n")
        writer.writerow(("process", "startup_ms", "peak_rss_kib", "device"))
        for path in paths:
            folder = path.parent
            startup = folder / "startup.txt"
            with path.open() as frames:
                peak = max(int(row["rss_peak_kib"]) for row in csv.DictReader(frames))
            writer.writerow((folder.name, startup.read_text().split()[0] if startup.exists() else "",
                             peak, (folder / "device.log").read_text().strip()))


def compare(source, output):
    folders = {api: source / ("capture-" + api) for api in ("gl", "sdl")}

    def read(api, label):
        with Image.open(folders[api] / (label + ".png")) as image:
            return image.convert("RGB")

    def row(label, left, right):
        diff = ImageChops.difference(left, right)
        channels = diff.split()
        peak = ImageChops.lighter(channels[0], ImageChops.lighter(channels[1], channels[2]))
        histogram = peak.histogram()
        count = left.width * left.height
        changed = count - histogram[0]
        mean = sum(ImageStat.Stat(diff).mean) / 3
        return (label, count, changed, sum(histogram[2:]), sum(histogram[9:]), peak.getextrema()[1], round(mean, 6))

    with (output / "pixels.csv").open("w", newline="") as stream:
        writer = csv.writer(stream, lineterminator="\n")
        writer.writerow(("capture", "pixels", "changed", "max_channel_gt1", "max_channel_gt8",
                         "peak_channel", "mean_abs_rgb"))
        for path in sorted(folders["sdl"].glob("*.png")):
            left, right = read("sdl", path.stem), read("gl", path.stem)
            result = row(path.stem, left, right)
            writer.writerow(result)
            if result[-1] > 1 or result[4] > result[1] * .01:
                raise ValueError(f"Cross-backend deviation exceeds the review threshold for {path.stem}")
        for base, candidate in [("tower" + tag, "batchTower" + tag) for tag in ("", "Foot", "Right")] + [
            ("fullBridge", "chunkFull"), *(("croppedBridge" + tag, "chunkBridge" + tag)
                                          for tag in ("", "25", "75", "99"))]:
            result = row(base + "/" + candidate, read("gl", base), read("gl", candidate))
            writer.writerow(result)
            if result[2]:
                raise ValueError(f"Changed paint order or visibility for {candidate}")
    for api in folders:
        layers = read(api, "layers3")
        if ImageChops.difference(layers, read(api, "layersGrouped")).getbbox():
            raise ValueError(f"Rear/front ordering changed for {api}")
        if not ImageChops.difference(layers, read(api, "layersFrontOnly")).getbbox():
            raise ValueError(f"Missing rear-plane contribution for {api}")
    with (output / "geometry.csv").open("w", newline="") as stream:
        writer = csv.writer(stream, lineterminator="\n")
        writer.writerow(("case", "material", "draws", "vertices"))
        for model in "ADE":
            name = f"geometry-{model}.csv"
            if (folders["gl"] / name).read_bytes() != (folders["sdl"] / name).read_bytes():
                raise ValueError(f"Different prepared materials for {model}")
            with (folders["gl"] / name).open() as batches:
                for batch in csv.DictReader(batches):
                    writer.writerow((model, batch["material"], batch["draws"], batch["vertices"]))
    (output / "tower-samples.txt").write_text((folders["gl"] / "tower-samples.txt").read_text())
    # Original-size RGB pixels in lossless WebP. Only the captions occupy extra pixels.
    for label in ("tower", "towerFoot", "layers3", "croppedBridge", "silhouette"):
        left, right = read("sdl", label), read("gl", label)
        if len(left.getcolors(left.width * left.height)) < 2:
            raise ValueError(f"Empty {label} capture")
        pair = Image.new("RGB", (2 * left.width, left.height + 28), (18, 27, 33))
        draw = ImageDraw.Draw(pair)
        for x, image, title in [(0, left, "SDL GPU / Vulkan"), (left.width, right, "OpenGL 3.3 Core")]:
            pair.paste(image, (x, 28))
            draw.text((x + 10, 8), title, fill="white")
        pair.save(output / (label + ".webp"), lossless=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    args.output.mkdir(parents=True, exist_ok=True)
    summarize(args.source, args.output)
    compare(args.source, args.output)
