# RG405V Analog Stick Data — 2026-12-06

## 0. What this document is

This is the raw evidence package for the RG405V analog-stick problem on the **mainline Linux 7.2 / ArchR** card.

It is intended for external help: forum posts, Discord, kernel/IIO maintainers, or a larger model. It contains the measured values, the test conditions, the things already ruled out, and the exact questions that remain.

The device runs **mainline 7.2.9-edge-sprd-ums512**. The stock/vendor system is **GammaOS Next v1.1 (Android 14, vendor kernel 5.4.161)**. The same physical sticks and the same vendor SC2730 ADC/AMUX hardware are clean on GammaOS and broken on mainline. That contrast is the core of the problem.

---

## 1. Hardware and software

| Item | Value |
|---|---|
| Device | Anbernic RG405V |
| SoC | Unisoc T618 / ums512 / sharkl5pro |
| PMIC/ADC | SC2730 |
| Stick hardware | 4 analog channels through an external AMUX: left X/Y, right X/Y |
| Mainline kernel | `7.2.9-edge-sprd-ums512 #40` (Oct 26 2026 build) |
| Mainline input driver | `rocknix-singleadc-joypad` (out-of-tree, based on ROCKNIX) |
| Working module | SHA256 `4ea8aa305a6fd057b3712e4e6cd5adc6aa58aebbbd640ea0b3a2f8407923a504` |
| Mainline DTB | SHA256 `5c98b9266956dc64210640f9cfce8480ab2ddfa311b3a555dcdeb22e14655ed8` |
| Vendor system | GammaOS Next v1.1 Lite, Android 14, kernel `5.4.161-vendor` |
| Vendor driver | `singleadcjoy.ko` (not stripped copy available) |
| Vendor ADC | `sc27xx_adc.ko` (stripped copy pulled from eMMC) |

The working mainline module is the old `4ea8...`, not the clean `rg-rotate` port and not the 2x2 or f7de variants. Those failed and are documented under “ruled out”.

---

## 2. Axis map and sign convention

This mapping was confirmed with `force_ch`, `evtest`, and single-stick movements.

| Index | Physical axis | Negative direction | Positive direction |
|---|---|---|---|
| `a0` | Left X | left | right |
| `a1` | Left Y | up | down |
| `a2` | Right X | left | right |
| `a3` | Right Y | up | down |

Important details:

- `-1` usually means “centered / no deflection” in the logger, not an analog value of minus one.
- `a2` centers at **-528** in the current working configuration; the other axes center at **-1**.
- `±32767` means the driver clamped the axis.
- `a0`/`a2` use the right-positive convention; `a1`/`a3` use up-negative/down-positive.
- The physical stick wiring is **not** swapped. This was checked both with single-stick captures and with the vendor `force_ch` path.

---

## 3. Test protocol

The logger is the SDL2 `rg405v-padlog` app. It guides eight directions, three seconds per direction. The CSV fields are:

```text
time_ms,phase,gesture,sample,a0,a1,a2,a3,hat,btn_mask
```

- `phase=baseline` is the centered reference.
- `phase=capture` is the held direction.
- `-1` is the logger’s centered sentinel.
- The tests are human-held; there is no robot jig. That matters for the extreme-value rows.
- The values are **evdev values after driver deadzone/tuning/xtalk**, not raw ADC counts, unless explicitly marked `processed`/`scaled`/`preclamp`.
- `saturated` in the tables below is the count of individual axis samples at or beyond ±32000, not a row count.

The direction names are:

```text
LEFT_UP, LEFT_DOWN, LEFT_LEFT, LEFT_RIGHT,
RIGHT_UP, RIGHT_DOWN, RIGHT_LEFT, RIGHT_RIGHT
```

---

## 4. Dataset inventory

All archived CSV files are under:

```text
progress-2026-12-04/logs/
```

