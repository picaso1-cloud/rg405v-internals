# HANDOFF — 2026-12-04 · RG405V (ArchR): sticks finally isolated, Wi-Fi UI fixed, pad tester shipped

Read with: `HANDOFF-ARCH-2026-12-03.md` (previous state), `STICK-AND-DTS-REVIEW.md`
(the review brief), `29-phase1-backup-and-r36s-port.md` (§8–§11 live logs),
**`KERNEL-COMPARE-GAMEPAD-2026-12-04.md`** (GarlicOS 5.4 vs 7.2 driver/axis/
calibration comparison — read before changing the stick code again).
**2026-12-05 update:** the GammaOS Next flash and vendor stick capture are
done — see `GAMMAOS-STICK-CAPTURE-2026-12-05.md`. The eMMC now runs GammaOS
Next v1.1 Lite; the ArchR card is out of the device and unchanged. The rest of
this file is the **ArchR card** state and remains valid when that card is
inserted. Everything needed to resume is in `progress-2026-12-04/`.

---

## 0. TL;DR — where we stopped

- **The stuck-mux root cause is solved.** `amux-a/b` (gpio 36/37 = RFFE0_SCK/SDA)
  and `adc-power-ctl1..4` (gpio 19/21/22/24 = RFCTL0/2/3/5) were still in
  **func1 (RF)**, so the driver's GPIO writes never reached the pads. They are
  now forced to **func4 (GPIO)** by a new `joypad-pins-amux` pinctrl group.
- **The PMIC ADC channel scale is now 1**, like the vendor driver
  (`iio_write_channel_attribute(chan, 1, 0, IIO_CHAN_INFO_SCALE)`). At the
  default scale 0 the channel saturated around 1.2 V and coupled into the other
  mux channels.
- **Physical channel map measured:** left X = mux ch3, left Y = ch2,
  right X = ch1, right Y = ch0. DTS now uses
  `amux-channel-mapping = <3 2 1 0>` and inverts all four axes (the vendor
  maths is `max - adc*scale`, the opposite sign of `adc*scale - cal`).
- **Cross-talk is real and remains at the extremes.** A 4×4 inverse-response
  matrix (`xtalk=1`) was added and improves things, but the unit is out of
  spec and the matrix was measured with imprecise movements. Primary axes are
  correct; there is still ghosting at max deflection, right-down is weak, and
  holding at max used to re-centre (fixed live by `recal_disable=1`).
- **Wi-Fi launcher bug fixed.** `wifictl` printed dBm; the ArchR launcher
  parses signal as a **u8 0..100**, so every AP was dropped (empty list +
  crash). `wifictl` now emits 0..100 and also implements `probe`, `reconnect`,
  `saved-key`.
- **Standalone SDL2 pad tester built and installed** (`rg405v-padtest`, port
  `Controller Tester.sh`), with a Start+Select hold-to-exit. The launcher was
  restarted so the Ports entry appears.
- **2026-12-05: GammaOS Next v1.1 Lite is flashed on eMMC; the vendor capture
  is clean.** All four axes reach ±1800, right-down is full, other axes stay at
  0, and `remapkey_*` is all zero. The ArchR `xtalk=1` matrix was masking a
  **mainline read-path** problem, not hardware. See
  `GAMMAOS-STICK-CAPTURE-2026-12-05.md` and §6.4.

---

## 1. Device state (2026-12-04, end of session)

**2026-12-05:** the eMMC is now **GammaOS Next v1.1 Lite (Android 14)**; the
ArchR card is out of the device and unchanged. The rows below describe the
ArchR card (when inserted). The eMMC factory Android was wiped by the GammaOS
flash; the verified SPD unbricker `.pac` restores stock V1.23 if needed.

| layer | state |
|---|---|
| card | p1 U-Boot · p2 bootfs (512 MiB vfat `BOOTFS`) · p3 ArchR-R36S rootfs 238 GiB |
| kernel | **7.2.9-edge-sprd-ums512 #40**, Oct 26 build (`Image.uimg` on p2) |
| DTB | p2 `/dtb/base618/ums512-rg405v-touch.dtb` (the new pinctrl + map + invert build) |
| launcher | sway 640×480 + `archr-launcher-session.service`; restarted 2026-12-04 |
| Wi-Fi | **HOME-NETWORK** (2.4 GHz, BSS 9c:9d:7e:92:5e:a4), IP **192.168.31.129** |
| SSH | **blocked from the laptop today** — same subnet but `No route to host`; looks like AP/client isolation. Use the USB serial console. |
| serial | `/dev/ttyACM0`, root bash via `serial-console.service`; `tools/console5.py` works |
| USB gadget | `0525:a4a7` CDC ACM, console on `ttyGS0` |
| buttons | all 16 + Home/Back work |
| sticks | primary axes correct after mapping; residual cross-talk/extreme artifacts; see §4 |
| pad tester | `/usr/bin/rg405v-padtest` + Tools/Ports **Controller Tester** |
| stick logger | `/usr/bin/rg405v-padlog` + Tools **Stick Logger**; logs in `/storage/roms/ports/controller-logs/` |
| module | **Z/RZ candidate** `rocknix-singleadc-joypad-zrz.ko` (right stick ABS_Z/ABS_RZ); stable RX/RY backup `.bak-rxry-stable` |
| modprobe | `/etc/modprobe.d/rocknix-joypad.conf` = `options rocknix_singleadc_joypad settle_us=20 xtalk=1 recal_disable=1` (candidate; `.bak-3000` has the previous 3000) |
| cmdline | `extlinux.conf` base618 append includes `clk_ignore_unused` (PWM race workaround) |

