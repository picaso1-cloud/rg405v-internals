# PROJECT STATUS — Handhelds (compaction checkpoint)

**Date:** 2026-11-08 · **Purpose:** complete cross-project state so context can
be compacted and work resumed from this file alone. Mirrored in the device repos.

> **Start here:** `MASTER-PLAN.md` (goals, shared architecture, roadmap) ·
> `SHARED-KNOWLEDGE.md` (reusable findings) · `docs/DECISIONS.md` ·
> `docs/RE-METHOD.md` · per-device repos below.

> **2026-12-01 — RG405V: resume point for Arch-R.** The device is on the
> factory **v1.23 Android 12** (SPD/PAC flash), bootloader unlocked, active slot
> **b**; GarlicOS's `vbmeta`+`vendor_boot` are on eMMC (they enable SD boot and
> are AVB-consistent with stock `boot`). Plan: keep Android on slot b, put
> mainline 7.2.9 into **slot a** via `fastboot` (no BROM), tested first with
> `fastboot boot`. Everything measured from a live GarlicOS session is in
> `26-rg405v-garlicos-live-observations.md`; the step-by-step resume is
> [`HANDOFF-ARCH-2026-12-01.md`](HANDOFF-ARCH-2026-12-01.md).

> **2026-12-02 — RG405V: a working Arch handheld.** The SD card now boots to a **working ArchR
> launcher** (landscape, ~100–160 ms) with: display 640×480 proven, Wi-Fi (wpa_supplicant; iwd is
> impossible on this kernel), SSH + serial root, **fan on/off curve** (silent idle), **all buttons**
> (canonical map, evtest-verified), **analog sticks** (vermagic-matched rocknix module, 4 axes),
> RetroArch + cores + **ARMSX2 PS2 core**, **PortMaster** (foot terminal), **moonlight**, volume
> keys service, pipewire audio, pacman 7.1 with a **kernel-package guard**. Next step agreed: port
> the **ArchR firmware image** as the userland (doc 28) on a spare SD. Full state, procedures and
> next actions: [`HANDOFF-ARCH-2026-12-02.md`](HANDOFF-ARCH-2026-12-02.md).

> **2026-12-03 — compaction point.** Device runs the ArchR userland (launcher/Wi-Fi/SSH/buttons/fan);
> sticks respond but one-sided; the card was left booting a staged vendor-kernel entry that hangs.
> **First action: restore `default base618` in p2's extlinux.** Everything else, procedures and the
> stick state: [`HANDOFF-ARCH-2026-12-03.md`](HANDOFF-ARCH-2026-12-03.md).

---

> **2026-11-29 — RG405V Linux: a working system.** Mainline **7.2.9 boots from
> SD** via the open SPL and hands over to the Armbian rootfs:
> `systemctl is-system-running` = **`running`**, multi-user + graphical targets,
> ssh, USB console with autologin root, the panel at its native **480x640 with a
> picture**, 3.3 GiB usable, **`wlan0` up**.
>
> The reset loop that ended session 2 is **fixed and verified**: the initramfs
> was opening the 30 s PMIC watchdog, and the feeder cannot survive
> `switch_root`, so the board reset ~30 s after the handover with systemd fully
> up. The initramfs no longer touches `/dev/watchdog*` and the kernel feeds it.
>
> Open: the first `iw scan` crashes the Wi-Fi CP2 (`command 11 timeout`);
> touch (GT911 NACKs), sticks, audio, GPU firmware, card layout. Full state,
> artifacts and runbook: [`HANDOFF-2026-11-29.md`](HANDOFF-2026-11-29.md).

## Devices & access

| Device | SoC | OS | Access |
|---|---|---|---|
| **Powkiddy RGB10 Max 2** | RK3326, 1 GB | andr36oid (Android 11) on SD | `adb connect <ip>:5555` (192.168.0.99 / 192.168.31.190); root daemon via `/data/local/tmp/cmd.in`; **currently: new SD card pending** |
| **Anbernic RG353V** | RK3566, 2 GB | **GammaOS_Lite_v1.5** (Android 12, eMMC) + **ArkOS** (TF1) + ROMs (TF2) | Android: wireless adb `192.168.1.148:5555` (Magisk). ArkOS: `ssh ark@192.168.1.148`, password `ark`. Both currently offline |
| **Anbernic RG405V** | Unisoc T618, Mali-G52 MP2, 4 GB | **GammaOS Next v1.1 Lite** (Android 14, no GApps), bootloader unlocked, Magisk 26.1/app 29.0; 4" IPS **640x480** (native); 116.5 GB eMMC | **USB ADB** `79783730379533`. Wi-Fi verified; customisations backed up (`/home/souhail/rg405v-backup/custom-2026-11-12/`). Unbricker downloaded/verified 2026-11-12. PS2: ARMSX2 2.9.3, stock Mali driver (no MaliSX2 on G52) |

Host: `/home/souhail/Andr36oid` workspace. Devices are on `192.168.x` networks
that change between sessions — re-scan if connect fails.

---

## Goals (clarified 2026-11-08)

- **RGB10 Max 2 (weakest, reference implementation):** two OS cards swapped in
  its single slot — one **andr36oid Android** (upgrade to the newest *feasible*
  Android), one **bleeding-edge Linux** (shared core, emulator-first, optimized).
- **RG353V:** same **shared Linux core** on TF1 (patched for RK3566) while the
  eMMC keeps Android; TF2 = ROMs. Later: automated image builder/SD flasher for
  the community.
- **RG405V (most powerful):** Android-only focus — **GammaOS Next (13/14)** plus
  the andr36oid layer (speed controls, USB modes, launcher, remote play).
- **Cross-cutting:** reuse rockchip/PMIC/input/perf/streaming/build techniques
  across devices; document with `seen`/`inferred`/`unknown` evidence tags.
  Full detail: `MASTER-PLAN.md`.

---

## Project 1 — RGB10 Max 2: andr36oid port  ✅ feature-complete (rebuild pending)

**Production state:** v31 DTB + v32 service, validated on hardware. The test SD
card later **died** (unstable reads; BOOT FAT corrupted) — hence the rebuild
kit. Console currently has no working card.