| Run | Configuration | Status | Notes |
|---|---|---|---|
| `sticklog-20261205-162138.csv` | `xtalk=1`, settle 20 µs | aborted | Only `LEFT_UP`; user stopped after the first capture |
| `sticklog-20261205-162154.csv` | `xtalk=1`, settle 20 µs | complete | First full run; 4 directions usable, 4 bad |
| `sticklog-20261205-162643.csv` | `xtalk=0`, settle 20 µs | complete | Raw matrix-off run; negative directions collapse |
| `sticklog-20261205-172140.csv` | cal override, `xtalk=0` | complete | Vendor-derived cal offsets; did not fix |
| `sticklog-20261205-203027.csv` | `xtalk=0`, settle 3000 µs | complete | Settle 3 ms did not fix |
| `sticklog-20261205-205640.csv` | `xtalk=0`, settle 50000 µs | complete | 50 ms did not fix |
| `sticklog-20261205-210103.csv` | `xtalk=0`, settle 100000 µs | complete | 100 ms did not fix |
| `sticklog-20261206-095038.csv` | `xtalk=0`, read_samples=4, discard_first=1 | complete | Averaging/discard did not fix |
| `sticklog-20261206-101743.csv` | old `4ea8`, `xtalk=1`, settle 20 µs | complete | Best current behavior; detailed below |

The 50/100 ms, read-samples, and 3 ms runs were summary-only on the device at the time; the CSV files were not all copied back. Their key values are preserved below.

---

## 5. Compact result table

“Clean” below means the requested axis reaches a usable value and the other axes stay near center. “Bad” means the requested axis saturates, clips, or drags other axes with it.

| Run | Clean directions | Bad directions | Key observation |
|---|---|---|---|
| `162154` (`xtalk=1`) | `LEFT_UP`, `LEFT_RIGHT`, `RIGHT_UP`, `RIGHT_RIGHT` | `LEFT_DOWN`, `LEFT_LEFT`, `RIGHT_DOWN`, `RIGHT_LEFT` | A single global matrix cannot satisfy all eight |
| `162643` (`xtalk=0`) | `LEFT_DOWN`, `LEFT_RIGHT`, `RIGHT_RIGHT` | `LEFT_UP`, `LEFT_LEFT`, `RIGHT_UP`, `RIGHT_LEFT` | Negative/up/left directions drag all axes; positive directions are clean |
| `172140` (cal) | `LEFT_RIGHT`, `RIGHT_RIGHT` (partly) | most others | Cal offsets did not remove the cross-coupling |
| `203027` (3 ms) | positive side | negative side | 3 ms does not fix |
| `205640` (50 ms) | positive side | negative side | 50 ms does not fix |
| `210103` (100 ms) | positive side | negative side | 100 ms does not fix |
| `095038` (read 4) | positive side | negative side | Averaging/discard does not fix |
| `101743` (`xtalk=1`) | 4 directions | 4 directions | Current usable compromise |

---

## 6. Detailed per-gesture data

### 6.1 `sticklog-20261205-162154` — `xtalk=1`, settle 20 µs

Baseline: `a0=-1`, `a1=-1`, `a2=-1`, `a3=-492`.

| Gesture | n | mean a0 | mean a1 | mean a2 | mean a3 | a0 min..max | a1 min..max | a2 min..max | a3 min..max | saturated |
|---|---:|---:|---:|---:|---:|---|---|---|---|---:|
| LEFT_UP | 138 | -1 | -14200 | -1 | -511 | -1..-1 | -17258..-11724 | -1..-1 | -747..-437 | 0 |
| LEFT_DOWN | 143 | 2892 | 24859 | 1813 | -30870 | -6190..14472 | -1..32767 | -1..8446 | -32768..-17986 | 215 |
| LEFT_LEFT | 135 | -19355 | -13506 | -304 | -6965 | -22428..-16676 | -20826..-4297 | -1730..-1 | -14418..-1 | 0 |
| LEFT_RIGHT | 140 | 32767 | 2235 | -437 | -1251 | 32767..32767 | -1..13034 | -437..-437 | -8374..-1 | 140 |
| RIGHT_UP | 137 | 151 | 894 | 42 | -32768 | -1..16438 | -1..32294 | -437..6335 | -32768..-32768 | 138 |
| RIGHT_DOWN | 137 | -1 | -11367 | -1 | 14371 | -1..-1 | -15292..-1384 | -1..-1 | 3495..18568 | 0 |
| RIGHT_LEFT | 142 | -8247 | -13067 | -8858 | -6885 | -10777..-6845 | -17331..-9248 | -9357..-8065 | -11069..-2840 | 0 |
| RIGHT_RIGHT | 142 | 564 | 1487 | 32325 | -2042 | 564..564 | -1..8592 | 31748..32330 | -9467..-437 | 141 |