Live module parameters at the end:

```
xtalk=Y  recal_disable=Y  settle_us=20  addr_map=-1  force_ch=-1  ctl_map=-1
in_voltage2_scale=1
```

The DTS is authoritative for mapping/inversion/pinctrl; the modprobe options
persist `xtalk`, `recal_disable`, `settle_us` across reboot.

**Card state 2026-12-05 — boot test pending:** the card was switched to
`rocknix-singleadc-joypad-zrz.ko` (right stick **ABS_Z/ABS_RZ**, matching
GarlicOS/stock) + `settle_us=20` (the vendor 10–20 µs timing), keeping the
final DTB, `xtalk=1`, `recal_disable=1`. Backups on p3:
`...bak-rxry-stable`, `...bak-scale`, `...bak-20261204`,
`/storage/.config/modprobe.d/rocknix-joypad.conf.bak-3000`, and
`/storage/.config/modprobe.d/REVERT-joypad.txt`.

On first boot check `/proc/bus/input/devices`: `RG405V Joypad` should show
**`ABS=27`** (X,Y,Z,RZ) instead of `1b` (X,Y,RX,RY). If the sticks lockstep
or feel worse, first run (no card swap):

```
echo 3000 > /sys/module/rocknix_singleadc_joypad/parameters/settle_us
```

---

## 2. What was fixed in this session

### 2.1 Mux select / ADC power pads were not GPIOs (the real stick bug)

The Unisoc U-Boot board map `board/spreadtrum/ums512_1h10/gpio_pin.c`
(`rg-rotate-linux/src/u-boot/...`) gives the real gpio→pad table. The relevant
lines:

```
gpio 15 -> REG_PIN_RFFE1_SCK     gpio 16 -> REG_PIN_RFFE1_SDA
gpio 19 -> REG_PIN_RFCTL0        gpio 21 -> REG_PIN_RFCTL2
gpio 22 -> REG_PIN_RFCTL3        gpio 24 -> REG_PIN_RFCTL5
gpio 36 -> REG_PIN_RFFE0_SCK     gpio 37 -> REG_PIN_RFFE0_SDA
gpio 1/2/3/14/25/26/30/55/86/87/88/97/112/113/116/124/125/126 -> the buttons
```

Before the fix, the mainline pinctrl `pinconf-pins` showed:

```
UMS512_RFFE0_SCK 0x0   UMS512_RFFE0_SDA 0x0
UMS512_RFCTL0   0x0   UMS512_RFCTL2    0x0
UMS512_RFCTL3   0x0   UMS512_RFCTL5    0x0
UMS512_RFFE1_*  0x30  (already func4)
```

`0x0` = func1 (RF). The driver was toggling the GPIO data register, but the
pad stayed routed to the RF front-end. Result: the 4:1 mux never switched, all
four reads saw the same wiper (the “all axes staircase” in evtest).

Added to `ums512-rg405v-touch.dts`:

```dts
joypad_pins_amux: joypad-pins-amux {
    pins = "UMS512_RFFE0_SCK", "UMS512_RFFE0_SDA",
           "UMS512_RFFE1_SCK", "UMS512_RFFE1_SDA",
           "UMS512_RFCTL0", "UMS512_RFCTL2",
           "UMS512_RFCTL3", "UMS512_RFCTL5";
    function = "func4";
};
...
pinctrl-0 = <&joypad_pins_func &joypad_pins_misc &joypad_pins_amux>;
```

After deploy all eight read `0x30` (func4). **Do not remove the shared
`joypad_pins_func` group** — it covers the button pads.

### 2.2 ADC scale = 1 (vendor behaviour)

The vendor `singleadcjoy.ko` calls, in probe,

```
iio_write_channel_attribute(amux->iio_ch, 1, 0, IIO_CHAN_INFO_SCALE)
```

(disassembly at 0x45cc: `w1=1, w2=0, w3=2`; `w3=2` is
`IIO_CHAN_INFO_SCALE`). Our driver now does the same. The sc27xx `write_raw`
returns `IIO_VAL_INT` (1) even on success, so only a negative return is an
error.

