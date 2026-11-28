"""Reproduce RIOT Engine geological studies with native Foundry captures and fixed metric cameras."""
import argparse
import csv
import hashlib
import json
import math
import subprocess
from pathlib import Path
from PIL import Image, ImageDraw, ImageChops, ImageFont, ImageFilter, ImageStat

root=Path(__file__).resolve().parents[1]
out=root/"docs/g1-g2"
app=root/"build/linux-release/foundry"
font=ImageFont.truetype(str(app.parent/"assets/Roboto-Medium.ttf"),16)
parser=argparse.ArgumentParser(description=__doc__)
parser.add_argument("task",choices=("inputs","compare","atlas","composition","planning","mixed","segmentation","relief","morphology","gameplay"))
parser.add_argument("--method",choices=("independent","width","blend"),default="independent")
parser.add_argument("--reuse-captures",action="store_true",help="Rebuild contact sheets and statistics from saved native PNG files.")
parser.add_argument("--first-three", action="store_true", help="Capture the initial G8 material studies.")
parser.add_argument("--baseline", type=Path, help="Record baseline pairs using the installed predecessor Foundry and its staged assets.")
args=parser.parse_args()
if args.task in ("segmentation", "relief", "morphology", "gameplay"):
    out=root/{"segmentation":"docs/g8-1", "relief":"docs/g8-2", "morphology":"docs/g8-3", "gameplay":"docs/g8-4"}[args.task]
    out.mkdir(exist_ok=True)
    if args.baseline:
        app=args.baseline.resolve()
if args.task=="composition":
    out=root/"docs/g3-g5"
if args.task=="planning":
    out=root/"docs/g6-g7"
if args.task=="mixed":
    out=root/"docs/g8"
for name in (() if args.task in ("mixed","planning","segmentation","relief","morphology","gameplay") else ("native","reference") if args.task=="composition" else ("inputs","reproduction","clean","diagnostic")):
    (out/name).mkdir(exist_ok=True)

def write(label,cap,bank,contact,width,seed,neck=0,waist=0):
    settings=dict(rootX=contact,rootWidthM=width,seed=seed)
    if neck: settings.update(neckRatio=neck,waistDepth=waist)
    file=out/"inputs"/(label+".json")
    data=dict(terrainVersion=1,routes=[dict(id=label+" cap",role="elevated",points=cap),
              dict(id=label+" bank",role="ground",points=bank)],reservations=[],stemStudy=settings)
    if args.task=="inputs":
        file.write_text(json.dumps(data,indent=2)+"\n")
    return file

def capture(file,method,camera,folder,label,*extra,entry="--stem-file"):
    path=out/folder/(label+".png")
    if args.reuse_captures:
        return Image.open(path).convert("RGB")
    options=([ "--stem-method",method ] if method else [])+(["--focus",*map(str,camera)] if camera else [])
    result=subprocess.run([app,entry,file,*options,*extra,"--capture",path],capture_output=True,text=True)
    if args.task=="mixed":
        (out/"measurements"/(label+".log")).write_text(result.stderr)
    if result.returncode: raise RuntimeError(f"{label}: {result.stderr}")
    if "GPU: vulkan" not in result.stderr: raise RuntimeError(result.stderr)
    return Image.open(path).convert("RGB")

