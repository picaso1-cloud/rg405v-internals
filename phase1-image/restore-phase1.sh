#!/bin/bash
# Restore the Phase 1 RG405V card image (2026-12-02) onto an SD card.
#   ./restore-phase1.sh /dev/mmcblk0        (card reader)
# Destroys everything on $DEV. Verify $DEV is the SD card: 238.5G, not the nvme.
set -eu
DEV="${1:?usage: restore-phase1.sh /dev/sdX|/dev/mmcblkX}"
HERE="$(cd "$(dirname "$0")" && pwd)"
[ -b "$DEV" ] || { echo "not a block device: $DEV" >&2; exit 1; }
SIZE=$(blockdev --getsize64 "$DEV")
[ "$SIZE" -gt 240000000000 ] && [ "$SIZE" -lt 260000000000 ] || { echo "wrong size: $SIZE (want ~255.5 GB / 238.5 GiB)" >&2; exit 1; }
case "$DEV" in *nvme*) echo "refusing nvme device" >&2; exit 1;; esac

umount "${DEV}"* 2>/dev/null || true

echo "== 1/4 partition table =="
sfdisk "$DEV" < "$HERE/gpt.sf"
partprobe "$DEV"; sleep 2

echo "== 2/4 p1 uboot =="
zstd -dc "$HERE/p1-uboot.img.zst" | dd of="${DEV}p1" bs=1M conv=fsync status=none

echo "== 3/4 p2 bootfs =="
zstd -dc "$HERE/p2-bootfs.img.zst" | dd of="${DEV}p2" bs=1M conv=fsync status=none

echo "== 4/4 p3 rootfs (5.8 GiB used block image) =="
zstd -dc "$HERE/p3-rootfs.ext4.zst" | dd of="${DEV}p3" bs=4M conv=fsync status=none
e2fsck -f -y "${DEV}p3"
resize2fs "${DEV}p3"
sync

echo "done. verify:"
blkid "${DEV}p1" "${DEV}p2" "${DEV}p3"
