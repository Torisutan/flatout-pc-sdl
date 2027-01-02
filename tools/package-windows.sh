#!/bin/bash
# Builds the package for Windows on Linux: package-windows.sh OUTPUT. Meant for a container, as root:
#   docker run --rm -v "$PWD":/source:ro -v "$PWD/build/package":/output debian:trixie bash /source/tools/package-windows.sh /output
set -e
SOURCE=$(cd "$(dirname "$0")/.." && pwd); OUTPUT=$1; WORK=${WORK:-/tmp/work}
SDL_VERSION=3.4.22
SDL_SHA256=ae41d22d9ce52214e9d691415caaa1205d9e3eedd0a903a87b0202dba73975c0
# FSR 4 by AMD, a finished library that may be passed on unchanged with its licence
FSR=https://raw.githubusercontent.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/v2.4.0
export DEBIAN_FRONTEND=noninteractive
apt-get update -qq
apt-get install -qq -y --no-install-recommends ca-certificates curl cmake ninja-build g++-mingw-w64-x86-64-posix zip xz-utils > /dev/null
mkdir -p "$WORK" "$OUTPUT"
cd "$WORK"
curl -sSfL -o sdl.tar.gz "https://github.com/libsdl-org/SDL/releases/download/release-$SDL_VERSION/SDL3-devel-$SDL_VERSION-mingw.tar.gz"
echo "$SDL_SHA256  sdl.tar.gz" | sha256sum -c -
tar xf sdl.tar.gz
SDL=$WORK/SDL3-$SDL_VERSION
curl -sSfL --remote-name-all "$FSR/Kits/FidelityFX/signedbin/amd_fidelityfx_loader_vk.dll" "$FSR/Kits/FidelityFX/signedbin/amd_fidelityfx_upscaler_vk.dll" "$FSR/docs/license.md"
sha256sum -c - <<SUMS
38a56a01fb3565c0757d9f5c1e4e69de4b65e5f2e5769b323b200dc1f142bab9  amd_fidelityfx_loader_vk.dll
4a7e895af6e0b615d40a84d59eb8c2b1054ad91cdd0c739567940270d51bdab7  amd_fidelityfx_upscaler_vk.dll
410f9c138e766e846acf2dc93db768198def0293a017d7e3296815b451688dbe  license.md
SUMS
cmake -S "$SOURCE" -B flatout -G Ninja -DCMAKE_TOOLCHAIN_FILE="$SOURCE/port/windows/toolchain.cmake" -DCMAKE_PREFIX_PATH="$SDL/x86_64-w64-mingw32"
cmake --build flatout > flatout-build.log || { grep -A5 error flatout-build.log | head -60; exit 1; }

VERSION=$(sed -n 's/^project(flatout VERSION \([0-9.]*\).*/\1/p' "$SOURCE/CMakeLists.txt")
NAME=flatout-sdl-$VERSION-windows-x64
rm -rf "$NAME"; mkdir -p "$NAME/licenses"
x86_64-w64-mingw32-objcopy --only-keep-debug flatout/flatout.exe "$NAME.debug"
x86_64-w64-mingw32-strip -o "$NAME/flatout-sdl.exe" flatout/flatout.exe
x86_64-w64-mingw32-strip -o "$NAME/flatout-server.exe" flatout/flatout-server.exe
cp "$SOURCE/port/server/flatout-server.ini" "$NAME/"
cp "$SDL/x86_64-w64-mingw32/bin/SDL3.dll" "$SOURCE/LICENSE" "$SOURCE/THIRD_PARTY.md" amd_fidelityfx_loader_vk.dll amd_fidelityfx_upscaler_vk.dll "$NAME/"
# RecompLauncher wants the exact name of the AppImage in the release, with the version
sed "s/flatout-sdl-linux-x64\.AppImage/flatout-sdl-$VERSION-linux-x64.AppImage/" "$SOURCE/recomplauncher.json" > "$NAME/recomplauncher.json"
grep -q "\"flatout-sdl-$VERSION-linux-x64.AppImage\"" "$NAME/recomplauncher.json"
cp "$SOURCE/docs/PLAYERS.md" "$NAME/README.md"
cp "$SDL/LICENSE.txt" "$NAME/licenses/SDL3.txt"
cp "$SOURCE/third_party/lua-5.0.2/COPYRIGHT" "$NAME/licenses/Lua.txt"
cp "$SOURCE/third_party/zlib-1.1.4/README" "$NAME/licenses/zlib.txt"
cp "$SOURCE/third_party/monocypher/LICENCE.md" "$NAME/licenses/Monocypher.txt"
cp "$SOURCE/third_party/vulkan/LICENSE" "$NAME/licenses/Vulkan-Headers.txt"
cp "$SOURCE/third_party/fsr3/LICENSE.txt" "$NAME/licenses/FSR3.txt"
cp license.md "$NAME/licenses/FSR4.txt"
cat "$SOURCE/third_party/theora/COPYING" "$SOURCE/third_party/theora/LICENSE" > "$NAME/licenses/theora.txt"
cp /usr/share/doc/mingw-w64-common/copyright "$NAME/licenses/mingw-w64.txt"
rm -f "$OUTPUT/$NAME.zip"; zip -qr "$OUTPUT/$NAME.zip" "$NAME"
xz -T0 -c "$NAME.debug" > "$OUTPUT/$NAME.debug.xz"

echo "== libraries the program needs"
x86_64-w64-mingw32-objdump -p "$NAME/flatout-sdl.exe" | grep 'DLL Name'
if x86_64-w64-mingw32-objdump -p "$NAME/flatout-sdl.exe" | grep 'DLL Name' | grep -viE 'advapi32|bcrypt|iphlpapi|kernel32|msvcrt|winmm|ws2_32|SDL3'; then echo "unexpected library"; exit 1; fi
