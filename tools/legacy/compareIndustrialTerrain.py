"""Compare two native Release backend probes on the same industrial workloads and device."""
import argparse
import csv
import gzip
import hashlib
import statistics
import subprocess
import tempfile
from pathlib import Path

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("before", type=Path, help="Earlier backend_probe executable")
parser.add_argument("after", type=Path, help="Revised backend_probe executable")
parser.add_argument("output", type=Path)
parser.add_argument("--samples", type=int, default=40)
parser.add_argument("--images", action="store_true", help="Also compare decoded RGBA verification captures")
args = parser.parse_args()
args.output.mkdir(parents=True, exist_ok=True)
groups = {}
workload = None
counts = ("width", "height", "total", "visible", "draws", "vertices", "chunk_tests",
          "chunk_bytes", "mesh_bytes", "map_bytes", "target_bytes", "builds", "uploads")

# Alternate order so that neither revision owns both coldest or both middle rounds.
for index, (label, binary) in enumerate((("before", args.before), ("after", args.after),
                                         ("after", args.after), ("before", args.before))):
    with tempfile.TemporaryDirectory(prefix="riot-industrial-") as folder:
        subprocess.run([binary.resolve(), "production", folder, str(args.samples)], check=True)
        file = Path(folder) / "frames.csv"
        (args.output / f"paired-{index}-{label}.csv.gz").write_bytes(gzip.compress(file.read_bytes(), mtime=0))
        with file.open() as stream:
            rows = list(csv.DictReader(stream))
    counters = {(r["case"], r["op"], r["index"]): tuple(r[c] for c in counts) for r in rows}
    if workload is None:
        workload = counters
    elif workload != counters:
        raise RuntimeError("Industrial visibility, draw, upload or memory counters differ between runs")
    for row in rows:
        if row["op"] != "first":
            groups.setdefault((row["case"], row["op"], label), []).append(row)

fields = ("frame_ms", "encode_ms", "wait_ms")
with (args.output / "paired-summary.csv").open("w") as stream:
    writer = csv.writer(stream, lineterminator="\n")
    writer.writerow(("case", "operation", "revision", "count", *("median_" + field for field in fields)))
    for (case, operation, label), frames in sorted(groups.items()):
        writer.writerow((case, operation, label, len(frames),
                         *(statistics.median(float(r[f]) for r in frames) for f in fields)))

if args.images:
    from PIL import Image

    # Capture separately so verification readbacks never contaminate the timing trials.
    def imageDigests(binary):
        results = {}
        with tempfile.TemporaryDirectory(prefix="riot-industrial-images-") as folder:
            subprocess.run([binary.resolve(), "production", folder, "3", "capture"], check=True)
            for path in sorted(Path(folder).glob("*.png")):
                with Image.open(path) as image:
                    results[path.name] = (*image.size, hashlib.sha256(image.convert("RGBA").tobytes()).hexdigest())
        return results

    original = imageDigests(args.before)
    revised = imageDigests(args.after)
    if not original or original != revised:
        raise RuntimeError("Industrial native RGBA captures differ between revisions")
    with (args.output / "pixels.csv").open("w") as stream:
        writer = csv.writer(stream, lineterminator="\n")
        writer.writerow(("capture", "width", "height", "matching_rgba_sha256"))
        writer.writerows((name, *result) for name, result in original.items())
