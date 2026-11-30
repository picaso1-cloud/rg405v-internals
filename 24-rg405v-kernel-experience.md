# 24 — RG405V mainline Linux: everything the kernel port taught us

Consolidated knowledge from the mainline port (kernel tree, DT work, every
hardware block that was made to work, and the traps hit along the way).
Companions: `20-unisoc-mainline-kernel.md` (kernel landscape), `21-sd-boot-chain.md`
(boot chain), `HANDOFF-ARCH-2026-11-29.md` (resume point), `recon/20261108/rg405v-running.dts`
(decompiled stock DT — the ground truth for wiring).

Status at the time of writing: **boot → DRM/Panfrost panel → gamepad → audio →
Wi-Fi → RetroArch → ArchR launcher, with a full launcher→emulator→launcher round
trip on the device.** Remaining: cooling fan re-enable (parked, see §7), reboot
verification, other emulator cores.

---

## 1. Hardware map (all verified on the running system)

| Block | Hardware | Mainline state |
|---|---|---|
| SoC | Unisoc T618 (`ums512`), 2×A75 + 6×A55 | boots, all 8 CPUs |
| GPU | Mali-G52 MC2 | Panfrost + Mesa 26.3 (GLES 3.1); `devfreq` cooling |
| Display | 4″ IPS, **480×640@60 raster** on DSI-1 | works; landscape via rotation (§4) |
| Touch | Goodix GT911 (i2c) | works |
| Gamepad | `singleadc-joypad` ADC + GPIO buttons | **merged into one input device** (§5) |
| System keys | hall swivel (ap_gpio 54), vol-up (ap_gpio 30), vol-down (pmic_eic 4), power (pmic_eic 1) | split devices (§5.3) |
| PMIC | sc2730 (SPI), charger AW32257 (i2c4 0x6a) | FGU/thermal/regulators/RTC work; poweroff via PMIC |
| Thermal | `ap_thm0` ch0/3 → `ank0-thermal`, `ank1-thermal`, `gpu-thermal` | live readings |
| Fan | AON PWM ch0 @ **25 kHz** (physical `0x32260000`) + rail gate ap_gpio 139 | driver plumbing fixed, **parked** (§7) |
| Audio | sc2730 codec → speaker (HPL/HPR) | routes + volume done (§6) |
| Wi-Fi/BT | Unisoc SC2355 SDIO | works, WPA2 only (no WPA3/SAE) |
| USB | dual-role; CDC-ACM gadget for the console | works (`/dev/ttyACM0`, root/root) |
| Storage | eMMC (Android kept, `mmcblk3`) + SD card (`mmcblk0`) | Arch Linux ARM on SD |

Input devices on the running system: `event0` vibrator, `event1` Goodix touch,
`event2` gpio-keys-system (hall+power), `event3` `RG405V Joypad` (kernel ADC
gamepad), `event4` `RG405V Gamepad` (uinput bridge), `event3` on later boots also
`gpio-keys-volume` (volume keys split off — device numbering shifts, always match
by name).

---

## 2. Kernel, config and DTB workflow

* Tree: `~/Andr36oid/rg405v-kernel/linux-mainline-sprd` (7.2.9+, Samsung/Armbian
  sprd patches, out-of-tree Unisoc handheld drivers). Cross-build on the host
  with `aarch64-linux-gnu-gcc`.
* The tree carries **no `.config`** after cleanup. Recover the running config
  from the device and rebuild:
  ```sh
  zcat /proc/config.gz > .config
  make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- olddefconfig
  make -j4 ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- sprd/ums512-rg405v-touch.dtb
  ```
* DTB variants live in `/boot/dtb/rg405v/` (20 files). The **booting one** is
  whatever `/boot/extlinux/extlinux.conf` names — currently
  `ums512-rg405v-touch.dtb`. Its `model` string still says
  **"Anbernic RG405V (mem test)"** (leftover from the memory-tuning variant);
  do not use the model string to guess which DTB is live.
