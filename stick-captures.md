# RG405V stick captures — 2026-12-03

Device: `archr-1fac` at **192.168.1.130** (Wi-Fi). Kernel `7.2.9-edge-sprd-ums512`.
Driver: `rocknix-singleadc-joypad` with the vendor per-axis deadzone math + capture params.

## force_ch test 2026-12-04 — mux does not switch

Left stick held down; `force_ch` set to 0, 1, 2, 3 for 3 s each:

```
ch0..ch3 identical:  ABS_X ≈ -25..-34,  ABS_Y/RX/RY = 0
```

Changing the mux select line has **no effect**; the ADC always reads the same
node. This proves the mainline 7.2 mux/power pads are not being driven/selected
(the pinctrl group's `func4` is not the GPIO function for those pads). The
vendor 5.4 path (legacy GPIO, no joypad pinctrl) is the reference.

Raw log: `stick-captures/2026-12-04-forcech-left-down.log`.

## Vendor capture card 2026-12-04 (32 GB, card-only, no eMMC)

Built to capture the **vendor 5.4 stick stack** live (the same kernel/driver GarlicOS uses)
without touching eMMC or the main ArchR card:

- p1 16 MB U-Boot (Phase-1 `p1-uboot.img`).
- p2 512 MB FAT `BOOTFS`: `vendor.uimg` (5.4.161 from PAC `boot_a.img`), `factory-rg405v.dtb`
  (Android running DT), `capture-initrd.cpio.gz`, extlinux `capture` entry.
- p3 28.6 GB ext4 `LOGS`: capture output.

Initramfs (`tools/capture-init.c`): loads all vendor modules + `singleadcjoy.ko`, mounts p3
ext4, dumps `/sys/kernel/debug/pinctrl/*/pinmux-pins`, `/sys/kernel/debug/gpio`,
`/proc/bus/input/devices`, then runs `tools/sticklog-vendor.c` on `retrogame_joypad`
(vendor axes X/Y/Z/RZ) for 120 s and powers off.

Use: main ArchR card out, 32 GB card in, boot. Screen shows
`capture 120s: MOVE BOTH STICKS NOW`; move both sticks through all directions; wait for
poweroff; pull the card and read the `LOGS` partition (`stick.log`, `pinmux-pins.txt`,
`gpio.txt`, `init.log`). The main ArchR card and eMMC are untouched.

## Axis-mapping fix 2026-12-04

GarlicOS `rg405.h`/live input: the vendor `retrogame_joypad` axes are **X, Y, Z, RZ**
(left = X/Y, right = Z/RZ); its daemon maps Z/RZ to the merged pad's RX/RY. Our 7.2
driver reported **RY, RX, Y, X** (wrong set/order). Fixed the driver to report
**ch0/1 = ABS_X/ABS_Y (left)**, **ch2/3 = ABS_RX/ABS_RY (right)**, so the existing SDL
map `leftx:a0,lefty:a1,rightx:a2,righty:a3` stays valid. Module rebuilt with exact
vermagic and hot-loaded; button pinctrl untouched. The all-channels-same/mux problem is
separate and still open.

## What the captures mean (2026-12-04)

Approximate left-stick values on the vendor-values base (logger order X, Y, RX, RY):

| hold | X | Y | RX | RY |
|---|---|---|---|---|
| idle | 0 | 0 | 0 | 0 |
| down | ≈ +200 | ≈ +200 | ≈ +200 | ≈ +200 |
| up | +1800 | +1800 | +1800 | +1800 |
| left | +1800 | +1800 | +1800 | +1800 |
| right | ≈ −300 | ≈ −300 | ≈ −300 | ≈ −300 |

1. **The four ADC channels are not four independent axes.** Every direction produces the
   same value on all four channels. The ADC/mux is reading one shared node. This rules
   out deadzone, tuning, axis order, per-axis GPIO flags and the four-axis evdev model as
   the fix.
2. **The direction is encoded in the shared signal's sign/magnitude:** up/left saturate
   positive, down is a small positive, right is negative. That is a shared/ladder analog
   front-end (or a mux that is not switching), not four potentiometers.
3. **Idle is 0** with the vendor deadzone + recal; raw rest offsets are ~27–45 and drift.
4. **Pinctrl:** func+misc gives a strong signal and keeps the buttons; func-only gives no
   signal; no-pinctrl breaks dpad/ABXY. The `joypad_pins_misc` bias is needed. But the
   mux select pads still show `(GPIO UNCLAIMED) function func4` in the pinctrl debugfs —
   the pads may be in a peripheral function, so the mux never actually switches.
5. **Two root causes remain:**
   - **(a)** the mux select pads are not in GPIO mode, so the mux never switches and the
     ADC sees the common node;
   - **(b)** the board is a shared resistor ladder and the vendor
     `joypad2touchpanel_abs` synthesis is required.
6. **Decisive next test, no changes:** use the `force_ch` module parameter to pin the mux
   to channel 0/1/2/3 while one direction is held. If all four settings return the same
   value, it is (a) — the mux is not switching. If they differ, the mux switches and the
   read/mapping is wrong.
7. The DTS flag permutations are exhausted. The fix is the correct mux pad function (or
   the vendor 5.4 kernel) for (a), or porting the vendor synthesis for (b).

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
| idle | left | 8607/8758/8607/8758 | 118 | transient after hot-swap; steady idle later = 0 |
| **up** | **left** | **0 → 32767 / 32767 / 32767 / 32767** | saturated | **valid hold** (first capture after the cue; user held ~40 s) |
| down | left | X 191–201, Y 171–198, RX 171–197, RY 187–205 (last 0.5 s) | ~50 | vendor-values base; mostly idle log, weak vs UP max |
| **up (2nd)** | **left** | **1800/1800/1800/1800 for 22.9 s** | 1800 | vendor-values base; hold started before logger, so no idle prefix; saturated |
| **left** | **left** | **1800/1800/1800/1800 for 25 s** | 1800 | vendor-values base; hold started before logger; saturated |
| right | left | X/Y/RX/RY ≈ −296/−312/−304/−296 for ~21 s | ~−170 | vendor-values base; all axes together; weak |
| up/down/left/right | right | — | — | pending user |

### Down attempt 2026-12-04 — INVALID (no signal)

DTB: **func-only** variant (`pinctrl-0 = <&joypad_pins_func>`, the `joypad_pins_misc`
input/pull-up group removed). 225 samples over 22.4 s, deadzone 0, recal off:

```
axis  min   max   median
0     -48    47   -27
1     -45    53   -25
2     -45    53    27
3     -51    47   -27
```

No plateau; the stick hold did not register. The func-only variant made the mux/ADC
unreadable. Raw log: `stick-captures/2026-12-04-left-down-func-only.log`.

**Do not use the func-only DTB for direction captures.** Use the last strong-signal
base `out/dtb-joypad-vendor-values.dtb` (func+misc).

### Down capture 2026-12-04 (vendor-values base) — weak

189 samples over 18.8 s; base `0/0/0/0`. Only the last ~0.5 s (t=184.7…185.1) shows a
plateau:

```
X 191–201, Y 171–198, RX 171–197, RY 187–205    (logger order X, Y, RX, RY)
```

All four axes move together again, and the down deflection is weak (~11 % of full scale)
compared with the earlier held-UP all-max. The hold happened at the end of the log. This
is the one-sided/weak-down hardware behavior; the mux still does not isolate. Raw log:
`stick-captures/2026-12-04-left-down-vendor-values.log`.

### Up capture 2026-12-04 (vendor-values base) — saturated

230 samples over 22.9 s; **first and last sample both `1800/1800/1800/1800`**. The hold
started before the logger, so there is no idle prefix. All four axes are saturated the
whole time — the mux is stuck, and UP is the opposite extreme of the weak DOWN
(~200). Raw log: `stick-captures/2026-12-04-left-up-vendor-values.log`.

### Right capture 2026-12-04 (vendor-values base) — weak, all axes

218 samples over 21.7 s. First sample `24/0/0/0`, then the whole hold sits at
`X −296, Y −312, RX −304, RY −296`; the last samples return to `0/0/0/0`. All four axes
move together and right is weak (~17 % of full scale). Raw log:
`stick-captures/2026-12-04-left-right-vendor-values.log`.

Summary so far (vendor-values base): idle `0`; **down** ≈ `+200`; **up** = `+1800`
(saturated); **right** ≈ `−300`; **left** = `+1800` (saturated). Magnitudes differ by
direction but all four axes always move together — the mux is not isolating channels.

### Left capture 2026-12-04 (vendor-values base) — saturated

251 samples over 25.0 s; **every sample `1800/1800/1800/1800`**. The hold started before
the logger, so there is no idle prefix. LEFT saturates all four axes exactly like UP.
Raw log: `stick-captures/2026-12-04-left-left-vendor-values.log`.

### Clean-reset regression 2026-12-04 — buttons broke

Trying the factory-like **no-pinctrl** DTB removed the shared joypad pinctrl, which also
covers the button pads. The result: dpad and A/B/X/Y stopped working. The `func-only`
variant was no better (stick unreadable). Reverted to
`dtb-joypad-vendor-values.dtb` (func+misc): buttons are back, Wi-Fi is up, and the device
now has the static management IP **192.168.1.130**. Lesson: **the pinctrl groups are
shared with the buttons; split the stick pins, never delete the whole group.**

### Held-UP analysis

Holding the left stick **up** drives **all four** channels to the positive rail, one after
the other as the driver samples them. The stick signal is strong; the **mux is stuck on one
channel**. This is not a deadzone/scaling problem.

The joypad pinctrl group (`joypad_pins_func` + `joypad_pins_misc`) came from the RG Rotate
reference: it muxes `RFSDA0/RFSCK0/RFSEN0/RFSEN1/RFCTL6/RFCTL7/IIS3DO` (`func4`) and applies
`input-enable` + pull-up to the same pads. The **factory RG405V `singleadc-joypad` node has
no pinctrl at all**. The next test is the no-pinctrl DTB
(`out/dtb-joypad-no-pinctrl.dtb`), which leaves the pads to the GPIO requests.

### Access note (2026-12-03)

After the func-only DTB reboot the device is on **192.168.11.100**; the laptop is on
192.168.1.188. Same SSID but the AP is not routing between the subnets, so SSH is
unreachable. Next access path: USB gadget (`192.168.7.2` + `/dev/ttyACM0`) or pull the card.
A static logger is ready at `tools/sticklog.c` (sample all four axes every 100 ms) so every
direction can be captured in one session before changing anything else.

## Current config on the card

- `dtb-joypad-vendor-values.dtb`: EN ACTIVE_LOW, ctl1 restored, vendor deadzone 216,
  poll 4 ms, pinctrl present.
- module: vendor per-axis math + `deadzone_override` + `recal_disable`.
- `DEVICE_WIFI=wlan0` in `/etc/profile.d/100-rg405v-device.sh`.
- ArchR update cancelled; `linux` added to `IgnorePkg` and the guard hook.
