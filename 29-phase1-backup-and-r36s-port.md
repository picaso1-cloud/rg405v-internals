# 29 — Phase 1 backup + ArchR-R36S port execution plan

**Decision (2026-12-02, user):** keep the working card as a **Phase 1 reference image**, then rebuild
the SD card with the **ArchR-R36S userland** (real ArchR system, 20261113) and only carry over the
**compatibility layer** from Phase 1: kernel, modules, DTB, firmware, boot chain and the RG405V glue
(fan, sticks, buttons, Wi-Fi backend). Everything else — launcher, session, OSD, settings, tools,
PortMaster, emulators — comes from ArchR.

Sources:

| what | path |
|---|---|
| live device (Phase 1) | `root@192.168.1.231`, kernel `7.2.9-edge-sprd-ums512` |
| Phase 1 probe bundle | `rg405v-internals/phase1-probe/` (report, packages, units, FDT, kconfig, dmesg) |
| ArchR-R36S image | `~/Andr36oid/rgb10max2-archr/release-image/ArchR-R36S.aarch64-20261113-clone.img` (6.3 GB, ArchR 20261113, hostname `archr`) |
| R36S image layout | DOS: p1 256 MB FAT (KERNEL + dtbs + extlinux), p2 6 GB ext4 rootfs, p3 32 MB |

## 0. Phase 1 facts (probed 2026-12-02, live)

- **Card**: 238.5 GB — p1 16 MB `uboot` (`8DA63339-0007-60C0…`), p2 512 MB `bootfs` vfat
  (`BOOTFS`, UUID `17C7-FDC3`), p3 238 GB ext4 `arch_root` (UUID `de63fdd6-…`, 5.8 GB used).
- **cmdline**: `root=PARTUUID=19236d76-… rootwait rw console=ttyGS0,115200n8 console=tty0
  fbcon=rotate:1 vt.global_cursor_default=0 loglevel=7 consoleblank=0 net.ifnames=0`
- **Kernel**: `7.2.9-edge-sprd-ums512`; 12 modules loaded: `panfrost`, `drm_shmem_helper`,
  `coresight*`, `gpu_sched`, `rocknix_singleadc_joypad`, `pwm_fan`, `sc23xx_wlan_sdio`,
  `sc23xx_wlan`, `cfg80211`, `btsprdsdio`. Module trees present: 7.2.9-edge (36 MB, ours),
  7.1.0-rc1+ (23 MB, old), 7.1.6-1-ARCH (188 MB, stock Arch — junk), 7.2.9+ (508 KB, stale).
- **Hardware nodes**: 12 thermal zones (`cputop0/1`, `ank0-5`, `gpu`, `gpuank2`, `prometheus6/7`),
  hwmon `pwmfan`, `sc27xx_fgu` battery, `aw32257` charger, panfrost DRM.
- **Input**: `gpio-keys-gamepad` (18 buttons), `gpio-keys-volume`, `gpio-keys-system`,
  `RG405V Joypad` (4 axes, rocknix module), Goodix touch.
- **423 packages**, pacman 7.1.0 (sandbox disabled), kernel guard hook present.
- **Enabled units** (device glue to re-create): `archr-launcher-session`, `sway`, `input`,
  `rg405v-console`, `rg405v-fand`, `rocknix-joypad-bind`, `seatd`, `sshd`, `usb-gadget`,
  `wpa_supplicant-wlan0`, `systemd-networkd`, `archarm-firstboot`.
- **/storage** is a plain directory on the rootfs (24 MB config + ROMs dirs), not a partition.

## 1. Phase 1 — backup the running card (before anything destructive)

Card out of the device, in the laptop reader. Cards are identified by **LABEL `arch_root`** and
238.5 GB size — never by `/dev/sdX` alone. The laptop's own disk is `nvme0n1` (never touch).

Artifacts go to `~/Andr36oid/rg405v-backup/phase1-2026-12-02/`:

1. **GPT**: `sfdisk -d /dev/sdX > gpt.sf` (keeps type GUIDs and names; p1 must stay
   `8DA63339-0007-60C0-C436-083AC8230908` / `uboot`).
2. **p1** (16 MB, U-Boot): `dd if=/dev/sdXp1 of=p1-uboot.img bs=1M`.
3. **p2** (512 MB FAT): `dd` the whole partition → `p2-bootfs.img`, plus `sha256sum` of every file.
4. **p3** (238 GB ext4, 5.8 GB used): `e2image -ra -p /dev/sdXp3 p3-rootfs.ext4` → sparse image
   (used blocks only) → `zstd -T0 -19` → `p3-rootfs.ext4.zst`.
5. **Manifest**: `blkid`, `sfdisk -d`, package list, and sha256 of every artifact.
6. **Verify**: `e2fsck -fn p3-rootfs.ext4` clean; mount the image ro and compare the file list +
   selected hashes against the live tree; `tar -tf` the p2 image.
