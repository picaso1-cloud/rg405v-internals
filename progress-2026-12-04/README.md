# progress-2026-12-04 — RG405V ArchR stick/Wi-Fi/pad-tester snapshot

Companion to `../HANDOFF-ARCH-2026-12-04.md` and
`../KERNEL-COMPARE-GAMEPAD-2026-12-04.md`. This is the ArchR card state.
**2026-12-05:** the eMMC was flashed to **GammaOS Next v1.1 Lite** and the
vendor stick capture was taken; it is archived under
`logs/gammaos-2026-12-05/` and summarised in
`GAMMAOS-STICK-CAPTURE-2026-12-05.md`.

| file | what |
|---|---|
| `ums512-rg405v-touch.dts` | **live DTS**: `joypad-pins-amux` func4 group, `amux-channel-mapping = <3 2 1 0>`, all four `invert-abs*`, panel/buttons unchanged |
| `ums512-rg405v-touch-final.dtb` | built from that DTS; this is the DTB installed on p2 `/dtb/base618/ums512-rg405v-touch.dtb` |
| `ums512-rg405v-touch-muxfix-invert.dtb` | **intermediate** build (`<0 2 1 3>` + inversions + func4 pinctrl); kept only for comparison |
| `rocknix-singleadc-joypad.c` | live driver: vendor ADC `scale=1`, `ctl_map` experiment, `xtalk` 4×4 correction, `MODULE_IMPORT_NS("PWM")` |
| `rocknix-singleadc-joypad.ko` | built aarch64 module; vermagic `7.2.9-edge-sprd-ums512 SMP preempt mod_unload aarch64` |
| `rocknix-joypad.modprobe.conf` | installed as `/etc/modprobe.d/rocknix-joypad.conf` (persists `settle_us=3000 xtalk=1 recal_disable=1`) |
| `wifictl` | Wi-Fi backend; signal changed from **dBm to 0..100**, plus `probe`, `reconnect`, `saved-key` |
| `padtest.c` | SDL2 visual gamepad tester (buttons, both sticks, all axes, hat, missing list, Start+Select hold-to-exit) |
| `padtest` | built aarch64 binary |
| `padtest_logger.c` | clone of the tester with the guided 8-direction stick logger / cross-talk recorder |
| `rg405v-padlog` | built aarch64 **Stick Logger** binary |
| `build-logger.sh` | reproducible cross-build command for the logger |
| `Controller Tester.sh` | ArchR port script (launcher Ports entry) |
| `gamelist.xml` | ports list entry for “Controller Tester” |
| `KERNEL-COMPARE-GAMEPAD-2026-12-04.md` | full GarlicOS 5.4 vs 7.2 gamepad/ADC/axis/calibration comparison + rooted-Android capture checklist |
| `HANDOFF-ARCH-2026-12-04.md` | copy of the main handoff (same file as `../HANDOFF-ARCH-2026-12-04.md`) |
| `tools/Controller Tester.sh` | ArchR **Tools** entry (installed in `/storage/.config/modules`) |
| `tools/Stick Logger.sh` | ArchR **Tools** entry for the logger clone |
| `tools/gamelist.xml` | Tools gamelist with both the Controller Tester and Stick Logger entries |
| `tools/README.md` | how the Tools entries work, logger usage + CSV/summary format |
| `logs/` | first Stick Logger captures (2026-12-05, `xtalk=1`) + `ANALYSIS-2026-12-05.md` |
| `GAMMAOS-STICK-CAPTURE-2026-12-05.md` | GammaOS Next v1.1 Lite vendor stick capture: clean axes, right-down full, `remapkey_*`=0 |
| `logs/gammaos-2026-12-05/` | GammaOS `getevent` event7, vendor `adc_*`, static sysfs dump |

## Deployment paths on the card

```
p2 /dtb/base618/ums512-rg405v-touch.dtb
p3 /usr/lib/modules/7.2.9-edge-sprd-ums512/extra/rocknix-singleadc-joypad.ko
p3 /etc/modprobe.d/rocknix-joypad.conf
p3 /usr/bin/rg405v-padtest
p3 /storage/roms/ports/Controller Tester.sh
p3 /storage/roms/ports/gamelist.xml
p3 /usr/bin/rg405v-padlog
p3 /storage/.config/modules/Controller Tester.sh
p3 /storage/.config/modules/Stick Logger.sh
p3 /storage/.config/modules/gamelist.xml
p3 /storage/roms/ports/controller-logs/          (CSV + summary + README)
```

## Optional candidate: stock Z/RZ report codes (+ 20 µs settle)

The stable module exposes the right stick as **ABS_RX/ABS_RY** (Linux
convention). GarlicOS/stock exposes **ABS_Z/ABS_RZ**. These files are the
parity candidate, built but **not yet validated on hardware**:

- `rocknix-singleadc-joypad-zrz.ko` + `rocknix-singleadc-joypad-zrz.c`
- `rocknix-joypad.modprobe-zrz.conf` (`settle_us=20 xtalk=1 recal_disable=1`)
- `rocknix-singleadc-joypad-cal.ko` + `.c` — **cal-override test** (Z/RZ,
  fixed cal from vendor, `xtalk=0`)
- `rocknix-joypad.modprobe-cal.conf` —
  `settle_us=20 xtalk=0 recal_disable=1 cal_x=1802 cal_y=1570 cal_rx=1828 cal_ry=1636`

Install on the card (card in the laptop reader, p3 mounted):

```
cp rocknix-singleadc-joypad-zrz.ko \
  /mnt/p3/usr/lib/modules/7.2.9-edge-sprd-ums512/extra/rocknix-singleadc-joypad.ko
cp rocknix-joypad.modprobe-zrz.conf /mnt/p3/etc/modprobe.d/rocknix-joypad.conf
sync
```

Expected: `/proc/bus/input/devices` shows `ABS=27` (X,Y,Z,RZ) instead of
`1b` (X,Y,RX,RY). The SDL mapping `rightx:a2,righty:a3` still works because
SDL indexes present axes 0..3. The DTS mapping `<3 2 1 0>` and `invert-abs*`
stay unchanged.

Revert: copy the stable `rocknix-singleadc-joypad.ko` and
`rocknix-joypad.modprobe.conf` back. If the 20 µs settle causes axis
lockstep, edit the conf back to `settle_us=3000` (no module rebuild needed).

## Card state 2026-12-05 — cal-override test (boot pending)

The ArchR card now boots the **cal-override** candidate:

```
/usr/lib/modules/7.2.9-edge-sprd-ums512/extra/rocknix-singleadc-joypad.ko
  (Z/RZ report codes, fixed cal override)
/storage/.config/modprobe.d/rocknix-joypad.conf
  settle_us=20 xtalk=0 recal_disable=1
  cal_x=1802 cal_y=1570 cal_rx=1828 cal_ry=1636
```

The `cal` values are derived from the GammaOS vendor `adc_cal`
`[164,-28,230,-2]` (vendor report order RY,RX,Y,X), mapped to the mainline
report order X,Y,RX,RY and converted as `cal = adc_max(1800) - vendor_cal`.
This is the direct test of the vendor math: `xtalk` matrix **off**, fixed
per-axis calibration, no auto-cal-at-open.

Backups on p3:

- `.../extra/rocknix-singleadc-joypad.ko.bak-zrz-xtalk1-20261205` (previous working Z/RZ + xtalk=1)
- `/storage/.config/modprobe.d/rocknix-joypad.conf.bak-zrz-xtalk1-20261205`
- `.../extra/rocknix-singleadc-joypad.ko.bak-rxry-stable` (RX/RY + 3000)
- `.../extra/rocknix-singleadc-joypad.ko.bak-scale`, `.bak-20261204`
- `/storage/.config/modprobe.d/rocknix-joypad.conf.bak-3000`
- `/storage/.config/modprobe.d/REVERT-joypad.txt`

The DTB on p2 is unchanged (`<3 2 1 0>` + invert + func4 pinctrl).
Expected: `/proc/bus/input/devices` shows **ABS=27** (X,Y,Z,RZ).

Boot test:

1. **Tools → Controller Tester** — sticks should be centered and move one
   axis at a time.
2. **Tools → Stick Logger** — hold Y 5 s, run the 8 directions. If the axes
   are clean (like the GammaOS vendor capture), keep this candidate.
3. If the axes are offset/pegged/worse:
   - live: `echo 1 > /sys/module/rocknix_singleadc_joypad/parameters/xtalk`;
     `echo -1 > .../cal_x` etc. (cal is read at open; reload/reboot).
   - or restore `.bak-zrz-xtalk1-20261205` module/conf per
     `/storage/.config/modprobe.d/REVERT-joypad.txt`.

The eMMC is GammaOS Next v1.1 Lite; the ArchR card is unchanged except for
this candidate and can boot ArchR when inserted.

## Build commands

DTB:

```
cd rg405v-kernel/linux-mainline-sprd
gcc -E -nostdinc -undef -x assembler-with-cpp \
  -I arch/arm64/boot/dts -I arch/arm64/boot/dts/sprd -I include \
  arch/arm64/boot/dts/sprd/ums512-rg405v-touch.dts > /tmp/t.i.dts
scripts/dtc/dtc -I dts -O dtb -o ums512-rg405v-touch-final.dtb /tmp/t.i.dts
```

Module (note `DEVICE=H700`; an empty `DEVICE` builds only the other driver):

```
cd rg405v-kernel/linux-mainline-sprd
make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- \
  M=../artifacts/rocknix-joypad DEVICE=H700 modules
```

Tester (host SDL2 headers, device libs copied to `/tmp/rg405v-sysroot/usr/lib`):

