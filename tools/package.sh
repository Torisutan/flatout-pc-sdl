#!/bin/bash
# Builds the package for other distributions: package.sh OUTPUT. Meant for a container with an old system (see .github/workflows/build.yml), as root:
#   docker run --rm -v "$PWD":/source:ro -v "$PWD/build/package":/output ubuntu:22.04 bash /source/tools/package.sh /output
# SDL3 is inside of the program and loads X11, Wayland, sound and OpenGL of the system when it starts.
set -e
SOURCE=$(cd "$(dirname "$0")/.." && pwd); OUTPUT=$1; WORK=${WORK:-/tmp/work}
SDL_VERSION=3.4.22
SDL_SHA256=60311d7eb782ba4db8dcf29c01c25e04071973a464a31dd96016dcdbe3ec9427
export DEBIAN_FRONTEND=noninteractive
apt-get update -qq
apt-get install -qq -y --no-install-recommends ca-certificates curl build-essential cmake squashfs-tools ninja-build pkg-config xz-utils \
	libasound2-dev libpulse-dev libpipewire-0.3-dev libdbus-1-dev libudev-dev libusb-1.0-0-dev libgl1-mesa-dev libegl1-mesa-dev libgles2-mesa-dev libdrm-dev libgbm-dev \
	libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxfixes-dev libxi-dev libxss-dev libxtst-dev libwayland-dev libxkbcommon-dev libdecor-0-dev > /dev/null
mkdir -p "$WORK" "$OUTPUT"
cd "$WORK"
curl -sSfL -o sdl.tar.gz "https://github.com/libsdl-org/SDL/releases/download/release-$SDL_VERSION/SDL3-$SDL_VERSION.tar.gz"
echo "$SDL_SHA256  sdl.tar.gz" | sha256sum -c -
tar xf sdl.tar.gz
cmake -S "SDL3-$SDL_VERSION" -B sdl -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$WORK/prefix" -DSDL_SHARED=OFF -DSDL_STATIC=ON -DSDL_TEST_LIBRARY=OFF > sdl.log
cmake --build sdl > sdl-build.log || { tail -40 sdl-build.log; exit 1; }
cmake --install sdl > /dev/null
cmake -S "$SOURCE" -B flatout -G Ninja -DSTATIC_SDL=ON -DCMAKE_PREFIX_PATH="$WORK/prefix"
cmake --build flatout > flatout-build.log || { grep -A5 error flatout-build.log | head -60; exit 1; }

VERSION=$(sed -n 's/^project(flatout VERSION \([0-9.]*\).*/\1/p' "$SOURCE/CMakeLists.txt")
case $(uname -m) in x86_64) ARCH=x64;; aarch64) ARCH=arm64;; esac
NAME=flatout-sdl-$VERSION-linux-$ARCH
rm -rf "$NAME"; mkdir "$NAME"
objcopy --only-keep-debug flatout/flatout "$NAME.debug"
strip -o "$NAME/flatout-sdl" flatout/flatout
strip -o "$NAME/flatout-server" flatout/flatout-server
cp "$SOURCE/port/server/flatout-server.service" "$SOURCE/port/server/flatout-server.ini" "$NAME/"
cp "$SOURCE"/LICENSE "$SOURCE"/THIRD_PARTY.md "$NAME/"
# RecompLauncher wants the exact name of the AppImage in the release, with the version
sed "s/flatout-sdl-linux-x64\.AppImage/flatout-sdl-$VERSION-linux-$ARCH.AppImage/" "$SOURCE/recomplauncher.json" > "$NAME/recomplauncher.json"
grep -q "\"flatout-sdl-$VERSION-linux-$ARCH.AppImage\"" "$NAME/recomplauncher.json"
cp "$SOURCE/docs/PLAYERS.md" "$NAME/README.md"
mkdir "$NAME/licenses"
cp "SDL3-$SDL_VERSION/LICENSE.txt" "$NAME/licenses/SDL3.txt"
cp "$SOURCE/third_party/lua-5.0.2/COPYRIGHT" "$NAME/licenses/Lua.txt"
cp "$SOURCE/third_party/zlib-1.1.4/README" "$NAME/licenses/zlib.txt"
cp "$SOURCE/third_party/monocypher/LICENCE.md" "$NAME/licenses/Monocypher.txt"
cp "$SOURCE/third_party/vulkan/LICENSE" "$NAME/licenses/Vulkan-Headers.txt"
cp "$SOURCE/third_party/fsr3/LICENSE.txt" "$NAME/licenses/FSR3.txt"
cat "$SOURCE/third_party/theora/COPYING" "$SOURCE/third_party/theora/LICENSE" > "$NAME/licenses/theora.txt"
tar cJf "$OUTPUT/$NAME.tar.xz" --owner=0 --group=0 "$NAME"
xz -T0 -c "$NAME.debug" > "$OUTPUT/$NAME.debug.xz"

