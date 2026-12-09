# Night session 2026-12-06 → 2026-12-07 — scale-path investigation, vendor decode, elimination matrix

**Status at stop: contamination mechanism still NOT identified. 17 hypotheses eliminated, all on-device or by source decode. The one measured difference that remains: same hardware, same code-level behavior, GammaOS 5.4 stays clean on sustained holds while ArchR 7.2 contaminates.**

Supersedes SCALE-PATH-2026-12-07.md (its matrix and numbers remain valid, included here).

## 1. The problem, precisely

Right-stick full-up held on ArchR (7.2.9-edge-sprd-ums512 #40): other three axes' processed values climb from center (~890–940 mV) to 1215–1227 within ~0.3 s and stay pinned for the duration of the hold; recover τ ≤ 0.5–2.5 s after release. Only high wiper voltages (> ~1.1 V) trigger it; low directions are clean. GammaOS (5.4.161-vendor, same card slot, same sticks): a ~20 s sustained hold shows RY=1800 constant, LX/LY/RX exactly 0 every sample.

## 2. Final empirical matrix (ArchR, module cycling all 4 axes)

| Config | RY held full-up (~20 s) | Result |
|---|---|---|
| scale1 vendor-mirror (1 sample, no discard) | X 856→**1455**, Y→1330, RX→1300 | contaminated |
| scale2 (sysfs, fallback disabled) | all axes converge 1128–1227 | contaminated |
| scale0-only module | all axes →**1227** clip ceiling | contaminated (avalanche) |
| scale0 slow sysfs reads (≤3 Hz) while module cycles scale1 | X/RX **936 exact** | CLEAN |
| any scale, **static mux** (force_ch) | true values (centers 856–948, **1227 full-up**) | CLEAN/TRUE |
| dual-range fallback module (clip≥1150→scale1 re-read) | ALL axes rise together (X→1457!) | worse (cascade) |
| USB plugged (Charging, 62 mA) | pinned 1215–1227 | contaminated |
| USB **unplugged** (aw32257 "Not charging") | pinned 1215–1227 | contaminated |

Key voltages: centers X 856–872, Y 932–936, RX 788–805, RY 932–948 mV; true full-up pad = **1227 mV** (static scale1, ratio-consistent: pad 936 mV → atten counts 1633 → graph 478 → ×1.955 = 936 ✓). scale0 clip ceiling ≈1227. sc2730 ch2 ratios (5.4 and 7.2 IDENTICAL): scale0=1:1, scale1=1000/1955, scale2=1000/2586, scale3=1000/4060 (the "400/1025" figure is sc2721's table — wrong for sc2730). Contamination builds τ≈0.3 s, clears ≤0.5–2.5 s.

## 3. Elimination matrix — all verified, not assumed

| # | Hypothesis | Test | Result |
|---|---|---|---|
| 1 | ADC driver C code differs 5.4↔7.2 | full source diff (scadc.diff) + disasm | identical register flow for SC2730 |
| 2 | MFD/regmap bus+config differ | source diff | identical (reg_bits 32, val_bits 32, stride 4) |
| 3 | Module EN / ARM CLK EN bits | regmap dumps both kernels | 0x1808 BIT5 + 0x180c BIT5\|6 set on BOTH |
| 4 | Analog rails differ | regulator dumps both | avdd18 1775 mV, avdd12 1200 mV, **vdd28 2800 mV**, vddldo1 3.3 V — identical |
| 5 | Conversion duration differs | kprobe pair timestamps | 5.4 med 0.58 ms vs 7.2 med 0.67 ms — ~equal |
| 6 | Conversion rate differs | kprobe counts (buffer-corrected) | BOTH ~1000 reads/s (GammaOS trace had overflowed: 298/3017) |
| 7 | Mux GPIO static state differs | vendor module decode vs ours | identical EN/sel/ctl raw levels |
| 8 | Vendor module does something extra | full objdump of singleadcjoy.ko | select→usleep(10,20)→single iio_read_channel_processed→math. No averaging, no discard, no ctl toggling, **no mux unselect between polls** |
| 9 | Charger switching noise | USB unplug hold test | still contaminated |
| 10 | Foreign ADC consumers interleave | `p:rd_in sc27xx_adc_read` 4 s | only ch2 (joypad); 2 stray ch0/4 s |
| 11 | External pokes to ADC block regs | regmap_write+regmap_update_bits_base probe 4 s | only 0x504(CTL)×10376, 0x508(CH_CFG)×2594, 0x558×2594 — all driver-internal |
| 12 | Mux EN disabled between polls (vendor) | vendor adc_check exit path 0x52ec | no unselect — EN stays asserted both systems |
| 13 | 26 MHz pmu clock | clk summary both | 26m-pmu-clk 0 users both |
| 14 | Settle time insufficient | settle_us 20→50→100 ms | not fixed (older session) |
| 15 | xtalk matrix miscompensation | xtalk=0/1 | direction-dependent either way |
| 16 | vdd regulator behavior (vendor probe sets scale=1) | vendor disasm | `iio_write_channel_attribute(chan,1,0,SCALE)` — identical to ours |
| 17 | Factory DTB pinctrl/GPIO differences | factory.dts decode | PMIC GPIOs, no pinctrl entries; amux-a/b ACTIVE_LOW in factory, ours logical-high ≡ same physical levels |

Also: scale1 attenuation itself is required (scale0 direct path saturates/avalanches when cycling — this is mechanism-visible but not fixable by scale choice; every scale choice contaminated when cycling at module rates).

## 4. Vendor module decode (singleadcjoy.ko, unstripped, local copy)

- `joypad_amux_select` @0x4d38: EN raw 0 → sel_a=[0,1,0,1] sel_b=[0,0,1,1] raw → usleep_range(10,20). ch≥4: EN raw 1, ret −1.
- `joypad_adc_check` @0x4de4: per axis: amux_select(ch from [x28,#−8]) → single iio_read_channel_processed → ×1800 via magic 0x724cf039 → per-axis mult [x28,#−16] + offset [x28,#−28] → deadzone 216 → report. Loop exit 0x52ec → input_event(sync); **no unselect, no EN toggle**.
- `joypad_probe` @0x45b8: 9× gpiod_direction_output_raw (static rails), iio_write_channel_attribute(scale=1), regulator vdd-supply→3.3 V. `joypad_poll` @0x48d8 = interval wrapper only.
- amux_debug sysfs: writes channel idx, reads channel processed WITHOUT re-selecting mux.

## 5. What this means

Every software-visible axis of comparison between the two stacks has been measured and matches. The delta must be in something not yet observed:
- **spi-sprd.c**: 657-line diff between trees, unreviewed (transfer path, DMA/PIO, CS timing).
- **PMIC GPIO driver** (sc2730 gpio/pinctrl) write path differences (regmap caching on 7.2).
- **hwspinlock** release timing / interconnect.
- **Regulator framework** runtime behavior (load-distribution micro-behavior, not static state).
- Raw-counts at the hot store site (kprobe on the deployed Image's store instruction) to see WHERE in the chain the wrong sample enters (raw conversion vs processed math).
- A clean port of the 5.4 `sc27xx_adc.c` onto 7.2 as a module (7.2 kernel has no `sc27xx_adc` module; would need a compat shim + DT node + unbinding the builtin — invasive, not attempted).

## 6. GammaOS-side constraints discovered

- `CONFIG_MODULE_SIG_FORCE=y` — cannot load foreign/newly-built modules on GammaOS.
- sc27xx_adc is a **module** on 5.4 (builtin =y on 7.2) — kprobes need `[sc27xx_adc]` tag there.
- GammaOS tracing: kprobe_events yes; function tracer NO; `# CONFIG_HIST_TRIGGERS is not set` (no synthetic events).
- PMIC regmap dir: **spi4.0** on GammaOS vs **spi0.0** on ArchR. ADC block regs (0x504–0x560) invisible in both (volatile, not cached).
- Vendor adc value files: `/sys/devices/platform/singleadc-joypad/adc_{lx,ly,rx,ry}`; capture script left at `/data/local/tmp/adc_capture.sh` (30 Hz).

## 7. Current device / card state (at stop)

- ArchR booted from SD at 192.168.1.130, SSH root/archr; USB serial `/dev/ttyACM0` (console5.py) works.
- Module: dual-range build sha256 `23165b9d…` live (has `adc_clip_threshold` param); backups on card: `.ko.bak-predual-*`, `.ko.bak-predebug-20261206` (63669d8a), plus older.
- Conf `/storage/.config/modprobe.d/rocknix-joypad.conf`: `settle_us=20 xtalk=0 recal_disable=1 adc_scale=1 read_samples=1 discard_first=0 adc_clip_threshold=1150`.
- Runtime: adc_clip_threshold set to 99999 tonight (disables fallback → pure vendor-mirror); reverts on reboot to conf value 1150. For tomorrow's tests keep 99999 or set conf accordingly.
- Rest processed values (debugfs `/sys/kernel/debug/rocknix-singleadc-joypad/last`, axis order X,Y,RX,RY): 891, 937, 803, 926 mV.
- eMMC: GammaOS Next v1.1 Lite intact (adb serial 79783730379533).
- Kprobes left on ArchR: `rw` (regmap_write), `rub` (regmap_update_bits_base) disabled; trace intact.

## 8. Suggested next steps (in order)

1. **spi-sprd.c diff review** (local, free): compare 5.4/7.2 transfer setup for 32-bit SPI transactions — CS gaps, DMA thresholds, word delays. If a transfer-shape difference exists, it can plausibly disturb the PMIC's internal sampling (and would be invisible in register dumps).
2. **PMIC GPIO driver diff** (local): gpio-sc2730 / sc27xx gpio write path on 7.2 (regmap cache behavior → delayed physical write of mux levels?).
3. **Raw-count capture at the hot store** (device): kprobe at the deployed Image's `str` of the processed value inside `sc27xx_adc_read_raw` to record raw counts per conversion during a hold — establishes whether the raw conversion itself is wrong on 7.2 or the processed math lies.
4. **5.4-adc-on-7.2 port** (only if 1–3 dead): build 5.4 sc27xx_adc.c as a module against 7.2 headers (rename symbols, shim regmap helpers), DT node `sprd,sc2730-adc` @0x504, unbind builtin (needs builtin→module kernel rebuild — heavy).
5. Re-verify with Stick Logger after any fix; then fan 55/47 °C real-heat test (still pending).

## 9. Lessons learned this session

- kprobe offsets MUST come from the deployed Image disassembly, not local vmlinux (link vs runtime layout differs).
- Check `entries-in-buffer` vs `entries-written` in trace_pipe headers — overflow silently biases rate measurements (GammaOS "148 events" was actually ~3017).
- kprobe field reads like `raw=+4(%sp)` on foreign frames can read garbage — validate captured values against physics (graph math) before building conclusions on them.
- Hold tests need ≥8 s lead-in before the GO cue or the operator misses them.
- `regmap_update_bits.isra.0` symbols can't be kprobed by name; use `regmap_update_bits_base`.
- in_voltage2_scale readback does NOT reflect channel_scale; writes work but readback lies.
- in_voltage2_raw returns empty on this driver (RAW path broken in 7.2 sc27xx_adc).

## 10. Artifacts

- `/home/souhail/Andr36oid/scadc.diff` — full 5.4↔7.2 sc27xx_adc.c diff (identical flow)
- `/tmp/factory.dts` + `/mnt/p2` factory-rg405v.dtb decode — vendor DT (no channel mapping, ACTIVE_LOW mux gpios, vdd-voltage 3.3 V)
- `/tmp/ko_full.dis` — full vendor singleadcjoy.ko disasm; function map in §4
- `/tmp/hold_usb2.txt`, `/tmp/hold_nousb.txt` — tonight's hold captures (debugfs processed mV, 10 Hz)
- `/tmp/addr_hist.txt` + `/tmp/rwfull.txt` — PMIC regmap write census (4 s, no external ADC pokes)
- `/tmp/rw2.txt`, `/tmp/dual_verify.txt`, `/tmp/scaletest*.txt` — earlier probes (validity caveated in §9)
- GammaOS captures: `/data/local/tmp/adc_capture.sh`, hold test output in session log; PMIC regmap dump (spi4.0) in session log
- Local module: `rg405v-kernel/artifacts/rocknix-joypad/rocknix-singleadc-joypad.c` (dual-range patch + adc_scale/read_samples/discard_first/adc_clip_threshold/force_ch params)

## Open objectives

- Identify the contamination mechanism (17 eliminations done; candidates in §5).
- Fix sticks properly; verify with Stick Logger.
- Fan 55/47 °C real-heat test (carried from earlier).
- Update AI-ASSIST-REPORT-2026-12-06.md + RG405V-STICK-DATA-2026-12-06.md with tonight's findings (or point them here).