### Done (all hardware-verified)
- **Wi-Fi from battery every cold boot**: rk817 PMIC-side latch via raw i2c
  `0xB4=0x47` (`rk817tool`). Latch survives warm reboots, resets on cold off.
- **Charging + Wi-Fi simultaneously** (stock parity): stock topology — OTG phy
  port **disabled**, dwc2 phyless with `phys` kept (defer timing), `dc_det`
  intact. Verified `+869 mA` charging with `wlan0` up.
- **Boot black screen fixed** (v27): auto sleep/wake cycle after bootanim
  (SF/HWC never enables the CRTC; DPMS cycle fixes it). Screen comes up alone.
- **L3/R3 fix** (v29): stick pushes emit BTN_THUMBL/THUMBR (317/318).
- **Right-stick remap** (v30/v31): `amux-channel-mapping = <1 0 2 3>` +
  `invert-absrx` (no invert-absry) — mouse mode cursor and emulator stick
  correct (the board muxes right-X on ch0/ch1 differently than the R36S; the
  stock `abs_*_channel` props are inert in this kernel).
- **Mouse mode**: toggle = **Select+Start** (hold ~1 s), pointer = right stick;
  props `pointer_stick=right`, `invert_ry=false`, `pointer_invert_x=false`.
- **Performance (v28)**: swappiness 100, SD readahead 512, iostats off, GPU max
  600 MHz (unlocked from 520), UI animations 0.5, background janitor (am
  kill-all every 40 s + force-stop thorium/vlc), `gamemode` script
  (CPU floor 1.008 GHz). RAM available 369→442 MB.
- **Remote play (v32)**: Tailscale (CLI daemon, tailnet `the console`
  `100.x.x.x`, autostart + keep-alive in service) + Moonlight v12.1
  (preinstalled) + Sunshine on PC. Service v32 runnable on any card.
- **Docs**: `PORT-REPORT.md`, `device-work/kernel/VALIDATION.md` (v9→v32),
  `FIRMWARE-GUIDE.md`, `OS-RESEARCH.md`, repo **rgb10max2-internals**.
- **ROCKNIX RK3326 port analysis** (2026-11-08, offline): the board identifies
  as **ODROID-GO Super class** (`hwrev=v10-go3`, ADC 85); ROCKNIX's
  `RK3326-a` image auto-selects `rk3326-odroid-go3.dtb`, which already matches
  the panel (kd50t048a, 2 lanes), RK817 charger, sticks and d-pad/face pins.
  Extra buttons need a Max 2 DTS; Wi-Fi hub power is the main risk. Plan:
  `rgb10max2-internals/11-rocknix-rk3326-port.md`.

### Next actions (ordered)
1. **Android card — new SD**: flash `dist/andr36oid-rgb10max2-master.img`
   (md5 `618f948d7055af948c362ff593433924`) → extend userdata to fill the card
   → restore `dist/userdata-full.tar` (apps/data/wifi) → restore
   `dist/essentials.tgz` (tailscale auth into `/data/local/tmp/ts/state/`) →
   boot → verify: Wi-Fi + charging + mouse mode + tailscale (`100.x.x.x`)
   + Moonlight hosts.
2. **Linux card (new goal)**: flash **ROCKNIX RK3326-a** (`dist/ROCKNIX-RK3326-a.img.gz`,
   SHA-256 `4e96c257…02ce`) to an A2 card, then apply the validated key overlay
   (`rgb10max2-internals/dts/apply-rocknix-max2.sh /dev/sdX1`). The Max 2 is
   OGS-class; the OGS DTB boots it. Test panel/input/Wi-Fi/charging; remaining
   work = Wi-Fi hub power + stick axis check + upstream DTS/quirk. Full plan:
   `rgb10max2-internals/11-rocknix-rk3326-port.md`. Two cards, swapped.
3. Gameplay test of GPU 600 MHz + `gamemode` → keep or revert.
4. **Android upgrade research**: newest *feasible* Android (11 → 12/13 GSI on
   the RK3326 BSP); do not touch the stable card without a proven rollback.
5. Optional: kernel patch for honest battery icon while latched; deeper
   performance measurement.

### Known limits (by design)
- Cable ADB/USB device modes: phy port disabled for charging (documented trade-off).
- Battery icon may read “charging” while latched (self-sensing; % is honest).

### Artifacts (`/home/souhail/Andr36oid/dist/`)
- `andr36oid-rgb10max2-master.img` (4.7 GB, md5 618f948d…) — CLEAN rebuild from
  official base, verified (mtools).
- `andr36oid-rgb10max2-v26.img` — older working image (v26-era).
- `andr36oid-rgb10max2-clone.img` — clone of the DYING card (do not use).
- `userdata-full.tar` (1.5 GB) — full /data snapshot (apps+data+wifi).
- `essentials.tgz` (1.6 KB) — tailscale auth (`ts/state/tailscaled.state`).
- `andr36oid-20261024-1750-rk3326.img.xz` — official base release.
- `ROCKNIX-RK3326-a.img.gz` (+ raw `.img`) — shared Linux core, Max 2/OGS
  class; SHA-256 `4e96c2574e7856f9c35963cd8aba1c1ba40a87694b8676f42b8bb2e5efaa02ce`.
- `rgb10max2-internals/dts/rk3326-rgb10max2-keys-overlay.dts` (+ `.dtbo`,
  `apply-rocknix-max2.sh`) — validated key remap for ROCKNIX.
- Builders: `image-patcher/build-rgb10max2-image.sh` (mtools BOOT rebuild),
  `image-patcher/migrate-console-state.sh`.

---

## Project 2 — RG353V: GammaOS study + optimization  ✅ deployed

### Done
- Full study: hardware, GammaOS structure (Android 12 sargo GSI on RK3566 BSP,
  dynamic partitions, Magisk), drivers, **kernel+DTB decompiled** (`survey/boot.dts`),
  comparisons vs the RGB10 Max 2 pain list.
