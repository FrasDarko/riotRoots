#!/usr/bin/env bash
# Use the source-order control and shipping layout on one physical device, with separate capture runs.
set -euo pipefail
project_dir=$(cd "$(dirname "$0")/.." && pwd)
out=${1:?Supply a results directory}
mkdir -p "$out"
export SDL_VIDEO_DRIVER=x11
for layout in sdl production; do
    "$project_dir/build/linux-release/backend_probe" "$layout" "$out/images-$layout" 1 capture
done
python3 - "$out" <<'PY'
from pathlib import Path
import sys
from PIL import Image, ImageChops
root = Path(sys.argv[1])
images = sorted((root / "images-sdl").glob("*.png"))
if len(images) < 19:
    raise ValueError("Missing baseline captures")
with (root / "pixel-checks.csv").open("w") as report:
    report.write("image,pixels,changed_rgba_pixels\n")
    for path in images:
        left = Image.open(path).convert("RGBA")
        right = Image.open(root / "images-production" / path.name).convert("RGBA")
        if left.size != right.size or any(channel.getbbox() for channel in ImageChops.difference(left, right).split()):
            raise ValueError(f"Production changed pixels in {path.name}")
        report.write(f"{path.stem},{left.width * left.height},0\n")
PY
for round in 1 2 3; do
    order=(sdl production)
    if [[ $round == 2 ]]; then order=(production sdl); fi
    for layout in "${order[@]}"; do
        "$project_dir/build/linux-release/backend_probe" "$layout" "$out/$round-$layout" 100
    done
done
"$project_dir/build/linux-release/window_pacing" "$out/window.csv" 3600
