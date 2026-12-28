#!/bin/bash
# Builds the package for Windows on Linux: package-windows.sh OUTPUT. Meant for a container, as root:
#   docker run --rm -v "$PWD":/source:ro -v "$PWD/build/package":/output debian:trixie bash /source/tools/package-windows.sh /output
set -e
SOURCE=$(cd "$(dirname "$0")/.." && pwd); OUTPUT=$1; WORK=${WORK:-/tmp/work}
SDL_VERSION=3.4.22
SDL_SHA256=ae41d22d9ce52214e9d691415caaa1205d9e3eedd0a903a87b0202dba73975c0
export DEBIAN_FRONTEND=noninteractive
apt-get update -qq
apt-get install -qq -y --no-install-recommends ca-certificates curl cmake ninja-build g++-mingw-w64-x86-64-posix zip xz-utils > /dev/null
mkdir -p "$WORK" "$OUTPUT"
cd "$WORK"
curl -sSfL -o sdl.tar.gz "https://github.com/libsdl-org/SDL/releases/download/release-$SDL_VERSION/SDL3-devel-$SDL_VERSION-mingw.tar.gz"
echo "$SDL_SHA256  sdl.tar.gz" | sha256sum -c -
tar xf sdl.tar.gz
SDL=$WORK/SDL3-$SDL_VERSION
cmake -S "$SOURCE" -B flatout -G Ninja -DCMAKE_TOOLCHAIN_FILE="$SOURCE/port/windows/toolchain.cmake" -DCMAKE_PREFIX_PATH="$SDL/x86_64-w64-mingw32"
cmake --build flatout > flatout-build.log || { grep -A5 error flatout-build.log | head -60; exit 1; }

VERSION=$(sed -n 's/^project(flatout VERSION \([0-9.]*\).*/\1/p' "$SOURCE/CMakeLists.txt")
NAME=flatout-sdl-$VERSION-windows-x64
rm -rf "$NAME"; mkdir -p "$NAME/licenses"
x86_64-w64-mingw32-objcopy --only-keep-debug flatout/flatout.exe "$NAME.debug"
x86_64-w64-mingw32-strip -o "$NAME/flatout-sdl.exe" flatout/flatout.exe
cp "$SDL/x86_64-w64-mingw32/bin/SDL3.dll" "$SOURCE/LICENSE" "$SOURCE/THIRD_PARTY.md" "$NAME/"
# RecompLauncher wants the exact name of the AppImage in the release, with the version
sed "s/flatout-sdl-linux-x64\.AppImage/flatout-sdl-$VERSION-linux-x64.AppImage/" "$SOURCE/recomplauncher.json" > "$NAME/recomplauncher.json"
grep -q "\"flatout-sdl-$VERSION-linux-x64.AppImage\"" "$NAME/recomplauncher.json"
cp "$SOURCE/docs/PLAYERS.md" "$NAME/README.md"
cp "$SDL/LICENSE.txt" "$NAME/licenses/SDL3.txt"
cp "$SOURCE/third_party/lua-5.0.2/COPYRIGHT" "$NAME/licenses/Lua.txt"
cp "$SOURCE/third_party/zlib-1.1.4/README" "$NAME/licenses/zlib.txt"
cp "$SOURCE/third_party/vulkan/LICENSE" "$NAME/licenses/Vulkan-Headers.txt"
cp "$SOURCE/third_party/fsr3/LICENSE.txt" "$NAME/licenses/FSR3.txt"
cat "$SOURCE/third_party/theora/COPYING" "$SOURCE/third_party/theora/LICENSE" > "$NAME/licenses/theora.txt"
cp /usr/share/doc/mingw-w64-common/copyright "$NAME/licenses/mingw-w64.txt"
rm -f "$OUTPUT/$NAME.zip"; zip -qr "$OUTPUT/$NAME.zip" "$NAME"
xz -T0 -c "$NAME.debug" > "$OUTPUT/$NAME.debug.xz"

echo "== libraries the program needs"
x86_64-w64-mingw32-objdump -p "$NAME/flatout-sdl.exe" | grep 'DLL Name'
if x86_64-w64-mingw32-objdump -p "$NAME/flatout-sdl.exe" | grep 'DLL Name' | grep -viE 'advapi32|iphlpapi|kernel32|msvcrt|ws2_32|SDL3'; then echo "unexpected library"; exit 1; fi
