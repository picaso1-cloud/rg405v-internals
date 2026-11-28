# 21 — SD boot chain: open SPL, card layout, and why this beats eMMC surgery

**Created:** 2026-11-28 · **Status:** SPL flashed 2026-11-29, card prepared, boot test pending
**Evidence:** upstream sources + our unit's dumps [seen].

## Verdict

The card-in / card-out dual boot the RG405V wants **already exists** for UMS512/T618,
proven on the RG Rotate. It needs **one 4 MiB write** to the eMMC, and a card — not a
GPT rewrite, not a userdata shrink, not slot B.

```
BootROM
 └─ SPL           eMMC boot0, ours (4 MiB)          ← the only eMMC write
     ├─ ATF + TrustOS   stock, from eMMC
     └─ U-Boot          SD p1 (DHTB image, ours)
         ├─ extlinux → Linux: kernel + DTB + initrd (SD bootfs), rootfs (SD ext4)
         └─ no card → stock U-Boot → Android on eMMC
```

With no card inserted, the SPL boots the eMMC U-Boot and Android exactly as before.
`boot1` (`splloader_bak`) is left untouched: if `boot0` ever fails its check, the BootROM
falls back to it. That is the hardware rollback, on top of the userspace backup.

## Sources (all public, actively maintained)

| Part | Where | Notes |
|---|---|---|
| Docs + scripts + card maker | `thwonp/base618` | Boot chain, install, deep sleep, hardware; MIT/CC-BY-4.0 |
| SPL | `thwonp/ums512_spl` branch `plorpos-cm4` | crackerjacques/Armbian open SPL + `cm4_sec()` skipped (deep-sleep) |
| U-Boot | `thwonp/u-boot-ums512` branch `plorpos` | SD p1, boot logo, 4-bit SD fix, gzip uImage |
| Kernel | `thwonp/linux-mainline-sprd` (`armbian-729` / `rotate-fixes`) | mainline **7.2.9** + Armbian `sprd-ums512-7.2` patches + deep sleep (3.3 mA asleep vs ~36 mA upstream) |
| Distro | Armbian `anbernic-rg-rotate.csc`, family `sprd-ums512` | gives the card layout + rootfs |

Lineage: **beebono** (first T618 bring-up, kernel 7.1) → **crackerjacques** (Armbian
7.2.9 port, open SPL, patches) → **base618** (deep sleep, quirks, card tooling).
base618 tested on **one** unit (RG Rotate); nothing has run on an RG405V yet.

## Why this is better than the eMMC plan

| | SD chain (this doc) | Slot B (doc 20) | GPT repartition |
|---|---|---|---|
| eMMC writes | **boot0, 4 MiB** | `boot_b`/`vendor_boot_b` (~165 MiB) | GPT + userdata reformat |
| Android data | untouched | untouched | **wiped** |
| Rollback | boot1 fallback + dump + dd | dumps + fastboot | restore GPT + full flash |
| Boot choice | **card in/out** | slot flag (needs an OS to set it) | same as slot B |
| Linux root | SD | SD or eMMC | eMMC |
| Risk | low (one boot-slot write) | low | high |

Slot B stays useful as the **zero-write test** (boot a kernel without touching the boot
chain at all). The SD chain is the **end state**.

## Our unit, measured (2026-11-28)

- `mmcblk0boot0` and `mmcblk0boot1` are both 4 MiB and **byte-identical**
  (stock SPL, SHA-256 `dc56ff3bc56367a6…`).
- Backed up before any work:
  `~/Andr36oid/rg405v-backup/boot-slots-2026-11-28/splloader-boot{0,1}.img`.
- The flashing script is `base618/scripts/flash-spl-android.sh`: runs as root on the
  device (we have Magisk root), refuses non-`ums512`, requires a 4 MiB `DHTB` image,
  **backs up both slots first**, writes only `boot0`, verifies the readback, and prints
  the undo `dd`.

## Result on our unit (2026-11-29)

