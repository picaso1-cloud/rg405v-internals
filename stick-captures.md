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

**Current main idle (2026-12-03, device untouched, capture params active):**

```
Axes: 0: 0  1: 0  2: 0  3: 0   Buttons: all off   (jstest units)
```

All four axes report **0** both with `deadzone_override=0` + `recal_disable=Y` and with
the vendor defaults (`216` + recal on). The earlier 8607/8758 reading was a transient
immediately after the module hot-swap, before the first recal settled; it is not the
steady idle.

The driver's `cal` is therefore correct at rest right now. Held-direction captures are
the next data point.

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
