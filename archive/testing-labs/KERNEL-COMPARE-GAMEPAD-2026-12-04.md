# GarlicOS 5.4.161 vs mainline 7.2.9 — gamepad/joystick comparison

Companion to `HANDOFF-ARCH-2026-12-04.md`. This answers: **why do the sticks
still feel/fail different on 7.2 even after the mux/scale/map fixes?**

Short answer: the **PMIC ADC path is equivalent** after our fixes. The remaining
difference is **not the ADC conversion**; it is (a) the vendor driver's
**report types / polling / calibration sysfs** and (b) the **userspace
calibration/snapping layer** that stock Android/GammaOS uses to hide this
unit's cross-talk. The hardware cross-talk is real in both kernels.

---

## 1. Baselines compared

| | GarlicOS / stock | ArchR 7.2 |
|---|---|---|
| kernel | **5.4.161** `#1 SMP PREEMPT Fri Aug 11 22:50:30 CST 2023` | **7.2.9-edge-sprd-ums512** |
| joypad driver | out-of-tree `singleadcjoy.ko` (vendor) | `rocknix-singleadc-joypad.ko` (ROCKNIX, patched) |
| input device | `retrogame_joypad` at `/devices/platform/singleadc-joypad` | `RG405V Joypad` at `/devices/platform/joypad-adc` |
| ADC | `sc27xx_adc.c` (vendor 5.4) | `sc27xx_adc.c` (mainline 7.2) |
| polling | own delayed work/timer (`CONFIG_INPUT_POLLDEV` **off**) | `input_setup_polling` (input-polldev) |
| axes | ABS **X, Y, Z, RZ**, HAT0X/Y | ABS **X, Y, RX, RY** |
| calibration | sysfs `adc_cal`, `adc_lx/ly/rx/ry`, `amux_debug` | none (auto `cal` at open/re-cal) |
| touch/zone mapping | `remapkey_*` + `joypad2touchpanel_*` | none (Launcher/SDL map only) |

Evidence: `recon/20261201-garlicos-live/01-kernel-cpu.txt`,
`02-input-devices.txt`, `08-input-decoded.txt` (ABS X,Y,Z,RZ), `lsmod.txt`
(`singleadcjoy`), and the extracted `singleadcjoy.ko`.

---

## 2. PMIC ADC driver (`sc27xx_adc.c`): equivalent for sc2730

Diffed `rg-rotate-linux/vendor/linux-kernel-5-4-ums512/drivers/iio/adc/
sc27xx_adc.c` (1324 lines) against `rg405v-kernel/linux-mainline-sprd/
drivers/iio/adc/sc27xx_adc.c` (954 lines).

Identical for our PMIC/channel:

- `sc2730_adc_get_ratio()` — exactly the same table (default scale 0/1/2/3
  ratios `1/1`, `1000/1955`, `1000/2586`, `1000/4060`; channel 2 uses the
  default branch).
- `sc2730_adc_scale_init()` — same (`channel_scale[2] = 0` by default).
- `sc27xx_adc_read()` — same register sequence (`CH_CFG`, `CHN_RUN`,
  `INT_RAW` poll, `DATA`), 12-bit, 1 sample.
- `sc27xx_adc_convert_volt()` — vendor `(volt*den + num/2)/num` vs mainline
  `DIV_ROUND_CLOSEST(volt*den, num)`; mathematically the same rounding.
- `nvmem` calibration: vendor DT `adc@504` has
  `nvmem-cells = <big_scale_calib>, <small_scale_calib>`; the mainline
  `sc2730.dtsi` has the **same** `adc_big_scale`/`adc_small_scale` cells.
  So both apply the PMIC efuse calibration graphs.
- The vendor-only `UMP9620`/`pm_data`/`adc clk26 suspend` code is for other
  PMICs/phones, not sc2730.

**The only ADC-side difference was in the joypad driver**: the vendor calls
`iio_write_channel_attribute(chan, 1, 0, IIO_CHAN_INFO_SCALE)` in probe. We
added it; `in_voltage2_scale` is now 1. At scale 0 the channel saturates
around 1.2 V and couples; at scale 1 it matches the vendor's range.

