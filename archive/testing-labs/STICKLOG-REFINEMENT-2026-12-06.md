# Stick Logger pass — 2026-12-06 10:17 — data review

Log: `/storage/roms/ports/controller-logs/sticklog-20261206-101743-summary.txt`
CSV: `progress-2026-12-04/logs/sticklog-20261206-101743.csv`
Module: `4ea8aa305a6fd057b3712e4e6cd5adc6aa58aebbbd640ea0b3a2f8407923a504`
Live params: `xtalk=1`, `settle_us=20`, `read_samples=1`, `discard_first=0`, `recal_disable=1`, `force_ch=-1`

Mid-hold means (middle 60% of each capture):

| Gesture | a0 | a1 | a2 | a3 | Verdict |
|---|---:|---:|---:|---:|---|
| LEFT_UP | -1 | -17317 | -528 | -1 | clean |
| LEFT_DOWN | +13678 | +32767 | +642 | -32768 | bad |
| LEFT_LEFT | -18310 | -14325 | -691 | -5898 | bad |
| LEFT_RIGHT | +32767 | +527 | -492 | -528 | good |
| RIGHT_UP | -1 | +515 | -1 | -32400 | good |
| RIGHT_DOWN | -1 | -14314 | -1 | +16208 | bad |
| RIGHT_LEFT | -8637 | -19370 | -11244 | -2467 | bad |
| RIGHT_RIGHT | -1 | -1 | +32330 | -1 | clean |

Baseline: a0/a1/a3 = -1, **a2 = -528**.

## Pattern

- Four directions are now clean/near-clean: **left-up, left-right, right-up, right-right**.
- Four are still bad: **left-down, left-left, right-down, right-left**.
- The bad directions are the **down/left** side, with strong coupling between **a1/a3** and spills into **a0/a2**.
- The axis response is asymmetric:
  - `a1`: positive reaches full scale, negative stops around -17k.
  - `a0`: positive reaches full scale, negative stops around -18k.
  - `a3`: negative reaches full scale, positive stops around +16k.
- The single static `xtalk` matrix is fitting the up/right directions well, but it is a compromise for down/left. Adding more global matrix terms will trade one direction for another.
- `a2` rest is -528, outside the 216 deadzone. This is a separate small center-offset issue.

## Refinement options, in order

1. **Deadzone / a2 center (cheap).** Increase deadzone to 512–700 or add a small `a2` center offset so -528 is treated as center. This will not fix the cross-talk, but removes the constant right-X offset.
2. **Direction-dependent `xtalk` (best real refinement).** Use two 4×4 matrices: one for the up/right regime and one fitted for down/left, selected from the raw axis signs. This directly addresses why one matrix cannot clean both.
3. **Per-axis asymmetric gain.** The negative a0/a1 and positive a3 are weak. A small per-axis gain/offset stage before the matrix may recover full-scale travel; test one axis at a time.
4. **Clean driver port.** The local `rg-rotate` driver is the right base but uses `iio_read_channel_raw()`, which returns an error on the SC2730 and froze the device. Port it with `iio_read_channel_processed()` and keep only the minimum correction needed; do not copy raw reads.

## Recommendation

Do not keep tuning the current single matrix blindly. The data says the remaining error is direction-dependent. Implement the two-matrix (up/right vs down/left) selection first; add the deadzone/center fix alongside it. The clean-driver port remains the long-term path, but it must use processed reads.