7. **Restore script** committed alongside: writes GPT, p1, p2, expands p3 image, `e2fsck`,
   `resize2fs` to partition size, `sync`. This is the fallback if the port fails.

Budget: ~6 GB compressed (disk has 74 GB free). The original card is **not** erased until the new
card boots.

## 2. Phase 2 — assemble the new card (same card after backup)

1. Recreate the GPT exactly as Phase 1 (`sfdisk gpt.sf`) — p1 16 MB uboot, p2 512 MB bootfs,
   p3 rest rootfs.
2. Restore **p1** (our U-Boot) and **p2** (our uImage + `ums512-rg405v-touch.dtb` + initrd) from
   the Phase 1 backup — the boot chain is unchanged (proven path).
3. Write the R36S **rootfs** (their p2, ext4) to our p3, then `resize2fs` to the full 238 GB.
   Set label `ARCHR_ROOT`, note the new PARTUUID.
4. Boot cmdline: keep `root=PARTUUID=<new p3>` + `console=ttyGS0,115200n8 console=tty0
   fbcon=rotate:1` etc. Add `disk=` if ArchR's profile functions need it (their extlinux passes
   `boot= root= disk=`); check `050-sway.conf`/`001-functions` before first boot.
5. `/etc/fstab`: empty in the image; keep `/storage` as a directory on the rootfs (Phase 1 style),
   disable/neutralise `archr-automount` if it insists on a storage partition.
6. `/etc/hostname` → `rg405v`.

## 3. Phase 3 — compatibility layer (only these come from Phase 1)

| piece | source in Phase 1 | destination |
|---|---|---|
| kernel modules 7.2.9 | `/lib/modules/7.2.9-edge-sprd-ums512/` (36 MB) | same path on new rootfs |
| firmware | `/usr/lib/firmware` (SC2355 Wi-Fi/BT, AGDSP, panfrost) | same |
| DTB | already on p2 (`ums512-rg405v-touch.dtb`) | unchanged |
| the 4 driver modules | `pwm_fan`, `rocknix_singleadc_joypad`, `sc23xx_wlan(+sdio)`, `btsprdsdio` | modules tree + `modules-load.d` |
| Wi-Fi backend | our `wifictl` (wpa_cli), `wpa_supplicant-wlan0.service` | replace ArchR's iwd-based `wifictl` |
| fan | `rg405v-fand` + `rg405v-fanctl` (pwm1_enable 0/2, 58/50 °C) | `/usr/local/bin` + unit |
| sticks | rocknix module + DTB joypad node (no pinctrl) | modules tree |
| buttons | already in DTB; canonical map doc 26 | — (SDL DB from ArchR) |
| session patch | `archr-launcher-session` supervisor arg fix | overwrite ArchR binary if needed |
| kernel guard | `IgnorePkg` + `/usr/local/bin/rg405v-kernel-guard` hook | `/etc/pacman.conf` + hooks |
| SSH key | `~/.ssh/id_ed25519.pub` | `/root/.ssh/authorized_keys` |
| USB gadget | fixed `usb-gadget.service` (serial + ECM) | `/etc/systemd/system` |
| volume/OSD | `input.service` + `archr-osd` (ArchR ships one — prefer theirs) | compare |

Explicitly **not** carried: the 188 MB stock-Arch module tree, the 7.1.0 tree, the launcher build at
`/root/archr-launcher`, our catalog copy, `system.cfg`, PortMaster tree (ArchR ships it), `.cache`.

## 4. Phase 4 — first boot + acceptance

Serial console (`/dev/ttyACM0`, root bash) is the lifeline; SSH after Wi-Fi joins CPE-C391
(`wifictl connect CPE-C391 1234567890`).

Accept:
- [ ] boots to ArchR launcher (sway, 480×640 transform 90), first frame < 300 ms
- [ ] buttons navigate, A/Y correct, Home/Back work
- [ ] sticks move (4 axes), no pinctrl conflict in dmesg
- [ ] fan off at idle, on at ~58 °C
- [ ] Wi-Fi scan/connect from Settings, survives reboot
- [ ] volume keys + OSD, battery, clock
- [ ] tools rows populated, PortMaster opens in foot, moonlight entry
- [ ] pacman update keeps kernel (guard), retroarch + cores launch a ROM
- [ ] `journalctl -b -p err` clean of new device errors

## 5. Rollback

Phase 1 image + restore script (§1.7). If the new card does not boot: re-write Phase 1 image to the
same card; the device is never bricked because boot0/eMMC are untouched (recovery path doc 21/HANDOFF).

## 6. Open decisions

