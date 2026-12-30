#!/bin/bash
# Builds the package for macOS, on a Mac with the command line tools, cmake and ninja: package-macos.sh OUTPUT
# One program for the chips of Apple and those of Intel. SDL3 is inside of it. The signature is one without a name, that needs no account at Apple.
set -e
SOURCE=$(cd "$(dirname "$0")/.." && pwd); mkdir -p "$1"; OUTPUT=$(cd "$1" && pwd); WORK=${WORK:-$(mktemp -d)}
SDL_VERSION=3.4.22
SDL_SHA256=60311d7eb782ba4db8dcf29c01c25e04071973a464a31dd96016dcdbe3ec9427
SYSTEM=11.0
MAC=(-G Ninja -DCMAKE_OSX_DEPLOYMENT_TARGET=$SYSTEM "-DCMAKE_OSX_ARCHITECTURES=arm64;x86_64")
mkdir -p "$WORK"
cd "$WORK"
curl -sSfL -o sdl.tar.gz "https://github.com/libsdl-org/SDL/releases/download/release-$SDL_VERSION/SDL3-$SDL_VERSION.tar.gz"
echo "$SDL_SHA256  sdl.tar.gz" | shasum -a 256 -c -
tar xf sdl.tar.gz
cmake -S "SDL3-$SDL_VERSION" -B sdl "${MAC[@]}" -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$WORK/prefix" -DSDL_SHARED=OFF -DSDL_STATIC=ON -DSDL_TEST_LIBRARY=OFF > sdl.log
cmake --build sdl > sdl-build.log || { tail -40 sdl-build.log; exit 1; }
cmake --install sdl > /dev/null
cmake -S "$SOURCE" -B flatout "${MAC[@]}" -DSTATIC_SDL=ON -DCMAKE_PREFIX_PATH="$WORK/prefix"
cmake --build flatout > flatout-build.log || { grep -A5 -E 'error|Undefined|ld:' flatout-build.log | head -60; exit 1; }

VERSION=$(sed -n 's/^project(flatout VERSION \([0-9.]*\).*/\1/p' "$SOURCE/CMakeLists.txt")
NAME=flatout-sdl-$VERSION-macos
APP="$NAME/FlatOut SDL.app"
rm -rf "$NAME"; mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources" "$NAME/licenses"
dsymutil flatout/flatout -o "$NAME.dSYM"
strip -o "$APP/Contents/MacOS/flatout-sdl" flatout/flatout
sed "s/@VERSION@/$VERSION/; s/@SYSTEM@/$SYSTEM/" "$SOURCE/port/macos/Info.plist" > "$APP/Contents/Info.plist"
plutil -lint "$APP/Contents/Info.plist"
rm -rf flatout-sdl.iconset; mkdir flatout-sdl.iconset
for size in 16 32 128 256 512; do
	sips -z $size $size "$SOURCE/port/linux/flatout-sdl.png" --out flatout-sdl.iconset/icon_${size}x$size.png > /dev/null
	sips -z $((size * 2)) $((size * 2)) "$SOURCE/port/linux/flatout-sdl.png" --out flatout-sdl.iconset/icon_${size}x$size@2x.png > /dev/null
done
iconutil -c icns -o "$APP/Contents/Resources/flatout-sdl.icns" flatout-sdl.iconset
cp "$SOURCE/LICENSE" "$SOURCE/THIRD_PARTY.md" "$NAME/"
# RecompLauncher wants the exact name of the AppImage in the release, with the version
sed "s/flatout-sdl-linux-x64\.AppImage/flatout-sdl-$VERSION-linux-x64.AppImage/" "$SOURCE/recomplauncher.json" > "$NAME/recomplauncher.json"
grep -q "\"flatout-sdl-$VERSION-linux-x64.AppImage\"" "$NAME/recomplauncher.json"
cp "$SOURCE/docs/PLAYERS.md" "$NAME/README.md"
cp "SDL3-$SDL_VERSION/LICENSE.txt" "$NAME/licenses/SDL3.txt"
cp "$SOURCE/third_party/lua-5.0.2/COPYRIGHT" "$NAME/licenses/Lua.txt"
cp "$SOURCE/third_party/zlib-1.1.4/README" "$NAME/licenses/zlib.txt"
cp "$SOURCE/third_party/monocypher/LICENCE.md" "$NAME/licenses/Monocypher.txt"
cp "$SOURCE/third_party/vulkan/LICENSE" "$NAME/licenses/Vulkan-Headers.txt"
cp "$SOURCE/third_party/fsr3/LICENSE.txt" "$NAME/licenses/FSR3.txt"
cat "$SOURCE/third_party/theora/COPYING" "$SOURCE/third_party/theora/LICENSE" > "$NAME/licenses/theora.txt"
codesign --force --sign - "$APP"
codesign --verify --strict --verbose=2 "$APP"
rm -f "$OUTPUT/$NAME.zip" "$OUTPUT/$NAME.debug.zip"
ditto -c -k --keepParent "$NAME" "$OUTPUT/$NAME.zip"
# RecompLauncher takes a file for the game unless its name has "debug" in it
ditto -c -k --keepParent "$NAME.dSYM" "$OUTPUT/$NAME.debug.zip"

echo "== what the program needs from the system"
PROGRAM="$APP/Contents/MacOS/flatout-sdl"
lipo -archs "$PROGRAM"
otool -L "$PROGRAM"
# Everything else would be missing on some systems
if otool -L "$PROGRAM" | grep '^[[:space:]]' | grep -vE '^[[:space:]](/usr/lib/|/System/Library/)'; then echo "unexpected library"; exit 1; fi