Notable:

- `RIGHT_UP` is clean on `a3` (all -32768) but `a0` temporarily reaches 16438 and `a1` reaches 32294. That is a real cross-axis transient, not just a single bad sample.
- `RIGHT_DOWN` is weak: mean `a3=+14371`, range 3495..18568. It never reaches the full positive end.
- `LEFT_DOWN` has `a1=+24859` but `a3=-30870`; the left Y movement drags right Y strongly negative.
- `LEFT_LEFT` drags both `a0` and `a1`; `a3=-6965`.

### 6.2 `sticklog-20261205-162643` — `xtalk=0`, settle 20 µs

Baseline: all four axes `-1`.

| Gesture | n | mean a0 | mean a1 | mean a2 | mean a3 | a0 min..max | a1 min..max | a2 min..max | a3 min..max | saturated |
|---|---:|---:|---:|---:|---:|---|---|---|---|---:|
| LEFT_UP | 140 | -2696 | -32768 | -15390 | -32768 | -2895..-1 | -32768..-32768 | -18205..-1 | -32768..-32768 | 280 |
| LEFT_DOWN | 143 | -1 | 32767 | -1 | -1 | -1..-1 | 32767..32767 | -1..-1 | -1..-1 | 143 |
| LEFT_LEFT | 116 | -32768 | -32477 | -32768 | -32768 | -32768..-32768 | -32477..-32477 | -32768..-32768 | -32768..-32768 | 464 |
| LEFT_RIGHT | 137 | 32476 | -1 | -1 | -1 | 32476..32476 | -1..-1 | -1..-1 | -1..-1 | 137 |
| RIGHT_UP | 140 | -30508 | -32768 | -32745 | -32768 | -32768..-16166 | -32768..-32768 | -32768..-29564 | -32768..-32768 | 497 |
| RIGHT_LEFT | 140 | -32768 | -32768 | -32768 | -32768 | -32768..-32768 | -32768..-32768 | -32768..-32768 | -32768..-32768 | 560 |
| RIGHT_RIGHT | 142 | -1 | -1 | 32767 | -1 | -1..-1 | -1..-1 | 32767..32767 | -1..-1 | 142 |

`RIGHT_DOWN` was marked failed / A-skipped in this run.

Notable:

- Up/left directions pull **all four** axes negative. This is the raw, matrix-off behavior.
- Down/right directions are clean on the requested axis.
- `RIGHT_LEFT` is the worst: all four axes are at -32768.
- This is not a small cross-term. It is a direction-dependent common-mode / rail collapse.

### 6.3 `sticklog-20261205-172140` — vendor-cal offsets, `xtalk=0`

| Gesture | n | mean a0 | mean a1 | mean a2 | mean a3 | a0 min..max | a1 min..max | a2 min..max | a3 min..max | saturated |
|---|---:|---:|---:|---:|---:|---|---|---|---|---:|
| LEFT_UP | 140 | -2021 | -32768 | -15977 | -32768 | -2476..-474 | -32768..-32768 | -17476..-13399 | -32768..-32768 | 280 |
| LEFT_DOWN | 142 | -474 | 32767 | -1 | -547 | -474..-474 | 32767..32767 | -1..-1 | -547..-547 | 142 |
| LEFT_LEFT | 142 | -32747 | -32314 | -32306 | -32704 | -32768..-29855 | -32768..-1 | -32768..-1 | -32768..-23739 | 562 |
| LEFT_RIGHT | 144 | 32767 | -1 | -1 | -1 | 32767..32767 | -1..-1 | -1..-1 | -1..-1 | 144 |
| RIGHT_UP | 125 | -13715 | -18130 | -16175 | -30220 | -32768..-1 | -32768..-1 | -32331..-1 | -32768..-15183 | 261 |
| RIGHT_LEFT | 113 | -29517 | -32768 | -32276 | -32768 | -32768..-5353 | -32768..-32768 | -32276..-32276 | -32768..-32768 | 436 |
| RIGHT_RIGHT | 113 | -1 | -1 | 32275 | -1 | -1..-1 | -1..-1 | 32275..32275 | -1..-1 | 113 |

