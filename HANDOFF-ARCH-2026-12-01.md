# HANDOFF — 2026-12-01 · Arch-R on RG405V (dual-slot plan)

Self-contained resume point. Read with `26-rg405v-garlicos-live-observations.md`
(measured GarlicOS facts) and `24-rg405v-kernel-experience.md` (mainline port).

## 1. Where the device is right now

- **Booted GarlicOS from SD** (Buildroot), reached through the GarlicOS
  `vendor_boot` first-stage; `garlicui`, `gamepad`, `audio` running.
- Access: `ssh -i ~/.ssh/id_ed25519 root@192.168.1.9` (device on the LAN via
  Wi-Fi we configured) and `adb` root over USB (`79783730379533`).
- eMMC (hash-verified with root): `vbmeta_a/b` = `d22f30f9…` (GarlicOS `83.img`),
  `vendor_boot_a/b` = `2d23135e…` (GarlicOS `YQ.img`), `boot_a/b` = stock PAC
  (`ea410c1b`), `boot0` = stock SPL `dc56ff3b…`.
- Android: factory **v1.23, Android 12** (SPD/PAC flash on 2026-11-30); boots
  fine and is reachable by power-cycling without the SD combo.
- Active slot: **b**. Bootloader: `verifiedbootstate=orange`, `flash.locked=0`.

## 2. What this session established

1. The earlier brick was an **AVB chain mix**, not corruption: GarlicOS `83.img`
   chains `boot`/`dtbo` → `ea410c1b` (stock), while GammaOS re-signs them
   `2597c218`. Never cross the families. Checker:
   `~/Andr36oid/rg405v-backup/check-avb-chain.sh VBMETA BOOT DTBO VENDOR_BOOT`.
2. GarlicOS's install = `vbmeta_a/b` + `vendor_boot_a/b` only (official
   `Installer.apk` `res/83.img`, `res/YQ.img`); its boot combo needs **USB
   unplugged** and goes to Android **recovery** when plugged in.
3. BROM writes: bulk `rawdata` silently discards; `rawdata 0` commits; AVB
   partitions (`vbmeta`) stall at the last chunk and wedge the eMMC. Use it only
   for `boot0`-class partitions.
4. **`CONFIG_KEXEC` is off** in the stock 5.4 kernel → no hand-off to mainline
   from GarlicOS.
5. **`fastboot` cannot write `boot0`** (eMMC boot hardware partition, no GPT entry).
6. Fan is manual-only in the stock DT (`pwm-fan` has no cooling-levels/trips):
   `echo 1 > /sys/class/hwmon/hwmon0/pwm_en; echo 255 > pwm1` → audible; `0 0` → silent.
7. Backlight: `sprd_backlight` 0–255 (was 72). Audio volume: tinyalsa `HPL/HPR Gain`.

> **Correction to an earlier claim:** mainline 7.2.9 **does** have Wi-Fi
> (SC2355 SDIO, WPA2 only — see doc 24 §1). Plan B therefore keeps Wi-Fi; the
> vendor `sc2355_sdio_wlan.ko` is *not* needed.

## 3. Plan B2 — mainline via the `boot` partition (no BROM)

Dual-slot: **slot b = Android (keep), slot a = Arch-R (experimental)**.
`vbmeta`/`boot` are per-slot, so slot a work cannot break Android on b.

Step 0 — preflight (5 min, no writes)
```sh
adb reboot bootloader && fastboot devices
fastboot getvar current-slot          # expect b
fastboot getvar partition-type:boot0  # expected: not found (confirms no fastboot boot0)
```

Step 1 — build the images
```sh
K=~/Andr36oid/rg405v-kernel/out            # kernel (31 M), dtb (42 K), ramdisk (645 K)
AVB=~/Andr36oid/rg405v-backup/avbtool.py
# 1a. initramfs: mount the SD rootfs (ext4/f2fs), switch_root, never touch /dev/watchdog*
# 1b. boot.img v4 = our Image + that initramfs (page-size 4096)
# 1c. disabled vbmeta
python3 $AVB make_vbmeta_image --flags 2 --output vbmeta_disabled.img
```

