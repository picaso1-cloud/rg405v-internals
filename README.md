# Anbernic RG405V — Internals (Android)

Knowledge base for the **Anbernic RG405V** (Unisoc T618). **GammaOS Next v1.1
Lite (Android 14 / LineageOS 21) installed 2026-11-11**; bootloader unlocked,
Magisk 29.0, no GApps. Part of the three-device plan in `../MASTER-PLAN.md`;
shared techniques in `../SHARED-KNOWLEDGE.md`.

Evidence tags: **[seen]** observed here · **[inferred]** public docs/reasoning ·
**[unknown]** not probed.

## ⚡ CURRENT STATE (2026-12-09): the Linux port WORKS

A complete, reproducible Linux setup is running from microSD:

- **Kernel**: mainline `7.2.9-edge-sprd-ums512` (ADI write-drain patch;
  `regulator_ignore_unused` + `clk_ignore_unused` are **mandatory** boot flags)
- **Rootfs**: Arch Linux ARM aarch64 ("clean618" card) — Wi-Fi (iwd), ssh, pacman
- **Sticks/gamepad**: FIXED (3-cause chain solved: ADI race, unused rails,
  injection matrix; auto-calibration at open, per-slot tuning gains). Config in
  [`SETUP.md`](SETUP.md), full build/repro steps in [`PORT-GUIDE.md`](PORT-GUIDE.md)
- **Frontends**: **zfront** (Zenith UI, home/return button = tap back / hold home
  panel) + **ES-DE 4.0.0-alpha** (GLES build) — recipes in [`launchers/`](launchers/README.md)
- **Fan**: 55/47 °C hysteresis via GPIO 779 + PWM0, systemd service
- **Display**: 640×480 landscape (sway `transform 90`; DRM panel is 480×640)
- **Release**: binaries (kernel uImage, modules, DTB, joypad module, config) —
  see the repo **Releases** page; checksums inside

**Start here**: [`PORT-GUIDE.md`](PORT-GUIDE.md) (rebuild from scratch) ·
[`SETUP.md`](SETUP.md) (current known-good config) · [`SOURCES.md`](SOURCES.md)
(every source used). Historical session/test notes live in
[`archive/testing-labs/`](archive/testing-labs/).

## Device identity

| Item | Value | Evidence |
|---|---|---|
| SoC | Unisoc Tiger **T618** (2× Cortex-A75 @2.0 GHz + 6× A55), `ums512` | [seen] |
| GPU | Mali-G52, GLES 3.2, devfreq 384–850 MHz | [seen] |
| RAM | 4 GB LPDDR4X (3,623,772 kB visible), zram 2.14 GB | [seen] |
| Storage | **116.5 GB eMMC** + **128 GB microSD** (ROM library) | [seen] |
| Display | 4″ IPS touch, **640×480 landscape** (as mounted); DRM reports the raw panel as 480×640 portrait — the display stack applies `transform 90` (see [SETUP.md](SETUP.md)) | [seen] |
| Battery | 5500 mAh; 100 % = 3.935 V, health Good | [seen] |
| Connectivity | Wi-Fi 5 GHz (Unisoc **SC2355** SDIO), BT combo, 390/433 Mbps at probe | [seen] |
| Stock OS (replaced) | **Android 12**, build **V1.23**, security patch 2022-07-05, full GApps | [seen] |
| Bootloader / root | **UNLOCKED** (`flash.locked=0`, `verifiedbootstate=orange`, since 2026-11-11); **Magisk 29.0**, SELinux **Permissive** | [seen] |
| Custom OS (running) | **GammaOS Next v1.1 Lite** — Android **14** / LineageOS 21, `lineage_arm64_bvN-userdebug AP2A.240905.003`, no GApps | [seen] |
| Linux | **mainline 7.2.9 runs from microSD** (open SPL + SD U-Boot, no eMMC repartition); Android still boots with the card out. See [`HANDOFF-2026-11-29.md`](HANDOFF-2026-11-29.md) | [seen] |