`RIGHT_DOWN` failed / A-skipped.

The cal offsets did not remove the negative-direction collapse. They only shifted some values. This is why the cal experiment was rejected.

### 6.4 `sticklog-20261206-101743` — old `4ea8`, `xtalk=1`, settle 20 µs

Baseline: `a0=-1`, `a1=-1`, `a2=-528`, `a3=-1`.

| Gesture | n | mean a0 | mean a1 | mean a2 | mean a3 | a0 min..max | a1 min..max | a2 min..max | a3 min..max | saturated |
|---|---:|---:|---:|---:|---:|---|---|---|---|---:|
| LEFT_UP | 129 | -1 | -17229 | -528 | -1 | -1..-1 | -20316..-13362 | -528..-528 | -1..-1 | 0 |
| LEFT_DOWN | 142 | 14609 | 32767 | 395 | -32768 | 10922..16911 | 32767..32767 | -528..1292 | -32768..-32768 | 284 |
| LEFT_LEFT | 120 | -18420 | -14684 | -641 | -5607 | -19752..-16166 | -18460..-7938 | -4297..564 | -11360..-2840 | 0 |
| LEFT_RIGHT | 111 | 32767 | 779 | -492 | -577 | 32767..32767 | 436..4805 | -492..-492 | -1948..-528 | 111 |
| RIGHT_UP | 143 | 256 | 997 | 80 | -32337 | -1..16401 | -1..32767 | -1..7409 | -32768..-28326 | 141 |
| RIGHT_DOWN | 131 | -1 | -14339 | -1 | 16221 | -1..-1 | -18277..-1 | -1..-1 | -1..20534 | 0 |
| RIGHT_LEFT | 124 | -8545 | -19007 | -11188 | -2691 | -11506..-4661 | -30001..-10268 | -12853..-10231 | -8884..-1 | 0 |
| RIGHT_RIGHT | 142 | -1 | -1 | 32325 | -1 | -1..-1 | 31748..32330 | -1..-1 | 141 |

This is the best full run. It still has the same pattern:

- `RIGHT_UP` is clean on `a3` but its `a1` max reaches 32767 and `a0` max reaches 16401.
- `RIGHT_DOWN` is weak (`a3` mean 16221) and its `a1` mean is -14339.
- `LEFT_DOWN` and `LEFT_LEFT` still move `a3`.
- `RIGHT_LEFT` drags both left axes.

---

## 7. Summary-only runs

These values are from the logger summaries, not from archived CSVs.

### 7.1 Settle 3000 µs — `sticklog-20261205-203027`

`xtalk=0`, settle 3000 µs, complete.

- `LEFT_UP`: a0 -1720, a1 -32768, a2 -15405, a3 -32639
- `LEFT_LEFT`: all four -32768
- `RIGHT_UP`: a0/a1/a2 -32768, a3 -32324
- `RIGHT_LEFT`: a0 -32592, a1/a2/a3 -32768
- `LEFT_DOWN`: a1 +32767 only
- `LEFT_RIGHT`: a0 +32738 only
- `RIGHT_RIGHT`: a2 +32621 only
- `RIGHT_DOWN`: failed

### 7.2 Settle 50 ms — `sticklog-20261205-205640`

`xtalk=0`, settle 50000 µs, complete.

- `LEFT_UP`: a0 -1058, a1 -32768, a2 -15992, a3 -32768
- `LEFT_LEFT`: all four negative
- `RIGHT_LEFT`: a0/a1/a3 -32768
- Positive directions clean
- `RIGHT_DOWN`: failed