`/sys/bus/iio/devices/iio:device0/in_voltage2_scale` is now `1`, and the
driver logs `amux ADC scale set to 1`. This removed the 1.2 V saturation /
coupling that happened at scale 0.

### 2.3 Channel map and signs

Measured with `force_ch` and with the pin-cycled logger
(`/tmp/chanmap.py`, kept in `progress-2026-12-04/` notes below):

| physical axis | mux channel (our `force_ch` value) | extrema seen |
|---|---|---|
| left X | **ch3** | rest 925 → 246 (right) |
| left Y | **ch2** | rest 804 → 1384 (up) |
| right X | **ch1** | rest 923 → 259 (right) |
| right Y | **ch0** | rest 882 → 1453 (up) |

The driver's fixed report order is X, Y, RX, RY, so:

```dts
amux-channel-mapping = <3 2 1 0>;
invert-absx;
invert-absy;
invert-absrx;
invert-absry;
```

Why the inversions: the vendor maths is
`value = max - processed*scale - cal` (disassembly: `madd w22, w8, w9, w11`
with `w11 = max`, after a `-0.973*processed` magic), i.e. the **negative** of
our `processed*scale - cal`. Inverting all four reproduces the stock
direction (up/left negative in evdev/SDL).

**Card status:** the card currently boots the **Z/RZ candidate** (right stick
ABS_Z/ABS_RZ, stock parity) with `settle_us=20`; the stable RX/RY module is
`rocknix-singleadc-joypad.ko.bak-rxry-stable` on p3. Boot test pending — see
§1. If it is worse, the module/conf are backed up and
`REVERT-joypad.txt` is on the card.

### 2.4 Cross-talk correction (`xtalk`)

The unit's wipers are coupled: moving one wiper lifts/sinks the other mux
channels. Measured response matrix (driver report order X,Y,RX,RY; channels
c3,c2,c1,c0; processed-mV deltas at full-ish deflection):

```
A = [ -685,   69,   -2,  289 ]   # X  reads c3
    [   73,  579,    1,  495 ]   # Y  reads c2
    [    0,  199, -687,  352 ]   # RX reads c1
    [  -42,  395,  -48,  560 ]   # RY reads c0
```

The inverse response, scaled ×1000 and applied to the four
`(raw*scale - cal)` values **before** the deadzone, is the `xtalk_c` table in
the driver:

```
xtalk_c[4][4] = {
 {  576,   347,   43, -631 },
 {  240,  1422,  102,-1446 },
 {   45,   141,  534, -483 },
 { -202, -1001, -110, 1559 },
};
```

Enable with `xtalk=1` (module param; persisted in the modprobe file). This is
the current best-effort; it is **approximate** because the matrix was measured
with human single-axis movements, and the coupling is nonlinear at the
extremes. It should be re-derived from clean Android capture (§6).

### 2.5 Recalibration at max hold disabled

The driver re-centres `cal` after every ~1.2 s of stable input. Holding a stick
at the edge is “stable”, so the calibration snapped and the pointer jumped /
vibrated. `recal_disable=1` (live + persisted) stops that. If baseline drift
returns, re-enable it only when no axis pair is deflected.

### 2.6 `ctl_map` per-divider power experiment — negative result

The driver now stores `adc-power-ctl1..4` and can drive only the selected
channel's ctl line (`ctl_map >= 0`). Sweep result at rest (`force_ch` ch0..3 ×
ctl 0..3) was the **same rest value for every ctl choice** (e.g. ch0
~882-903 mV regardless). Conclusion: the ctl lines are **not** per-divider
power switches; leave `ctl_map=-1` (all high), as the vendor does. The code is
kept for future experiments.

### 2.7 Wi-Fi launcher list (empty + crash) — fixed

The launcher parses `wifictl scanlist --detail` as:

```
ssid<TAB>security<TAB>signal(u8 0..100)<TAB>connected<TAB>known
```

(`crates/archr-ui/src/settings/network.rs::parse_scanlist`). Our old
`wifictl` printed **dBm** (`-63`), so `.parse::<u8>()` failed on every line and
the list was empty. `wifictl` now prints a 0..100 quality
(`min(100, max(0, (dBm+100)*2))`), and implements `probe`, `reconnect`,
`saved-key <ssid>` in addition to `scanlist/connect/forget/enable/disable/
boot-off`. Verified: 24 APs, `CPE-C391 WPA2 100 1 1`, `saved-key` returns the
psk.

Source of truth: `rg405v-kernel/artifacts/rootfs-overlay/usr/bin/wifictl`
(installed as `/usr/bin/wifictl.real`; the 4-line `/usr/bin/wifictl` wrapper
logs args/output to `/tmp/wifictl.log`).

Note: the script's `connect` waits only ~15 s; on a slow association it can
return 1 even though wpa_supplicant connects a few seconds later. Check
`iw dev wlan0 link` and `ip -4 addr show wlan0` before retrying.

### 2.8 Controller tester app