> ⚠️ Anbernic's own product page warns that installing a third-party OS may make
> it impossible to flash back to the official OS. **Back up every partition and
> prove a rollback before the first write.** [inferred]

## Goals

1. **Highest feasible Android** — GammaOS Next (13/14) with a verified rollback.
2. **andr36oid layer parity** — performance floors, thermal control, zram,
   debloat, launcher, wireless ADB, USB gadget modes, input remaps,
   Tailscale + Moonlight.
3. **Best emulation** — AetherSX2/ARMSX2 (PS2), Dolphin (GC/Wii), PPSSPP,
   Yabasanshiro, Winlator/box64 where useful — measured per title.
4. **Documentation** — full hardware/firmware profile before any modification.

## Status

> **PS2 custom driver (2026-11-12):** **MaliSX2 0.4.1 works on the G52** via a
> patched ARMSX2 Nightly + **Vulkan** (CvS2 verified). See
> [`10-emulator-gpu-drivers.md`](10-emulator-gpu-drivers.md) for the exact
> reproduction and the other-emulator matrix.


> **2026-11-11: GammaOS Next v1.1 Lite is installed and booting.** Sequence:
> unlock (Linux `unisoc-unlock`) → `adb reboot fastboot` (fastbootd) →
> `FlashPartitions.sh` (exit 0, 0 failures) → `EraseUserData.sh` → first boot in
> ~2 min. Android **14**, no GApps, **Magisk 29.0**. Unbricker downloaded and verified 2026-11-12 (2,549,946,021 bytes, SHA-256 `9212eec4274da0bd…`)
> **not** downloaded (see below). Runbooks:
> [07-bootloader-unlock-lock-unbrick.md](07-bootloader-unlock-lock-unbrick.md) ·
> [03-gammaos-next-plan.md](03-gammaos-next-plan.md).

- [seen] Public specs collected (this file).
- [seen] Device state: **GammaOS Next v1.1 Lite (Android 14), bootloader
  unlocked, Magisk 29.0, no GApps, ADB over USB**.
- [seen] **Live recon complete** (stock era): identity/build V1.23, 77 A/B
  partitions, 116.5 GB eMMC, 128 GB microSD ROM library, T618 sysfs, panel
  480×640 portrait (UI 640×480), input devices, battery/thermals, SC2355 Wi-Fi.
  Full data: [02-recon-results.md](02-recon-results.md). Display = 640×480 landscape glass (DRM panel mode 480×640 portrait, rotated by the compositor).
- [x] **Bootloader unlocked** (2026-11-11) — procedure, traps and verification
  in [07-bootloader-unlock-lock-unbrick.md](07-bootloader-unlock-lock-unbrick.md).
  Internal storage was wiped; user waived the `/sdcard` backup.
- [x] **GammaOS Next Lite v1.1 flashed** (2026-11-11): archive `7z t` OK → 7
  images (4.2 GB) → both slots + logical `system`/`vendor` → erase userdata.
  Results in [03-gammaos-next-plan.md](03-gammaos-next-plan.md).
- [x] **Kernel/DT/driver deep dive** (stock era): kernel 5.4.161 config, full
  running DTS, PMIC/charger/panel/touch/WiFi/GPU topology (`recon/20261108/`).
  Kernel may differ on GammaOS Next — re-verify.
- [x] **Performance tuning** applied on stock (`06-optimization.md`); **void
  after the wipe**, kept as a checklist to re-apply on GammaOS Next.
- [x] **Post-flash health check** (2026-11-11): all subsystems OK; setup wizard
  force-stopped; `performance_mode` changed `max` → **`stock`** (idle 614 MHz /
  384 MHz GPU, SoC 45.0 → 39.3 °C); Wi-Fi + BT up, no GApps, no new crashes.
  Details: [08-post-flash-health-check.md](08-post-flash-health-check.md).
