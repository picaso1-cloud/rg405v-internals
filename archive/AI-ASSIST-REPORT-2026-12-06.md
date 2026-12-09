# RG405V ArchR 7.2 mainline gamepad — technical report for AI assistance

**Date:** 2026-12-06  
**Device:** Anbernic RG405V (Unisoc T618 / ums512, SC2730 PMIC, 4 GB RAM, 640×480)  
**OS under test:** ArchR (ROCKNIX-based) on SD, Linux `7.2.9-edge-sprd-ums512`  
**Secondary OS:** GammaOS Next v1.1 Lite (Android 14) on eMMC, used only to capture vendor behavior  
**Goal:** working left/right analog sticks on the ArchR Linux port. Buttons already work.

---

## 1. TL;DR

The RG405V hardware and the vendor 5.4 Android input stack are clean. The ArchR 7.2 mainline joystick path cross-couples the right-Y axis into the left-Y axis. This is visible **before** the 4×4 correction matrix, at the raw/scaled ADC level.

A whole-driver port of the local `rg-rotate` 7.1 `rocknix-singleadc-joypad` driver **hangs at boot** on this 7.2/SC2730 target. A clean DTB with `amux-channel-mapping` removed plus the old driver makes all four axes follow the left stick, so that test is invalid: the old driver requires the mapping.

The remaining work is a narrow kernel read-path comparison, not more matrix tuning. The most useful help would be identifying a 5.4→7.2 difference in `sc27xx_adc` channel switching, or a known T618/SC2730 mainline fix.

---

## 2. Current working state

| Item | Value |
|---|---|
| ArchR kernel | `7.2.9-edge-sprd-ums512 #40` |
| Working DTB | `5c98b9266956dc64210640f9cfce8480ab2ddfa311b3a555dcdeb22e14655ed8` |
| Working module | `4ea8aa305a6fd057b3712e4e6cd5adc6aa58aebbbd640ea0b3a2f8407923a504` |
| Live parameters | `xtalk=1`, `settle_us=20`, `recal_disable=1`, `force_ch=-1` |
| Input device | `RG405V Joypad`, `js0 event4`, `ABS=27` (X/Y/Z/RZ) |
| Fan | userspace GPIO 779 + PWM0, 55/47 °C hysteresis, service active |
| Clean source build | `f1a63383...` (processed reads restored); **not deployed** |
| Clean DTB | `9ea56cec...` (no `amux-channel-mapping`); hangs/invalid with old driver |
| Clean driver | `2006b7fb...`; hangs at boot; **do not install** |

The device is usable now with `xtalk=1`. The matrix hides part of the problem but causes its own cross-coupling.

---

## 3. Symptom

With `xtalk=0` (no correction matrix):

- Right stick up is clean until roughly `-32313`; at the top of the range the **left pointer goes wild**.
- Right stick down flickers/vibrates on the right side only; left stays still.
- Left stick works, but with `xtalk=1` the matrix mixes left/right behavior.

Axis mapping is confirmed by the user and by captures:

- `a0` = left X, `a1` = left Y
- `a2` = right X, `a3` = right Y
- Right-positive on `a0/a2`; up-negative/down-positive on `a1/a3`

This is not a swapped-stick wiring problem.

---

## 4. Evidence that the hardware/vendor path is clean

GammaOS Next v1.1 Lite (Android 14, vendor 5.4 kernel) was captured with `getevent` + vendor sysfs:

- Vendor `adc_lx/ly/rx/ry` reached ±1800 on the requested axis.
- Non-requested axes stayed at 0.
- Right-down reached full range.
- Vendor `remapkey_*` were all zero; no userspace calibration/snap layer.
- Vendor `adc_cal` is dynamic: observed `[180,-16,234,24]` and earlier `[164,-28,230,-2]`; scale 2.
- Vendor `sc27xx_adc.ko` (5.4.161) read path is essentially the same as mainline: same processed read, same channel/scale writes.
- Vendor `singleadcjoy.ko` uses **one** `iio_read_channel_processed()` call inside `joypad_adc_check`, looped over the axes. It is not “one channel per poll”.
- Vendor live DT node `/sys/firmware/devicetree/base/singleadc-joypad`:
  - `amux-a-gpios` = GPIO36
  - `amux-b-gpios` = GPIO37
  - `amux-en-gpios` = GPIO15
  - `adc-power-ctl1..4` = GPIO19/21/22/24
  - **no `amux-channel-mapping` property**