`rg405v-padtest` is a standalone SDL2 app (no launcher rebuild needed):

- draws both sticks, every joystick button (GameController names + raw `bN`),
  the hat, all axis bars, `TESTED buttons/axes` and a `MISSING:` list;
- **hold START+SELECT ~2 s to exit** (progress bar), Esc/Q also exits;
- opens the first joystick/controller; labels from the SDL mapping.

Files: `rg405v-kernel/artifacts/padtest/padtest.c`, `padtest` (aarch64),
`Controller Tester.sh`, `gamelist.xml`. Installed:

```
/usr/bin/rg405v-padtest
/storage/roms/ports/Controller Tester.sh
/storage/roms/ports/gamelist.xml   (backup .bak)
```

Build (host has SDL2 headers; link against the device's libs copied to
`/tmp/rg405v-sysroot/usr/lib`):

```
aarch64-linux-gnu-gcc -O2 -Wall -Wextra -D_GNU_SOURCE \
  -I/usr/include/SDL2 padtest.c \
  -L/tmp/rg405v-sysroot/usr/lib -lSDL2 -lSDL2_ttf \
  -Wl,--allow-shlib-undefined -lm -o padtest
```

Launch from the launcher: **Tools → Controller Tester** (also still in
**Ports → Controller Tester**; the launcher was restarted after the entries
were added). Manual launch over serial:

```
systemd-run --unit=padtest --collect /tmp/run-padtest.sh
```

where `/tmp/run-padtest.sh` sets `XDG_RUNTIME_DIR=/var/run/0-runtime-dir`,
`WAYLAND_DISPLAY=wayland-1`, `SDL_VIDEODRIVER=wayland`,
`SDL_GAMECONTROLLERCONFIG_FILE=/storage/.config/SDL-GameControllerDB/gamecontrollerdb.txt`
and execs `/usr/bin/rg405v-padtest`.

The tester was the tool used to discover the mapping/sign/cross-talk. Keep it.

### 2.9 Stick Logger app (2026-12-05)

A **separate clone** of the tester, so the tester is never modified:
`padtest_logger.c` → `/usr/bin/rg405v-padlog`, Tools entry **Stick Logger**
(`/storage/.config/modules/Stick Logger.sh`). It is a guided 8-direction
recorder for deriving the remaining cross-talk/non-linearity.

Usage:

1. **Hold Y 5 s** to enter logger mode (progress bar); hold **Y 5 s** again to
   stop at any time.
2. Center both sticks for a 1.5 s baseline.
3. It asks for `LEFT_UP`, `LEFT_DOWN`, `LEFT_LEFT`, `LEFT_RIGHT`,
   `RIGHT_UP`, `RIGHT_DOWN`, `RIGHT_LEFT`, `RIGHT_RIGHT`; center, then hold
   the requested direction. Each gesture logs 3 s at ~50 Hz and advances.
4. **A** marks a non-responsive direction failed/skipped (also works while
   waiting, so the logger cannot get stuck); **B** aborts the routine.
5. Done screen shows the CSV + summary paths; **A** returns to the tester.

Logs (`/storage/roms/ports/controller-logs/`):

```
sticklog-YYYYMMDD-HHMMSS.csv
sticklog-YYYYMMDD-HHMMSS-summary.txt
```

CSV: `time_ms,phase,gesture,sample,a0,a1,a2,a3,hat,btn_mask` — raw axes
(`a0/a1` left, `a2/a3` right), hat and a 64-bit button bitmask; `phase` is
`baseline`/`capture`, `gesture` is `CENTER`/`LEFT_UP`/.... The summary gives
per-gesture min/max/mean/range for all four axes and **cross-talk** of every
other axis as a percentage of the requested-axis range, plus failed and
released-early flags. Pull the whole directory off the device for analysis.

Build: `rg405v-kernel/artifacts/padtest/padtest_logger.c`;
`./build-logger.sh` (same sysroot as the tester). The original
`rg405v-padtest` and its binaries are untouched.

---

## 3. Evidence used

- `pinconf-pins` before/after: RFFE0_SCK/SDA and RFCTL0/2/3/5 `0x0` → `0x30`.
- `force_ch` rest values at scale 1: **ch0 882, ch1 923, ch2 804, ch3 925 mV**
  (distinct → the mux does isolate at rest).
- Pin-cycled logger (`force_ch` 0..3, read `in_voltage2_input`) with one stick
  held at a time: left UP → ch2 high; left RIGHT → ch3 low; right UP → ch0
  high; right RIGHT → ch1 low.
- evtest `ABS_X/Y/RX/RY` under the old and new mapping; the “all four staircase”
  before the pinctrl fix vs. independent axes after.
- Vendor `singleadcjoy.ko` disassembly:
  - GPIOS raw levels (ctl/power-en/a/b high, EN low; tables `[0,1,0,1]`,
    `[0,0,1,1]`);
  - `iio_write_channel_attribute(..., 1, 0, IIO_CHAN_INFO_SCALE)` in probe;
  - axis maths `max - processed*scale + tuning`, deadzone 216, tuning 400,
    poll 4, scale 2.