- **Wireless adb** root cause (adbd USB-only) + fix + **Magisk persistence**
  (`/data/adb/service.d/janitor.sh` sets `service.adb.tcp.port 5555`).
- **Optimization deployed**: `/data/local/tmp/gamemode` (CPU floor 816 MHz +
  DMC floor 780 MHz; GPU min not settable — devfreq ignores while suspended),
  `gamemode-off`, janitor (`am kill-all` every 60 s).
- PS2 on Android already works for the user (AetherSX2/ARMSX2 APK).
- Upgrade path studied: **GammaOSNext does NOT support the RG353 series**
  (deprecated GammaOS-RK3566 v1.5.1 is current); SDDiskTool recovery model +
  safest procedures documented.

### Next actions
1. **Linux core on TF1** (Project 4): flash ROCKNIX Generic, then port the
   andr36oid L3 layer (perf/janitor/Tailscale/Moonlight/input).
2. (Optional) deploy Moonlight + Tailscale on GammaOS for parity with the Max 2.
3. Android ceiling: GammaOS 12 is stable; a 13/14 GSI is an experiment only
   after a proven eMMC backup + rollback.

---

## Project 3 — RG353V: ArkOS side  ⏸ investigated

### Done
- Survey (Ubuntu 19.10, kernel 4.19.172, ark/ark SSH, governors, storage).
- **PS2-on-Linux investigation (complete record, `12-ps2-linux-investigation.md`)**:
  ARMSX2 Linux-arm64 AppImage fully starts after bundling glibc 2.39,
  libstdc++ 14, FreeType 2.13, libwayland 1.22 — but **ArkOS cannot display a
  Qt6 window** (weston 5 lacks `xdg_wm_base`; xwayland/weston die on VT
  signals; Xorg fbdev fails `mmap fbmem: Invalid argument`; sway can't get a
  VT from SSH). ES restored (`systemctl start emulationstation`).
- PS2 assets confirmed on the SD: `/roms2/ps2/*.iso` (GTA VCS, GTA SA, NFS UG,
  Crash TTR, SNK NeoGeo Collection, Twisted Metal) + BIOS
  `/roms2/ps2/bios/SCPH30004R.bin` (+ scph39001).

### Next actions
- Only via Project 4 (ROCKNIX). Keep ArkOS unchanged meanwhile.

---

## Project 4 — Modern Linux for RK3566/RG353V (ROCKNIX)  📚 documented (no action planned)

**Key finding (2026-11-08)**: ROCKNIX's RK3566 **Generic** image already provides
the modern stack the "Arch-R" idea was after — glibc **2.44**, Mesa **26.2.4**
(panfrost + panvk), kernel **7.2.11**, **sway**, EmulationStation — and ships
**ARMSX2 preinstalled**. Building a new Arch-R RK3566 port is therefore
**optional** (only for pacman/rolling packages), not needed for performance.

**Offline Stage 1 completed** (`14-rocknix-image-analysis.md`):
- Correct image identified: `Generic`, *not* `Specific` (RG353V is in the
  Generic list; Specific is X55/X35S/RG DS). Downloaded + SHA-256 verified
  (`b573c965…c775`); wrong image deleted.
- Boot chain captured: idbloader `RKNS` @ 32 KiB, SPL DT @ 0x36EC0
  (SD-first order), U-Boot 2026.01 @ 8 MiB, FAT @ 16 MiB with `FDTDIR`,
  KERNEL 7.2.11 (embedded LZO initramfs), SYSTEM squashfs, STORAGE ext4.
- U-Boot Anbernic board code: SARADC detection (RG353V = 695) + panel ID
  detection (0x3052 = v1 nv3051d, 0x3821 = v2). **This unit is v2** (GammaOS
  DTB active panel ID 0x3821).
- Userland verified: glibc 2.44, Mesa 26.2.4, sway kiosk, ES, ARMSX2
  (`/usr/share/armsx2-sa/armsx2-qt` + `start_armsx2.sh`), RG353V quirks
  (`/usr/lib/autostart/quirks/devices/Anbernic RG353V`).

### Boot model (corrected, verified behavior)
The RG353V has **two OS modes and two SD slots**:
- **TF1** = OS card → **boot priority**; a bootable TF1 card (Linux or Android)
  boots directly.
- **eMMC** = built-in OS (GammaOS Android) → boots only when TF1 has no bootable
  OS card.
- **TF2** = ROMs/media card only (never boots).

Therefore a ROCKNIX TF1 card is expected to boot directly **with Android
untouched on the eMMC**; removing the TF1 card boots Android again. The ROCKNIX
wiki's "wipe Android" note is an **unverified caveat** for some units, not this
device's normal behavior, and is not planned. No eMMC wipe / chainload is
needed.

### Stages
0. **Validate** (when resumed): flash `dist/ROCKNIX-RK3566-Generic.img` to a
   spare A2 card → put it in **TF1** → boot → verify panel/touch/audio/Wi-Fi/GL/
   ARMSX2. Keep ROMs on the TF2 card.
1. Capture boot chain — **done offline** (no further hardware capture needed for
   the normal TF1 path).
2. Arch rootfs hybrid — optional/unnecessary.
3. Full Arch-R RK3566 port — optional, only for pacman/rolling.

**Decision (2026-11-08): documentation-only for now — nothing to flash, no
device changes.** This remains as a reference for a future experiment.

Full plan: `13-archr-rk3566-plan.md` · analysis: `14-rocknix-image-analysis.md`.

---

## Project 5 — RG405V: newest Android + andr36oid layer  ✅ GammaOS Next v1.1 Lite running

**Device (verified live 2026-11-08 → 2026-11-11):** Unisoc T618, 4 GB,
**116.5 GB eMMC**, 4″ **480×640 portrait** panel (UI 640×480 landscape),
**128 GB microSD ROM library** (103 GB used). Running **GammaOS Next v1.1 Lite**
= Android **14 / LineageOS 21** (`lineage_arm64_bvN-userdebug
AP2A.240905.003`), model `TrebleDroid vanilla`, **no GApps**, **Magisk 29.0**,
SELinux Permissive, bootloader **unlocked** (`flash.locked=0`,
`verifiedbootstate=orange`). Stock was Android 12 V1.23. Full stock profile:
`rg405v-internals/02-recon-results.md`.

