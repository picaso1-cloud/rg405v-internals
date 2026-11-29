# 20 — Unisoc T618 Linux kernel: which tree, what it supports, RG405V deltas

**Created:** 2026-11-28 · **Status:** research complete, port not started
**Evidence:** upstream source ([seen]) + our own stock DT dump
(`recon/20261108/rg405v-running.dts`) [seen].

## Verdict

The kernel we need already exists and is public:

> **`github.com/thwonp/linux-mainline-sprd`, branch `armbian-729`** —
> mainline **7.2.9** + Armbian's `sprd-ums512-7.2` patches + the deep-sleep and
> handheld fixes from `thwonp/base618` (3.3 mA asleep vs ~36 mA upstream).
> Board DTS: `ums512-1h10.dts`, device DTS: `ums512-rg-rotate.dts`.

Lineage: **beebono** (`linux-mainline-sprd@rg-rotate`, 7.1) did the first
bring-up → **crackerjacques** forward-ported to 7.2.9 and added the open SPL /
Armbian board → **base618** added deep sleep, firmware extraction and card
tooling. Use the newest fork; `rg-rotate` remains a readable reference.

It is the **only public T618 handheld tree with real hardware bring-up** (live
panel, Panfrost GPU, Wi-Fi/BT, audio, touch, suspend, charging, deep sleep).
Do not start from upstream mainline and do not start from ROCKNIX's kernel.

The matching **boot chain** is separate and already solved: an open SPL + SD
U-Boot give card-in/card-out dual boot with one 4 MiB eMMC write. See
[`21-sd-boot-chain.md`](21-sd-boot-chain.md).

| Candidate | Why not the base |
|---|---|
| Upstream mainline | Has the SoC (clocks, DRM KMS, SDHCI, SC2730, i2c, UART), **not** the handheld hardware |
| ROCKNIX kernel | **No Unisoc target at all** — device list is `RK3326…RK3588`, `S922X`, `H700`, Qualcomm `SM…` |
| Vendor 5.4 (`marohinmark/kernel_ums512_5.4`) | Everything works but no mainline DRM/Panfrost; kept as reference + chroot fallback (doc 19) |
| `beebono/linux-mainline-sprd@rg-rotate` (7.1) | The fork base618/thwonp build on; superseded by 7.2.9 but still a clean reference |
| `encipherdev/linux-7.1-ums512` (Galaxy Tab A8) | Alternative display approach (native DPU KMS instead of sprd DSI panel); useful fallback reference |
| `archanaberry/advan-vxtux` (T618 tablet) | Device-first tablet kernel; donor for pinctrl/DTS, no handheld parts |

The same repo's own remaining TODO is *"Full OS of some kind. (Probably
ROCKNIX)"* — we are aiming at the same target from the other end: ROCKNIX
**userspace**, T618 **kernel**.

## What is proven on this exact board (`ums512_1h10`)

From `DEVICE-BRINGUP.md` — all `[seen]` on an RG Rotate (same SoC, same board
name, different panel/sticks):

| Block | State | Notes |
|---|---|---|
| CPU / cpufreq / thermal | ✅ | register-level `sprd,sharkl5pro-cpudvfs` ported; `policy0` A55 614 M–1.82 G, `policy6` A75 1.23–2.002 G, throttling wired |
| GPU | ✅ | Mali-G52 MP2 under **Panfrost**, 5 OPPs 384–850 MHz, 3 IRQs; shader submit needs userspace Mesa (untested) |
| Display / DSI | ✅ | `rocknix,generic-dsi` + `panel_description`; cold init, no U-Boot handoff |
| Touch | ✅ | mainline `goodix` as **GT911** on i2c3 `0x14` |
| Buttons | ✅ | `gpio-keys` with `BTN_*` gamepad codes; func4 muxing on alt-func pads |
| Wi-Fi | ✅ | **from-scratch mainline SC2355 SDIO driver** (`drivers/net/wireless/unisoc/`), ~25/176 Mbit up/down, 0 retransmits |
| Bluetooth | ✅ | new `btsprd_hci` over the same SDIO bus; scan + pairing verified |
| Audio | ✅ | full AGDSP/VBC path; speaker via codec HP + external PA |
| USB | ✅ | Type-C dual-role OTG auto-switch (device = CDC-ACM console) |
| Charger / FGU / RTC / rumble / LEDs | ✅ | `bq2415x` + SC2730 FGU, RTC, sc27xx vibra, PMIC LEDs |
| Suspend | ✅ | deep `mem` suspend, 5+ min, all five blockers fixed |
| Boot | ⚠️ | their U-Boot fork does `extlinux` on SD + trampolines to stock U-Boot for Android; **on the RG405V we do not need it** (see Boot strategy) |

## RG405V deltas (read from our stock DT)

Everything below is a DTS/board change, not a driver from scratch:

1. **Panel.** Stock uses `sprd,generic-mipi-panel`, 480×640 (`0x1e0`×`0x280`),
   reset `ap_gpio 50`, backlight via PMIC. rg-rotate uses the same reset line
   and the same `rocknix,generic-dsi` concept — only the `panel_description`
   is different. **Solved 2026-11-28:** the init sequence was never missing, it
   sits in our own DT dump under
   `/lcds/lcd_d53e6ea8966_mipi_2lane_960X544` (`sprd,initial-command`,
   58 commands, 4-byte `dsi_cmd_desc` records). `tools/gen-panel-desc.py`
   converts it to `rocknix,generic-dsi` lines →
   [`tools/rg405v-panel-description.txt`](tools/rg405v-panel-description.txt)
   (480×640, 2 lanes, 25.6 MHz pixel clock, 368 Mb/s lane rate, delays
   5/50/120/100/50). Nothing left to guess before the DTS.
