"""Collect production GPU measurements from verify-production.sh (milliseconds and bytes)."""
import csv
import gzip
import math
import shutil
import sys
from collections import defaultdict
from pathlib import Path
from statistics import median


def distribution(values):
    values = sorted(values)
    return [round(x, 5) for x in (median(values), values[math.ceil(.95 * len(values)) - 1],
                                 values[math.ceil(.99 * len(values)) - 1], values[-1])]


def collect(source, destination):
    destination.mkdir(parents=True, exist_ok=True)
    groups = defaultdict(list)
    with gzip.open(destination / "offscreen.csv.gz", "wt", newline="") as raw:
        writer = None
        for index in (1, 2, 3):
            for layout in ("sdl", "production"):
                with (source / f"{index}-{layout}" / "frames.csv").open() as stream:
                    reader = csv.DictReader(stream)
                    if writer is None:
                        writer = csv.DictWriter(raw, ["run", *reader.fieldnames], lineterminator="\n")
                        writer.writeheader()
                    for row in reader:
                        writer.writerow(dict(run=index, **row))
                        groups[layout, row["case"], row["op"]].append(row)
    with (destination / "scaling.csv").open("w") as out:
        writer = csv.writer(out, lineterminator="\n")
        writer.writerow(("layout", "case", "operation", "samples", "draws_median", "vertices_median",
                         "encode_median_ms", "submit_median_ms", "wait_median_ms", "present_submit_median_ms",
                         "drain_median_ms", "frame_median_ms", "frame_p95_ms", "frame_p99_ms", "frame_max_ms"))
        for key, rows in groups.items():
            metrics = ("draws", "vertices", "encode_ms", "submit_ms", "wait_ms", "compose_ms", "drain_ms")
            writer.writerow((*key, len(rows), *(median(float(r[k]) for r in rows) for k in metrics),
                             *distribution(float(r["frame_ms"]) for r in rows)))
    shutil.copyfile(source / "pixel-checks.csv", destination / "pixel-checks.csv")
    with (source / "window.csv").open("rb") as src, gzip.open(destination / "window.csv.gz", "wb") as out:
        shutil.copyfileobj(src, out)


if __name__ == "__main__":
    collect(Path(sys.argv[1]), Path(sys.argv[2]))
