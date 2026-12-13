"""Capture matched terrain comparisons from the release Foundry. Preserve original PNGs and device logs."""
import argparse
import csv
import math
import statistics
import subprocess
from pathlib import Path
from PIL import Image, ImageChops, ImageDraw, ImageStat
import tempfile

root = Path(__file__).resolve().parents[1]
app = root / "build/linux-release/foundry"
parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("phase", choices=("n7c","n7d"))
parser.add_argument("--extent-only",action="store_true",help="Render the full geological depth comparison and kilometre-bank views.")
args = parser.parse_args()
out = root / "docs" / args.phase
images = out / "images"
images.mkdir(parents=True, exist_ok=True)
log = []
entries = []
overview = (29.6, 5, 74)


def invoke(arguments):
    result = subprocess.run([app, *map(str, arguments)], check=True, capture_output=True, text=True)
    log.append(" ".join(map(str, arguments)) + "\n" + result.stderr.strip())
    assert "GPU: vulkan" in result.stderr, result.stderr


def capture(label, style, focus, *, source="land", seed=37, extra=(), depth="adaptive", study="refined",
            view="clean"):
    target = images / (label + ".png")
    invoke(["--terrain-file", root / "assets/terrain" / (source + ".json"), "--formation", style,
            "--variation", study, "--depth", depth, "--seed", seed, "--view", view, "--focus", *focus,
            *extra, "--capture", target])
    with Image.open(target) as frame:
        assert frame.size == (1200, 720)
    entries.append((label, style, source, seed, focus, view))


def sheet(labels, target):
    board = Image.new("RGB", (960, math.ceil(len(labels) / 2) * 316), "#21272a")
    draw = ImageDraw.Draw(board)
    for index, label in enumerate(labels):
        x, y = index % 2 * 480, index // 2 * 316
        with Image.open(images / (label + ".png")) as frame:
            board.paste(frame.convert("RGB").resize((480, 288), Image.LANCZOS), (x, y))
        draw.text((x+8,y+293),label.replace("-", " "),fill="white")
    board.save(out / target)


def frameRun(label, style, source, focus, extra=(), fixture=None):
    path = out / (label + "-frames.csv")
    fixture = fixture or root / "assets/terrain" / (source + ".json")
    command=["--terrain-file",fixture,"--variation","refined","--formation",style,"--view","clean","--focus",*focus,*extra,
             "--terrain-benchmark",path]
    if args.phase=="n7d":
        result=subprocess.run(["/usr/bin/time","-f","%M","-o",out/(label+"-rss-kib.txt"),app,
                              *map(str,command)],capture_output=True,check=True,text=True)
        assert "GPU: vulkan" in result.stderr
        log.append(" ".join(map(str,command))+"\n"+result.stderr.strip())
    else:
        invoke(command)
    with path.open() as stream:
        samples = list(csv.DictReader(stream))
    assert (len(samples) >= 122 if args.phase=="n7d" else len(samples)==121) and all((r["width"],r["height"]) == ("1920","1080") for r in samples)
    return samples