### 7.3 Settle 100 ms — `sticklog-20261205-210103`

`xtalk=0`, settle 100000 µs, complete.

- `LEFT_UP`: a0 -920, a1 -32768, a2 -20392, a3 -32768
- `LEFT_LEFT`: a0 -32768, a1/a2/a3 negative
- `RIGHT_UP`: all four negative
- `RIGHT_LEFT`: a0/a1 -28845, a2/a3 -32768
- Positive directions clean
- `RIGHT_DOWN`: failed

### 7.4 Read 4 / discard first — `sticklog-20261206-095038`

`xtalk=0`, read_samples=4, discard_first=1.

- `LEFT_UP`: a0 -899.6, a1 -32768, a2 -18968, a3 -32768
- `LEFT_LEFT`: all -32768
- Positive directions clean
- `RIGHT_DOWN`: failed

The extra samples and the discarded first sample did not change the pattern.

---

## 8. Non-CSV diagnostic captures

### 8.1 `force_ch` raw path

A userspace `rawcap.sh` cycled `force_ch` 0..3, waited 50 ms per channel, and read `in_voltage2_input`.

- With `force_ch` pinned, the channel was clean. Example: left-Y (`ch2`) = 182 while ch0=862, ch1=923, ch3=880; left-X (`ch3`) = 229 while ch0=825, ch1=923, ch2=804.
- One sample showed all four high (1453/1490/1441/1613) during a transition/dual-stick moment, not a permanent short.
- At rest, raw values were approximately 880/923/798/915.

This rules out a permanent hardware short and shows the ADC can return a clean value when the channel is not being switched.

### 8.2 `xtalk=0` debugfs right-stick capture

A 120 s capture of `/sys/kernel/debug/rocknix-singleadc-joypad/last` while the user moved only the right stick:

- `axis3` (right Y) scaled range: **1818..2498**
- `axis1` (left Y) range: **1604..2694**
- At `axis3` minimum, `axis1=1618`
- At `axis3` maximum, `axis1=2600`
- n=1588 parsed samples

So left-Y changes at the raw/scaled level when only right-Y moves. The matrix was off. This is the strongest single piece of evidence.

### 8.3 CTL-low experiment

A module was built with `CTL1..4` requested `GPIOD_OUT_LOW` while `adc-power-en` stayed high.

- Module: `729041adc4aa301ca5ff031719f05bcb9e87f6b0cae1f3926d66f4f13659162e`.
- With `xtalk=0`, right-Y `a3` range **1868..2568** still produced left-Y `a1` range **1592..2784**.
- The CTL lines are not the cause.

### 8.4 Clean DTB with no mapping

Clean DTB `9ea56cec69ff86c9bda52aeb39a18d04e5cc4df9652fc00b5b38df65aadfd0ca` (our DTS with `amux-channel-mapping` removed) booted with the old module.

- Moving only the left stick changed **all four axes**: a0 852..1472, a1 948..1496, a2 174..1456, a3 221..1613.
- This is an invalid test: the old driver needs `amux-channel-mapping`; without it, it reads the default channel for every axis.
- The clean DTB itself is fine; the no-mapping combination is not a valid cross-talk test.

### 8.5 CTL1 already high

`debugfs` showed:

```text
gpio-19 ( |adc-power-ctl1 ) out hi
```

The duplicate `gpio-19 ... cd ...` is the EIC SD-card-detect line, a different controller. CTL1 was active all along.

---

## 9. Vendor GammaOS reference values

Vendor GammaOS uses the same sticks and the same SC2730/AMUX hardware. Its capture is clean.

| Direction | Vendor ADC / virtual ABS |
|---|---|
| LEFT_UP | ly -894 (range -1800..0), ABS_Y -846 |
| LEFT_DOWN | ly +1235, ABS_Y +947 |
| LEFT_LEFT | lx -1181, ABS_X -794 |
| LEFT_RIGHT | lx +1230, ABS_X +757 |
| RIGHT_UP | ry +1068, ABS_RZ -719 |
| RIGHT_DOWN | ry -1265, ABS_RZ +755 |
| RIGHT_LEFT | rx +1230, ABS_Z -931 |
| RIGHT_RIGHT | rx -1346, ABS_Z +996 |