Conclusion: **the 7.2 ADC conversion is not the wrong part** after `scale=1`.

---

## 3. Axis report types / default order (real difference)

`singleadcjoy.ko` default report order was decoded from the probe jump table
(`adrp x22, .rodata+0xf92`; the four bytes are `[0,16,32,48]`, multiplied by 4
to reach the four setup blocks at `0x3b00/0x3b40/0x3b80/0x3bc0`):

| driver axis index | mux channel | report type (vendor) |
|---|---|---|
| 0 | ch0 | **ABS_RZ** (5) |
| 1 | ch1 | **ABS_Z** (2) |
| 2 | ch2 | ABS_Y (1) |
| 3 | ch3 | ABS_X (0) |

That matches the measured physical map exactly:

- **left X = ch3**, **left Y = ch2**, **right X = ch1**, **right Y = ch0**.

The GarlicOS input device confirms the codes: `retrogame_joypad` ABS =
**X, Y, Z, RZ**, HAT0X/Y (`02-input-devices.txt`, `ABS=0x30027`). There are no
RX/RY on the stock device.

Our patched 7.2 driver instead assigns (by `joypad_adc_setup`):

| index | report type (ours) |
|---|---|
| 0 | ABS_X |
| 1 | ABS_Y |
| 2 | ABS_RX |
| 3 | ABS_RY |

and we compensate the reversed physical order with
`amux-channel-mapping = <3 2 1 0>` + all four `invert-abs*`.

So both reach the same **physical** axis on SDL axis 0..3, but the evdev codes
differ:

- stock: `X=0, Y=1, Z=2, RZ=5` (right stick on Z/RZ)
- ours: `X=0, Y=1, RX=3, RY=4` (right stick on RX/RY)

Consequences:

- SDL/GameController mapping by axis **index** (`leftx:a0,lefty:a1,rightx:a2,
  righty:a3`) still works; both expose four axes in order.
- RetroArch/autoconfig and any game reading **evdev ABS codes** see Z/RZ on
  stock, RX/RY on ours. The stock GammaOS/GarlicOS userspace normalises this.
- A cleaner 7.2 setup would restore the vendor report order
  (index0=`ABS_RZ`, 1=`ABS_Z`, 2=`ABS_Y`, 3=`ABS_X`) and use identity
  `amux-channel-mapping`, optionally switching to Z/RZ for stock parity.
  **Card status 2026-12-05:** the Z/RZ parity candidate is deployed
  (`rocknix-singleadc-joypad-zrz.ko`, right stick ABS_Z/ABS_RZ; DTB/mapping
  unchanged) with the stable RX/RY module backed up as
  `...bak-rxry-stable`. **Boot test pending**; revert per
  `/storage/.config/modprobe.d/REVERT-joypad.txt` if it is worse.

GarlicOS userspace `recon/20261129-garlicos/package/gamepad/src/rg405.c` merges
`retrogame_joypad` + `gpio-keys` into a standard gamepad: it translates
scancodes (A/B and X/Y swapped) and linearly scales each axis from
`[-1800,1800]` to the merged device range. It does **not** deadzone/snap/
calibrate. So GarlicOS itself also exposes the raw cross-talk; it is not a
kernel fix.

---

## 4. Polling / timing (real difference)

GarlicOS config (`vendor-config.gz`): **`# CONFIG_INPUT_POLLDEV is not set`**.
`singleadcjoy.ko` therefore polls itself:

```
U init_timer_key
U queue_delayed_work_on
U cancel_delayed_work_sync
```

It uses a **delayed work** (not `input-polldev`), with the DT `poll-interval=4`
(ms) and a **10–20 µs** settle in `joypad_amux_select`
(`usleep_range(10,20)` in disassembly 0x4da8-0x4db0).

Our 7.2 driver uses `input_setup_polling`/`input_set_poll_interval`
(input-polldev). The old card used `settle_us=3000` (3 ms per axis); the 3 ms
was added to try to stop the cross-talk, but it did not, because the
cross-talk is DC. It also makes each four-axis poll ~12 ms and can change
responsiveness/jitter.