def geometryStudy():
    for name, focus in (("overview",overview), ("crossing",(11,1,24)), ("slope",(8,-.4,9))):
        for mode in ("n7b", "none", "minimal", "moderate", "adaptive"):
            capture(name + "-" + mode,"bridges",focus,study="adaptive" if mode=="n7b" else "refined",
                    depth="none" if mode=="n7b" else mode,
                    extra=("--no-proxy",) if mode in ("none","n7b") else ())
    for label, style, src, seed, focus in (
        ("fork","branched","needles",37,(0,-6,24)), ("cantilever","mixed","needles",7,(-4,-8,17)),
        ("arch","mixed","land",37,(11,5,23)), ("cavern","cavernous","land",7,(12,5,26)),
        ("cliff","compact","rift",37,(13,7,22)), ("shelf","branched","needles",37,(-4.2,-9.5,8)),
        ("chamber-floor","compact","shelter",37,(0,3,13)), ("flat","compact","land",37,(3,0,8)), ("rift","bridges","rift",37,(0,.8,42))):
        capture(label,style,focus,source=src,seed=seed)
        if label in ("fork","cantilever","rift","flat"):
            capture(label+"-diagnostic",style,focus,source=src,seed=seed,view="diagnostic")
    capture("neutral-collision","bridges",(0,.8,42),source="rift",view="collision")
    # Pixel parity applies to the rock canvas above the original versioned footer.
    with Image.open(images / "overview-n7b.png") as new, Image.open(root / "docs/n7b/images/study-adaptive.png") as old:
        crop=(0,0,new.width,new.height-30)
        assert ImageChops.difference(old.convert("RGB").crop(crop),new.convert("RGB").crop(crop)).getbbox() is None
    sheet(["overview-n7b","overview-none","crossing-minimal","crossing-adaptive","slope-moderate","slope-adaptive"],
          "comparison.jpg")
    rows=[]
    for name,style,source,focus in (("bank","compact","land",overview),("junction","branched","needles",(0,-6,24)),
                                   ("span","bridges","rift",(0,.8,42))):
        samples=frameRun(name,style,source,focus)
        for field in ("draw_ms","present_ms","total_ms","vertices"):
            values=sorted(float(s[field]) for s in samples[1:])
            rows.append((name,field,len(values),statistics.median(values),values[113],values[118],values[-1]))
    with (out/"frame-distributions.csv").open("w") as stream:
        writer=csv.writer(stream,lineterminator="\n")
        writer.writerow(("scene","metric","n","median","p95","p99","max"))
        writer.writerows(rows)
    (out / "capture.log").write_text("\n".join(log)+"\n")
    (out / "GALLERY.md").write_text("# Native terrain gallery · "+args.phase.upper()+"\n\n"
        "Original 1200 × 720 Foundry captures. Focus lists centre X, centre Y and visible width in metres. "
        "Depth and silhouette comparisons use matching cameras. Blue and rose in diagnostics mark rear relief "
        "and the front edge. Gold marks authored contact, teal marks supports and orange marks reservations "
        "and bearing witnesses. The neutral figure is 1.75 m tall.\n\n![Matched views](comparison.jpg)\n\n"
        "| Capture | Formation | Source | Seed | Focus (m) | View |\n|---|---|---|---:|---|---|\n"
        +"".join(f"| [{label}](images/{label}.png) | {style} | {source} | {seed} | {focus} | {view} |\n"
                 for label,style,source,seed,focus,view in entries))

def wholeFormation():
    # This wider matched camera includes the finite underground toes of the banks.
    # The 74 m study deliberately shows their relationship to a normal gameplay horizon.
    whole=(29.6,21,155)
    for label,study,depth,view in (("n7b","adaptive","none","clean"),("refined","refined","none","clean"),
        ("minimal","refined","minimal","clean"),("moderate","refined","moderate","clean"),
        ("adaptive","refined","adaptive","clean"),("painted","refined","adaptive","painted")):
        capture("extent-"+label,"bridges",whole,study=study,depth=depth,view=view)
    with tempfile.TemporaryDirectory(prefix="riot-bank-") as temp:
        fixture=Path(temp)/"bank.json"
        subprocess.run([app.parent/"terrain_probe","--write-workload","long",root/"assets/terrain/land.json",fixture],check=True)
        for label,width in (("overview",1380),("detail",26)):
            invoke(["--terrain-file",fixture,"--variation","refined","--formation","mixed","--rock","mineral","--focus",640,2,width,
                    "--capture",images/("long-"+label+".png")])
    sheet(["extent-n7b","extent-refined","extent-minimal","extent-moderate","extent-adaptive","extent-painted"],
          "extent.jpg")
    (out/"FULL-EXTENT.md").write_text("# Complete geological extent\n\n"
        "All six native views use the same ten authored routes, seed 37, Natural Bridges and a 155 m wide camera "
        "centred at (29.6, 21) m. The lower boundary is visible in these wider comparisons.\n\n"
        "![All six treatments, full geological extent](extent.jpg)\n\n"
        +" · ".join(f"[{label}](images/extent-{label}.png)" for label in
                  ("n7b","refined","minimal","moderate","adaptive","painted"))
        +"\n\nThe independent 1.28 km workload uses a single authored bank. "
        "[Complete bank](images/long-overview.png) · [Gameplay-scale detail](images/long-detail.png)\n")
    (out/"extent-capture.log").write_text("\n".join(log)+"\n")


