"""Compare exact terrain pixels and profiled Full HD frames with unconditional secondary map reads."""
import csv
import gzip
import shutil
import statistics
import subprocess
import tempfile
from pathlib import Path
from PIL import Image, ImageChops

root=Path(__file__).resolve().parents[1]
build=root/"build/linux-release"
out=root/"docs/n7d/shading"
out.mkdir(parents=True,exist_ok=True)
compiler=next(line.split("=",1)[1] for line in (build/"CMakeCache.txt").read_text().splitlines()
              if line.startswith("GLSLANG_VALIDATOR:FILEPATH="))
rows=[]
with tempfile.TemporaryDirectory(prefix="riot-facies-") as folder:
    temp=Path(folder)
    alternate=Path(shutil.copy2(build/"foundry",temp))
    assets=temp/"assets";assets.mkdir()
    for path in (build/"assets").iterdir():
        if path.name!="geology.frag.spv":
            (assets/path.name).symlink_to(path)
    source=root/"shaders/casting.frag"
    subprocess.run([compiler,"-V","-DTERRAIN_MATERIAL=1","-DTERRAIN_CONDITIONAL_MAPS=1",source,
                    "-o",assets/"geology.frag.spv"],check=True)
    options=["--terrain","--variation","refined","--formation","compact","--rock","golden","--focus","3","0","8"]
    for name,app in (("conditional",alternate),("full",build/"foundry")):
        subprocess.run([app,*options,"--capture",temp/(name+".png")],check=True,capture_output=True)
    a,b=[Image.open(temp/(name+".png")).convert("RGBA") for name in ("conditional","full")]
    assert not any(plane.getbbox() for plane in ImageChops.difference(a,b).split())
    for index,(name,app) in enumerate((("full",build/"foundry"),("conditional",alternate),
                                        ("conditional",alternate),("full",build/"foundry"))):
        raw=temp/"frames.csv"
        subprocess.run([app,*options,"--terrain-benchmark",raw],check=True,capture_output=True)
        (out/f"{index}-{name}.csv.gz").write_bytes(gzip.compress(raw.read_bytes(),mtime=0))
        data=[r for r in csv.DictReader(raw.open()) if r["operation"]=="navigate" and r["pending"]=="0"
              and r["builds"]=="0"]
        assert len(data)>45
        rows.append((index,name,len(data),*[statistics.median(float(r[k]) for r in data)
                                       for k in ("encode_ms","fence_ms","total_ms")]))
with (out/"comparison.csv").open("w") as stream:
    writer=csv.writer(stream,lineterminator="\n")
    writer.writerow(("run","shader","warm_frames","encode_median_ms","fence_median_ms","frame_median_ms"))
    writer.writerows(rows)
(out/"coverage.txt").write_text("Full 1200 x 720 native RGBA captures matched pixel for pixel.\n")
