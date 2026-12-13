"""Check staged source bytes and normalized C mounting data against the locked Foundry Git objects."""
import json
from pathlib import Path
import struct
import subprocess
import sys

revision = "11a1acfaef16ef4816ae8a87f8e79a50e2df77b1"
native = Path(__file__).resolve().parents[1]
assets = native / "assets" / "materials"
reference = Path(sys.argv[1]) if len(sys.argv) > 1 else native.parent / "Kovnica"


def original(name):
    return subprocess.check_output(["git", "-C", reference, "show", f"{revision}:{name}"])


registration = json.loads(original("assets/revizija-profili/registracija.json"))
catalog = json.loads((assets / "catalog.json").read_text())
checked = set()
for material in catalog["materials"]:
    identity = material["id"]
    if identity in registration:
        for key in ("sizeM", "pivot", "capM", "repeat", "boltsUV", "masterPx"):
            if material[key] != registration[identity].get(key, 0 if key == "capM" else []):
                raise ValueError(f"Registration mismatch for {identity}.{key}")
    for name in material["maps"].values():
        checked.add(name)
        folder = "assets/organika-m01-m06/cast-steel" if identity == "cast-steel" else "assets/profili-c/mape"
        if identity in ("hall-wall", "hall-reveal", "hall-plinth"):
            folder = "assets/organika-m07-m10"
        data = (assets / name).read_bytes()
        if data != original(f"{folder}/{name}"):
            raise ValueError(f"Changed source bytes for {name}")
        if struct.unpack(">II", data[16:24]) != tuple(material["masterPx"]):
            raise ValueError(f"Unexpected PNG dimensions in {name}")
        if identity == "brass-lip" and data != original(f"assets/mjedeni-obrubi/burnished/{name}"):
            raise ValueError(f"The C set and brushed brass source disagree for {name}")
if checked != {path.name for path in assets.glob("*.png")}:
    raise ValueError("Unregistered map in the native material folder")
print(f"{len(checked)} registered PNG files match locked source bytes")
