#!/usr/bin/env python3
"""Check that shadows kept from frame to frame stay right through a day and a night.

Runs the game's demo to four moments - the sun low in the morning, low in the evening, night with the lamps, and
before the sun rises - while the light turns and the characters move, and compares the picture with one whose
shadows are cast anew in every frame. A shadow of something that has moved on, or a lamp's shadow left out, is a
patch of other pixels; a lattice of shadows that begins elsewhere rounds single pixels along their edges another
way, which is allowed. Pictures of other moments and one without lamps have to differ, or the comparison would see
nothing. Needs a GPU.

    tools/compareDay.py build/release/bin/seed-and-sprocket assets/levels/examples/set-in-rock-2.json
"""
import concurrent.futures
import json
import pathlib
import struct
import subprocess
import sys
import tempfile
import zlib

DAY = 20  # seconds for the moving-light trials
FRAMES = 150  # at 60 a second: an eighth of that day, with the demo's pitch and swing in it
MOMENTS = {"morning": .93, "evening": .36, "night": .62, "before sunrise": .84}
KEPT = ["--without", "shadow-steps"]  # (steps move shadows by up to a pixel, which is meant)
ANEW = ["--without", "shadow-steps,shadow-depth,shadow-scale,near-buildings"]
FAR = 8  # of 255: further apart than rounding makes many pixels
ALLOWED = .0005  # of the picture's pixels that far apart


def pixels(path):
    """The rows of an 8-bit PNG without interlacing, as one run of RGB or RGBA bytes."""
    data = path.read_bytes()
    at, packed = 8, b""
    while at < len(data):
        size, kind = struct.unpack(">I4s", data[at:at + 8])
        body = data[at + 8:at + 8 + size]
        if kind == b"IHDR":
            width, height, depth, colour, _, _, laced = struct.unpack(">IIBBBBB", body)
            if depth != 8 or colour not in (2, 6) or laced:
                raise SystemExit(f"{path}: not a picture this can read")
            channels = 3 if colour == 2 else 4
        elif kind == b"IDAT":
            packed += body
        at += size + 12
    raw, stride = zlib.decompress(packed), width * channels
    above, rows = bytes(stride), []
    for y in range(height):
        kind, row = raw[y * (stride + 1)], bytearray(raw[y * (stride + 1) + 1:(y + 1) * (stride + 1)])
        for i in range(stride) if kind else ():
            left = row[i - channels] if i >= channels else 0
            up, corner = above[i], above[i - channels] if i >= channels else 0
            if kind == 4:
                a, b, c = abs(up - corner), abs(left - corner), abs(left + up - 2 * corner)
                add = left if a <= b and a <= c else up if b <= c else corner
            else:
                add = (left, up, (left + up) // 2)[kind - 1]
            row[i] = (row[i] + add) & 255
        rows.append(bytes(row))
        above = row
    return channels, b"".join(rows)


def apart(one, other):
    """The share of pixels further apart than FAR, and the furthest."""
    (channels, a), (_, b) = one, other
    far = furthest = 0
    for at in range(0, len(a), channels):
        if a[at:at + 3] != b[at:at + 3]:
            most = max(abs(p - q) for p, q in zip(a[at:at + 3], b[at:at + 3]))
            far, furthest = far + (most > FAR), max(furthest, most)
    return far / (len(a) / channels), furthest


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    game, level = map(pathlib.Path, sys.argv[1:])
    runs = {(moment, how): (start, options) for moment, start in MOMENTS.items()
            for how, options in (("kept", KEPT), ("anew", ANEW))}
    runs["night", "no lamps"] = (MOMENTS["night"], [*KEPT, "--no-lamps"])

    # A view above the level isolates the sky from the moving characters, a sky without layers from the clouds,
    # which drift at any hour.
    for when in ("early", "late"):
        runs["dawn", when] = (None, ["--focus", "10", "-99", "14", "--backdrop", "sky.json"])

    def draw(label, start, options):
        picture = folder / f"{label[0]}-{label[1]}.png"
        cycle = ["--day", DAY, "--day-start", start] if start is not None else []
        frames = 44 if label == ("dawn", "early") else FRAMES
        options = [folder / part if part == "sky.json" else part for part in options]
        command = [game, level, "--hidden", "--demo", "--size", 640, 360, *cycle,
                   "--frames", frames, "--capture", picture, *options]
        done = subprocess.run([str(part) for part in command], capture_output=True, text=True, timeout=240)
        if done.returncode != 0:
            raise SystemExit(f"{' '.join(map(str, options))}: exit {done.returncode}\n{done.stderr[-2000:]}")
        return pixels(picture)

    with tempfile.TemporaryDirectory() as name, concurrent.futures.ThreadPoolExecutor(3) as pool:
        folder = pathlib.Path(name)
        sky = json.loads((pathlib.Path(__file__).parents[1] / "assets/backdrops/default.json").read_text())
        (folder / "sky.json").write_text(json.dumps(sky | {"layers": []}))
        drawn = dict(zip(runs, pool.map(lambda run: draw(run[0], *run[1]), runs.items())))
    failed = drawn["dawn", "early"] != drawn["dawn", "late"]
    if failed:
        print("the default sky moved during play")
    for moment in MOMENTS:
        share, furthest = apart(drawn[moment, "kept"], drawn[moment, "anew"])
        print(f"{moment}: {100 * share:.4f} % of the pixels over {FAR} of 255 apart, at most {furthest}")
        failed = failed or share > ALLOWED
    for what, other in (("without lamps", ("night", "no lamps")), ("in the evening", ("evening", "kept"))):
        share, _ = apart(drawn["night", "kept"], drawn[other])
        print(f"the night {what}: {100 * share:.1f} %")
        if share < 20 * ALLOWED:
            print("that is the same picture: nothing is compared")
            failed = True
    raise SystemExit(1 if failed else 0)


if __name__ == "__main__":
    main()