- Stock RG405V DT (recon): `amux-a=36`, `amux-b=37`, `amux-en=15`,
  `ctl1..4=19/21/22/24`, `power-en=16`, `vddldo1`, same tuning values.
- GammaOS issues #154/#185: these units have out-of-spec sticks; stock hides it
  with increased scaling and heavy cardinal snapping; a custom CSV
  (`retrogamepad2xbox`) is used on Android.
- **Comparison report:** `KERNEL-COMPARE-GAMEPAD-2026-12-04.md`. Key results:
  the sc2730 ADC conversion/ratios/nvmem calibration are **identical** to
  vendor 5.4; GarlicOS exposes **ABS X,Y,Z,RZ** (ours X,Y,RX,RY), polls from a
  **delayed work** with a **10–20 µs** settle (ours input-polldev, 3 ms), and
  `singleadcjoy.ko` exposes **`adc_cal`, `adc_lx/ly/rx/ry`, `amux_debug` and
  `remapkey_*`** (userspace calibration + touch/zone snapping). Stock
  Android/GammaOS hides the hardware cross-talk in that userspace layer; the
  7.2 evdev path has no equivalent.

---

## 4. Remaining stick problems (what to fix next)

Current behaviour (tester, 2026-12-04 evening, `xtalk=Y`, `recal_disable=Y`):

- Primary axes and directions are correct: left up/down/right/left moves the
  left pointer; right up/right moves the right pointer.
- **Ghosting remains at max deflection**, e.g. left-left also pulls left-Y up;
  right-up makes the left pointer drift down (mirror); max-right/max-down
  causes a small jump; the pointers flicker a little at max.
- **Right-down is weak/none** — the right Y pot's down range may be much
  smaller than up; needs a per-direction gain/offset.
- **Right-left / left near max** produces a jump to “middle left”, likely the
  nonlinear coupling + clamp.
- The `xtalk` matrix is an average; the coupling is not linear at the edges.
- `recal_disable=1` is now on to stop max-hold re-centring; watch for baseline
  drift over long sessions.
- `ctl_map`/per-divider power is **not** the answer (negative sweep).

**Stick Logger captures, 2026-12-05** (`progress-2026-12-04/logs/`):

- `xtalk=1` (162154): `LEFT_UP`, `RIGHT_UP`, `RIGHT_RIGHT` are clean;
  `LEFT_DOWN`/`RIGHT_DOWN` show strong left-Y ↔ right-Y anti-coupling;
  `RIGHT_LEFT` is weak and every axis moves.
- `xtalk=0` (162643): the raw response is **direction-dependent**. Down/right
  directions are clean (`LEFT_DOWN` = a1 +32767 only, `LEFT_RIGHT` = a0
  +32476 only, `RIGHT_RIGHT` = a2 +32767 only), while up/left directions drive
  **all four axes** to the negative rail (common-mode/mux) and clamp.
- The `xtalk_c` matrix is an inverse/gain compromise: it cleans the up/left
  common-mode but **introduces** the a1↔a3 anti-coupling on the raw-clean
  `LEFT_DOWN` (raw a1 only → matrix a1 +23230, a3 −30340). A single linear
  matrix cannot satisfy both. Live `xtalk` was restored to **1**; the raw
  capture is kept for comparison.
- Conclusion: the stock userspace per-axis/per-direction calibration
  (`adc_cal`/`remapkey`) is the right model; one 4×4 matrix is not enough.

Do **not** spend more time guessing the values from ArchR. The next phase
should capture the vendor driver on Android (§6) and build the calibration
from that.

---

## 5. Files, artifacts, and recipes

### 5.1 Authoritative sources

| file | what |
|---|---|
| `rg405v-kernel/linux-mainline-sprd/arch/arm64/boot/dts/sprd/ums512-rg405v-touch.dts` | live DTS: pinctrl, map, invert, panel, buttons |
| `rg405v-kernel/artifacts/rocknix-joypad/rocknix-singleadc-joypad.c` | live driver: scale=1, ctl_map, xtalk, PWM namespace |
| `rg405v-kernel/artifacts/rootfs-overlay/usr/bin/wifictl` | Wi-Fi backend (0..100 signal, probe/reconnect/saved-key) |
| `rg405v-kernel/artifacts/padtest/` | SDL2 tester source/binary + port script + gamelist |
| `rg405v-internals/device-tree/ums512-rg405v-touch.dts` | synced copy of the DTS in this repo |
| `rg405v-internals/progress-2026-12-04/` | snapshot of all of the above + built `.ko`/`.dtb` |
| `progress-2026-12-04/rocknix-singleadc-joypad-zrz.c` / `.ko` | candidate: right stick ABS_Z/ABS_RZ (stock parity) |
| `progress-2026-12-04/rocknix-joypad.modprobe-zrz.conf` | candidate: `settle_us=20 xtalk=1 recal_disable=1` |
| `progress-2026-12-04/README.md` | card state 2026-12-05, install/revert commands |

