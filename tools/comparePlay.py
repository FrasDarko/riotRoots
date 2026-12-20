#!/usr/bin/env python3
"""Check that play does not depend on how it is drawn.

Runs the game's demo, whose clock is its own, with many ways of drawing it and with the camera elsewhere, and
compares how play stood after every frame (--play-log): the same fixed steps and the same state, bit for bit.
A run that starts elsewhere has to differ, or the comparison would see nothing. Needs a GPU.

    tools/comparePlay.py build/release/bin/seed-and-sprocket assets/levels/examples/set-in-rock.json
"""
import concurrent.futures
import pathlib
import subprocess
import sys
import tempfile

FRAMES = 330  # the demo's pitch, hit, run and jump, at 60 a second
PLAIN = []
DRAWN = {
    "half the detail, no lamps": ["--detail", "half", "--no-lamps"],
    "a quarter of the detail, short days": ["--detail", "quarter", "--day", "3"],
    "nothing prepared ahead": ["--without", "resident,foresight,elsewhere,way,kept-textures,interim"],
    "every shadow anew, every triangle": ["--without", "shadow-depth,shadow-steps,shadow-scale,near-buildings"],
    "little room for the rock": ["--rock-memory", "16", "--day", "20"],
    "the camera elsewhere": ["--focus", "30", "0", "60"],
}
ELSEWHERE = ["--spawn", "12", "18"]


def play(game, level, folder, number, options):
    log = folder / f"{number}.csv"
    command = [game, level, "--hidden", "--demo", "--frames", str(FRAMES), "--play-log", log, *options]
    done = subprocess.run([str(part) for part in command], capture_output=True, text=True, timeout=240)
    if done.returncode != 0:
        raise SystemExit(f"{' '.join(options)}: exit {done.returncode}\n{done.stderr[-2000:]}")
    return log.read_text().splitlines()


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    game, level = map(pathlib.Path, sys.argv[1:])
    runs = [("as usual", PLAIN), *DRAWN.items(), ("started elsewhere", ELSEWHERE)]
    with tempfile.TemporaryDirectory() as name, concurrent.futures.ThreadPoolExecutor(3) as pool:
        folder = pathlib.Path(name)
        logs = list(pool.map(lambda run: play(game, level, folder, *run), [(i, o) for i, (_, o) in enumerate(runs)]))
    usual, *others, elsewhere = logs
    failed = len(usual) < FRAMES  # (the first picture is shown before play goes on)
    print(f"as usual: {len(usual) - 1} frames, {usual[-1].split(',')[1]} fixed steps")
    for (what, _), log in zip(runs[1:], others):
        apart = next((i for i, (a, b) in enumerate(zip(usual, log)) if a != b), None)
        if apart is None and len(log) != len(usual):
            apart = min(len(log), len(usual))
        print(f"{what}: " + ("the same" if apart is None else f"another from frame {apart - 1} on"))
        failed = failed or apart is not None
    if elsewhere == usual:
        print("a run that starts elsewhere is the same: nothing is compared")
        failed = True
    raise SystemExit(1 if failed else 0)


if __name__ == "__main__":
    main()
