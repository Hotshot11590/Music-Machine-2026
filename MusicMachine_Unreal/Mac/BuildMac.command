#!/bin/bash
# Makes the Mac download for the GitHub release: Packaged/Mac/MusicMachine_v<version>_Mac.zip
#
# Run it on a Mac with an Apple chip. In Terminal, type "bash " (with the space), drag this file in, press Return.
# It needs Unreal Engine 5.8 (from the Epic Games Launcher) and Xcode. Epic recommends Xcode 26.1.1.
# A different version number: add it at the end, for example: bash BuildMac.command 3.1
# Unreal in another folder: put UE_ROOT="/path/to/UE_5.8" in front.

set -eo pipefail
VERSION="${1:-3.0}"
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/.." && pwd)"
OUT="$ROOT/Packaged/Mac"
LOG="$OUT/build.log"

stop() { echo; echo "STOPPED: $1"; exit 1; }
step() { echo; echo "== $1"; }

# ---- is everything here?
step "Checking this Mac"
[ "$(uname -s)" = "Darwin" ] || stop "this has to run on a Mac."
[ "$(sysctl -n hw.optional.arm64 2>/dev/null || echo 0)" = "1" ] || stop "this Mac has an Intel chip. Use one with an Apple chip (M1 or newer)."
[ -f "$ROOT/MusicMachine.uproject" ] || stop "MusicMachine.uproject should be in $ROOT. Keep the Mac folder inside the project."

UE=""
for dir in "$UE_ROOT" "/Users/Shared/Epic Games/UE_5.8" "$HOME/Epic Games/UE_5.8" "/Applications/Epic Games/UE_5.8"; do
  if [ -n "$dir" ] && [ -f "$dir/Engine/Build/BatchFiles/RunUAT.sh" ]; then UE="$dir"; break; fi
done
[ -n "$UE" ] || stop "Unreal Engine 5.8 not found. Install it from the Epic Games Launcher (Library > Engine Versions), or set UE_ROOT."
echo "Unreal: $UE"

XCODE="$(xcodebuild -version 2>/dev/null | head -1 || true)"
[ -n "$XCODE" ] || stop "Xcode is not set up. Install Xcode, open it once, then run: sudo xcode-select -s /Applications/Xcode.app"
echo "Xcode:  $XCODE"
case "$XCODE" in
  "Xcode 26."[0-3]*) ;;
  *) echo "NOTE: Unreal 5.8 is meant for Xcode 26.0 to 26.3 (26.1.1 is best). If the build fails, try that one." ;;
esac

# ---- build, cook and package
step "Building the game (the first time takes a while). Full log: $LOG"
rm -rf "$OUT"
mkdir -p "$OUT/raw"
if ! bash "$UE/Engine/Build/BatchFiles/RunUAT.sh" BuildCookRun -project="$ROOT/MusicMachine.uproject" -noP4 -unattended \
    -platform=Mac -clientconfig=Development -build -cook -stage -pak -package -archive -archivedirectory="$OUT/raw" \
    > "$LOG" 2>&1; then
  grep -iE "error" "$LOG" | tail -20 || true
  stop "the build failed. The last errors are above, everything is in $LOG"
fi

# ---- check what came out
step "Checking the app"
APP="$(find "$OUT/raw" -maxdepth 3 -name "MusicMachine*.app" -type d | head -1)"
[ -n "$APP" ] || stop "the build finished but there is no app in $OUT/raw. See $LOG"
EXE="$(find "$APP/Contents/MacOS" -type f -perm +111 | head -1)"
[ -n "$EXE" ] || stop "the app has no program inside."
echo "Chip:      $(lipo -archs "$EXE")"
[ -n "$(find "$APP" -name song.mid | head -1)" ] || stop "the song is missing from the app."
echo "Song:      in the app"
/usr/libexec/PlistBuddy -c "Print :NSLocalNetworkUsageDescription" "$APP/Contents/Info.plist" > /dev/null 2>&1 \
  && echo "Network:   the Mac will ask for permission" \
  || echo "NOTE: the local network text is missing from Info.plist, so the Mac shows its standard question instead."
codesign --verify --deep --strict "$APP" || stop "the app's signature is not valid, so other Macs would refuse it."
echo "Signature: ok"

# ---- the zip
step "Making the zip"
TOP="$OUT/Music Machine"
ZIP="$OUT/MusicMachine_v${VERSION}_Mac.zip"
mkdir -p "$TOP"
ditto "$APP" "$TOP/Music Machine.app"
sed "s/@VERSION@/v${VERSION}/" "$HERE/README.txt" > "$TOP/README.txt"
cp "$HERE/NOTICES.txt" "$TOP/NOTICES.txt"
ditto -c -k --sequesterRsrc --keepParent "$TOP" "$ZIP"
rm -rf "$OUT/raw"

step "Done"
du -h "$ZIP"
shasum -a 256 "$ZIP"
echo "Try it: open the Music Machine folder that just came up in Finder."
open -R "$TOP/Music Machine.app" || true
