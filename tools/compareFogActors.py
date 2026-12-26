#!/usr/bin/env python3
"""Verify that each character casts a visible shadow into fog outside its silhouette."""
import json
import pathlib
import subprocess
import sys
import tempfile

from compareDay import pixels


def render(path, *options, pan=None):
    camera = ["--focus", "24.5", "-1.15", "9", "--solo-lamp"] if pan is None else [
        "--focus", str(pan), "-1.5", "12", "--fog", "0"]
    subprocess.run([sys.argv[1], str(path.with_name("lantern-hall.json")), "--demo", "--hidden", "--sync", "--frames", "28",
                    "--size", "800", "450", "--day-start", ".72", "--spawn", "23", "-.25",
                    "--crawler-spawn", "26", "-.25", *camera,
                    "--aether-shadows", "rhrc", "--capture", str(path), *options],
                   check=True)
    return pixels(path)


def light(image, bounds):
    channels, data = image
    left, top, right, bottom = bounds
    total = 0
    for y in range(top, bottom):
        for x in range(left, right):
            i = (800 * y + x) * channels
            total += sum(data[i:i + 3])
    return total / (3 * (right - left) * (bottom - top))


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as folder:
        # Recreate the lamp stress case in a small enclosed room. Keep the demo moonlit.
        scene = json.loads(pathlib.Path(sys.argv[2]).read_text())
        scene["terrain"]["curves"] = [dict(id="floor", points=[dict(x=-4, y=0), dict(x=52, y=0)])]
        scene.pop("interiorsV1", None)  # only the lamps below
        scene["buildingsV1"] = dict(rooms=[dict(id="room", left=0, right=48, top=-9, bottom=0)])
        lamps = scene["atmosphereV1"]["lamps"] = [
            dict(id=f"test-{i}", x=1.5 + 3 * (i // 4), y=-1.5 - 2 * (i % 4),
                 colour=[.3, .65, 1], strength=.25, radiusM=.09, reachM=4.8)
            for i in range(64)]
        lamps[32].update(x=24.5, y=-1.05, colour=[1, .72, .36], strength=7.5, radiusM=.08, reachM=6.5)
        (pathlib.Path(folder) / "lantern-hall.json").write_text(json.dumps(scene))
        # The old nearest-four selection dropped the strongest lamp here. A 6 cm pan
        # moves the image by four pixels. Compare the same lit wall, without fog.
        left = render(pathlib.Path(folder) / "left.png", pan=21.96)
        right = render(pathlib.Path(folder) / "right.png", pan=22.02)
        before = light(left, (494, 202, 604, 291))
        after = light(right, (490, 202, 600, 291))
        print(f"Wall under the central lamp during pan: {before:.2f} to {after:.2f}")
        if min(before, after) < 70 or abs(before - after) > 10:
            raise SystemExit("A visible lamp stopped lighting the wall during the pan")
        shadow = render(pathlib.Path(folder) / "shadow.png")
        clear = render(pathlib.Path(folder) / "clear.png", "--no-fog-actors")
        # Same geometry and surface lighting in both images. Only the optical capsules change.
        for actor, region in [("batter", (75, 150, 260, 282)), ("crawler", (615, 233, 725, 287))]:
            loss = light(clear, region) - light(shadow, region)
            print(f"{actor} shadow darkens the fog by {loss:.2f} levels")
            if loss < 4:
                raise SystemExit(f"Missing R-HRC shadow behind the {actor}")
