#!/usr/bin/env bash
# Local SDK for an Ubuntu 22.04 x86_64 desktop with its normal X11/LLVM runtime.
set -euo pipefail
project_dir=$(cd "$(dirname "$0")/.." && pwd)
sdk="$project_dir/.local"
mkdir -p "$sdk/downloads"
cd "$sdk/downloads"

mapfile -t packages < "$project_dir/tools/jammy-packages.lock"
apt-get download "${packages[@]}"
for package in "${packages[@]}"; do
    name=${package%%=*}
    version=${package#*=}
    matched=false
    for archive in "${name}"_*.deb; do
        if [[ $(dpkg-deb -f "$archive" Version) == "$version" ]]; then
            dpkg-deb -x "$archive" "$sdk/tools"
            matched=true
            break
        fi
    done
    if [[ "$matched" != true ]]; then
        echo "Missing pinned Ubuntu package: $package" >&2
        exit 1
    fi
done

# Ubuntu splits development symlinks from runtime libraries. Resolve against the host ABI.
lib_dir="$sdk/tools/usr/lib/x86_64-linux-gnu"
for link in "$lib_dir"/*.so; do
    if [[ -L "$link" && ! -e "$link" ]]; then
        runtime=$(readlink "$link")
        if [[ -f "/usr/lib/x86_64-linux-gnu/$runtime" ]]; then
            ln -s "/usr/lib/x86_64-linux-gnu/$runtime" "$lib_dir/$runtime"
        fi
    fi
done

# Keep the local LLVM library search path scoped to the formatter and static analyzer.
mkdir -p "$sdk/bin"
cat > "$sdk/bin/clang-format-13" <<'LLVMTOOL'
#!/usr/bin/env bash
set -eu
sdk=$(cd "$(dirname "$0")/.." && pwd)
export LD_LIBRARY_PATH="$sdk/tools/usr/lib/x86_64-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
exec "$sdk/tools/usr/bin/${0##*/}" "$@"
LLVMTOOL
chmod +x "$sdk/bin/clang-format-13"
ln -sf clang-format-13 "$sdk/bin/clang-tidy-13"

archive=SDL3-3.4.2.tar.gz
if [[ ! -f "$archive" ]]; then
    curl --fail --location --retry 2 "https://github.com/libsdl-org/SDL/releases/download/release-3.4.2/$archive" -o "$archive.part"
    mv "$archive.part" "$archive"
fi
echo "ef39a2e3f9a8a78296c40da701967dd1b0d0d6e267e483863ce70f8a03b4050c  $archive" | sha256sum --check
tar -xf "$archive" -C "$sdk"
export PATH="$sdk/tools/usr/bin:$PATH"
export C_INCLUDE_PATH="$sdk/tools/usr/include"
export CPLUS_INCLUDE_PATH="$sdk/tools/usr/include"
cmake -S "$sdk/SDL3-3.4.2" -B "$sdk/sdl-build" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$sdk/sdl" \
    -DCMAKE_INCLUDE_PATH="$sdk/tools/usr/include" -DCMAKE_LIBRARY_PATH="$lib_dir" \
    -U HAVE_OPENGL -U HAVE_OPENGL_GLX -DSDL_OPENGL=ON -DSDL_X11=ON -DSDL_AUDIO=OFF -DSDL_CAMERA=OFF -DSDL_JOYSTICK=OFF \
    -DSDL_HAPTIC=OFF -DSDL_SENSOR=OFF -DSDL_TEST_LIBRARY=OFF
cmake --build "$sdk/sdl-build" --parallel 3
cmake --install "$sdk/sdl-build"

"$project_dir/tools/bootstrap-imgui.sh"
