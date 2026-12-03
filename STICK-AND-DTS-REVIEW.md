# RG405V (Unisoc T618) Arch Linux port — problem brief for external review

**Purpose:** hand this whole file to an external reviewer / AI and ask for concrete advice.
It is self-contained: all the numbers, register names, device-tree snippets and driver
behaviour we want reviewed are copied below, so the reviewer does not need the repo.

**What the project is:** an independent Arch-based Linux OS (ArchR userland, mainline
kernel 7.2.9) booting from SD on an Anbernic RG405V (Unisoc T618, 4×A75/A55, Mali-G52,
640×480 landscape DSI (panel DRM mode 480×640 portrait, rotated 90°), 256 GB card).
Factory Android on eMMC is untouched and recoverable.
The device already boots the ArchR launcher and the following work: display/rotation,
all 16 buttons + Home/Back, Wi-Fi, SSH, USB serial console, fan curve, volume/OSD,
RetroArch. **Two areas are still broken: the analog sticks and the device-tree source.**

---

## 0. TL;DR — the two questions

1. **Sticks (left and right):** all four axes respond independently, but the signal is
   **one-sided** — rest is the floor and every direction only *raises* the ADC value.
   We need to know why and how to recover a signed, centred axis.
   Two concrete suspects are in §6: the mux `EN` polarity is inverted versus the
   vendor driver, and `adc-power-ctl1` is missing from our DTS.

2. **Device tree:** there are two divergent `ums512-rg405v-touch.dts` files with
   **opposite GPIO polarity flags** and different stick settings; the one actually
   built is not tracked in git. We need a clean, authoritative node and a rule for
   the `GPIO_ACTIVE_LOW/HIGH` flags. Details in §7.

Everything else (audio DT, vendor-kernel experiment) is secondary and listed in §8.

---

## 1. Hardware / software context

| item | value |
|---|---|
| SoC | Unisoc T618 (ums512), 4×Cortex-A75 + 4×A55, Mali-G52 |
| PMIC | SC2730; ADC is `sc27xx-adc`, IIO channel `pmic_adc` channel 2 |
| Display | **640×480 landscape**; panel DRM mode 480×640 portrait, via `fbcon=rotate:1` + sway transform 90 |
| Kernel | `7.2.9-edge-sprd-ums512` (mainline-sprd tree, `github.com/thwonp/linux-mainline-sprd`) |
| Boot | boot0 open SPL → SD p1 U-Boot → p2 uImage+DTB+initrd → p3 rootfs |
| Input device | one merged evdev device `RG405V Joypad` (4 axes + 16 buttons) |
| Rootfs | ArchR-R36S 20261113 userland + compatibility overlay |

Relevant kernel modules: `rocknix_singleadc_joypad` (our out-of-tree driver),
`pwm_fan`, `sc23xx_wlan`, `panfrost`. The vendor Android used a 5.4.161 kernel and a
module called `singleadcjoy.ko`, which we extracted from `vendor_boot_a.img` and
disassembled (evidence in §Appendix C).

---

## 2. Stick hardware topology (as far as we have established)

Both analog sticks share **one** PMIC ADC channel (channel 2) behind a **4-way analog
mux**. There is no separate ADC per axis.

```
   left stick pot ─┐
   left stick pot ─┤
  right stick pot ─┼── 4:1 analog mux ── PMIC ADC ch2 (sc27xx, mV)
  right stick pot ─┘        │
                     sel_a / sel_b (ap_gpio 36 / 37)
                     en          (ap_gpio 15)
   divider power:    adc-power-en (ap_gpio 16)
                     adc-power-ctl1..4 (ap_gpio 19 / 21 / 22 / 24)
```

Notes:
- The four mux channels are the four stick axes (left X/Y, right X/Y). Axis order is
  discussed in §4.
- `adc-power-en` and `adc-power-ctl1..4` are described by the vendor as "power" lines.
  We do not know the internal schematic; empirically they gate the divider.
- There is **no L3/R3 hardware** on this unit; those pads float and were removed to
  stop phantom stick-clicks.

### 2.1 Pin table (from the factory Android DT)