- **Access:** USB ADB serial `79783730379533` (wireless ADB available but the
  port changes after reboot). Fastboot: `fastboot devices`.
- **Target OS:** **GammaOS Next v1.1 (T618) — RG405V Lite, Android 14**
  (fresh install, wipes internal storage) + andr36oid layer.
- **Linux:** not planned (no mainline T618 support) — investigation only.
- **Recon highlights:** 77 A/B partitions, dynamic `super` 5.6 GB, userdata
  112.9 GB; schedutil 614 MHz–2.002 GHz, Mali-G52 384–850 MHz, DDR 1866 MHz;
  `retrogame_joypad` + `touch_joypad` + Goodix touch; SC2355 SDIO Wi-Fi (5 GHz);
  zram 2.14 GB; emulators preinstalled (AetherSX2, Dolphin, PPSSPP,
  DuckStation, RetroArch, Citra, …).
- **Bootloader (2026-11-11):** unlocked on Linux with `unisoc-unlock`
  (token + RSA signature → `flashing unlock_bootloader`). Traps: hard-coded 60 s
  confirmation window, timeout still applies the unlock, retry says
  `can not been unlocked repeatly`, OEM-unlock toggle not required, post-wipe
  USB debugging off / MTP `1782:4001`. Runbook:
  `rg405v-internals/07-bootloader-unlock-lock-unbrick.md`.
- **Wiped by the unlock:** Daijishō + 32 platforms, Droidify, Shizuku-Next,
  emulator settings and saves, and the 2026-11-08 performance tuning — all to be
  redone on GammaOS Next. MicroSD ROM library untouched.
- **Flash (2026-11-11, done):** archive 2,425,892,864 B, `7z t` → OK (86 files);
  `adb reboot fastboot` → fastbootd (`is-userspace: yes`); `FlashPartitions.sh`
  exit 0, **0 failures** (both slots + logical `system`/`vendor`; system sparse
  transfer 175 s, ~6 min total); `EraseUserData.sh` 59.9 s. First boot: ADB in
  40 s, `boot_completed` ~2 min. Details: `03-gammaos-next-plan.md` §6.
- **Post-flash validated:** `/data` 110 GB (1.1 GB used), `wm size` 640×480,
  no `com.google.android.gms`/Play Store, Magisk 29.0 present, GammaOS apps
  (`gammapad` running, shader control, analog calibrator, joystick LED).
- **Mods (2026-11-11, built + tested):** **mouse mode** (L1+R1+Select; right
  stick pointer, left scroll, A/B = left/right, configurable speed/deadzone) via
  `tools/mousemode`; **USB mode switcher**; **USB HID gamepad** (kernel
  `CONFIG_USB_CONFIGFS_F_HID=y`; needs `stop usb-hal-1-1` to avoid EBUSY;
  self-restore watchdog); **andr36oid Panel** settings APK
  (`org.andr36oid.panel`). Doc: `09-mods-and-tuning.md`.
- **Tuning applied:** `performance_mode=stock`, 0.5× animations, 5 packages
  disabled, 10 apps AOT-compiled, mouse + ADB-over-Wi-Fi in Magisk
  `service.d`.
- **microSD (SD16G) re-validated:** full-card `f3write` + `f3read` →
  **0 errors**, 47 MB/s write / 84 MB/s read; formatted exFAT `ROMS`, 5.75 GiB
  test set (neogeo/snes/nds/psx/psp/ps2/openbor + BIOS) copied and SHA-256
  verified. One transient 1-bit copy error, recopied OK.
- **Next steps:** insert card + confirm mount → Daijishō platform paths → run
  one title per system → andr36oid L3 layer.
- **Rollback:** GammaOS RG405V unbricker
  (`RG405V_UNBRICKER_SPD_Upgrade_Tool_R26.21.2801.7z`, 2.55 GB, Windows
  `UpgradeDownload.exe`) — **downloaded/verified 2026-11-12** (2,549,946,021 bytes; SHA-256 `9212eec4274da0bd811a776078b9636e56af01d62d4a7f97d00960e2796b3b71`).
  Until it is fetched and proven, the first partition write is one-way.
- **Stock-era installs (2026-11-08, lost in the wipe):** Daijishō 1.5.0
  (32 platforms), Droidify 0.7.8, Shizuku-Next 14.0.33; performance tuning
  (default home, 0.5× animations, Doze exemptions, AOT compile, Google debloat).
  Reversible commands kept in `rg405v-internals/06-optimization.md`.
- **Kernel/DT deep dive (2026-11-08):** kernel **5.4.161** BSP, `/proc/config.gz`
  readable, full running DTS recovered via sysfs, 152 modules / 282 loaded.
  Hardware: SC2730 PMIC, **AW32257 charger**, SC2730 FGU/Type-C/vibrator,
  generic MIPI **480×640** panel, **Goodix GT9xx** touch, `retrogame_joypad`
  (singleadc), **SC2355 SDIO** WiFi/BT/GNSS, **Mali-G52 Gondul** 384–850 MHz.
  Artifacts: `rg405v-internals/recon/20261108/`, doc `05-kernel-drivers-deep-dive.md`.
- **Status:** **recon complete; decision 2026-11-08: STAY STOCK for now** —
  no unlock, no flash, no device changes. GammaOS Next Lite plan remains ready;
  the user has a Windows PC/VM for the unbricker when the flash is eventually
  considered.

---

### 2026-11-12 — RG405V state

- **Wi-Fi:** Settings password dialog dismisses on Connect by design; the join
  completes in the background. Verified on `Tenda_ED9470` with IP + internet.
  Quick Settings path also works. `sprd-wlan` kernel log flood split into a
  separate capture (`tools/rg405v-log.sh`, 4 MiB logd buffers).
