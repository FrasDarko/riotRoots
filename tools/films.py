#!/usr/bin/env python3
"""Film the batter's moves in the mechanics room: the same keys and the same moments every time, so that two
builds can be laid side by side.

    tools/films.py build/release/bin/seed-and-sprocket out/ [move ...] [--silhouette | --above] [--look earlier]

Writes one sheet of twelve pictures per move. The moves and their keys are below; `seed-and-sprocket --film`
plays any other film (seedAndSprocket/game/film.hpp).
"""
import argparse
import json
import pathlib
import subprocess
import tempfile

LEVELS = pathlib.Path(__file__).resolve().parent.parent / "assets/levels"
ROOM = "demos/mechanics-room.json"


def key(name, at, seconds=.05):
    return {"key": name, "at": at, "for": seconds}


# One large picture instead of a sheet of twelve.
ONE = {"pictures": 1, "columns": 1, "cellWidth": 1600, "cellHeight": 900}


def aimed(way, air):
    """A strike at an orb with a key held, and how the orb flies off: one picture."""
    held = [key(way, .3, .6)] if way else []
    jump = [key("jump", .42, .4)] if air else []
    spot, middle = ([9.1, -3.8], -4.2) if air else ([9.1, -1.], -2.4)
    return ([8, 0], [key("right", .1, .05), key("swing", .6, .05), *jump, *held], (.76, .76),
            {"enemies": [spot], "ways": True, "widthM": 9, "focus": [10.5, middle], "pictures": 1, "columns": 1,
             "cellWidth": 640, "cellHeight": 360})