* Kernel boot entry: `rdinit=/init root=/dev/mmcblk0p3 rootwait rw rotate=1`
  (`rotate=1` is a userspace hint, not the panel rotation).
* DT sources are kept versioned in `device-tree/ums512-rg405v-touch.dts`; the
  build copy is `linux-mainline-sprd/arch/arm64/boot/dts/sprd/ums512-rg405v-touch.dts`.
  Deploy = copy the built `.dtb` over `/boot/dtb/rg405v/ums512-rg405v-touch.dtb`,
  then reboot.

## 3. What the stock (Android) DT taught us

`recon/20261108/rg405v-running.dts` is the decompiled factory DT. It resolved
every wiring question that was causing guesswork:

* ADC joypad: `singleadc-joypad`, `amux-a-gpios`/`amux-b-gpios` on ap_gpio 36/37,
  power-enable lines, two sticks on `io-channels 0x33 0x02`.
* Buttons: `fan-power-en-gpios = <&gpio 139 0x01>` (active-low rail gate),
  dpad/face/L/R on GPIOs.
* Audio: route switch names and codec gains came from GarlicOS's
  `package/audio/src/spreadtrum.c` (the Anbernic reference implementation).
* Fan: `pwm-fan { pwms = <&aon_pwm 0 40000> }` — 40 000 ns = 25 kHz.
* Panel init sequence/timings (the real unknown) were extracted from the stock
  DT + GammaOS dtbo.

A key trap: **AON-bus addresses are translated**. The DT node `pwm@260000` under
`bus@32000000` appears in sysfs as the platform device **`32260000.pwm`** — the
bus `ranges` add `0x32000000`. Grep for the address and you will not find it;
match by `OF_FULLNAME` instead (`/sys/bus/platform/devices/*/uevent`).

## 4. Display: 480×640 raster, landscape experience

* The panel scans **480×640@60** on `card0-DSI-1`. Everything (launcher, games,
  console) must be rotated 90° for the landscape shell.
* Unisoc DPU has hardware rotation bits (`BIT_DPU_LAY_ROTATION_90/270` in
  `sprd_dpu.c`) but **no client sets the plane rotation property**, and SDL2
  never will — so rotation is done per-compositor:
  * RetroArch on KMSDRM: `video_rotation = "1"` (90°).
  * sway: `output DSI-1 transform 90` (whole session).
  * RetroArch inside sway: `--appendconfig` with `video_rotation = "0"` so it
    is not rotated twice.
* fbcon is deliberately unbound from the panel (`rg405v-console.service`) so
  kernel logs (WCN etc.) don't paint over the UI; the USB serial console still
  receives them.
* Absolute rule: **never open `/dev/fb0` while a KMSDRM client holds the DRM
  master** — it deadlocks the DRM core (two hard hangs were caused by this).

## 5. Input: one merged device, and every trap that came after

### 5.1 The merge
Stock has the sticks on an ADC node and the buttons on separate GPIO/pinctrl
nodes. The port **moved the buttons into the `joypad-adc` node**, producing a
single `RG405V Joypad` (17 buttons + 4 axes) — same model as ROCKNIX/R36S.

### 5.2 Trainer-verified physical → kernel codes
Measured with `artifacts/rg405v-train.py` (press when prompted); do not trust
the stock DT/Linux driver names for the face buttons:

| printed | raw code | note |
|---|---|---|
| A | `0x134` BTN_WEST | OEM wiring does **not** follow the label |
| B | `0x131` BTN_EAST | |
| X | `0x133` BTN_NORTH | |
| Y | `0x130` BTN_SOUTH | |
| L1/R1/L2/R2 | `0x136/0x137/0x138/0x139` | L2/R2 are digital |
| SELECT/START/MODE | `0x13a/0x13b/0x13c` | |
| d-pad | `0x220..0x223` | buttons, not a hat |
| sticks | ABS_X/Y (0,1) and ABS_RX/RY (3,4), ±1800 | **not clickable** (no L3/R3 hardware) |