Step 2 — the only unknown, tested without writing
```sh
fastboot boot boot.img        # runs from RAM; nothing on eMMC changes
```
- boots to Arch → proceed. Does not boot → stop and read the serial/console;
  do not flash.

Step 3 — commit to slot a only
```sh
fastboot flash boot_a boot.img
fastboot flash vbmeta_a vbmeta_disabled.img
fastboot --set-active=a
fastboot reboot
fastboot --set-active=b       # to return to Android
```

Rollback (per slot, all fastboot-only):
```sh
P=~/Andr36oid/rg405v-backup/pac-full-2026-11-30
fastboot flash boot_a    $P/boot_a.img
fastboot flash vbmeta_a  $P/vbmeta_a.img
fastboot flash vendor_boot_a $P/vendor_boot_a.img
```

## 4. Fallback B1 — base618 SPL + SD U-Boot (needs BROM)

Only if step 2 refuses an unsigned/disabled-vbmeta boot.
- SD: write `~/Andr36oid/rg405v-kernel/artifacts/base618/base618-card.img`
  (U-Boot + kernel + DTB + extlinux), then `artifacts/arch-install.sh /dev/<card>p3`.
- `boot0`: base618 SPL, BROM **`rawdata 0`** only, read-back verified:
  `spd_dump --wait 60 fdl fdl1 0x5500 fdl fdl2 0x9efffe00 exec rawdata 0 blk_size 65535 write_part boot0 <spl> read_part boot0 0 4096 chk.bin`
- Known good way back: SPD Upgrade Tool (Windows VM, `spdflashtool/`) + PAC.

## 5. Recovery matrix

| symptom | cause | fix |
|---|---|---|
| bootloop → `1782:4d00` | AVB chain mismatch | restore matching set (checker first) |
| device gone from USB | eMMC controller wedged by a stalled BROM write | unplug + hold power 15 s |
| BROM write reports OK, data unchanged | bulk `rawdata` no-op | redo with `rawdata 0` |
| Android won't boot after slot-a work | active slot is a | `fastboot --set-active=b` |
| nothing works | — | SPD tool + PAC (Windows VM, `10.0.2.15` guest / host `10.0.2.2` SMB) |

## 6. Artifact index

| what | path |
|---|---|
| Avb checker + avbtool | `~/Andr36oid/rg405v-backup/check-avb-chain.sh`, `avbtool.py` |
| Factory PAC images | `~/Andr36oid/rg405v-backup/pac-full-2026-11-30/` |
| FDL1/FDL2 (BROM) | `~/Andr36oid/rg405v-backup/pac-extract-2026-11-30/` |
| Mainline kernel build | `~/Andr36oid/rg405v-kernel/out/` |
| Arch overlay (sway, archr, RA, pactl shim) | `~/Andr36oid/rg405v-kernel/artifacts/arch-overlay/` |
| Arch install script | `~/Andr36oid/rg405v-kernel/artifacts/arch-install.sh` |
| base618 SD image + SPL | `~/Andr36oid/rg405v-kernel/artifacts/base618/` |
| GarlicOS payloads | `~/Andr36oid/rg405v-garlicos/payload/` (`83.img`, `YQ.img`) |
| eMMC backups (pre-GarlicOS) | `~/Andr36oid/rg405v-backup/boot-slots-2026-11-28/` |
| spd_dump (rebuildable) | `/tmp/opencode/spl_flash/spd_dump` — see §7 |
| Live GarlicOS captures | `recon/20261201-garlicos-live/` |

**Missing / must download:** `~/Andr36oid/downloads/ArchLinuxARM-aarch64-latest.tar.gz`
(needed by `arch-install.sh`, only for fallback B1).

## 7. Tooling notes

