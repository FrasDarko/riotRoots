#!/usr/bin/env python3
"""Build report. Usage, from the working copy:
  report.py init
  report.py stage ID running|done|partial|failed|skipped [note]
  report.py now "what is happening"
  report.py test STAGE "name" pass|fail [detail]
  report.py image STAGE strip|before|after|shot FILE "caption"
  report.py decision STAGE "what was decided and why"
  report.py question "what the user should look at"
  report.py finish "summary"
"""
import html, json, os, shutil, sys, time
D = 'build_report'; S = f'{D}/state.json'
STAGES = [('0', 'Pregled i prva snimka kretanja'), ('M1', 'Wall jump'), ('M2', 'Tajming i smjer udarca'),
  ('M3', 'Let i odbijanje'), ('M4', 'Ponovni udarac u letu'), ('M5', 'Lanac'), ('M6', 'Soba za isprobavanje'),
  ('A1', 'Slojevi, isti izgled'), ('A2', 'Poze i prijelazi'), ('A3', 'Jedan okret'), ('A4', 'Palica i ruka'),
  ('A5', 'Tijelo u udarcu'), ('A6', '3D dubina i uvijanje'), ('A7', 'Dodiri, kosa, PuppetWorks'), ('A8', 'Završna provjera')]
WORD = {'waiting': 'čeka', 'running': 'u tijeku', 'done': 'gotovo', 'partial': 'djelomično', 'failed': 'nije uspjelo', 'skipped': 'preskočeno'}
KIND = {'strip': 'Slijed', 'before': 'Prije', 'after': 'Poslije', 'shot': 'Slika'}
e = lambda s: html.escape(str(s))
hm = lambda t: time.strftime('%d.%m. %H:%M', time.localtime(t))
CSS = '''*{box-sizing:border-box;min-width:0}body{margin:0;background:#f3e6cf;color:#081226;font:17px/1.5 system-ui,sans-serif}
header{background:#081226;color:#fff;padding:20px max(16px,4vw)}h1{margin:0;font-size:34px;line-height:1.1;color:#e0bd8c}header p{margin:8px 0 0}
#now{font-size:21px;font-weight:600}#age.old{color:#ffb07a;font-weight:700}main{padding:20px max(16px,4vw) 60px;max-width:1400px;margin:auto}
.bar{display:flex;gap:4px;margin-top:16px}.bar i{flex:1;height:12px;border-radius:3px;background:#2b3d66}.bar .done{background:#e0bd8c}.bar .running{background:#ff7a1f}.bar .partial{background:#a98350}.bar .failed{background:#ff4d4d}
h2{font-size:24px;margin:34px 0 10px}figure{margin:0}img,video{width:100%;display:block;border-radius:8px;background:#081226;cursor:zoom-in}figcaption{padding:6px 0 0}
.grid{display:grid;grid-template-columns:repeat(auto-fit,minmax(min(100%,340px),1fr));gap:18px}.strip{grid-column:1/-1}
details{border-top:2px solid #081226;padding:12px 0}summary{cursor:pointer;font-size:19px;font-weight:600;min-height:32px}summary span{font-weight:400}
.failed-t{color:#a81616;font-weight:700}ul{padding-left:22px;margin:8px 0}li{margin:4px 0}.ask{background:#ff7a1f;padding:14px 18px;border-radius:8px}.ask h2{margin:0}
dialog{border:0;padding:0;background:#081226;max-width:98vw;max-height:98vh;overflow:auto}dialog img{border-radius:0;max-width:none;width:auto;cursor:zoom-out}'''
JS = '''const d=document.querySelector('dialog'),a=document.getElementById('age'),T=+a.dataset.t*1000,F=a.dataset.f==='1';
const k=()=>{const m=Math.floor((Date.now()-T)/60000);a.textContent=F?'Završeno '+a.dataset.h:'Zadnja promjena '+(m<1?'upravo sada':'prije '+m+' min');a.className=!F&&m>=20?'old':''};k();setInterval(k,5000);
document.querySelectorAll('figure img').forEach(i=>i.onclick=()=>{d.querySelector('img').src=i.src;d.showModal()});d.onclick=()=>d.close();
if(!F)setInterval(()=>{if(!d.open&&![...document.querySelectorAll('video')].some(v=>!v.paused))location.reload()},20000);
try{const m=JSON.parse(sessionStorage.o||'{}');document.querySelectorAll('details').forEach(x=>{if(x.id in m)x.open=m[x.id];x.ontoggle=()=>{m[x.id]=x.open;sessionStorage.o=JSON.stringify(m)}})}catch(_){}'''
def fig(i):
    p = e(i['file']); m = f'<video src="{p}" controls muted loop playsinline></video>' if p.endswith(('.mp4', '.webm')) else f'<img src="{p}" alt="{e(i["cap"])}" loading="lazy">'
    return f'<figure class="{i["kind"]}">{m}<figcaption><b>{KIND[i["kind"]]}, {e(i["stage"])}.</b> {e(i["cap"])}</figcaption></figure>'
