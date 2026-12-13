"""Summarize native geometry and mixed-frame benchmarks or verify locked industrial pixels."""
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
parser.add_argument("mode", choices=("summarize", "industrial", "composition", "planning", "strokes", "mixed", "rooms", "supports"))
parser.add_argument("source", type=Path)
parser.add_argument("--output", type=Path, help="Directory for verification results.")
args = parser.parse_args()
if args.output:
    output = args.output
elif args.mode == "composition":
    output = root / "docs/g3-g5/measurements"
elif args.mode == "supports":
    output = root / "docs/n6-2-1/measurements"
elif args.mode == "rooms":
    output = root / "docs/n6-2/measurements"
elif args.mode == "mixed":
    output = root / "docs/g8/measurements"
elif args.mode == "planning":
    output = root / "docs/g6-g7/measurements"
elif args.mode == "strokes":
    output = root / "docs/g9/measurements"
output.mkdir(parents=True, exist_ok=True)

def distribution(values):
    ordered = sorted(map(float, values))
    percentiles = [ordered[math.ceil(len(ordered) * q) - 1] for q in (.95, .99)]
    return (statistics.median(ordered), *percentiles, ordered[-1])


if args.mode in ("composition", "planning", "strokes"):
    groups = defaultdict(list)
    with args.source.open() as stream:
        for row in csv.DictReader(stream):
            groups[row["study"], row["action"]].append(row)
    expected_groups = {"composition": 18, "planning": 27, "strokes": 24}
    if len(groups) != expected_groups[args.mode] or any(len(rows) != 101 for rows in groups.values()):
        raise ValueError("Expected 101 samples for each of three operations on each study")
    with (output / "summary.csv").open("w") as stream:
        writer = csv.writer(stream, lineterminator="\n")
        writer.writerow(("study", "action", "samples", "median_us", "p95_us", "p99_us", "max_us"))
        for (study, action), rows in sorted(groups.items()):
            writer.writerow((study, action, len(rows), *distribution(r["generation_us"] for r in rows)))
elif args.mode == "rooms":
    groups = defaultdict(list)
    with args.source.open() as stream:
        for row in csv.DictReader(stream):
            groups[row["layout"]].append(row)
    if set(groups) != {"hall", "switchhouse", "embedded"} or any(len(rows) != 101 for rows in groups.values()):
        raise ValueError("Expected 101 cold generations and 101 local edits on each room benchmark")
    with (output / "generation-summary.csv").open("w") as stream:
        writer = csv.writer(stream, lineterminator="\n")
        writer.writerow(("layout", "metric", "samples", "median", "p95", "p99", "max"))
        for name, rows in sorted(groups.items()):
            if any(int(row["changed_sites"]) != 1 or int(row["reshape_changed_sites"]) != 1
                   or int(row["changed_rock_owners"]) != int(name == "embedded") for row in rows):
                raise ValueError("Unexpected local invalidation in " + name)
            for metric in ("fresh_ms", "local_edit_ms", "reshape_ms", "changed_sites", "reused_sites",
                           "reshape_changed_sites", "changed_rock_owners"):
                writer.writerow((name, metric, len(rows), *distribution(row[metric] for row in rows)))
elif args.mode == "mixed":
    with args.source.open() as stream:
        frames = list(csv.DictReader(stream))
    warm = [r for r in frames if int(r["frame"]) > 0]
    editing = [r for r in warm if int(r["generated"])]
    waiting = [r for r in warm if int(r["frame"]) % 60 == 30]
    moving = [r for r in warm if r not in editing and r not in waiting]
    if not editing or not waiting or any(int(r["generated"]) != 1 for r in editing):
        raise ValueError("Expected committed local edits and explicitly synchronized frames")
    with (output / "pacing-summary.csv").open("w") as stream:
        writer = csv.writer(stream, lineterminator="\n")
        writer.writerow(("operation", "metric", "samples", "median", "p95", "p99", "max"))
        for operation, samples, fields in (
            ("navigation", moving, ("frame_ms","draw_ms","present_ms","visible","draws","vertices","builds","uploads")),
            ("local edit", editing, ("edit_ms","generated","builds","frame_ms")),
            ("synchronized", waiting, ("wait_ms","encode_ms","submit_ms")),
            ("all frames", frames, ("mesh_bytes","map_bytes","target_bytes","peak_rss_kib")),
        ):
            for field in fields:
                writer.writerow((operation, field, len(samples), *distribution(row[field] for row in samples)))
elif args.mode == "supports":
    groups = defaultdict(list)
    with args.source.open() as stream:
        for row in csv.DictReader(stream):
            groups[row["operation"]].append(row)
    if set(groups) != {"skin", "reshape"} or any(len(rows) != 101 for rows in groups.values()):
        raise ValueError("Expected 101 skin changes and 101 deck edits")
    if any(int(row["generated_islands"]) or int(row["generated_sites"]) for row in groups["skin"]):
        raise ValueError("A finish change rebuilt authoritative geometry")
    with (output / "supports-summary.csv").open("w") as stream:
        writer = csv.writer(stream, lineterminator="\n")
        writer.writerow(("operation", "metric", "samples", "median", "p95", "p99", "max"))
        for operation, rows in groups.items():
            for field in ("elapsed_ms", "generated_islands", "generated_sites", "branches", "columns"):
                writer.writerow((operation, field, len(rows), *distribution(row[field] for row in rows)))
elif args.mode == "industrial":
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
                values = [float(row[metric]) for row in rows]
                writer.writerow((("independent", "width", "blend")[method], count, operation, metric,
                                 len(values), *distribution(values)))