### 5.2 DTB build

```
cd rg405v-kernel/linux-mainline-sprd
gcc -E -nostdinc -undef -x assembler-with-cpp \
  -I arch/arm64/boot/dts -I arch/arm64/boot/dts/sprd -I include \
  arch/arm64/boot/dts/sprd/ums512-rg405v-touch.dts > /tmp/t.i.dts
scripts/dtc/dtc -I dts -O dtb -o /tmp/ums512-rg405v-touch.dtb /tmp/t.i.dts
```

Deploy: scp to the device, `mount /dev/mmcblk0p2 /mnt/p2`, backup and copy to
`/mnt/p2/dtb/base618/ums512-rg405v-touch.dtb`, `sync`, `umount`, reboot.

### 5.3 Module build (important: `DEVICE=` must not be empty)

The artifact `Makefile` has

```
ifeq ($(DEVICE),$(filter $(DEVICE), S922X RK3588)) ... rocknix-joypad.o
else ifeq ($(DEVICE),$(filter $(DEVICE), H700 RK3399)) ... rocknix-singleadc-joypad.o
else ... both
```

With `DEVICE` empty the first condition matches (both sides empty) and only
`rocknix-joypad.o` is built. Use **`DEVICE=H700`** to build the single-ADC
module:

```
cd rg405v-kernel/linux-mainline-sprd
make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- \
  M=../artifacts/rocknix-joypad DEVICE=H700 modules
```

Also required: `MODULE_IMPORT_NS("PWM")` (the 7.2 kernel enforces the PWM
namespace for `devm_pwm_get`/`pwm_apply_might_sleep`); `MODULE_LICENSE` is at
the end of the source.

Deploy:

```
M=/usr/lib/modules/7.2.9-edge-sprd-ums512/extra/rocknix-singleadc-joypad.ko
scp rocknix-singleadc-joypad.ko root@<device>:$M
depmod -a 7.2.9-edge-sprd-ums512
reboot
```

The module vermagic is `7.2.9-edge-sprd-ums512 SMP preempt mod_unload aarch64`.

### 5.4 Live parameters / tests

```
P=/sys/module/rocknix_singleadc_joypad/parameters
echo 1 > $P/xtalk
echo 1 > $P/recal_disable
echo 20 > $P/settle_us          # vendor value; current card uses 20
echo 3000 > $P/settle_us        # revert if the 20 us settle causes lockstep
echo -1 > $P/addr_map          # identity; DTS map <3 2 1 0> does the work
echo -1 > $P/ctl_map           # all ctl high (negative experiment result)
echo <0..3> > $P/force_ch      # diagnostic: pin the mux
cat /sys/bus/iio/devices/iio:device0/in_voltage2_input
```

`addr_map=531` was used live before the DTS was changed to `<3 2 1 0>`; do not
set both (they compose).

### 5.5 Boot/console workarounds already on the card

- `extlinux.conf` base618 append has `clk_ignore_unused`. The **Oct 26 kernel**
  has `sprd_pwm_get_enabled` which reads the PWM register before enabling its
  clock; a probe-order change can abort (`synchronous external abort` in
  `sprd_pwm_apply` → `pwm_bl_update_status`). The Dec 1 source tree already has
  the fixed `sprd_pwm_get_state`; flashing that kernel would remove the
  workaround.
- `/etc/modprobe.d/rocknix-joypad.conf`:
  `options rocknix_singleadc_joypad settle_us=20 xtalk=1 recal_disable=1`
  (candidate; `.bak-3000` has the previous `settle_us=3000`)
- `wifictl` wrapper logs to `/tmp/wifictl.log`.

---

## 6. NEXT PHASE — GammaOS Next rooted-Android capture (the plan)

### 6.0 Boot-test the 2026-12-05 candidate first

The card currently boots the **Z/RZ + 20 µs** candidate. On first boot:

1. `cat /proc/bus/input/devices` — `RG405V Joypad` should show `ABS=27`
   (X,Y,Z,RZ), not `1b` (X,Y,RX,RY).
2. Launch **Tools → Controller Tester**; check the right pointer still follows
   the right stick and the launcher menu still works.
3. Launch **Tools → Stick Logger**, hold Y 5 s, run the 8-direction routine
   (A skips a dead direction, B aborts, Y hold 5 s stops). Copy
   `/storage/roms/ports/controller-logs/` off the device: this is the current
   7.2 cross-talk baseline to compare with the vendor Android capture.
4. If the axes lockstep or the sticks feel worse:
   `echo 3000 > /sys/module/rocknix_singleadc_joypad/parameters/settle_us`
   (isolates the settle). If Z/RZ itself is the problem, restore
   `...bak-rxry-stable` per `/storage/.config/modprobe.d/REVERT-joypad.txt`.