Vendor facts:

- All four axes reach ±1800.
- Non-requested axes stay at 0.
- Right-down reaches full range; it is not weak.
- Right `adc_rx/ry` signs are opposite Android `ABS_Z/RZ` because `gammapad` flips the right side for the virtual Xbox pad.
- `remapkey_*` are all zero.
- `adc_cal` is live/dynamic: `[180,-16,234,24]` on the later capture; earlier `[164,-28,230,-2]`.
- Vendor `joypad_amux_select` tables: `.rodata+0x11f8` sel_b `[0,0,1,1]`; `.rodata+0x1208` sel_a `[0,1,0,1]`.
- Vendor `sc27xx_adc_read()` is functionally the same as mainline 7.2: EN, INT_CLR, channel/scale, 12-bit single, IRQ_RAW poll, DATA, EN clear.
- Vendor `singleadcjoy.ko` calls `iio_read_channel_processed()` once inside `joypad_adc_check`, looped over axes. It is not a “one channel per poll” driver.

---

## 10. Cross-talk matrix and why it is not the fix

The current `xtalk_c` matrix is:

```text
[ 576,  347,   43, -631 ]
[ 240, 1422,  102,-1446 ]
[  45,  141,  534, -483 ]
[-202,-1001, -110, 1559 ] / 1000
```

Row sums:

```text
0.335, 0.318, 0.237, 0.246
```

Those are not unity. The matrix is not a calibrated inverse; it is an empirical gain/mix. Important coefficients:

- `a3 -> a1`: -1.446
- `a1 -> a3`: -1.001
- `a2 -> a3`: -0.110
- `a3 -> a2`: -0.483

The matrix cleans some up/left directions but it also mangles the raw-clean down/right directions. With `xtalk=0`, right-Y movement changes left-Y at the scaled level. A global matrix cannot remove a direction-dependent common-mode without breaking the clean side.

The 2x2 per-stick matrix build (`2a02...`) read all zeros and was not a valid test. Do not use that result.

---

## 11. What is already ruled out

| Hypothesis | Result |
|---|---|
| Stick wiring swapped | No. Single-stick captures and the vendor table match the expected map. |
| `amux-a/b` select table wrong | No. Vendor tables `sel_a=[0,1,0,1]`, `sel_b=[0,0,1,1]`; our switch cases match. |
| `amux-en` polarity wrong | No. `amux-en` is active-low; logical 1 gives the required physical low. |
| `ctl1` / power mux not enabled | No. CTL1 is high; CTL-low did not fix. |
| `settle_us` too short | No. 3 ms, 50 ms, and 100 ms all fail. GPIO trace showed 50 ms periods and stable power. |
| Calibration offsets | No. Vendor-derived cal made it worse. |
| 4x4 matrix is the root | No. With `xtalk=0`, raw left-Y still moves with right-Y. |
| ADC formula difference | No. Vendor `sc27xx_adc_read()` is functionally the same as mainline. |
| Clean `rg-rotate` driver | No. Whole-driver port hangs; clean DTB alone boots. |
| Clean DTB with no mapping | Invalid test; old driver requires the mapping property. |

---

## 12. Remaining hypotheses

1. **AMUX charge injection / stale sample in the mainline SC2730 path.**
   The requested channel may be read before the AMUX/ADC has actually settled, even with long software delays. The vendor path may have a different effective sample phase.

2. **The mainline `sc27xx_adc` channel-switch sequence differs in a register-level detail.**
   Vendor source looks equivalent at the C level, but the 5.4 and 7.2 `regmap`/IRQ/EN timing may differ in practice. The vendor binary is stripped.

3. **The mainline `iio_read_channel_processed()` path returns a stale or previous-channel value.**
   This would explain why `force_ch` is clean but normal polling is not.

