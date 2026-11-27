#!/usr/bin/env bash
# Check out a fixed upstream distribution into the ignored SDK, including its SDL backends and font.
set -euo pipefail
project_dir=$(cd "$(dirname "$0")/.." && pwd)
sdk="$project_dir/.local"
mkdir -p "$sdk/downloads"
archive="$sdk/downloads/imgui-1.91.9b.tar.gz"
if [[ ! -f "$archive" ]]; then
    curl --fail --location --retry 2 https://codeload.github.com/ocornut/imgui/tar.gz/refs/tags/v1.91.9b -o "$archive.part"
    mv "$archive.part" "$archive"
fi
echo "8e1bbc76c71d74fef2fb85db7e7ca8eba13d6a86623c54992b60162db554ffdb  $archive" | sha256sum --check
tar -xzf "$archive" -C "$sdk"
