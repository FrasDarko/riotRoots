"""Reproducible alternating pairs. Samples and hardware identity stay beside the summary."""
import argparse
import csv
import json
import os
from pathlib import Path
import platform
import re
import statistics
import subprocess
import time

root = Path(__file__).resolve().parents[2]
scenes = {
    'still': ['--focus', '12', '8', '16'],
    'buildings': ['assets/levels/examples/set-in-rock.json', '--occlusion', 'adaptive'],
    'meadow': ['--meadow-cross', '--spawn', '2.4', '-1', '--crawler-spawn', '5.6', '-1'],
    'effects': ['--atlas', 'scenario'],
}


def percentiles(values):
    if not values:
        return None
    data = sorted(values)
    return dict(zip(('p50', 'p95', 'p99', 'max'),
                    (data[int((len(data)-1)*q)] for q in (.5, .95, .99, 1))))


def timestamps(path):
    if not path.exists():
        return {}
    with path.open() as stream:
        match = re.match(r'# trusted=1 period_ns=([0-9.]+)', next(stream, ''))
        if not match:
            return {}
        period = float(match[1])
        groups = {}
        for row in csv.DictReader(stream):
            groups.setdefault(int(row['frame']), []).append((int(row['first']), int(row['last'])))
        return {key: (max(b for a, b in spans)-min(a for a, b in spans))*period*1e-6
                for key, spans in groups.items() if all(0 < a < b for a, b in spans)}


def sensors():
    data = {}
    for folder in Path('/sys/class/hwmon').glob('hwmon*'):
        try:
            name = (folder/'name').read_text().strip()
            for item in [*folder.glob('temp*_input'), *folder.glob('freq*_input')]:
                data[name + '/' + item.name] = int(item.read_text())
        except OSError:
            pass
    return data


def run(args, folder, scene, variant, label):
    base = args.plain if variant == 'plain' else args.exe
    extra = [] if variant in ('plain', 'dormant', 'noise', 'auto', 'low') else ['--atlas', variant]
    argv = [str(base.resolve()), '--size', '1920', '1080', '--hidden', '--demo', *scenes[scene], *extra]
    if variant in ('low', 'auto'):
        argv += ['--target-fps', '60']
    if variant == 'low':
        argv += ['--without', 'quality']
    if variant in ('occlusion-on', 'occlusion-off'):
        argv = [str(base.resolve()), '--size', '1920', '1080', '--hidden', '--demo',
                'assets/levels/examples/set-in-rock.json', '--occlusion', variant.split('-')[1]]
    prefix = folder / (scene+'-'+label+'-'+variant)
    probe, raw = prefix.with_suffix('.csv'), prefix.with_suffix('.gpu')
    env = dict(os.environ, PRKOS_PROBE_WARMUP=str(args.warmup), PRKOS_PROBE_SECONDS=str(args.seconds))
    if args.timer:
        env.update(VK_LAYER_PATH=str(args.timer.resolve()), VK_INSTANCE_LAYERS='VK_LAYER_PRKOS_atlas',
                   PRKOS_TIMESTAMPS=str(raw))
    frames = args.frames or (120000 if args.seconds >= 20 else 48000)
    cmd = ['/usr/bin/time', '-f', 'peak_rss_kib=%M', *argv, '--frames', str(frames), '--probe', str(probe)]
    begin = sensors()
    with prefix.with_suffix('.log').open('w') as stream:
        subprocess.run(cmd, check=True, stdout=stream, stderr=subprocess.STDOUT, cwd=root, env=env)
    end = sensors()
    log = prefix.with_suffix('.log').read_text()
    with probe.open() as stream:
        rows = list(csv.DictReader(stream))
    gpu = timestamps(raw) if args.timer else {}
    intervals = [float(r['frameMs']) for r in rows]
    gpu_values = [gpu[int(r['frameId'])] for r in rows if int(r['frameId']) in gpu]
    result = dict(variant=variant, scene=scene, label=label, command=cmd, frames=len(rows),
                  adapter=next((x for x in log.splitlines() if 'GPU: vulkan' in x), None),
                  meter=next((x for x in log.splitlines() if 'Meter device' in x), None),
                  before=begin, after=end, duration=sum(intervals)/1000,
                  rssKiB=int(re.search(r'peak_rss_kib=(\d+)', log)[1]),
                  missed=sum(x > 1000/60 for x in intervals),
                  interval=percentiles(intervals), gpu=percentiles(gpu_values),
                  gpuMissing=len(rows)-len(gpu_values),
                  atlas=[line for line in log.splitlines() if line.startswith('ATLAS ')])
    # A probe skips frames whose terrain is incomplete. Keep the gaps visible in interval results.
    result['skippedFrames'] = sum(max(0, int(b['frameId']) - int(a['frameId']) - 1)
                                  for a, b in zip(rows, rows[1:]))
    result['truncated'] = bool(args.seconds and result['duration'] < args.seconds * .99)
    for key in ('cpuFrameMs', 'draws', 'uploadBytes', 'allocations', 'peakBytes', 'peakGrassBytes'):
        result[key] = percentiles([float(r[key]) for r in rows])
    print(scene, label, variant, 'p95 ms', result['cpuFrameMs']['p95'],
          result['gpu']['p95'] if result['gpu'] else 'N/A', flush=True)
    return result