4. **The AMUX needs a dummy conversion after every channel change.**
   We tried discarding one sample on the old driver; it did not fix. But the discard may be in the wrong place.

5. **The mainline and vendor use different effective analog reference / scale timing.**
   The vendor `adc_cal` is dynamic; the mainline cal handling is not identical.

6. **The 4-channel scan is too fast for this board’s analog network.**
   But 50/100 ms did not fix, so this is less likely unless the delay is not where the hardware needs it.

---

## 13. Questions for external experts

1. On SC2730 + external AMUX, is a dummy conversion required after `amux` channel select before `iio_read_channel_processed()`?
2. Why would only negative/up/left directions collapse all four axes on mainline 7.2, while down/right stay clean?
3. Is there a known SC2730 erratum or mainline `sc27xx_adc` difference around `SC27XX_ADC_EN`, `SC27XX_ADC_INT_CLR`, or `SC27XX_ADC_IRQ_RAW` polling?
4. Does the mainline `sc27xx_adc` driver need a per-channel settle/charge delay that the vendor 5.4 driver has in a different place?
5. Could `iio_read_channel_processed()` return the previous channel if the AMUX select changes while a conversion is in flight?
6. What is the correct way to validate the returned channel on this ADC: read a known channel with `force_ch`, compare raw/processed, or trace the AMUX GPIO and `IRQ_RAW` together?
7. Is the 4x4 `xtalk` matrix salvageable at all, or is the only correct fix a read-path change?
8. Does anyone have a working RG405V/T618 mainline 7.x `singleadc-joypad` configuration with clean vendor-like axes?

---

## 14. Reproduction

On the working 7.2 card:

```sh
# current module
sha256sum /usr/lib/modules/7.2.9-edge-sprd-ums512/extra/rocknix-singleadc-joypad.ko
# expected 4ea8aa30...

# parameters
for p in xtalk settle_us recal_disable force_ch read_samples discard_first; do
  printf '%s=' "$p"
  cat /sys/module/rocknix_singleadc_joypad/parameters/$p 2>/dev/null
done
```

To reproduce the raw cross-talk:

```sh
echo 0 > /sys/module/rocknix_singleadc_joypad/parameters/xtalk
echo 20 > /sys/module/rocknix_singleadc_joypad/parameters/settle_us
echo -1 > /sys/module/rocknix_singleadc_joypad/parameters/force_ch
```

Then run **Tools → Stick Logger** and follow the eight directions. The CSV is written under:

```text
/storage/roms/ports/controller-logs/
```

To read the driver’s last per-axis values:

```sh
cat /sys/kernel/debug/rocknix-singleadc-joypad/last
```

To restore normal behavior:

```sh
echo 1 > /sys/module/rocknix_singleadc_joypad/parameters/xtalk
echo 20 > /sys/module/rocknix_singleadc_joypad/parameters/settle_us
```

---

## 15. Artifacts

| Artifact | Path |
|---|---|
| This file | `rg405v-internals/RG405V-STICK-DATA-2026-12-06.md` |
| AI report | `rg405v-internals/AI-ASSIST-REPORT-2026-12-06.md` |
| Stick Logger source | `rg405v-kernel/artifacts/padtest/padtest_logger.c` |
| Working driver source | `rg405v-kernel/artifacts/rocknix-joypad/rocknix-singleadc-joypad.c` |
| Working module | `rg405v-kernel/artifacts/rocknix-joypad/rocknix-singleadc-joypad.ko` |
| Vendor not-stripped driver | `rg405v-kernel/artifacts/vendor-singleadcjoy/singleadcjoy.ko` |
| Vendor stripped ADC | `rg405v-kernel/artifacts/vendor-singleadcjoy/sc27xx_adc-pulled-20261206.ko` |
| Mainline ADC source | `rg405v-kernel/linux-mainline-sprd/drivers/iio/adc/sc27xx_adc.c` |
| Vendor 5.4 ADC source | `rg-rotate-linux/vendor/linux-kernel-5-4-ums512/drivers/iio/adc/sc27xx_adc.c` |
| CSV logs | `rg405v-internals/progress-2026-12-04/logs/` |
| Clean-port failure | `rg405v-internals/progress-2026-12-04/CLEAN-PORT-FAIL-2026-12-06.md` |
| Raw-read failure | `rg405v-internals/progress-2026-12-04/RAW-READ-FAIL-2026-12-06.md` |
| Settle trace | `rg405v-internals/progress-2026-12-04/SETTLE-TRACE-2026-12-05.md` |

