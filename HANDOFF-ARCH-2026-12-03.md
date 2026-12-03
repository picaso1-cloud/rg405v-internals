# HANDOFF — 2026-12-03 · RG405V (ArchR port): device works, **card currently boots a broken entry**, sticks half-done

Read with: `29-phase1-backup-and-r36s-port.md` (§8–§11 have the live debugging log),
`28-archr-port-plan.md` (port plan), `26-rg405v-garlicos-live-observations.md` (hardware facts).

## 0. Boot entry — FIXED 2026-12-03 (was `default vendor5`)

Cause confirmed on the card: only the **default entry** had been switched, not the rootfs.
`vendor5` = `vendor.uimg` = **Linux 5.4.161-vendor** (hangs); `base618` = `Image.uimg` =
**Linux 7.2.9-edge-sprd-ums512** (working). p3 has the matching
`/usr/lib/modules/7.2.9-edge-sprd-ums512/extra/rocknix-singleadc-joypad.ko`.

`extlinux.conf` is now `default base618`; the `vendor5` entry/files are kept for later debugging.
The H1 stick DTB (below) was installed at the same time.

**Stick test now on the card:** `dtb-joypad-en-low.dtb` — `amux-en = GPIO_ACTIVE_LOW`
(`mux-en` flag `0x01`), everything else unchanged (`ctl1` still omitted, deadzone 64, poll 10).
Old on-card DTB saved as `rg405v-kernel/out/dtb-oncard-2026-12-03-old.dtb`.
If H1 fails, the next artifact is `rg405v-kernel/out/dtb-joypad-en-low-ctl1.dtb`
(H1 + restored `adc-power-ctl1`); test it separately so we know which change did what.
Audio: the "delete dai-link ≥4" advice is **wrong for ums512** — `sprd-fe-dai.c` registers
`FE_DAI_ID_MAX` (26) DAIs; the 4-DAI `vbc-v4-dsp.c` binds `sprd,ums9230-vbc`, not this board.

## 1. Device state (as of the working boots)

| layer | state |
|---|---|
| card | p1 U-Boot (base618) · p2 bootfs · p3 ArchR-R36S rootfs (238 GiB, resized) |
| kernel | **7.2.9-edge-sprd-ums512** (p2 `Image.uimg`), DTB `dtb/base618/ums512-rg405v-touch.dtb` |
| rootfs | ArchR 20261113 (R36S image) + our compat/glue layer |
| launcher | sway **640×480 landscape** (panel DRM mode 480×640, transform 90) + `archr-launcher-session` (ArchR supervisor) |
| Wi-Fi | wpa_supplicant + our `wifictl` (iw + SIGHUP + udhcpc). Home AP `Tenda_ED9470_5G`. **The AP gives different subnets on different days** (seen 192.168.0.x, 1.x, 11.x) — get the IP from the serial console when SSH fails. |
| SSH | `ssh root@<ip>` with `/home/souhail/.ssh/id_ed25519`. **`ssh.enabled=1` must stay in `/storage/.config/system/configs/system.cfg`** — ArchR deletes `sshd.conf` and systemd skips sshd when it is 0 (that was "SSH keeps dying"). |
| management IP | **192.168.1.130/24 static alias** on `wlan0` (+ `192.168.11.130/24`, `192.168.0.130/24`) via `rg405v-static-ip.service`; DHCP still supplies the default route/DNS. Use **root@192.168.1.130** even when DHCP moves the lease. |
| serial | `/dev/ttyACM0`, root bash (unit `serial-console.service`, `bash --noprofile --norc -i`; long options **before** `-i`) |
| buttons | all 18 + Home/Back, `gpio-keys-gamepad`… actually **merged into `RG405V Joypad`** (16 buttons, 4 axes, one evdev device) |
| sticks | respond on 4 independent axes but **one-sided** (rest = floor). See §4. |
| fan | `rg405v-fand` on/off (58 °C / 50 °C), silent at idle |
| audio | **no sound card** — `CONFIG_SND_SOC_SC2730` was off; module built (`snd-soc-sc2730.ko`) but the machine card aborts on the vendor sound dtsi (FE dai index > 3). Parked. |
| volume/OSD | ArchR `input.service` + `archr-osd` running |
| pacman | 7.1 with sandbox disabled; kernel guard hook (only `linux-aarch64*`) + `IgnorePkg` |

