# RG405V stick captures — 2026-12-03

Device: `archr-1fac` at **192.168.1.130** (Wi-Fi). Kernel `7.2.9-edge-sprd-ums512`.
Driver: `rocknix-singleadc-joypad` with the vendor per-axis deadzone math + capture params.

## Capture protocol

For each hold:

1. Set the clean-capture state:
   `echo Y > /sys/module/rocknix_singleadc_joypad/parameters/recal_disable`
   `echo 0 > /sys/module/rocknix_singleadc_joypad/parameters/deadzone_override`
2. Hold the stick in the named direction for ~3 s.
3. `timeout 3 jstest /dev/input/js0 | tr '\r' '\n' | tail -5`
4. Restore:
   `echo -1 > .../deadzone_override`
   `echo N > .../recal_disable`

`jstest` axis order: 0 = ABS_RY, 1 = ABS_RX, 2 = ABS_Y, 3 = ABS_X.
Raw pre-tuning value ≈ reported / 4.

## Idle baseline (no input)

With `deadzone_override=0`, `recal_disable=Y`:

```
Axes: 0: 8607  1: 8758  2: 8607  3: 8758   (jstest units)
```

That is ≈ **473 ABS post-tuning**, ≈ **118 pre-tuning**; the baseline is not perfectly
stable and can drift higher (~334 pre-tuning is what the deadzone-216 subtract test
implies). With the vendor deadzone (216) and periodic recal enabled, idle reports **0**.
This is the cross-bleed/rest offset that the vendor deadzone hides.

## Held captures

| direction | stick | axes (jstest) | raw ≈ /4 | notes |
|---|---|---|---|---|
| idle | left | 8607/8758/8607/8758 | 118 | baseline, deadzone 0 |
| up | left | — | — | pending user |
| down | left | — | — | pending user |
| left | left | — | — | pending user |
| right | left | — | — | pending user |
| up/down/left/right | right | — | — | pending user |

## Current config on the card

- `dtb-joypad-vendor-values.dtb`: EN ACTIVE_LOW, ctl1 restored, vendor deadzone 216,
  poll 4 ms, pinctrl present.
- module: vendor per-axis math + `deadzone_override` + `recal_disable`.
- `DEVICE_WIFI=wlan0` in `/etc/profile.d/100-rg405v-device.sh`.
- ArchR update cancelled; `linux` added to `IgnorePkg` and the guard hook.
