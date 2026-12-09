# Scale-path findings — 2026-12-07 (night session)

> **SUPERSEDED by `NIGHT-SESSION-2026-12-07.md`** — same directory. That document
> contains the full elimination matrix (17 hypotheses), the GammaOS sustained-hold
> clean result, the vendor module decode, current device/card state and next steps.
> The matrix and numbers below remain valid.

## Root problem narrowed to: module polling cycle poisons ADC path, any scale

Empirical matrix (all on ArchR 7.2, module cycling all 4 axes unless noted):

| Config | RY held full-up (~20 s) | Result |
|---|---|---|
| scale1 (mirror: 1 sample, no discard) | X 856→**1455**, Y→1330, RX→1300 | contaminated |
| scale2 (sysfs, fallback disabled) | all axes converge 1128–1227 | contaminated |
| scale0-only module | all axes →**1227** clip ceiling | contaminated (avalanche) |
| scale0 SLOW sysfs reads (≤3 Hz) while module cycles scale1 | X/RX **936 exact** | CLEAN |
| any scale, **static mux** (force_ch) | true values (856–948 center, **1227 full-up**) | CLEAN/TRUE |

## Key numbers
- Stick rails ≈ 1.8 V nominal, but **true full-up pad = 1227 mV** (static scale1, ratio-consistent).
- Centers: X 856–872, Y 932–936, RX 788–805, RY 932–948 mV.
- scale0 clip ceiling ≈ 1227 (empirical; graph extrapolation gives ~1200 — nvmem cal shifts it).
- Contamination builds τ≈0.3 s, clears ≤0.5–2.5 s after release.
- Saturated conversions pump the shared node; atten-node retention poisons scale1/2/3 after mux switches.

## Ruled out this session
- Vendor `joypad_adc_check` exit path: **no mux unselect between polls** (same as ours) — EN hypothesis dead.
- `sc27xx_adc_read` 5.4 vs 7.2: register-for-register identical (dumped both).
- Ratio tables (sc2730: scale1=1000/1955), scale init, probe/enable, cal: identical.
- volref/vref-supply: unused for sc2730 both kernels; factory DTB adc@504 has none.
- scale sysfs readback is a red herring (doesn't reflect channel_scale).
- Module fallback machinery (adc_clip_threshold=1150 dual-range) rewrote scale 24×/s during holds — invalidates any concurrent manual scale sweeps while fallback active.
- Pure vendor-mirror module config STILL contaminated ⇒ joypad module logic is NOT the cause.

## Failed fix attempts (this session)
- Dual-range fallback module (scale0 pre-sample ≥1150 → scale1 re-read): cascading failure (pre-samples of high wiper saturate → pump → neighbors cross threshold → cascade). Deployed .ko sha256 23165b9d..., conf has adc_clip_threshold=1150.

## Only remaining decisive tests
1. **Vendor sustained-hold on GammaOS** (20 s full-up) — does 5.4+vendor module drift too?
2. **regmap register dump diff** GammaOS vs ArchR: `/sys/kernel/debug/regmap/spi0.0/registers` (PMIC ADC domain) — find state difference outside sc27xx_adc.c.

## Device state at save time
- Went OFFLINE mid-test (Wi-Fi dead, USB gadget gone, no SSH on subnet). Was at 192.168.1.130.
- Module on card: dual-range version (23165b9d...), conf: settle_us=20 xtalk=0 recal_disable=1 adc_scale=1 read_samples=1 discard_first=0 adc_clip_threshold=1150 (fallback re-enabled).
- Runtime sysfs state when lost: in_voltage2_scale=0, adc_clip_threshold=99999 (until reboot).
