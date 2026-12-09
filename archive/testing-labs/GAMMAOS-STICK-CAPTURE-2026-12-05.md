# GammaOS Next v1.1 Lite — vendor stick capture (2026-12-05)

## What was done

- The RG405V eMMC was reflashed from **stock Android 12 V1.23** to
  **GammaOS Next v1.1 Lite (Android 14 / LineageOS 21, TrebleDroid GSI)** via
  the tested fastbootd path:
  `FlashPartitions.sh` → `EraseUserData.sh` → `fastboot reboot`.
- Bootloader was already unlocked (`ro.boot.flash.locked=0`,
  `verifiedbootstate=orange`); no `subut`/`unisoc-unlock` step was needed.
- The ArchR SD card was **not** touched; it can still boot ArchR when inserted.
  The stock restore path remains the verified RG405V SPD unbricker `.pac`.

**Important first-boot note:** on the first boot the controller was dead
because `gammapad` (a `disabled`/`oneshot` init service) raced the input
device and did not bind to `retrogame_joypad`. A normal **reboot after the
Android setup completed** fixed it; the virtual Xbox controller appeared and
all buttons/sticks worked. If a fresh install shows no input, wait for setup
to finish, reboot once, and check `/dev/input/event7`. The `gammapad` binary
logs an SELinux `unlabeled` warning but SELinux is **permissive**, so that
warning is not the cause.

## Device state used for the capture

```
Android 14 / lineage_arm64_bvN-userdebug
build eng.gamma.20251121.210854 (GammaOS_Next_v1.1)
slot _b, bootloader unlocked
Magisk 26.1 root; adb root disabled, use `su -c`
```

Input stack:

```
raw vendor:  retrogame_joypad        /dev/input/event2  (removed by gammapad)
virtual:     Xbox Wireless Controller /dev/input/event7
             ABS_X/Y/Z/RZ, min -1800, max 1800
             ABS_GAS/BRAKE, HAT0X/Y
virtual:     GammaPad Virtual Mouse   /dev/input/event8
gammapad:    gammapad retrogame_joypad --ffdev=sc27xx:vibrator \
             --no-source-rebind --remove-source-node --gasbrakeemulation
```

Vendor sysfs (`/sys/devices/platform/singleadc-joypad/`):

```
adc_lx=0 adc_ly=0 adc_rx=0 adc_ry=0      (at rest)
adc_cal:
  adc[0]->cal = 164
  adc[1]->cal = -28
  adc[2]->cal = 230
  adc[3]->cal = -2
  adc scale = 2
amux_debug: amux ch[0], adc scale = 2, adc value = 1666
remapkey_*: ALL ZERO (all modes/axes/lengths/mid values)
```

So this GammaOS build uses the **vendor kernel driver's raw axes** and only
`gammapad` for the virtual controller (plus a right-stick sign flip). It does
**not** apply the old `remapkey` touch/zone calibration on this build.

## Capture

Two synchronized logs:

- `getevent -lt /dev/input/event7` — virtual controller events
- a ~16 Hz loop reading `adc_lx/adc_ly/adc_rx/adc_ry` — vendor axes

The user tapped **A** (`BTN_GAMEPAD`) before each direction. There were 9
markers; the first at `157.78 s` was an extra/pre-roll, the actual 8 gestures
start at `159.88 s`. The pre-roll window `149.29–157.78 s` contains a full
left-Y sweep and should be ignored.

Steady mid-hold values (ADC = vendor `singleadcjoy`; GE = Android virtual):

