"""Measure Release wind erosion with the N7D camera, edit and timer boundaries."""
import argparse
import csv
import gzip
import math
from pathlib import Path
import statistics
import subprocess
import tempfile

root = Path(__file__).resolve().parents[1]
build = root / "build/linux-release"
out = root / "docs/n7-revision/measurements"
out.mkdir(parents=True, exist_ok=True)
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("kind", choices=("geometry", "frames", "composition"))
args = parser.parse_args()
scenes = (
    ("one", "compact", "land", (3, 0, 8)), ("reference", "mixed", "land", (29.6, 5, 74)),
    ("deep", "compact", "land", (11, 12, 24)), ("bridge", "bridges", "rift", (0, .8, 42)),
    ("junction", "branched", "needles", (0, -6, 24)), ("overlap", "compact", "shelter", (0, 3, 13)),
    ("long", "mixed", "long", (633, 1, 34)), ("independent", "mixed", "independent", (26, 2, 92)),
    ("platforms", "mixed", "platforms", (103, 0, 32)), ("connected", "branched", "connected", (103, -5, 34)),
    ("sparse", "mixed", "sparse", (100003, 0, 19)),
    ("cliff-face", "mixed", "rift", (17, 3.5, 21)),
)
report = []


def record(label, operation, rows):
    for key in rows[0]:
        if key in ("sample", "operation"):
            continue
        values = sorted(float(r[key]) for r in rows)
        n = len(values)
        report.append((label, operation, key, n, statistics.median(values),
                       values[math.ceil(.95 * n) - 1], values[math.ceil(.99 * n) - 1], values[-1]))


with tempfile.TemporaryDirectory(prefix="riot-wind-") as temp:
    temp = Path(temp)
    for label, style, source, focus in scenes:
        if args.kind == "composition" and label not in ("reference", "one"):
            continue
        fixture = root / f"assets/terrain/{source}.json"
        if not fixture.exists():
            fixture = temp / (source + ".json")
            subprocess.run([build / "terrain_probe", "--write-workload", source, root / "assets/terrain/land.json",
                            fixture], check=True)
        path = temp / "raw.csv"
        if args.kind == "composition":
            # ABBA holds the input, camera schedule and registered maps fixed. The base
            # stage also skips the soil draw, so this is a whole-stage cost comparison.
            for trial, stage in enumerate(("base", "complete", "complete", "base")):
                subprocess.run([build / "foundry", "--terrain-file", fixture, "--formation", style,
                                "--variation", "wind", "--view", "painted", "--composition", stage,
                                "--focus", *map(str, focus), "--terrain-benchmark", path],
                               check=True, capture_output=True)
                prefix = out / f"composition-{label}-{trial}-{stage}.csv.gz"
                prefix.write_bytes(gzip.compress(path.read_bytes(), mtime=0))
                with path.open() as stream:
                    warm = [r for r in csv.DictReader(stream) if r["operation"] == "navigate"
                            and r["pending"] == "0" and r["builds"] == "0"]
                assert len(warm) > 40
                record(label, f"{trial}-{stage}", warm)
            continue
        if args.kind == "frames":
            command = [build / "foundry", "--terrain-file", fixture, "--formation", style, "--variation", "wind",
                       "--view", "painted", "--focus", *map(str, focus), "--terrain-benchmark", path]
        else:
            if label in ("one", "deep", "overlap", "cliff-face"):
                continue
            standard = root / "assets/terrain/land.json"
            workload = label if label not in ("bridge", "junction") else "reference"
            command = [build / "terrain_probe", fixture if workload == "reference" else standard, workload, path, "wind"]
        prefix = out / (args.kind + "-" + label)
        result = subprocess.run(["/usr/bin/time", "-f", "%M", "-o", str(prefix) + ".rss-kib", *command],
                                capture_output=True, text=True, check=True)
        Path(str(prefix) + ".csv.gz").write_bytes(gzip.compress(path.read_bytes(), mtime=0))
        with path.open() as stream:
            rows = list(csv.DictReader(stream))
        if args.kind == "frames":
            assert "GPU: vulkan" in result.stderr
            group = [r for r in rows if r["operation"] == "navigate" and r["pending"] == "0" and r["builds"] == "0"]
            assert len(group) > 40
            assert all(r["builds"] == "0" for r in rows if r["operation"] in ("light", "local-material"))
            record(label, "warm", group)
        else:
            for op in ("cold", "edit"):
                record(label, op, [r for r in rows if r["operation"] == op])
with (out / (args.kind + "-summary.csv")).open("w") as stream:
    writer = csv.writer(stream, lineterminator="\n")
    writer.writerow(("scene", "operation", "metric", "n", "median", "p95", "p99", "max"))
    writer.writerows(report)