SSH host key/last IP: `root@192.168.1.130` on the last boot.

## 2. What was done in this session (all on the card, committed)

- Ported the **ArchR-R36S rootfs** as the userland; stripped RK3326 bits; replaced
  `/usr/lib/{firmware,modules}` symlinks (they point into an initramfs-populated `/run`) with real
  dirs; copied the 7.2.9 modules (36 MB) + firmware (1.1 GB).
- **Wi-Fi**: `wifictl` rewritten over `iw` + `wpa_supplicant` config edits + `SIGHUP` + busybox
  `udhcpc` (ArchR has **no systemd-networkd**; `wpa_cli` crashes on ArchR's readline ABI). The
  DHCP scripts need `export PATH=…/usr/sbin…` (iw/ip live there and the launcher's PATH lacks it).
  `connman` and `iwd` are masked (iwd cannot work: no AF_ALG).
- **Serial console**: ArchR has no `serial-getty@.service`; our own unit runs bash on ttyGS0.
- **Sway rotation**: ArchR reads `fbcon/rotate` too early on T618; `111-sway-init` was patched to
  force `rot=1` → `output DSI-1 transform 90`.
- **Buttons**: merged the 16 button gpios into the `joypad-adc` node so SDL sees **one** controller
  (`RG405V Joypad`, 4 axes + 16 buttons). SDL map in
  `~/Andr36oid/rg405v-kernel/artifacts/archr-port/sdl-rg405v-joypad.map`
  (GUID `1900fc33524734303556204a6f797000`, dpad b10–b13, A/Y swapped).
- **Sticks**: reverse-engineered the vendor path (see §4) and left the best-known config deployed.
- **Vendor driver extracted**: `~/Andr36oid/rg405v-kernel/artifacts/vendor-singleadcjoy/`
  (`singleadcjoy.ko` + `NOTES.md` with the decoded truth table).
- **Docs**: `29-phase1-backup-and-r36s-port.md` §8–§11.

## 3. Stick status — where it stands (the one real open item)

Verified facts:

1. Sticks are readable: 4 independent axes, ~1300 events / 70 s, 94 % distinct values.
2. The signal is **one-sided**: rest is the floor; every direction only raises the ADC value.
   This held with deadzone 216 **and** 64, so it is the hardware path, not the driver deadzone.
3. The vendor driver (`singleadcjoy.ko`, decoded from the Android vendor_boot, see NOTES.md) uses:
   all `adc-power-ctl1..4` + `adc-power-en` **raw HIGH**, mux EN **raw LOW**, sel tables
   `[0,1,0,1]`/`[0,0,1,1]`, processed ADC reads, and `joypad2touchpanel_abs*()` synthesis.
   Our driver now matches the sequencing (mux order fixed, NULL guard added — an unguarded
   `gpiod_set_value(NULL)` was the black-screen panic), but not the synthesis.
4. 2026-12-03 matrix (live, on the card): `amux-en` **ACTIVE_LOW** + `adc-power-ctl1`
   restored + `amux-a/b`/power **ACTIVE_HIGH** + **vendor deadzone 216** + **poll 4**
   (`out/dtb-joypad-vendor-values.dtb`). Result: axes read **0 at rest** (cursor drift
   stopped), but all four axes still move together on left-stick deflection — the mux/ADC
   path is not isolating channels. `ctl1` (ap_gpio 19) and the SD `cd` line show as two
   claims on gpio-19 in `/sys/kernel/debug/gpio`; the SD conflict is real-ish, test before
   making ctl1 permanent.
   **Online sources (2026-12-03):** macromorgan's RG405V gist uses the **vendor
   `singleadc-joypad`** driver, not ROCKNIX; ROCKNIX's `rocknix-singleadc-joypad.c` reads
   **raw** and is written for RK3566, while sc27xx gives **processed mV**. ARKOS issue
   #1204 documents the singleadc ghosting/tuning problem. Conclusion: the 7.2 ROCKNIX
   driver is the wrong driver for this ADC; the reliable path is the vendor 5.4 kernel
   (already staged as `vendor5`) or porting the vendor driver, not more DTS flag swaps.
   **2026-12-04 regression (button fix):** the "clean reset" experiments removed the
   shared joypad pinctrl. `func-only` made the mux unreadable (held left-down stayed
   within ±53) and `no-pinctrl` broke dpad/ABXY because those same pinctrl groups cover
   the button pads. Reverted to `dtb-joypad-vendor-values.dtb` (func+misc): buttons are
   back, Wi-Fi is up, static IP .130 is set. **Never remove the shared pinctrl to
   "clean" the sticks**; any stick-only change must split the pinctrl, not delete it.
   The mux is still stuck (held UP drove all four axes to max); next options are a
   stick-only pinctrl split or the vendor 5.4 kernel.

Next ideas, cheapest first:
   a. Decode `joypad2touchpanel_abs` (offset `0x1cf4` in the extracted module) and port its math.
   b. Boot the **vendor 5.4.161 kernel** + factory DT + vendor modules (already extracted) with the
      ArchR rootfs — the experiment is staged on p2 as `vendor5`; it currently hangs. Likely cause:
      our minimal initramfs (`vendor-initrd.cpio.gz`, static init that insmods `modules.load`,
      mounts `/dev/mmcblk0p3`, pivot_root) or missing early args. Needs a serial-console path that
      exists before userland (the gadget is userspace here — that is why there were no logs).
   c. Accept buttons-only and park the sticks (the launcher is fully usable with buttons).

## 4. Rebuild / deploy recipes (laptop → device)

**Kernel module for the running kernel** (vermagic must match exactly):

```
cd ~/Andr36oid/rg405v-kernel/linux-mainline-sprd
grep CONFIG_LOCALVERSION .config      # must be "-edge-sprd-ums512"
make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- olddefconfig prepare
sed -i 's/7\.2\.9-edge-sprd-ums512+/7.2.9-edge-sprd-ums512/' include/generated/utsrelease.h
make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- M=<dir with Kbuild> modules
# deploy: scp the .ko to /usr/lib/modules/$(uname -r)/extra/<name>.ko; depmod -a; reboot
# (hot reload: stop archr-launcher-session first, else rmmod fails "in use")
```

**DTB** (never pipe dtc into `head`):

```
gcc -E -nostdinc -undef -x assembler-with-cpp -I arch/arm64/boot/dts -I arch/arm64/boot/dts/sprd \
  -I include arch/arm64/boot/dts/sprd/ums512-rg405v-touch.dts > /tmp/t.i.dts
scripts/dtc/dtc -I dts -O dtb -o /tmp/ums512-rg405v-touch.dtb /tmp/t.i.dts
```

Deploy: scp to the device, `mount /dev/mmcblk0p2 /mnt`, copy to `/mnt/dtb/base618/…`, sync,
umount, reboot (SSH works); the extlinux `fdt` line already points there.

**Serial console** (device-side bash): `~/Andr36oid/rg405v-internals/tools/console5.py /dev/ttyACM0 "cmd"`

**Recovery** (proven): BROM `1782:4d00` → `spd_dump … rawdata 0 blk_size 65535 write_part misc
<PAC>/misc.img set_active b`; full restore = SPD Upgrade Tool + factory PAC. Phase-1 image =
`rc405v-backup/phase1-2026-12-02/` (`restore-phase1.sh`, size-guarded).

## 5. Open items (in order)

1. ~~Restore the boot entry (§0).~~ Done 2026-12-03 — card defaults to `base618`.
2. Sticks (§3): H1 (`amux-en` ACTIVE_LOW) is on the card and awaiting a hardware test.
3. Audio: identify the real `-517` source (the "delete FE links ≥4" advice is wrong for ums512).
4. HUD (doc 27 C5) + input test page (C6).
5. Deep sleep (CM4 pm_sys + AGDSP + USB PHY gate; thwonp base618 docs).
6. Real ROMs into `/storage/roms/<system>/`.
7. TL2 flicker (small pull-up issue on gpio 3; cosmetic).
8. **U-Boot splash / charging UI** — display size + charging/USB/boot icons, remove the
   boot-splash shadows. Starting facts and precautions in §6.

## 6. Next session — U-Boot splash / charging UI (queued 2026-12-03)

**Goal:** fix the U-Boot display size and the charging / USB-connect / boot icons so the
boot splash does not leave shadows/ghosting on the panel.

**What is actually on the card (checked read-only):**

- p1 = vendor **U-Boot 2015.07-gb0e6147** (Spreadtrum/Unisoc). There is **no U-Boot
  source in the repo**; the binary is in `rg405v-backup/phase1-2026-12-02/p1-uboot.img.zst`
  (16 MiB) and the PAC has `uboot_a.img` / `uboot_b.img` (3 MiB each).
- Strings in p1 that matter: `splash_screen_prepare`, `splashimage`, `logo_bpix=%d`,
  `lcd_size=`, `lcd_base=`, `bmp display <imageAddr> [x y]`, `Charging... %d%%`,
  `Charger connected`, `CHARGE_MODE`, `failed to read logo partition:%s`,
  `sprd,generic-mipi-panel`, `lcd_gt911_mipi_ab021`.
- U-Boot gets the panel geometry from DT (`hactive`/`vactive`, `lcd-id`, `lcd-panel`);
  it logs `lcd_size=`, `lcd_base=`, `logo_bpix=`.
- It reads the **logo partition**. In the factory PAC,
  `pac-full-2026-11-30/logo.img` and `fbootlogo.img` are both a single
  **480×640, 24 bpp BMP** (header 54 bytes, padded to 8 MiB). The **device display is
  640×480 landscape**; the stored BMP and the DSI/DRM mode are 480×640 portrait, so the
  boot splash is drawn portrait and Linux rotates it.

**Cause found 2026-12-03 (read-only):** the U-Boot embedded DT's only panel timing is
**720×720** (`lcd_gt911_mipi_ab021`: hactive/vactive 0x2d0 = 720, hbp/hfp 52/46,
vbp/vfp 25/30, clock 38.4 MHz). The kernel panel is **480×640** at the same 38.4 MHz
(`panel_description`: `clock=38400 horizontal=480,197,2,249 vertical=640,26,2,22`).
The logo BMP is 480×640, so U-Boot draws a 480-wide image into a 720-wide mode/stride —
this is the expected source of the diagonal lines/shadows. Linux later reprograms the
panel to 480×640, which is why the launcher is clean.

A patched p1 is prepared but **not flashed**: `rg405v-kernel/out/p1-uboot-480x640.img`
(16 MiB, same size). It changes only the six timing values to the kernel's mode and
recomputes the DHTB SHA-256 (header: magic `DHTB`, SHA-256 @0x08 over payload
0x200..0x91a00, size @0x30). The original is in `p1-uboot.img.zst`; the card p1 can be
restored if the patched U-Boot fails. Android (card out) is unaffected.

**Remaining checks / fix order:**

1. Flash the patched p1 and look at the charging screen + boot splash. If the logo is
   clean, the resolution mismatch was the cause.
2. If the logo is clean but the charging text/icons are still misplaced, check
   `logo_bpix` / `lcd_size` in the U-Boot env (bpp/stride), then the U-Boot UI code.
3. If the lines persist before Linux even starts, it is still U-Boot; if they only appear
   after the kernel takes over, the remaining cause is the kernel/DRM handoff
   (framebuffer not cleared), not U-Boot.

**Precaution:** the `logo` partition is shared with factory Android (card-out boot).
Back it up before writing, and keep the Phase-1 restore path intact. This is a cosmetic
task; do not risk the Android recovery for it.
