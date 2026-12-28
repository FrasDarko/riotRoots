#!/usr/bin/env python3
"""Verify that every #include respects the module layering of the workspace.

Usage:
    python3 tools/checkLayers.py [workspace root]        # exits 1 and lists violations
    ctest --preset release -R workspace.layers           # the same check, as a test

The rules below are the single written definition of the architecture. CMake enforces most of
them a second time through include directories; this script also catches what CMake cannot see
(a public header leaking a private one, SDL creeping into a headless layer, the editor's logic
reaching into its user interface) and reports each problem with file and line.

To add an engine module: create its folder, add it to ENGINE_MODULES with the modules it may use,
and list the same modules in its CMakeLists.txt.
"""
from __future__ import annotations

import re
import sys
from pathlib import Path

# Engine module folder (relative to prkosEngine/) -> modules it may include, directly or not.
ENGINE_MODULES: dict[str, set[str]] = {
    "buildInfo": set(),
    "core": set(),
    "math": set(),
    "settings": set(),
    "collision": {"math"},
    "motion/rig": {"math"},
    "motion/biped": {"math", "collision", "motion/rig"},
    "motion/crawler": {"math", "collision"},
    "motion/platformer": {"math", "collision"},
    "motion/animator": {"math", "collision", "motion/rig", "motion/biped", "motion/platformer"},
    "motion/layers": {"math", "settings", "collision", "motion/rig", "motion/biped", "motion/platformer", "motion/animator"},
    "motion/ballistics": {"math", "collision", "schrodinger"},
    "schrodinger": {"math", "collision"},
    "motion/profile": set(),
    "strike": {"math"},
    "input": set(),
    "model": {"math"},
    "procgen/vegetation": {"core", "math", "procgen/construction"},
    "procgen/construction": {"math", "model"},
    "procgen/figures": {"procgen/construction", "math", "model", "motion/rig", "motion/biped", "motion/crawler"},
    "procgen/bipedShell": {"procgen/construction", "math", "model", "motion/rig", "motion/biped"},
    "character": {"math", "collision", "model", "motion/rig", "motion/biped", "motion/crawler",
                  "procgen/figures", "procgen/bipedShell"},
    "geometry": {"core"},
    "sokrat": {"core", "geometry"},
    "procgen/backdrops": set(),
    "aether": {"core", "math", "geometry", "schrodinger", "procgen/backdrops"},
    "procgen/terrain": set(),                     # standard library only: a faithful port
    "procgen/terrainPaint": {"procgen/terrain"},
    "procgen/buildings": {"core", "geometry"},
    "procgen/terrainContact": {"core", "geometry", "procgen/terrain", "procgen/buildings"},
    "procgen/playground": {"core", "geometry", "motion/profile", "procgen/buildings"},
    "procgen/warren": {"core", "geometry", "motion/profile", "procgen/buildings"},
    "procgen/interiors": {"core", "geometry", "procgen/buildings"},
    "procgen/lightFixtures": {"core", "geometry", "procgen/buildings"},
    "rhizome": {"core", "math", "geometry", "procgen/buildings"},
    "level": {"core", "geometry", "motion/profile", "procgen/terrain", "procgen/buildings",
              "procgen/interiors", "procgen/lightFixtures", "procgen/playground", "procgen/warren"},
    "render": {"procgen/vegetation", "core", "math", "model", "geometry", "sokrat", "aether", "procgen/terrain", "procgen/terrainPaint",
               "procgen/buildings", "procgen/terrainContact"},
    "runtime": {"core", "geometry", "sokrat", "procgen/terrain", "procgen/terrainPaint", "procgen/buildings",
                "procgen/lightFixtures", "procgen/terrainContact", "level", "render"},
    "platform": {"core", "geometry", "input"},
}

# Third-party headers are confined to the layers that exist to wrap them.
SDL_MODULES = {"render", "platform"}            # everything else in the engine stays headless
JSON_IN_PUBLIC_HEADERS = False                   # file formats are an implementation detail

# Foundry folder -> Foundry folders it may include. "editing" is the headless, unit-tested core.
FOUNDRY_FOLDERS: dict[str, set[str]] = {
    "editing": set(),
    "graphics": set(),
    "ui": {"graphics"},
    "view": {"graphics", "editing"},
    "editor": {"editing", "graphics", "ui", "view"},
    "app": {"editing", "graphics", "ui", "view", "editor"},
    "tests": {"editing", "graphics", "ui", "view", "editor"},
}

# Seed & Sprocket folder -> game folders it may include. "play" is the headless, unit-tested rules; "arena"
# (a level's ground as the arena they are played in), "director" (the camera) and "view" are headless too; "stage" shows a
# session with the renderer; "practice" (what --practice adds to one) is headless; "puppetMaster" measures and commands characters by the same buttons a player has.
GAME_FOLDERS: dict[str, set[str]] = {
    "play": set(),
    "arena": {"play"},
    "puppetMaster": {"play"},
    "enemies": {"play"},
    "director": set(),
    "view": set(),
    "practice": {"play", "enemies", "view"},
    "stage": {"play"},
    "game": {"play", "arena", "enemies", "practice", "director", "view", "stage"},
    "app": {"game", "play", "arena", "enemies", "practice", "view", "stage"},
    "tests": {"play", "arena", "enemies", "practice", "director", "view", "puppetMaster"},
}

