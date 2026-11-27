#!/usr/bin/env bash
# Run from any directory. Each process starts with fresh API objects and a warm OS file cache.
set -euo pipefail
project_dir=$(cd "$(dirname "$0")/.." && pwd)
output_dir=${1:?Supply a new results directory}
samples=${2:-100}
mkdir -p "$output_dir"
for round in 1 2 3; do
    order=(sdl gl)
    if [[ $round == 2 ]]; then
        order=(gl sdl)
    fi
    for backend in "${order[@]}" legacy; do
        directory="$output_dir/$round-$backend"
        mkdir -p "$directory"
        environment=(SDL_VIDEO_DRIVER=x11)
        if [[ $backend == gl ]]; then
            environment+=(MESA_GL_VERSION_OVERRIDE=3.3 MESA_GLSL_VERSION_OVERRIDE=330)
        fi
        # Pixel downloads and PNG encoding have separate lifetimes from every timed process.
        env "${environment[@]}" "$project_dir/build/linux-release/backend_probe" \
            "$backend" "$directory" "$samples" > "$directory/device.log" 2>&1
    done
done
for backend in gl sdl; do
    directory="$output_dir/capture-$backend"
    mkdir -p "$directory"
    env SDL_VIDEO_DRIVER=x11 MESA_GL_VERSION_OVERRIDE=3.3 MESA_GLSL_VERSION_OVERRIDE=330 \
        "$project_dir/build/linux-release/backend_probe" "$backend" "$directory" 1 capture > "$directory/device.log" 2>&1
done