5. Only then proceed to the Android capture below.

Goal: stop guessing. Capture the vendor driver's raw per-channel values on
Android, then derive the exact map/sign/calibration/cross-talk and optionally
the stock cardinal snapping.

### 6.1 Before flashing

1. **Back up the current ArchR card** (p1/p2/p3) and the eMMC (Phase-1 image is
   `rg405v-backup/phase1-2026-12-02/`, `restore-phase1.sh`). Keep
   `progress-2026-12-04/` and this handoff off the card too.
2. Confirm the GammaOS Next image and flashing path (fastboot/SPD) and that the
   factory Android / eMMC recovery path is intact.
3. Keep the SD card out (or image it) while flashing eMMC so the ArchR card is
   untouched.

### 6.2 What to capture on rooted GammaOS/Android

Root shell (`su`), then:

1. **Input devices / ranges**
   ```
   cat /proc/bus/input/devices
   getevent -lp                 # per-device ABS min/max/fuzz/flat
   dmesg | grep -iE 'singleadc|joypad|amux|sc2730|adc'
   ```
2. **Vendor driver attributes** (the extracted `singleadcjoy.ko` has
   `dev_attr_amux_debug`, `dev_attr_remapkey_select_mode/x/y`,
   `joypad_show_amux_debug`/`store_amux_debug`):
   ```
   find /sys -iname '*amux*' -o -iname '*singleadc*' -o -iname '*joypad*'
   # likely /sys/devices/platform/singleadc-joypad/ or /sys/class/input/...
   cat .../amux_debug
   ```
   Capture `amux_debug` for every stick position; if it sets a channel, try
   writing 0..3 and reading the per-channel raw values.
3. **Raw event capture, one axis at a time**
   ```
   getevent -lt /dev/input/eventX > /sdcard/axis_capture.txt
   ```
   **Vendor calibration/sysfs (the key new finding):**
   ```
   find /sys -name 'adc_cal' -o -name 'adc_lx' -o -name 'amux_debug' \
             -o -name 'remapkey_*'
   cat .../adc_cal
   cat .../adc_lx .../adc_ly .../adc_rx .../adc_ry
   for f in .../remapkey_*; do echo "$f = $(cat $f)"; done
   ```
   Expect ABS **X,Y,Z,RZ** (not RX/RY). Full command block in
   `KERNEL-COMPARE-GAMEPAD-2026-12-04.md` §9.
   Hold each physical direction (left/right/up/down for both sticks) for 3 s,
   pause 3 s. Label by time or press a button between moves. This gives the
   **raw ABS codes and ranges in both directions**, including the weak
   right-down.
4. **Device tree / DTBO**
   ```
   find / -name '*.dtbo' 2>/dev/null | head
   # /proc/device-tree is usually mounted:
   ls /proc/device-tree
   cat /proc/device-tree/singleadc-joypad/* 2>/dev/null
   ```
   Confirm the `amux-a/b/en`, `adc-power-ctl1..4`, `vdd-supply`, scale,
   deadzone, tuning. Compare with `rg405v-internals/recon/20261108/
   rg405v-running.dts`.
5. **Vendor driver maths / calibration**
   - `singleadcjoy.ko` extracted at
     `rg405v-kernel/artifacts/vendor-singleadcjoy/singleadcjoy.ko` (symbols
     available). Confirm `joypad2touchpanel_abs*`, `joypad_adc_check`,
     `joypad_amux_select`.
   - GammaOS `retrogamepad2xbox` CSV / quick-settings calibration
     (`/data/rgp2xbox/`), and the GammaOS custom mapping, to see the scaling
     and cardinal snapping used on Android.
6. **Pinctrl / GPIO**
   ```
   cat /sys/kernel/debug/gpio
   cat /sys/kernel/debug/pinctrl/*/pinconf-pins | grep -E 'RFFE0|RFCTL0|RFCTL2|RFCTL3|RFCTL5'
   ```
   Confirm the pads are func4 and the ctl levels.

### 6.3 What to derive from the capture

> **2026-12-05 — done, see §6.4.** The vendor axes are clean; this list is the
> pre-capture plan and is superseded. Do **not** build a matrix or userspace
> calibration from the ArchR data; fix the mainline read path instead.

- Exact physical channel map (should confirm left X=c3, left Y=c2, right X=c1,
  right Y=c0).
- Per-axis, **per-direction** raw min/center/max (the right-down weakness is
  likely a small pot range; use a per-direction gain/offset).
- A clean 4×4 cross-talk matrix from single-axis holds (replace the current
  `xtalk_c`).
- Whether stock applies cardinal snapping (and its threshold); if yes, port a
  simple `snap` option into the driver, not just a matrix.
- The correct deadzone/tuning to reach full scale without amplifying the ghost.

