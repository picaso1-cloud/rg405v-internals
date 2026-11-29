# HANDOFF — RG405V, Arch Linux ARM bring-up

**State at compaction, 2026-11-29 ~18:57 UTC.** Read this first. It supersedes
`HANDOFF-2026-11-29.md` for anything about the userspace/Arch side; that file is
still the reference for the kernel/boot chain and the hardware bring-up
(panel bisect, touch, Wi-Fi firmware, audio routing).

---

## 1. TL;DR

| Item | State |
|---|---|
| Boot chain | BootROM → **open SPL** (eMMC `boot0`) → **SD U-Boot** (p1) → kernel+DTB+initramfs (p2) → `switch_root` → **p3** |
| Android | untouched, boots with **no card** in the slot |
| Rootfs | **Arch Linux ARM (aarch64)** on p3, installed from the generic tarball |
| Kernel | mainline **7.2.9+**, `artifacts/uimages/Image-rg405v-root8.uimg`, DTB `ums512-rg405v-touch.dtb` |
| Panel | 480×640, `sprd-drm` + panfrost up, **DMA/plane rotation available** |
| Touch / buttons / sticks | **working** (GT911 on i2c3, `gpio-keys-gamepad` 16 buttons, `rocknix-singleadc-joypad` → `js1`) |
| Wi-Fi | **working on WPA2 only** (AP `Za`, DHCP `10.248.x`). WPA3/SAE is impossible with this driver. |
| pacman | working (sandbox disabled; see §5) |
| RetroArch | 1.22.2-6 + 10 libretro cores; runs on the panel (kmsdrm, GPU-accelerated) |
| **Launcher** | **GarlicUI** (GarlicOS's, ported) — running, owns the DRM master, draws the menu |
| Gamepad | **one** device: `RG405V Joypad` (kernel) + a **bridge daemon** re-emitting it as uinput `RG405V Gamepad` in GarlicOS's button order (what GarlicUI expects) |
| RetroArch input | udev driver + autoconfig `RG405V Gamepad.cfg` — confirmed `configured in port 1` |
| sway/bemenu (Arch-R frontend) | **blocked**: libinput 1.32 has no gamepad capability, so wlroots never sees the pad (see `23-rg405v-garlicos-port.md` §4) |
| ~~In flight~~ | the `pacman -Syu` finished; the system is **upgraded and rebooted** |
| Audio | **done** — `S_*_P_CODEC` routes on, `alsactl store`d (`artifacts/rg405v-audio-routes.sh`) |

---

## 2. Where things stand (resume point)

**The launcher → emulator chain is COMPLETE and verified.**  The device boots
to **GarlicUI** (GarlicOS's launcher), and activating a game in the library
runs RetroArch on the panel and brings the launcher back afterwards.

**Services**: `rg405v-gamepad.service` (the input bridge) and
`garlicui.service` (now `ExecStart=/usr/local/bin/garlicui-run`, the
GarlicOS-style bootstrap loop) are enabled; `retroarch.service` is disabled.

### How the launch chain works (the DRM-master "handover" SOLVED by design)

GarlicUI never spawns RetroArch.  On game activation it writes the command
line to `/tmp/command`, calls `SDL_Quit()` — releasing the DRM master
cleanly — and exits.  `garlicui-run` then runs the command and loops back
into `garlicui`.  **Only one kmsdrm client ever exists at a time**, which is
what keeps the kernel from wedging.  Verified end-to-end: launcher → RA runs
`dmg-acid2.gb` (sameboy, GPU-accelerated, audio + gamepad OK) → RA killed →
launcher returns.

The old LD_PRELOAD handover shim is **obsolete** (`artifacts/garlicui-handover.c`
records why): the DRM core grants master to the *first* opener of the card,
so the shim's early constructor open stole the master from SDL and GarlicUI
exited 255 with EACCES on its first atomic modeset.

Still true: **do not open `/dev/fb0` while a kmsdrm client holds the master**
— that deadlocks the DRM core (the other crash).

### Input (fixed after first on-device test)

GarlicUI must open the **bridge** (`RG405V Gamepad`), not SDL index 0 —
GarlicOS's SDL fork enumerates evdev directly and ignores udev joystick
flags, so index 0 is the raw kernel joypad (no hat → d-pad dead).  Third
build fix in `/tmp/garlicui/src/gui.c`: loop joysticks and open by name
(fallback index 0).  The bridge now also converts L2/R2 keys to analog
trigger **axes 2/5, 0..255** (GarlicOS convention, which GarlicUI's
`LEFT/RIGHT_TRIGGER_AXIS` reads).  Face buttons pass through with OEM codes:
0x130 = SOUTH (back), 0x131 = EAST (activate — the user-approved feel),
0x133 NORTH, 0x134 WEST.  RetroArch profile (`RG405V Gamepad.cfg`) maps by
position (b=1, a=2, x=4, y=5, l2_axis=+2, r2_axis=+5) and sets GarlicOS
hotkeys: **MODE+SELECT = RA menu, MODE+START = exit game to launcher**.

### Frontends: GarlicUI (console mode) and ArchR launcher (sway) — both ported

Two switchable frontends now, `Conflicts=` handles the DRM master:

| | GarlicUI (`garlicui.service`) | ArchR launcher (`archr-sway.service`) |
|---|---|---|
| Display | direct kmsdrm; renders 640x480 and rotates into the 480x640 panel at flip (gui.c patch) | sway session, `output DSI-1 transform 90` rotates everything |
| Games | writes /tmp/command, exits; `garlicui-run` loops `retroarch` (master free by design) | spawns `/usr/bin/runemu.sh` -> RetroArch as a **Wayland client** (compositor keeps the master) |
| RetroArch rotation | `video_rotation = "1"` in retroarch.cfg | neutralized via `--appendconfig /usr/share/archr/rg405v-wayland.cfg` |
| Launch chain status | verified end-to-end | launcher runs (first frame 169 ms, 5 system rows); game launch needs on-device test |

ArchR port pieces (built **on-device**, rust 1.100): `/usr/local/bin/archr-launcher`
(from `github.com/archr-linux/archr-launcher`, clone in `/root/archr-launcher`),
themes at `/usr/share/archr-launcher/themes/default`, systems catalog
`/usr/share/archr/systems.cfg` (only the 4 installed cores: sameboy, snes9x,
pcsx_rearmed, mupen64plus_next; ROM paths point at `/media/Library/*`),
`/usr/bin/runemu.sh` maps `--core=<name>` -> `/usr/lib/libretro/<name>_libretro.so`.
Switch: `systemctl start archr-sway` (stops garlicui) / `systemctl start garlicui`
(stops archr-sway).  If the picture is upside-down: flip sway's `transform 90`
to `270` in `/etc/sway/rg405v` AND GarlicUI's rotation direction in gui.c,
and RA `video_rotation` "1" -> "3".

### Launch-chain pieces (all deployed and committed)

| piece | what |
|---|---|
| `/usr/local/bin/garlicui-run` | the bootstrap loop (also in `arch-overlay`) |
| `/root/.config/retroarch/cores` → `/usr/lib/libretro` | GarlicUI builds core paths from there |
| `/root/.config/retroarch/retroarch.cfg` | copy of `/etc/retroarch/retroarch.cfg` with `audio_driver="alsa"`, `audio_device="default"` — RA aborts on content launch if it falls back to Pulse; without this file RA used pure defaults |
| `/media/Library/Game Boy{, Color}/config.xml` | `<Run>sameboy</Run>` (was gambatte; only 4 cores are installed: sameboy, snes9x, pcsx_rearmed, mupen64plus_next) |
| `/media/Library/Game Boy/dmg-acid2.gb` | free test ROM (GB acid2 test — renders a face if CPU/PPU correct) |
| `/etc/sysctl.d/99-rg405v-sysrq.conf` | `kernel.sysrq=1` so GarlicUI's menu shutdown (sysrq `o`) works |

**Caveats**: `video_driver="sdl2"` in the RA config is what works on this
panel today (SDL2 → kmsdrm → GL on panfrost); "Game Boy" is the only folder
with a matching core + ROM so far — other platforms need their cores
installed or their `config.xml` `<Run>` set to one of the 4 cores we have.
Quitting a game back to the launcher: RA menu (START) → Quit RetroArch.

### What was added this session (all in `rg405v-kernel/artifacts`)

| artifact | what |
|---|---|
| `rg405v-gamepad.c` + service | the input bridge: uinput `RG405V Gamepad` in GarlicOS's button order, d-pad as a hat, sticks rescaled to +/-32767 |
| `rg405v-train.py` | the interactive button trainer (press when prompted, it records the raw code) |
| `rg405v-audio-routes.sh` | the codec routing switches + `alsactl store` (audio is DONE) |
| `garlicui-handover.c` | the DRM-master handover shim (compiles, needs debugging) |
| `arch-overlay/.../garlicui.service`, `rg405v-gamepad.service`, `rg405v-console.service` | the boot frontend + the console mute |
| `arch-overlay/root/.config/retroarch/autoconfig/RG405V Gamepad.cfg` | RetroArch profile for the bridge device |
| `arch-overlay/etc/udev/rules.d/71-rg405v-joypad.rules`, `72-rg405v-hide-raw-js.rules` | the stable `/dev/input/joypad` symlink + hide the raw js node |

### The verified physical mapping (from the trainer)

| physical | code | libretro |
|---|---|---|
| A (bottom-right) | 0x134 | Y (west) |
| B (top-right) | 0x131 | A (east) |
| X (top-left) | 0x133 | X (north) |
| Y (bottom-left) | 0x130 | B (south) |
| SELECT 0x13a, START 0x13b, L1 0x136, R1 0x137, L2 0x138, R2 0x139 | | |
| MODE (gpio 124) | 0x13c | GarlicUI's menu toggle |
| d-pad | 0x220/221/222/223 | up/down/left/right |
| left stick | ABS_X/Y | left stick (-1800..1800) |
| right stick | ABS_RX/RY | right stick |

**The sticks are not clickable on this model** — there is no L3/R3
pressing them produces nothing (verified with the live logger).

## 3. Console access (use this, not ssh)

The board has **no UART**; the console is a USB CDC-ACM gadget on `ttyGS0`.
It works at full USB speed, is far more reliable than the flaky Wi-Fi, and is the
primary interface.

```sh
ls /dev/ttyACM*                      # 0525:a4a7 -> /dev/ttyACM0
cd ~/Andr36oid/rg405v-kernel/artifacts
python3 con.py "uname -a" "systemctl is-active iwd"
```

Notes:
- login is **`root` / `root`** (ALARM default), autologin is **not** configured.
- `con.py` uses sentinels; if a command returns `[no reply]`, the console was
  busy or you were not logged in. `python3 con.py -i` dumps raw output.
- the console floods with `WCN ... mdbg ...` kernel messages every ~5 s; run
  **`dmesg -n 1`** immediately after login and it goes quiet until reboot.
- The backtrace pointing at `gs_close` is a harmless g_serial warning.

---

## 4. Layout and artifacts

```
~/Andr36oid/rg405v-kernel/linux-mainline-sprd/    kernel source (armbian-729)
  build/                                          O= build dir, .config lives here
~/Andr36oid/rg405v-kernel/artifacts/
  configs/base618.config.verified   *** THE GOOD CONFIG — see §6 ***
  initramfs/                        embedded initramfs (init, busybox, firmware, .ko)
  uimages/Image-rg405v-root8.uimg   kernel currently on the card
  dtbs/ums512-rg405v-touch.dtb      DTB on the card
  arch-overlay/                     files copied into the Arch rootfs
  arch-install.sh                   writes ALARM + overlay to p3
  arch-diag.sh                      reads the Arch journal off the card
  seed-pkgcache.sh                  stages packages into p3's pacman cache
  write-kernel.sh                   writes a uImage to p2
  con.py                            USB console helper
  rocknix-joypad/                   vendored joypad driver + notes
~/Andr36oid/rg405v-backup/
  armbian-rootfs-2026-11-29/p3-rootfs.tgz   577 MB, the pre-Arch rootfs (rollback)
  armbian-config-2026-11-29/                wpa conf, network unit, ALSA state, .ko, ssh key
```

Card layout: **p1** 16 MiB SD U-Boot, **p2** 512 MiB vfat (`/boot`),
**p3** 231 GiB ext4 (`arch_root`).

---

## 5. Arch specifics that are easy to get wrong

### Wi-Fi is WPA2 only

`iwd` refuses WPA3 because the driver cannot register 802.11 auth frames:

```
Could not register frame watch type 00b0: -22
Network is WPA3-Personal...
Can't use SAE, trying WPA2
event: connect-failed, reason: 15        # 4-way handshake timeout
```

A WPA3-only AP therefore fails at the handshake (not a password problem).
**Use a WPA2 or WPA2/WPA3-mixed AP.** The working one is `Za` (WPA2), DHCP.

### Regulatory domain

The default `00` (world) blocks 5 GHz → `connect-failed, status: 1`.
Both are needed:

- `/lib/firmware/regulatory.db` in the **rootfs** (it only lived in the initramfs
  before, so the kernel could not load it after `switch_root`)
- `/etc/iwd/main.conf`:

```
[General]
Country=MA
```

### pacman 7 sandbox needs Landlock

Our kernel has no `CONFIG_SECURITY_LANDLOCK`, so every download aborts:

```
error: restricting filesystem access failed because Landlock is not supported by the kernel!
error: switching to sandbox user 'alpm' failed!
error: failed to synchronize all databases (failed to retrieve some files)
```

Fixed by uncommenting both in `/etc/pacman.conf`:

```
DisableSandboxFilesystem
DisableSandboxSyscalls
```

Also set: `ParallelDownloads = 1`, mirrors switched to `http://`, and add
`--overwrite '*'` to transactions — the base image's DB does not own files that
exist on disk (`openssl-3: /usr/lib/libssl.so.3 exists in filesystem`).

### The base image is older than the repo

Packages built today link `libssl.so.4`; the tarball ships `libssl.so.3`. That
is why `wpa_supplicant` was not a usable fallback and why `retroarch` failed to
exec. `pacman -Syu` is what reconciles it.

### Offline package transfer

The device's Wi-Fi is slow/flaky, so packages are fetched on the laptop:

1. on device: `pacman -Syu --print --overwrite '*' > /tmp/upg.txt`
2. pull the `http://` lines over the console
3. laptop: `xargs -P 10 curl -O`
4. `artifacts/seed-pkgcache.sh /dev/mmcblk0p3 <dir>` copies them into
   `p3:/var/cache/pacman/pkg` and clears `db.lck`
5. `pacman -Syu --overwrite '*'` then installs entirely from cache

### Enabled units in the Arch rootfs

`iwd`, `systemd-networkd`, `sshd`, `serial-getty@ttyGS0`, `getty@tty1`,
`rocknix-joypad-bind` (binds the joypad platform device — it never auto-binds),
`arch-setup` (first-boot package install; **delete
`/var/lib/pacman/.rg405v-setup` to make it run again**), `retroarch`
(`graphical.target`, `Conflicts=getty@tty1`).

RetroArch config lives at `/etc/retroarch/retroarch.cfg`:
`video_driver = "kmsdrm"`, ozone menu, udev input.

---

## 6. Kernel build — the one trap that costs a whole cycle

**Never run `make O=build olddefconfig` in this tree.** It silently deletes
`CONFIG_ARCH_SPRD`, `DRM_SPRD`, `DRM_PANEL_GENERIC_DSI`, `PANFROST`,
`INPUT_TOUCHSCREEN_GOODIX`, `IIO_ADC_SPRD` — no warning — and produces a kernel
with **no display, no GPU and no touch**.

Tell: the Image shrinks from **54,675,968** to **51,829,248** bytes.

Correct procedure:

```sh
cd ~/Andr36oid/rg405v-kernel/linux-mainline-sprd
cp ../artifacts/configs/base618.config.verified build/.config
scripts/config --file build/.config --enable <what you need>
#  ^ no olddefconfig. ever.
export ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu-
make O=build -j6 Image          # syncconfig leaves the symbols alone
```

**After any `.config` change the initramfs modules are stale** and the boot log
says `modprobe sc23xx_wlan_sdio FAILED` (no Wi-Fi, GPU, fan):

```sh
make O=build -j6 modules
cp build/drivers/net/wireless/unisoc/sc23xx_wlan{,_sdio}.ko \
   build/drivers/gpu/drm/panfrost/panfrost.ko build/drivers/hwmon/pwm-fan.ko \
   build/net/wireless/cfg80211.ko build/drivers/gpu/drm/scheduler/gpu-sched.ko \
   build/drivers/gpu/drm/drm_shmem_helper.ko \
   ../artifacts/initramfs/lib/modules/7.2.9+/
rm -f build/usr/initramfs_data.cpio*      # kbuild does NOT notice content changes
make O=build -j6 Image
```

Verify: `modinfo -F vermagic <ko>` must be `7.2.9+ SMP preempt mod_unload aarch64`,
and the embedded cpio must contain the new files.

Then: `artifacts/write-kernel.sh /tmp/opencode/Image-*.uimg`.

### Kernel features added this session

`CONFIG_CRYPTO_USER_API_HASH=y`, `CONFIG_CRYPTO_USER_API_SKCIPHER=y`,
`CONFIG_CRYPTO_USER_API_AEAD=y` — **`iwd` will not start without them** (it
probes `hmac(sha1)`/`cmac(aes)` through libkcapi/AF_ALG, even though
`/proc/crypto` already lists them). `wpa_supplicant` does not need this.

---

## 7. Next steps, in order

0. **Fix the DRM-master handover** (see §2): let GarlicUI render to the
   fbdev and RetroArch take the kmsdrm master, so games are visible.
1. Verify the gamepad in the launcher and in a game; adjust the RetroArch
   autoconfig profile if the physical X/Y feel swapped.
2. Install the cores where GarlicUI expects them
   (`/root/.config/retroarch/cores` → `/usr/lib/libretro`) and drop ROMs into
   `/media/Library`.
3. Make GarlicUI the boot frontend (systemd unit) instead of the
   `retroarch` service, which is currently disabled.
4. Display: decide whether the UI should be portrait 480x640 (native) or
   landscape 640x480 (DRM plane rotation) — see `23-rg405v-garlicos-port.md` §3.


1. **Finish the upgrade** (§2), reboot, confirm `systemctl is-system-running`.
2. **RetroArch on the panel**: `systemctl start retroarch`, then
   `journalctl -u retroarch -n 30`. Expect the ozone menu on 480×640. If EGL
   fails, the fallback is `video_driver = "sdl2"` with `SDL_VIDEO_DRIVER=kmsdrm`.
3. **Install cores** (small, now that the libs are current):
   `pacman -S libretro-pcsx-rearmed libretro-beetle-psx libretro-mupen64plus-next
   libretro-flycast libretro-snes9x libretro-mgba libretro-genesis-plus-gx
   libretro-sameboy libretro-desmume libretro-mame`
   (`libretro-ppsspp` and `libretro-fbneo` are **not** in ALARM under those names.)
4. **Audio on Arch**: `alsa-utils` was installed; the mixer routes must be
   re-applied (`S_NORMAL_AP01_P_CODEC SWITCH` etc., see
   `20-unisoc-mainline-kernel.md` / the GarlicOS recon note), then `alsactl store`.
5. **Stick axis mapping**: move ONE stick on ONE axis and confirm only one ABS
   code changes; then set `invert-abs*` / `amux-channel-mapping` in the DTB.
6. **`BTN_THUMBL`** is in the DTS source but **not in the DTB on the card** —
   build and deploy it with the next kernel.
7. **Touch corners**: confirm orientation; add `touchscreen-inverted-x/y` if the
   taps are mirrored.
8. **Frontend autostart**: `retroarch.service` is enabled at `graphical.target`.

---

## 8. Board quirks that keep costing time

- **Reboot is unreliable.** `sysrq-b` has hung with userspace dead; `systemctl
  reboot` has silently done nothing. **`systemctl poweroff` works**, then the
  power button brings it back. Always verify with `cat /proc/uptime`.
- **The power key used to power off on a short press** (logind default). Fixed
  with `/etc/systemd/logind.conf.d/00-rg405v.conf`
  (`HandlePowerKey=ignore`, `HandlePowerKeyLongPress=poweroff`).
- **`load average` is meaningless**: the three WCN worker threads sleep in `D`
  state forever and add ~3.0.
- **The panel needs a backlight write** — nothing in Arch does it; `arch-setup`
  writes `/sys/class/backlight/*/brightness`. If the screen is black, check it
  with `cat /sys/class/backlight/*/brightness`.
- Panel is **480×640 portrait**; landscape is a **DRM plane rotation**
  (`sprd_dpu.c` already exposes `drm_plane_create_rotation_property`, all
  rotations + reflections), not a mode change.
- **`/lib` is a symlink to `usr/lib`** — an overlay carrying a `lib/` directory
  breaks `cp -a`.
- `iwd` on this driver cannot do SAE/WPA3 (§5).

---

## 9. Rollback

Everything written to the card is reversible, and Android was never touched.

- Pre-Arch rootfs: `rg405v-backup/armbian-rootfs-2026-11-29/p3-rootfs.tgz` (577 MB)
  → extract onto a freshly formatted p3.
- Armbian configuration: `rg405v-backup/armbian-config-2026-11-29/`.
- Boot chain: p1/p2 were never rewritten by the Arch migration; only a kernel
  file on p2 changes.
- **No card in the slot → stock Android boots.**

---

## 10. The six blockers, in one line each

1. **iwd needs the kernel crypto *user-space* API** — `CRYPTO_USER_API_HASH` /
   `_SKCIPHER` were off; `/proc/crypto` alone is not enough.
2. **`olddefconfig` strips the SoC** — build without it (Image size tell).
3. **A config change invalidates the initramfs `.ko` files** — rebuild modules,
   copy them into the initramfs source, delete the cpio, rebuild.
4. **pacman 7 needs Landlock** — disable its sandbox in `pacman.conf`.
5. **WPA3 is unsupported by the driver** — use WPA2.
6. **World regdomain blocks 5 GHz** — `regulatory.db` in the rootfs +
   `Country=MA` in `iwd/main.conf`.
```

## 2026-11-29 (late): fan, reboot, and open boot items

**Fan root cause**: the fan PWM is `pwm@260000` (= physical 0x32260000, the
stock AON PWM; the bus translates addresses), but the `pwm-fan` node was
NESTED under the pwm controller in touch.dts - children of a pwm device are
never populated as platform devices, so the fan driver sat deferred.  Fixed
in `ums512-rg405v-touch.dts`: pwm-fan moved to root (`fan0`, levels 0/128/255)
plus active trips on ank0-thermal (55 °C -> half, 63 °C -> full) and
gpu-thermal (58 °C).  DTB rebuilt from `/proc/config.gz` (the tree had no
.config) and deployed to `/boot/dtb/rg405v/ums512-rg405v-touch.dtb` (the
extlinux-booted DTB - its model string still says "mem test", ignore that).
NOT YET VERIFIED: the device hung mid-deploy (see below).  After reboot
check `/sys/class/hwmon/*pwmfan*`, then `echo 255 > .../pwm1` spin test; if
silent, assert the fan rail: AON gpio 139 (chip base 640 -> line 139,
stock flags active-low) via sysfs/gpiod.

**Reboot/shutdown**: no PSCI reset, no syscon-reboot, sprd_wdt has no
restart handler -> `reboot` halts forever (hard power-off required).
Poweroff is fine (CONFIG_POWER_RESET_SC27XX=y, MFD cell auto-binds).
Fix staged: `system.conf.d/rg405v-watchdog.conf` (RebootWatchdogSec=20s ->
systemd lets the built-in watchdog reset the SoC during reboot).
Device must be hard power-cycled once to proceed.

**Boot UI**: archr-sway was started but never ENABLED - that is why no UI
loads at boot.  Staged: `systemctl enable archr-sway`.

**Wi-Fi**: bring-up path not yet identified (works only after manual steps
from the console).  Investigate on next boot: lsmod wcn/uwe5622, nmcli dev
status, dmesg | grep -i wcn, then add modules-load.d / service.

**Buttons (staged, not deployed)**: bridge permutation now maps printed
labels -> merged slots (A->0x130 south, B->0x131 east, X->0x134 west,
Y->0x133 north); RA profile roles a=1/b=2/x=5/y=4; SDL_GAMECONTROLLERCONFIG
default mapping in archr-sway.service gives the launcher sticks + d-pad;
sway bindsyms drive "DAC Gain" for the volume keys; /usr/bin/setsettings.sh
shim applies volume/brightness and logs unknown calls to
/var/log/setsettings.log.

**Volume (done)**: the sc2730 codec's audible volume is **HPL/HPR Gain**
(0..15, INVERTED: 15 = quietest -45 dB, 4 = loudest, <4 = mute; GarlicOS
spreadtrum.c is the reference).  `usr/local/bin/rg405v-volume`
get/set/up/down/mute is stateless (reads the gain registers).  The launcher's
Settings > Volume talks PulseAudio (`pactl get/set-sink-volume
@DEFAULT_SINK@ N%`), so `usr/bin/pactl` is a shim mapping those two verbs
onto rg405v-volume; other verbs answer benignly.  sway bindsyms map
XF86Audio{Raise,Lower}Volume/Mute to it; /usr/bin/setsettings.sh volume
delegates to it too, and its brightness case is a fallback (the launcher
writes the backlight sysfs itself).

**Volume, follow-up**: the volume KEYS were mapped only after a sway restart
(bindsyms load at start; there was no IPC socket to reload earlier).  Verified
by injecting KEY_VOLUMEDOWN through a virtual uinput keyboard: sway fired the
binding and the gain moved (54% -> 27%).  The Settings slider reach the shim
(`/var/log/pactl.log`), but the launcher's save failed with ENOENT because
`SystemCfg::load()` reads `/storage/.config/system/configs/system.cfg` and a
missing file is an error - the gain applied but the UI reverted.  Fix: seed
that file (and the archr-sway ExecStartPre now creates dirs + the empty file).

**Volume keys (root-caused)**: the kernel emitted KEY_VOLUMEUP/DOWN/POWER all
from ONE gpio-keys device, so udev tagged it `power-switch` and logind took an
exclusive evdev grab on the whole thing (power key handled by logind, volume
keys swallowed).  Fix in the DT: the volume keys moved to their own
`gpio-keys-volume` node (event3) - verified in sway as a keyboard, untouched
by logind.  The fan trips are NOT in this dts (parked: they hang the device
when the first PWM write hits while the SoC is already >55 degrees).

**A/Y still reversed (root-caused)**: the `Environment=SDL_GAMECONTROLLERCONFIG=
...` line in archr-sway.service contained spaces, so systemd silently dropped
it ("Invalid environment assignment") and the launcher ran with NO controller
mapping.  The assignment is quoted now and verified present in the launcher's
environ.  SDL mapping: a:b1 b:b2 x:b5 y:b4 (bridge already emits label-correct
codes: A->0x130, B->0x131, X->0x134, Y->0x133).

**Boot robustness**: Wi-Fi is systemd-networkd (NetworkManager is not even
installed) and connects on its own; the "Wi-Fi/UI drop until serial" boots
were the hung-DTB boots.  archr-sway now Restart=always and the session
unit creates the /storage config layout + seeds system.cfg.

**A/Y root cause (final)**: sdl2-compat+SDL3 **ignores SDL_GAMECONTROLLERCONFIG
entirely** and auto-maps the bridge as A=b1,B=b2,X=b4,Y=b5 (verified with a
probe: same result with/without the env).  The bridge now emits printed
X->0x133 (b4) and Y->0x134 (b5) so SDL's auto-map assigns them correctly,
and the RA profile uses x_btn=4 / y_btn=5.  The bogus env line is gone.

**GPU question**: Settings > System > GPU driver says "libmali" only because
that is ArchR's RK3562 default stored in a setting - there is no gpu-switch
script and no ARM blob on this system.  Rendering is Panfrost/Mesa throughout
(RetroArch log: "GL Version: OpenGL ES 3.1 Mesa"; the launcher's SDL/EGL goes
through the same driver).