def page(s):
    fin = bool(s['end']); done = sum(s['stage'][k]['st'] in ('done', 'partial', 'skipped', 'failed') for k, _ in STAGES)
    o = [f'<!DOCTYPE html><html lang="hr"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1"><title>Prkos build</title><style>{CSS}</style></head><body><header><h1>Prkos build</h1><p id="now">{e(s["now"])}</p>',
      f'<p>{done} od {len(STAGES)} faza. Početak {hm(s["start"])}. <span id="age" data-t="{s["t"]}" data-f="{int(fin)}" data-h="{hm(s["t"])}"></span></p><div class="bar">',
      ''.join(f'<i class="{s["stage"][k]["st"]}" title="{k} {e(n)}"></i>' for k, n in STAGES), '</div></header><main>']
    if s['ask']: o.append('<section class="ask"><h2>Za tebe</h2><ul>' + ''.join(f'<li>{e(x)}</li>' for x in s['ask']) + '</ul></section>')
    if s['img']: o.append('<h2>Najnovije</h2><div class="grid">' + ''.join(fig(i) for i in s['img'][:-4:-1]) + '</div>')
    o.append('<h2>Faze</h2>')
    for k, n in STAGES:
        x = s['stage'][k]; T = [t for t in s['test'].values() if t['stage'] == k]; I = [i for i in s['img'] if i['stage'] == k]; G = [g for g in s['dec'] if g['stage'] == k]
        bad = sum(not t['ok'] for t in T); tt = f', testovi {len(T) - bad}/{len(T)}' if T else ''; op = ' open' if x['st'] in ('running', 'failed') else ''
        o.append(f'<details id="s{k}"{op}><summary>{k} {e(n)} <span class="{"failed-t" if bad or x["st"] == "failed" else ""}">{WORD[x["st"]]}{tt}</span></summary>')
        if x['note']: o.append(f'<p>{e(x["note"])}</p>')
        if T: o.append('<ul>' + ''.join(f'<li>{"Prolazi" if t["ok"] else "<b class=failed-t>Ne prolazi</b>"}: {e(t["name"])}{". " + e(t["info"]) if t["info"] else ""}</li>' for t in T) + '</ul>')
        if G: o.append('<p><b>Odluke</b></p><ul>' + ''.join(f'<li>{e(g["text"])}</li>' for g in G) + '</ul>')
        if I: o.append('<div class="grid">' + ''.join(fig(i) for i in I) + '</div>')
        o.append('</details>')
    o.append('<h2>Dnevnik</h2><ul>' + ''.join(f'<li>{hm(t)} {e(x)}</li>' for t, x in s['log'][:-61:-1]) + f'</ul></main><dialog><img alt="Uvećana slika"></dialog><script>{JS}</script></body></html>')
    return ''.join(o)
def put(path, text):
    with open(path + '.tmp', 'w', encoding='utf-8') as f: f.write(text)
    os.replace(path + '.tmp', path)
def main(a):
    if not a: sys.exit(__doc__)
    c, r, t = a[0], a[1:], int(time.time()); os.makedirs(f'{D}/img', exist_ok=True)
    if c == 'init':
        if os.path.exists(S): print('already started, continuing'); return
        s = dict(start=t, end=0, now='Priprema', ask=[], img=[], test={}, dec=[], log=[[t, 'Početak rada']], stage={k: dict(st='waiting', note='') for k, _ in STAGES})
    else:
        with open(S, encoding='utf-8') as f: s = json.load(f)
    if c in ('stage', 'test', 'image', 'decision') and r[0] not in s['stage']: sys.exit(f'unknown stage {r[0]}')
    if c == 'stage':
        if r[1] not in WORD: sys.exit(f'unknown status {r[1]}')
        s['stage'][r[0]] = dict(st=r[1], note=r[2] if len(r) > 2 else ''); m = f'{r[0]} {dict(STAGES)[r[0]]}: {WORD[r[1]]}'; s['log'].append([t, m])
        if r[1] == 'running': s['now'] = f'{r[0]} {dict(STAGES)[r[0]]}'
    elif c == 'now': s['now'] = r[0]; s['log'].append([t, r[0]])
    elif c == 'test': s['test'][r[0] + '|' + r[1]] = dict(stage=r[0], name=r[1], ok=r[2] == 'pass', info=r[3] if len(r) > 3 else '')
    elif c == 'image':
        if r[1] not in KIND: sys.exit(f'unknown kind {r[1]}')
        n = f'img/{len(s["img"]):03d}_{r[0]}_{r[1]}{os.path.splitext(r[2])[1].lower()}'; shutil.copyfile(r[2], f'{D}/{n}'); s['img'].append(dict(stage=r[0], kind=r[1], file=n, cap=r[3]))
    elif c == 'decision': s['dec'].append(dict(stage=r[0], text=r[1])); s['log'].append([t, f'Odluka u {r[0]}: {r[1]}'])
    elif c == 'question': s['ask'].append(r[0])
    elif c == 'finish': s['end'] = t; s['now'] = r[0]; s['log'].append([t, 'Kraj rada'])
    elif c != 'init': sys.exit(__doc__)
    s['t'] = t; put(S, json.dumps(s, ensure_ascii=False, indent=1)); put(f'{D}/index.html', page(s))
main(sys.argv[1:])
