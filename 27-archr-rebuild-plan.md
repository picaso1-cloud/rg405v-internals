# 27 — Rebuild plan: RG405V Linux firmware ("Arch-R"), functional from ready parts

**Date:** 2026-12-01 · **Status:** ACTIVE PLAN · supersedes the ad-hoc session ordering.
Sources: docs 20/21/22/24/26, `HANDOFF-ARCH-2026-12-01.md` §10–15, tonight's session results.
External references (fetched 2026-12-01):
- <https://wiki.nura.eco/wiki/Unisoc_Tiger_T610/T618_(UMS512)> — via `r.jina.ai` proxy. sharkl5pro;
  key links: Veynamer/linux (close-to-mainline UMS512), codeberg.org/ums9230-mainline (the line
  beebono's kernel forks), HMD-provided U-Boot source.
- **`github.com/beebono/rg-rotate-linux`** (cloned to `~/Andr36oid/rg-rotate-linux`) — RG Rotate,
  same SoC. Mainline 7.1 SPRD fork with PROVEN per-subsystem work we can adopt wholesale:
  full DSP-mediated audio (AGDSP boot + VBC profile 961216512 + AW87391 amp + asound.state recipe),
  from-scratch SC2355 Wi-Fi (176 Mbit/s) + Bluetooth hci0, register-level cpufreq + thermal trips,
  Panfrost GPU (+ ums512 clk reset fix), UART, SD UHS-I, gpio-keys input with pad-mux map.

### Strategy change (2026-12-01): adopt beebono's kernel tree, build an RG405V DTS

The RG405V DTS = beebono `ums512-rg-rotate.dts` + our device blocks (extracted from the vendor
GarlicOS DTB, facts in `rg405v-kernel/dts/rg405v-device-facts.md`):
`pwm-fan` (PWM@32260000 ch0 + fan-power-en GPIO 139), `singleadc-joypad` (17-button GPIO map,
amux 4-ch, ADC ch2, sticks X/Y+Z/RZ, dpad→HAT0), `sprd,generic-mipi-panel` (480×640) +
pwm-backlight ch2, goodix gt911, vol/power gpio-keys, hall on GPIO 54.
Boot chain stays ours (boot0 fa259f + base618 card p1/p2 — `rg405v-kernel/build-card.sh`
stages kernel+DTB onto the card in seconds). Rootfs: Debian via beebono's
`build_sdcard_debian.sh` (proven, unprivileged) first; Arch ARM swap per doc 22 stays Phase C.

## 0. Ground truth — what is proven and stays

| part | state |
|---|---|
| Boot chain | `BootROM → boot0 open SPL (fa259f, verified) → SD U-Boot (p1) → kernel 7.2.9 + DTB (p2) → rootfs (p3)`. No card → eMMC OS. **All iteration happens on the card; zero eMMC risk.** |
| Current system | Boots to `systemd running`; 12 thermal zones live; USB console gadget (`0525:a4a7`) autologin root. |
| eMMC | unchanged tonight except `boot0`; full factory PAC rollback on the laptop. |
| Userspace stack | `arch-overlay/` already has sway + archr + RetroArch + gamepad-bind + console services. |
| GPU | Panfrost + Mesa GLES 3.1 on the G52 (doc 22, measured) — no blob needed. |
| Known-open (mainline) | touch GT911 NACK, ADC sticks, audio unverified on 7.2.9, fan (no hwmon node), `iw scan` crashes CP2, reboot/shutdown unverified. |

**Lesson from tonight:** interactive serial-console work is fragile (bash line-editor + echo
overlap). All device control goes through **SSH**; serial is emergency-only, short commands,
base64-wrapped (`console3.py`).

## 1. Decision gate 0 — root on the eMMC OS: NOT NEEDED NOW

What still needs eMMC writes? `boot0` is done. Kernel/DTB/rootfs iteration lives on the card.
Root is only required for *future* eMMC writes (SPL/U-Boot update) — and we have three paths:

| path | state | verdict |
|---|---|---|
| GarlicOS (root by design) | works (boot0 write tonight), boot entry flaky | keep card as root tool |
| **GammaOS Next** (Magisk root, Android 14) | archive + extracted scripts on disk; fastbootd flash **proven on this device** (Nov-12 `log.txt`: every partition OKAY) | **the maintenance choice, when needed** |
| BROM | writes to `splloader` wedge the link, no commit (proven ×3) | dead |

**Verdict:** stay on factory Android (card-out OS) until the Linux rebuild needs an eMMC write or
GarlicOS stops working; then flash GammaOS Next Lite (10 min, `FlashPartitions.sh` + `EraseUserData.sh`,
does not touch the SD boot chain). No root work blocks the rebuild.

## 2. Phase A — Linux core (build order, acceptance per item)

| # | item | work | acceptance |
|---|---|---|---|
| A0 | reliable access | ssh over wlan0 (openssh already in image, IP from DHCP); serial = emergency only | non-interactive root shell + scp from laptop |
| A1 | display/panel | verify DRM/fbcon on boot (11-29 had a picture; tonight unverified); fix DTB if panel late/down | picture on panel every boot |
| A2 | buttons canonical | doc 26 code→label table; verify `singleadc-joypad` + `gpio-keys`; wire volume/brightness/home | every physical button emits the canonical code |
| A3 | fan | port `pwm-fan` node from vendor DT (`recon/vendor.dtb`) into our DTB; userspace temp→PWM curve | audible under load, silent idle |
| A4 | audio | sc2730 codec state file, speaker test | stereo audio out |
| A5 | Wi-Fi | wpa_supplicant profile; avoid `iw scan` (CP2 crash) — use `wpa_cli` | associates, ssh over wlan0 |
| A6 | touch + sticks | GT911 NACK debug (i2c), ADC stick calibration | touch + sticks usable |

Kernel/DTB changes are made in `rg405v-kernel`, flashed **to the card** (p1/p2), never the eMMC.

## 3. Phase B — boot speed & UX

- B1 `systemd-analyze` → trim units; measure wall-clock to launcher.
- B2 U-Boot `bootdelay=0` (p1 env), kernel `quiet`, Anbernic logo on panel from first paint.
- B3 verify reboot/shutdown + watchdog handover (11-29 open item).

## 4. Phase C — launcher & emulators (the product)

- C1 **rootfs decision:** prove A0–A5 on the current Armbian rootfs, then switch p3 to
  **Arch Linux ARM** (doc 22: native `retroarch` + PS1/N64/DC/MAME cores, Panfrost GLES 3.1;
  `arch-install.sh` ready; tarball must be downloaded). Kernel/DTB unchanged by the swap.
- C2 launcher: **ArchR** (revive `archr-sway.service` from the overlay), driven by the A2 map.
- C3 RetroArch + cores; per-core performance pass.
- C4 volume/brightness keys, charge LED, sleep behavior.

## 5. Phase D — stretch (deferred)

PanVK/Vulkan measurement (mainline only), Proton/FEX x86 experiment, GammaOS Next flash
(gate 0), card update script (`rsync`-able image delta).

## 6. Repo layout for the rebuild

- plan: this file (`27-archr-rebuild-plan.md`)
- kernel/DTB: `~/Andr36oid/rg405v-kernel/` (out/, dts/)
- card image + overlay + scripts: `~/Andr36oid/rg405v-kernel/artifacts/`
- state: `PROJECT-STATUS.md` updated per phase completion
- access tool: `/tmp/opencode/console3.py` — copy to `rg405v-internals/tools/` (survives /tmp wipes)

## 7. Security note

A GitHub token was pasted in chat; pushes use SSH (`git@github.com:picaso1-cloud/...`) and worked
all session — the token is **not needed and must not be stored in the repo**. Revoke it at
github.com/settings/tokens.

## 8. Progress log

- 2026-12-01: beebono tree cloned (`~/Andr36oid/rg-rotate-linux`, submodule linux-7-1-sprd).
  **Discovery: the RG405V is a near-sibling of the RG Rotate** — same button GPIOs (26/25/97/86/
  116/112/88/113/14/1/3/2/55/87/124), same hall (54), same vol (pmic_eic 4 / ap_gpio 30) and power
  (pmic_eic 1), same panel (byte-identical `rocknix,generic-dsi` blob) + backlight (pwm ch2, 4095,
  default 2650) + avdd/avee regulators (15/138). Deltas only: sticks (singleadc-joypad, amux on
  pmic_adc ch2), THUMBL gpio20, THUMBR gpio23, Home gpio126 = KEY_F10, KEY_BACK on gpio124, fan.
- Built: `ums512-rg405v.dts` (rotate + deltas; `make-rg405v-dts.py` in the kernel tree) + rocknix
  singleadc driver port (`drivers/input/joystick/rocknix-singleadc-joypad.c`) extended with the
  RG405V ADC power GPIOs (en/ctl1-4 asserted at probe). `CONFIG_INPUT_ROCKNIX_SINGLEADC_JOYPAD=y`,
  `CONFIG_SENSORS_PWM_FAN=y` in `ums512_defconfig`. Kernel commit `63142bd9` (local).
- Card iteration tool: `rg405v-kernel/build-card.sh` (kpath / full).
- Fan power: GPIO 139 wrapped as `regulator-fan-power` (`fan-supply` of pwm-fan — mainline pwm-fan
  has regulator support, no GPIO property).
- Next: build Image+DTB (running), then on-device A0–A6 verification per phase A.

## 9. Card rebuilt fresh (2026-12-01 19:1x) — READY TO BOOT

Full GPT reformat (`build-card-fresh.sh`), nothing inherited:
- p1 16 MiB: U-Boot (DHTB, from proven base618 image)
- p2 512 MiB: Image.uimg = beebono 7.1 (`7.1.0-rc1-sprd-ums512+`) + `ums512-rg405v.dtb` +
  fresh extlinux (single `rg405v` entry, root=PARTUUID)
- p3 238 G: **fresh Arch Linux ARM** — 7.1 modules + depmod, SC2355/AGDSP/BT firmware,
  root ssh key (laptop `id_ed25519`, generated tonight), iwd seeded for Tenda + ISLA BLANCA 1,
  bracketed-paste off, services: sshd/iwd/networkd/timesyncd/serial-getty@ttyGS0/
  rg405v-console/rocknix-joypad-bind/pacman-keyring firstboot
- p3 PARTUUID pinned `19236d76-…` (matches extlinux/fstab)
- eMMC untouched: boot0 = base618 SPL (fa259f), boot1 stock.

Known-unknowns for the device session: display on 7.1 (panel driver =y, blob identical to
rotate's proven one — but untested on-device), serial console behavior on a fresh rootfs,
first-boot network wait. Phase A checklist (doc 27 §2) is the acceptance list.

## 10. First live boot of the fresh card — results (2026-12-01 late)

**Working immediately:** display pipeline (panel probed at boot, fb0 live, backlight on), serial
autologin (direct-bash), fan GPIO (779 asserted = spinning), boot chain.

**Solved mysteries (root causes, not guesses):**
1. "Black display" = **three stacked causes**: (a) `rg405v-console.service` correctly unbinds fbcon
   after boot (panel black by design until a UI runs), (b) the card's DTB shipped the **Rotate's
   720×720 panel blob** (thwonp reused it) — vendor DT proves this device is **480×640 raster
   (hactive=0x1e0, vactive=0x280; glass 109×62; landscape = 640×480)**, (c) fbcon rendered into the
   wrong geometry = the "shadow lines". Fix: proven panel blob (`ums512-rg405v-touch.dtb`, timings
   `480,197,2,249 / 640,26,2,22` + full vendor init) → **landscape console visible**.
2. "Boots straight to Android with card" = **vendor U-Boot boots extlinux via bootm → the kernel
   MUST be a mkimage uImage** (bare Image = silent fallthrough to eMMC). Fix: gzip + mkimage wrap
   (load/entry 0x80080000) — now in `build-card-fresh.sh`.
3. "Still Android" (2nd attempt) = **SBL/partition identity**: the fresh GPT must carry the original
   type GUIDs + names ("uboot"/"bootfs"/"rootfs") — the SPL locates p1 by them.
4. "Login incorrect" = **2026-era ALARM tarballs no longer ship root/root** (yescrypt hash of an
   unknown password). Fix: openssl `$6$` hash written into shadow + **direct-bash serial autologin**
   (`bash --noprofile --norc` as the getty ExecStart — no login/PAM at all).
5. **iwd cannot work on the vendor 7.2.9 kernel**: it needs AF_ALG (algif_hash/algif_skcipher),
   absent from Anbernic's build. Fix: **wpa_supplicant** (OpenSSL userspace crypto) + networkd DHCP.
6. Wi-Fi modules must match the *exact* running build: today's tree build (`7.2.9+`) refuses to load
   (`Exec format error`). The real modules live in `base618-card.img` p3 — extracted and staged.
7. Serial channel rules (final): paced 16-byte writes, `\r` endings, `cfmakeraw`, wait for prompt
   markers — tools: `tools/console5.py` (login+cmd), `tools/xfer.py` (base64 bulk via dd).

**Open on this boot:** wlan0 up (driver loaded) but unassociated — wpa_supplicant + libnl being
serial-transferred now (iwd retired on 7.2.9). Remaining Phase A after Wi-Fi: audio, buttons evtest
confirmation, sticks, touch, then Phase B/C.

## 11. FAN SOLVED (2026-12-02) + smart curve deployed

Root cause of "fan never spun": the fan PWM is **PWM ch0 of the controller at physical 0x32260000**
(= tree node `pwm@260000` under `bus@32000000` — the AON-bus address-translation trap from doc 24).
thwonp's nested `pwm-fan` child under the pwm node was **never populated as a platform device**.
Fix: root-level `pwm-fan` node (`pwms = <&pwm 0 40000>`, 25 kHz) + `fan-supply` =
`regulator-fan-power` wrapping GPIO 139, compiled with cpp+dtc (kbuild dtb routing is broken on
this host — use `scripts/dtc/dtc` directly, mind SIGPIPE when piping dtc).

Result: `hwmon3` name=`pwmfan` appears, `pwm1` controls the fan (0 = silent, 255 = max).
Control stack (deployed live, also in `rg405v-kernel/artifacts/rootfs-overlay/`):
- `rg405v-fand.service` → `/usr/local/bin/rg405v-fanctl` (POSIX sh loop, 5 s)
- `/etc/rg405v-fan.conf`: `CURVE="45:0 55:64 62:128 68:192 75:224 82:255"`, `HYSTERESIS=3`,
  hottest of zones 0/1/2/10/11; **battery-first: off below 45 °C**, full at 82 °C
- boot fan power: GPIO 779 (fan-gpio.service) asserted; speed = pwm1 only
- verified live: idle 29 °C → pwm1=0 (silent); sweep 0..255 responsive

Remaining Phase A on this 7.2.9 boot: audio (install pipewire after pacman fix), buttons evtest,
sticks, touch; then Phase B (boot speed) + Phase C (Arch userland, launcher, cores).

## 12. Phase C additions (2026-12-02): HUD/overlay + input test

**C5 — HUD / status overlay (MangoHud-style):**
- in-game: **MangoHud** (AUR; GL/GLES interposer works with Panfrost; Vulkan metrics once PanVK is
  enabled on mainline). Metrics: FPS, frame time, CPU/GPU temps (thermal_zone*), RAM, battery
  (/sys/class/power_supply/battery), **fan** (hwmon pwmfan pwm1 %), backend label (GLES/PanVK/FEX).
- always-on top bar: minimal reader loop in the launcher session (SDL overlay or swaybar script):
  cpu load/freq (policy*/scaling_cur_freq), gpu devfreq, meminfo, battery, fan pwm, temps.
  Keep it a separate small daemon so the launcher stays untouched.

**C6 — button test + canonical mapping:**
- `zoltcode/Gamepad_Tester` is an Android APK (not applicable on Linux); equivalent coverage:
  `evtest` (raw), `jstest-sdl` (archr-linux org repo — SDL gamepad view), plus the launcher itself.
- mapping canonical from doc 26 (BTN 0x130–0x13e, sticks X/Y + Z/RZ, dpad); deliver as
  SDL_GAMECONTROLLERCONFIG (archr-joypad repo from the same org may already hold the mapping).
- acceptance: every physical button + both sticks + L3/R3 register, dpad + face labels match
  the printed shell, and the launcher navigates fully on the pad alone.

## 13. Launcher LIVE (2026-12-02 01:20) — working end to end

- sway.service (XDG_RUNTIME_DIR=/run/user/0, WAYLAND_DISPLAY=wayland-1, WLR_BACKENDS=drm, LIBSEAT=seatd)
  runs `sway -c /etc/sway/rg405v.conf`; config: `output DSI-1 mode 480x640 transform 90` (landscape)
  and `exec /usr/local/bin/rg405v-session-run` -> SDL_VIDEODRIVER=wayland archr-launcher.
- archr-launcher built natively (rust 1.100) from archr-linux/archr-launcher HEAD; first frame 120-290 ms.
- **Catalog rule discovered**: the UI lists only systems with `game_count > 0` (library-centric).
  Empty ROM dirs => "No systems found". systems.cfg needs `<emulators><emulator name="retroarch">
  <cores><core default="true">…</core></cores>` — without a core pair the system is skipped.
- Working catalog deployed: gb/gbc/snes/psx/n64 under /storage/roms/<name> (gb gambatte, snes snes9x,
  psx pcsx_rearmed+beetle_psx, n64 mupen64plus_next). Placeholder demo.gb proves the chain; real ROMs
  go into /storage/roms/<system>.
- Settings stack: /storage/.config/system/configs/system.cfg (launcher settings store), archr-config +
  volume + wifictl + runemu.sh deployed to /usr/bin, /usr/share/archr/systems.cfg.
- Known: supervisor unit (archr-launcher-session) not used yet — its profile-arg clobbering needed a
  patch (done in artifacts/rootfs-overlay/usr/local/bin/archr-launcher-session); current boot path =
  sway config exec (proven).
- Next: install retroarch + cores so A Open launches; sticks need the rocknix joypad module for this
  kernel (not in thwonp build) or the 7.1 kernel; HUD/MangoHud; input test page.

## 14. Userland round 2 (2026-12-02 ~02:00)

- **Wi-Fi in the launcher**: `wifictl` re-implemented over wpa_cli (iwd impossible on the vendor
  kernel). Contract: `scanlist --detail` -> `ssid<TAB>security<TAB>signal<TAB>connected<TAB>known`
  (verified: `Tenda_ED9470_5G WPA2 -56 1 1`), `connect <ssid> <psk>`, `forget`, `enable`, `disable`.
  `wpa_cli` (missing from the manual wpa_supplicant extraction) deployed.
- **RetroArch + cores** installed (retroarch, gambatte, snes9x, pcsx_rearmed, mednafen_psx,
  mupen64plus_next, mednafen_supergrafx). **ARMSX2 nightly Linux arm64 libretro core** (PS2) at
  /usr/lib/libretro/armsx2_libretro.so; ps2 system in the catalog (T618 will be slow; test anyway).
- **PortMaster**: full tree at /usr/config/PortMaster (24 MB) + start_portmaster.sh +
  portmaster_sway_fullscreen.sh; entry `/storage/roms/ports/PortMaster.sh` -> `foot --fullscreen -e
  start_portmaster.sh` (foot from the ArchR image; the TUI needs a terminal, which the launcher
  handoff does not provide).
- **Moonlight**: /usr/bin/moonlight deployed (collection appears when the binary exists).
- **Volume keys/OSD**: input.service (input_sense) + archr-osd deployed; PulseAudio via pipewire +
  pipewire-pulse now answering pactl (XDG_RUNTIME_DIR=/var/run/0-runtime-dir layout).
- **Tools**: /usr/config/modules (18 scripts) synced to /storage/.config/modules; tools+ports systems
  in the catalog.
- Session: sway.service (transform 90) + archr-launcher-session.service (supervisor, restart on
  exit) both enabled; XDG_RUNTIME_DIR=/var/run/0-runtime-dir everywhere (ArchR profile forces it).
- Next: deep sleep (CM4 pm_sys + AGDSP + USB PHY per thwonp doc), HUD (MangoHud + status bar),
  input test page, real ROMs.