# Puppetworks folder -> Puppetworks folders it may include. "workbench" is the headless, unit-tested core.
# Besides its own folders and the engine, Puppetworks includes only the toolkit ("toolkit/...").
PUPPETWORKS_FOLDERS: dict[str, set[str]] = {
    "workbench": set(),
    "view": {"workbench"},
    "pages": {"workbench", "view"},
    "app": {"workbench", "view", "pages"},
    "tests": {"workbench", "view", "pages", "app"},
}

# MichelsonMorley folder -> its folders it may include. "studio" is the headless, unit-tested core; the panels draw
# the workbench of "app", and the app's demos and layout use the panels. Besides its own folders and the engine,
# it includes only the toolkit ("toolkit/...").
MICHELSON_MORLEY_FOLDERS: dict[str, set[str]] = {
    "studio": set(),
    "view": {"studio"},
    "panels": {"studio", "view", "app"},
    "app": {"studio", "view", "panels"},
    "tests": {"studio"},
}

NURSERY_FOLDERS: dict[str, set[str]] = {
    "studio": set(),
    "view": {"studio"},
    "panels": {"studio", "view"},
    "app": {"studio", "panels", "view"},
    "tests": {"studio"},
}

# The toolkit (toolkit/) is shared by the desktop tools: it includes the engine, Dear ImGui and SDL only.
# Its headless part (no SDL, no ImGui) is what a tool's headless core may use.
TOOLKIT_HEADLESS = {"toolkit/graph.hpp", "toolkit/params.hpp"}

INCLUDE = re.compile(r'^\s*#\s*include\s*([<"])([^>"]+)[>"]')


def engine_module_of(include: str) -> str | None:
    """Map "prkos/procgen/buildings/buildings.hpp" to "procgen/buildings"."""
    if not include.startswith("prkos/"):
        return None
    rest = include[len("prkos/"):]
    for module in sorted(ENGINE_MODULES, key=len, reverse=True):
        if rest.startswith(module + "/"):
            return module
    return ""


# What test programs share (prkosEngine/tests/support/testing). Only files in a folder "tests" may use it.
TEST_SUPPORT = "testing/"


def includes(path: Path):
    """Line, whether in angle brackets, and header of every #include but a test's of TEST_SUPPORT."""
    for number, line in enumerate(path.read_text(encoding="utf-8").splitlines(), 1):
        match = INCLUDE.match(line)
        if match and not (match.group(2).startswith(TEST_SUPPORT) and "tests" in path.parts):
            yield number, match.group(1) == "<", match.group(2)


def check_engine(root: Path, problems: list[str]) -> None:
    engine = root / "prkosEngine"
    for module, allowed in ENGINE_MODULES.items():
        folder = engine / module
        if not (folder / "CMakeLists.txt").is_file():
            problems.append(f"{folder.relative_to(root)}: module listed in checkLayers.py has no CMakeLists.txt")
            continue
        for path in sorted(folder.rglob("*.[ch]pp")):
            public = "include" in path.relative_to(folder).parts[:1]
            where = path.relative_to(root)
            for number, system, include in includes(path):
                target = engine_module_of(include)
                if target == "":
                    problems.append(f"{where}:{number}: unknown engine header \"{include}\"")
                elif target is not None:
                    if not (engine / target / "include" / include).is_file():
                        problems.append(f"{where}:{number}: \"{include}\" does not exist")
                    if target != module and target not in allowed:
                        problems.append(
                            f"{where}:{number}: {module} may not include {target} (\"{include}\")")
                elif include.startswith("SDL3/"):
                    if module not in SDL_MODULES:
                        problems.append(f"{where}:{number}: {module} must stay headless, no SDL")
                elif include.startswith("nlohmann/"):
                    if public and not JSON_IN_PUBLIC_HEADERS:
                        problems.append(f"{where}:{number}: public header exposes nlohmann/json")
                elif include.startswith("imgui"):
                    problems.append(f"{where}:{number}: the engine never uses Dear ImGui")
                elif not system:
                    # A quoted, non-engine include is a private header beside the source file.
                    if public:
                        problems.append(f"{where}:{number}: public header includes private \"{include}\"")
                    elif not (path.parent / include).is_file() and not (folder / "src" / include).is_file():
                        problems.append(f"{where}:{number}: private header \"{include}\" not found in {module}/src")
    # Engine tests may reach private headers, but only by their explicit "<module>/src/..." path.
    for path in sorted((engine / "tests").rglob("*.[ch]pp")):
        where = path.relative_to(root)
        for number, system, include in includes(path):
            if engine_module_of(include) == "":
                problems.append(f"{where}:{number}: unknown engine header \"{include}\"")
            if include.startswith("imgui"):
                problems.append(f"{where}:{number}: the engine never uses Dear ImGui")