2. **Analog sticks.** The RG Rotate is stickless (`gpio-keys` only). The RG405V
   has **`singleadc-joypad`**: `amux-count=4`, `io-channels = <&saradc 2>`,
   tuning `0x190`, `amux-a/b` `ap_gpio 36/37`, adc power `ctls 19/21/22/24`,
   en `15`, `16`, plus `fan-power-en-gpios = ap_gpio 139`. That driver is
   **not mainline** — it lives in the ROCKNIX/JELOS/Knulli trees. Port it (best)
   or model the sticks with mainline `adc-joystick` + `gpio-keys`.
3. **Fan.** `pwm-fan`, `pwms = <&pwm 0 40000>`, power gate from the joypad's
   `fan-power-en-gpios` (ap_gpio 139). Model the gate as a `regulator-fixed`
   and give `pwm-fan` a `fan-supply`.
4. **Audio.** `sprdphone-sc2730`, battery 5000 mAh, `sprd,spk-route-hp`,
   `hp-use-inter-pa`, **external PA on `ap_gpio 9`** (`sprd,spk-ext-pa-gpio`).
   No I2C amp (unlike the RG Rotate's AW87391 on i2c `0x58`) — simpler: a
   GPIO-gated PA off the codec HP path.
5. **Pinctrl / GPIO map.** Pad↔line map and func4 muxing come from the stock
   DT we already dumped; copy the relevant `&pinctrl` groups, don't re-derive.

Same as rg-rotate with no change needed: PMIC SC2730, charger **AW32257** on
i2c4 `0x6a`, GT911 touch, SC2355 WCN, G52 MP2, eMMC + one SD slot.

## Boot strategy (no bootloader port)

Use the **unused A/B slot**, not U-Boot:

```
Android running:  slot _a  (GammaOS Next)
Linux:            boot_b + vendor_boot_b  → mainline kernel + DTB + initramfs
switch:           fastboot --set-active=a|b   (BCB in `misc`)
                  or from Linux: write the BCB / from rooted Android: bootctl
```

- Reversible: `fastboot flash boot_b` from the GammaOS package + `--set-active=a`.
- No `uboot_a`, no SPL, no custom U-Boot, Android untouched.
- `vendor_boot_b` carries the DTB (mkbootimg v4 `--dtb`), same as rg-rotate.
- Fallback if slot switching is unsupported on this SKU: the GarlicOS
  recovery-ramdisk chain (doc 19), which needs only `vendor_boot` + `vbmeta`.

**End state is not slot B.** Once the kernel/DTB work, the open SPL + SD U-Boot
from [`21-sd-boot-chain.md`](21-sd-boot-chain.md) give card-in/card-out dual boot
(Linux on the card, Android on eMMC untouched) with one 4 MiB `boot0` write.
Slot B is the **zero-write test**: it proves the kernel without touching the
boot chain at all.

### Validated on the unit (2026-11-28) [seen]

- `fastboot getvar is-userspace` = **yes** (fastbootd), `product` =
  `ums512_1h10`, `slot-count` = **2**, current slot `a`.
- `fastboot --set-active=b` → `--set-active=a` both `OKAY`; `misc` changed by
  exactly 6 bytes at offset 2048 (A/B slot metadata + checksum) → the switch
  is real, not a stub.
- `bootctl is-slot-bootable 1` = **true**; slot B was never booted
  (`is-slot-marked-successful 1` = false), which is expected.
- Slot A is **Magisk-patched**, so `boot_a`/`vendor_boot_a` do *not* match the
  GammaOS package; slot B does, byte-for-byte.
- **No A/B retry in the stock U-Boot**: `uboot_a/b` have `slot_suffix` but no
  `tries_remaining`/`bootonce`/`unbootable` logic (dumped 2026-11-29). A failed
  slot-B boot does *not* fall back to Android, so the slot switch is gated on a
  verified download-mode/fastboot key combo.
- Backups + restore scripts:
  `~/Andr36oid/rg405v-backup/boot-slots-2026-11-28/` (`boot_a`, `vendor_boot_a`,
  `vbmeta_a`, `boot_b`, `vendor_boot_b`, `vbmeta_b`, `init_boot_b`, `dtb_b`,
  `dtbo_b`, `misc`, SHA-256 manifest, `restore-slot-{a,b}.sh`).
- GPT: `misc`=p3, `boot_a/b`=p42/p43, `vendor_boot_a/b`=p44/p45,
  `init_boot_a/b`=p46/p47, `dtb_a/b`=p48/p49, `super`=p52, `vbmeta_a/b`=p54/p55,
  `userdata`=p74; **74** partitions (not 77 — that was the stock table).


## Phases

| # | Action | Gate |
|---|---|---|
| 0 | Clone `thwonp/linux-mainline-sprd@armbian-729`, build `ums512-1h10` kernel+DTB, boot **as-is** on the RG405V via slot B with the rootfs on SD | USB CDC-ACM console appears |
| 1 | New `ums512-rg405v.dts` from `ums512-rg-rotate.dts`: panel, GT911, `gpio-keys`, pinctrl | panel lights, touch works |
| 2 | Port `singleadc-joypad` (sticks + fan gate) | all buttons/sticks in `evtest` |
| 3 | `pwm-fan` + thermal curve; audio PA on gpio 9 | fan spins, speaker plays |
| 4 | Wi-Fi/BT bring-up (same driver, check antenna/calibration) | associate + pair |
| 5 | ROCKNIX/Armbian userspace (ES, RetroArch, InputPlumber), ROMs on SD exFAT | daily-driver shell |
| 6 | Optional: flash the open SPL, card-in/card-out boot (doc 21) | Android boots with no card |
| 7 | Optional: move rootfs to eMMC (GPT) — unnecessary once the SD chain works | — |

## Risks

- ~~Panel init sequence~~ — **resolved**: extracted from the stock DT and
  converted (`tools/gen-panel-desc.py`). Remaining panel risk is only whether
  the generic-dsi driver's cold-init path behaves the same as rg-rotate's.
- The kernel is a **fork with out-of-tree drivers** (SC2355, AGDSP, cpufreq,
  btsprd). Treat it as the base, rebase occasionally — don't expect a clean
  mainline merge. Pick the newest maintained fork (currently 7.2.9), not the
  7.1 one, so the deep-sleep fixes come for free.
- ROCKNIX's build system has no UMS512 project; phase 5 is "kernel + ROCKNIX
  rootfs", not `make docker-UMS512` on day one.
- Slot switching (`--set-active`) is assumed, not yet tested on our unit.

## Build quirks (7.2.9 tree, 2026-11-29)

- `drivers/net/wireless/sprdwcn/Makefile` fails in an out-of-tree (`O=`)
  build: it uses `$(srctree)/$(src)/…`, which double-prefixes (`../../drivers/…`),
  and only sets `subdir-ccflags-y`, which the two objects in that directory
  don't get. Fix both: `-I $(src)/…` and `ccflags-y += $(subdir-ccflags-y)`.
  Without it: `fatal error: misc/wcn_bus.h: No such file`.
- Busybox does not build with gcc 16 (`archival/rpm.c`, `networking/tc.c`
  applets); for the initramfs use a prebuilt static aarch64 busybox
  (Alpine `busybox-static`, `busybox.static`).
- `ums512_defconfig` leaves `CONFIG_DRM_PANFROST=m` and the USB gadget as
  modules; for a self-contained test initramfs build them in
  (`PANFROST`, `USB_CONFIGFS`, `USB_CONFIGFS_ACM`, `USB_F_ACM`,
  `USB_LIBCOMPOSITE`).

## Boot milestone (2026-11-29)

Mainline **7.2.9 boots on the RG405V** from the SD card through the open SPL
(see doc 21), with a USB CDC-ACM console and no eMMC modifications:

```
Linux 7.2.9-sprd-ums512+ aarch64
model   Anbernic RG405V
eMMC    /dev/mmcblk3 (74 partitions)   SD /dev/mmcblk0
MemTotal 3,477,432 kB  (4 GiB memory node; ~0.5 GiB reserved)
DRM     card0 (DPU), card1-DSI-1, renderD128 (Panfrost)
input   sc27xx vibrator, gpio-keys gamepad/system
```

What it took, and the traps:

- **Embedded initramfs is mandatory** (`CONFIG_INITRAMFS_SOURCE`): this U-Boot
  does not hand the external `initrd` to the kernel, so an `initrd` entry in
  extlinux silently boots with no init. Embed it and it works.
- **uImage load/entry = `0x80080000`** (not `0x9a200000`) — match base618's
  header. With the wrong address the kernel loads but never reaches init.
- **After `dd`-ing a 4 GB card image to a 256 GB card**, run `sgdisk -e`; the
  backup GPT stays at the image's end otherwise (`GPT: ... not at the end of
  the disk`) and U-Boot can fail to find the partitions.
- The console is the kernel's **g_serial** gadget (`0525:a4a7`), not the
  configfs one the initramfs also sets up.

### Panel: still open

- The 4 GiB memory override works; DSI reports `connected 720x720` with the
  rg-rotate panel description (hence the color mess).
- Replacing only the `G`/`M` lines with the RG405V 480×640 values hangs the
  kernel **before init** — with the full init sequence *and* with timings only,
  and even with `panel-generic-dsi` built as an unloaded module. So it is the
  480×640 mode/rate applied by the DSI/DPU, not the DCS init sequence.
- Verified data: the stock DT and the **GammaOS dtbo** contain the same panel
  (`lcd_d53e6ea8966_mipi_2lane_960X544`, 2 lanes, `phy-bit-clock 0x59d80`,
  25.6 MHz, 480×640, init = `tools/rg405v-panel-description.txt`). Nothing is
  missing from the vendor side.
- **Tested 2026-11-29:** `sprd_dpu.c` hardcodes `pipe_clk=384 MHz` and
  `dpi_clk=38.4 MHz` (the RG Rotate's pixel clock). Two variants were tried:
  480×640 @ 25.6 MHz (368 M hs_rate) and 480×640 scaled to a 38.4 MHz pixel
  clock (551 M hs_rate, larger blanking). **Both hang before init**, while the
  720×720 mode with the same clocks boots. So it is not the pixel clock alone;
  the DSI/DPU video path needs a driver change (derive clocks from the mode,
  add debug prints, capture the panic via ramoops).
- Known-good baseline: base618's kernel config + our initramfs + the
  `ums512-rg405v-mem.dtb` (720×720 colour image, USB console, 3.3 GiB).

### Baseline (2026-11-29, working)

`base618` kernel config + our initramfs + `ums512-rg405v-mem.dtb`:

- Linux 7.2.9 #6, USB `g_serial` console, 3.3 GiB available
- DRM/DPU/DSI up at 720×720 (Rotate timings)
- **Wi-Fi**: WCN/Marlin3 probes, then deliberately fails in the initramfs —
  the driver needs `/lib/firmware/updates/wcnmodem.bin` **and a mounted rootfs**
  (see base618 `scripts/extract-firmware.sh`: `wcnmodem.bin` = first 947200
  bytes of `wcnmodem_a`, magic `a00a1a00`; also `agdsp.bin` and `pm_sys.bin`).
  Not fixable from the initramfs by design.
- **Touch**: Goodix driver is built-in, but the DTB carries the RG Rotate's
  GPIOs → no touch node. Needs the stock DT's `irq`/`reset`/`vcc` GPIOs.
- **GPU / fan**: `DRM_PANFROST=m` and `SENSORS_PWM_FAN=m` in base618's config,
  not loaded (no modules in the initramfs). Either build them in or ship .ko.
- **Panel**: 480×640 hangs at 25.6 MHz and at 38.4 MHz-scaled; driver-level fix.

Next: boot the Armbian rootfs on p3 (with the firmware extracted) to get Wi-Fi,
then fix touch via DTB GPIOs, then the panel.

### 2026-11-29 — Wi-Fi firmware extracted; panel bisect prepared

**Firmware (off the unit's own eMMC, magic-verified, on the card):**

Android by-name map (`recon/20261108/partitions.txt`) -> Linux index on
`/dev/mmcblk3`: `wcnmodem_a`=p21, `l_agdsp_a`=p32, `pm_sys_a`=p36.

| File | Size | Magic | Source |
|---|---|---|---|
| `wcnmodem.bin` | 947200 B | `a00a1a00` | first 947200 B of `wcnmodem_a` |
| `agdsp.bin` | 5 MiB | `SharkL5_AUDCP_` | first 5 MiB of `l_agdsp_a` |
| `pm_sys.bin` | 1 MiB | `dff80cd0` | first 1 MiB of `pm_sys_a` |

Now on the card: p3 `/lib/firmware/updates/{wcnmodem,agdsp}.bin` +
`/lib/firmware/sprd/pm_sys.bin`, and p2 `/boot/fw/`. Host copies in
`rg405v-kernel/artifacts/firmware/` (md5 `5c3d39b8a33628a2daff60328e0dbdb2`
for wcnmodem).

**How the Wi-Fi stack fits together (read from the source):**

- `CONFIG_UNISOC_WCN_BSP=y` — the WCN/Marlin3 core is **built in** and probes
  at ~5.4 s, i.e. *before* `/init`. `btwifi_download_firmware()`
  (`sprdwcn/platform/wcn_boot.c:957`) does
  `firmware_request_nowarn(&fw, "wcnmodem.bin")` and there is **no second
  attempt** — so `wcnmodem.bin` must exist in the initramfs at boot time.
- The Wi-Fi MAC is `drivers/net/wireless/unisoc` = **`sc23xx_wlan`** +
  `sc23xx_wlan_sdio` (`CONFIG_SC23XX_{CORE,SDIO}=m`). base618's rootfs ships
  those two as modules, built for kernel `7.2.9-edge-sprd-ums512` -> vermagic
  mismatch with our kernel, so they must be rebuilt from our tree.
- base618's rootfs hook `/etc/initramfs-tools/hooks/sprd-firmware` copies
  **only** `agdsp.bin` into the initramfs and says explicitly: do NOT put
  `wcnmodem.bin` there ("reachable firmware makes the WCN core commit to a
  full bring-up in the initramfs, which wedges udev until /init panics").
  That warning is about *their* udev-based initramfs; ours has no udev.

**base618's own boot recipe** (from their card image, `artifacts/base618/`):

```
kernel /Image.uimg        # their kernel, CONFIG_INITRAMFS_SOURCE=""
initrd /initrd-fw.cpio.gz # 7-entry firmware OVERLAY cpio (no /init)
fdt   /dtb/base618/ums512-rg-rotate.dtb
append root=PARTUUID=19236d76-200c-41bc-b6bd-b1e01ac0e517 rootwait ro
```

Their p3 rootfs is an Armbian (systemd + NetworkManager + ssh) with 424
modules. Their `rotate-extract-firmware` script is the recipe we used above.

### Panel bisect (2026-11-29)

Working vs. failing configurations, reduced:

| | working | failing |
|---|---|---|
| mode | 720x720, h=720,46,2,52 v=720,30,2,25 | 480x640, h=480,60,42,60 v=640,10,4,10 |
| pixel clock | 38.4 MHz | 25.6 MHz |
| `hs_rate` | 551488000 | 368000000 |
| init cmds | Rotate's (144) | stock (40) |

Three DTB-only probes now on the card, each changing ONE thing vs. the
working `ums512-rg405v-mem.dtb` (same kernel, same init sequence, same
`hs_rate`):

- `ums512-rg405v-res.dtb` — 480x640 **active**, 38.4 MHz, Rotate-style
  blanking (h=480,197,2,249 v=640,26,2,22), 59.97 Hz
- `ums512-rg405v-vbl.dtb` — 720x720 but the RG405V's vertical blanking
  (v=720,10,4,10)
- `ums512-rg405v-hres.dtb` — 480-wide horizontal, Rotate vertical/resolution

Build method (no kernel rebuild needed):
`cpp -nostdinc -I include/ -I arch/arm64/boot/dts/ -I arch/arm64/boot/dts/sprd/ -undef -D__DTS__ -x assembler-with-cpp <dts> | dtc -I dts -O dtb` —
verified **byte-identical** to the `make dtbs` output for `mem.dtb`.

### Where the working Android display driver lives

Not in `GammaOSNextDistribution-14` (that is AOSP/GSI source, no kernel) but
in **`TheGammaSqueeze/kernel_ums512_5.4`** — the T618 Android BSP kernel:

```
drivers/gpu/drm/sprd/sprd_dpu.c, sprd_dsi.c, sprd_dsi_panel.c
drivers/gpu/drm/sprd/dphy/pll/megacores_sharkl5.c   # DSI PHY PLL
drivers/gpu/drm/sprd/dpu/dpu_lite_r6p0.c           # ums512 DPU
drivers/gpu/drm/sprd/dsi/core/dsi_ctrl_r1p0.c      # DSI controller
arch/arm64/boot/dts/sprd/lcd/*.dtsi                # vendor panel nodes
```

This is the ground truth to diff mainline's port against. (That tree is the
RG Rotate variant - 720x1440 panels - not the RG405V's 480x640 one.)

### 2026-11-29 — Panel bisect: the RG405V runs at 480x640 on mainline

All of these are **DTB-only** changes. The initramfs mounts the boot card
read-write at `/boot`, so a test DTB is uploaded over the USB console
(gzip+base64), `extlinux.conf`'s default is rewritten and the board is
rebooted - no card round-trip needed (`tools/swap.py`).

| DTB | mode | clock | hs_rate | init | result |
|---|---|---|---|---|---|
| `mem` (baseline) | 720x720 | 38400 | 551488000 | Rotate | BOOT |
| `vbl` | 720x720, vertical -> 10,4,10 | 38400 | 551488000 | Rotate | BOOT |
| `res` | 480x640 h197,2,249 v26,2,22 | 38400 | 551488000 | Rotate | BOOT |
| `hs42` | `mem` but hsync_len 2 -> 42 | 38400 | 551488000 | Rotate | BOOT |
| `resstock` | `res` + the **stock** init cmds | 38400 | 551488000 | stock | **BOOT + VISUALS** |
| `j25` | `resstock` but clock 25600 | 25600 | 551488000 | stock | BOOT, **no picture** |
| `k368` | `resstock` but hs_rate 368M | 38400 | 368000000 | stock | BOOT + visuals |
| `lhs42` | `resstock` but hsync_len 42 | 38400 | 551488000 | stock | BOOT + visuals |
| `mv664` | `resstock` but vertical 10,4,10 | 38400 | 551488000 | stock | BOOT |
| `stock` / `p38` / `panel` (originals) | 480x640, stock porches | 25600 / 38400 | 368M / 551M | stock / none | **HANG** |

Conclusions:

- The panel's native **480x640 works** on mainline - the hang was never about
  the resolution.
- Every single variable (pixel clock, `hs_rate`, `hsync_len`, vertical
  blanking, init sequence) is individually fine; the original hang needs a
  **combination** of them. Parked; resume by bisecting combinations.
- **Separate bug:** at 25.6 MHz the kernel boots but the panel shows nothing.
  `sprd_dpu.c` hardcodes `clk_set_rate(ctx->dpi_clk, 38400000)` in the DPU
  probe, so the DPU pixel clock does not follow the mode. Fix: set it from
  `mode->clock * 1000` in the mode-set path.
- The DPU already supports hardware layer rotation
  (`BIT_DPU_LAY_ROTATION_{0,90,180,270}`, driven by
  `drm_plane_state->rotation`), so the landscape flip is reachable; `rotate=N`
  in the kernel cmdline turns the console text.

### Touch: the I2C pins were never muxed

The GT911 **is** on `i2c@600000` = `&i2c3` (i2c4 = `i2c@700000` is the
AW32257 charger bus). The RG Rotate-derived DTB had the right bus but the
wrong size, and - the real bug - **no pinmux at all** for i2c3.

The stock RG405V DT defines the touch's pins:

```
scl3 { pins = "SHARKL5PRO_SCL3"; function = "func4"; };
sda3 { pins = "SHARKL5PRO_SDA3"; function = "func4"; };
```

but **never references those groups** - Android's bootloader had already
muxed them. Mainline has to do it itself, or every I2C transfer on the bus
fails with `-EIO`:

```
Goodix-TS 4-0014: Error reading 1 bytes from 0x8140: -5
Goodix-TS 4-0014: I2C communication failure: -5
Goodix-TS 4-0014: probe with driver Goodix-TS failed with error -5
```

```
&i2c3 {
	status = "okay";
	clock-frequency = <400000>;
	pinctrl-names = "default";
	pinctrl-0 = <&i2c3_pin_func &i2c3_pin_misc>;
	touchscreen@14 {
		compatible = "goodix,gt911";
		reg = <0x14>;
		irq-gpios = <&ap_gpio 144 GPIO_ACTIVE_HIGH>;
		reset-gpios = <&ap_gpio 145 GPIO_ACTIVE_HIGH>;
		touchscreen-size-x = <480>;
		touchscreen-size-y = <640>;
	};
};
```

with

```
i2c3_pin_func: i2c3-pin-func {
	pins = "UMS512_SCL3", "UMS512_SDA3";
	function = "func4";
};
i2c3_pin_misc: i2c3-pin-misc {
	pins = "UMS512_SCL3_MISC", "UMS512_SDA3_MISC";
	bias-pull-up = <4700>;
};
```

The GPIO controller was right after all: the stock's `gpio@32070000` is our
`ap_gpio: gpio@70000` (the Android DT uses absolute soc addresses).

### Wi-Fi: the WCN firmware loads, the board config does not exist

With `wcnmodem.bin` in the initramfs the WCN core comes up correctly:

```
WCN BASEbtwf firmware name:/lib/firmware/wcnmodem.bin
WCN BASEmarlin btwifi_download_firmware successfully!
WCN BASEmarlin: chipid=2355b001
WCN BASEthen marlin download finished and run ok
```

and the SC23xx MAC's version handshake succeeds. The probe then dies on
`sc23xx_load_hw_param()`:

```
sc23xx-wlan-sdio sprd-marlin3:wlan: Direct firmware load for
    sprd/wifi_board_config.ini failed with error -2
sc23xx-wlan-sdio sprd-marlin3:wlan: failed to download config: -2
sc23xx-wlan-sdio sprd-marlin3:wlan: probe with driver sc23xx-wlan-sdio failed with error -2
```

`wifi_board_config.ini` lives in the Android `/vendor` partition - inside the
`super` dynamic partition, so a mainline system cannot read it. **It is not
required**: base618's `sc23xx_wlan.ko` contains no reference to any `.ini`,
`board_config` or `sprd/` firmware path at all, and their Wi-Fi works. So
`sc23xx_load_hw_param()` now treats a missing file as "use the chip's own
factory parameters" instead of failing the probe:

```c
	if (ret == -ENOENT) {
		wiphy_warn(sdev->wiphy,
			   "no board config %s, using chip defaults\n", fw_name);
		kfree(conf);
		return 0;
	}
```

### Touch: the GT911 never answers - and a hazard for the sticks

What the stock RG405V DT actually says:

```
touchscreen@14 {
	compatible = "goodix,gt9xx";
	reg = <0x14>;
	vdd-supply = <0x121>;              // = LDO_VDDLDO1 (a PMIC LDO, not a GPIO!)
	vdd-voltage = <0x325aa0>;          // 3.3 V
	reset-gpios = <0x67 0x91 0x00>;    // ap_gpio 145
	irq-gpios   = <0x67 0x90 0x00>;    // ap_gpio 144
	touchscreen-size-x = <0x1e0>;      // 480
	touchscreen-size-y = <0x280>;      // 640
	irq-flags = <0x02>;                // falling edge
};
```

Two things were wrong in our DTB:

1. **The supply.** The RG Rotate powers its touch from a fixed regulator on
   `ap_gpio 16`. On the RG405V the touch runs from the **PMIC's LDO1** at
   3.3 V (`&vddldo1`, `regulator-microvolts = <3300000>`). With the wrong
   supply the chip is unpowered, so every I2C transfer is NACKed:
   `Goodix-TS 3-0014: Error reading 1 bytes from 0x8140: -5`.

   **Hazard:** `ap_gpio 16` on the RG405V is not the touch at all - the stock
   joypad node has `adc-power-en-gpios = <0x67 0x10 0x01>` (ACTIVE_LOW). The
   RG Rotate DTB drives it **high and always on**, which on the RG405V
   *disables the analog-stick ADC*. That has to go before the sticks can work.

2. **The I2C pins.** Our DTB had no pinmux for i2c3 at all - the RG
   Rotate's U-Boot (which is the SD U-Boot on the card) muxes them, and that
   is correct for the RG405V too, since both boards hang the touch off
   i2c3. Adding the stock's unreferenced `SHARKL5PRO_SCL3`/`SDA3` (func4)
   group on top **broke** the bus: the error changed from `-EIO` (NACK) to
   `-ETIMEDOUT` (stuck). Do not add it.

With LDO1 as the supply the chip still NACKs, so the touch is still open -
but the supply, the size and the GPIO numbers are now the stock ones.

### Sticks: the data is in the stock joypad node

```
joypad-name = "retrogame_joypad";
button-adc-flat = <0x20>;
abs_rx-p-tuning = <0x190>;
abs_x-p-tuning = <0x190>;
abs_rx-n-tuning = <0x190>;
abs_x-n-tuning = <0x190>;
adc-power-en-gpios = <ap_gpio 16 GPIO_ACTIVE_LOW>;
```

This is the `singleadc-joypad` layout (one ADC channel, button keys as
thresholds). The driver is not in mainline; it lives in the ROCKNIX/JELOS/
Knulli trees.

### Fan

The stock has `pwm-fan { pwms = <0x127 0x00 0x9c40>; }` - the same PWM
controller as the backlight (`&pwm`, channel 2) but **channel 0**. The fan's
power enable (`fan-power-en-gpios = <ap_gpio 139 GPIO_ACTIVE_LOW>`) sits on
the vendor joypad node, so there is no mainline binding for it yet.

### Build traps (cost time, worth writing down)

- `make O=build M=drivers/... modules` writes the module **into the source
  tree**, not into `build/`. The `build/` copy stays stale and the in-tree
  `.ko` is the one that has your change. Use the normal `make O=build modules`
  path, or copy the in-tree result deliberately.
- `make O=build dtbs` cannot run while another `make O=build ...` runs in the
  same build dir. Building a DTB by hand works and is byte-identical:

```sh
cpp -nostdinc -I include/ -I arch/arm64/boot/dts/ -I arch/arm64/boot/dts/sprd/ \
    -undef -D__DTS__ -x assembler-with-cpp <file>.dts -o <file>.pre
dtc -I dts -O dtb -o <file>.dtb <file>.pre
```

- `reboot -f` over the console puts this board into **deep sleep**, it does
  not restart it; `echo b > /proc/sysrq-trigger` is the way to reboot, and a
  hard reset is the fallback.

### Wi-Fi kernel

New initramfs carries the Unisoc firmware **and** the modules:

- `/lib/firmware/updates/wcnmodem.bin`, `/lib/firmware/updates/agdsp.bin`,
  `/lib/firmware/sprd/pm_sys.bin`
- `/lib/modules/7.2.9+/`: `cfg80211.ko`, `sc23xx_wlan.ko`,
  `sc23xx_wlan_sdio.ko`, `panfrost.ko`, `pwm-fan.ko`, `gpu-sched.ko`,
  `drm_shmem_helper.ko`

`init` now loads them 10 s after start (the built-in WCN core needs that long
to download the firmware and bring the chip up):

```sh
for m in sc23xx_wlan_sdio panfrost pwm-fan; do $BB modprobe "$m"; done
```

Image 42 MB -> 55 MB, uImage 16.7 MB -> 29.2 MB.

### Handing over to the rootfs (switch_root)

The initramfs hands over to the Armbian image on the card's p3 when the kernel
command line has `root=`:

```
append console=tty0 console=ttyGS0,115200 loglevel=8 rdinit=/init \
       root=/dev/mmcblk0p3 rootwait rw rotate=1
```

and `init` does, in order: feed the watchdogs, wait 10 s, load the Wi-Fi/GPU/
fan modules (the WCN core must finish its firmware download first), copy
busybox into the new root, `mount --move` dev/proc/sys/tmp/boot, then
`switch_root`.

**The trap that cost a boot cycle:** the watchdog feeder loop must not use
`$BB sleep` (`/bin/busybox sleep`). The root change removes the initramfs, so
that command stops existing, the PMIC watchdog stops being fed, and the board
resets about a minute after the handover - with systemd fully up, which makes
it look like a crash. Feeder loops that outlive the handover must use bare
`sleep`: the initramfs has busybox's symlink, the rootfs has coreutils'.

```
( while :; do echo . > "$w" 2>/dev/null; sleep 1; done ) &
```

Other handover notes:

- systemd's `serial-getty@ttyGS0` has `--autologin root` in base618's rootfs,
  so the USB console gives a root shell with no password.
- base618's rootfs runs `base618-firstboot.service` **once**, which extracts
  the firmware from the eMMC, writes `initrd-fw.cpio.gz`, touches
  `/boot/base618-fw.done` and then **powers the device off on purpose**. The
  next boot skips it. `armbian-resize-filesystem.service` runs before it.
- The rootfs's own `/lib/modules` is for `7.2.9-edge-sprd-ums512`; our modules
  are loaded from the initramfs before the handover, so the rootfs does not
  need them.

### The reset loop: the initramfs must not open the watchdog

Symptom: the board reaches systemd, runs for ~30-45 s, then resets with **no
panic message**. It looks like a crash; it is a hardware watchdog.

#### Finding it

Everything needed was on the card, in
`p3:/var/lib/systemd/pstore/console-ramoops-0` - the ramoops console log of the
boot that died, which pstore keeps across the reset:

```
t= 5.26  watchdog: watchdog0: watchdog did not stop!
t= 5.26  watchdog: watchdog1: watchdog did not stop!
  ...    once per second ...
t=16.289 watchdog: watchdog0: watchdog did not stop!     <- last one, ever
t=16.295 mmc1: new UHS-I speed SDR104 SDIO card          <- sc23xx_wlan_sdio
t=17.133 systemd[1]: systemd 257 ... running in system mode
t=45.693 systemd[1]: Mounting sys-kernel-tracing.mount ...   <- log ends here
```

`45.693 - 16.289 = 29.4 s` -> a 30 s hardware watchdog. The feeder stopped at
exactly the moment `switch_root` happened, and nothing ever fed it again.

`CONFIG_WATCHDOG_SYSFS` was **off**, so `/sys/class/watchdog` did not exist and
the initramfs's timeout dump printed nothing - which is why this stayed
invisible even though the initramfs was logging everything.

#### The mechanism

1. The initramfs opened `/dev/watchdog*` and wrote `.` every second. Opening a
   watchdog clears `WDOG_ACTIVE`-style "someone else owns it" and marks the
   device as userspace-owned.
2. `sc27xx_wdt_info.options` contains **`WDIOF_MAGICCLOSE`**. So in
   `drivers/watchdog/watchdog_dev.c`, `watchdog_release()`:

   ```c
   if (!watchdog_active(wdd))
           err = 0;
   else if (test_and_clear_bit(_WDOG_ALLOW_RELEASE, &wd_data->status) ||
            !(wdd->info->options & WDIOF_MAGICCLOSE))
           err = watchdog_stop(wdd);
   /* err is still -EBUSY: neither branch ran */
   if (err < 0) {
           pr_crit("watchdog%d: watchdog did not stop!\n", wdd->id);
           watchdog_ping(wdd);
   }
   ```

   i.e. writing `.` and closing leaves the watchdog **armed** and prints that
   message - which is what the log shows, twice a second.
3. `watchdog_need_worker()` (same file) then returns false for an *active*
   watchdog, so the kernel cancels its own keepalive:

   ```c
   return (hm && watchdog_active(wdd) && t > hm) ||
          (t && !watchdog_active(wdd) && watchdog_hw_running(wdd));
   ```

4. Any feeder living in the initramfs dies at `switch_root` - busybox deletes
   the initramfs - so feeding stops and the 30 s PMIC watchdog fires.

#### The fix

Delete the feeder. **Never open `/dev/watchdog*` from userspace unless you
intend to own it for the life of the system.** With nobody opening it,
`!watchdog_active(wdd) && watchdog_hw_running(wdd)` holds and the kernel feeds
a bootloader-started watchdog itself, forever.

```sh
# artifacts/initramfs/init  - deliberately NOT opened
echo "watchdogs left to the kernel:" >> $LOG
$BB ls /dev/watchdog* >> $LOG 2>&1
```

Verified: the next boot reached `Reached target poweroff.target` at t=154 s
(that was `base618-firstboot.service`, not a reset), and the boot after it
reached `root@anbernic-rg-rotate` with `systemctl is-system-running = running`.
The board also survived a WCN firmware dump at t=108 s without resetting.

If a watchdog ever *is* wanted in userspace, the correct protocol for a
`WDIOF_MAGICCLOSE` device is `printf V > /dev/watchdog` before closing, or keep
it open forever and ping it. systemd does the latter with `RuntimeWatchdogSec=`.

### Vendor reference material in git (GarlicOS + macromorgan)

Two public sources reproduce this board's vendor data in readable form, and both
are archived under `recon/`:

- **`recon/20261129-macromorgan/`** — the stock RG405V base DT and DTBO overlay
  as clean `.dts` (gist by the ROCKNIX maintainer): the GT911 config blob and
  `int-sync`/`driver-send-cfg`, the complete `singleadc-joypad` node with all
  seventeen buttons, the `sprd-marlin3` GPIO/regulator set, and the backlight
  curve.
- **`recon/20261129-garlicos/`** — GarlicOS 2.x is the **stock 5.4 vendor
  kernel** re-signed to boot a Buildroot rootfs, so it is not a mainline port;
  but its `patches/` directory is the whole vendor module and firmware set, and
  its `package/audio/src/spreadtrum.c` contains the exact AGDSP + ALSA bring-up
  sequence (the audio item we could not close).

The vendor `sc2355_sdio_wlan.ko` confirms the Wi-Fi board-config protocol the
mainline driver implements: `CMD_DOWNLOAD_INI`, four sections, and
`SPRD_CMD_STATUS_INI_INDEX_ERROR` for a bad index.

### Do NOT run `make olddefconfig` in this tree

`make O=build olddefconfig` **silently deletes** `CONFIG_ARCH_SPRD`,
`CONFIG_DRM_SPRD`, `CONFIG_DRM_PANEL_GENERIC_DSI`, `CONFIG_PANFROST`,
`CONFIG_INPUT_TOUCHSCREEN_GOODIX` and `CONFIG_IIO_ADC_SPRD` from `.config`.
No warning, and `make` then happily builds a kernel with **no display, no GPU
and no touch** (the Image shrinks from 54,675,968 to 51,829,248 bytes, which is
the easy tell).

The symbols are legitimate: `arch/arm64/Kconfig.platforms` defines
`config ARCH_SPRD`, and `drivers/gpu/drm/Makefile` has
`obj-$(CONFIG_DRM_SPRD) += sprd/`. `olddefconfig` still drops them, and even
`allnoconfig` in a scratch dir does not list `ARCH_SPRD` at all — so this tree's
Kconfig database does not expose them to `conf`, while `syncconfig` (what
`make Image` runs) leaves them alone.

**Rule:** copy the saved config over `build/.config`, adjust with
`scripts/config`, then build directly. Never `olddefconfig`. Verify afterwards:

```sh
grep -E '^CONFIG_(ARCH_SPRD|DRM_SPRD|CRYPTO_USER_API_HASH)=' build/include/config/auto.conf
ls -l build/arch/arm64/boot/Image      # expect ~54,675,968 bytes
```

The known-good config is kept as `artifacts/configs/base618.config.verified`.