def sheet(name,tiles,width,height,cols,references=(),footerHeight=None):
    header = 244 if references else 0
    labelFont = font.font_variant(size=27) if footerHeight else font
    captionHeight = labelFont.size + 10
    rows = math.ceil(len(tiles)/cols)
    lastHeight = footerHeight or height
    board=Image.new("RGB",(cols*width,header+(rows-1)*(height+captionHeight)+lastHeight+captionHeight),"#222a2b")
    draw=ImageDraw.Draw(board)
    for i,(label,path) in enumerate(references):
        box = board.width // len(references)
        image = Image.open(path).convert("RGB")
        scale = min((box-8)/image.width, (header-captionHeight-6)/image.height)
        thumb = image.resize((round(image.width*scale), round(image.height*scale)), Image.LANCZOS)
        board.paste(thumb, (i*box+(box-thumb.width)//2, (header-captionHeight-6-thumb.height)//2))
        draw.text((i*box+5,header-captionHeight-2),label,font=labelFont,fill="#eee7d8")
    for i,(label,image) in enumerate(tiles):
        x=i%cols*width;y=header+i//cols*(height+captionHeight)
        tileHeight = lastHeight if i//cols == rows-1 else height
        scale=min((width-4)/image.width,tileHeight/image.height)
        image=image.resize((max(1,round(image.width*scale)),max(1,round(image.height*scale))),Image.LANCZOS)
        board.paste(image,(x+(width-image.width)//2,y+(tileHeight-image.height)//2))
        draw.text((x+5,y+tileHeight+2),label,font=labelFont,fill="#eee7d8")
    board.save(out/(name+".jpg"),quality=94)

if args.task in ("segmentation", "relief", "morphology", "gameplay"):
    layouts=root/"docs/g6-g7/layouts"
    cases=[
        ("Bank", root/"docs/g8/layouts/03-bank.json",(0,.3,23),(1.8,1.6,8)),
        ("Stem", layouts/"01-slender-platforms.json",(-10,-2.1,20),(-10.4,-2.9,8)),
        ("Arch", layouts/"02-broad-bridge.json",(0,-.4,34),(-8.5,-1.8,12)),
    ]
    cache=root/"build/segmentation-gallery"
    tiles = []
    checks = []
    background = (18, 27, 33)

    def occupied(image):
        # Compare the native sky mask, including interior openings and the scale figure.
        delta = ImageChops.difference(image, Image.new("RGB", image.size, background))
        r, g, b = delta.split()
        return ImageChops.lighter(ImageChops.lighter(r, g), b).point(lambda x: 255 if x else 0)

    references = root / "docs/g3-g5/reference"
    crops = (
        ("N01  /  Turning arch and shaded soffit", references / "02-broad-bridge.png"),
        ("N02  /  Erosion openings", references / "03-erosion-openings.png"),
        ("N03  /  Slender stems", references / "01-slender-platforms.png"),
        ("N04  /  Dipping planes", root / "docs/g1-g2/reference/G09-crop.png"),
    )

if args.task == "gameplay":
    folder = root / "build/gameplay-gallery"
    folder.mkdir(exist_ok=True)
    # The native frame spans exactly 15 m at 1200 px. Keep the character and the bearing in view.
    centres = ((0., .15), (-10., -2.8), (-8., -2.55))
    metrics = out / "measurements"
    manifest = metrics / "views.csv"
    with manifest.open() as stream:
        registered = {r["study"]: r["rgb_sha256"] for r in csv.DictReader(stream) if r["version"] == "G8.3"}
    measurements = []
    bearingSteps = []
    for (name, level, _, _), centre in zip(cases, centres):
        label = name.lower()
        camera = (*centre, 15.)
        if args.baseline:
            before = capture(level, None, camera, folder, label + "-before", entry="--open")
        else:
            before = Image.open(folder / (label + "-before.png")).convert("RGB")
        if hashlib.sha256(before.tobytes()).hexdigest() != registered[name]:
            raise ValueError("G8.3 baseline mismatch in " + name)
        if args.baseline:
            continue
        current = capture(level, None, camera, folder, label + "-after", entry="--open")
        if current.size != (1200, 720) or before.size != current.size:
            raise ValueError("Gameplay study must preserve its registered pixel scale")
        # The neutral figure is drawn at the same authored contact after each material pass.
        def proxyBox(im):
            region = im.crop((580, 0, 620, 720))
            diff = ImageChops.difference(region, Image.new("RGB", region.size, (76, 109, 119)))
            r, g, b = diff.split()
            return ImageChops.lighter(ImageChops.lighter(r, g), b).point(lambda n: 0 if n else 255).getbbox()
        proxy = proxyBox(before)
        if not proxy or proxy != proxyBox(current) or abs(proxy[3] - proxy[1] - 140) > 1:
            raise ValueError("Missing or displaced 1.75 m figure in " + name)
        for version, im in (("G8.3", before), ("G8.4", current)):
            tiles.append((f"{name}  /  {version}  /  80 px per metre  /  1.75 m figure", im))
            measurements.append((name, version, *centre, 15, 80, proxy[1], proxy[3], hashlib.sha256(im.tobytes()).hexdigest()))
            if name == "Stem":
                # Sample directly across the surveyed west-cap bearing, four native pixels
                # apart, at the same 5 cm vertical separation in both builds.
                route = next(path for path in json.loads(level.read_text())["paths"] if path["id"] == "valley-floor")
                points = route["points"]
                diffs = []
                for px in range(im.width):
                    x = centre[0] + (px + .5 - im.width/2) / 80.
                    if not -11.75 <= x <= -10.56:
                        continue
                    a, b = next((a, b) for a, b in zip(points, points[1:]) if a["x"] <= x <= b["x"])
                    y = a["y"] + (x-a["x"]) * (b["y"]-a["y"]) / (b["x"]-a["x"])
                    py = int(im.height/2 + (y-centre[1])*80)
                    upper, lower = im.getpixel((px, py-2)), im.getpixel((px, py+2))
                    diffs.append(sum(abs(u-v) for u, v in zip(upper, lower)) / 3.)
                bearingSteps.append((version, len(diffs), sum(diffs)/len(diffs)))

    if not args.baseline:
        with manifest.open("w") as stream:
            writer = csv.writer(stream, lineterminator="\n")
            writer.writerow(("study", "version", "center_x_m", "center_y_m", "span_m", "px_per_m",
                             "proxy_top_row", "proxy_bottom_exclusive", "rgb_sha256"))
            writer.writerows(measurements)
        with (metrics / "bearing.csv").open("w") as stream:
            writer = csv.writer(stream, lineterminator="\n")
            writer.writerow(("version", "columns", "mean_abs_rgb_step_8bit_across_5cm"))
            writer.writerows(bearingSteps)
        sheet("comparison", tiles, 1204, 720, 2,
              (*crops, ("H01  /  Walking contact", root / "docs/g1-g2/reference/H01-contact.png")))
    raise SystemExit(0)

if args.task in ("relief", "morphology"):
    morphology = args.task == "morphology"
    # Pin A to the published predecessor pixels. A fresh checkout can record the
    # same cameras with --baseline pointing to its matching native build and assets.
    folder = root / ("build/morphology-gallery" if morphology else "build/relief-gallery")
    folder.mkdir(exist_ok=True)
    metrics = out / "measurements"
    metrics.mkdir(exist_ok=True)
    manifest = metrics / "baseline.csv" if morphology else root / "docs/g8-1/measurements/captures.csv"
    with manifest.open() as stream:
        key = "g82_b_rgb_sha256" if morphology else "revised_rgb_sha256"
        approved = {row["capture"]: row[key] for row in csv.DictReader(stream)}
    controls = []
    measured = []
    for name, file, game, close in cases:
        for scale, camera in (("gameplay", game), ("detail", close)):
            label = name.lower() + "-" + scale
            title = f"{name}  /  {scale}  /  {camera[2]} m"
            if args.baseline:
                stage = ("--composition", "recess") if morphology else ()
                a = capture(file, None, camera, folder, label + "-A", *stage, entry="--open")
            else:
                baseline = folder / (label + "-A.png")
                if not baseline.exists():
                    baseline = (root / "build/relief-gallery" / (label + "-B.png") if morphology
                                else cache / "revised" / (label + ".png"))
                a = Image.open(baseline).convert("RGB")
            if hashlib.sha256(a.tobytes()).hexdigest() != approved[label]:
                raise ValueError("Predecessor reference hash mismatch: " + label)
            if args.baseline:
                continue
            b = capture(file, None, camera, folder, label + "-B", "--composition", "recess", entry="--open")
            c = capture(file, None, camera, folder, label + "-C", entry="--open")
            masks = [occupied(im) for im in (a, b, c)]
            if ImageChops.difference(masks[0], masks[1]).getbbox() or ImageChops.subtract(masks[2], masks[0]).getbbox():
                raise ValueError("Unexpected growth or a coverage change before contour refinement: " + label)
            cuts = ImageChops.subtract(masks[0], masks[2])
            protected = Image.new("L", a.size)
            draw = ImageDraw.Draw(protected)
            pixels = a.width / camera[2]
            for path in json.loads(file.read_text())["paths"]:
                coords = [((p["x"] - camera[0])*pixels + a.width/2, (p["y"] - camera[1])*pixels + a.height/2)
                          for p in path["points"]]
                draw.line(coords, fill=255, width=max(1, round(.5*pixels)))
            if ImageChops.multiply(cuts, protected).getbbox():
                raise ValueError("Chipping reached a walking contact: " + label)
            # Erode a binary copy, counting 8-connected pixel layers to the original sky.
            # This also catches holes accidentally punched well inside the parent rock.
            interior = masks[0]
            layers = 0
            while ImageChops.multiply(cuts, interior).getbbox():
                interior = interior.filter(ImageFilter.MinFilter(3))
                layers += 1
                if layers > math.ceil(.21*pixels) + 1:
                    raise ValueError("Chip exceeded its silhouette envelope: " + label)
            labels = (("A  /  G8.2 B", "B  /  Polygon plates", "C  /  Cap, cavities and bedrock") if morphology
                      else ("A  /  G8.1", "B  /  Upper rim and fracture relief", "C  /  Contour facets and five-band light"))
            tiles.extend((text + "     " + title, im) for text, im in zip(labels, (a,b,c)))
            fullDelta = ImageStat.Stat(ImageChops.difference(a, b)).mean
            if max(fullDelta) < .05:
                raise ValueError("Relief treatment is missing: " + label)
            measured.append([label, *camera, cuts.histogram()[255], layers, round(layers/pixels, 3),
                             *[round(v, 3) for v in fullDelta]])
            if scale == "detail":
                controlArgs = ("--light", "right") if morphology else ("--composition", "contours")
                suffix = "-right" if morphology else "-continuous"
                continuous = capture(file, None, camera, folder, label + suffix, *controlArgs, entry="--open")
                if ImageChops.difference(occupied(continuous), masks[2]).getbbox():
                    raise ValueError("Lighting changed the contour: " + label)
                # Same region, footprint and relief on both sides of this lighting-only pair.
                box = (a.width//4, a.height//4, 3*a.width//4, 3*a.height//4)
                pair = [im.crop(box) for im in ((c, continuous) if morphology else (continuous, c))]
                delta = ImageStat.Stat(ImageChops.difference(*pair)).mean
                if max(delta) < .05:
                    raise ValueError("Lighting control is ineffective: " + label)
                board = Image.new("RGB", (2*pair[0].width, pair[0].height))
                for index, im in enumerate(pair):
                    board.paste(im, (index*im.width, 0))
                legend = "Complete  /  Opposing light" if morphology else "Continuous (left) and five-band (right)"
                controls.append((name + "  /  " + legend, board))
                measured[-1].extend(round(v, 3) for v in delta)
    if args.baseline:
        raise SystemExit(0)
    if not any(row[4] for row in measured):
        raise ValueError("No visible contour refinement in the six registered views")
    # Reverse the actual sun vector over the same bank facets. The diagnostic normal's
    # green channel encodes -Y, while the renderer's metric light has +Y down.
    _, bank, _, close = cases[0]
    channels = {}
    box = (180, 110, 1010, 610)
    for view, light in (("albedo", "left"), ("albedo", "right"), ("normal", "left"), ("lit", "right")):
        channels[view, light] = capture(bank, None, close, folder, f"{view}-{light}",
                                         "--channel", view, "--light", light, entry="--open").crop(box)
    if ImageChops.difference(channels["albedo", "left"], channels["albedo", "right"]).getbbox():
        raise ValueError("The light is baked into the albedo")
    left = Image.open(folder / "bank-detail-C.png").convert("L").crop(box)
    right = channels["lit", "right"].convert("L")
    sums = [0, 0]
    counts = [0, 0]
    for (r, g, _), lumaLeft, lumaRight in zip(channels["normal", "left"].getdata(), left.getdata(), right.getdata()):
        towardRight = 1.34*(r-127.5) - 1.15*(g-127.5)
        if abs(towardRight) > 55:
            group = int(towardRight > 0)
            sums[group] += lumaRight - lumaLeft
            counts[group] += 1
    means = [s/n if n else 0 for s, n in zip(sums, counts)]
    if means[0] > -4 or means[1] < 4:
        raise ValueError("Opposing facets failed to exchange illumination")
    with (metrics / "relighting.csv").open("w") as stream:
        writer = csv.writer(stream, lineterminator="\n")
        writer.writerow(("normal_group", "samples", "mean_right_minus_left_luma_8bit"))
        for k, name in enumerate(("left-facing", "right-facing")):
            writer.writerow((name, counts[k], round(means[k], 3)))
    sheet("comparison", tiles + controls, c.width + 4, c.height, 3, crops, footerHeight=controls[0][1].height)
    with (metrics / "studies.csv").open("w") as stream:
        writer = csv.writer(stream, lineterminator="\n")
        writer.writerow(("capture", "center_x_m", "center_y_m", "span_m", "removed_pixels", "max_chebyshev_px",
                         "max_chebyshev_m", "ab_mean_r", "ab_mean_g", "ab_mean_b",
                         *[(("light" if morphology else "band") + "_mean_" + c) for c in "rgb"]))
        writer.writerows(row + [""]*(13-len(row)) for row in measured)
    raise SystemExit(0)

if args.task == "segmentation":
    folder=cache/("baseline" if args.baseline else "revised")
    folder.mkdir(parents=True,exist_ok=True)
    for name, file, game, close in cases:
        for scale, camera in (("gameplay", game), ("detail", close)):
            label = name.lower() + "-" + scale
            current = capture(file, None, camera, folder, label, entry="--open")
            if args.baseline:
                continue
            earlier = Image.open(cache / "baseline" / (label + ".png")).convert("RGB")
            if earlier.size != current.size or ImageChops.difference(earlier, current).getbbox() is None:
                raise ValueError("Invalid registered comparison: " + label)
            maskChange = ImageChops.difference(occupied(earlier), occupied(current)).histogram()[255]
            if maskChange:
                raise ValueError(f"{label}: {maskChange} pixels changed the G8 coverage mask")
            checks.append((label, *camera, maskChange, hashlib.sha256(earlier.tobytes()).hexdigest(),
                           hashlib.sha256(current.tobytes()).hexdigest()))
            title = f"{name}  /  {scale}  /  {camera[2]} m"
            tiles.extend([("G8   " + title, earlier), ("G8.1   SDF / Voronoi   " + title, current)])
    if not args.baseline:
        sheet("comparison", tiles, current.width + 4, current.height, 2, crops)
        metrics = out / "measurements"
        metrics.mkdir(exist_ok=True)
        # Use the rock-only bank detail for channel inspection. Each readback sees the
        # same surface, seed and pixel footprint. Change just the light for the last two.
        _, bank, _, close = cases[0]
        channels = {}
        for channel, light in (("albedo", "left"), ("normal", "left"), ("height", "left"),
                               ("roughness", "left"), ("lit", "right"), ("albedo", "right")):
            sample = capture(bank, None, close, folder, f"channel-{channel}-{light}",
                             "--channel", channel, "--light", light, entry="--open")
            channels[channel, light] = sample.crop((180, 110, 1010, 610))
        lit = Image.open(folder / "bank-detail.png").convert("RGB").crop((180, 110, 1010, 610))
        channels["lit", "left"] = lit
        # Recess and Complete share all other rock treatment at this stage. Measure the
        # effect of banding under identical geometry, grain, incident light and exposure.
        continuous = capture(bank, None, close, folder, "continuous-tones",
                             "--composition", "recess", entry="--open").crop((180, 110, 1010, 610))
        difference = ImageChops.difference(continuous, lit)
        if not difference.getbbox():
            raise ValueError("Five-band lighting matched the continuous control at every pixel")
        with (metrics / "tone-study.csv").open("w") as stream:
            writer = csv.writer(stream, lineterminator="\n")
            writer.writerow(("channel", "mean_absolute_delta_8bit", "p95_absolute_delta_8bit", "max_absolute_delta_8bit"))
            for name, channel in zip("RGB", difference.split()):
                histogram = channel.histogram()
                count = sum(histogram)
                rank = math.ceil(.95 * count)
                p95 = next(i for i in range(256) if sum(histogram[:i+1]) >= rank)
                writer.writerow((name, round(sum(i*n for i, n in enumerate(histogram))/count, 3), p95, channel.getextrema()[1]))
        if channels["albedo", "left"].tobytes() != channels["albedo", "right"].tobytes():
            raise ValueError("Changing light moved or shaded the albedo")
        if channels["lit", "right"].tobytes() == lit.tobytes():
            raise ValueError("The fracture relief did not respond to the second light")
        with (metrics / "channels.csv").open("w") as stream:
            writer = csv.writer(stream, lineterminator="\n")
            writer.writerow(("channel", "light", "r_min", "r_max", "g_min", "g_max", "b_min", "b_max", "rgb_sha256"))
            for (channel, light), sample in channels.items():
                extrema = sample.getextrema()
                if channel in ("height", "roughness"):
                    red, green, blue = sample.split()
                    if red.tobytes() != green.tobytes() or red.tobytes() != blue.tobytes() or extrema[0][0] == extrema[0][1]:
                        raise ValueError("Invalid scalar inspection channel: " + channel)
                writer.writerow((channel, light, *(v for pair in extrema for v in pair),
                                 hashlib.sha256(sample.tobytes()).hexdigest()))
        with (metrics / "captures.csv").open("w") as stream:
            writer = csv.writer(stream, lineterminator="\n")
            writer.writerow(("capture", "center_x_m", "center_y_m", "span_m", "sky_mask_changed_px",
                             "g8_rgb_sha256", "revised_rgb_sha256"))
            writer.writerows(checks)
    raise SystemExit(0)

if args.task == "mixed":
    studies = root / "docs/g6-g7/layouts"
    cases = [
        (studies/"01-slender-platforms.json", (-10, -2.1, 20), "Slender stems"),
        (studies/"02-broad-bridge.json", (0, -.4, 34), "Natural bridge"),
        (out/"layouts/03-bank.json", (0, .3, 23), "Soil and exposed bank"),
        (out/"layouts/04-quarry-deck.json", (-1, -.8, 23), "Deck seated on natural rock"),
        (out/"layouts/05-quarry-crossing.json", (1, .0, 46), "Mixed quarry crossing"),
        (studies/"06-horizontal-landscape.json", (0, -8.2, 66), "Horizontal landscape"),
    ]
    tiles=[]
    for i,(source,camera,title) in enumerate(cases[:3] if args.first_three else cases):
        native=capture(source,None,camera,"native",source.stem,"--trace",entry="--open")
        # In the panoramic view the 5:3 native drawable includes open sky. Keep the
        # full native PNG and use its landscape band for the comparison sheet.
        if i==5:
            native=native.crop((0,round(.38*native.height),native.width,native.height))
        tiles.append((f"{i+1}. {title}  /  {camera[2]} m", native))
    if not args.first_three:
        reference=root/"docs/g3-g5/reference"
        tiles.extend([
            ("N01  /  Bridge faces and undercuts",Image.open(reference/"02-broad-bridge.png")),
            ("N02  /  Secondary plates and openings",Image.open(reference/"03-erosion-openings.png")),
            ("N03  /  Slender platforms",Image.open(reference/"01-slender-platforms.png")),
            ("N04  /  Stacked ledges",Image.open(root/"docs/g1-g2/reference/G09-crop.png")),
        ])
        sheet("comparison",tiles,650,311,2)
    raise SystemExit(0)

if args.task == "planning":
    # The same editor canvas and fixed metric camera serve each pair. The first six
    # compare against committed manual G3-G5 silhouettes; held-out inputs show only authoring.
    tiles = []
    cache = root / "build/geology-gallery"
    cache.mkdir(exist_ok=True)
    parity = []
    heldOut = {
        "07-split-ravine": ((0, 2, 46), (-6.2, 11.5)),
        "08-offset-tunnel": ((0, -1, 38), (-8.1, 5.3)),
        "09-terraced-seam": ((122, 0, 43), (-6.5, 6.3)),
    }
    for file in sorted((out / "layouts").glob("*.json")):
        label = file.stem
        doc = json.loads(file.read_text())
        if label in heldOut:
            camera, band = heldOut[label]
            baseline = Image.new("RGB", (1200,720), "#121b21")
            source = "New layout"
        else:
            study = json.loads((root/"docs/g3-g5/studies"/file.name).read_text())
            camera, band = study["reviewView"], study["reference"]["verticalBandM"]
            baseline = Image.open(root/"docs/g3-g5/native"/(label+".png")).convert("RGB")
            current = capture(root/"docs/g3-g5/studies"/file.name, None, None, cache, "manual-"+label,
                              entry="--composition-file")
            if current.size!=baseline.size or ImageChops.difference(current,baseline).getbbox():
                raise ValueError("G3-G5 baseline changed: "+label)
            parity.append((label,*current.size,hashlib.sha256(current.tobytes()).hexdigest()))
            source = "G3-G5 study"
        native = capture(file, None, camera, cache, label, entry="--open")
        if native.size != baseline.size:
            raise ValueError("Camera registration requires matching drawable sizes")
        cx,cy,width = camera
        def pixels(x,y):
            return (round(native.width/2+(x-cx)*native.width/width),
                    round(native.height/2+(y-cy)*native.width/width))
        guides = ImageDraw.Draw(baseline)
        for walk in doc["paths"]:
            guides.line([pixels(p["x"],p["y"]) for p in walk["points"]],fill="#ffbf50",width=3)
        for space in doc["environment"]["reservations"]:
            b=space["bounds"]
            guides.rectangle([pixels(b["left"],b["top"]),pixels(b["right"],b["bottom"])],
                             outline="#50d3eb",width=2)
        crop = (0,pixels(cx,band[0])[1],native.width,pixels(cx,band[1])[1])
        title = label.replace("-"," ").capitalize()
        tiles.extend([(source+"  /  "+title,baseline.crop(crop)),
                      ("Automatic geology  /  "+title,native.crop(crop))])
    if len(tiles)!=18:
        raise ValueError("Expected nine pairs")
    (out/"measurements").mkdir(exist_ok=True)
    with (out/"measurements/manual-parity.csv").open("w") as stream:
        writer=csv.writer(stream,lineterminator="\n")
        writer.writerow(("study","width","height","matching_rgb_sha256"))
        writer.writerows(parity)
    sheet("comparison",tiles,590,214,2)
    raise SystemExit(0)

if args.task=="composition":
    tiles=[]
    for file in sorted((out/"studies").glob("*.json")):
        study=json.loads(file.read_text())
        label=file.stem
        ref=study["reference"]
        original=next((root/"references/naturalTerrain/references").glob(ref["source"]+"_*.png"))
        with Image.open(original) as image:
            crop=image.crop(ref["regionPx"]).convert("RGB")
        crop.save(out/"reference"/(label+".png"))
        native=capture(file,None,None,"native",label,entry="--composition-file")
        # Keep the actual full drawable in native/. Remove only excess sky and
        # subsurface from the comparison plate, with fixed metric Y extents.
        cx,cy,width=study["reviewView"]
        top,bottom=ref["verticalBandM"]
        rows=[max(0,min(native.height,round(native.height/2+(y-cy)*native.width/width))) for y in (top,bottom)]
        displayed=native.crop((0,rows[0],native.width,rows[1]))
        tiles.extend([(ref["source"]+"  /  "+ref["title"],crop),("Foundry  /  "+ref["title"],displayed)])
    if len(tiles)!=12: raise ValueError("Expected six composition studies")
    sheet("comparison",tiles,572,215,2)
    raise SystemExit(0)

references=json.loads((out/"reference/traces.json").read_text())
ratios={r["id"]:r for r in csv.DictReader((out/"reference/proportions.csv").open())}
calibrations=[]
for entry in references[:4]:
    key=entry["id"];bx,by,ex,ey=entry["regionPx"];land=entry["landmarks"]
    def px(name):
        u,v=land[name];return (round(bx+u*(ex-bx)),round(by+v*(ey-by)))
    lx,ly=px("walkLeft");rx,ry=px("walkRight")
    ax,ay=px("leftRoot");dx,dy=px("rightRoot")
    # Nominal .07 m/source px sets a working scale for the authored test geometry only.
    # The four scalar endpoints and two dimensionless waist proportions are the calibration.
    scale=.07
    def world(x,y): return [round((x-lx)*scale,6),round((y-ly)*scale,6)]
    grade=(dy-ay)/(dx-ax)
    bank=[world(ax-85,ay-20*grade),world(ax-6,ay-6*grade),world(dx+6,dy+6*grade),world(dx+85,dy+20*grade)]
    w=(rx-lx)*scale
    file=write(entry["example"],[world(lx,ly),world(rx,ry)],bank,((ax+dx)/2-lx)*scale,
               (dx-ax)*scale,37,float(ratios[key]["neck_over_span"]),float(ratios[key]["neck_depth_over_rise"]))
    camera=(*world((bx+ex)/2,(by+ey)/2),max((ex-bx)*scale,(ey-by)*scale*5/3)*1.10)
    calibrations.append((entry,file,camera,lx,ly))

variants=[]
for i in range(24):
    group=i//4; column=i%4
    w=(4.6,6.8,8.5,13.,3.2,9.4)[group]*(.9+.10*column)
    h=(1.85,4.1,8.6,4.9,6.9,5.2)[group]*(.87+.08*column)
    offset=w*((-.30,-.11,.14,.34)[column])
    slope=(-.13,.06,-.045,.12)[column]
    grade=(0.,-.20,.29,-.23)[column]
    rootWidth=w*(.50+.10*column);seed=(7,37,144,911)[column]+i
    label=("short","medium","tall","wide","narrow","hillside")[group]+"-"+str(column+1)
    # A real change in local crest and ground angle, with surrounding bank that
    # continues through the root interval. Group six seats on a broad downhill flank.
    if group==5:grade=.35+.12*column
    cap=[[-w/2,-h-slope*w/2],[-.13*w,-h-.13*slope*w-.022*w],[w/2,-h+slope*w/2]]
    a=offset-rootWidth/2;b=offset+rootWidth/2
    crest=.045*w if group==5 else 0
    leftGrade=grade-2*crest/rootWidth; rightGrade=grade+2*crest/rootWidth
    reach=max(2*w,1.8*h)
    bank=[[a-reach,grade*a-leftGrade*.55*w+.12*w],[a-.42*w,grade*a-leftGrade*.42*w],[a,grade*a],
          [offset,grade*offset-crest],[b,grade*b],[b+.42*w,grade*b+rightGrade*.42*w],
          [b+reach,grade*b+rightGrade*.55*w-.10*w]]
    file=write(label,cap,bank,offset,rootWidth,seed)
    top=min(p[1] for p in cap)-(2.1 if i%4==0 else .5)
    bottom=max(grade*a,grade*b)+.65
    left=min(-w/2,a)-.18*w; right=max(w/2,b)+.18*w
    camera=((left+right)/2,(top+bottom)/2,max(right-left,(bottom-top)*5/3)*1.09)
    variants.append((label,file,camera))

if args.task=="compare":
    tiles=[];scores=[];profiles=[]
    for entry,file,camera,lx,ly in calibrations:
        key=entry["id"];label=entry["example"];box=entry["regionPx"]
        # Map source coordinates into the fixed Foundry drawable. There is no fit to
        # the native pixels. Integration uses the identical registered metric camera.
        def project(p):
            x,y=p;return (600+((x-lx)*.07-camera[0])*1200/camera[2],360+((y-ly)*.07-camera[1])*1200/camera[2])
        ref=Image.new("1",(1200,720))
        ImageDraw.Draw(ref).polygon([project(p) for p in entry["outlinePx"]], fill=1)
        ref=ref.convert("L"); ref.save(out/"reproduction"/(label+"-trace.png"))
        crop=Image.open(out/"reference"/(key+"-crop.png"))
        local=[(key+" source",crop),(key+" traced",ref)]
        for method in ("independent","width","blend"):
            native=capture(file,method,camera,"reproduction",label+"-"+method,"--no-proxy","--stem-only")
            mask=native.getchannel("R").point(lambda v:255 if v>100 else 0)
            if not mask.getbbox(): raise ValueError("Empty formation: "+label+" "+method)
            intersection=ImageChops.darker(mask,ref).histogram()[255]
            union=ImageChops.lighter(mask,ref).histogram()[255]
            outline=ImageChops.subtract(ref,ref.filter(ImageFilter.MinFilter(5)))
            overlay=Image.new("RGB",ref.size,"#20282b")
            overlay.paste("#b3a996",mask=mask);overlay.paste("#33e5df",mask=outline)
            overlay.save(out/"reproduction"/(label+"-"+method+"-overlay.png"))
            # On matched horizontal rows compare BOTH air boundaries. Width and centre
            # errors distinguish lateral drift from an incorrectly shaped neck.
            station=[];profile=entry["depthCenterWidthNormalized"]
            for depth,center,ratio in profile:
                roof=box[1]+sum(entry["landmarks"][key][1] for key in ("walkLeft","walkRight"))*.5*(box[3]-box[1])
                row=round(project((lx,roof+entry["heightPx"]*depth))[1])
                if row<0 or row>=720: continue
                rr=ref.crop((0,row,1200,row+1)).getbbox();mm=mask.crop((0,row,1200,row+1)).getbbox()
                if rr and mm: station.append((depth,mm[0],mm[2],rr[0],rr[2]))
            span=entry["widthPx"]*.07*1200/camera[2]
            if not station: raise ValueError("Missing sample rows")
            edge=sum(abs(a-c)+abs(b-d) for _,a,b,c,d in station)/(2*len(station)*span)
            width=sum(abs((b-a)-(d-c)) for _,a,b,c,d in station)/(len(station)*span)
            origin=project((lx,ly))[0]
            for depth,left,right,refLeft,refRight in station:
                profiles.append((label,method,depth,(left-origin)/span,(right-origin)/span,
                                 (refLeft-origin)/span,(refRight-origin)/span))
            neck=min(station,key=lambda s:s[2]-s[1])
            observed=min(station,key=lambda s:s[4]-s[3])
            scores.append((label,method,intersection/union,edge,width,(neck[2]-neck[1])/span,
                           (observed[4]-observed[3])/span,neck[0],observed[0],
                           abs((neck[1]+neck[2]-observed[3]-observed[4])/2)/span))
            local.append((method,overlay))
        tiles.extend(local)
    sheet("reference-reproduction",tiles,260,173,5)
    with (out/"reproduction/scores.csv").open("w") as f:
        w=csv.writer(f,lineterminator="\n");w.writerow("example method iou mean_side_error_over_span mean_width_error_over_span native_min_width_over_span trace_min_width_over_span native_neck_depth trace_neck_depth neck_center_error_over_span".split());w.writerows(scores)
    with (out/"reproduction/profiles.csv").open("w") as stream:
        writer=csv.writer(stream,lineterminator="\n")
        writer.writerow(("example","method","depth_over_rise","native_left","native_right","trace_left","trace_right"))
        writer.writerows(profiles)
    # Each panel uses the same unit axes. Gaps between the final paired row and
    # the lower plot boundary correspond to flank occlusion in the source painting.
    svg=['<svg xmlns="http://www.w3.org/2000/svg" width="960" height="290" viewBox="0 0 960 290">',
         '<title>Stem widths on registered horizontal rows</title><rect width="960" height="290" fill="#20282b"/>',
         '<g font-family="sans-serif" font-size="14" fill="#eee7d8">']
    for i,(entry,*_) in enumerate(calibrations):
        label=entry["example"]; x=36+238*i
        svg.append(f'<text x="{x}" y="23">{label}</text><path d="M{x},36 v171 h175" fill="none" stroke="#bbc4c5"/>')
        for name,colour,dash in (("trace","#38dcd4","none"),("independent","#edbe83","none"),("width","#e8aaca","2 4"),("blend","#91a7ec","6 3")):
            coords=[]
            for example,method,depth,a,b,c,d in profiles:
                if example!=label or method!=("independent" if name=="trace" else name): continue
                thickness=(d-c if name=="trace" else b-a)
                coords.append(f"{x+175*thickness:.2f},{36+171*depth:.2f}")
            svg.append(f'<polyline points="{" ".join(coords)}" stroke="{colour}" stroke-dasharray="{dash}" stroke-width="2" fill="none"><title>{name}</title></polyline>')
        svg.append(f'<text x="{x}" y="226">0</text><text x="{x+165}" y="226">1</text>')
    svg.extend(['<text x="35" y="251">Horizontal: width / cap span. Vertical: depth / rise, 0 at top and 1 at bottom.</text>',
                '<text x="35" y="277" fill="#38dcd4">Reference</text><text x="140" y="277" fill="#edbe83">A independent</text><text x="295" y="277" fill="#e8aaca">B width</text><text x="398" y="277" fill="#91a7ec">C blend</text></g></svg>'])
    (out/"reproduction/profiles.svg").write_text("\n".join(svg)+"\n")
if args.task=="atlas":
    selected=[]
    for entry,file,camera,lx,ly in calibrations:
        label=entry["example"]; key=entry["id"]
        for title,path in (("source",out/"reference"/(key+"-crop.png")),("trace",out/"reproduction"/(label+"-trace.png")),
                           ("native",out/"reproduction"/(label+"-"+args.method+".png")),("overlay",out/"reproduction"/(label+"-"+args.method+"-overlay.png"))):
            selected.append((label+" "+title,Image.open(path).convert("RGB")))
    sheet("selected-reproduction",selected,313,188,4)
    clean=[];marked=[];sites=[]
    for i,(label,file,camera) in enumerate(variants):
        # Keep clean and diagnostic conditions separate. The 1.75 m proxy appears
        # only on selected diagnostic/context plates, at the actual contact point.
        native=capture(file,args.method,camera,"clean",label,"--no-proxy")
        diagnostic=capture(file,args.method,camera,"diagnostic",label,"--view","diagnostic",
                           *(("--no-proxy",) if i%4 else ()))
        clean.append((label,native));marked.append((label,diagnostic))
        if i in (4,9,23):sites.extend([(label+" silhouette",native),(label+" contacts",diagnostic)])
    sheet("variations",clean,272,163,4);sheet("diagnostics",marked,272,163,4)
    sheet("ground-contacts",sites,420,252,2)