def check_application(root: Path, name: str, folders: dict[str, set[str]] | None,
                      problems: list[str]) -> None:
    base = root / name
    for path in sorted(base.rglob("*.[ch]pp")):
        where = path.relative_to(root)
        own = path.relative_to(base).parts[0]
        for number, system, include in includes(path):
            target = engine_module_of(include)
            if target == "":
                problems.append(f"{where}:{number}: unknown engine header \"{include}\"")
            elif target is not None and not (root / "prkosEngine" / target / "include" / include).is_file():
                problems.append(f"{where}:{number}: \"{include}\" does not exist")
            if name == "seedAndSprocket" and (include.startswith("imgui") or include.startswith("foundry/")
                                              or include.startswith("toolkit/")):
                problems.append(f"{where}:{number}: the game may not depend on the editor, the toolkit or Dear ImGui")
            if name == "puppetworks" and own == "workbench" and (
                    include.startswith("SDL3/") or include.startswith("imgui") or target in ("render", "platform")
                    or (include.startswith("toolkit/") and include not in TOOLKIT_HEADLESS)):
                problems.append(f"{where}:{number}: puppetworks/workbench must stay headless (no SDL, no ImGui)")
            if name == "puppetworks" and not system and target is None and folders \
                    and include.split("/")[0] not in folders \
                    and not include.startswith(("toolkit/", "play/", "puppetMaster/", "stage/")):
                problems.append(f"{where}:{number}: puppetworks includes only its folders, the toolkit, the play, "
                                "PuppetMaster and stage libraries and the engine")
            if name in ("michelsonMorley", "nursery") and own == "studio" and (
                    include.startswith("SDL3/") or include.startswith("imgui") or target in ("render", "platform")
                    or (include.startswith("toolkit/") and include not in TOOLKIT_HEADLESS)):
                problems.append(f"{where}:{number}: {name}/studio must stay headless (no SDL, no ImGui)")
            if name in ("michelsonMorley", "nursery") and not system and target is None and folders \
                    and include.split("/")[0] not in folders and not include.startswith("toolkit/"):
                problems.append(f"{where}:{number}: {name} includes only its folders, the toolkit and the "
                                "engine")
            if name == "foundry" and own == "editing" and (
                    include.startswith("SDL3/") or include.startswith("imgui")):
                problems.append(f"{where}:{number}: foundry/editing must stay headless (no SDL, no ImGui)")
            if name == "seedAndSprocket" and own in (
                    "play", "arena", "enemies", "practice", "puppetMaster", "director") and (
                    include.startswith("SDL3/") or target in ("render", "platform")):
                problems.append(f"{where}:{number}: seedAndSprocket/{own} must stay headless (no SDL, no drawing)")
            if folders and not system and target is None:
                first = include.split("/")[0]
                if first in folders and first != own and first not in folders.get(own, set()):
                    problems.append(f"{where}:{number}: {name}/{own} may not include {name}/{first}")


def check_toolkit(root: Path, problems: list[str]) -> None:
    base = root / "toolkit"
    for path in sorted(base.rglob("*.[ch]pp")):
        where = path.relative_to(root)
        mine = "toolkit/" + path.with_suffix(".hpp").name
        headless = mine in TOOLKIT_HEADLESS or path.relative_to(base).parts[0] == "tests"
        for number, system, include in includes(path):
            target = engine_module_of(include)
            if target == "":
                problems.append(f"{where}:{number}: unknown engine header \"{include}\"")
            elif target is not None and not (root / "prkosEngine" / target / "include" / include).is_file():
                problems.append(f"{where}:{number}: \"{include}\" does not exist")
            if not system and target is None and not include.startswith("toolkit/"):
                problems.append(f"{where}:{number}: the toolkit includes only the engine, Dear ImGui and SDL")
            if headless and (include.startswith("SDL3/") or include.startswith("imgui")
                             or include.startswith("backends/") or target in ("render", "platform")
                             or (include.startswith("toolkit/") and include not in TOOLKIT_HEADLESS)):
                problems.append(f"{where}:{number}: the toolkit's headless part has no SDL and no ImGui")


def main() -> int:
    root = Path(sys.argv[1] if len(sys.argv) > 1 else Path(__file__).resolve().parent.parent)
    problems: list[str] = []
    check_engine(root, problems)
    check_application(root, "foundry", FOUNDRY_FOLDERS, problems)
    check_application(root, "seedAndSprocket", GAME_FOLDERS, problems)
    check_toolkit(root, problems)
    check_application(root, "puppetworks", PUPPETWORKS_FOLDERS, problems)
    check_application(root, "michelsonMorley", MICHELSON_MORLEY_FOLDERS, problems)
    check_application(root, "nursery", NURSERY_FOLDERS, problems)
    for problem in problems:
        print(problem)
    if problems:
        print(f"\n{len(problems)} layering violation(s). The rules are at the top of tools/checkLayers.py.")
        return 1
    print(f"Layering holds: {len(ENGINE_MODULES)} engine modules, foundry, seedAndSprocket, toolkit, puppetworks, "
          "michelsonMorley and nursery.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