def compare(runs, mode):
    result = {}
    for key in ('interval', 'cpuFrameMs', 'gpu'):
        deltas = []
        for a,b in runs:
            if a[key] and b[key]:
                delta = b[key]['p95']-a[key]['p95']
                deltas.append(-delta if mode == 'occlusion-on' else delta)
        result[key] = dict(median=statistics.median(deltas), low=min(deltas), high=max(deltas),
                           pairs=deltas) if deltas else None
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--exe', type=Path, default=root/'build/atlas/bin/seed-and-sprocket')
    parser.add_argument('--plain', type=Path, default=root/'build/plain/bin/seed-and-sprocket')
    parser.add_argument('--timer', type=Path)
    parser.add_argument('--output', type=Path, default=root/'build/atlas'/time.strftime('bench-%Y%m%d-%H%M%S'))
    parser.add_argument('--warmup', type=int, default=30)
    parser.add_argument('--seconds', type=int, default=60)
    parser.add_argument('--frames', type=int)
    parser.add_argument('--pairs', type=int, default=5)
    parser.add_argument('--scene', choices=scenes, default='still')
    parser.add_argument('--modes', nargs='+', choices=['noise','dormant','hud','panels','record','occlusion-on','auto'],
                        default=['noise','dormant','hud','panels','record'])
    args = parser.parse_args()
    if "occlusion-on" in args.modes and args.scene != "buildings":
        parser.error("Use --scene buildings with --modes occlusion-on")
    if args.scene == 'effects' and any(v not in ('auto', 'noise') for v in args.modes):
        parser.error('Effects runs use --modes auto or noise with the same seeded scenario in both variants.')
    if args.pairs<1 or args.seconds not in range(121) or args.warmup not in range(61):
        parser.error('Use at least one pair, 0-60 s warmup, and 0-120 s recording.')
    folder = args.output.resolve()
    folder.mkdir(parents=True, exist_ok=False)
    info = dict(version=1, host=platform.platform(), cpu=platform.processor(),
                ram=Path('/proc/meminfo').read_text().splitlines()[0],
                revision=subprocess.check_output(['git', 'rev-parse', 'HEAD'], cwd=root, text=True).strip(),
                dirty=bool(subprocess.check_output(['git', 'status', '--porcelain'], cwd=root)),
                warmup=args.warmup, seconds=args.seconds, resolution='1920x1080', sync='off', seed=42,
                cpuModel=next((x.split(':',1)[1].strip() for x in Path('/proc/cpuinfo').read_text().splitlines() if x.startswith('model name')), None),
                modes={}, runs=[])
    completed=0
    for mode in args.modes:
        pairs = []
        for repeat in range(args.pairs):
            base = {'noise':'plain','dormant':'plain','occlusion-on':'occlusion-off','auto':'low'}.get(mode,'dormant')
            active = 'plain' if mode=='noise' else mode
            if args.scene=='effects' and mode=='noise':
                base=active='dormant'
            jobs = [(base,'A'),(active,'B')]
            if repeat%2:
                jobs.reverse()
            pair = {}
            for variant,tag in jobs:
                label = f'{mode}-{repeat}-{tag}'
                pair[tag] = run(args, folder, args.scene, variant, label)
                info['runs'].append(pair[tag])
                completed+=1
                print(f'[{completed}/{2*len(args.modes)*args.pairs}] {variant}', flush=True)
            pairs.append((pair['A'],pair['B']))
            info['modes'][mode] = compare(pairs, mode)
            (folder/'summary.json').write_text(json.dumps(info, indent=2))
    print(folder/'summary.json')


if __name__ == '__main__':
    main()
