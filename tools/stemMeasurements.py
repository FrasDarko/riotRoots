"""Summarize the native stem benchmark or compare industrial captures to the locked N7 pixels."""
import argparse
import csv
import gzip
import hashlib
import math
import statistics
from collections import defaultdict
from pathlib import Path

root = Path(__file__).resolve().parents[1]
output = root / "docs/g1-g2/measurements"
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("mode", choices=("summarize", "industrial"))
parser.add_argument("source", type=Path)
args = parser.parse_args()
output.mkdir(parents=True, exist_ok=True)

if args.mode == "industrial":
    from PIL import Image

    baseline = root / "docs/n7-revision/measurements/industrial/pixels.csv"
    with baseline.open() as stream:
        expected = {row["capture"]: row for row in csv.DictReader(stream)}
    actual = {path.name: path for path in args.source.glob("*.png")}
    if actual.keys() != expected.keys():
        raise ValueError("The captured industrial workload differs from the baseline")
    with (output / "industrial.csv").open("w") as stream:
        writer = csv.writer(stream, lineterminator="\n")
        writer.writerow(("capture", "width", "height", "actual_rgba_sha256", "matches_baseline"))
        for name, row in sorted(expected.items()):
            with Image.open(actual[name]) as image:
                digest = hashlib.sha256(image.convert("RGBA").tobytes()).hexdigest()
                matches = (image.size == (int(row["width"]), int(row["height"]))
                           and digest == row["matching_rgba_sha256"])
                if not matches:
                    raise ValueError("Industrial image changed: " + name)
                writer.writerow((name, *image.size, digest, matches))
else:
    with args.source.open() as stream:
        groups = defaultdict(list)
        for row in csv.DictReader(stream):
            groups[int(row["method"]), int(row["owners"]), row["operation"]].append(row)
    if len(groups) != 27 or any(len(rows) != 101 for rows in groups.values()):
        raise ValueError("Expected 101 samples per method, batch size and operation")
    (output / "samples.csv.gz").write_bytes(gzip.compress(args.source.read_bytes(), mtime=0))
    with (output / "summary.csv").open("w") as stream:
        writer = csv.writer(stream, lineterminator="\n")
        writer.writerow(("method", "owners", "operation", "metric", "samples", "median", "p95", "p99", "max"))
        for (method, count, operation), rows in sorted(groups.items()):
            for metric in list(rows[0])[4:]:
                values = sorted(float(row[metric]) for row in rows)
                quantiles = [values[math.ceil(len(values) * q) - 1] for q in (.95, .99)]
                writer.writerow((("independent", "width", "blend")[method], count, operation, metric,
                                 len(values), statistics.median(values), *quantiles, values[-1]))