- The vendor driver has its own fixed channel table, which is why its DT does not need the mapping property.

The FDT pulled with `adb exec-out cat /sys/firmware/fdt` was malformed (`dtc: String offset overruns string table`); ignore that file. The live DT node is reliable.

---

## 5. Mainline evidence of cross-coupling

With the old DTB (correct mapping) and `xtalk=0`:

- Right-Y `a3` scaled range: `1818..2498`
- Left-Y `a1` scaled range: `1604..2694`
- At `a3` minimum, `a1=1618`; at `a3` maximum, `a1=2600`

So `a1` moves when only `a3` moves, before any matrix. This is the core finding.

A pinned-channel test (`force_ch`, 50 ms per channel) was clean. The normal per-poll mux switching at 20 ms, 50 ms, and 100 ms still cross-coupled. A 50 ms GPIO trace showed:

- `amux-en` (global GPIO 655) asserted every poll
- `amux-a`/`amux-b` (676/677) changed every poll
- power lines 16/19/21/22/24 stayed stable
- measured poll period ~50.4–52.0 ms, not 4 ms

So the failure is after mux select, in ADC conversion/read or reporting, not a simple settling delay.

A separate clean-DTB/no-mapping test with the old driver made **all four axes** follow the left stick:

- a0 852..1472
- a1 948..1496
- a2 174..1456
- a3 221..1613

This is the old driver reading the same/default channel when mapping is absent. It is not evidence that mapping causes the real cross. The old driver requires `amux-channel-mapping`.

---

## 6. What has been tried

| Change | Result |
|---|---|
| Force AMUX/power pads to func4 via pinctrl | Fixed stuck mux; necessary |
| ADC `scale=1` + DTS scale 2 | Matches vendor; necessary |
| DTS mapping `<3 2 1 0>` + all inversions | Correct mapping; keep |
| 4×4 `xtalk` matrix | Masks up/left, adds left/right coupling; band-aid |
| `recal_disable=1` | Stops max-hold re-centering; keep |
| `settle_us=3000`, `50000`, `100000` | No fix |
| Vendor-style `cal_*` override | Worse; removed |
| Raw `iio_read_channel_raw()` | Hangs SC2730; read errors flood |
| Whole clean `rg-rotate` driver | Hangs at boot; restored |
| Clean DTB without mapping + old driver | All axes read one channel; invalid test |
| 2×2 per-stick matrix | Built module read all zeros; invalid |
| Whole-driver swaps | Two boot hangs; stop |

The current source has processed reads restored. The deployed binary is still the old `4ea8` module.

---

## 7. Relevant code

### Mainline joystick driver

`rg405v-kernel/artifacts/rocknix-joypad/rocknix-singleadc-joypad.c`

- `joypad_amux_select()` around line 366
- `joypad_adc_read()` around line 430
- `joypad_adc_check()` around line 576
- `amux-channel-mapping` parsed around line 903
- `adc->amux_ch` assigned around line 994

Simplified read path:

```c
static int joypad_adc_read(struct analog_mux *amux, struct bt_adc *adc)
{
    if (joypad_amux_select(amux, adc->amux_ch))
        return 0;

    if (discard_first) {
        int discard;
        if (iio_read_channel_processed(amux->iio_ch, &discard) < 0)
            return 0;
    }

    for (i = 0; i < want; i++) {
        int sample;
        if (iio_read_channel_processed(amux->iio_ch, &sample) < 0)
            break;
        value += sample;
        n++;
    }
    processed = value / n;
    value = processed * adc->scale;
    return value;
}
```

### Clean reference driver

`rg-rotate-linux/src/linux-7-1-sprd/drivers/input/joystick/rocknix-singleadc-joypad.c`

