#!/bin/sh
# macos/mkapp.sh - make EtchDown.app and EtchDown-VERSION.dmg (macOS).
#
# Usage: mkapp.sh ETCHDOWN ICEWM THEMES XSDL_APP OUT
#   ETCHDOWN  the program from "make macx11"
#   ICEWM     IceWM's program (src/icewm of its build)
#   THEMES    IceWM's themes folder (it has motif/)
#   XSDL_APP  Xsdl.app (from Xsdl's "make app"): Xsdl, xkbcomp, their
#             libraries, the keyboard data and the X fonts come from it
#   OUT       the folder for EtchDown.app and the disk image
# In the environment, or in the file ENVFILE (lines NAME := value):
#   DEV_ID          "Developer ID Application: NAME (TEAM)"; without it
#                   an ad hoc signature (runs on this computer only)
#   NOTARY_PROFILE  from "xcrun notarytool store-credentials": Apple
#                   notarizes the disk image
#
# The application needs no XQuartz and no Homebrew: the libraries go into
# Contents/Frameworks.  See launch.c for how its programs start.
set -e

[ $# -eq 5 ] || { sed -n '2,17p' "$0"; exit 1; }
ED=$1
ICEWM=$2
THEMES=$3
XSDL_APP=$4
OUT=$5
HERE=$(cd "$(dirname "$0")" && pwd)
TOP=$(dirname "$HERE")
VERSION=$(sed -n 's/^#define ED_VERSION *"\(.*\)"/\1/p' \
    "$TOP/src/port/ed_port.h")
BUNDLE_ID=com.github.tenox7.etchdown

if [ -n "$ENVFILE" ] && [ -f "$ENVFILE" ]; then
    [ -n "$DEV_ID" ] ||
        DEV_ID=$(sed -n 's/^DEV_ID[ :]*=[ ]*//p' "$ENVFILE")
    [ -n "$NOTARY_PROFILE" ] ||
        NOTARY_PROFILE=$(sed -n 's/^NOTARY_PROFILE[ :]*=[ ]*//p' "$ENVFILE")
fi
IDENTITY=${DEV_ID:--}

for f in "$ED" "$ICEWM" "$XSDL_APP/Contents/MacOS/Xsdl" \
         "$THEMES/motif/default.theme"; do
    [ -f "$f" ] || { echo "mkapp.sh: no $f"; exit 1; }
done

APP=$OUT/EtchDown.app
MACOS=$APP/Contents/MacOS
FW=$APP/Contents/Frameworks
RES=$APP/Contents/Resources
rm -rf "$APP"
mkdir -p "$MACOS" "$FW" "$RES/icewm/themes" "$RES/X11"

# the programs
cc -O2 -Wall -Wextra -Wl,-headerpad_max_install_names -I/opt/X11/include \
    -o "$MACOS/EtchDown" \
    "$HERE/launch.c" -L/opt/X11/lib -lX11
cp "$ED" "$MACOS/etchdown-x11"
cp "$ICEWM" "$MACOS/icewm"
cp "$XSDL_APP/Contents/MacOS/Xsdl" "$XSDL_APP/Contents/MacOS/xkbcomp" \
    "$MACOS/"
chmod 755 "$MACOS"/*
strip "$MACOS/EtchDown" "$MACOS/etchdown-x11" "$MACOS/icewm" \
    2>/dev/null || true

# Xsdl's libraries (already moved into its application), keyboard data
# and fonts
cp "$XSDL_APP"/Contents/Frameworks/*.dylib "$FW/"
cp -R "$XSDL_APP/Contents/Resources/xkb" "$XSDL_APP/Contents/Resources/fonts" \
    "$RES/"

# IceWM's settings and the motif theme; the fonts; Xlib's locale data
cp "$HERE"/icewm/preferences "$HERE"/icewm/theme "$HERE"/icewm/winoptions \
    "$RES/icewm/"
cp -R "$THEMES/motif" "$RES/icewm/themes/"
cp "$HERE/fonts.conf" "$RES/"
cp -RL /opt/X11/share/X11/locale "$RES/X11/locale"

# the icon: the Push/Pull tool's picture, in big pixels on a light square
ICONSET=$OUT/EtchDown.iconset
rm -rf "$ICONSET"
mkdir -p "$ICONSET"
magick -size 1024x1024 xc:none -fill '#d6d6d6' -stroke '#8a8a8a' \
    -strokewidth 8 -draw 'roundrectangle 100,100 924,924 180,180' \
    \( "$TOP/src/ui/icons/pushpull.xpm" -filter point -resize 2400% \) \
    -gravity center -composite "$OUT/icon1024.png"
for s in 16 32 128 256 512; do
    magick "$OUT/icon1024.png" -resize ${s}x$s "$ICONSET/icon_${s}x$s.png"
    d=$((s * 2))
    magick "$OUT/icon1024.png" -resize ${d}x$d \
        "$ICONSET/icon_${s}x$s@2x.png"
done
iconutil -c icns -o "$RES/EtchDown.icns" "$ICONSET"
rm -rf "$ICONSET" "$OUT/icon1024.png"

# The libraries that are not a part of macOS: copy each one and change the
# reference to it (as Xsdl's bundle.sh does).  $1: the file to change,
# $2: the folder it came from, $3: how it refers to the Frameworks folder.
relocate() {
    otool -L "$1" | tail -n +2 | awk '{ print $1 }' | while read -r ref; do
        case $ref in
        /usr/lib/* | /System/*) continue ;;
        @loader_path/* | @rpath/*) src=$2/${ref#@*/} ;;
        @*) continue ;;
        *) src=$ref ;;
        esac
        name=$(basename "$ref")
        [ "$name" = "$(basename "$1")" ] && continue
        if [ ! -f "$FW/$name" ]; then
            [ -f "$src" ] || { echo "mkapp.sh: no library $ref"; exit 1; }
            cp -L "$src" "$FW/$name"
            chmod 644 "$FW/$name"
            lipo "$FW/$name" -thin arm64 -output "$FW/$name.1" 2>/dev/null &&
                mv "$FW/$name.1" "$FW/$name"
            install_name_tool -id "@rpath/$name" "$FW/$name" 2>/dev/null
            relocate "$FW/$name" "$(dirname "$src")" @loader_path
        fi
        install_name_tool -change "$ref" "$3/$name" "$1" 2>/dev/null
    done
}
for f in EtchDown etchdown-x11 icewm; do
    relocate "$MACOS/$f" "$(dirname "$ED")" @executable_path/../Frameworks
