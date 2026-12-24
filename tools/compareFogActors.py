#!/usr/bin/env python3
"""Verify that each character casts a visible shadow into fog outside its silhouette."""
import pathlib
import subprocess
import sys
import tempfile

from compareDay import pixels


def render(path, *options, pan=None):
    camera = ["--focus", "24.5", "-1.15", "9", "--solo-lamp"] if pan is None else [
        "--focus", str(pan), "-1.5", "12", "--fog", "0"]
    subprocess.run([sys.argv[1], sys.argv[2], "--demo", "--hidden", "--sync", "--frames", "28",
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