- [x] **Mods built and tested (2026-11-11):** mouse mode with configurable
  speed/deadzone/AB mapping (L1+R1+Select), USB mode switcher, **USB HID
  gamepad** (kernel `F_HID`), and the **andr36oid Panel** settings APK.
  Details: [09-mods-and-tuning.md](09-mods-and-tuning.md).
- [x] **microSD validated:** `f3write` + `f3read` over the full 118 GB →
  **0 errors**, 47/84 MB/s. 5.75 GiB test set (7 systems + BIOS) copied and
  SHA-256 verified.
- [x] **D-pad in Android UI: native, row-by-row** — A opens, B goes back.
  The Tab bridge written during diagnosis was the cause of a 2-row jump (hat
  already moved one row + injected Tab); it is retired and its autostart
  removed. Source kept in `tools/dpadkeys/` for reference. §5.
- [x] **Touchscreen recovery documented:** controller can latch after USB/HID
  work; a plain reboot does not clear it, a **full power-off** does. §8.
- [x] Unbricker downloaded/verified 2026-11-12 (2,549,946,021 bytes; SHA-256 `9212eec4274da0bd811a776078b9636e56af01d62d4a7f97d00960e2796b3b71`; `7z t` OK)
  from Google Drive, Windows SPD tool.
- [ ] Device setup wizard + **Magisk finish-install** (root not yet active in
  the shell: `id -u` = 2000, no `su`).
- [ ] **Daijishō / RetroArch / emulators** — not bundled in Lite; reinstall and
  re-point to the ROM library on a new microSD.
- [ ] andr36oid layer ported.
- [ ] Emulation/perf baseline recorded.

## Docs