### 5.3 The uinput bridge (`artifacts/rg405v-gamepad.c`)
Re-emits the kernel pad as `RG405V Gamepad` (uinput) in the layout the
frontends expect: face buttons translated to the label-correct slots
(A→`0x130`, B→`0x131`, X→`0x133`, Y→`0x134`), d-pad as a hat (ABS_HAT0X/Y),
L2/R2 as analog trigger axes 2/5 (0..255), sticks rescaled to ±32767, MODE
forwarded, power/volume deliberately not forwarded.

### 5.4 Traps that cost the most time
* **The DRM core grants master to the FIRST opener of the card.** An
  LD_PRELOAD shim that opened `/dev/dri/card0` early stole master from SDL and
  GarlicUI died with EACCES (exit 255). Any helper must never open the card
  before the display client.
* **GarlicOS's SDL fork enumerates evdev directly** and ignores
  `ID_INPUT_JOYSTICK` udev flags, so it opened the raw joypad (no hat → dead
  d-pad). Fixed by opening the device **by name**.
* **udev tags any input device carrying KEY_POWER as `power-switch`; logind
  grabs that device exclusively** and swallows every other key on it. Volume
  keys only work once they are on their **own gpio-keys node**
  (`gpio-keys-volume`) — that is why injected key events worked while physical
  ones did nothing.
* **sdl2-compat + SDL3 ignore `SDL_GAMECONTROLLERCONFIG`** and auto-map the pad
  (`A=b1 B=b2 X=b4 Y=b5`). Verify with `SDL_GameControllerGetBindForButton`; do
  not fight it with mapping strings — emit the codes it expects.
* `systemd` `Environment=` splits on spaces: quote the whole assignment or the
  setting is silently dropped ("Invalid environment assignment").

## 6. Audio

* Routes: GarlicOS's `spreadtrum.c` names (`S_*_P_CODEC` switches,
  `agdsp_access_en`, VBC muxes) — `artifacts/rg405v-audio-routes.sh`, stored via
  `alsactl store` so `alsa-restore` re-applies at boot.
* **Volume is HPL/HPR Gain (0..15, inverted)**: 15 = quietest (−45 dB),
  4 = loudest, <4 mutes. `rg405v-volume` (artifacts) is stateless over the gain
  registers; `pactl` is a shim for the launcher's PulseAudio-based slider;
  sway bindsyms map the physical keys.
* DAC Gain, EAR Gain (headphone), MIC gains are also exposed; headphone switch
  is `Speaker Mute` (stock toggles it on jack detect).

## 7. Thermal + cooling fan (the unfinished piece)

* Sensors work: `ank0-thermal` (~63 °C at idle-ish), `ank1-thermal`, `gpu-thermal`.
* The fan PWM is the AON PWM (physical `0x32260000`, DT node `pwm@260000`),
  25 kHz; `pwm-sprd` binds and registers `pwmchip0`.
* **Bug found:** the `pwm-fan` node must NOT be nested under the pwm controller
  node — platform devices are not populated from a pwm device's children, so
  the fan driver sat deferred forever. It belongs at the root with
  `pwms = <&pwm 0 40000>`.
* **Hang found:** with thermal trips wired (`ank0` 55/63 °C), the first fan
  activation happened while the SoC was already above the trip and the device
  wedged. The trips are therefore **parked** (removed from the deployed DT).
  Next attempt should: keep the root-level `pwm-fan` with NO cooling maps, boot,
  then poke `/sys/class/hwmon/*pwmfan*/pwm1` manually to prove the PWM path
  before re-adding trips. If the fan does not spin, assert the rail gate
  (ap_gpio 139, stock active-low) from userspace.
* The stock Android fan curve lived in the vendor `singleadc-joypad` driver
  (`fan-power-en-gpios` + temperature logic), which mainline does not have.

## 8. Power, reboot and shutdown

