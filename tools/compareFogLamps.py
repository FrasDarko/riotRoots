#!/usr/bin/env python3
"""Verify R-HRC lighting around every lamp with the player at either end of a wide view."""
import json
import pathlib
import subprocess
import sys
import tempfile

from compareDay import pixels


def render(level, player):
    path = level.with_suffix(".png")
    # The far layers stand where play begins, so they would differ behind the lamps: a sky alone.
    backdrop = level.with_name("sky.json")
    scene = json.loads((pathlib.Path(__file__).parents[1] / "assets/backdrops/default.json").read_text())
    backdrop.write_text(json.dumps(scene | {"layers": []}))
    subprocess.run([sys.argv[1], str(level), "--demo", "--hidden", "--sync", "--frames", "12",
                    "--size", "800", "500", "--focus", "24", "-7", "48", "--day-start", ".72",
                    "--spawn", str(player), "-.25", "--crawler-spawn", "24", "-.25",
                    "--backdrop", str(backdrop), "--fog", ".3",
                    "--aether-shadows", "rhrc", "--capture", str(path)], check=True)
    return pixels(path)


def sample(image, x, y, channel):
    # At 50 pixels per 3 m, this ring excludes the emitter dot and the entire 10 cm surface light.
    channels, data = image
    ring = [data[((y + j) * 800 + x + i) * channels + channel]
            for j in range(-10, 11) for i in range(-10, 11)
            if 36 <= i * i + j * j <= 100 and 0 <= x + i < 800]
    return sum(ring) / len(ring)


if __name__ == "__main__":
    scene = json.loads(pathlib.Path(sys.argv[2]).read_text())
    # An open volume above the actors. Neighbours have different colours.
    del scene["buildingsV1"], scene["interiorsV1"]
    scene["terrain"]["curves"] = [dict(id="floor", points=[dict(x=-10, y=0), dict(x=58, y=0)])]
    # Keep the 16 by 4 lighting fixture independent of the playable scene.
    lamps = scene["atmosphereV1"]["lamps"] = [
        dict(id=f"probe-{i}", radiusM=.09) for i in range(64)]
    probes = []
    for k, lamp in enumerate(lamps):
        column, row = divmod(k, 4)
        channel = (column + row) % 3
        lamp.update(x=1.5 + 3 * column, y=-4 - 3 * row, reachM=.1, strength=3,
                    colour=[int(c == channel) for c in range(3)])
        probes.append((25 + 50 * column, 300 - 50 * row, channel))
    # One lamp beyond the left edge still lights fog within the simulation margin.
    lamps.append(dict(lamps[0], id="margin", x=-.6, y=-17, strength=6))
    probes.append((0, 83, 0))
    with tempfile.TemporaryDirectory() as folder:
        level = pathlib.Path(folder) / "lamps.json"
        level.write_text(json.dumps(scene))
        left = render(level, 3)
        right = render(level, 45)
        for lamp in lamps:
            lamp["strength"] = 0
        level.write_text(json.dumps(scene))
        dark = render(level, 3)
        gains, changes = [], []
        for index, probe in enumerate(probes):
            a, b, base = (sample(image, *probe) for image in (left, right, dark))
            gains.append(min(a, b) - base)
            changes.append(abs(a - b))
            if gains[-1] < 55 or changes[-1] > 5:
                raise SystemExit(f"{lamps[index]['id']} fog: left {a:.2f}, right {b:.2f}, off {base:.2f}")
        print(f"Fog at {len(probes)} probes, minimum gain {min(gains):.2f}, "
              f"largest change with player position {max(changes):.2f}")