- **Display:** **640x480 is native** (4" IPS, official Anbernic spec). The
  `lcd_name=...960X544` string is a shared panel-driver name; `lcd_size=640x480`
  and the 480x640 DRM mode are correct. Do not change `wm size`.
- **Fan:** the RG405V has an **active `pwm-fan`** (`pwm1`, `pwm_en`,
  `singleadc-joypad/fan_power`). GammaOS defaults to `fan_mode=auto` with
  `fan_mode_auto=off` — i.e. **the fan is off even in games**. Enable `cool`
  (pwm 204) or `max` (255) before long sessions; see `09-mods-and-tuning.md` §15.
- **Linux:** board is **`sprd,ums512` / `ums512-1h10`**, the same board a
  working mainline 7.1 port targets (`beebono/rg-rotate-linux`). A Linux port is
  feasible (SD-card boot, no eMMC flash); mainline gives Panfrost GLES, Vulkan
  only via experimental PanVK or vendor kbase + MaliSX2 0.5.0 Linux. See
  `11-linux-port-feasibility.md`.
- **Packages:** correct `RG405V_GammaOSNext_Lite_v1.1` (5 parts, 2.42 GB) is
  already local and was the one flashed; no re-download needed. The RG405V unbricker is
  downloaded/verified (2,549,946,021 bytes, SHA-256 `9212eec4…`, `7z t` OK).
- **GPU/PS2:** **MaliSX2 0.4.1 works on the G52** via a patched ARMSX2
  Nightly 20261111 (force `setMaliSX2Offered(true)`) + **Vulkan** renderer.
  Confirmed: CvS2 boots to title/VS ranking; emulog shows
  `driver is malisx2` and `GS: Classic renderer active (renderer=Vulkan)`.
  **Renderer must be Vulkan**; Auto picks OpenGL on G52 and never uses the
  driver. Patch/build scripts: `tools/patches/armsx2-malisx2-g52/`.
  Files: patched nightly SHA-256 `76924c41…`; MaliSX2 0.4.1 SHA-256
  `feb44fcb…` (SD card `Drivers/`, backup `drivers/`). G52 experimental;
  fallback = System Vulkan driver. Other emulators/guide:
  `10-emulator-gpu-drivers.md`.
- **Recovery:** the **GammaOS Next v1.1 Lite reflash** is the tested soft-brick
  path (fastbootd; writes Android partitions only). The **official unbricker**
 (2.55 GB, SHA-256 `9212eec4…`, `7z t` OK) is the hard-brick/stock gate. See
  `RECOVERY.md`.
- **Customisation backup:** `/home/souhail/rg405v-backup/custom-2026-11-12/`
  (service.d, mousemode/hidpad/dpadkeys/usbmode/perfmode scripts, Panel APK,
  Daijishō appdata, settings dumps, drivers/patched APK/MaliSX2, `MANIFEST.sha256`,
  restore README).

## Repositories & upstream

| Repo | State |
|---|---|
| `picaso1-cloud/rgb10max2-internals` | RGB10 Max 2 knowledge base (10 docs + artifacts) |
| `picaso1-cloud/rg353v-internals` | RG353V knowledge base (15 docs + survey incl. ROCKNIX teardown) |
| `picaso1-cloud/rg405v-internals` | RG405V knowledge base (recon results + GammaOS Next plan + shared docs) |
| `andr36oid/andr36oid_sdflasher` PR **#2** (`picaso1-cloud:rgb10max2-port`) | open, mergeable, head **`649dee6`** — docs + DTS + service + builder |
| Shared docs (mirrored) | `MASTER-PLAN.md`, `SHARED-KNOWLEDGE.md`, `PROJECT-STATUS.md`, `REFERENCES.md`, `docs/DECISIONS.md`, `docs/RE-METHOD.md` |
| Local workspace | `/home/souhail/Andr36oid` — PORT-REPORT, VALIDATION, device-work, image-patcher, dist |

GitHub token: fine-grained, `picaso1-cloud` (push via explicit URL form;
never stored in files). PRs can't be created cross-repo with this token (user
opened #2 manually).

---

## Decisions — resolved and open

**Resolved (user, 2026-11-08):**
- ✅ **Linux core = ROCKNIX** (ADR-001).
- ✅ **RGB10 Max 2 = two cards swapped** in the single slot (ADR-004).
- ✅ **Android = stable first, experiments on separate media** (ADR-005).
- ✅ **RG405V = stock Android 12, not rooted**, ADB available (ADR-002).
- ✅ **RG405V = Android-first**; Linux investigation-only (ADR-006).

**Open:**
1. **RGB10 Max 2 card purchase:** size/class → flash master + migrate state.
2. **RG405V — stay stock (user decision 2026-11-08).** Revisit later if a newer
   Android is wanted; the GammaOS Next Lite plan + Windows unbricker path are
   ready. No backup/flash performed.
3. **Community release timing:** after Phase 2 or Phase 3? (ADR-007)
4. **Max 2 Linux acceptance:** which emulator/streaming set and numbers define
   "done".
5. **Priority order:** RGB10 rebuild → shared Linux core (ROCKNIX Max 2 port +
   RG353V TF1) → RG405V backup/unlock/GammaOS Next → community builder/flasher.

---

## Latest session update (2026-11-12 — PS3 staged-optimization experiments)

Full record: `10-emulator-gpu-drivers.md` §5 ("staged optimization experiment
log"). Raw evidence: `rg405v-backup/custom-2026-11-12/ps3-screenshots/` and
`ps3-logs/` (ARMSX3.log, session.log, prefs backup).

- **PS2 clarified:** only the patched ARMSX2 **nightly** has MaliSX2 installed
  (stable `com.armsx2` has an empty `drivers/`); `auto` renderer picks OpenGL on
  G52 — **Vulkan must be set per game** (only CvS2 has the override; GTA SA ran
  OpenGL). Committed `ecb7e9e`.
- **PS3 run ladder executed** (6 runs, stock → staged OS tuning → ARMSX3 prefs):
  1. Boot wall **cleared** — PPU cache cuts 33-min first boot to minutes.
  2. XMB wall **cleared** — renders/animates under direct game boot.
  3. OS memory wall **moved** — zram 4.5 GB zstd + lmkd patience
     (`swap_free_low 0`, PSI 150, thrash 300) + `watermark_scale_factor 150`
     let the app survive bursts to title/menus (20–50 fps) instead of being
     LMK-killed; the emulator now returns to XMB after a burst.
  4. New wall exposed — **world-gen burst ~2.9 GB host RSS** → kernel
     `global_oom` (runs 5–6, deterministic). VRAM cap 2048→1024 did NOT shrink
     it (burst is guest RAM + LLVM caches, not graphics heaps). Title screen
     renders, but world generation never completes on 4 GB.
- **Constraint confirmed by user:** PS3 Minecraft has no world-size option
  (legacy PS3 worlds are fixed smallest) — the burst is the game's minimum.
- **Run 7 config staged, not yet run:** `ps3MaxSpursThreads 4`,
  `ps3PreferredSpuThreads 4`, VRAM 1024. Prefs backup:
  `/data/local/tmp/ARMSX2-r405v.xml.bak`.
- **HDDs repaired in Linux** (see root `COPY-STATUS.md`): Transcend NTFS dirty
  flag cleared + verified by clean rw mount (Windows chkdsk now optional);
  LaCie exFAT already clean. Both SMART PASSED. Earlier simultaneous USB drop
  = cable/port suspicion, not filesystems.
- Kernel is **5.4.161 — no MGLRU**; noted as a PS3 resume trigger alongside
  upstream ARMSX3 memory work (world-gen peak must fall below ~2.3 GB).

## Latest session update (2026-11-08, post-checkpoint)

- **Goals clarified across all three devices** (RGB10 Max 2 / RG353V / RG405V):
  Android + Linux strategy, shared core, cross-device reuse. Written as
  `MASTER-PLAN.md`, `SHARED-KNOWLEDGE.md`, `docs/DECISIONS.md`,
  `docs/RE-METHOD.md`, and a new `rg405v-internals/` knowledge base.
- Read `PROJECT-STATUS.md`, resumed Project 4.
- Discovered the downloaded ROCKNIX image was the **wrong variant** (`Specific`);
  downloaded the correct **Generic** image, verified SHA-256, deleted the wrong one.
- Completed the offline ROCKNIX teardown (`14-rocknix-image-analysis.md`):
  boot chain, SPL DT (SD-first), U-Boot board/panel detection, glibc/Mesa/kernel,
  ARMSX2 preinstall, RG353V quirks.
- Documented the boot model correctly: **TF1 = OS card (boot priority), eMMC =
  fallback Android, TF2 = ROMs only**; no eMMC wipe needed for a TF1 ROCKNIX
  experiment. (Corrected an earlier overstatement based on an unverified wiki
  caveat.)
- Corrected the panel claim: unit is **v2** (ID 0x3821); mainline/u-boot/kernel
  support both v1 (0x3052) and v2.
- No hardware was touched; all devices remain offline/not surveyed.
- **RG353V hardware remains deferred** (documentation-only for now); the new
  master plan defines what to do when it resumes.
- **Decisions confirmed (user):** Linux core = **ROCKNIX**; Max 2 = **two cards
  swapped**; Android = **stable first, experiments separate**; RG405V =
  **stock Android 12, not rooted**.
- **ROCKNIX RK3326-a analysed offline** (SHA-256 `4e96c257…02ce`): kernel 7.1.2,
  glibc 2.44, Mesa 26.2.4, no ARMSX2; `boot.scr` maps the Max 2's ADC 85 to
  `rk3326-odroid-go3.dtb`; the go3 DTB already has every Max 2 button pin, only
  the key codes differ. **Validated a DT overlay** that remaps all keys
  (`rgb10max2-internals/dts/`, `apply-rocknix-max2.sh`). Wi-Fi driver + firmware
  present; hub power and stick axes remain hardware tests.
- **Added `REFERENCES.md`** (curated sources) — includes the user-provided
  [`Zaruber/ohmyanbernic`](https://github.com/Zaruber/ohmyanbernic) Termux
  no-root dashboard (useful for unrooted RG405V recon/telemetry).
- **RG405V recon completed live** (wireless ADB, read-only): stock **Android 12
  V1.23**, T618, kernel 5.4.161, 116.5 GB eMMC / 77 A/B partitions, 4″
  480×640 portrait panel (UI 640×480), full gamepad + Goodix touch, SC2355
  5 GHz Wi-Fi, zram 2.14 GB, 38 Google packages, bootloader locked / no usable
  root, SELinux Permissive. ROM library (103 GB) is on the 128 GB microSD.
  Data: `rg405v-internals/02-recon-results.md`.
- **GammaOS Next plan written** (`rg405v-internals/03-gammaos-next-plan.md`):
  Android 14 Lite, fresh install, unlock via `unisoc-unlock`/subut-rehost,
  fastbootd flash, mandatory data erase, RG405V unbricker as rollback gate (downloaded/verified 2026-11-12, SHA-256 `9212eec4274da0bd…`).
  **Nothing flashed.**
- **User decision: RG405V stays stock for now** — no unlock, no backup, no
  device changes. Plan + Windows unbricker path recorded for later.
- **RG405V user-space setup (no root):** installed **Daijishō 1.5.0** (32
  platforms imported), **Droidify 0.7.8** (F-Droid client), **Shizuku-Next
  14.0.33** (running, UID 2000/shell). Prepared official APKs for Cromite,
  Fennec, PPSSPP 1.20.4, RetroArch 1.22.2, Flycast 2.7, Azahar 2126.2.
  Chrome left untouched (no Google account; Play/Aurora needed).
- **Deep kernel/DT probe:** pulled `/proc/config.gz`, reconstructed the full
  running DTS from `/sys/firmware/devicetree/base`, captured `dmesg`, lsmod,
  module params, firmware and sysfs power/thermal/display/input. Documented
  SC2730 PMIC, AW32257 charger, SC2730 FGU/Type-C, Goodix GT9xx, SC2355 WiFi,
  Mali-G52. Shizuku = shell UID, no extra privilege over ADB.
- **Clean boot log captured (USB ADB):** with Wi-Fi/BT off, `dmesg` was pulled at
  **uptime 7.65 s** from `[0.000000]` — **9,686 lines**. Full probe timeline:
  SC2730 @0.47 s, mmc/eMMC/SD @0.8–0.96 s, Goodix GT9xx @0.91 s, joypad deferred
  (`-517`), Mali-Gondul @3.46 s, charger-manager/AW32257/FGU/Type-C @3.68–3.76 s,
  SC2355 WiFi @3.94 s, DSI `480x640@60` @6.2 s. Artifacts:
  `recon/20261108/dmesg-clean-boot.txt`, `boot-probes-key.txt`; analysis in
  `05-kernel-drivers-deep-dive.md` §8.
- **Shizuku-Next stops on reboot**; restart via the app's pairing flow when
  needed (it was running before the reboot).
- **Performance tuning applied (no root):** Daijishō set as default home,
  animations 0.5×, Doze exemptions for Daijishō + 16 emulator/tool packages,
  AOT compile (`cmd package compile -m speed -f`) for 17 apps (all Success),
  safe debloat of 6 Google packages. Reversible; details in
  `rg405v-internals/06-optimization.md`.
- **Next:** Daijishō ROM paths + default browser, install FOSS apps from
  Droidify, update emulators; Max 2 waits for an A2 card.

---

## Quick reference

```sh
# RGB10 Max 2
adb connect <ip>:5555
adb shell 'cat > /data/local/tmp/cmd.in << "EOF"\n{ ... } > /data/local/tmp/cmd.out 2>&1\nchmod 666 /data/local/tmp/cmd.out\nEOF'
# tailscale (on device)
TS=/data/local/tmp/ts/tailscale; SK=--socket=/data/local/tmp/ts/tailscaled.sock
$TS $SK status ; $TS $SK ip -4

# RG353V GammaOS
adb -s <serial|ip:5555> shell ; su -c '/data/local/tmp/gamemode'
# RG353V ArkOS
sshpass -p ark ssh ark@<ip>   # sudo with same password
systemctl {stop,start} emulationstation
```

## Session history highlights (for context)

- RGB10 Max 2: v9→v32 iterations; the four big discoveries: rk817 latch,
  stock-topology charging (phy port), CRTC handoff black screen, right-stick
  mux remap. Test card died → clean rebuild kit + mtools BOOT pipeline.
- RG353V: GammaOS = GSI+vendor; wireless adb persistence; gamemode/janitor;
  ARMSX2-on-ArkOS blocked by display stack (full record); ROCKNIX identified as
  the modern path; Arch-R port plan written.

### 2026-11-12 — Linux / GPU track PARKED

- **Decision:** Android remains the daily driver; **no Linux port, U-Boot
  multiboot or TWRP work** until upstream compatibility improves. No
  eMMC/U-Boot/SPL writes were made. See ADR-011.
- **Why:** PanVK on G52 is Vulkan 1.3 **experimental** (non-conformant, gated);
  MaliSX2 Linux needs **kbase** and is **ARMSX2-only** (not a general ICD);
  Mesa kmsro ↔ **sprd-drm** is unproven; dual-boot adds custom U-Boot/SPL risk.
- **What is proven/shared:** board is `ums512-1h10`; `rg-rotate` mainline 7.1
  runs the same board (panel/USB/Wi-Fi/BT); Panfrost GLES 3.1 is conformant on
  G52; Arch-R is a viable userland; U-Boot bootmenu is the only sane multiboot
  (kexec is disabled).
- **Resume triggers + reference review:** `15-linux-gpu-parking-and-references.md`
  (includes ARM vulkan-sdk, libGPULayers, fxlin/mali, the 2022 PanVK article,
  and the RKNN/G52 OpenCL note).
- **Fan:** active `pwm-fan`; GammaOS default `auto` resolves to **off**.
  `persist.gammaos.fan_mode cool|max` for sustained sessions.

### 2026-11-12 — AI optimization blueprint reviewed (on-device bench)

- **Blueprint:** a boot-resident Cactus Needle 3 that watches the device and
  executes root tuning scripts. Reviewed and **reframed**: the telemetry +
  shadow-mode idea is good; the "autonomous brain" part is not justified here.
- **Measured on the device** (engine 4.1.0, 20-layer weights, 5 tools,
  `--depth 20 --threads 2`, `stock`): **2.0–2.4 s** per call, **~76 MB** peak
  RAM, ~110 tok/s decode, **8/10** curated prompts correct. At `--depth 8`:
  1/10 correct (disqualified). 4 threads is slower than 2.
- **Confidence is not a gate:** correct calls scored **0.38–0.88**; at 0.85 only
  1/10 would execute. Dangerous case: "battery saver for the train" →
  `profile=max` (auto-suppressed by the engine).
- **Also verified:** `use_freezer=true` already; `cmd game` exposes only
  `standard/custom` for ARMSX2/PPSSPP/Flycast (no performance mode); zram has
  lz4 active and zstd available.
- **Decision:** deterministic session table first; AI offline on the logs;
  on-device model only as an on-demand, 5-tool, assist-only router after it
  beats the rules on replay. ADR-012. No system changes, no boot install.
- **Artifacts:** `17-ai-optimization-blueprint-review.md`,
  `tools/cactus-bench/` (tools.json, prompts, bench, raw runs, checksums).
  Test binaries live in `/data/local/tmp/` and can be removed with `rm`.

### 2026-11-28 — RG405V Linux: kernel identified, port scoped

- **Decision:** the T618 Linux base is **`beebono/linux-mainline-sprd`,
  branch `rg-rotate`** (Linux 7.1-rc1 + out-of-tree Unisoc handheld drivers),
  not upstream mainline and not ROCKNIX's kernel. ROCKNIX has **no Unisoc
  target** (device list is Rockchip/Qualcomm only).
- **Why:** that tree already has the whole board working on `ums512_1h10` —
  panel/DSI, Panfrost G52, GT911 touch, gpio-keys, SC2355 Wi-Fi + BT, AGDSP
  audio, USB dual-role, suspend, charger/FGU/RTC/rumble. The RG405V needs a
  **new board DTS**, not driver work.
- **Deltas found in our own stock DT:** panel init sequence (480×640, the one
  real unknown), `singleadc-joypad` sticks + fan gate (ap_gpio 139),
  `pwm-fan` on pwm0, external PA on **ap_gpio 9**. Charger AW32257 (i2c4 0x6a),
  GT911 and SC2355 are identical to rg-rotate.
- **Boot plan:** mainline kernel in the unused **slot B** (`boot_b` /
  `vendor_boot_b`), switch with `fastboot --set-active`. No U-Boot/SPL work;
  GarlicOS recovery chain (doc 19) demoted to fallback.
- **Docs:** new `20-unisoc-mainline-kernel.md`; pointers added in 11, 19,
  README and `docs/ARCHIVE.md`.
- **Next:** phase 0 — build the stock `ums512-1h10` kernel/DTB and boot it on
  the unit via slot B (expect USB console, wrong panel, no sticks).
- **Phase 0 gate passed (2026-11-28):** fastbootd (userspace) on `ums512_1h10`,
  2 slots, current `_a`; `--set-active=b` → `a` both OK and the BCB changed
  (6 bytes at `misc`+2048), slot B bootable and never booted. Boot-slot dumps +
  restore scripts in `~/Andr36oid/rg405v-backup/boot-slots-2026-11-28/`
  (slot A is Magisk-patched; slot B == GammaOS package byte-for-byte).
  GPT: `boot_a/b`=p42/p43, `vendor_boot_a/b`=p44/p45, `super`=p52,
  `vbmeta_a/b`=p54/p55, `userdata`=p74, 74 partitions.
- **SD boot chain found (2026-11-28):** `thwonp/base618` (on crackerjacques/Armbian
  and beebono) ships an open SPL + SD U-Boot that boot Linux from the card and
  still boot stock Android with no card — one 4 MiB `boot0` write, `boot1`
  untouched as the BootROM fallback. Kernel base moves to
  `thwonp/linux-mainline-sprd` 7.2.9 (Armbian patches, deep sleep 3.3 mA).
  Both SPL slots dumped (identical, `dc56ff3b…`) into the boot-slots backup.
  This makes eMMC repartitioning **optional**, not required. Docs: `21-sd-boot-chain.md`.
- **SD chain started (2026-11-29):** open SPL (`spl-cm4`, DHTB) flashed to eMMC
  `boot0` and verified; `boot1` left stock as the BootROM fallback. Both dumped.
  Samsung 256 GB card written with base618 v0.4 and a new `rg405v-phase0`
  extlinux entry (our 1h10 kernel + USB-console initramfs + DTB). Slot B was
  dropped as the test path: the stock U-Boot has no A/B retry, while the SD
  chain self-heals (boot1, or no card → Android). Boot test pending.
- **Linux boots on the RG405V (2026-11-29):** mainline 7.2.9 from SD via the
  open SPL, USB CDC-ACM console, 4 GiB RAM, Panfrost render node, eMMC as
  mmcblk3, SD mmcblk0. Embedded initramfs required (external initrd is not
  passed by this U-Boot); uImage at 0x80080000. Panel still open: the 480x640
  mode hangs the DSI/DPU before init even without the panel driver; GammaOS's
  dtbo confirms the panel data we extracted. Cards/scripts in
  `~/Andr36oid/rg405v-kernel/`.

> **2026-11-29 (later) — RG405V userspace moved to Arch Linux ARM.** p3 now
> holds **Arch Linux ARM** (aarch64) instead of Armbian; the boot chain, kernel,
> DTB and initramfs are unchanged. Working: panel/DRM+panfrost, touch, 16
> buttons, both analogue sticks, USB console, Wi-Fi (**WPA2 only** — the driver
> cannot do WPA3/SAE), pacman, RetroArch + mesa installed. A full `pacman -Syu`
> (421 packages, served from a locally seeded cache) is the resume point.
> Start here: [`HANDOFF-ARCH-2026-11-29.md`](HANDOFF-ARCH-2026-11-29.md).

---

### 2026-11-30 — RG405V Linux: full handheld stack running (ArchR launcher)

**Kernel + userspace end-to-end is working on the device.** The consolidated
kernel-port knowledge (every block, every trap) is in
[`24-rg405v-kernel-experience.md`](24-rg405v-kernel-experience.md).

- **Frontend:** the **ArchR launcher** (`archr-linux/archr-launcher`, Rust +
  SDL2) is ported and running under **sway** at boot — `archr-sway.service`
  (enabled, `Restart=always`), games spawn through `/usr/bin/runemu.sh` into
  RetroArch as a Wayland client (the compositor keeps the DRM master).
  GarlicUI is retired (service disabled; the exit-and-loop `garlicui-run`
  design is kept in the handoff as the KMSDRM alternative).
- **Games verified:** Game Boy `dmg-acid2.gb` (sameboy) end-to-end from the
  launcher; cores installed: sameboy, snes9x, pcsx_rearmed, mupen64plus_next.
- **Buttons:** trainer-verified OEM codes, uinput bridge emits label-correct
  slots; sdl2-compat/SDL3 auto-maps the pad (`A=b1 B=b2 X=b4 Y=b5`) and
  **ignores** `SDL_GAMECONTROLLERCONFIG` — the bridge X/Y emission matches the
  auto-map, RA profile uses `x=4 y=5`.
- **Volume:** HPL/HPR gain (0..15, inverted) via `rg405v-volume`; `pactl` shim
  feeds the launcher's slider; volume keys moved to their **own gpio-keys node**
  because logind grabs any `power-switch` device (KEY_POWER) exclusively.
- **Boot robustness:** session unit creates the `/storage` config layout and
  seeds `system.cfg`; Wi-Fi is systemd-networkd and comes up unattended;
  `RebootWatchdogUSec=20s` replaces systemd's 10-min default for the missing
  restart handler.
- **Open:** cooling fan (parked — trips hang the board; root-level `pwm-fan`
  without maps, then manual `pwm1` test), reboot round-trip verification,
  SNES/PSX/N64 library entries, display/UX polish (`libmali` dropdown is inert).
