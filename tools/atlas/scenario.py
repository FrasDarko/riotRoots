"""Exercise the actual game, then check every per-emitter grant against the frame summary."""
import csv
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile


def verify(folder):
    meta = json.loads((folder / 'capture.json').read_text())
    with (folder / 'frames.csv').open() as stream:
        frames = {int(row['frame']): row for row in csv.DictReader(stream)}
    events = [json.loads(row) for row in (folder / 'events.jsonl').read_text().splitlines()]
    if meta['schema'] != 'atlas/1' or len(frames) != meta['frames'] or meta['overwritten_events']:
        raise ValueError('Incomplete capture')
    bursts = []
    for frame, row in frames.items():
        births = [e for e in events if e['frame'] == frame]
        for field in ('born', 'requested', 'granted', 'capacity_rejected'):
            key = dict(requested='demand', granted='grant', capacity_rejected='capacity_loss').get(field, field)
            if int(row[field]) != sum(e[key] for e in births):
                raise ValueError(f'Frame {frame} has inconsistent {field}')
        if int(row['requested']) == 34:
            bursts.append((int(row['granted']), int(row['born'])))
    if bursts != [(34, 34), (4, 4), (34, 34)]:
        raise ValueError(f'Unexpected seed 42 bursts {bursts}')
    if not any(e['reason'] == 'group limit' and e['grant'] == 3 and e['demand'] == 24 for e in events):
        raise ValueError('Missing partial grant')
    keys = {(e['world'], e['session'], e['request']) for e in events}
    if len(keys) != len(events) or any(e['world'] != meta['world'] or e['frame'] not in frames for e in events):
        raise ValueError('Duplicate request or orphaned event')
    print(f'Checked {len(events)} grants in {len(frames)} frames. Seed 42 grants and births {bursts}')


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as work:
        subprocess.run([Path(sys.argv[1]).resolve(), '--hidden', '--demo', '--atlas', 'scenario',
                        '--frames', '78', '--size', '1280', '720'], check=True, cwd=work,
                       env=dict(os.environ, PRKOS_ATLAS_CAPTURE='1'))
        capture, = (Path(work) / 'atlas-captures').glob('atlas-*')
        verify(capture)