- **spd_dump rebuild** (survives `/tmp` wipes):
  clone `TomKing062/spreadtrum_flash`, patch `common.c` `unsigned long long time, unix;`
  → `unixt` (3 replacements), build with
  `-DUSE_LIBUSB=1 $(pkg-config --cflags libxml-2.0)` and `LIBS="-lm -lusb-1.0 $(pkg-config --libs libxml-2.0)"`.
- **udev** for the console: `1782:4d00 MODE=0666` (qemu/libvirt needs it).
- **Windows VM** (Boxes): USB controller must be `ich9-ehci1` + UHCI (Win7 has no
  xHCI driver); hostdev is re-attached by `rg405v-usb-watch.service`; SMB shares
  `\\10.0.2.2\pac` and `\share` (user `souhail`, pass `rg405v`).
- Device shares Wi-Fi creds with the host: `Tenda_ED9470_5G / 1122334455`.

## 8. Open questions

1. Does the unlocked bootloader accept an **unsigned `boot.img`** or a
   **`--flags 2` vbmeta**? → answered by `fastboot boot`.
2. Is `fastboot --set-active` honoured on this bootloader? (never exercised here)
3. Clean-boot resource numbers: GarlicOS vs Arch vs Android (current sample is a
   hybrid recovery+chroot boot and invalid).
4. PanVK feature level (unmeasured). Vulkan only exists on mainline.
5. Fan on mainline: `fan-power-en-gpios` (ap_gpio 139) + userspace curve; the
   stock DT has no trips, so a curve must be ours.

## 9. Next actions (in order)

- [ ] Preflight `getvar` (step 0) — no writes.
- [ ] Build `boot.img` + `vbmeta_disabled.img`.
- [ ] `fastboot boot` test.
- [ ] If green: flash slot a, boot Arch-R, verify panel/touch/gamepad/audio/fan/Wi-Fi.
- [ ] Then: PanVK measurement, Arch-R polish, Proton/FEX experiment (last).

## 10. Test round results (2026-12-01 late) — read before flashing anything

1. **`fastboot boot` is a no-op on this bootloader.** It transfers the image and prints
   `Booting OKAY`, then the device lands in **fastbootd** (`ro.bootmode=fastboot`). Verified with
   *both* our mainline image and the stock PAC `boot_a`. → There is no zero-write way to test a kernel.
2. **`fastboot --set-active=a` works** (`Setting current slot to 'a' OKAY`).
3. **Black screen + fan running + no USB + no LED** was *not* a bad slot. `misc` still had the old
   **`bootonce-bootloader`** BCB at offset 0 (and `_b` at offset 2048). Every boot obeyed it →
   download mode/fastbootd → black screen.
4. **Recovery that worked** (from BROM, `1782:4d00`, retry until the FDL connects):
   ```sh
   spd_dump --wait 25 --verbose 1 fdl fdl1 0x5500 fdl fdl2 0x9efffe00 exec \
       rawdata 0 blk_size 65535 write_part misc <PAC>/misc.img set_active b
   ```
   `misc` writes are the reliable class; after this Android booted normally on slot b.
5. `spd_dump set_active b` alone works (writes `w_mem_to_part_offset: wrote to 1 part(s) for VAB device`),
   but it does **not** clear the BCB command — always rewrite `misc` first if a stale command is suspected.

### Revised plan

- The `fastboot boot` step in §3 is **removed**. Testing the mainline kernel requires writing it
  somewhere: `boot_a` (fastboot) or the SD (base618 SPL in `boot0`, BROM).
- The safety net for a bad `boot_a` is now *proven*: device falls back to BROM → rewrite `misc` from
  the PAC + `set_active b` → Android returns, with no writes to `boot_a` needed.
- Therefore: **flash `boot_a` with the mainline image and `vbmeta_a` (flags 2)**, keep slot b Android,
  and use the BROM+`misc`+`set_active b` path as the rollback. Kernel iteration after that is a
  reflash of `boot_a` over fastboot.
- If a reflash of `boot_a` over fastboot ever fails while in Android, the fallback is the SPD tool + PAC.

## 11. Safety policy (agreed 2026-12-01)

