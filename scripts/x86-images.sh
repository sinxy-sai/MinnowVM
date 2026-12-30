#!/usr/bin/env bash
# Local test fixture for Debian amd64 cloud kernels with built-in virtio-pci.
set -euo pipefail
umask 077
kernel=${1:?usage: x86-images.sh bzImage modules-directory static-busybox output-directory}
modules=${2:?}
busybox=${3:?}
out=${4:?}
mkdir -p "$out"
test ! -e "$out/debian.x86" && test ! -e "$out/debian.initrd" || { echo 'Output already exists' >&2; exit 1; }
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
mkdir "$dir"/{bin,sys,proc,dev,tmp}
install -m 755 "$busybox" "$dir/bin/busybox"
install -m 755 "$(dirname "$0")/../examples/x86-init" "$dir/init"
for mod in failover net_failover virtio_blk virtio_net; do
  f=$(find "$modules" -type f \( -name "$mod.ko" -o -name "$mod.ko.xz" -o -name "$mod.ko.zst" \) -print -quit)
  case "$f" in
    *.xz) xz -dc "$f" ;;
    *.zst) zstd -dc "$f" ;;
    *.ko) cat "$f" ;;
    *) echo "Missing $mod, assuming built in" >&2; continue ;;
  esac > "$dir/$mod.ko"
done
(cd "$dir" && find . | cpio --quiet -o -H newc --owner=0:0) | gzip -1 > "$out/debian.initrd"
cp "$kernel" "$out/debian.x86"