* **Power-off works**: `CONFIG_POWER_RESET_SC27XX=y`, the sc2730 MFD cell
  auto-binds and registers `pm_power_off`. GarlicUI's shutdown used sysrq `o`
  (needs `kernel.sysrq=1`, now in `/etc/sysctl.d/99-rg405v-sysrq.conf`).
* **Reboot has no kernel restart handler** (no PSCI reset, no syscon-reboot,
  `sprd_wdt` has no `.restart`) → `reboot` halts forever and needs a 10 s power
  press. Mitigation configured: `RebootWatchdogUSec=20s` in
  `systemd/system.conf.d/rg405v-watchdog.conf` — systemd arms `/dev/watchdog0`
  during shutdown and stops feeding it, so the SoC resets itself. The 20 s
  value replaces systemd's 10-minute default; **verification of a full
  `systemctl reboot` round trip is still pending**.
* A forced reset can always be triggered by arming the watchdog:
  `exec 3>/dev/watchdog0; echo V >&3` (fd kept open, not fed).

## 9. Wi-Fi / Bluetooth

* SC2355 over SDIO, **WPA2 only** (no WPA3/SAE). Comes up at boot through
  **systemd-networkd** (NetworkManager is not installed on this system).
* The "Wi-Fi doesn't start until I touch the serial console" reports came from
  the hang boots (§7) — on a healthy boot `wlan0` gets its DHCP lease
  unattended. Verify with `journalctl -b | grep wlan0`.
* USB gadget console (`ttyGS0` → `/dev/ttyACM0`, root/root) is the out-of-band
  access path when the network is down.

## 10. GPU

* Everything renders through **Panfrost/Mesa** (RetroArch log: `GL Version:
  OpenGL ES 3.1 Mesa 26.3.1`; SDL/EGL in the launcher uses the same driver).
* The launcher's **Settings → System → GPU driver: libmali** is an ArchR
  **RK3562** leftover: there is no ARM libmali blob and no `gpu-switch` script
  on this system, so the dropdown only stores a string and changes nothing.
  The truthful state is "panfrost mesa" (System info).

## 11. Userspace lessons that shaped the architecture

* **Two KMSDRM masters wedge the kernel.** GarlicUI solves it by design: on
  game launch it writes `/tmp/command`, quits SDL (releasing master) and exits;
  a `garlicui-run` loop runs RetroArch and re-launches the UI. One kmsdrm client
  at a time, ever.
* **Under sway the problem disappears**: the compositor owns the DRM master and
  RetroArch runs as a Wayland client. That is the Arch-R model, and the one the
  device now runs.
* **archr-launcher port** (Rust + SDL2, built on-device with rust 1.100; needs
  `sdl2_mixer`): themes at `/usr/share/archr-launcher/themes/default`, systems
  catalog at `/usr/share/archr/systems.cfg`, emulators spawned through
  `/usr/bin/runemu.sh` (their contract: `runemu.sh <rom> -P<system>
  --core=<core> --emulator=<emu> --controllers=<n>`). The launcher's settings
  live in `/storage/.config/system/configs/system.cfg` — **the file must exist**
  (a missing file is an ENOENT on save, not "empty config").
* RetroArch: `udev` input driver (ALARM build has no `sdl` input driver),
  autoconfig profile per device, `video_rotation` for KMS, `--appendconfig` for
  the Wayland session.
* Emulator cores installed: `sameboy`, `snes9x`, `pcsx_rearmed`,
  `mupen64plus_next` (paths `/usr/lib/libretro`).

## 12. Recovery / do-not-do list

1. Never open `/dev/fb0` while a KMSDRM client is master.
2. Never let two clients become DRM master.
3. Never nest `pwm-fan` under the pwm controller node.
4. Never trust the `model` string to identify the booted DTB.
5. Always reboot via the watchdog path on this board (or power-cycle).
6. Always match input devices by name, not event number (they shift).
7. Quote `Environment=` values that contain spaces.
8. Back up `/boot/dtb/rg405v/ums512-rg405v-touch.dtb` before every DT deploy.
