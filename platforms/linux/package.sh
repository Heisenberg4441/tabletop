#!/bin/bash
# Run from a checkout on Debian or Ubuntu after building both front ends.
set -euo pipefail
cd "$(dirname "$0")/../.."
engine=${1:-.build-linux/release/Tabletop}
ui=${2:-platforms/linux/build}
out=${3:-release}
mkdir -p "$out"
out=$(realpath "$out")
root=$(mktemp -d)
trap 'rm -rf "$root"' EXIT
base=$root/usr/lib/tabletop
mkdir -p "$base/engine" "$root/usr/bin" "$root/DEBIAN"
install -m755 "$engine" "$base/engine/Tabletop"
install -m755 "$ui/tabletop-ui" "$ui/tabletop-kde" platforms/linux/tabletop "$base"
cp -R platforms/covers "$base"
install -m644 build/icon-1024.png "$base/tabletop.png"
install -Dm644 build/icon-1024.png "$root/usr/share/icons/hicolor/1024x1024/apps/com.tabletop.games.png"
install -Dm644 platforms/linux/com.tabletop.games.desktop "$root/usr/share/applications/com.tabletop.games.desktop"
ln -s ../lib/tabletop/tabletop "$root/usr/bin/tabletop"
arch=$(dpkg --print-architecture)
# Compute runtime requirements against the exact distribution used to build.
mkdir "$root/debian"
touch "$root/debian/control"
deps=$(cd "$root" && dpkg-shlibdeps -O "$base"/tabletop-{ui,kde} "$base/engine/Tabletop")
cat > "$root/DEBIAN/control" <<CONTROL
Package: tabletop
Version: ${TABLETOP_VERSION:-2.1.0}
Architecture: $arch
Maintainer: Tabletop <Heisenberg4441@users.noreply.github.com>
Section: games
Priority: optional
Depends: ${deps#shlibs:Depends=}
Recommends: qt6-wayland
Description: Five classic table games for GNOME and KDE Plasma
CONTROL
rm -r "$root/debian"
dpkg-deb --build --root-owner-group "$root" "$out/tabletop-linux-$arch.deb"
tar -C "$root/usr/lib" -czf "$out/tabletop-linux-$arch.tar.gz" tabletop