| File | Content |
|---|---|
| [PORT-GUIDE.md](PORT-GUIDE.md) | ⭐ **Full port guide**: kernel build (config extraction, ADI patch, vermagic rule), DTB, boot flags, sticks calibration, display stack, Wi-Fi/ssh/pacman, fan — everything to reproduce the port from zero |
| [SETUP.md](SETUP.md) | ⭐ **Current known-good config snapshot** (2026-12-09): exact module conf, tuning gains, rest pads, services, open issues |
| [SOURCES.md](SOURCES.md) | ⭐ Every upstream source used (kernel trees, rootfs, drivers, launchers, firmware) with links |
| [rocknix-joypad.conf](rocknix-joypad.conf) | The exact working gamepad module config (deploy to `/etc/modprobe.d/`) |
| [device-tree/ums512-rg405v-touch.dts](device-tree/ums512-rg405v-touch.dts) | The device-tree source for our DTB |
| [launchers/](launchers/README.md) | zfront patches (home-button feature) + ES-DE GLES build recipe + frontend switcher |
| [tools/](tools/) | Controller Tester / Stick Logger (padtest) sources, `wifictl`, Android-era tools |
| [archive/testing-labs/](archive/testing-labs/) | Historical session notes, stick captures, root-cause investigations (kept for reference, superseded by the docs above) |
| [01-recon-plan.md](01-recon-plan.md) | Step-by-step probing + backup/rollback checklist |
| [02-recon-results.md](02-recon-results.md) | **Live read-only profile**: build, partitions, CPU/GPU, panel, input, battery, Wi-Fi, ROM library |
| [03-gammaos-next-plan.md](03-gammaos-next-plan.md) | GammaOS Next Lite install, unlock, backup, rollback and post-install validation |
| [04-apps-and-launcher.md](04-apps-and-launcher.md) | Installed apps (Daijishō, Droidify, Shizuku-Next), prepared updates, Chrome/browser notes |
| [05-kernel-drivers-deep-dive.md](05-kernel-drivers-deep-dive.md) | Kernel 5.4.161 config, full running DTS, PMIC/charger/display/touch/WiFi/GPU topology |
| [06-optimization.md](06-optimization.md) | Applied performance tuning: Daijishō default home, 0.5× animations, Doze exemptions, AOT compile, safe debloat + revert commands |
| [07-bootloader-unlock-lock-unbrick.md](07-bootloader-unlock-lock-unbrick.md) | **Verified** unlock (Linux `unisoc-unlock`), state verification, lock, unbrick/rollback, mode matrix, troubleshooting |
| [08-post-flash-health-check.md](08-post-flash-health-check.md) | Post-flash health check: subsystem matrix, setup-wizard spin, cosmetic D-state load, clock profiles (`max`→`stock`), Bluetooth HAL boot abort |
| [09-mods-and-tuning.md](09-mods-and-tuning.md) | **Mouse mode** (L1+R1+Select), USB modes, **USB HID gamepad**, the **andr36oid Panel** settings app, tuning applied, fan control, and the full microSD validation |
| [10-emulator-gpu-drivers.md](10-emulator-gpu-drivers.md) | **PS2 reproduction**: patched ARMSX2 + MaliSX2 on G52, driver traps, other-emulator matrix, PS3 result |
| [11-linux-port-feasibility.md](11-linux-port-feasibility.md) | **Linux on T618**: `ums512-1h10` board, rg-rotate/Arch-R bases, SD boot without eMMC writes, hardware bring-up list |
| [12-recovery-and-twrp.md](12-recovery-and-twrp.md) | **Recovery interfaces**: A/B layout, fastbootd, BROM/SPD, TWRP feasibility (`EEBBK` UMS512 precedent), rescue initramfs plan |
| [13-multiboot-menu.md](13-multiboot-menu.md) | **Multiboot design**: U-Boot bootmenu for Android / Linux / TWRP / rescue, SPL selection, one-shot `boot_target`, rollout phases |
| [14-gpu-acceleration-plan.md](14-gpu-acceleration-plan.md) | **GPU plan**: mainline Panfrost GLES 3.1 + PanVK Vulkan 1.3 (experimental), kmsro/sprd-drm checks, ARMSX2 gate, kbase+MaliSX2 fallback profile |
| [15-linux-gpu-parking-and-references.md](15-linux-gpu-parking-and-references.md) | **Parked track**: why we wait, resume triggers/watchlist, review of ARM Vulkan SDK, libGPULayers, fxlin/mali, PanVK article, RKNN/G52 note |
| [16-power-audit-and-watchdog.md](16-power-audit-and-watchdog.md) | **Power audit + watchdog**: real drain numbers, Doze/wakelock/service findings, safe tweaks, 10-min telemetry daemon, analysis thresholds and A/B protocol |
| [17-ai-optimization-blueprint-review.md](17-ai-optimization-blueprint-review.md) | **AI blueprint review**: Needle 3 on-device bench (2 s, 76 MB, 8/10), why "autonomous root AI" is the wrong target, deterministic-first architecture and safety contract |
| [18-sd-card-256gb-validation.md](18-sd-card-256gb-validation.md) | 256 GB Samsung card validation (cross-device storage) |
| [19-garlicos-bootloader-analysis.md](19-garlicos-bootloader-analysis.md) | **GarlicOS 2.0 bootloader mechanism** (patched `vendor_boot` + `DHTB`-signed `vbmeta`, f2fs rootfs on exFAT SD, `chroot`) and the Arch plan that uses it — no bootloader porting, Android untouched. **Now the fallback path** |
| [HANDOFF-ARCH-2026-11-29.md](HANDOFF-ARCH-2026-11-29.md) | **START HERE (Arch)** — state at compaction, the in-flight `pacman -Syu`, console access via USB, the six blockers, kernel-build traps, next steps, rollback |
| [23-rg405v-garlicos-port.md](23-rg405v-garlicos-port.md) | **the GarlicOS reference port** — GarlicUI launcher, the one-device gamepad (DT change), the RetroArch autoconfig profile, why libinput (and therefore sway) cannot see a gamepad, the display mode question |
| [22-arch-linux-arm-migration.md](22-arch-linux-arm-migration.md) | **Migrating the rootfs to Arch Linux ARM**: why (official aarch64 `retroarch 1.22` + PS1/N64/Dreamcast/MAME cores vs Debian's 12), what stays (kernel/DTB/initramfs), the Wi-Fi-before-pacman bootstrap, and rollback |
| [HANDOFF-2026-11-29.md](HANDOFF-2026-11-29.md) | **START HERE — Linux bring-up handoff**: current state (**7.2.9 boots from SD and runs systemd to `running`**, 640x480 display with picture, `wlan0` up, no more reset loop), the Wi-Fi-scan/CP2 bug, artifacts, build/update runbook, traps, next steps |
| [20-unisoc-mainline-kernel.md](20-unisoc-mainline-kernel.md) | **The T618 Linux kernel**: `thwonp/linux-mainline-sprd` (7.2.9, Armbian + deep sleep), what it already supports, RG405V DTS deltas, slot-B test boot, port phases |
| [21-sd-boot-chain.md](21-sd-boot-chain.md) | **SD boot chain**: open SPL (one 4 MiB eMMC boot0 write), SD U-Boot, card-in/card-out dual boot, card layout, why it beats eMMC repartition |
| [24-rg405v-kernel-experience.md](24-rg405v-kernel-experience.md) | **The kernel-port experience, consolidated** — hardware map, DT workflow, display rotation, the merged gamepad + every input trap (logind grab, SDL3 auto-map), audio/volume, thermal + fan, reboot/poweroff, Wi-Fi, Panfrost, userspace architecture |
| [25-garlicos-rg405v-reference-plan.md](25-garlicos-rg405v-reference-plan.md) | **Pivot plan**: freeze Arch, install GarlicOS 2.0 for RG405V (Buildroot rootfs + re-signed stock vendor_boot), learn the vendor button mapping/fan curve live, then return to Arch |
| [docs/ARCHIVE.md](docs/ARCHIVE.md) | Index of parked/superseded tracks with evidence pointers (Linux port, GPU/Vulkan, multiboot) |
| [tools/](tools/) | Sources: `mousemode.c`, `hidpad.c` + `hid-gadget.sh`, `controlpanel/` (APK sources), `scripts/` (service.d, usbmode, perfmode), `cactus-bench/` |
| [tools/unisoc_unlock_long.py](tools/unisoc_unlock_long.py) | Unlock helper with a configurable confirmation window (`UNLOCK_WAIT_MS`, default 240 s) instead of the tool's hard-coded 60 s |

## First contact checklist (completed 2026-11-08 → 2026-11-11)

1. ~~Do not flash anything yet.~~ → bootloader unlocked 2026-11-11.
2. [x] Developer options + USB debugging; `getprop` recorded.
3. [x] Partition table and readable partitions dumped (`02-recon-results.md`).
4. [x] Model/firmware confirmed (`ums512_1h10`, V1.23).
5. [x] Bootloader state + T618 tools confirmed
   (`07-bootloader-unlock-lock-unbrick.md`).
6. [x] GammaOS Next flash — **done 2026-11-11**; rollback proof still pending
   (unbricker downloaded/verified 2026-11-12).

## Useful references

- **No-root dashboard:** [`Zaruber/ohmyanbernic`](https://github.com/Zaruber/ohmyanbernic)
  — Termux web panel (CPU/RAM/storage/battery, files, processes, script runner),
  zero dependencies. Good for unrooted recon/telemetry; needs battery-optimization
  exemption + `termux-wake-lock`; local network only. See `../REFERENCES.md` §6.
- **Target OS:** GammaOS Next v1.1 (RG405M/V/RG505, Android 13/14).
- **Backup/flash:** T618 toolchain still **[unknown]** — verify `fastboot`/
  Unisoc tooling and a vendor image before writing.