| signal | controller | pin | factory flag | vendor physical level |
|---|---|---|---|---|
| `amux-a-gpios` | ap_gpio | 36 (0x24) | 0x01 = ACTIVE_LOW | raw HIGH |
| `amux-b-gpios` | ap_gpio | 37 (0x25) | 0x01 = ACTIVE_LOW | raw HIGH |
| `amux-en-gpios` | ap_gpio | 15 (0x0f) | 0x01 = ACTIVE_LOW | **raw LOW when selecting** |
| `adc-power-en-gpios` | ap_gpio | 16 (0x10) | 0x01 = ACTIVE_LOW | raw HIGH |
| `adc-power-ctl1` | ap_gpio | 19 (0x13) | 0x01 = ACTIVE_LOW | raw HIGH |
| `adc-power-ctl2` | ap_gpio | 21 (0x15) | 0x01 = ACTIVE_LOW | raw HIGH |
| `adc-power-ctl3` | ap_gpio | 22 (0x16) | 0x01 = ACTIVE_LOW | raw HIGH |
| `adc-power-ctl4` | ap_gpio | 24 (0x18) | 0x01 = ACTIVE_LOW | raw HIGH |
| SD card detect | **eic_sync** | 19 (0x13) | 0x01 = ACTIVE_LOW | input |

**Important:** the factory DT declares both `adc-power-ctl1` and the SD `cd-gpios`
with number 19, but on **different controllers**: `adc-power-ctl1` is
`ap_gpio` (phandle `0x67` = `gpio@32070000`), while `cd-gpios` is
`eic_sync` (phandle `0xff` = `gpio@320000c0`). They are not the same device node.
Whether they are the same physical pad is still unproven — see §7.3. This matters
because we omitted `ctl1` from our DTS after driving it appeared to stall the SD slot.

### 2.2 Vendor driver ground truth (from `singleadcjoy.ko`)

We disassembled the vendor module and decoded its GPIO and ADC behaviour:

- **probe:** for `adc-power-ctl1..4`, `adc-power-en`, `amux-a`, `amux-b`, `amux-en`
  (and `fan-power-en`) it calls `of_get_named_gpio_flags` + `devm_gpio_request` +
  `gpiod_direction_output_raw(desc, 1)` → every line is driven **physically HIGH**
  at probe. The DT `GPIO_ACTIVE_LOW` flags are irrelevant here because the vendor
  uses the **raw** GPIO API.
- **mux select** (`joypad_amux_select`): `gpiod_set_raw_value(en, 0)` → EN is physically
  **LOW** for every valid channel; invalid channel sets EN raw 1 (off). It does **not**
  touch the ctl lines per read — they stay high from probe.
- **select tables** (raw levels, channel 0..3):
  - `sel_a = [0, 1, 0, 1]`
  - `sel_b = [0, 0, 1, 1]`
  - i.e. channel 0=(0,0), 1=(1,0), 2=(0,1), 3=(1,1)
- **settle:** `usleep_range(10, 20)` µs after switching.
- **read:** `iio_read_channel_processed()`, then a fixed scaling:
  `value = adc_processed * 1800 * ~0.97 * per-axis-scale + per-axis-offset`,
  then subtract a per-axis calibration captured at open, apply deadzone/tuning,
  clamp, and report. (The exact magic constant in the disassembly is
  `0x724cf039`; the effective factor is close to ×0.97, and there is a per-axis
  offset term our driver does not have.)
- The vendor driver also contains `joypad2touchpanel_abs*` helpers that synthesize
  touchscreen events from stick movement for Android compatibility. These are **not**
  the normal evdev axis path, but they are where "left/right joy mode" remapping lives.

**Net physical truth table to reproduce:** `ctl1..4 = HIGH`, `power-en = HIGH`,
`amux a/b = per table`, `amux EN = LOW`. All of these are raw levels.

---

## 3. Our driver and current DTS

### 3.1 Driver pipeline (`artifacts/rocknix-joypad/rocknix-singleadc-joypad.c`)

This is the ROCKNIX `rocknix-singleadc-joypad` driver, patched by us.

- At probe it requests optional `adc-power-en`, `adc-power-ctl1..4` and asserts each
  with `gpiod_set_value_cansleep(pg, 1)`. Missing properties are skipped (a NULL guard
  added after an earlier NULL-deref panic).
- `joypad_amux_select()` sets `amux-en` to logical **1**, sets `sel_a/sel_b` from the
  vendor table, and sleeps `settle_us` (default 1000 µs).
- `joypad_adc_read()` calls `iio_read_channel_processed()`, multiplies by
  `button-adc-scale` (2).
- `joypad_adc_check()` reads axis pairs (0,1) and (2,3), subtracts a per-axis `cal`
  captured at open, applies a **radial** deadzone, applies per-direction tuning
  (`ADC_DATA_TUNING(x,p) = x*p/100`, p=400 → ×4), clamps to ±`max`, and reports.