- **Wi-Fi credentials in image**: CPE-C391 (new) — seed a `wpa_supplicant.conf` network block.
- **/storage partition vs directory**: directory on rootfs (chosen) unless ArchR's automount
  proves load-bearing.
- **Their `archr.target`**: ArchR enables units via `archr.target` presets; Phase 1 used plain
  `multi-user`. Use ArchR's target and add our glue units to its `Wants=`.

## 7. Execution log

**Phase 1 backup (2026-12-02):** card `mmcblk0` (238.5 GB, label `arch_root`) read with the card
unmounted. `gpt.sf` + p1 raw + p2 raw + `e2image -ra` p3 (5.8 GiB used / 238 GiB) → zstd:
p1 263 K, p2 110 M, p3 2.2 G. `e2fsck -fn` clean; `zstd -t` clean; sha256 in `MANIFEST.sha256`.
Restore script in the backup dir and in `phase1-image/`.

**Phase 2 (executed, same session):** p1/p2 untouched (boot chain unchanged). R36S rootfs written to
p3 (`skip=272 MiB`, `count=6144 MiB` from their image p2), `e2fsck -f -y` + `resize2fs` → 235 GiB.
Key port findings:
- ArchR points `/usr/lib/firmware` and `/usr/lib/modules` at `/run/kernel-overlays/*`, populated by
  **their initramfs**. Our initrd does not, so both were replaced with real directories.
- ArchR-R36S is trimmed: no `wpa_supplicant`, no `libnl`/`openssl`, but ships `iwd`+`connman`
  (both masked — iwd is impossible on this kernel, connman would fight wpa_supplicant).
  Copied `wpa_supplicant`, `wpa_cli` and their dependency closure (libnl, pcsclite, openssl 4,
  brotli) from Phase 1; `wpa_supplicant-wlan0.service` + wlan0 DHCP via systemd-networkd.
- ArchR's sway rotation is automatic: `111-sway-init` reads `/sys/class/graphics/fbcon/rotate` and
  emits `output DSI-1 transform <angle>`; our cmdline already has `fbcon=rotate:1` → 90°.
- Glue applied: 7.2.9 modules (36 M), firmware (1.1 G, parity with Phase 1), `wifictl` (wpa_cli
  build), fan daemon, joypad bind, usb-gadget + serial autologin, kernel guard (IgnorePkg + hook),
  SSH key, hostname `rg405v`, CPE-C391 network block.
- `sshd.service` in ArchR only starts with `ssh` on the cmdline or
  `/var/lib/archr/services/sshd.conf`; the file was created.

## 8. Live debugging log (ArchR on the device, 2026-12-02)

Device reached over CPE-C391 → `root@192.168.0.198` (DHCP), root password `archr` (ArchR default).

| symptom | root cause | fix |
|---|---|---|
| no Wi-Fi APs, UI hangs on scan | **`wpa_cli` crashes**: `libreadline.so.8: undefined symbol: UP` (ArchR readline/ncurses ABI) | `wifictl` rewritten: scan via `iw dev wlan0 scan`, control via config edit + `SIGHUP` to wpa_supplicant, DHCP via `udhcpc` |
| wlan0 got no IP | ArchR ships **no systemd-networkd** (only connman/iwd, both unusable here) | busybox `udhcpc` lease script + `rg405v-wifi-dhcp.service` |
| `wifi.enabled=0` at first boot | ArchR default setting → autostart rfkill-blocked the radio | set to 1 |
| SSH key rejected | root `HOME=/storage` in ArchR (`/etc/passwd`), not `/root` | key installed in `/storage/.ssh/authorized_keys` |
| no serial getty | ArchR has no `serial-getty@.service` template, no agetty | own `serial-console.service` = `/usr/bin/bash --noprofile --norc -i` on ttyGS0 (long options **before** `-i`) |
| sideways UI | `111-sway-init` reads `fbcon/rotate` early → 0 | `rot=1` forced (90°) |
| no launcher buttons | packaged SDL DB had no `gpio-keys-gamepad` entry | Phase 1 line appended (GUID `19007b94…`, A/Y swap) |
| no sound | `CONFIG_SND_SOC_SC2730` was **not set**; built `snd-soc-sc2730.ko` (vermagic exact) | module loads, but the machine card still fails: vendor `sprd-sound-fe-be.dtsi` defines FE DAIs up to index 25, this kernel's `vbc-v4-dsp.c` registers 4 → `get dai name for 'cpu' failed (-517)` on dai-link@16. **Next:** trim/drop the FE links >3 (DUMP/BTCAP/…) or patch the card parser to skip failing links. |

Working after fixes: landscape launcher 640×480, Wi-Fi association + 8-AP scan, SSH + USB serial bash,
fan curve, sticks + buttons mapped (SDL sees `gpio-keys-gamepad` as a game controller), OSD running.

## 9. Input merged into one device (2026-12-02, live)

