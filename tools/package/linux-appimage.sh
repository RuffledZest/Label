#!/usr/bin/env bash
# Packs the Linux build into one AppImage: a single file users download, mark executable and run.
#
#   tools/package/linux-appimage.sh [build-dir]
#
# build-dir defaults to build/linux-release (cmake --preset linux-release, then
# cmake --build --preset linux-release). Output: build/package/<Name>-<version>-x86_64.AppImage.
#
# What goes in: the app, its plugin helper and libmp3lame (all next to the app after a build),
# plus the libraries they link to that a desktop may not have (linuxdeploy collects those).
# What stays out: WebKitGTK and GTK. JUCE opens them at runtime (dlopen) rather than linking
# them, and WebKitGTK can't be bundled reliably (its helper processes are found by fixed paths),
# so the AppImage needs the system's libwebkit2gtk-4.1 like other WebKitGTK apps. ALSA and JACK
# also come from the system: they must match the machine's sound server.
set -euo pipefail

repo="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
build="$(cd "${1:-$repo/build/linux-release}" && pwd)"
artefacts="$build/engine/LabelApp_artefacts"

# The product's name lives in product.json only (CLAUDE.md): read it, never hard-code it.
read -r name id version < <(python3 -c 'import json,sys; p=json.load(open(sys.argv[1])); print(p["name"], p["id"], p["version"])' "$repo/product.json")

# The build type folder (Release, Debug) holding the app, whichever the build used.
app_dir="$(find "$artefacts" -mindepth 1 -maxdepth 1 -type d -exec test -x "{}/$name" \; -print | head -1)"
[ -n "$app_dir" ] || { echo "No $name build in $artefacts. Build first (see the top of this script)." >&2; exit 1; }

# linuxdeploy (MIT), pinned like cmake/lame: a fixed release and its SHA-256.
ld_version="1-alpha-20251107-1"
ld_sha256="c20cd71e3a4e3b80c3483cef793cda3f4e990aca14014d23c544ca3ce1270b4d"
tools="$repo/build/tools"
linuxdeploy="$tools/linuxdeploy-$ld_version-x86_64.AppImage"
if [ ! -f "$linuxdeploy" ]; then
    mkdir -p "$tools"
    curl -fsSL -o "$linuxdeploy.part" "https://github.com/linuxdeploy/linuxdeploy/releases/download/$ld_version/linuxdeploy-x86_64.AppImage"
    echo "$ld_sha256  $linuxdeploy.part" | sha256sum -c --quiet
    chmod +x "$linuxdeploy.part" && mv "$linuxdeploy.part" "$linuxdeploy"
fi

out="$repo/build/package"
appdir="$out/AppDir"
rm -rf "$appdir" && mkdir -p "$appdir/usr/bin" "$appdir/usr/share/applications"

# Everything the build put next to the app: the helper and libmp3lame must stay beside it
# (isolation::helperExecutable and Tracktion look there).
cp -a "$app_dir/." "$appdir/usr/bin/"

cat > "$appdir/usr/share/applications/$id.desktop" <<EOF
[Desktop Entry]
Type=Application
Name=$name
Comment=Music production with singing voices
Exec=$name %F
Icon=$id
Categories=AudioVideo;Audio;Music;
Terminal=false
EOF

# Placeholder icon until Label has a real one (tools/package/linux/icon.svg).
icon="$out/$id.svg"
cp "$repo/tools/package/linux/icon.svg" "$icon"

cd "$out"
export APPIMAGE_EXTRACT_AND_RUN=1   # no FUSE needed (WSL, containers, CI)
export ARCH=x86_64 LDAI_OUTPUT="$name-$version-x86_64.AppImage"
"$linuxdeploy" --appdir "$appdir" \
    --executable "$appdir/usr/bin/$name" \
    --executable "$(find "$appdir/usr/bin" -maxdepth 1 -type f -name '*PluginHost' | head -1)" \
    --desktop-file "$appdir/usr/share/applications/$id.desktop" \
    --icon-file "$icon" \
    --exclude-library "libwebkit2gtk-4.1.so*" --exclude-library "libjavascriptcoregtk-4.1.so*" \
    --exclude-library "libgtk-3.so*" --exclude-library "libgdk-3.so*" \
    --exclude-library "libasound.so*" --exclude-library "libjack.so*" \
    --output appimage

echo "Built $out/$LDAI_OUTPUT"