- `cal` is also refreshed after 300 stable polls (~3 s at 10 ms) to heal baseline drift.
- Axis order is fixed in code: index 0 → `ABS_RY`, 1 → `ABS_RX`, 2 → `ABS_Y`,
  3 → `ABS_X`. A DT property `amux-channel-mapping` can permute the mux channels
  (default `{0,1,2,3}`); our DTS does **not** set it.
- Module params: `force_ch` (pin the mux to one channel), `addr_map`, `settle_us`,
  `ctl_map` (declared but currently unused).

### 3.2 The DTS that is actually built (live, untracked)

File: `linux-mainline-sprd/arch/arm64/boot/dts/sprd/ums512-rg405v-touch.dts`
(git status: untracked in the kernel tree; the wrapper repo does not track it either).

```dts
joypad_adc: joypad-adc {
    compatible = "rocknix-singleadc-joypad";
    joypad-name = "RG405V Joypad";
    joypad-product = <0x1101>;
    joypad-revision = <0x0100>;

    io-channels = <&pmic_adc 2>;
    io-channel-names = "amux_adc";

    amux-count = <4>;
    /* comments here say ACTIVE_LOW, values say ACTIVE_HIGH */
    amux-a-gpios  = <&ap_gpio 36 GPIO_ACTIVE_HIGH>;
    amux-b-gpios  = <&ap_gpio 37 GPIO_ACTIVE_HIGH>;
    amux-en-gpios = <&ap_gpio 15 GPIO_ACTIVE_HIGH>;

    adc-power-en-gpios   = <&ap_gpio 16 GPIO_ACTIVE_HIGH>;
    adc-power-ctl2-gpios = <&ap_gpio 21 GPIO_ACTIVE_HIGH>;
    adc-power-ctl3-gpios = <&ap_gpio 22 GPIO_ACTIVE_HIGH>;
    adc-power-ctl4-gpios = <&ap_gpio 24 GPIO_ACTIVE_HIGH>;
    /* ctl1 (ap_gpio 19) deliberately omitted: SD card-detect conflict */

    button-adc-scale     = <2>;
    button-adc-deadzone  = <64>;
    button-adc-fuzz      = <64>;
    button-adc-flat      = <32>;
    abs_x-p-tuning  = <400>;  abs_x-n-tuning  = <400>;
    abs_y-p-tuning  = <400>;  abs_y-n-tuning  = <400>;
    abs_rx-p-tuning = <400>;  abs_rx-n-tuning = <400>;
    abs_ry-p-tuning = <400>;  abs_ry-n-tuning = <400>;
    poll-interval = <10>;

    pinctrl-names = "default";
    pinctrl-0 = <&joypad_pins_func &joypad_pins_misc>;
    /* 16 button children omitted here */
};
```

### 3.3 The other DTS copy (tracked, older)

File: `rg405v-internals/device-tree/ums512-rg405v-touch.dts`
(tracked in the internals repo, last touched in `b1cf08d`).

```dts
joypad_adc: joypad-adc {
    compatible = "rocknix-singleadc-joypad";
    ...
    amux-a-gpios  = <&ap_gpio 36 GPIO_ACTIVE_LOW>;
    amux-b-gpios  = <&ap_gpio 37 GPIO_ACTIVE_LOW>;
    amux-en-gpios = <&ap_gpio 15 GPIO_ACTIVE_LOW>;

    /* no adc-power-ctl2/3/4 at all */

    button-adc-deadzone = <216>;
    poll-interval = <4>;
    ...
};
...
&ap_gpio {
    adc_power_en: adc-power-en {
        gpio-hog;
        gpios = <16 GPIO_ACTIVE_LOW>;
        output-low;              /* ACTIVE_LOW + output-low = physical HIGH */
        line-name = "adc-power-en";
    };
};
```

So the two copies disagree on **polarity (LOW vs HIGH)**, **whether ctl2/3/4 exist**,
**deadzone (216 vs 64)**, and **poll interval (4 vs 10)**. The internals copy powers
`adc-power-en` via a gpio-hog instead of the driver; that hog is removed in the live
copy because it conflicted with the driver request.

### 3.4 What physical levels our two configs actually produce

Because our driver uses `gpiod_set_value()` (logical, flag-aware), not raw:

| signal | vendor physical | live DTS (ACTIVE_HIGH) | older DTS (ACTIVE_LOW) |
|---|---|---|---|
| amux a/b (selected) | raw per table | **same** (value = raw) | inverted (value 1 → physical 0) |
| amux EN (valid ch) | **physical LOW** | **physical HIGH** ❌ | physical LOW ✅ |
| power-en | HIGH | HIGH ✅ | HIGH ✅ (output-low hog) |
| ctl1 | HIGH | **absent/floating** ❌ | absent |
| ctl2/3/4 | HIGH | HIGH ✅ | absent |