- Uses `iio_read_channel_raw()` + `* adc->scale`
- `joypad_amux_select`: case0 1,1; case1 1,0; case2 0,1; case3 0,0
- `usleep_range(10,20)`
- `input_setup_polling`, no xtalk/recal
- This whole driver hangs on our 7.2 target

### Vendor module

`rg405v-kernel/artifacts/vendor-singleadcjoy/singleadcjoy.ko` (5.4, not stripped)

- Source path in strings: `.../bsp/modules/kernel5.4/input/misc/joystick/singleadcjoy/polldev.c`
- `joypad_amux_select`: `gpiod_set_raw_value(en,0)`, then sel table, `usleep_range(10,20)`
- `joypad_adc_check`: one `iio_read_channel_processed` in a loop; per-axis select/read/cal/deadzone/tuning; **no xtalk**
- Vendor `sc27xx_adc.ko` pulled from live GammaOS eMMC: `rg405v-kernel/artifacts/vendor-singleadcjoy/sc27xx_adc-pulled-20261206.ko`, 36.0 KiB, SHA256 `82833cf3480e38c206a6ee32cb95853208cdeb0196c9928ce7c6d4ba15ce0891`, **stripped**. The earlier `5d7b3a77...` copy was not saved locally.
- Vendor `singleadcjoy.ko` pulled stripped copy: `singleadcjoy-pulled-20261206.ko`, SHA256 `4b01e02cc2806c2ea0d636d17df6ded3f4f4a33788d06135de2a5333e0066d31`; the not-stripped `singleadcjoy.ko` remains the better disassembly copy.

---

## 8. Ranked hypotheses

> **Plan A result (2026-12-06, supersedes hypothesis 1 below).**
>
> Vendor 5.4 source is present at `rg-rotate-linux/vendor/linux-kernel-5-4-ums512/drivers/iio/adc/sc27xx_adc.c`. Its `sc27xx_adc_read()` is functionally the same as 7.2: same EN, INT_CLR, channel/scale config, 12-bit single run, IRQ_RAW poll, DATA read, EN clear. The diffs are only `regmap_update_bits` vs `set_bits/clear_bits`, a suspend check, and an extra read error check — nothing that changes channel selection or stale-sample behavior.
>
> Vendor `singleadcjoy` `joypad_amux_select` rodata tables decoded:
> - `.rodata+0x11f8` = sel_b `[0, 0, 1, 1]`
> - `.rodata+0x1208` = sel_a `[0, 1, 0, 1]`
>
> Our old driver's switch is case0 0/0, case1 1/0, case2 0/1, case3 1/1 — **an exact match**. The vendor driver does not use a global 4x4 matrix, and our channel mapping is not inverted.
>
> Therefore hypothesis 1 is **disproved**: the difference is not the ADC read function or the AMUX channel table. The remaining board-level difference is the `adc-power-ctl1..4` pins (vendor driver does not touch them; our driver requests them and holds them high) and/or the vendor probe/`joypad_adc_check` setup. Next test is a minimal old-driver build with those CTL lines left low/not requested.

1. **Mainline `sc27xx_adc` channel-switch/stale-sample bug (highest).** The cross is already present in the value returned by `iio_read_channel_processed()` for the left-Y channel while only right-Y moves. That strongly suggests the ADC driver is returning data from the previous/wrong channel or a stale conversion after the AMUX switch. The high-level 5.4 and 7.2 APIs look similar; the difference is likely in channel enable/config, conversion start, IRQ/ready handling, or locking.
2. **AMUX select/power ordering.** `amux-en` and `sel_a/b` may not match the vendor raw sequence; the vendor uses raw `en=0`, ours uses an active-low descriptor. A 50 ms trace looked correct, but the ADC may sample the previous channel.
3. **Joystick calculation/reporting.** Less likely for `a1` moving at `processed` level, but the old driver’s per-axis `cal/tuning` may still contribute.
4. **Calibration.** Vendor `adc_cal` is dynamic; ours was a fixed override and was rejected. Could be a small part, not the main cross.
5. **DTS channel mapping.** Confirmed correct; the no-mapping test is invalid. Do not chase this.

---

## 9. Specific questions for an AI/chatbot