# The AppImage: a small program that mounts the folder behind it. The program finds its files from its own place, so the folder also works unpacked
RUNTIME=runtime-$(uname -m)
case $ARCH in
	x64) RUNTIME_SHA256=2fca8b443c92510f1483a883f60061ad09b46b978b2631c807cd873a47ec260d;;
	arm64) RUNTIME_SHA256=00cbdfcf917cc6c0ff6d3347d59e0ca1f7f45a6df1a428a0d6d8a78664d87444;;
esac
curl -sSfL -o "$RUNTIME" "https://github.com/AppImage/type2-runtime/releases/download/20251108/$RUNTIME"
echo "$RUNTIME_SHA256  $RUNTIME" | sha256sum -c -
rm -rf AppDir; mkdir -p AppDir/usr/bin AppDir/usr/share/doc/flatout-sdl
cp "$NAME/flatout-sdl" AppDir/usr/bin/
cp -r "$NAME"/LICENSE "$NAME"/THIRD_PARTY.md "$NAME"/README.md "$NAME"/licenses AppDir/usr/share/doc/flatout-sdl/
echo "The start of the AppImage is https://github.com/AppImage/type2-runtime, release 20251108, under the MIT License. It contains libfuse (LGPL 2.1), squashfuse (BSD), zlib and zstd (BSD), musl (MIT)." \
	> AppDir/usr/share/doc/flatout-sdl/licenses/AppImage.txt
cp "$NAME"/recomplauncher.json "$SOURCE"/port/linux/flatout-sdl.desktop "$SOURCE"/port/linux/flatout-sdl.png AppDir/
ln -s flatout-sdl.png AppDir/.DirIcon
ln -s usr/bin/flatout-sdl AppDir/AppRun
mksquashfs AppDir appdir.squashfs -root-owned -noappend -comp zstd -quiet > /dev/null
cat "$RUNTIME" appdir.squashfs > "$OUTPUT/$NAME.AppImage"
chmod +x "$OUTPUT/$NAME.AppImage"
rm -rf squashfs-root; "$OUTPUT/$NAME.AppImage" --appimage-extract > /dev/null
(cd / && env -u APPIMAGE "$WORK/squashfs-root/AppRun" --version | head -1)
"$OUTPUT/$NAME.AppImage" --appimage-extract-and-run --version | head -1

echo "== libraries the program needs from the system"
objdump -p "$NAME/flatout-sdl" | grep NEEDED
objdump -T "$NAME/flatout-sdl" | grep -o 'GLIBC_[0-9.]*' | sort -Vu | tail -1
# Everything else would be missing on some systems
if objdump -p "$NAME/flatout-sdl" | grep NEEDED | grep -vE 'libc\.so|libm\.so|libpthread|libdl|librt|ld-linux'; then echo "unexpected library"; exit 1; fi
"$NAME/flatout-sdl" --version | head -1
# Without the game it has to say so and end
if "$NAME/flatout-sdl" --data /nonexistent 2> message.txt; then echo "no error without the game"; exit 1; fi
grep -q "Cannot open the folder" message.txt