This is the core of the confusion: the live DTS comments describe ACTIVE_LOW
semantics, but the values are ACTIVE_HIGH; the EN line therefore goes high while the
vendor goes low, and the 4th power line is missing.

---

## 4. The left/right stick symptom

Observed on the device with `jstest`/`evtest` and the driver's own logs:

- All four axes are alive and independent: roughly **1300 events in 70 s**, ~**94 %**
  distinct values. This is not a dead channel, not a stuck axis, not a wiring break.
- **Rest = floor.** At rest each axis sits at the bottom of its observed range
  (~170–200 mV at the PMIC before `scale=2`; ~340–400 after scaling).
- Moving the stick in **one** direction raises the value; the opposite direction does
  not go below the rest value, so after `value - cal` only positive deltas appear.
- This was identical with `deadzone = 216` and `deadzone = 64`, so it is not the
  deadzone and not a software sign flip.
- Deadzone/tuning change the magnitude but not the one-sidedness.
- Recalibration on stable input (every ~3 s) re-centres the floor but does not create
  the missing negative half.

**Axis identity / L vs R:** the driver hardcodes index 0 → `ABS_RY`, 1 → `ABS_RX`,
2 → `ABS_Y`, 3 → `ABS_X`. We have not yet proven which physical stick is on which mux
channel. A possible symptom is left/right swapped or X/Y swapped. Verification:
hold only the left stick and watch which of `ABS_X/Y/RX/RY` move; repeat for the right.
The fix is either the DT `amux-channel-mapping = <...>` property or the SDL map, not a
driver change.

---

## 5. What we have tried (and what happened)

| change | result |
|---|---|
| All stick rails `ACTIVE_LOW`, driver asserts logical 1 | Buttons + 4 axes mapped; later logs report one-sided sticks. This is the config doc 29 §9 calls "working". |
| All rails `ACTIVE_HIGH` (current live) | 4 independent axes, one-sided. Comments and values now disagree. |
| Omit `adc-power-ctl1` (ap_gpio 19) to protect SD | SD slot stopped stalling; sticks still one-sided. |
| Cycle ctl lines per read (one ctl per axis) | Signal died / axes interfered. Reverted to static assertion. |
| Fix mux case order to vendor `[0,1,0,1]/[0,0,1,1]` | Axes became independent (before, they moved in lockstep). |
| Add 1 ms settle after mux switch | Stopped reading the previous channel; axes independent. |
| `deadzone` 216 vs 64 | No effect on one-sidedness. |
| Processed ADC reads (`iio_read_channel_processed`) | Required: raw reads always fail on `sc27xx-adc`. |
| Recalibrate to current value when stable ~3 s | Heals baseline drift; does not fix the missing negative half. |
| Vendor `joypad2touchpanel_abs*` synthesis | Not ported yet; it is touch-emulation code, not obviously the axis path. |
| Vendor 5.4.161 kernel + factory DT + vendor modules | Boots to a hang before userspace; no early console (gadget is userspace). Parked. |

---

## 6. Ranked hypotheses for the one-sided sticks

**H1 — `amux-en` polarity is inverted in the live DTS (most likely, one-line fix).**
The vendor drives EN physical LOW; our live DTS uses `GPIO_ACTIVE_HIGH` and the driver
writes logical 1 → physical HIGH. If the board's mux enable is active-low (as the
factory flag and our own comments say), the mux is being held disabled/floating and
the ADC only sees a leakage/unipolar path. Fix: `amux-en-gpios = <&ap_gpio 15
GPIO_ACTIVE_LOW>` and keep the driver writing 1. This exactly matches the vendor's raw
0 without touching driver code.

**H2 — missing `adc-power-ctl1` leaves one divider rail unpowered (strong).**
The vendor drives all four ctl lines HIGH. Our live DTS drives only ctl2/3/4. If ctl1
is the common supply (or one polarity) for the four dividers, omitting it makes every
axis unipolar — exactly the symptom. The "SD card-detect conflict" that motivated the
omission may be a false alarm: the factory SD `cd-gpios` is on **eic_sync 19**, a
different controller from **ap_gpio 19**. Restoring `adc-power-ctl1-gpios = <&ap_gpio
19 GPIO_ACTIVE_HIGH>` is the obvious experiment (with a quick SD read/write test after
boot).

