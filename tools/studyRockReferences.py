"""Build the RIOT Engine G1 atlas from the supplied full-resolution art. Coordinates are source pixels."""
import csv
import json
import math
from pathlib import Path
from xml.sax.saxutils import escape

from PIL import Image, ImageDraw, ImageFont

root = Path(__file__).resolve().parents[1]
out = root / "docs/g1-g2/reference"
out.mkdir(parents=True, exist_ok=True)
sources = root / "references/naturalTerrain/references"
images = {p.name[:3]: Image.open(p).convert("RGB") for p in sources.glob("*.png")}
font = ImageFont.truetype(str(root / "build/linux-release/assets/Roboto-Medium.ttf"), 16)

# Each flank stops independently at the last distinguishable edge against the background.
# Past those points the same rock continues into a neighbouring bank. The closure is a review cut.
stems = [
    ("low", "G01", "N03", (1376,78,1480,115), 1427, (1385,86,1466,86),
     [89,92,94,96,98,100,102,104,105,106], [89,92,94,96,98,100,102,104,105,106]),
    ("tall", "G02", "N04", (574,0,700,94), 636, (590,6,680,5),
     [9,12,15,18,22,28,35,42,48,54,60,66,70,75,80,83], [9,12,15,18,22,28,35,42,48,54,60,62,64]),
    ("inclined", "G03", "N03", (877,65,988,117), 931, (889,75,977,74),
     [80,82,84,86,88,92,94,96,98,100,102,104,106,108], [80,82,84,86,88,92,94,96,98,99]),
    ("broad", "G02b", "N03", (1185,0,1340,114), 1258, (1193,8,1329,7),
     [13,15,18,21,25,30,35,40,48,52,57,63,68,72,73], [13,15,18,21,25,30,35,40,48,52,57,63,68,72,80,85,90,95,100,102]),
]

# Traces follow visible edges. Open polylines stop at the crop or merge with a larger body.
# Interior contours are recorded separately from the parent silhouette.
other = [
 ("G04","N03",(1345,633,1513,798),"Perforated support","Dark upper aperture matches the field. The lower slot has a lit inner face. Roots exit the crop.",
 [[(1354,656),(1381,649),(1433,641),(1504,634),(1503,654),(1474,662),(1456,675),(1446,694),(1443,721),(1448,747),(1465,775),(1491,792)],[(1354,665),(1380,676),(1397,693),(1403,721),(1399,749),(1389,770),(1368,787),(1355,793)],[(1414,680),(1420,685),(1423,698),(1418,709),(1414,707),(1409,698),(1409,685),(1414,680)]]),
 ("G05","N01",(705,279,1250,561),"Broad arch","The background is continuous through the large opening. Rubble overlaps both spring points.",
 [[(754,503),(750,481),(761,448),(789,409),(833,373),(890,346),(947,335),(1006,337),(1062,347),(1115,369),(1160,400),(1191,437),(1209,475),(1205,505)],[(754,503),(788,521),(834,510),(877,514),(910,541),(975,550),(1041,548),(1116,534),(1176,510),(1205,505)]]),
 ("G06","N02",(915,222,1067,290),"Low elongated bridge","Roof of the small opening between two larger arches. The row ends at the illustration cut.",
 [[(933,283),(940,271),(955,258),(973,251),(995,248),(1019,251),(1040,261),(1049,273),(1052,282)],[(916,253),(943,246),(964,236),(992,234),(1012,236),(1049,235)]]),
 ("G07","N02",(440,179,1330,286),"Connected arches","Three adjoining air spans share rock haunches. The mouths run out of this panel below.",
 [[(450,282),(467,257),(499,235),(552,210),(603,202),(650,207),(687,226),(705,251),(708,268),(700,282)],[(934,283),(950,261),(980,249),(1015,249),(1041,262),(1051,282)],[(1131,281),(1143,249),(1165,221),(1197,206),(1231,202),(1264,210),(1290,230),(1309,259),(1310,279)]]),
 ("G08","N03",(573,338,746,445),"Branching formation","Two swept webs divide one large opening from smaller apertures. Highlights within the webs are pigment.",
 [[(581,441),(614,433),(637,417),(650,397),(652,382),(641,367),(616,356)],[(620,438),(650,430),(667,413),(672,394),(661,380)],[(672,420),(676,406),(685,397),(689,405),(684,419),(675,426),(672,420)]]),
 ("G09","N04",(1325,0,1516,106),"Multilevel platforms","Upper, intermediate and lower pale ledges overlap in projection. Their true back-to-front order is uncertain.",
 [[(1376,5),(1394,3),(1439,5),(1436,8),(1416,10),(1411,15),(1418,21)],[(1338,30),(1368,24),(1427,22),(1473,28),(1466,34),(1452,37),(1447,43),(1461,48)],[(1386,51),(1417,48),(1465,47),(1497,53)]]),
 ("G10","N01",(1413,194,1682,380),"Undercut cliff","The left rim turns into a concave wall above the lower terrace. Its base disappears behind the terrace.",
 [[(1425,253),(1442,246),(1480,240),(1535,227),(1556,213),(1607,206)],[(1425,253),(1425,271),(1448,280),(1484,288),(1505,300),(1515,318),(1513,336),(1502,355),(1481,367),(1452,374)]]),
 ("G11","N01",(1713,184,2023,470),"Geological cantilever","Overhanging right lip shares a rooted inclined body. Its distant top carries painted rear relief.",
 [[(1740,205),(1793,208),(1842,211),(1902,212),(1960,211),(2012,217),(2007,237),(1976,256),(1920,270),(1871,291),(1833,318),(1802,350),(1783,392),(1769,428),(1781,455)]]),
 ("G12","N01",(351,310,755,531),"Mass with irregular openings","Several apertures have background-like cores. Shaded inner rims and streaks remain part of the rock.",
 [[(386,429),(406,429),(440,436),(457,447),(458,462),(446,475),(424,476),(402,464),(389,450),(386,429)],[(624,414),(628,393),(640,371),(657,361),(674,360),(684,373),(681,391),(670,406),(648,421),(632,422),(624,414)],[(561,435),(561,415),(572,395),(583,392),(592,402),(593,423),(584,442),(571,446),(561,435)]])
]

