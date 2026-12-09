# RG405V mainline stick settle/xtalk test — 2026-12-05 20:30

## Setup
- Live module params: `settle_us=3000`, `xtalk=0`, `recal_disable=1`, `force_ch=-1`, `ctl_map=-1`.
- Card DTB already contains `adc-power-ctl1-gpios = <&ap_gpio 19 GPIO_ACTIVE_HIGH>`; hash `5c98b926...` matches the built source. `debugfs` shows `gpio-19 (adc-power-ctl1) out hi`.
- Stick Logger `sticklog-20261205-203027`, status COMPLETE.

## Result
- LEFT_UP: a0 -1720, a1 -32768, a2 -15405, a3 -32639.
- LEFT_LEFT: a0/a1/a2/a3 all -32768.
- RIGHT_UP: a0/a1/a2 all -32768, a3 -32324.
- RIGHT_LEFT: a0 -32592, a1/a2/a3 -32768.
- LEFT_DOWN, LEFT_RIGHT, RIGHT_RIGHT: clean (non-requested axes at center).
- RIGHT_DOWN: failed / marked A.

## Conclusion
- `settle_us=3000` + `xtalk=0` does **not** fix the negative-direction lockstep. The failure is sign-selective: **negative directions couple all four axes**, positive directions are clean.
- Earlier raw capture with `force_ch` pinned and 50 ms between samples was clean (left-Y 182 with others 862/923/880; left-X 229 with others 825/923/804), so the ADC/mux can be clean when the mux is not switching per axis.
- `ctl1` was already active during the earlier logs; it is not the missing piece.
- Restored live `xtalk=1`, `settle_us=20`, `force_ch=-1`; modprobe conf already `settle_us=20 xtalk=1 recal_disable=1`. No reboot needed.

## Next
- Do not keep changing settle; the next useful test is the mux/select/power path (`ctl_map` per-divider already negative) or a vendor-driver/`adc-joystick`+`iio-mux` port.
- `xtalk=1` remains the only setting that keeps the controller usable; it is a band-aid.
