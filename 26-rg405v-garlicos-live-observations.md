# 26 — RG405V: what GarlicOS tells us (live session, 2026-12-01)

Purpose: extract every hardware/software fact from a *running* GarlicOS on the device so the
Arch-R build uses measured data, not assumptions. Raw captures: `recon/20261201-garlicos-live/`.

## 1. Boot chain (verified)

GarlicOS does **not** boot from `boot`. It is an SD-rootfs OS driven by a patched `vendor_boot`:

- `vendor_boot` = stock image + `first_stage_ramdisk` overlay (`GarlicOS/bootloader_anbernic_rg405`,
  built with `dhtbsign.py` + `Android_boot_image_editor`).
- Stock `boot` (kernel 5.4.161) is untouched; first-stage init from `boot` reads the patched
  vendor ramdisk, mounts the SD and chroots.
- SD card: exFAT, `boot/init` (1st-stage script) + `boot/rootfs.f2fs`.

Verified on eMMC (read with root over adb while in recovery):

| partition | sha256 | equals |
|---|---|---|
| `vbmeta_a`, `vbmeta_b` | `d22f30f9…` | GarlicOS `res/83.img` |
| `vendor_boot_a`, `vendor_boot_b` | `2d23135e…` | GarlicOS `res/YQ.img` |

Installer payload (official): `Installer.apk` v1.0.0 → `io.github.vvb2060.puellamagi`
("RG405 SDCard Boot Enabler"); writes only `vbmeta_a/b` + `vendor_boot_a/b`, backs up originals,
and a second run restores them.

AVB chain of `83.img` — this is why GarlicOS only works on **stock**, never on GammaOS:

```
boot        -> ea410c1b   (stock/PAC)
dtbo        -> ea410c1b   (stock/PAC)
vendor_boot -> 2597c218   (its own YQ.img)
```

Boot key combo: power off, **USB unplugged**, hold power, +1.5 s also hold home/back, release at
the Anbernic logo. Same combo with USB attached → `androidboot.mode=recovery`
(`bootcause="Keypad trigger to recovery"`).

## 2. Input topology (5.4 vendor kernel, live)

| node | name | codes |
|---|---|---|
| event1 | `gpio-keys` | `KEY_VOLUMEDOWN`, `KEY_VOLUMEUP`, `KEY_POWER` |
| event2 | `retrogame_joypad` | BTN 0x130,0x131,0x133,0x134,0x136,0x137,0x138,0x139,0x13a,0x13b,0x13d,0x13e, `KEY_BACK`, `KEY_F10`; ABS X,Y,Z,RZ,HAT0X,HAT0Y |
| event3 | `touch_joypad` | same BTN set as above + `0x14a`, multi-touch ABS (touchscreen exposed as a pad) |
| event4 | `sc27xx:vibrator` | — |
| event5 | headset jack | SW `HEADPHONE_INSERT`, `MICROPHONE_INSERT` |
| event6 | headset keyboard | `0x103`, `0x104`, `KEY_MEDIA`, VOLUMEUP/DOWN |
| event7 | **`Internal Gamepad`** (uinput, `045e:028e`) | BTN `0x123`, `0x130–0x137`, `0x13a–0x13e`; ABS X,Y,Z,RX,RY,RZ,HAT0X,HAT0Y |

Code → label reference (the canonical mapping to keep in every layer):

| code | evdev | physical label |
|---|---|---|
| 0x130 | BTN_SOUTH | A |
| 0x131 | BTN_EAST | B |
| 0x133 | BTN_WEST | X |
| 0x134 | BTN_NORTH | Y |
| 0x136 | BTN_TL | L1 |
| 0x137 | BTN_TR | R1 |
| 0x138 | BTN_TL2 | L2 |
| 0x139 | BTN_TR2 | R2 |
| 0x13a | BTN_SELECT | Select |
| 0x13b | BTN_START | Start |
| 0x13d | BTN_THUMBL | L3 |
| 0x13e | BTN_THUMBR | R3 |
| 0x123 | BTN_THUMB2 | extra (uinput only) |

Notes that matter for Arch:

- The **uinput pad advertises itself as an Xbox 360 controller (045e:028e)** — that is why SDL3
  auto-maps with no env vars (`A=b1 B=b2 X=b4 Y=b5`).
- Volume keys are their own `gpio-keys` node, but that node also has `KEY_POWER` → udev tags it
  `power-switch` and logind grabs it. Keep volume on a **separate** node (as the Arch DT does).
- `touch_joypad` is a vendor-kernel artifact; mainline exposes the goodix touchscreen as normal
  evdev. Nothing may depend on `touch_joypad`.

## 3. Fan / thermal (verified by ear)