1. Compare Linux 5.4 `drivers/iio/adc/sc27xx_adc.c` with 7.2 mainline. Are there commits changing channel enable, channel config, conversion start, or stale-sample handling for SC2730/SC27xx?
2. In `sc27xx_adc_read()`, does `iio_read_channel_processed()` after an AMUX channel change require a dummy read, a delay, or an explicit channel reconfiguration that the vendor 5.4 driver does differently?
3. Why would `force_ch` (one pinned channel) be clean while normal per-poll AMUX switching cross-couples, even with 50–100 ms settle?
4. Does the mainline `rocknix-singleadc-joypad` read all four axes in one poll and then report them, while the vendor reads/settles/reports one axis at a time? Could the old driver’s report order matter?
5. What is the correct minimal test to distinguish “stale ADC sample” from “AMUX select wrong” from “joystick math wrong” without another whole-driver swap?
   - Proposed low-risk instrumentation: add a `kprobe`/`ftrace` event on `sc27xx_adc_read()` (or one temporary `pr_info`) that logs the requested channel and the returned value. If the ADC returns a changing value for the left-Y channel while only right-Y moves, the ADC/mux path is confirmed; if the ADC value is flat and the joystick output moves, the bug is in `joypad_adc_check()`/reporting.
6. Is `adc-joystick` + `iio-mux`/`gpio-mux` on SC2730 a viable clean replacement, and what DTS/power/enable pieces would it need?
   - This would require an `iio-mux` node modelling the external 4:1 analog mux, plus `mux-controls`, `adc-joystick` `io-channels`/`abs-range`, and the existing enable/power regulators. It is a larger architectural change, but cleaner than carrying the old driver’s matrix.
7. Are there known RG405V/T618/ums512 mainline input patches in ROCKNIX, Batocera, postmarketOS, or mainline that address this exact cross-coupling?

---

## 10. Suggested narrow diff plan

1. Disassemble vendor `sc27xx_adc.ko` and `singleadcjoy.ko`; extract `sc27xx_adc_read`, `joypad_adc_check`, `joypad_amux_select`.
2. Diff against mainline `drivers/iio/adc/sc27xx_adc.c` and the old joystick driver.
3. Look specifically for:
   - channel enable/config order
   - dummy read or delay
   - `amux-en` raw vs logical polarity
   - per-axis select/read/report order
4. Make one minimal change, test one axis pair, revert if no improvement.
5. Timebox: if no clear difference, switch to vendor 5.4/GarlicOS rather than continue matrix tuning.

### 10.1 Specific instrumentation patch

Before changing the joystick driver again, instrument the ADC boundary:

- Add a temporary `kprobe` or `pr_info` in `sc27xx_adc_read()` that logs `channel`, the raw/processed return, and the conversion status.
- Run the right-Y-only movement test with `xtalk=0` while capturing the trace.
- If the left-Y ADC request returns a changing value, the fault is inside `sc27xx_adc`/AMUX; stop looking at the joystick math.
- If the left-Y ADC request is flat, the fault is in `joypad_adc_check()`/axis indexing/reporting; instrument that path instead.
- Revert the instrumentation immediately after the test; do not ship debug logging.

---

## 11. Copy-paste prompt for chatbots

