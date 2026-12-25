#!/bin/sh
# Zips the release builds in build/mac-release and build/win-release into build/release, named by version.
set -e

ROOT=$(cd "$(dirname "$0")/.." && pwd)
OUT=$ROOT/build/release

APP=TMLRecompiled

MAC=$ROOT/build/mac-release
WIN=$ROOT/build/win-release
NAME=$(sed -n 's/^const std::string version_string = "\(.*\)";$/\1/p' "$ROOT/src/main/main.cpp")

mkdir -p "$OUT"
WORK=$(mktemp -d "$OUT/.package.XXXXXX")
trap 'rm -rf "$WORK"' EXIT
trap 'exit 1' HUP INT TERM

if [ -d "$MAC/$APP.app" ]; then
    STAGE=$WORK/mac/$APP
    ARCHIVE=$APP-mac-$NAME.zip
    mkdir -p "$STAGE"
    ditto "$MAC/$APP.app" "$STAGE/$APP.app"
    cp "$ROOT/COPYING" "$ROOT/PORT_ASSET_CREDITS.md" "$STAGE/"
    (cd "$WORK/mac" && ditto -c -k --norsrc --noextattr --keepParent $APP "$WORK/$ARCHIVE")
    mv -f "$WORK/$ARCHIVE" "$OUT/"
fi

if [ -f "$WIN/$APP.exe" ]; then
    STAGE=$WORK/win/$APP
    ARCHIVE=$APP-windows-$NAME.zip
    mkdir -p "$STAGE"
    cp "$WIN/$APP.exe" "$WIN/SDL2.dll" "$WIN/dxcompiler.dll" "$WIN/dxil.dll" \
        "$ROOT/COPYING" "$ROOT/PORT_ASSET_CREDITS.md" "$STAGE/"
    rsync -a --exclude .DS_Store "$ROOT/assets" "$STAGE/"
    (cd "$WORK/win" && zip -qr "$WORK/$ARCHIVE" $APP)
    mv -f "$WORK/$ARCHIVE" "$OUT/"
fi

ls -la "$OUT"
