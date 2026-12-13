#!/bin/sh
# Run a JavaScript snippet against the terrain generator's JavaScript reference implementation.
#
# The C++ terrain generator in riotEngine/procgen/terrain is a port of the pure layers of the
# `terrainGen` prototype. When the port and the reference disagree, dump the same intermediate
# value from both sides and compare. This script loads the reference modules into one gjs
# (SpiderMonkey) process and then runs your snippet, which sees the global `Rock` object:
#
#     TERRAINGEN=/projects/terrainGen tools/terrain-reference/jsrun.sh tools/terrain-reference/golden.js
#     echo 'print(JSON.stringify(Rock.layout.DEFAULTS))' > /tmp/x.js && tools/terrain-reference/jsrun.sh /tmp/x.js
#
# Needs `gjs` (package gjs, part of a GNOME desktop). Node works too: replace `gjs` with `node`
# and `print` with `console.log`.
set -e
ROOT=${TERRAINGEN:-/projects/terrainGen}
[ -f "$ROOT/src/core.js" ] || { echo "Set TERRAINGEN to a checkout of the terrainGen reference" >&2; exit 2; }
[ -n "$1" ] || { echo "usage: $0 <script.js>" >&2; exit 2; }
TMP=$(mktemp "${TMPDIR:-/tmp}/jsrun-XXXXXX.js")
trap 'rm -f "$TMP"' EXIT
{
    echo "globalThis.performance = globalThis.performance || { now: () => Date.now() };"
    for module in core layout trace jsonc plates ribs strata terrain scene material materialbake; do
        cat "$ROOT/src/$module.js"
        echo ";"
    done
    cat "$1"
} > "$TMP"
gjs "$TMP"
