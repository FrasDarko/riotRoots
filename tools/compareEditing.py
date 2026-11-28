"""Summarize paired N4/N5 measurements and compare every decoded before/after RGB pixel."""
from pathlib import Path
import argparse
import csv
import gzip
import hashlib
import math
from statistics import median

from PIL import Image, ImageChops


def summarize(values):
    ordered = sorted(values)
    rank = lambda fraction: ordered[math.ceil(len(ordered)*fraction)-1]
    return len(ordered), median(ordered), rank(.95), rank(.99), ordered[-1]


def rows(path, destination):
    raw = path.read_bytes()
    (destination / ((path.parent.name + "-" if path.name == "frames.csv" else "") + path.name + ".gz")).write_bytes(gzip.compress(raw,mtime=0))
    return list(csv.DictReader(raw.decode().splitlines()))


def distribution(writer, version, case, group, samples, omit):
    for metric in sorted(samples[0].keys() - omit):
        writer.writerow([version,case,group,metric,*summarize([float(row[metric]) for row in samples])])


def write_report(source,destination):
    with (destination/"distributions.csv").open("w") as file:
        writer=csv.writer(file,lineterminator="\n")
        writer.writerow(["version","case","population","metric","count","median","p95","p99","maximum"])
        paired=[]
        for version in ("before","after"):
            frames=rows(source/version/"frames.csv",destination)
            paired.append(frames)
            for case,enabled in sorted({(f["case"],f["enabled"]) for f in frames}):
                scene=[f for f in frames if (f["case"],f["enabled"])==(case,enabled)]
                groups={"cold":scene[:1],"warm":scene[1:],"local edit":[f for f in scene[1:] if f["edit"]=="1"]}
                for group,samples in groups.items():
                    distribution(writer,version,case+"-"+enabled,group,samples,{"case","index","edit","enabled"})
            pacing=rows(source / ("n4-"+version+".csv"),destination)
            for group,samples in [("cold",pacing[:1]),("warm",pacing[1:])]:
                distribution(writer,version,"n4-window",group,samples,{"frame"})
        assert len(paired[0])==len(paired[1])==726
        for before,after in zip(*paired):
            for key in ("case","index","enabled","edit","draws","vertices","mesh_build","primary","roof_build"):
                assert before[key]==after[key],(key,before,after)
    with (destination/"pixels.csv").open("w") as file:
        writer=csv.writer(file,lineterminator="\n")
        writer.writerow(["frame","width","height","different_pixels","before_rgb_sha256","after_rgb_sha256"])
        names=sorted((source/"pixels-before").glob("*.png"))
        assert len(names)==28
        for path in names:
            original=Image.open(path).convert("RGB")
            revised=Image.open(source/"pixels-after"/path.name).convert("RGB")
            assert original.size==revised.size
            delta=ImageChops.difference(original,revised)
            different=sum(pixel!=(0,0,0) for pixel in delta.getdata()) if delta.getbbox() else 0
            writer.writerow([path.name,*original.size,different,
                             hashlib.sha256(original.tobytes()).hexdigest(),
                             hashlib.sha256(revised.tobytes()).hexdigest()])
            assert different==0,path.name


if __name__=="__main__":
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source",type=Path)
    parser.add_argument("destination",type=Path)
    args=parser.parse_args()
    destination=args.destination
    destination.mkdir(parents=True,exist_ok=True)
    write_report(args.source,destination)