---

## 16. Caveats

- These are human-held, three-second captures, not a calibrated test rig.
- The evdev values are post-driver values. The `processed`/`scaled` values in the debugfs captures are closer to the ADC path, but `preclamp/final/reported` stayed 0 when no input client was open.
- The negative-direction rail collapse is reproducible across runs and settings; it is not a one-off bad sample.
- The vendor capture is the control. It is clean on the same hardware, which is why this is treated as a mainline read-path problem rather than a worn stick.
- The exact root cause is still unproven. The strongest evidence is: `force_ch` clean, normal polling cross-coupled, vendor clean, ADC formula equivalent, mapping/table correct, settle/power/cal/matrix ruled out.

---

## 17. Short version for a forum post

> RG405V (T618/SC2730 + external AMUX) on mainline 7.2: with the 4x4 matrix disabled, moving only the right Y axis changes the left Y value at the driver’s scaled level. `force_ch` pinned reads are clean; vendor GammaOS 5.4 reads are clean; the AMUX select table and ADC formula match the vendor. Settle times up to 100 ms, CTL power-low, calibration offsets, and averaging/discard did not fix it. This looks like a stale/wrong sample after AMUX channel switching in the mainline SC2730 path. Has anyone seen this on T618/SC2730, and is a dummy conversion after channel select required?

---

## 18. RESOLUTION — 2026-12-08 evening (supersedes §17's open question)

§17's "stale sample / dummy conversion needed" question is answered: the mechanism was NOT a conversion-order bug. Final chain (all verified on hardware):

1. **ADI write race** — 7.2 `spi-sprd-adi.c` lost the 5.4 post-write FIFO-drain wait → CH_CFG/CHN_RUN writes raced → conversions ran with stale channel/scale. Patched in kernel Image (poll ARM_FIFO_STS 0x30 bit31 after every write; kernel #5 `7b829ce8f`). Proof: byte-identical register sequences produce clean vendor reads but blended 7.2 reads; patch + identical params = sticks accurate at boot ("wooow greaaat it works").
2. **Regulator cutoff** — `regulator_init_complete()` killed unconsumed rails (vddldo0/1, vdd18_dcxo) ~30 s after boot → pads degenerated. Fix: `regulator_ignore_unused` cmdline. Proof: fresh card + flag = raw ADC victims FLAT during 5 s right-up holds ([RX 934-942, LY 800-804, LX 917-921] vs rest [837,940,809,923]); day before, same gesture dragged victims 1200–1360 mV. Reboot-reproducible.
3. **Residual analog injection** — asymmetric high-wiper charge on the shared node (τ 100–300 ms), worst on up/right. Handled by measured coupling matrix `inj_f` in the module (RY→LX 710‰, RY→LY 820‰, RY→RX 570‰; LY→RY 690‰, LY→LX 310‰, LY→RX 140‰; X-deviator rows 0) with inverse solve; verified hard-left clean.

Final verification (fresh clean618 card): rest pads [837, 940, 809, 923] mV; right-up hold victims flat; guided `/usr/bin/sticktest` 7/8 PASS (missed round covered by holds); Stick Logger user verdict "sticks are working great"; hard-left holds clean (max dev +35 mV, below 216 deadzone).

Key numbers for the record: true full-up pad ≈ 1.38–1.46 V; old "1227 ceiling" = scale0 saturation artifact; en_idle=1 gives four distinct stable rest pads [940(RY), 897(X), 938(Y), 794(RX)]; vendor GammaOS raw kernel reads were ALWAYS clean during holds (kprobe 1856→2422 counts tracking, others ±2).