**No eMMC writes** (boot_a/b, boot0, uboot_a/b, vbmeta) until a deliberate decision is taken with
the risk written down. Rationale: two of the three write paths are unproven (BROM stalls on AVB
partitions; `fastboot boot` is a no-op, so a bad `boot_a` cannot be test-booted), and a brick costs
a full SPD/PAC restore.

### Zero-risk work that is still high value (SD card only)

The eMMC already contains the SD-boot enabler (GarlicOS `vbmeta` + `vendor_boot`), and the stock
5.4 kernel boots from `boot_a`. Everything on the SD card can be rewritten from the laptop, so this
path cannot brick anything:

1. Put an **Arch Linux ARM aarch64 rootfs** on the SD card, keeping `boot/init` (adapt it to Arch:
   mount rootfs, bind mounts, chroot/exec).
2. Copy the **vendor kernel modules + firmware** from the GarlicOS rootfs
   (`/lib/modules/*.ko`, `/lib/firmware/`) — they match the running 5.4 kernel exactly.
3. Bring up the same stack we documented: `retrogame_joypad` (singleadcjoy), `gpio-keys`,
   sc2730 audio (tinyalsa / ALSA), `sprd_backlight`, `hwmon0 pwm_en`+`pwm1`, sc2355 Wi-Fi.
4. GPU: the vendor **Mali blob** (GLES) — same driver family as Android, likely *faster* than
   Panfrost for RetroArch/PPSSPP/Dolphin; no Vulkan.

Outcome: an independent (non-Android) Arch system with full control and low overhead, built with
zero eMMC risk. It also gives real numbers for the Android-vs-Linux comparison.

### Correction (same day): the boot0 write is the LOW-risk route, not the risky one

`21-sd-boot-chain.md` already documented the design: **one 4 MiB write to `boot0`** (open SPL),
`boot1` untouched as hardware fallback, and *no card → stock U-Boot → Android*. We did exactly this
on 2026-11-29 (mainline 7.2.9 booted from SD); the 11-30 recovery restored the stock SPL
(`dc56ff3b`), and that single restore is the only reason mainline no longer boots.

Artifacts are ready:
- SPL to write: `~/Andr36oid/rg405v-backup/base618-spl/spl-cm4.img`
  = `fa259fd3527638db2ba01d194e83822ae65bb375299be0140dbb3f0944f65017` (4 MiB, DHTB header),
  identical to the pre-restore dump `garlicos-emmc-2026-11-30/boot0.img`.
- Stock to restore: `boot-slots-2026-11-28/splloader-boot0.img` = `dc56ff3b…`
- Card image: `rg405v-kernel/artifacts/base618/base618-card.img` (2.1 GB, U-Boot + kernel + DTB + rootfs)

Risk comparison (revised):

| route | fallback | testability | verdict |
|---|---|---|---|
| **boot0 ← open SPL (4 MiB)** | `boot1` stock copy + BootROM check + user dump; no card → Android | proven 2026-11-29 | **preferred** |
| `boot_a` ← mainline image | none; bad image = BROM only | none (`fastboot boot` is a no-op) | avoid |
| SD-only (Arch on 5.4) | n/a | always | safe but no mainline/Panfrost |

Procedure (boot0): BROM `rawdata 0` write → read back 4 MiB → compare to `fa259f…` → power on
with the card → mainline. Iterate kernels by editing the card, never the eMMC.

## 12. BROM boot0 write is IMPOSSIBLE on this unit (proven 2026-12-01, 3 attempts)

- `write_part boot0` → `part not exist`: the FDL partition name is **`splloader`**, not `boot0`.
- With `write_part splloader`: backup-read works, the write streams to **100 %** (42 Mb/s), then the
  FDL link dies (`LIBUSB_ERROR_TIMEOUT`) and the content is **NOT committed** (verified with a fresh
  session read-back: boot0 unchanged). `rawdata 0` did not help. Boot0 writes via Linux BROM are a
  dead end on this unit. (Windows SPD Upgrade Tool wrote boot0 successfully on 11-30 via PAC.)