**Card status 2026-12-05:** the card now uses the vendor `settle_us=20`
(deployed together with the Z/RZ candidate). **Boot test pending.** If the
axes lockstep or feel worse, run
`echo 3000 > /sys/module/rocknix_singleadc_joypad/parameters/settle_us`
(no card swap). If the cross-talk is unchanged (expected), keep 20 µs for
responsiveness. Also compare the input-polldev timing with a custom delayed
work if the launcher/games feel laggy.

---

## 5. Calibration / debug sysfs (the missing userspace layer)

`singleadcjoy.ko` exposes a large sysfs group (`nm` + `strings`), notably:

```
adc_cal              (show/store; per-axis calibration)
adc_lx adc_ly adc_rx adc_ry   (show; current raw axis values)
adc_flat adc_fuzz
amux_debug           (show/store; "amux ch[%d], adc scale = %d, adc value = %d")
enable  poll_interval  fan_power
remapkey_*           (many: left/right joy mode/mid/lenght/key, buttons, etc.)
```

Decoded behaviour:

- `joypad_show_adc_lx/ly/rx/ry` print the current per-axis value
  (`sprintf` of `adc->value`).
- `joypad_show_adc_cal` prints each axis's `cal`; `joypad_store_adc_cal`
  parses a **space-separated list of integers** (`simple_strtoul`), selects
  each mux channel, reads the ADC and stores the calibration
  (`adc[%d]->cal = %d`). This is a **userspace calibration interface**.
- `remapkey_left_joy_*` / `remapkey_right_joy_*`
  (`mode`, `mid_x/y`, `lenght_x/y`, `key_x/y`) define the stick→touch/button
  **zones** used by the vendor `joypad2touchpanel_abs_z*` functions. This is
  the Android touch-emulation / zone-snapping layer. `rg405v-backup/sdcard/
  mapKey.txt` is the per-game Android `remapkey` profile list (coordinates on
  the touchscreen, not analog values).
- `amux_debug` lets userspace inspect the four channels/scale/value.

The mainline 7.2 driver has **none of this**. It captures `cal` at open and
periodically re-centres; there is no way for userspace to seed a per-axis
calibration and no touch/zone snapping.

This is the most likely reason stock Android (and GammaOS, which adds its own
`retrogamepad2xbox` CSV scaling) feels better: the stock userspace can read
`adc_lx/ly/rx/ry`, write `adc_cal`, and use `remapkey` zones, while ArchR's
evdev path only sees the raw cross-talk.

The stock Android HAL / GammaOS `retrogamepad2xbox` also applies the
**scaling/cardinal snapping** described in GammaOS issues #154/#185. That is
**userspace**, not the 5.4 kernel.

---

## 6. Pinctrl / GPIO (the actual 7.2-specific bug — now fixed)

Vendor: the vendor bootloader/DT leaves the joystick pads in GPIO; the driver
uses the raw GPIO API and drives:
- `amux-a=36` = RFFE0_SCK, `amux-b=37` = RFFE0_SDA
- `amux-en=15` = RFFE1_SCK (physical low = enabled)
- `adc-power-en=16` = RFFE1_SDA, `ctl1..4=19/21/22/24` = RFCTL0/2/3/5
  (all physical high)
- select tables `[0,1,0,1]` / `[0,0,1,1]`, 10–20 µs settle.

7.2 mainline before our fix: `pinconf-pins` showed RFFE0_SCK/SDA and
RFCTL0/2/3/5 at **0x0 = func1 (RF)**; the GPIO writes never reached the mux.
We added `joypad_pins_amux` forcing those pads to **func4**, plus
`amux-en`/`adc-power-en` (already func4). Without this, 7.2 cannot switch the
mux at all. This is the **primary 7.2 port failure**, not the driver maths.

`ctl_map` per-divider power was tested: any single ctl choice gave the same
rest value for all channels → the ctl lines are not per-divider power. Leave
all high (`ctl_map=-1`), as the vendor does.

---

## 7. Device tree / regulator

