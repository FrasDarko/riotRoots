"""Run a real PNG replacement and fallback in an isolated native GPU material directory."""
import argparse
import json
from pathlib import Path
import subprocess
import tempfile
from PIL import Image

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("output", type=Path)
args = parser.parse_args()
root = Path(__file__).resolve().parents[1]
binary = root / "build/linux-release/window_pacing"
assets = binary.parent / "assets"
args.output.mkdir(parents=True, exist_ok=True)
with tempfile.TemporaryDirectory(prefix="foundry-skin-test-") as folder:
    fixture = Path(folder)
    material = fixture / "materials"
    (material / "skins").mkdir(parents=True)
    for shader in assets.glob("*.spv"):
        (fixture / shader.name).symlink_to(shader)
    for entry in (assets / "materials").iterdir():
        if entry.name != "skins":
            (material / entry.name).symlink_to(entry)
    for skin in (assets / "materials/skins").glob("*.json"):
        (material / "skins" / skin.name).symlink_to(skin)
    # Deliberately distinct eight-pixel swatches are test inputs and never enter the artistic catalog.
    Image.new("RGBA",(8,8),(96,144,191,255)).save(material / "test-pigment.png")
    Image.new("RGBA",(8,8),(173,96,49,255)).save(fixture / "alternate.png")
    definition = {"id":"reload-fixture","label":"Reload test","version":1,
                  "roles":{"rear":{"material":"hall-wall","masterPx":[8,8],
                                   "maps":{"albedo":"test-pigment.png"}}}}
    (material / "skins/reload-fixture.json").write_text(json.dumps(definition))
    with (args.output / "reload.log").open("w") as log:
        subprocess.run([binary, args.output/"reload-frames.csv","6",
                        root/"assets/examples/n62-workshop.json", fixture],stdout=log,stderr=subprocess.STDOUT,check=True)
