# Phase 1 image — RG405V working Arch card (2026-12-02)

Exact state of the SD card that booted the working Arch build (launcher, sticks, fan, Wi-Fi,
tools, RetroArch). Taken with the card unmounted, read-only from the card itself.

| artifact | what |
|---|---|
| `gpt.sf` | full GPT (type GUIDs + names; p1 `8DA63339-0007-60C0…` name `uboot`) |
| `p1-uboot.img.zst` | 16 MiB U-Boot (base618, DHTB) |
| `p2-bootfs.img.zst` | 512 MiB FAT: `Image.uimg`, `dtb/base618/ums512-rg405v-touch.dtb`, `initrd-fw.cpio.gz`, `extlinux/extlinux.conf` |
| `p3-rootfs.ext4.zst` | 238 GiB ext4 rootfs as used-block image (5.8 GiB real data) |
| `MANIFEST.sha256` | hashes of the above |
| `restore-phase1.sh` | writes everything back to a 238.5 GB SD card |

Verified: `e2fsck -fn` clean on the rootfs image before compression; `zstd -t` clean on all three.
Rootfs UUID `de63fdd6-fee8-4d42-9a31-fa3f2d7bd369`, PARTUUID `19236d76-200c-41bc-b6bd-b1e01ac0e517`
(matches the kernel cmdline on p2). Boot cmdline: `root=PARTUUID=19236d76… fbcon=rotate:1
console=ttyGS0,115200n8 console=tty0`.

Mount the rootfs image read-only to pull any file back:
```
sudo mount -o loop,ro p3-rootfs.ext4.zst /mnt/x   # not directly; decompress first:
zstd -dc p3-rootfs.ext4.zst > /tmp/p3.ext4        # needs 238 GiB sparse-capable fs
sudo mount -o loop,ro /tmp/p3.ext4 /mnt/x
```

Restore: `./restore-phase1.sh /dev/mmcblk0` (refuses anything that is not ~255.5 GB or is nvme).