```text
I need help debugging an analog-stick cross-coupling bug in a Linux 7.2 mainline port for an Anbernic RG405V (Unisoc T618/ums512, SC2730 PMIC). The vendor Android 5.4 stack is clean; the mainline 7.2 stack is not.

Symptom: with the correction matrix disabled, moving only the right Y axis changes the left Y reading at the raw/scaled ADC level. Right-up near the rail makes the left pointer go wild; right-down flickers.

Measured with xtalk=0:
- right-Y a3 scaled: 1818..2498
- left-Y a1 scaled: 1604..2694
- at a3 min, a1=1618; at a3 max, a1=2600

A pinned-channel test (force_ch, 50 ms per channel) is clean. Normal per-poll AMUX switching at 20/50/100 ms still cross-couples. A GPIO trace shows amux-en and amux-a/b changing each poll, power lines stable, ~50 ms period.

Vendor 5.4 evidence:
- sc27xx_adc.ko read path looks similar to mainline
- singleadcjoy.ko uses one iio_read_channel_processed in joypad_adc_check, looped over axes
- vendor DT node has no amux-channel-mapping; the vendor driver uses a fixed table
- vendor adc_cal is dynamic: [180,-16,234,24] / [164,-28,230,-2], scale 2

Mainline driver: rg405v-kernel/artifacts/rocknix-joypad/rocknix-singleadc-joypad.c
- joypad_amux_select around line 366
- joypad_adc_read around line 430
- joypad_adc_check around line 576
- uses iio_read_channel_processed + scale
- DTS mapping is <3 2 1 0> and is required by the old driver

The whole clean rg-rotate 7.1 driver hangs at boot; clean DTB without mapping makes all four axes read one channel, so those tests are invalid.

Specific next test: instrument sc27xx_adc_read() with kprobe/ftrace (or one temporary pr_info) to log the requested channel and returned value while only right-Y moves. If the left-Y ADC request returns a changing value, the ADC/AMUX path is confirmed; if it stays flat, the joystick reporting path is confirmed.

Please:
1. compare 5.4 sc27xx_adc with 7.2 mainline for channel-switch/stale-sample bugs;
2. explain why force_ch is clean but normal switching cross-couples even with 50–100 ms settle;
3. identify the minimal next test or patch;
4. check for known RG405V/T618/SC2730 mainline input fixes;
5. do not suggest another 4x4 matrix or another whole-driver swap.
```

---

## 12. Artifacts

- `rg405v-kernel/artifacts/rocknix-joypad/rocknix-singleadc-joypad.c`
- `rg405v-kernel/artifacts/rocknix-joypad-clean/rocknix-singleadc-joypad.c`
- `rg405v-kernel/artifacts/vendor-singleadcjoy/singleadcjoy.ko` (not stripped) and `singleadcjoy-pulled-20261206.ko` (stripped).
- `rg405v-kernel/artifacts/vendor-singleadcjoy/sc27xx_adc-pulled-20261206.ko` (stripped, SHA256 `82833cf3...`). `vendor_custom.img` has `/lib/modules -> /vendor_dlkm/lib/modules`; `vendor_dlkm` is a separate eMMC partition and is not in the extracted `flash/` images, so the module was pulled from the live GammaOS eMMC.
- `rg405v-gammaos/` extracted GammaOS images
- `rg405v-internals/progress-2026-12-04/` logs, tools, DTS/module snapshots
- `rg405v-internals/KERNEL-COMPARE-GAMEPAD-2026-12-04.md`
- `rg405v-internals/GAMMAOS-STICK-CAPTURE-2026-12-05.md`
- `rg405v-internals/CLEAN-PORT-FAIL-2026-12-06.md`
- `rg405v-internals/STICKLOG-REFINEMENT-2026-12-06.md`

No credentials or device serial numbers are included in this report.

---

## RESOLUTION — 2026-12-08 evening (supersedes the open questions above)

The sticks are FIXED and verified on hardware. Three independent causes were found; all three needed fixing.

### 1. ADI write race (kernel transport) — kernel #5
- `spi-sprd-adi.c` (7.2) dropped the 5.4 post-write FIFO-drain sync; CH_CFG/CHN_RUN writes raced. Patched: poll `REG_ADI_ARM_FIFO_STS` (0x30) bit31 after each `sprd_adi_write()` (commit `7b829ce8f`). `CONFIG_SPI_SPRD_ADI=y` builtin → full Image rebuild (recipe: extract-ikconfig from deployed Image, disable CONFIG_LOGO, hide `.git` during build → vermagic clean, Image = 41,503,232 bytes = exact deployed size). Deployed p2 `Image.uimg`, backup `Image.uimg.bak-prerace-20261207`. Kernel `7.2.9-edge-sprd-ums512` #5 boots.