**H3 — the ctl lines are per-direction enables, not static power.**
Doc 29 §9 claims "ctl2 shows the down deflection, ctl3 the up one" and that ctl lines
must be driven per read; the current driver comment says cycling them per read killed
the signal. If true, a static-high config can only ever produce one direction. This
needs a decisive topology test (§10, experiment B) before changing the driver.

**H4 — the sticks are genuinely unipolar resistor ladders.**
If each axis is a two-terminal variable resistor to ground with a fixed pull-up, rest
is legitimately the floor and the vendor's `joypad2touchpanel_abs*`/ladder math is
required to synthesize a centred signed axis. In that case no GPIO flag fix will help;
we must port the vendor's per-axis offset/scale/tuning path (which includes a per-axis
`offset` term our driver lacks). The vendor's normal path still does
`value - cal`, which argues the hardware *can* go both ways — so this is less likely,
but not excluded.

**H5 — ADC range / max mismatch hides the negative half.**
Our driver sets `max = (1800/2)*scale = 1800`, but a processed value of 1800 mV × scale
2 can reach 3600. Clamping at 1800 would clip one side asymmetrically. We have not
confirmed the sc27xx processed full-scale value on this board. Worth measuring, but it
would not by itself make the *raw* value one-sided.

---

## 7. Device-tree problems (independent of the stick math)

### 7.1 Two divergent DTS copies, neither authoritative in git
- **Live/build input:** `linux-mainline-sprd/arch/arm64/boot/dts/sprd/ums512-rg405v-touch.dts`
  — `git status` shows it **untracked** in the kernel tree; the wrapper repo also does
  not track it. A fresh clone cannot rebuild the DTB that is on the card.
- **Tracked/internals:** `rg405v-internals/device-tree/ums512-rg405v-touch.dts` — older,
  `ACTIVE_LOW`, deadzone 216, poll 4, no ctl2/3/4, gpio-hog for power-en.
- They differ in polarity, ctl lines, deadzone, poll interval and the power-en mechanism.

**Question:** which one should be canonical, and should the DTS live in the kernel tree
(tracked) with the internals copy removed or turned into a symlink/build input?

### 7.2 `GPIO_ACTIVE_LOW` vs `GPIO_ACTIVE_HIGH` semantics
The factory DT flags every stick line `0x01` = `GPIO_ACTIVE_LOW`. But the vendor driver
uses `gpiod_direction_output_raw(desc, 1)`, which **ignores the flag** and drives the
pad physically high. Our driver uses the logical API, so the flag *does* matter. The
live DTS mixes comments about ACTIVE_LOW with `GPIO_ACTIVE_HIGH` values.
**Question:** for a line that must be physically HIGH, is `GPIO_ACTIVE_HIGH` + logical 1
the correct modern spelling, and for EN (physically LOW) should we use
`GPIO_ACTIVE_LOW` + logical 1? (We believe yes; want confirmation.)

### 7.3 `ctl1` vs SD card detect: same pad or not?
- Factory joypad: `adc-power-ctl1 = <0x67 0x13 0x01>` → **ap_gpio** 19.
- Factory SD: `cd-gpios = <0xff 0x13 0x01>` → **eic_sync** 19.
- Our live SD node keeps `<&eic_sync 19 GPIO_ACTIVE_LOW>`.
We omitted ctl1 after driving it appeared to stall the SD slot. If these are different
pads, the stall was caused by something else (pinctrl mux, power, or a test artifact)
and ctl1 should be restored. **Question:** on ums512, can AP GPIO 19 and EIC 19 be the
same physical ball? How to prove it safely from software?

### 7.4 Pinmux ownership
The 16 button GPIOs and the stick lines are declared under `joypad_pins_func` /
`joypad_pins_misc` (`function = "func4"`, `input-enable`, `bias-pull-up = <20000>`).
The old design had a separate `gpio-keys-gamepad` node; buttons were merged into the
joypad node so SDL sees one controller. If the pinctrl group accidentally claims a
stick power pad as an input, that would also explain a one-sided signal.
**Question:** is `func4` correct for all nine pins in that group, and does
`bias-pull-up` on a power output make sense?

### 7.5 Audio DTS (separate, parked)
The sound card fails at probe:
`sprd-audio-card ... get dai name for 'cpu' failed (-517)` on `dai-link@16`.
`sprd-sound-fe-be.dtsi` declares FE DAIs up to index 25 (`FE_DUMP`, `FE_BTCAP_*`, ...),
but this kernel's `vbc-v4-dsp.c` registers only 4. `dai-link@11` was already dropped;
links 16+ still reference missing `sprd_fe_dai 16..25`.
**Question:** is the right fix to delete every `dai-link` whose `cpu.sound-dai` index
is ≥4, or to patch the card parser to skip a failing link (and is that safe for
DPCM/FE-BE routing)?