done
left=$(for f in "$MACOS"/* "$FW"/*; do otool -L "$f" | tail -n +2; done |
    awk '{ print $1 }' | grep -v '^/usr/lib/\|^/System/\|^@' || true)
[ -z "$left" ] || { echo "mkapp.sh: libraries not in the application:";
    echo "$left"; exit 1; }

# the oldest macOS that the programs and libraries accept
minos=$(for f in "$MACOS"/* "$FW"/*; do
    vtool -show-build "$f" | awk '$1 == "minos" { print $2 }'
done | sort -t. -k1,1n -k2,2n | tail -1)
cp "$HERE/Info.plist" "$APP/Contents/Info.plist"
plutil -replace CFBundleShortVersionString -string "$VERSION" \
    "$APP/Contents/Info.plist"
plutil -replace CFBundleVersion -string "$VERSION" "$APP/Contents/Info.plist"
plutil -replace LSMinimumSystemVersion -string "$minos" \
    "$APP/Contents/Info.plist"

# Sign from the inside out.  A Developer ID signature needs the hardened
# runtime and a time stamp, or Apple does not notarize it.
if [ "$IDENTITY" = - ]; then
    opts=
else
    opts="--options runtime --timestamp"
fi
# shellcheck disable=SC2086
sign() {
    out=$(codesign --force $opts --sign "$IDENTITY" "$@" 2>&1) ||
        { echo "$out"; exit 1; }
}
for f in "$FW"/*.dylib; do
    sign "$f"
done
for f in Xsdl xkbcomp icewm etchdown-x11; do
    sign --identifier "$BUNDLE_ID.$f" "$MACOS/$f"
done
sign "$APP"
codesign --verify --deep --strict "$APP"
echo "$APP: version $VERSION, macOS $minos or later, arm64"

# the disk image: the application and a link to /Applications
DMG=$OUT/EtchDown-$VERSION.dmg
STAGE=$OUT/dmg
rm -rf "$STAGE" "$DMG"
mkdir -p "$STAGE"
cp -R "$APP" "$STAGE/"
ln -s /Applications "$STAGE/Applications"
hdiutil create -quiet -volname EtchDown -srcfolder "$STAGE" -ov \
    -format UDZO "$DMG"
rm -rf "$STAGE"
if [ "$IDENTITY" != - ]; then
    sign "$DMG"
    if [ -n "$NOTARY_PROFILE" ]; then
        xcrun notarytool submit "$DMG" --keychain-profile "$NOTARY_PROFILE" \
            --wait
        xcrun stapler staple "$DMG"
    else
        echo "mkapp.sh: no NOTARY_PROFILE: the disk image is not notarized"
    fi
fi
ls -l "$DMG"