# name: (where she starts, keys, first and last picture, more of the film's own settings and its "level")
MOVES = {
    "idle": ([6, 0], [], (.6, 2.6)),
    "run": ([4, 0], [key("right", .1, 3)], (.75, 1.3)),
    "turn": ([6, 0], [key("right", .1, .9), key("left", 1., .8)], (.95, 1.4)),
    "jump": ([4, 0], [key("right", .1, 3), key("jump", .6, .4)], (.58, 1.12)),
    "double-jump": ([4, 0], [key("right", .1, 3), key("jump", .6, .3), key("jump", .95, .3)], (.9, 1.55)),
    "aerial": ([4, 0], [key("right", .1, 3), key("aerial", .6, .4)], (.58, 1.12)),
    # A short jump comes up just below the low platform in the mechanics room.
    "ledge": ([64.65, 0], [key("right", .1, 1.1), key("jump", .3, .05)], (.38, 1.04)),
    "wall-slide": ([29, 0], [key("right", .1, 3), key("jump", .3, .4), key("jump", .75, .4)], (.7, 1.6)),
    "wall-jump": ([29, 0], [key("right", .1, 1.2), key("jump", .3, .4), key("jump", .75, .4), key("jump", 1.3, .3),
                            key("left", 1.3, 1.)], (1.2, 1.75)),
    # Held on the wall on either side: hand and feet stay where they are on it.
    "wall-right": ([29, 0], [key("right", .1, 3), key("jump", .3, .4), key("jump", .75, .4)], (1.45, 2.)),
    "wall-left": ([31.5, 0], [key("left", .1, 3), key("jump", .3, .4), key("jump", .75, .4)], (1.45, 2.)),
    "strike-wall-left": ([31.5, 0], [key("left", .1, 3), key("jump", .3, .4), key("jump", .75, .4),
                                     key("swing", 1.55, .05)], (1.55, 1.85)),
    "strike-wall-jump": ([29, 0], [key("right", .1, 1.2), key("jump", .3, .4), key("jump", .75, .4), key("jump", 1.3, .3),
                                   key("left", 1.3, 1.), key("swing", 1.38, .05)], (1.38, 1.68)),
    "roll": ([68, -7.8], [key("left", .1, 3)], (.75, 1.6)),
    "strike-standing": ([6, 0], [key("right", .1, .05), key("swing", .6, .05)], (.6, .9)),
    "strike-running": ([4, 0], [key("right", .1, 3), key("swing", .9, .05)], (.9, 1.2)),
    "strike-jumping": ([4, 0], [key("right", .1, 3), key("jump", .6, .4), key("swing", .72, .05)], (.72, 1.02)),
    "strike-double-jump": ([4, 0], [key("right", .1, 3), key("jump", .6, .3), key("jump", .95, .3),
                                    key("swing", 1.1, .05)], (1.1, 1.4)),
    "strike-wall": ([29, 0], [key("right", .1, 3), key("jump", .3, .4), key("jump", .75, .4),
                              key("swing", 1.35, .05)], (1.35, 1.65)),
    "strike-up": ([6, 0], [key("right", .1, .05), key("up", .5, .5), key("swing", .6, .05)], (.6, .9)),
    "strike-down": ([6, 0], [key("right", .1, .05), key("down", .6, .4), key("swing", .6, .05)], (.6, .9)),
    "strike-jumping-up": ([4, 0], [key("right", .1, 3), key("jump", .6, .4), key("up", .7, .4), key("swing", .8, .05)],
                          (.8, 1.1)),
    "strike-jumping-down": ([4, 0], [key("right", .1, 3), key("jump", .6, .4), key("down", .7, .4),
                                     key("swing", .8, .05)], (.8, 1.1)),
    "strike-rolling": ([68, -7.8], [key("left", .1, 3), key("swing", 1.0, .05)], (1.0, 1.3)),
    # Up between the shaft's two walls, and three jumps in a row off one of them: she presses jump by herself.
    "climb-shaft": ([30, 0], [], (.3, 2.6), {"climb": {"from": .1, "to": 2.7}, "path": True}),
    "one-wall": ([31.5, 0], [], (.55, 1.72), {"climb": {"from": .1, "to": 1.6, "walls": 1}, "path": True,
                                               "widthM": 13, "focus": [30.5, -6.5]}),
    "climb-shaft-way": ([30, 0], [], (3.4, 3.4), {"climb": {"from": .1, "to": 3.5}, "path": True, "widthM": 40,
                                                  "focus": [30, -11], **ONE}),
    # An orb sent off in the hall, until it bursts; and off the rock of the open ground.
    "bounces": ([20, 0], [key("up", .3, .6), key("swing", .6, .05)], (5.2, 5.2),
                {"enemies": [[21.1, -1.]], "ways": True, "widthM": 27, "focus": [13, -5], **ONE}),
    "bounces-corridor": ([36, 0], [key("up", .3, .6), key("swing", .6, .05)], (1.7, 1.7),
                         {"enemies": [[37.1, -1.]], "ways": True, "widthM": 20, "focus": [43, -2.5], **ONE}),
    "bounces-rock": ([40, 16], [key("up", .3, .6), key("swing", .6, .05)], (3.4, 3.4),
                     {"level": "examples/rock-gallery.json", "enemies": [[41.1, 15.2]], "ways": True, "widthM": 21,
                      "focus": [41.5, 12.2], **ONE}),
    # Up and down a slope of the open ground, at a run and at a walk.
    "slope-up": ([60, 15], [key("left", .1, 3)], (.55, 1.25), {"level": "examples/rock-gallery.json"}),
    "slope-down": ([42, 7], [key("right", .1, 3)], (.75, 1.45), {"level": "examples/rock-gallery.json"}),
    "slope-walk": ([56.5, 15], [key("left", .1, 6), key("walk", .1, 6)], (1.2, 3.2),
                   {"level": "examples/rock-gallery.json"}),
    # Hit again as it comes back from the wall, this time up; and a row of orbs sent off by one strike.
    "again": ([22.4, 0], [key("right", .05, .05), key("jump", .1, .5), key("swing", .35, .05), key("swing", .55, .05),
                          key("up", .5, .3)],
              (.92, .92), {"enemies": [[23.5, -4.2]], "ways": True, "widthM": 13, "focus": [20, -3.9], **ONE}),
    "row": ([6, 0], [key("right", .05, .05), key("swing", .1, .05)], (.7, .7),
            {"enemies": [[7.1, -1.], [8.6, -1.], [10.1, -1.], [11.6, -1.]], "ways": True, "widthM": 12,
             "focus": [11, -2.4], **ONE}),
    # Straight ahead, up and down, on the ground and in a jump.
    **{f"aim-{where}-{name}": aimed(way, where == "air")
       for where in ("ground", "air") for name, way in (("ahead", ""), ("up", "up"), ("down", "down"))},
}


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("game", type=pathlib.Path)
    parser.add_argument("out", type=pathlib.Path)
    parser.add_argument("moves", nargs="*", help="all of them when none is named")
    parser.add_argument("--silhouette", action="store_true")
    parser.add_argument("--above", action="store_true", help="from above, the plane of play a line")
    parser.add_argument("--look", default="layered", choices=["layered", "earlier"])
    parser.add_argument("--width", type=float, default=5.6, help="metres of the level a picture shows")
    parser.add_argument("--day", default=".2", help="the hour, as --day-start")
    options = parser.parse_args()
    options.out.mkdir(parents=True, exist_ok=True)
    for name in options.moves or MOVES:
        spawn, keys, (first, last), *more = MOVES[name]
        more = dict(more[0]) if more else {}
        level = LEVELS / more.pop("level", ROOM)
        film = {"spawn": spawn, "widthM": options.width, "keys": keys, "from": first, "to": last,
                "pictures": 12, "silhouette": options.silhouette, "above": options.above, "look": options.look,
                **more}
        with tempfile.NamedTemporaryFile("w", suffix=".json") as file:
            json.dump(film, file)
            file.flush()
            kind = "-silhouette" if options.silhouette else "-above" if options.above else ""
            sheet = options.out / f"{name}{kind}.png"
            done = subprocess.run([options.game, level, "--film", file.name, "--film-to", sheet, "--hidden",
                                   "--day-start", options.day], capture_output=True, text=True, timeout=900)
            if done.returncode:
                raise SystemExit(f"{name}: exit {done.returncode}\n{done.stderr[-1500:]}")
            print(sheet)


if __name__ == "__main__":
    main()
