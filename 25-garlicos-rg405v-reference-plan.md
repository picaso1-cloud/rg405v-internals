# 25 — Pivot: run GarlicOS 2.0 on the RG405V as the reference, then return to Arch

**Decision (2026-11-30, user):** freeze the mainline/Arch work in a restorable
state, install and run **GarlicOS 2.0 for RG405V** (the complete system), learn
its control mapping, fan curve and other board logic **live**, then redo the
Arch build with that ground truth.

Two things were still open on Arch that this directly answers:

* **button mapping (mangled/reversed)** — GarlicOS ships the vendor
  `singleadcjoy.ko` + its own gamepad daemon + GarlicUI, i.e. the mapping the
  board was designed around;
* **fan control** — the vendor driver carries the temperature/fan logic
  (`fan-power-en-gpios` + trips) that mainline does not have.

## What GarlicOS 2.0 for RG405V actually is

From `recon/20261129-garlicos/NOTES.md` and the upstream releases:

| part | source | note |
|---|---|---|
| rootfs | `GarlicOS/buildroot` **v2.0.2** release asset **`aarch64-rootfs.7z` (267 MB)** | Buildroot: RetroArch, GarlicUI, board scripts |
| boot chain | `GarlicOS/bootloader_anbernic_rg405` **v1.0.0**, asset **`Installer.apk` (63 MB)** | installs from Android; patches + re-signs the stock `vendor_boot` |
| kernel | **stock Unisoc 5.4 vendor kernel** (inside vendor_boot) | *not* mainline; no Panfrost in that kernel (GarlicOS says "no HW acceleration") |

Install flow: boot **Android** (eMMC untouched) → install the APK → it writes
the rootfs to the SD card and patches the stock boot chain → reboot = GarlicOS.

## Progress preserved (this is the "save" before flashing)

Everything needed to rebuild the Arch state:

* **Docs** — `24-rg405v-kernel-experience.md` (full kernel knowledge),
  `HANDOFF-ARCH-2026-11-29.md`, `23-...garlicos-port.md`, `20/21` (kernel +
  SD chain), this file.
* **Kernel tree + DTB source** — `~/Andr36oid/rg405v-kernel/linux-mainline-sprd`
  and versioned `device-tree/ums512-rg405v-touch.dts` (repo).
* **Artifacts** — `rg405v-kernel/artifacts/`: gamepad bridge + trainer,
  `rg405v-volume`, `pactl`/`setsettings.sh` shims, systemd units, sway config,
  retroarch autoconfig, audio routes script. All in git history of the
  `rg405v-kernel` artifacts + `rg405v-internals`.
* **Boot / device backups** — `~/Andr36oid/rg405v-backup/`:
  * `boot-slots-2026-11-28/`: `boot_a.img`, `boot_b.img`, `dtb_b.img`,
    `dtbo_b.img`, `init_boot_b.img`, `misc.img`, `misc-after-switch.img`
  * `base618-spl-2026-11-29/splloader-boot0.img` ← **stock boot0 to restore**
  * `splloader.bin` / `splloader_bak.bin` ← open SPL (base618) to re-flash
  * `sdcard/`, `stock-2026-11-11/`, `custom-2026-11-12/`
* **Reconstructible** — ALARM rootfs (pacman), the `archr-launcher` binary
  (Rust source, built on-device), the ALARM kernel (`/boot` files are small;
  back them up from the device before wiping if desired).

> Before flashing anything, run the device-side backup if the system is up:
> `tar czf /tmp/rg405v-backup/boot-and-configs.tar.gz -C / boot etc usr/local/bin usr/share/archr* root/.config`
> and pull it to the host.

## Required step 0: restore the stock boot chain

Our SD chain replaced eMMC `boot0` with the open SPL (base618). GarlicOS boots
through the **stock** Android chain, so:

1. Write `splloader-boot0.img` back to eMMC `boot0` (SPD/flash tool, or the
   documented method in `docs/RECOVERY.md` / `07-...`).
2. `boot1` was never touched (BootROM fallback) — leave it.
3. Card out → Android must boot. Card in → the patched GarlicOS chain.

## Study checklist while GarlicOS runs (the actual goal)

1. **Buttons**: read the vendor `singleadcjoy.ko` bindings + GarlicOS's gamepad
   daemon (`rg405.c` translation is already in
   `recon/20261129-garlicos/package/gamepad/`) and note the physical button →
   `BTN_*` mapping it produces; record what GarlicUI does with each. Compare
   with our `24-...` mapping table.
2. **Fan**: `cat /sys/class/...` for the fan nodes GarlicOS creates; `dmesg | grep -i fan`;
   `ls /sys/class/hwmon`; read the vendor driver parameters (`modinfo`, `/sys/module/*`);
   note the trip temperatures and the ON/OFF/PWM values. This is the curve we
   never found on mainline.
3. **Thermal/performance**: governor settings, CPU/GPU OPP caps, thermal zones
   and trip points (`/sys/class/thermal`), and their userspace thermal daemon
   if any.
4. **Audio**: their mixer state (`amixer -c 0 contents` dump) and boot script
   vs our routes script.
5. **Wi-Fi/BT**: module parameters, firmware files, and the exact
   `wpa_supplicant`/config used (WPA2 only confirmed earlier).
6. **Power**: suspend/wake behaviour, power-key handling, and how shutdown/reboot
   is implemented (they run the stock kernel, so reboot works — note the
   mechanism: stock bootloader/PMIC).
