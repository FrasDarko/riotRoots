"""Build a configured native tree and recover if compiler inputs were edited during compilation.

Usage: python3 tools/verifyBuild.py BUILD_DIR [-j JOBS] [--target TARGET ...]
A normal invocation remains incremental. A detected race retries with a clean, stable output tree.
"""
import argparse
from pathlib import Path
import subprocess
import sys


def inputs(root):
    # Modification time also detects an editor that changed a header and later restored the old text.
    files = [root / "CMakeLists.txt", root / "CMakePresets.json"]
    for folder in ("apps", "include", "src", "tests", "shaders", "cmake"):
        for path in (root / folder).rglob("*"):
            if path.suffix in (".cpp", ".hpp", ".inc", ".vert", ".frag", ".cmake"):
                files.append(path)
    result = {}
    for path in files:
        try:
            stat = path.stat()
        except FileNotFoundError:
            continue
        result[path] = (stat.st_mtime_ns, stat.st_size)
    return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("build", type=Path)
    parser.add_argument("-j", type=int, default=2)
    parser.add_argument("--target", nargs="+")
    args = parser.parse_args()
    root = Path(__file__).resolve().parents[1]
    cache = (args.build / "CMakeCache.txt").read_text()
    if f"CMAKE_HOME_DIRECTORY:INTERNAL={root}" not in cache.splitlines():
        parser.error("Choose a configured build directory for this source checkout")
    command = ["cmake", "--build", str(args.build), "-j", str(args.j)]
    if args.target:
        command += ["--target", *args.target]
    clean = False
    while True:
        before = inputs(root)
        status = subprocess.run(command + (["--clean-first"] if clean else [])).returncode
        after = inputs(root)
        touched = sorted(path for path in before.keys() | after.keys() if before.get(path) != after.get(path))
        if not touched:
            return status
        print("Compilation overlapped edits to " + ", ".join(str(p.relative_to(root)) for p in touched),
              file=sys.stderr, flush=True)
        if clean:
            print("Inputs changed again during the clean retry. Build verification is incomplete.", file=sys.stderr)
            return 1
        clean = True


if __name__ == "__main__":
    sys.exit(main())