def materialStudy():
    for group,focus in (("level",overview),("bridge",(11,1,24)),("detail",(8,-.4,9))):
        for rock in ("golden","weathered","mineral"):
            capture(group+"-"+rock,"bridges",focus,view="painted",extra=("--rock",rock))
    for style in ("compact","bridges","branched","cavernous","mixed"):
        capture("formation-"+style,style,overview,view="painted",extra=("--rock","mineral"))
    for label,style,src,seed,focus in (
        ("flat-soil","compact","land",37,(3,0,8)),("hills","mixed","land",144,(10,-1,24)),
        ("deep-cliff","compact","rift",37,(13,7,22)),("open-ravine","bridges","rift",37,(0,.8,42)),
        ("branch","branched","needles",37,(0,-6,24)),("cantilever","mixed","needles",7,(-4,-8,17)),
        ("elevated-shelf","branched","needles",37,(-4.2,-9.5,8)),("arch","mixed","land",37,(11,5,23)),
        ("recess","cavernous","land",144,(30,5,25)),("sheltered-floor","compact","shelter",37,(0,3,13))):
        capture(label,style,focus,view="painted",source=src,seed=seed)
    for channel in ("lit","albedo","normal","height","roughness","uv","silhouette"):
        capture("channel-"+channel,"compact",(3,0,8),view="painted",extra=("--channel",channel,"--no-proxy"))
    for light in ("left","right","front"):
        capture("light-"+light,"compact",(3,0,8),view="painted",extra=("--light",light,"--no-proxy"))
    capture("geometry-control","compact",(3,0,8),view="clean",extra=("--no-proxy",))
    capture("diagnostic","branched",(0,-6,24),source="needles",view="diagnostic")
    sheet(["bridge-golden","bridge-weathered","bridge-mineral","deep-cliff","elevated-shelf","sheltered-floor"],
          "comparison.jpg")
    sheet(["channel-albedo","channel-normal","channel-height","channel-roughness"],"channels.jpg")
    sheet(["light-left","light-right","light-front","channel-albedo"],"lighting.jpg")

    # Restrict comparisons to the scene above the footer and to non-background pixels for coverage.
    def scene(label):
        with Image.open(images/(label+".png")) as frame:
            return frame.convert("RGB").crop((0,0,frame.width,frame.height-45))
    mask=lambda im: ImageChops.difference(im,Image.new("RGB",im.size,(33,39,42))).convert("L").point(
        lambda x:255 if x>7 else 0)
    actual=mask(scene("channel-silhouette"));expected=mask(scene("geometry-control"))
    mismatch=ImageStat.Stat(ImageChops.difference(actual,expected)).sum[0]/255
    assert mismatch<actual.width*actual.height*.001, mismatch
    checks=[f"Coverage difference at the geometry control camera: {int(mismatch)} pixels."]
    for a,b in (("bridge-golden","bridge-weathered"),("bridge-golden","bridge-mineral"),
                ("bridge-mineral","bridge-weathered"),("light-left","light-right"),
                ("light-front","light-left"),("channel-normal","channel-height")):
        left,right=scene(a),scene(b)
        delta=ImageStat.Stat(ImageChops.difference(left,right),mask(left)).mean
        assert max(delta)>.9,(a,b,delta)
        checks.append(f"{a} / {b}: mean absolute RGB difference on covered pixels {delta}")
    (out/"pixel-checks.txt").write_text("\n".join(checks)+"\n")
    (out/"capture.log").write_text("\n".join(log)+"\n")
    (out/"GALLERY.md").write_text("# RIOT ROOTS · Native terrain comparison\n\n"
        "All originals below are 1200 × 720 Foundry captures. X, Y and visible width are metres. "
        "Only the asset-provenance documents contain source art.\n\n"
        "## Geometry and walking depth\n\n![Geometry, support detail and depth presets](../n7c/comparison.jpg)\n\n"
        "[Historical N7B](../n7b/images/study-adaptive.png) · [Refined N7C overview](../n7c/images/overview-none.png) · "
        "[Fork](../n7c/images/fork.png) · [Cantilever](../n7c/images/cantilever.png) · "
        "[Minimal](../n7c/images/slope-minimal.png) · [Moderate](../n7c/images/slope-moderate.png) · "
        "[Adaptive with proxy](../n7c/images/slope-adaptive.png) · [Untextured geometry and diagnostics](../n7c/GALLERY.md)\n\n"
        "![Complete rock extent at a fixed camera](extent.jpg)\n\n"
        "[Complete geological extent and 1.28 km bank](FULL-EXTENT.md) · [Interactive material controls](inspector/controls.png) · [Local mineral sample](inspector/local-sample.png) · [Why? and contact dimensions](inspector/why.png)\n\n## Painted terrain\n\n![Material comparison and formations](comparison.jpg)\n\n"
        "## Maps and explicit lighting\n\n![Channels](channels.jpg)\n\n![Light](lighting.jpg)\n\n"
        "## Original captures\n\n| Capture | Formation | Document | Seed | Camera | View |\n|---|---|---|---:|---|---|\n"
        +"".join(f"| [{n}](images/{n}.png) | {style} | {src} | {seed} | {focus} | {view} |\n"
                 for n,style,src,seed,focus,view in entries))
    summary=[]
    with tempfile.TemporaryDirectory(prefix="riot-geology-") as temp:
        for label,style,src,focus in (
            ("one","compact","land",(3,0,8)),("reference","mixed","land",overview),
            ("deep","compact","land",(11,12,24)),("bridge","bridges","rift",(0,.8,42)),
            ("junction","branched","needles",(0,-6,24)),("overlap","compact","shelter",(0,3,13)),
            ("long","mixed","long",(633,1,34)),("independent","mixed","independent",(26,2,92)),
            ("platforms","mixed","platforms",(103,0,32)),("connected","branched","connected",(103,-5,34)),
            ("sparse","mixed","sparse",(100003,0,19))):
            fixture=None
            if src in ("long","independent","platforms","connected","sparse"):
                fixture=Path(temp)/(src+".json")
                subprocess.run([app.parent/"terrain_probe","--write-workload",src,root/"assets/terrain/land.json",
                                fixture],check=True)
            samples=frameRun(label,style,src,focus,("--view","painted"),fixture)
            assert any(float(r["cold_elapsed_ms"])>0 for r in samples)
            for op in ("navigate","light","local-material"):
                assert all(r["builds"]=="0" for r in samples if r["operation"]==op and op!="navigate")
            group=[r for r in samples if r["operation"]=="navigate" and r["pending"]=="0" and r["builds"]=="0"]
            assert len(group)>45
            for field in ("draw_ms","present_ms","total_ms","vertices","visible","draws","triangles","mesh_bytes",
                          "texture_bytes","target_bytes","encode_ms","submit_ms","fence_ms"):
                values=sorted(float(row[field]) for row in group);n=len(values)
                summary.append((label,field,n,statistics.median(values),values[math.ceil(.95*n)-1],
                                values[math.ceil(.99*n)-1],values[-1]))
    with (out/"frame-distributions.csv").open("w") as stream:
        writer=csv.writer(stream,lineterminator="\n")
        writer.writerow(("scene","metric","n","median","p95","p99","max"))
        writer.writerows(summary)
    (out/"capture.log").write_text("\n".join(log)+"\n")

if args.extent_only:
    assert args.phase=="n7d"
    wholeFormation()
elif args.phase=="n7c":
    geometryStudy()
else:
    materialStudy()
    wholeFormation()