The RG405V sticks are a single PMIC ADC channel behind a 4-way analog mux, driven by the
ROCKNIX `rocknix-singleadc-joypad` driver. Final working config, verified by captures:

- **Rails are ACTIVE_LOW** (macromorgan's RG405V overlay + factory DT: amux 36/37/15,
  power en 16, ctl1..4 = 19/21/22/24, all flag 0x1). The driver asserts them to logical 1 →
  physical low. Driving them high (ACTIVE_HIGH) phantom-fired buttons.
- `adc-power-ctl1` is gpio 19 = the **SD-slot card-detect** (`cd-gpios eic_sync 19`): driving it
  made the slot "eject" → I/O stalls, stuck inputs. With ACTIVE_LOW + asserted it reads
  "card present" — correct.
- Driver patches (artifacts/rocknix-joypad): optional `adc-power-en/ctl1..4` gpios asserted at
  probe; ADC reads via `iio_read_channel_processed` (sc27xx-adc exposes only processed values —
  `iio_read_channel_raw` always failed → every axis was 0).
- All 16 buttons moved into the joypad node as gpio children → **one input device
  "RG405V Joypad": 4 axes + 16 buttons** (no L3/R3 hardware; thumbl/thumbr nodes removed —
  floating pads phantom-fired as stuck stick-clicks).
- SDL mapping (GUID `1900fc33524734303556204a6f797000`, name-based): leftx:a0..righty:a3,
  a:b3,b:b1,x:b2,y:b0 (OEM A/Y swap), back:b8,start:b9, shoulders b4/b5, triggers b6/b7,
  dpad b10..b13. Button indices shifted after the merge — old b12..b15 dpad line was stale.
- Lesson: `/proc/device-tree` is ground truth for what the kernel parsed; md5 of the live FDT
  differs from the file (U-Boot fixups) — compare by decompiling, not by hash.

Wi-Fi note: ArchR spawns `wifictl` with `PATH=/usr/bin:/usr/sbin` (no `/usr/local/sbin`); any
device script must export its own PATH. `udhcpc` lease script needs the same.

## 10. Sticks fully working (2026-12-02, live)

Final stick chain, each layer verified: PMIC ADC ch2 (stable ~170-200 mV at rest) → 4-way amux
(ACTIVE_LOW, stock) → rocknix driver (processed reads, power gpios asserted, ±1800 clamp) → one
evdev device (ABS_X/Y/RX/RY + 16 buttons) → SDL map `sdl-rg405v-joypad.map`.

Debug findings worth keeping: ArchR's PortMaster menu-loop was the axes reporting garbage
(offsets ≫ declared range) — gptokeyb translated it into held arrow keys. The joypad driver now
auto-recovers: if all axes peg simultaneously for ~1 s it re-centers (drift_count/joypad_recal).
Button indices for SDL: dpad b10-13, start/select b8/b9, shoulders b4/b5, triggers b6/b7,
faces a:b3 b:b1 x:b2 y:b0 (OEM swap). The `test_gamepad_SDL2` + `jstest` pair on-device is the
verification harness (SDL view = what games see; jstest = raw evdev).

## 11. Late-session findings (2026-12-02)

- **SSH dies at boot**: ArchR's autostart removes `/var/lib/archr/services/sshd.conf` when
  `ssh.enabled=0` in `/storage/.config/system/configs/system.cfg`; the sshd unit then has
  "no trigger condition" and is skipped. Fix: set `ssh.enabled=1` and recreate the conf file.
- **Vendor driver extracted**: the factory Android `vendor_boot_a.img` is VNDRBOOT v4; its
  vendor ramdisk (offset 4096, size from @24) is legacy-LZ4 → cpio → `lib/modules/singleadcjoy.ko`
  (aarch64, symbols). Decoded: all `adc-power-ctl1..4` + `adc-power-en` driven **raw HIGH** at
  probe, mux EN **raw LOW**, sel tables [0,1,0,1]/[0,0,1,1], processed ADC reads. Copy + notes in
  `rg405v-kernel/artifacts/vendor-singleadcjoy/`.
- **Kernel panic cause found**: the ROCKNIX driver dereferenced a missing `adc-power-ctl1` gpio
  (NULL) at probe → black screen. A NULL guard is in the driver now.
- **Sticks**: best-known config restored (amux/power/ctl ACTIVE_HIGH minus ctl1, deadzone 216,
  driver with settle + stability recal). The axes respond but report one-sided values; the
  remaining work is the vendor's ladder→axis synthesis (singleadcjoy's `joypad2touchpanel_abs*`).
- Wi-Fi: home AP `Tenda_ED9470_5G` saved; the AP hands out different subnets on different days
  (192.168.0.x / 1.x / 11.x) — check the device IP from the serial console when SSH fails.
