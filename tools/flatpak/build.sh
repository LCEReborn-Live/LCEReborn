#!/usr/bin/env bash
# Package a trusted native Linux portable build on a matching host.
set -euo pipefail
if (( $# != 2 )); then
    echo "Usage: bash $0 Linux-Portable.tar.gz output.flatpak" >&2
    exit 2
fi
id=xyz.lcereborn.Live
runtime=25.08
here=$(cd "$(dirname "$0")" && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
tar -xzf "$1" --no-same-owner -C "$work"
client=$work/LCEReborn
shopt -s nullglob
libs=("$client"/lib/libdatachannel.so.*)
if [[ ! -x $client/LCERebornLauncher || ! -x $client/LCEReborn || ${#libs[@]} == 0 ]]; then
    echo 'Expected a native Live client with libdatachannel. Build with LCE_BUILD_NATIVE_LIVE=ON.' >&2
    exit 1
fi
if [[ -e $client/live/node || -d $client/live/node_modules || -e $client/live/game-session.js ]]; then
    echo 'Unexpected legacy Node.js bridge in the native client.' >&2
    exit 1
fi
arch=$(flatpak --default-arch)
case "$arch" in
    x86_64) machine=62 ;;
    aarch64) machine=183 ;;
    *) echo "Unsupported Flatpak architecture: $arch" >&2; exit 1 ;;
esac
for file in "$client/LCEReborn" "$client/LCERebornLauncher" "${libs[@]}"; do
    if [[ $(od -An -tu2 -j18 -N2 "$file" | tr -d ' ') != "$machine" ]]; then
        echo "Expected a $arch binary: $file" >&2
        exit 1
    fi
done

app=$work/app
flatpak build-init "$app" "$id" org.freedesktop.Sdk org.freedesktop.Platform "$runtime"
mv "$client" "$app/files/lcereborn"
install -Dm644 "$here/$id.desktop" "$app/files/share/applications/$id.desktop"
install -Dm644 "$here/../../resources/launcher/icon.png" \
    "$app/files/share/icons/hicolor/256x256/apps/$id.png"
mkdir -p "$app/files/bin"
cat > "$app/files/bin/lcereborn-live" <<'LAUNCH'
#!/bin/sh
cd /app/lcereborn || exit 1
exec ./LCERebornLauncher "$@"
LAUNCH
chmod 755 "$app/files/bin/lcereborn-live"
flatpak build-finish --command=lcereborn-live --share=network --share=ipc \
    --socket=x11 --socket=wayland --socket=pulseaudio --device=dri \
    --filesystem=xdg-download:ro "$app"
flatpak build-export "$work/repo" "$app" stable
flatpak build-bundle --runtime-repo=https://dl.flathub.org/repo/flathub.flatpakrepo \
    "$work/repo" "$2" "$id" stable
