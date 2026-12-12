#!/bin/sh
# Build FlyingToasters.saver. Run on macOS with the Xcode command line tools installed.
set -e
cd "$(dirname "$0")"
NAME=FlyingToasters
OUT="build/$NAME.saver"

rm -rf build
mkdir -p "$OUT/Contents/MacOS" "$OUT/Contents/Resources"

clang -fobjc-arc -O2 -Wall -bundle \
    -arch arm64 -arch x86_64 -mmacosx-version-min=11.0 \
    -framework ScreenSaver -framework Cocoa -framework QuartzCore -framework ImageIO \
    -o "$OUT/Contents/MacOS/$NAME" ToastersView.m

cp Info.plist "$OUT/Contents/Info.plist"
cp ../assets/toaster.png ../assets/toast.png ../assets/moon.png ../assets/cloud.png ../assets/stormcloud.png ../assets/toaster_mono.png ../assets/toast_mono.png ../assets/fog.png "$OUT/Contents/Resources/"
codesign --force --sign - "$OUT"
echo "Built $OUT"