| gesture | vendor ADC | virtual `getevent` | other axes |
|---|---|---|---|
| `LEFT_UP` | `ly` −1800..0, mean −894 | `ABS_Y` −1800..0, mean −846 | lx=rx=ry=0 |
| `LEFT_DOWN` | `ly` 0..+1800, mean +1235 | `ABS_Y` 0..+1800, mean +947 | lx=rx=ry=0 |
| `LEFT_LEFT` | `lx` −1800..0, mean −1181 | `ABS_X` −1800..0, mean −794 | ly=rx=ry=0 |
| `LEFT_RIGHT` | `lx` 0..+1800, mean +1230 | `ABS_X` 0..+1800, mean +757 | ly=rx=ry=0 |
| `RIGHT_UP` | `ry` 0..+1800, mean +1068 | `ABS_RZ` −1800..0, mean −719 | lx=ly=rx=0 |
| `RIGHT_DOWN` | `ry` −1800..0, mean −1265 | `ABS_RZ` 0..+1800, mean +755 | lx=ly=0; rx transient −326..0 |
| `RIGHT_LEFT` | `rx` 0..+1800, mean +1230 | `ABS_Z` −1800..0, mean −931 | lx=ly=ry=0 |
| `RIGHT_RIGHT` | `rx` −1800..0, mean −1346 | `ABS_Z` 0..+1800, mean +996 | lx=ly=ry=0 |

### What this proves

- The **hardware/ADC/mux is clean** under the vendor driver: every axis reaches
  ±1800, the other axes stay at 0, and **right-down is full** (the ArchR
  "right-down weak" was not the hardware).
- The only cross-talk is a small `rx` transient during `RIGHT_DOWN`
  (`−326..0`, mean −45); the steady right-Y hold is clean.
- **Signs:** left vendor axes match the Android virtual axes. The right vendor
  axes are **opposite** the virtual `ABS_Z`/`ABS_RZ`; `gammapad` flips the
  right stick. This is a presentation/sign convention, not a fault.
- **No `remapkey` calibration** is active; the clean result is the raw vendor
  driver, not a userspace correction.

## Implication for the ArchR mainline driver

The earlier ArchR 7.2 `xtalk=1` matrix was compensating for a **mainline
driver/read-path problem**, not hardware cross-talk. The `xtalk=0` capture on
ArchR pegged all axes for up/left, while the vendor driver reads clean axes
from the same hardware. The next mainline work should be:

1. **Remove the `xtalk_c` matrix**; it is an inverse/gain compromise that
   cleans some directions and mangles raw-clean ones.
2. Match the vendor `singleadcjoy` **channel select/read sequence** and
   **sign/scale** (`adc_cal` `[164,-28,230,-2]`, scale 2, tuning 400,
   deadzone 216; delayed-work timing/10–20 µs settle) rather than fitting a
   matrix.
3. Compare the mainline raw path against this vendor capture direction by
   direction; the vendor signs are the reference (right Z/RZ opposite the
   vendor `adc_rx/ry`).
4. Do **not** build a userspace calibration/snapping layer from the ArchR
   data; this GammaOS build shows the raw vendor axes are already clean.

**Cal-override test (2026-12-05) — negative.** The fixed
`cal_x=1802 cal_y=1570 cal_rx=1828 cal_ry=1636` + `xtalk=0` did not remove the
up/left common-mode; it only added offsets on clean left-down. Auto-cal is not
the issue; the mainline read/mux path remains. Restored the previous working
Z/RZ + `xtalk=1` module/conf (`.bak-zrz-xtalk1-20261205`).

## Reproduce

```sh
# static
adb shell su -c 'sh /data/local/tmp/dump_gamma.sh'
# live
adb shell 'getevent -lt /dev/input/event7' > events-event7.txt
adb shell 'sh /data/local/tmp/adc_capture.sh' > adc.txt
# then hold each of the 8 directions; tap A before each
```

`adc_capture.sh` reads `adc_lx/ly/rx/ry` and prints
`ADC <uptime> <lx> <ly> <rx> <ry>`; `getevent -lt` timestamps are also
seconds-since-boot, so the two logs align directly.

## Files

```
progress-2026-12-04/logs/gammaos-2026-12-05/
  events-event7.txt     330 lines, 9 A markers, virtual ABS events
  adc.txt               1,936 vendor ADC samples
  static-sysfs.txt      build, input device, adc_cal, amux_debug, remapkey dump
```

The **ArchR card** remains unchanged (Z/RZ + 20 µs candidate, Stick Logger,
controller logs). The eMMC is now GammaOS Next v1.1 Lite; insert the ArchR SD
to boot ArchR, remove it to boot GammaOS.
