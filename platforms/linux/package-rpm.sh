#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/../.."
engine=${1:-.build-linux/release/Tabletop}
ui=${2:-platforms/linux/build}
out=${3:-release}
arch=$(rpm --eval '%{_arch}')
case "$arch" in
    x86_64|aarch64) ;;
    *)
        echo "Unsupported Fedora RPM architecture: $arch" >&2
        exit 1
        ;;
esac
libdir=$(rpm --eval '%{_libdir}')
for file in "$engine" "$ui/tabletop-ui" "$ui/tabletop-kde"; do
    if [[ ! -f $file ]]; then
        echo "Missing package input: $file" >&2
        exit 1
    fi
done
mkdir -p "$out"
out=$(realpath "$out")
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
root=$work/root
topdir=$work/rpmbuild
base=$root$libdir/tabletop
mkdir -p "$base/engine" "$root/usr/bin"
install -m755 "$engine" "$base/engine/Tabletop"
install -m755 "$ui/tabletop-ui" "$ui/tabletop-kde" platforms/linux/tabletop "$base"
cp -R platforms/covers "$base"
install -m644 build/icon-1024.png "$base/tabletop.png"
install -Dm644 build/icon-1024.png "$root/usr/share/icons/hicolor/1024x1024/apps/com.tabletop.games.png"
install -Dm644 platforms/linux/com.tabletop.games.desktop "$root/usr/share/applications/com.tabletop.games.desktop"
ln -s "$libdir/tabletop/tabletop" "$root/usr/bin/tabletop"
desktop-file-validate "$root/usr/share/applications/com.tabletop.games.desktop"
rpmbuild -bb --target "$arch" \
    --define "_topdir $topdir" \
    --define "tabletop_root $root" \
    --define "tabletop_version ${TABLETOP_VERSION:-2.1.0}" \
    platforms/linux/tabletop.spec
shopt -s nullglob
packages=("$topdir"/RPMS/"$arch"/tabletop-*.rpm)
if (( ${#packages[@]} != 1 )); then
    echo "rpmbuild did not produce exactly one $arch package" >&2
    exit 1
fi
install -m644 "${packages[0]}" "$out/tabletop-linux-$arch.rpm"