Stock `singleadc-joypad` node (vendor DT):
`amux-count=4`; a=36, b=37, en=15; ctl1..4=19/21/22/24; power-en=16;
`vdd-supply=vddldo1`, `vdd-voltage=0x325aa0` (3.3 V); `button-adc-scale=2`,
`deadzone=0xd8` (216), `fuzz=0x40` (64), `flat=0x20` (32),
`abs_*_tuning=0x190` (400), `poll-interval=4`; no channel mapping (driver
default order).

Our 7.2 DTS uses the same tuning/poll/scale/deadzone, adds
`amux-channel-mapping=<3 2 1 0>` and all `invert-abs*`, and forces vddldo1 to
3.3 V always-on. The vendor driver enables the same LDO1 in probe; equivalent.

---

## 8. Root-cause conclusion

1. **7.2-specific bugs we fixed:** mux/power pads not func4; ADC scale 0 vs 1;
   channel order/sign. These were real and are solved.
2. **Not a 7.2 ADC bug:** the sc2730 conversion/ratios/nvmem calibration are
   identical to vendor 5.4.
3. **The sticks' remaining wildness is hardware cross-talk on this unit.**
   The vendor 5.4 evdev path has the same cross-talk (its math is just
   `max - adc*scale`, deadzone, tuning, clamp). GarlicOS userspace `rg405.c`
   only scales/merges; it does not snap either.
4. **Stock Android / GammaOS hide it in userspace:** `adc_cal` calibration,
   `remapkey` touch/zone mapping, `retrogamepad2xbox`/custom CSV scaling, and
   cardinal snapping. None of this exists in the 7.2 evdev path.
5. Secondary differences to test: stock uses **ABS Z/RZ** for the right stick
   (ours RX/RY), stock polls from a **delayed work** with a **10–20 µs**
   settle (ours input-polldev with 3 ms settle).

---

## 9. Rooted-Android capture checklist (do this on GammaOS Next)

Boot GammaOS Next, `su`, then:

```sh
# 1. device and axes
cat /proc/bus/input/devices
getevent -lp /dev/input/eventX          # find retrogame_joypad; expect X,Y,Z,RZ
# 2. raw events while moving ONE axis at a time, both directions
getevent -lt /dev/input/eventX > /sdcard/axis_capture.txt
# 3. vendor sysfs calibration/debug
find /sys -name 'adc_cal' -o -name 'adc_lx' -o -name 'amux_debug' \
          -o -name 'remapkey_left_joy_*' -o -name 'remapkey_right_joy_*'
for f in adc_cal adc_lx adc_ly adc_rx adc_ry amux_debug \
         adc_flat adc_fuzz enable poll_interval; do
  echo "== $f"; cat /sys/devices/platform/singleadc-joypad/$f 2>/dev/null
done
for f in /sys/devices/platform/singleadc-joypad/remapkey_*; do
  echo "$f = $(cat "$f" 2>/dev/null)"
done
# 4. DT / pinctrl
tr -d '\0' < /proc/device-tree/singleadc-joypad/compatible; echo
cat /sys/kernel/debug/gpio
cat /sys/kernel/debug/pinctrl/*/pinconf-pins | \
  grep -E 'RFFE0|RFCTL0|RFCTL2|RFCTL3|RFCTL5'
dmesg | grep -iE 'singleadc|joypad|amux|sc2730'
# 5. GammaOS calibration
find /data -maxdepth 3 -iname '*rgp2xbox*' -o -iname '*analog*' 2>/dev/null
ls -l /data/rgp2xbox/ 2>/dev/null
```

What to derive from it:

- `adc_cal` values (and whether Android writes them at boot / on calibration).
- `adc_lx/ly/rx/ry` at rest and full deflection for each axis, both directions
  — this gives the true per-direction ranges (right-down weakness).
- `remapkey_*` defaults and any values GammaOS sets (the touch/zone snapping).
- Whether Android's **raw `getevent`** already has the cross-talk; if yes, the
  difference is purely userspace scaling/snapping.
- Confirm the stock report codes (Z/RZ) and poll behavior.