- Open SPL (`spl-cm4.img`, 4 MiB `DHTB`, base618 v0.2) written to eMMC `boot0`
  by `flash-spl-android.sh`; readback verified.
- `boot0` = open SPL `fa259fd3…`; `boot1` = stock `dc56ff3b…` (fallback intact).
- Pre-flash `boot0`/`boot1` dumps match our earlier copies — the backup is
  trustworthy. Both are in `rg405v-backup/base618-spl-2026-11-29/`.
- Card: Samsung 256 GB (`EE8QT`) written with base618 v0.4
  (`p1` 16 MiB raw U-Boot, `p2` 512 MiB FAT bootfs, `p3` 1.6 GiB ext4 rootfs),
  then a third extlinux entry `rg405v-phase0` added with our 1h10 kernel
  (`Image-rg405v.uimg`), our USB-console initramfs and `ums512-1h10.dtb`,
  set as `default`.
- Undo SPL: `dd if=splloader.bin of=/dev/block/mmcblk0boot0` (root, force_ro 0),
  or let `boot1` take over.

## Card layout (proposal for RG405V)

| # | FS | Size | Role |
|---|---|---|---|
| p1 | raw | 16 MiB | U-Boot (`uboot_dhtb.img`) |
| p2 | exFAT | rest | ROMs |
| p3 | FAT32 | 128 MiB | bootfs: `Image.uimg`, `dtb/sprd/ums512-rg405v.dtb`, `extlinux.conf`, firmware initrd |
| p4 | ext4 | 16–24 GiB | rootfs (Armbian/ROCKNIX userspace) |

### Option 0 — no spare card (what we have today)

The 128 GB ROM card is 117 GiB with **99 GiB used, 18 GiB free**, label `ROMS`
(exFAT). Do **not** repartition it. Instead put the rootfs in a **file**:

```
ROMS:/linux/rootfs.ext4        8 GiB ext4, loop-mounted as /
ROMS:/<system>/…               untouched ROM library
```

The initramfs mounts the exFAT partition and `mount -o loop` the file — the
GarlicOS pattern, no eMMC or card partition change, reversible by deleting one
file. The kernel already has `CONFIG_BLK_DEV_LOOP=y` and `CONFIG_EXFAT_FS=y`.
Slower than a real partition (exFAT + loop); fine for bring-up, not the final
layout.

Partitions are found by **PARTUUID**, so the order is free. Putting the exFAT ROM
partition *before* the FAT bootfs makes it the first public volume — whether this
Android GSI's `vold` mounts it as the SD card depends on its fstab; **verify before
relying on Android seeing card ROMs**.

Until that is verified, the safe split is:

- **Android ROMs** → internal `/sdcard` (87 GB free today).
- **Linux ROMs** → the SD card (p2), mounted at `/roms`.
- To boot Android you remove the card (or add an Android entry to the U-Boot menu —
  not built yet).

## RG405V-specific risks

1. **The SPL is board-tuned for `ums512_1h10`/RG Rotate** (DDR init). Same SoC and board
   name, but untested here. If it does not run, `boot1` still has the stock SPL.
2. **BootROM download mode is the last resort** — same FDL/`spd_dump` path as the
   unbricker; verify it *before* flashing, not after.
3. **Panel/sticks/fan are still RG405V work** (doc 20). The boot chain does not help there.

## Revised order of work

| # | Step | Writes |
|---|---|---|
| 0 | Build the kernel + DTB, boot it via **slot B** with a rootfs on SD | slot B only |
| 1 | RG405V DTS: panel (already decoded), GT911, gpio-keys, sticks, fan, amp | — |
| 2 | Card: rootfs + ROMs; still booting via slot B | — |
| 3 | Flash the open SPL **only after** 0–2 work; then card-in/card-out boot | boot0 |
| 4 | Optional: move rootfs to eMMC (GPT) for speed — no longer required | GPT |

Steps 0–2 are fully reversible with the backups already taken. Step 3 is the only
boot-chain write and has a hardware fallback. Step 4 is optional and can be skipped
forever: with Linux on SD and Android on eMMC, nothing else needs to move.