facts = []
def saveStudy(key, source, box, name, uncertainty, paths, landmarks, closed=None):
    crop = images[source].crop(box)
    crop.save(out / (key + "-crop.png"))
    x,y,right,bottom = box
    width,height = crop.size
    scale = min(430/width,250/height)
    w,h = round(width*scale), round(height*scale)
    def local(p):
        return ((p[0]-x)*scale,(p[1]-y)*scale)
    def coords(points):
        return " ".join("%.2f,%.2f" % local(p) for p in points)
    traces = []
    panel=crop.resize((w,h),Image.LANCZOS)
    draw=ImageDraw.Draw(panel)
    for i,path in enumerate(paths):
        color=("#26ebef","#ffda73","#f2a7fa")[i%3]
        traces.append(f'<polyline points="{coords(path)}" stroke="{color}" fill="none" stroke-width="1.6"/>')
        draw.line([local(p) for p in path],fill=color,width=2)
    for label,p in landmarks.items():
        px,py=local(p)
        traces.append(f'<circle cx="{px:.2f}" cy="{py:.2f}" r="2.7" fill="#fd746b"><title>{label}</title></circle>')
        draw.ellipse((px-2,py-2,px+2,py+2),fill="#ff6959")
    panel.save(out/(key+"-annotated.png"))
    sides=""
    if closed:
        sides=f'<polygon points="{coords(closed)}" fill="#deceae"/>'
        # Tangents are local chord estimates on the sampled boundary, kept on their own editable layer.
        for flank in paths[1:]:
            for i in (2,len(flank)//2,len(flank)-2):
                a,b=map(local,(flank[i-1],flank[i+1]));px,py=local(flank[i]);length=math.dist(a,b)
                dx,dy=[10*(b[k]-a[k])/length for k in range(2)]
                sides+=f'<path d="M {px-dx:.2f} {py-dy:.2f} l {2*dx:.2f} {2*dy:.2f}" stroke="#ae4772" marker-end="url(#tip)"/>'
        for a,b in (("leftNeck","rightNeck"),("leftRoot","rightRoot")):
            p,q=local(landmarks[a]),local(landmarks[b])
            sides+=f'<path d="M {p[0]} {p[1]} L {q[0]} {q[1]}" fill="none" stroke="#476150" stroke-dasharray="4 2"><title>{a} to {b}</title></path>'
    else:
        sides="".join(traces)
    svg=f'''<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" width="{2*w+30}" height="{h+55}" viewBox="0 0 {2*w+30} {h+55}">
<title>{escape(name)}</title><desc>{escape(uncertainty)}</desc><defs><marker id="tip" markerWidth="4" markerHeight="4" refX="3" refY="2" orient="auto"><path d="M0 0L4 2L0 4Z" fill="#ae4772"/></marker></defs>
<rect width="100%" height="100%" fill="#222a30"/><g id="source"><image xlink:href="{key}-crop.png" width="{w}" height="{h}"/></g>
<g id="traces-and-landmarks">{"".join(traces)}</g><g transform="translate({w+18},0)" id="negative-space-and-tangents">{sides}</g>
<text x="4" y="{h+23}" fill="white" font-family="sans-serif" font-size="14">{key} · {escape(name)}</text>
<text x="4" y="{h+43}" fill="#c7d2cd" font-family="sans-serif" font-size="11">Source edge and landmarks | Simplified contours on open space</text></svg>'''
    (out/(key+".svg")).write_text(svg)
    def normalized(p):
        return [round((p[0]-x)/width,6),round((p[1]-y)/height,6)]
    facts.append(dict(id=key,source=source,regionPx=box,interpretation=uncertainty,
                      landmarks={k:normalized(p) for k,p in landmarks.items()},
                      paths=[[normalized(p) for p in path] for path in paths]))

results=[]
for name,key,src,box,cx,(lx,ly,rx,ry),leftRows,rightRows in stems:
    im=images[src]
    def edge(y,side):
        x=cx
        while True:
            r,g,b=im.getpixel((x+side,y))
            if r-b<=15: return (x,y)
            x+=side
    left=[(lx,ly)]+[edge(y,-1) for y in leftRows]
    right=[(rx,ry)]+[edge(y,1) for y in rightRows]
    top=[left[0]]
    for x in range(lx+4,rx-2,4):
        ys=[y for y in range(box[1],max(ly,ry)+3) if im.getpixel((x,y))[0]-im.getpixel((x,y))[2]>15]
        if ys: top.append((x,min(ys)))
    top.append(right[0])
    shape=top+right[1:]+left[::-1]
    width=rx-lx
    height=(left[-1][1]+right[-1][1]-ly-ry)/2
    _,y,a,b=min((edge(y,1)[0]-edge(y,-1)[0],y,edge(y,-1)[0],edge(y,1)[0]) for y in range(max(ly,ry)+3,min(left[-1][1],right[-1][1])+1))
    waist=((a+b)/2,y)
    landmarks=dict(walkLeft=left[0],walkRight=right[0],leftShoulder=left[2],rightShoulder=right[2],
                   leftNeck=(a,y),rightNeck=(b,y),waistCenter=waist,leftRoot=left[-1],rightRoot=right[-1])
    note="Both flanks meet a continuous bank. The chord joining their last visible points is an inferred attachment section. Upper contact is an estimate along the crest."
    saveStudy(key,src,box,name+" stem",note,[top,left,right],landmarks,shape)
    # Row-wise centre and clearance depend on both independently observed flanks.
    # Estimate curvature only on interior samples: short pixel chords near antialiased
    # lips are too sensitive to serve as production thresholds.
    profiles=[]
    for row in range(max(ly,ry)+3,min(left[-1][1],right[-1][1])+1):
        a0,b0=edge(row,-1)[0],edge(row,1)[0]
        profiles.append([round((row-(ly+ry)/2)/height,4),round(((a0+b0)/2-lx)/width,4),round((b0-a0)/width,4)])
    facts[-1]["depthCenterWidthNormalized"]=profiles
    for label,flank in (("left",left),("right",right)):
        turns=[]
        for i in range(1,len(flank)-1):
            a0,b0,c0=flank[i-1:i+2]
            v=(b0[0]-a0[0],b0[1]-a0[1]);u=(c0[0]-b0[0],c0[1]-b0[1])
            angle=math.atan2(v[0]*u[1]-v[1]*u[0],v[0]*u[0]+v[1]*u[1])
            turns.append([round((b0[0]-box[0])/(box[2]-box[0]),4),round((b0[1]-box[1])/(box[3]-box[1]),4),
                          round(math.degrees(math.atan2(c0[1]-a0[1],c0[0]-a0[0])),2),
                          round(2*angle*width/(math.hypot(*v)+math.hypot(*u)),3)])
        facts[-1][label+"TangentDegCurvatureTimesSpan"]=turns
    facts[-1].update(example=name, outlinePx=shape, neckPx=waist, widthPx=width, heightPx=height)
    results.append([key,src,width,height,round(width/height,3),round((b-a)/width,3),round((y-(ly+ry)/2)/height,3),
                    round((right[-1][0]-left[-1][0])/(b-a),3),round((right[2][0]-left[2][0])/(b-a),3),
                    round(((right[-1][0]+left[-1][0]-rx-lx)/2)/height,3),round((left[1][1]-ly)/height,3)])
for key,src,box,name,note,paths in other:
    landmarks={"edgeStart":paths[0][0],"turn":paths[0][len(paths[0])//2],"edgeEnd":paths[0][-1]}
    # Snap a rough sketch to the nearest warm-rock/background transition in a small
    # neighbourhood. Retain freehand guides where an inner facet has no clear sky edge.
    def boundary(point):
        px,py=point
        def rock(x,y):
            if not (0<=x<images[src].width and 0<=y<images[src].height): return True
            r,g,b=images[src].getpixel((x,y));return r-b>18
        candidates=[(x,y) for y in range(max(box[1],py-9),min(box[3],py+10))
                    for x in range(max(box[0],px-9),min(box[2],px+10))
                    if rock(x,y) and any(not rock(x+dx,y+dy) for dx,dy in ((0,1),(0,-1),(1,0),(-1,0)))]
        return min(candidates,key=lambda p:math.dist(p,point)) if candidates else point
    paths=[[boundary(p) for p in path] for path in paths]
    landmarks={"edgeStart":paths[0][0],"turn":paths[0][len(paths[0])//2],"edgeEnd":paths[0][-1]}
    saveStudy(key,src,box,name,note,paths,landmarks)
    p=paths[0];span=max(x for x,y in p)-min(x for x,y in p);rise=max(y for x,y in p)-min(y for x,y in p)
    facts[-1]["firstEdgeSpanOverRise"]=round(span/rise,3)
(out/"traces.json").write_text(json.dumps(facts,indent=2)+"\n")
with (out/"proportions.csv").open("w") as f:
    w=csv.writer(f,lineterminator="\n");w.writerow("id source span_px rise_px span_over_rise neck_over_span neck_depth_over_rise root_over_neck shoulder_over_neck root_offset_over_rise lip_depth_over_rise".split());w.writerows(results)
board=Image.new("RGB",(960,((len(facts)+2)//3)*185),"#21292c");d=ImageDraw.Draw(board)
for i,r in enumerate(facts):
    p=Image.open(out/(r["id"]+"-annotated.png"));p.thumbnail((312,147))
    x,y=i%3*320,i//3*185;board.paste(p,(x,y));d.text((x+4,y+150),r["id"]+"  "+r["source"],font=font)
board.save(out/"atlas.jpg",quality=94)


images["H01"].crop((827,355,1043,500)).save(out/"H01-contact.png")
previous=root/"docs/n7-revision"
board=Image.new("RGB",(940,780),"#21292c");draw=ImageDraw.Draw(board)
for i,(motif,prior) in enumerate((("G02","selected/wind-needles.png"),("G03","selected/wind-fork.png"),("G05","selected/wind-span.png"),("G07","geometry/level.jpg"))):
    for x,file,label in ((0,out/(motif+"-annotated.png"),motif+" reference"),(470,previous/prior,prior)):
        item=Image.open(file);item.thumbnail((455,165));board.paste(item,(x,i*195));draw.text((x+4,i*195+166),label,font=font)
board.save(out/"previous.jpg",quality=94)