- Root on factory Android v1.23 is blocked: `adb root` refused (production build), `/system/xbin/su`
  exists but `/system` is mounted `nosuid` → `setgid failed`. Permissive SELinux doesn't help.
- GarlicOS SD boot needs the exact combo (power, +1.5 s home/back, release at logo, USB unplugged)
  and proved unreliable in practice.

## 13. Decision: GammaOS Next (user, 2026-12-01)

Factory Android → **GammaOS Next v1.1.0 Lite** (public release, Android 14, **Magisk root**).
Purpose: a rooted eMMC OS so `boot0 ← base618 SPL` can be written through the kernel
(`flash-spl-android.sh` method: `force_ro 0` → dd → read-back → `force_ro 1`), which is the
documented base618 path and bypasses the wedging BROM entirely.

- Release: `TheGammaSqueeze/GammaOSNext` tag `v.1.1.0-ANBERNICT618`, **RG405V Lite** (5 × 7z parts).
- Flash: **fastbootd + FlashPartitions.sh (Linux)**, then `EraseUserData.sh`, reboot. No SPD tool.
- Prereqs met: bootloader unlocked (`orange`), USB debugging on, microSD out during flash.
- Consequences: GarlicOS-from-SD enabler (vbmeta/vendor_boot) is **replaced** → GarlicOS combo
  boot gone; stock v1.23 gone. Rollback = factory PAC restore (SPD Upgrade Tool, proven).
- After GammaOS root: dd boot0 (read-back verified), swap card to base618 → mainline auto-boots;
  card out → GammaOS.

## 14. boot0 WRITE COMPLETE (2026-12-01 00:3x) — the safe path worked

GarlicOS accidentally booted from its card (no combo needed with card present + USB once adb is up,
adb shell = uid 0 root). From there, the kernel path committed instantly:

    adb push spl-cm4.img /tmp/
    echo 0 > /sys/block/mmcblk0/force_ro
    dd if=/tmp/spl-cm4.img of=/dev/block/mmcblk0boot0 bs=1M conv=fsync
    echo 1 > /sys/block/mmcblk0/force_ro
    dd read-back 4 MiB -> sha256 fa259f... EXACT MATCH

Pre-write backups on laptop: boot0/boot1-backup-2026-12-01.bin (both dc56ff3b stock), readback
kept as boot0-readback-verified-2026-12-01.bin. GammaOS Next archive remains unused (root came
free from GarlicOS; no OS was flashed). BROM attempts left boot0 untouched (section 12).

State: eMMC boot0 = base618 open SPL (fa259f), boot1 = stock. Card in = mainline 7.2.9 from SD;
card out = stock U-Boot -> Android/GarlicOS chain per 21-sd-boot-chain.md.

## 15. How GarlicOS actually booted (observed 2026-12-01, for future sessions)

**Recipe that worked, no combo pressed:**
1. GarlicOS card in the slot, device running Android, USB connected (adb working).
2. `adb reboot fastboot` was issued (delivery uncertain — adb had dropped; device rebooted by itself
   or the user power-cycled it).
3. Device came up **directly in GarlicOS** — launcher UI, adb state `recovery`, **uid 0 root**, no
   button combo involved.

**Interpretation (consistent with all evidence):** the GarlicOS `vendor_boot` runs as the Android
*recovery* ramdisk (`ro.bootmode=recovery`, adb device state `recovery`, and doc 26's "combo with
USB → recovery"). With the GarlicOS card present, the boot chain lands in it — tonight a plain
reboot sufficed; the doc-26 combo (power, +1.5 s home/back, release at logo, USB unplugged) is the
fallback if a plain boot doesn't. Earlier combo attempts failed while a plain reboot succeeded —
possibly USB-attach or misc state dependent; don't over-trust either path, just try plain reboot
with card first.

**Practical recipe for root access on this unit:**
    GarlicOS card in → boot (plain, or combo if needed) → plug USB → `adb shell` = root.