Before/while the ArchR card is still booted, collect the **current 7.2
baseline** with **Tools → Stick Logger** (`/usr/bin/rg405v-padlog`): hold Y
5 s, center for the baseline, then hold each of the 8 directions for 3 s (A
skips a dead direction, B aborts, Y hold 5 s stops). It writes a raw CSV
(`time_ms,phase,gesture,sample,a0..a3,hat,btn_mask`) and a per-gesture
min/max/mean/range + cross-talk summary under
`/storage/roms/ports/controller-logs/`. That is the before/after pair for the
vendor Android capture below.

Then, on ArchR:

1. The **Z/RZ** parity candidate is already deployed on the card (2026-12-05,
   boot test pending); validate it, or revert to the backed-up RX/RY module
   per `REVERT-joypad.txt`.
2. **Do not** replace `xtalk_c` with another matrix. The 2026-12-05 vendor
   capture (GammaOS Next v1.1 Lite) shows **clean axes**: all four reach
   ±1800, the other axes stay at 0, right-down is full, and `remapkey_*` is
   all zero. Remove `xtalk` and fix the mainline **read/mux/scale** path to
   match the vendor `singleadcjoy`; the matrix was compensating for the read.
3. Do **not** add a userspace calibration/snapping layer for these axes; the
   vendor raw axes are already clean. Only port touch/zone snapping if a
   game needs it.
4. The **20 µs** settle is deployed with the candidate; if it causes axis
   lockstep, set `echo 3000 > .../parameters/settle_us` live and persist that.
5. Keep the pad tester and Stick Logger; remove `xtalk=1` after the read fix
   and rerun the logger to confirm.

### 9.1 Result — vendor capture is clean (2026-12-05)

GammaOS Next v1.1 Lite was flashed to eMMC and captured with `getevent` +
`adc_lx/ly/rx/ry`. Vendor axes: all ±1800, non-requested axes 0;
`RIGHT_DOWN` full (`adc_ry` −1800..0) with only a small `rx` transient;
vendor left signs match Android `ABS_X/Y`, vendor `adc_rx/ry` are opposite
`ABS_Z/RZ` (gammapad flips right); `adc_cal = [164,-28,230,-2]`, scale 2;
`remapkey_*` all zero. The hardware/vendor driver is clean; the ArchR
`xtalk=1` matrix is a mainline read-path workaround. Full data:
`GAMMAOS-STICK-CAPTURE-2026-12-05.md` and
`progress-2026-12-04/logs/gammaos-2026-12-05/`.

**Cal-override test (2026-12-05) — negative.** The fixed
`cal_x=1802 cal_y=1570 cal_rx=1828 cal_ry=1636` + `xtalk=0` did not remove the
up/left common-mode; it added offsets on clean left-down. Auto-cal is not the
root cause; the mainline read/mux path remains. Restored the previous working
Z/RZ + `xtalk=1` module/conf (`.bak-zrz-xtalk1-20261205`).

---

## 10. One-paragraph summary for the next session

> GarlicOS is the stock Unisoc 5.4.161 kernel. Its PMIC ADC conversion,
> ratios, nvmem calibration and the `singleadcjoy` axis math are equivalent to
> our 7.2 code after `scale=1`, func4 pinctrl, `<3 2 1 0>` mapping and
> inversion. The stock device exposes ABS X/Y/**Z/RZ** (ours previously RX/RY;
> the Z/RZ + 20 µs candidate is now on the card, boot test pending) and polls
> from a delayed work with a 10–20 µs settle. The stock/vendor driver also has
> `adc_cal`, `adc_lx/ly/rx/ry`, `amux_debug` and `remapkey_*` sysfs. The
> 2026-12-05 GammaOS Next v1.1 Lite capture shows the **raw vendor axes are
> clean** (all ±1800, other axes 0, right-down full) and `remapkey_*` is all
> zero; GammaOS does not need a userspace calibration for these sticks. The
> 7.2 mainline `xtalk=1` matrix was therefore masking a **mainline read/mux/
> scale** problem. Vendor capture is done; next fix the mainline read path to
> match `singleadcjoy`, remove `xtalk`, and rerun Stick Logger.