```
aarch64-linux-gnu-gcc -O2 -Wall -Wextra -D_GNU_SOURCE \
  -I/usr/include/SDL2 padtest.c \
  -L/tmp/rg405v-sysroot/usr/lib -lSDL2 -lSDL2_ttf \
  -Wl,--allow-shlib-undefined -lm -o padtest
```

Stick Logger (same sysroot; or just run `./build-logger.sh`):

```
aarch64-linux-gnu-gcc -O2 -Wall -Wextra -D_GNU_SOURCE \
  -I/usr/include/SDL2 padtest_logger.c \
  -L/tmp/rg405v-sysroot/usr/lib -lSDL2 -lSDL2_ttf \
  -Wl,--allow-shlib-undefined -lm -o rg405v-padlog
```

## Stick Logger usage (2026-12-05)

Launch **Tools → Stick Logger** (or run `/usr/bin/rg405v-padlog` in the sway
session), then:

1. Hold **Y 5 s** to start (progress bar).
2. Center both sticks for the 1.5 s baseline.
3. For each of 8 directions (`LEFT_UP`, `LEFT_DOWN`, `LEFT_LEFT`,
   `LEFT_RIGHT`, `RIGHT_UP`, `RIGHT_DOWN`, `RIGHT_LEFT`, `RIGHT_RIGHT`):
   center, then hold the requested direction; it logs 3 s and advances.
4. **A** = mark a dead direction failed/skip, **B** = abort,
   **Y hold 5 s** = stop at any time.
5. The done screen shows the log paths; **A** returns to the tester.

Output:

```
/storage/roms/ports/controller-logs/sticklog-YYYYMMDD-HHMMSS.csv
/storage/roms/ports/controller-logs/sticklog-YYYYMMDD-HHMMSS-summary.txt
```

CSV columns: `time_ms,phase,gesture,sample,a0,a1,a2,a3,hat,btn_mask`
(raw axes; `a0/a1` left, `a2/a3` right; 64-bit button bitmask). The summary
gives per-gesture min/max/mean/range for all four axes plus cross-talk of the
other axes as a percentage of the requested-axis range. Copy the whole
`controller-logs/` directory off the device for analysis.

## Live parameters at handoff

```
xtalk=Y  recal_disable=Y  settle_us=20  addr_map=-1  force_ch=-1  ctl_map=-1
in_voltage2_scale=1
```

DTS mapping/inversions and the driver `scale=1` are persistent. `xtalk`,
`recal_disable`, `settle_us` are persisted in the modprobe file. A reboot
reloads them.

## GammaOS Next on eMMC (2026-12-05)

- Bootloader was already unlocked; flashed **GammaOS Next v1.1 Lite** with the
  tested `FlashPartitions.sh` + `EraseUserData.sh` (fastbootd). eMMC factory
  Android was wiped; the verified SPD unbricker `.pac` restores stock V1.23.
- **First-boot controller trap:** `gammapad` (disabled/oneshot) raced the input
  device and the controller was dead after setup. A normal **reboot** fixed it;
  then `event7` (virtual Xbox) and buttons/sticks worked. The `gammapad`
  SELinux `unlabeled` warning is harmless (SELinux permissive).
- **Vendor capture:** four axes all ±1800, other axes 0, **right-down full**,
  `remapkey_*` all zero, `adc_cal = [164,-28,230,-2]`, scale 2. Vendor left
  signs match Android `ABS_X/Y`; vendor right `adc_rx/ry` are opposite
  `ABS_Z/RZ` (gammapad flips right).
- **Conclusion:** the RG405V hardware/vendor driver is clean. The ArchR
  mainline `xtalk=1` matrix was masking a **read/mux/scale** problem. Do not
  rebuild a matrix or userspace calibration; fix the mainline read path to
  match `singleadcjoy`, remove `xtalk`, and rerun Stick Logger.
- The ArchR card remains unchanged and can boot ArchR when inserted.

## What is still open

- **Remaining problem is the ArchR mainline read path, not the hardware.**
  GammaOS Next v1.1 Lite reads clean vendor axes (`adc_*` all ±1800, other
  axes 0, right-down full, `remapkey_*`=0). Remove `xtalk` and match the
  vendor `singleadcjoy` read/mux/scale; do not build another matrix or a
  userspace calibration.
- The earlier ArchR Stick Logger analysis still explains why `xtalk=1` looked
  better in some directions: it was a direction-dependent inverse/gain
  compromise. See `logs/ANALYSIS-2026-12-05.md`.
- The Oct 26 kernel still has the old PWM driver; `clk_ignore_unused` is on the
  cmdline. The Dec 1 tree has the fixed `sprd_pwm_get_state`.
- SSH from the laptop to `192.168.31.129` is blocked today (AP isolation);
  USB serial `/dev/ttyACM0` is the control path.
