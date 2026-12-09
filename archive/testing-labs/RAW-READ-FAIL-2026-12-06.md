# Raw IIO read failure — 2026-12-06

## Test
- Built a temporary module with `iio_read_channel_processed()` replaced by `iio_read_channel_raw()`.
- Module SHA256: `983226f0a149db1b8f50b9df5a7cd3d69c7cb8debef77ad34118587069360c55`
- Deployed to `/usr/lib/modules/7.2.9-edge-sprd-ums512/extra/rocknix-singleadc-joypad.ko`
- Live params: `xtalk=0 settle_us=20 read_samples=1 discard_first=0 recal_disable=1 force_ch=-1`

## Result
- Device froze during use and again on boot.
- SD journal (`/storage/.cache/log/journal/...`) shows repeated kernel messages:
  - `rocknix-singleadc-joypad joypad-adc: read failed axis 0`
  - `... axis 1`, `... axis 2`, `... axis 3`
  - `joypad_adc_check: 1862 callbacks suppressed` (thousands of occurrences)
- No kernel `Oops`/`BUG:`/`panic`/`Call trace`; this was a **read-error/log flood**, not a kernel panic.
- Therefore `iio_read_channel_raw()` is not usable on this SC2730/IIO channel; the processed path is required.

## Recovery
- Restored the last known-booting debug module:
  - `/usr/lib/modules/7.2.9-edge-sprd-ums512/extra/rocknix-singleadc-joypad.ko` SHA256 `4ea8aa305a6fd057b3712e4e6cd5adc6aa58aebbbd640ea0b3a2f8407923a504`
- Raw module preserved as `.bad-raw-983226f0`.
- `modprobe.d/rocknix-joypad.conf` remains:
  `options rocknix_singleadc_joypad settle_us=20 xtalk=1 recal_disable=1`
- Card unmounted cleanly.

## Consequence for the clean-driver port
- The local `rg-rotate` 7.1 driver uses `iio_read_channel_raw()`; on this device that path fails. A straight copy would reproduce the same failure.
- Port the clean driver's state machine/select/tuning logic but keep `iio_read_channel_processed()` (or fix the SC2730 raw channel first).