7. **RetroArch**: their config (video driver, rotation, input driver) and
   autoconfig profiles.
8. Dump everything to the host: `/etc`, `/root/.config`, dmesg, lsmod,
   `/proc/device-tree` view from the *stock* kernel, and the SD rootfs tar.

## Return to Arch (with the learned data)

1. Re-flash `splloader.bin` (open SPL, base618) to `boot0`, restore the SD
   layout (`21-sd-boot-chain.md`), and reinstall ALARM + restore the config tar
   / artifacts (or keep an image of the SD from step 0 if space allows — the
   rootfs is ~6 GB, fit it on the host).
2. Apply the learned button mapping (bridge + launcher semantics) and the fan
   curve (pwm-fan levels/trips, or a userspace controller) to the mainline DT.
3. Update `24-rg405v-kernel-experience.md` with the vendor-verified values.

## Risks / safety

* Flashing writes only the SD card and eMMC `boot0`; Android on eMMC stays
  intact (verified in doc 19/21 and by this project's earlier work).
* Both SPL images are dumped on the host → `boot0` is reversible.
* The Arch rootfs is reconstructible from ALARM + artifacts; take the
  `boot-and-configs` tar first if the current system is reachable.

---

## 2026-11-30 — offline installer prepared on the Arch card (no APK, no shell)

Findings from the card's persistent journal (read on the host with
`journalctl -D <card>/var/log/journal`):

* **No kernel hangs.** The last boot (11:33–11:43) ended with a clean
  `System is powering down`; there is no panic / hung-task / thermal-critical
  entry in any boot. The 23:5x lockups were the reboot-without-restart-handler
  halt, and the "device unresponsive" sessions were: iwd not seeing HOME-NETWORK
  (it connected at 00:26 at −71 dBm; at 11:33 it never attempted), the serial
  getty not restarting after USB gadget re-enumeration, and the device being off.
* Wi-Fi = **iwd + systemd-networkd**; three known networks exist
  (`HOME-NETWORK`, `CPE-C391`, a hotspot). Serial getty was enabled but started
  once per boot; a `Restart=always` drop-in is now deployed on the card.

### Installer method (used instead of the APK)

The APK's payloads were extracted (`res/YQ.img` = patched vendor_boot,
`res/83.img` = signed vbmeta) and its dex shows the exact action: write
`vendor_boot_a/b` and `vbmeta_a/b`. The SPL on eMMC `boot0` is already the
stock one (`dc56ff3b…`, same bytes as both dumps), so restoring it is a no-op
but kept for safety.

Because the device had no shell/Wi-Fi at the time, the install was prepared
**offline on the card**:

* `/root/garlicos/` on the card: `YQ.img`, `83.img`, `splloader-boot0.img`,
  `SHA256SUMS`, `install.sh`.
* `rg405v-garlicos-install.service` (oneshot, before graphical.target,
  `ConditionPathExists=!/root/garlicos/.done`): verifies checksums, backs up
  `vendor_boot_a/b` + `vbmeta_a/b` + `boot0` **to the card**, writes the
  GarlicOS bootloader to both slots, restores the stock SPL, then powers off.
* Next boot (card in) → runs unattended → powers off. Bring the card back and
  copy `/root/garlicos/backup/` to the host, then format the card for GarlicOS
  (exFAT, `boot/init` + `boot/rootfs.f2fs`).

### Install completed (2026-11-30)

* **vendor_boot + vbmeta written to both slots** by the offline installer
  (log: 105 MB × 2 + 1 MB × 2 via `dd`, eMMC at ~170 MB/s).
* **eMMC boot0 restored to the stock SPL**: first attempt failed with
  `Operation not permitted` because Linux locks eMMC boot partitions — the fix
  is `echo 0 > /sys/block/mmcblk3boot0/force_ro` before the `dd`. Second run:
  write + read-back hash `dc56ff3b…` = the stock dump. **The open SPL is gone
  from boot0**; the stock chain is back.
* **Original eMMC images saved on the host**:
  `~/Andr36oid/rg405v-backup/garlicos-emmc-2026-11-30/`
  (`vendor_boot_a/b.img` 100 MB each, `vbmeta_a/b.img` 1 MB each,
  `boot0.img` 4 MB, checksums). Note: the bootloader slot images were
  byte-identical (a == b).
* **SD card built as the GarlicOS card**: MBR + single exFAT partition
  (label `GARLICOS`, 238.5 GB), `boot/init` (from `GarlicOS/init_template`)
  and `boot/rootfs.f2fs` (2.0 GiB, extracted from `aarch64-rootfs.7z` v2.0.2).
* **Boot**: power off → hold power → at ~1.5 s also hold home/back → release
  at the Anbernic logo → GarlicOS. Card out → Android.
* **Power note (verified)**: `sync; poweroff -f` powers the device off cleanly
  in ~5 s (PMIC `pm_power_off` works). The stuck cases are the `reboot` path
  (no kernel restart handler) and a graceful `systemctl poweroff` that can
  stall — hence the forced variant. A `rg405v-reboot` watchdog helper is the
  planned fix for the next Arch build (arm `/dev/watchdog0`, stop feeding).
* **Do not pull the card while the device is running** — `poweroff -f` leaves
  ext4 in "shutdown" mount state (harmless for a clean fs, but reads return
  EIO until remounted; `debugfs` still reads it).