### 6.4 RESULT — vendor capture is clean (2026-12-05)

GammaOS Next v1.1 Lite was flashed to eMMC (bootloader already unlocked) and
the vendor sticks were captured with `getevent` + `adc_lx/ly/rx/ry`.

- All four axes reach **±1800**; the non-requested axes stay at **0**.
- **`RIGHT_DOWN` is full** (`adc_ry` −1800..0); only a small `rx` transient
  (−326..0, mean −45) appears. The ArchR “right-down weak” was not hardware.
- Vendor left signs match Android `ABS_X/Y`; vendor `adc_rx/ry` are **opposite**
  Android `ABS_Z/RZ` because `gammapad` flips the right stick (convention, not
  a fault).
- `remapkey_*` is **all zero**; `adc_cal` = `[164, -28, 230, -2]`, scale 2.
  This GammaOS build uses the raw vendor driver, not the old touch/zone
  calibration.
- **First-boot trap:** after a fresh flash the controller can be dead because
  `gammapad` (disabled/oneshot) races the input device. Complete Android setup,
  then **reboot once**; `event7`/`event8` and the controller come up. The
  `gammapad` SELinux `unlabeled` warning is harmless (SELinux is permissive).

Full data/logs: `GAMMAOS-STICK-CAPTURE-2026-12-05.md` and
`progress-2026-12-04/logs/gammaos-2026-12-05/`.

**Corrected next step:** do **not** rebuild `xtalk_c` or a userspace
calibration. Fix the ArchR mainline `singleadcjoy` **read/mux/scale** path to
match the vendor driver (remove `xtalk`), then rerun Stick Logger. The hardware
is clean; the matrix was compensating for the mainline read.

**Cal-override test (2026-12-05) was negative.** The fixed
`cal_x=1802 cal_y=1570 cal_rx=1828 cal_ry=1636` + `xtalk=0` did not remove the
up/left common-mode (Stick Logger `sticklog-20261205-172140`); it only added
small offsets on clean left-down. Auto-cal is not the cause; the read/mux path
remains. Restored the previous working **Z/RZ + `xtalk=1`** module/conf
(`.bak-zrz-xtalk1-20261205`); `xtalk=Y`, `recal=Y`, `settle=20`.

The Tools entries are now installed in **both** `/usr/config/modules` and
`/storage/.config/modules`; the launcher recreates storage from the template,
so this survives reboot (tested).

---

## 7. Recovery / backups / references

- Card p2 DTB backups: `ums512-rg405v-touch.dtb.bak-20261204` (old
  vendor-values), `.bak-mux`, `.bak-xtalk`.
- p3 module backups: `rocknix-singleadc-joypad.ko.bak-20261204` (old),
  `.bak-scale` (scale-only build).
- Phase-1 image: `rg405v-backup/phase1-2026-12-02/` (`restore-phase1.sh`).
- BROM `1782:4d00` → `spd_dump … write_part misc <PAC>/misc.img set_active b`;
  full restore = SPD Upgrade Tool + factory PAC.
- Pad tester exit: **hold START+SELECT ~2 s**.
- Wi-Fi: HOME-NETWORK / 1122334455; the device had 192.168.31.129 but SSH from
  the laptop was blocked (AP isolation) — USB serial is reliable.

References:

- GammaOS #154 (joystick calibration) and #185 (RG405V sticks out of balance):
  <https://github.com/TheGammaSqueeze/GammaOS/issues/154>,
  <https://github.com/TheGammaSqueeze/GammaOS/issues/185>
- `retrogamepad2xbox` (GammaOS analog CSV / scaling):
  <https://github.com/TheGammaSqueeze/retrogame_joypad_2_xbox>
- ROCKNIX singleadc driver: <https://github.com/ROCKNIX/rocknix-joypad>
- ARKOS4Clone #417 (no-mux board) and #495 (clone axis mapping):
  <https://github.com/lcdyk0517/arkos4clone/issues/417>,
  <https://github.com/lcdyk0517/arkos4clone/issues/495>
- U-Boot board gpio map: `rg-rotate-linux/src/u-boot/board/spreadtrum/
  ums512_1h10/gpio_pin.c`
- Vendor singleadcjoy notes: `rg405v-kernel/artifacts/vendor-singleadcjoy/
  NOTES.md`

---

## 8. One-line state for the next session

> eMMC now runs **GammaOS Next v1.1 Lite (Android 14)**; the vendor capture is
> **clean**: all axes ±1800, right-down full, other axes 0, `remapkey_*` all
> zero. The ArchR card is out/unchanged and still carries the **Z/RZ + 20 µs
> candidate** and **Stick Logger**. The remaining work is on the **ArchR
> mainline driver**: the `xtalk=1` matrix masked a read-path problem; remove it
> and match the vendor `singleadcjoy` read/mux/scale. Full result:
> `GAMMAOS-STICK-CAPTURE-2026-12-05.md` (§6.4).
