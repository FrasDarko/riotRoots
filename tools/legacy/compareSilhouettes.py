"""Draw metric silhouettes from the visual stage of organic-parity.mjs using Pillow."""
import json
import math
import sys
from PIL import Image, ImageChops, ImageDraw, ImageFont

width, height = 340, 170
font = ImageFont.truetype("DejaVuSans.ttf", 13)
heading = ImageFont.truetype("DejaVuSans-Bold.ttf", 15)
names = ["Asymmetric fork", "Cantilever column", "Open factory", "Vertical tower",
         "Sloped bridge", "Offset supports", "Reserved shaft", "Unsupported decks", "Industrial hall"]


def mask(rings, project):
    """Count crossings at pixel centers; parity across all rings preserves openings."""
    rows = [[] for _ in range(height)]
    for ring in rings:
        points = [project(p) for p in ring]
        for (x, y), (end_x, end_y) in zip(points, points[1:] + points[:1]):
            for row in range(max(0, math.ceil(min(y, end_y) - .5)),
                             min(height, math.ceil(max(y, end_y) - .5))):
                rows[row].append(x + (end_x-x) * ((row+.5-y) / (end_y-y)))
    image = Image.new("1", (width, height))
    draw = ImageDraw.Draw(image)
    for y, crossings in enumerate(rows):
        crossings.sort()
        for left, right in zip(crossings[::2], crossings[1::2]):
            start, end = math.ceil(left-.5), math.ceil(right-.5)-1
            if start <= end:
                draw.line((start, y, end, y), fill=1)
    return image


def main(source, target):
    with open(source, encoding="utf-8") as stream:
        cases = json.load(stream)
    sheet = Image.new("RGB", (3*width+32, len(cases)*(height+31)+43), "white")
    draw = ImageDraw.Draw(sheet)
    for col, title in enumerate(("Native C++", "Locked JavaScript", "Registered overlay / XOR")):
        draw.text((8+col*(width+8), 9), title, font=heading, fill="#263b42")
    for row, ((case, data), name) in enumerate(zip(cases.items(), names)):
        paths = [p["points"] for p in data["input"]["paths"]]
        points = [p for ring in data["reference"] + paths for p in ring]
        xs, ys = zip(*[(p["x"], p["y"]) for p in points])
        scale = min((width-24)/max(1,max(xs)-min(xs)), (height-30)/max(1,max(ys)-min(ys)))
        def project(p):
            return (width/2+(p["x"]-(max_x+min_x)/2)*scale,
                    height/2+(p["y"]-(max_y+min_y)/2)*scale)
        min_x, max_x, min_y, max_y = min(xs), max(xs), min(ys), max(ys)
        native, reference = [mask(data[key], project) for key in ("native", "reference")]
        delta = ImageChops.logical_xor(native, reference)
        different = delta.histogram()[-1]
        y = 40+row*(height+31)
        draw.text((8, y), f"{case}   {name}    |    seed 37    |    {scale:.2f} px/m    |    {different} differing pixels",
                  fill="#263b42", font=font)
        for col, layer in enumerate((native, reference, reference)):
            panel = Image.new("RGB", (width,height), "#f1f3f3")
            panel.paste("#35494f" if col<2 else "#a1b2b5", mask=layer)
            if col==2:
                panel.paste("#fa3a3a", mask=delta)
            ink = ImageDraw.Draw(panel)
            if not data["native"]:
                for path in paths:
                    ink.line([project(p) for p in path], fill="#cc4642", width=1)
                ink.text((5,4), "Authored drafts / no silhouette", font=font, fill="#97413b")
            ink.line((5,height-6, 5+scale,height-6),fill="#305464",width=2)
            ink.text((9+scale,height-16),"1 m",font=font,fill="#305464")
            sheet.paste(panel,(8+col*(width+8),y+21))
        print(case, "differing pixels", different)
    sheet.save(target)


if __name__ == "__main__":
    main(*sys.argv[1:])
