"""Compare measured native evidence with the integrated, local JavaScript Foundry."""
import argparse
import csv
import json
import os
from pathlib import Path
import subprocess
import sys


def point(value):
    """Use a tenth of a micrometre for cross-runtime geometric comparisons."""
    x, y = (value["x"], value["y"]) if isinstance(value, dict) else value
    return round(x, 7), round(y, 7)


def segment(points):
    return tuple(point(value) for value in points)


def openings(segments):
    # A zero-width contact can split one free interval in the reference. Compare the
    # actual set of open lengths at each station, independent of its subdivision.
    rows = []
    for a, b in map(segment, segments):
        axis = int(a[0] == b[0])
        rows.append((axis, a[1 - axis], min(a[axis], b[axis]), max(a[axis], b[axis])))
    merged = []
    for axis, station, left, right in sorted(rows):
        if merged and merged[-1][:2] == (axis, station) and left <= merged[-1][3]:
            merged[-1] = (axis, station, merged[-1][2], max(right, merged[-1][3]))
        else:
            merged.append((axis, station, left, right))
    return tuple(merged)


def measurable(face):
    # A legacy column outside the tread span may have an undefined upper endpoint.
    # Count these exclusions in the results so missing evidence is visible.
    return all(p["x"] is not None and p["y"] is not None for p in face["segment"])


def mount(owner, layer, role, line, normal, reach):
    return owner, layer, role, segment(line), point(normal), None if reach is None else round(reach, 7)


climate = ("skyExposure", "rainExposure", "windExposure", "naturalLightPotential")


def reference_evidence(report):
    regions = {}
    for r in report["regions"]:
        env = r["environment"]
        regions[r["id"]] = (
            r["spatialType"], r["floorId"] or "", r["ceilingId"] or "",
            r["enclosure"]["visual"], r["enclosure"]["environmental"],
            *(env[key] for key in climate),
            *(round(env["horizontalOpenness"][side]["openHeightM"], 7) for side in ("left", "right")),
            tuple(sorted(r["neighboringRegions"])),
        )
    mounts = sorted(
        mount(f["ownerId"], f["layer"], f["uses"][0], f["segment"], f["normal"], f["clearanceAtMidpointM"])
        for f in report["mountingSurfaces"] if measurable(f)
    )
    growth = sorted(
        (s["rootSurfaceId"], tuple(round(s["growthSpace"][k], 7) for k in ("left", "right", "top", "bottom")),
         tuple(s["compatiblePlantTypes"]))
        for s in report["growthSites"]
    )
    conflicts = sorted((c["objectId"], c["ownerId"], c["code"], c.get("planned", False))
                       for c in report["conflicts"])
    return evidence(report, regions, mounts, growth, conflicts)


def native_evidence(report):
    regions = {}
    for r in report["regions"]:
        regions[r["id"]] = (
            r["spatialType"], r["floor"], r["ceiling"], r["visual"], r["shelter"],
            *(r[key] for key in climate), round(r["leftOpeningM"], 7), round(r["rightOpeningM"], 7),
            tuple(sorted(r["neighbors"])),
        )
    mounts = sorted(mount(f["owner"], f["layer"], f["use"], f["segment"], f["normal"], f["clearanceM"])
                    for f in report["mountingSurfaces"])
    growth = sorted((s["owner"], tuple(round(v, 7) for v in s["bounds"]), tuple(s["compatible"]))
                    for s in report["growthSites"])
    conflicts = sorted((c["object"], c["reservation"], c["code"], c["planned"]) for c in report["conflicts"])
    return evidence(report, regions, mounts, growth, conflicts)


def clearance_bands(report):
    # Survey partitions may contain extra stations on one straight deck. Merge adjoining
    # trapezoids only when both upper and lower edges continue along the same line.
    def aligned(a, middle, b):
        t = (middle[0] - a[0]) / (b[0] - a[0])
        return abs(a[1] + (b[1] - a[1]) * t - middle[1]) <= 2e-7

    pieces = []
    for record in report["reservedSpaces"]:
        if "polygon" not in record:
            continue
        owner = record.get("owner")
        if owner is None:
            # The reference nests the measured region key inside the clearance identifier.
            region = json.loads(record["id"])[1]
            owner = json.loads(region)[1]
        pieces.append((owner, segment(record["polygon"])))
    merged = []
    for owner, (a, b, c, d) in sorted(pieces):
        if merged and merged[-1][0] == owner:
            p, q, r, s = merged[-1][1]
            if q == a and r == d and b[0] > p[0] and aligned(p, q, b) and aligned(s, r, c):
                merged[-1] = owner, (p, b, c, s)
                continue
        merged.append((owner, (a, b, c, d)))
    return merged


def evidence(report, regions, mounts, growth, conflicts):
    transitions = sorted((t["from"], t["to"], openings(t["openings"])) for t in report["transitionSuggestions"])
    clearance = clearance_bands(report)
    return dict(regions=regions, mounts=mounts, growth=growth, transitions=transitions,
                conflicts=conflicts, tread_bands=clearance)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--node", required=True, help="Compatible Node or Electron executable")
    parser.add_argument("probe", type=Path)
    parser.add_argument("documents", nargs="*", type=Path)
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    documents = args.documents or sorted((root / "assets/examples").glob("*.json"))
    writer = csv.writer(sys.stdout, lineterminator="\n")
    failed = False
    for index, document in enumerate(documents):
        raw = json.loads(subprocess.check_output(
            [args.node, root / "tools/spatial-reference.cjs", "--project", document],
            env={**os.environ, "ELECTRON_RUN_AS_NODE": "1"},
        ))
        wanted = reference_evidence(raw)
        actual = native_evidence(json.loads(subprocess.check_output([args.probe, "--report", document])))
        differences = [key for key in wanted if wanted[key] != actual[key]]
        invalid = sum(not measurable(f) for f in raw["mountingSurfaces"])
        if index == 0:
            writer.writerow(("document", *actual, "reference_invalid_mounts", "differences"))
        writer.writerow((document.stem, *(len(v) for v in actual.values()), invalid, ",".join(differences)))
        failed |= bool(differences)
    return int(failed)


if __name__ == "__main__":
    sys.exit(main())