### 2. Regulator cutoff (~30 s after boot) — extlinux flag
- `regulator_init_complete()` was disabling unconsumed rails (vddldo0 2.8 V, vddldo1 3.3 V, vdd18_dcxo — no DT consumers) → stick pads died/blended shortly after boot. Fix: `regulator_ignore_unused` appended to extlinux.conf cmdline. Proven on fresh card: raw ADC during right-up holds FLAT (victims ±5 mV vs rest), vs 1200–1360 mV drag the day before; reproducible across 2 boots. Cannot A/B live (regulator sysfs read-only) — flag-only test.

### 3. Residual analog injection — coupling matrix in module
- High wipers still drag victims at raw level on some boots; handled in `rocknix-singleadc-joypad.c` by a measured 4x4 permille coupling matrix `inj_f` (RY→LX 710, RY→LY 820, RY→RX 570, LY→RY 690, LY→LX 310, LY→RX 140; X-deviator rows zeroed) + inverse solve `true = rest + (read − rest − f·(held − rest)) / (1 − f)`; `inject_k=1` = matrix mode, `inject_thresh=1400`. Hard-left holds (max-left both sticks) verified clean; `inject_fires` unchanged.

### Fresh-card deployment (user's daily card)
- clean618 = ALARM rootfs + kernel #5 + matrix module + `regulator_ignore_unused`. Guided tester `/usr/bin/sticktest` (labels CH0=RY CH1=RX CH2=LY CH3=LX): 7/8 PASS (missed round; right-up covered by dedicated holds). iwd crypto fixed by building `algif_hash.ko`/`algif_skcipher.ko` (`CONFIG_CRYPTO_USER_API_{HASH,SKCIPHER}` modules); sshd `PermitRootLogin yes` via `sshd_config.d/10-rootpw.conf`; `25-wlan.network` for wlan0 DHCP.

### EmulationStation (ES-DE 4.0.0-alpha r53)
- Built **with `-DGLES=ON`** (NOT -DUSE_OPENGLES — that flag does nothing; CMakeLists.txt:296-299). FreeImage 3.18.0 built from AUR PKGBUILD (unbundle + libraw 0.20/0.21 patches; `> PluginG3.cpp`, `> JPEGTransform.cpp`). libgit2 + bluez needed at cmake. Khronos GLES1 headers dropped into /usr/include/GLES (SDL_opengles.h pulls gl.h).
- EGL_BAD_MATCH under kmsdrm = GBM opened on card0 (display-only); card1 = panfrost render node. Final stack: **sway** (`output DSI-1 transform normal` — kernel panel scans out landscape-corrected) + `exec es-de --force-kiosk --screenrotate 90` (ES-DE renders 640x480 contents into the native 480x640 window). `--screenrotate` takes degrees [0,90,180,270]; `--screenwidth/--screenheight` do not exist in 4.0.
- `rg405v-es.service` (User=root + HOME/XDG_CONFIG_HOME env mandatory, Requires=seatd, Restart=always, WantedBy=multi-user.target) **enabled; autostart verified by real reboot** (es-de running, uptime 8 min). Ports installed: Controller Tester (padtest) + Stick Logger (padtest_logger) with gamelist.xml; input mapped by user via ES-DE wizard (`/root/ES-DE/settings/es_input.xml`).

### Fan — done
- `/usr/bin/rg405v-fanctl` + `rg405v-fan.service`: GPIO 779 + `pwm0` (period 40000), ON 55 °C / OFF 47 °C hysteresis, 5 s poll, 30 s min dwell. **Real-heat PASS during ES-DE build load: ON at 56 °C 14:45, OFF at 43 °C 14:55 (journal rg405v-fan).**

### Still open (minor)
- User reported one "left drag / wild values" episode in a Stick-Logger-style display; raw debugfs during max-left holds is clean (±35 mV) and the matrix zeroes X-deviator rows → suspect display layer, app unidentified. Re-check if it recurs.
- L2/R2/L3/R3: no physical buttons (L3/R3 not in DTS shell buttons; L2/R2 defined but absent on shell) — input revision later.
- Serial gadget (`/dev/ttyACM0`, 0525:a4a7) is the reliable debug channel when laptop/device are on different SSIDs; robust login tool: `rg405v-internals/tools/serlogin2.py` (env `CONSOLE_USER`/`CONSOLE_PW`, default archr).