```
/sys/class/hwmon/hwmon0  name=pwmfan   pwm1, pwm_en
DT /proc/device-tree/pwm-fan: only compatible, name, pwm-names, pwms
                              → NO cooling-levels, NO trips
```

Test: `echo 1 > pwm_en; echo 255 > pwm1` → fan audible; `echo 0 > pwm1; echo 0 > pwm_en` → silent.
So the fan is **manual-only** in the stock DT; any temperature curve must live in userspace.

Thermal zones present: `soc`, `board`, `ank0..ank3`, `ank4`, `ank5`, `cputop`, `gpu`, `osctsen`,
`outtsen`, `prometheus6`, `prometheus7`, plus `aw32257` (charger). Most report empty under this
boot; `aw32257` = 30 °C, `sc27xx_fgu` temp1 = 33.9 °C.

Power: `battery` 100 %, 4.10 V, 141 mA, `health=Good`; `sc27xx-fgu` mirrors it.

## 4. Display / audio

- DRM: `card0-DSI-1` **connected, enabled, 480x640** — confirms the panel raster is portrait
  while the device is used landscape (640x480).
- ALSA: card 0 `sprdphone-sc2730`. The GarlicOS `audio` provider uses **tinyalsa**
  (`mixer_get_ctl_by_name`, `mixer_ctl_set_percent`) — volume is an ALSA mixer control, not a
  PulseAudio path.

## 5. Wi-Fi (not in the UI, but present)

Modules in `/lib/modules` (flat dir, 164 entries) load in this order:

```
wcn_bsp.ko → sprd_wlan.ko → sc2355_sdio_wlan.ko    → wlan0 (40:45:da:2e:fb:6e)
```

Then `wpa_supplicant -B -i wlan0 -c /etc/wpa_supplicant.conf` (config must **not** contain
`ctrl_interface`; this build rejects it) and `udhcpc -i wlan0`. Result: `192.168.1.9` on the LAN.

`dropbear` + `wpa_supplicant` + `udhcpc` + `iwgetid` + `wget` are all present in the rootfs even
though the defconfig shows no Wi-Fi UI.

SSH: key auth at `root@192.168.1.9`, started with `/etc/init.d/S50dropbear start`.

## 6. Userspace / process model

- Buildroot 2023.05-git, init.d: `S01syslogd S02klogd S02sysctl S10udev S20seedrng S40network S50dropbear`.
- Providers are separate binaries: `gamepad` (34 K), `audio` (34 K, tinyalsa), `display` (19 K),
  `garlicui` (1 MB, SDL2).
- `/usr/bin/init` (413 B) loop:

  ```sh
  while true; do
      if [ -f /tmp/command ]; then
          mv /tmp/command /tmp/current_command
          /bin/sh /tmp/current_command
      else
          garlicui
      fi
  done
  ```

  Commands are plain shell snippets; `garlicui` emits at least `shutdown`, `volume_up`, `volume_down`.
- Governor policy: `performance` on all cpufreq policies (2002 MHz) — deliberate, for frame
  consistency. It is not a power-saving OS.

## 7. Resource snapshot (hybrid boot — NOT representative)

This boot is recovery + chroot at once (Android `init`, `recovery`, `adbd`, `ueventd` and
GarlicOS `garlicui`/`gamepad`/`audio` all running):
MemTotal 3.62 GB, used 1.19 GB, available 2.88 GB; CPU 90 % idle; 187 tasks;
loadavg 13.7 is D-state backlog from the hybrid, not CPU work.

A clean GarlicOS/Arch boot must be measured separately before any comparison with Android.

## 8. Implications for Arch-R (plan B)

Carries over unchanged:
- Fan control: `hwmon0 pwm_en` + `pwm1`, userspace curve.
- Wi-Fi: the vendor stack (modules above) is *not* needed on mainline — doc 24 §1 confirms
  SC2355 SDIO works on 7.2.9 (WPA2 only). The vendor path here is reference for bring-up only.
- Input code targets (BTN 0x130–0x13e) and the Xbox-360 uinput identity.
- Panel mode 480x640 portrait raster.

Changes vs the 5.4 sessions:
- Mainline has no `retrogame_joypad`/`touch_joypad`; the Arch overlay already uses gpio-keys +
  our `rg405v-gamepad` bridge — keep that as the single source of truth.
- Proprietary Mali (kbase) on 5.4 vs Panfrost on 7.2.9: Vulkan only exists on mainline (PanVK).

## 9. Open questions

1. Does the base618 SPL fall back to eMMC when no SD card is present? (decides dual-boot safety)
2. PanVK feature level on this device (unmeasured).
3. Real idle RAM/CPU of a clean GarlicOS boot vs clean Arch boot.