---

## 8. Other open port issues (lower priority)

1. **Vendor kernel experiment hangs.** We staged `vendor5` on p2: vendor 5.4.161
   `Image` + factory DT + a minimal initramfs that insmods the vendor `modules.load`,
   mounts `/dev/mmcblk0p3`, `pivot_root`, execs `/sbin/init`. It hangs before the USB
   gadget appears (the gadget is userspace, so there are no logs). A serial console
   that exists before userspace is needed. This path is only interesting because the
   vendor kernel has the working stick maths.
2. **Card currently defaults to the `vendor5` entry** (not booting); the operational
   fix is `default base618` in p2 `extlinux.conf`. This is not a design question.
3. **TL2 button flicker** (small pull-up issue on AP GPIO 3); cosmetic.
4. **Wi-Fi/SSH quirks** are solved (iw + wpa_supplicant + udhcpc; `ssh.enabled=1` in
   ArchR's `system.cfg`). No advice needed.

---

## 9. What we want from the reviewer

Please answer these specifically:

1. Given the vendor truth table (`ctl1..4/power-en/a/b = raw HIGH`, `EN = raw LOW`,
   `sel_a/b` tables, processed ADC, `value - cal`), what is the most likely reason our
   axes are one-sided?
2. For our logical-API driver, give the exact `GPIO_ACTIVE_*` flag + logical value for
   each of `amux-a`, `amux-b`, `amux-en`, `adc-power-en`, `adc-power-ctl1..4` so that
   the physical levels match the vendor.
3. Is omitting `adc-power-ctl1` a plausible cause of a global unipolar signal? If yes,
   what is the safest way to restore it without breaking SD card detect?
4. Are ap_gpio 19 and eic_sync 19 the same physical pad on ums512? How can we prove it
   with software (pinctrl debugfs, reading `cd` while toggling, etc.)?
5. Could the radial deadzone + `value - cal` + per-direction tuning pipeline itself
   produce a one-sided result if `cal` is captured at the floor? If so, what is the
   correct calibration sequence for a unipolar or offset ladder?
6. What is the correct axis order for the RG405V (which mux channel is left X/Y vs
   right X/Y), and should we use `amux-channel-mapping` or SDL remap?
7. For the DTS: should the canonical file live in the kernel tree, and what is the
   minimal clean node (flags, ctl lines, deadzone, poll, pinctrl) you would use?
8. Audio: is trimming FE links ≥4 the right fix, or should the card parser tolerate
   missing FE DAIs?

---

## 10. Decisive experiments we can run (please prioritise)

**A. EN polarity flip (5 minutes).**
Change only `amux-en-gpios` to `GPIO_ACTIVE_LOW`, rebuild DTB, boot, capture the four
axes. If the signal becomes two-sided, H1 is confirmed.

**B. ctl topology matrix (30 minutes).**
With the driver's `force_ch` module parameter pinning one mux channel, use a small
script to drive `adc-power-ctl1..4` to all 16 combinations (via `/sys/class/gpio` or a
test patch) and record the processed ADC value while holding the stick in each
direction. This tells us whether ctl lines are per-axis, per-direction, or a common
rail. It also tells us which combinations give a centred value.

**C. ctl1 restore + SD test (10 minutes).**
Add `adc-power-ctl1-gpios`, boot, verify `dmesg` has no SD errors, run a read/write
test on the card (or simply confirm the rootfs stays mounted), and capture the sticks.

**D. Axis identity (5 minutes).**
Hold only the left stick, then only the right, and log which of `ABS_X/Y/RX/RY` move.

**E. ADC full-scale (5 minutes).**
Read `iio:deviceX/in_voltage2_raw` / `_scale` and confirm whether processed values can
exceed 1800 mV; compare with our `max = 1800` clamp.

---

## Appendix A — exact live joypad node (axes only)

```dts
/ {
    joypad_adc: joypad-adc {
        compatible = "rocknix-singleadc-joypad";
        joypad-name = "RG405V Joypad";
        joypad-product = <0x1101>;
        joypad-revision = <0x0100>;
        io-channels = <&pmic_adc 2>;
        io-channel-names = "amux_adc";
        amux-count = <4>;
        amux-a-gpios = <&ap_gpio 36 GPIO_ACTIVE_HIGH>;
        amux-b-gpios = <&ap_gpio 37 GPIO_ACTIVE_HIGH>;
        amux-en-gpios = <&ap_gpio 15 GPIO_ACTIVE_HIGH>;
        adc-power-en-gpios = <&ap_gpio 16 GPIO_ACTIVE_HIGH>;
        adc-power-ctl2-gpios = <&ap_gpio 21 GPIO_ACTIVE_HIGH>;
        adc-power-ctl3-gpios = <&ap_gpio 22 GPIO_ACTIVE_HIGH>;
        adc-power-ctl4-gpios = <&ap_gpio 24 GPIO_ACTIVE_HIGH>;
        button-adc-scale = <2>;
        button-adc-deadzone = <64>;
        button-adc-fuzz = <64>;
        button-adc-flat = <32>;
        abs_x-p-tuning = <400>;  abs_x-n-tuning = <400>;
        abs_y-p-tuning = <400>;  abs_y-n-tuning = <400>;
        abs_rx-p-tuning = <400>; abs_rx-n-tuning = <400>;
        abs_ry-p-tuning = <400>; abs_ry-n-tuning = <400>;
        poll-interval = <10>;
        pinctrl-names = "default";
        pinctrl-0 = <&joypad_pins_func &joypad_pins_misc>;
    };
};
```

The 16 button children (`btn-dpad-*`, `btn-a/b/x/y`, `btn-tl/tr/tl2/tr2`,
`btn-select`, `btn-start`, `btn-back`, `btn-home`) are present and working;
they are omitted only for brevity.

## Appendix B — driver excerpts (the parts under review)

```c
/* mux select: the EN line is written logical 1 */
static int joypad_amux_select(struct analog_mux *amux, int channel)
{
    if (force_ch >= 0 && force_ch < 4)
        channel = force_ch;
    if (addr_map >= 0)
        channel = (addr_map >> (channel * 4)) & 0xf;

    if (amux->en_gpio != NULL)
        gpiod_set_value_cansleep(amux->en_gpio, 1);

    switch (channel) {
    case 0: gpiod_set_value_cansleep(amux->sel_a_gpio, 0);
            gpiod_set_value_cansleep(amux->sel_b_gpio, 0); break;
    case 1: gpiod_set_value_cansleep(amux->sel_a_gpio, 1);
            gpiod_set_value_cansleep(amux->sel_b_gpio, 0); break;
    case 2: gpiod_set_value_cansleep(amux->sel_a_gpio, 0);
            gpiod_set_value_cansleep(amux->sel_b_gpio, 1); break;
    case 3: gpiod_set_value_cansleep(amux->sel_a_gpio, 1);
            gpiod_set_value_cansleep(amux->sel_b_gpio, 1); break;
    default:
        if (amux->en_gpio != NULL)
            gpiod_set_value_cansleep(amux->en_gpio, 0);
        return -1;
    }
    if (settle_us)
        usleep_range(settle_us, settle_us + 50);
    return 0;
}

/* read: processed mV, times scale; no per-axis offset */
static int joypad_adc_read(struct analog_mux *amux, struct bt_adc *adc)
{
    int value;
    if (joypad_amux_select(amux, adc->amux_ch))
        return 0;
    if (iio_read_channel_processed(amux->iio_ch, &value) < 0)
        return 0;
    value *= adc->scale;
    return value;
}

/* report path: subtract cal, radial deadzone, tuning, clamp */
adcx->value = joypad_adc_read(...) - adcx->cal;
adcy->value = joypad_adc_read(...) - adcy->cal;
mag = int_sqrt(adcx->value * adcx->value + adcy->value * adcy->value);
if (mag <= deadzone) { adcx->value = adcy->value = 0; }
else {
    adcx->value = (((max * adcx->value) / mag) * (mag - deadzone)) / (max - deadzone);
    adcy->value = (((max * adcy->value) / mag) * (mag - deadzone)) / (max - deadzone);
}
/* tuning_p/n: x = (x * 400) / 100  -> x*4 */
/* clamp to [-max, +max], max = (1800/2) * scale = 1800 */
```

Probe asserts the optional power lines:

```c
static const char * const power_ids[] = {
    "adc-power-en", "adc-power-ctl1", "adc-power-ctl2",
    "adc-power-ctl3", "adc-power-ctl4",
};
for (i = 0; i < ARRAY_SIZE(power_ids); i++) {
    pg = devm_gpiod_get_optional(dev, power_ids[i], GPIOD_OUT_HIGH);
    if (IS_ERR(pg)) return PTR_ERR(pg);
    if (!pg) continue;              /* absent property */
    gpiod_set_value_cansleep(pg, 1);
}
```

## Appendix C — vendor disassembly evidence

`singleadcjoy.ko` (aarch64, not stripped), extracted from `vendor_boot_a.img`
(VNDRBOOT v4 → legacy-LZ4 → cpio). Relevant symbols:

```
0x1784  joypad2touchpanel_abs_ext
0x1cf4  joypad2touchpanel_abs
0x1f1c  joypad2touchpanel_abs_z_ext
0x2494  joypad2touchpanel_abs_z_mode2
0x25f4  joypad2touchpanel_abs_z
0x2880  tenpad2touchpanel_abs
0x29fc  keypad2touchpanel_abs
0x3874  joypad_probe
0x4d38  joypad_amux_select
0x4de4  joypad_adc_check
0x5344  joypad_gpio_check
```

`joypad_amux_select` decoded:

```
gpiod_set_raw_value(gpio_to_desc(en), 0);          // EN physically LOW
sel_a = rodata[0x1208 + ch*4] = {0,1,0,1};
sel_b = rodata[0x11f8 + ch*4] = {0,0,1,1};
gpiod_set_raw_value(gpio_to_desc(a), sel_a);
gpiod_set_raw_value(gpio_to_desc(b), sel_b);
usleep_range(10, 20);
// invalid ch: gpiod_set_raw_value(en, 1), return -1
```

`joypad_probe` calls `of_get_named_gpio_flags` + `gpiod_direction_output_raw(desc, 1)`
for the five power lines, both mux selects, EN, and `fan-power-en` (ap_gpio 139).

`joypad_adc_check` per axis (abridged):

```
joypad_amux_select(amux, adc->amux_ch);
iio_read_channel_processed(amux->iio_ch, &value);
value = value * 1800 * 0x724cf039 >> ...;   // ~*0.97
value = value * adc->scale + adc->offset;   // our driver has no offset
value -= adc->cal;
if (deadzone && abs(value) < deadzone) value = 0;
else if (value > 0) value = value * value / (value - deadzone);
     else           value = ...
if (tuning_n && value < 0) value = value * tuning_n / 100;
if (tuning_p && value > 0) value = value * tuning_p / 100;
clamp(value, adc->min, adc->max);
input_event(input, EV_ABS, adc->report_type, value);
```

(FE note: the touch-emulation calls `joypad2touchpanel_abs*` write to `gts_dev`,
the Goodix touchscreen device, for Android touch compatibility. They are not the
normal evdev axis report.)

## Appendix D — device-side commands we use

```sh
# merged controller (4 axes, 16 buttons)
jstest /dev/input/eventX
evtest /dev/input/eventX

# confirm what the kernel parsed from the DT
dtc -I fs -O dts /proc/device-tree 2>/dev/null | less
cat /proc/device-tree/joypad-adc/amux-en-gpios      # phandle, pin, flags

# IIO channel
ls /sys/bus/iio/devices/iio:device*/in_voltage2_*
cat /sys/bus/iio/devices/iio:device*/in_voltage2_raw
cat /sys/bus/iio/devices/iio:device*/in_voltage2_scale

# driver module params (for experiments)
cat /sys/module/rocknix_singleadc_joypad/parameters/*
# force_ch=0..3 pins the mux; settle_us, addr_map

# GPIO state (after exporting / with debugfs)
cat /sys/kernel/debug/gpio
```

## Appendix E — repo state (for context, not needed to answer)

- `~/Andr36oid/rg405v-kernel/` — wrapper repo (builders, overlay, driver source,
  vendor module + notes). Nested `linux-mainline-sprd/` is a separate clone of
  `github.com/thwonp/linux-mainline-sprd`; the live DTS there is **untracked**.
- `~/Andr36oid/rg405v-internals/` — docs, device-tree copy, recon dumps.
  `29-phase1-backup-and-r36s-port.md` §8–§11 is the live debugging log;
  `HANDOFF-ARCH-2026-12-03.md` is the compaction handoff.
- `artifacts/vendor-singleadcjoy/NOTES.md` — decoded vendor truth table.
- `artifacts/rocknix-joypad/rocknix-singleadc-joypad.c` — our driver.
- `artifacts/archr-port/sdl-rg405v-joypad.map` — SDL mapping for the merged device.

**Bottom line for the reviewer:** the sticks are electrically alive but unipolar;
the two most suspicious differences from the vendor are the inverted mux-EN physical
level and the missing `adc-power-ctl1`. The device tree itself is in two contradictory
copies and the built one is untracked. Please tell us which experiment to run first and
what the clean DTS should look like.
