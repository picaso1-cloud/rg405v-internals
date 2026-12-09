# Settle sweep + GPIO trace — 2026-12-05

Device: RG405V ArchR card, kernel `7.2.9-edge-sprd-ums512 #40`.
Driver params during tests: `xtalk=0`, `force_ch=-1`, `recal_disable=1`.
Logs: `sticklog-20261205-205640` (50 ms), `sticklog-20261205-210103` (100 ms).

## Result: settle is not the fix

Both 50 ms and 100 ms still fail in the same sign-selective way:

| Direction | 50 ms | 100 ms |
|---|---|---|
| LEFT_UP | a0 -1058, a1 -32768, a2 -15992, a3 -32768 | a0 -920, a1 -32768, a2 -20392, a3 -32768 |
| LEFT_LEFT | all four negative | a0 -32768; a1/a2/a3 negative |
| RIGHT_UP | all four negative | all four negative |
| RIGHT_LEFT | a0/a1/a3 -32768; a2 -32002 | a0/a1 -28845; a2/a3 -32768 |
| LEFT_DOWN / LEFT_RIGHT / RIGHT_RIGHT | clean positive | clean positive |
| RIGHT_DOWN | failed/A | failed/A |

100 ms is slower and no cleaner. **#1 is closed.**

## GPIO trace at 50 ms

Trace: `/tmp/gpio-sweep-50ms.txt` on device (24,459 lines).
Trace `gpio_value` uses global numbers:

- `655` = `amux-en`
- `676` = `amux-a`
- `677` = `amux-b`

Observed:

- `655` set every **50.369–60.030 ms**, mean **52.048 ms**
- `676` has the same period and toggles once per poll
- `677` toggles with the same sequence
- power GPIOs 16/19/21/22/24 do **not** toggle
- `amux-en` remains asserted

So the driver **does** select one mux state per poll, applies the 50 ms settle, and holds power. The failure happens after the mux select, in the ADC read/conversion/math path — or in the way the selected result is reported. It is not a missing settle, not a power toggle, and not “reads all four axes per poll” at the GPIO level.

## Restored state

`xtalk=Y`, `settle_us=20`, `force_ch=-1`, `recal_disable=1`. No reboot. Card usable.

## Next

#3: add pre-math/raw capture (debugfs or `trace_printk`) for raw, processed, pre-clamp, and final ABS values, then capture left-up/left-left. Compare with `force_ch` raw values:

- if raw is clean and final is clipped → math/read result bug;
- if raw is already clipped → selected-channel ADC conversion/stale sample.
