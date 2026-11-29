# RG405V: the GarlicOS reference port, and what we took from it

**Status 2026-11-29.** GarlicOS already ships a working RG405V: a Buildroot
rootfs with **GarlicUI** as the launcher and **RetroArch** as the emulator, on
the vendor 5.4 kernel. This note records what was lifted from it, what was
deliberately left behind, and the two hard problems it solved for us (the
gamepad as a single device, and the display/input wiring).

Sources:

| what | where |
|---|---|
| GarlicOS rootfs (aarch64) | `GarlicOS/buildroot` releases, `aarch64-rootfs.7z` (v2.0.2) — contains `rootfs.f2fs` |
| GarlicOS buildroot tree | `github.com/GarlicOS/buildroot` → `package/garlicui`, `package/gamepad`, `package/audio` |
| Stock RG405V DTBO | the vendor overlay (also mirrored in a gist) — authoritative panel + button data |
| Our earlier recon | `recon/20261129-garlicos/` in this repo |

---

## 1. What GarlicOS is

Not a mainline port: the bootloader repo carries a re-signed **stock Unisoc
5.4 Android kernel**, and the rootfs is Buildroot. So its kernel cannot be
lifted — but its **device data** is a complete, working description of this
board, and its **userspace** is a proven launcher/emulator pairing.

Inside the rootfs:

```
/usr/bin/garlicui            the launcher      (SDL 1.2 + SDL_image/ttf/gfx, rsvg, cairo)
/usr/bin/retroarch           the emulator      (video_driver = "sdl", input_driver = "sdl")
/root/.config/retroarch/autoconfig/Internal Gamepad.cfg
/usr/share/{icons,locale,library}
/usr/share/oswald, fira-sans, noto-sans
```

The launcher expects an SD card layout:

| path | meaning |
|---|---|
| `/media/Library` | the game library (template in `/usr/share/library`) |
| `/media/boot` | per-folder `config.xml` + `icons/` overrides |
| `/media/RetroArch` | playlists, thumbnails, save states |
| `/root/.config/retroarch/` | RetroArch config + `cores/` |

It launches games with `retroarch -L <core> <game>` (`retroarch.c`,
`RETROARCH_EXECUTABLE` env var overrides the binary).

---

## 2. The gamepad: one device, and the code that goes with it

The RG405V's buttons and its two analogue sticks come from **two** kernel
input devices on the vendor side:

* `singleadc-joypad` (vendor `singleadcjoy.ko`) — the 4-way analog mux, one
  ADC channel, plus **the face buttons and shoulders as GPIO children**;
* `gpio-keys` — power/volume only.

GarlicOS merges them in **userspace** (`package/gamepad/src/rg405.c`): a daemon
reads both evdev nodes and re-emits everything on one **uinput** device named
*"Internal Gamepad"*, translating the scancodes on the way.

We did the same thing one level better — **in the kernel**:

* the vendored `rocknix-singleadc-joypad` driver already supports GPIO
  button children (it was only kept out by a probe check that the buttons
  lived in a separate `gpio-keys` node);
* so the buttons were **moved into the `joypad-adc` DT node** and the
  `gpio-keys-gamepad` node was deleted.

Result on the device: **one** evdev node, `RG405V Joypad` (`js0` + `event3`),
17 buttons + 4 axes. SDL, RetroArch and every other evdev consumer now see a
single controller — exactly the R36S layout Arch-R uses.

The DT change (in `arch/arm64/boot/dts/sprd/ums512-rg405v-touch.dts`):

```
	joypad_adc: joypad-adc {
		...
		pinctrl-names = "default";
		pinctrl-0 = <&joypad_pins_func &joypad_pins_misc>;
		...
		btn-thumbl { ... };              /* already there */
		btn-dpad-up { ... };             /* moved from gpio-keys-gamepad */
		... 16 buttons in total ...
	};
```

### Button codes: ours vs the stock DTBO

The stock RG405V DTBO (vendor overlay) assigns:

| physical (gpio) | stock code | ours | Linux name |
|---|---|---|---|
| A (116) | `0x134` | `0x130` | BTN_SOUTH / BTN_A |
| B (112) | `0x131` | `0x131` | BTN_EAST / BTN_B |
| X (88)  | `0x133` | `0x133` | BTN_NORTH / BTN_X |
| Y (113) | `0x130` | `0x134` | BTN_WEST / BTN_Y |
| SELECT (55) | `0x13a` | same | BTN_SELECT |
| START (87)  | `0x13b` | same | BTN_START |
| TL/TR/TL2/TR2 | `0x136`-`0x139` | same | |
| THUMBL (20) | `0x13d` | same | left stick click |
| THUMBR (23) | `0x13e` | same | right stick click |

The stock overlay swaps **A and Y** relative to the button *positions*; ours
follows the position (A = south/bottom, B = east/right, X = north/top,
Y = west/left), which is what libretro's RetroPad (SNES naming) expects and
what Arch-R's R36S profile assumes. The d-pad differs more: the stock DTBO
reports it as an **analog hat** (`ABS_HAT0X/Y` on GPIOs 26/25/97/86), while we
keep four digital `BTN_DPAD_*` keys on the same GPIOs — the same physical
wiring, simpler for every consumer.

### RetroArch needs an autoconfig profile

RetroArch's udev joypad driver numbers a device's buttons by **the order in
which its evdev key codes are scanned** (`input/drivers_joypad/udev_joypad.c`,
`button_bind[]`). That order is *not* the libretro RetroPad order, so without
a profile RetroArch binds the wrong buttons and the gamepad looks dead.

Our merged device produces exactly the index layout of Arch-R's R36S:

```
b=0 (south)  a=1 (east)  x=2 (north)  y=3 (west)
l=4  r=5  l2=6  r2=7  select=8  start=9  l3=11  r3=12
up=13  down=14  left=15  right=16
```

Profile: `arch-overlay/root/.config/retroarch/autoconfig/RG405V Joypad.cfg`
(same shape as Arch-R's `r36s_Gamepad.json`).

---

## 3. The display

The stock DTBO panel node:

```
"G lanes=2 format=rgb888 size=109,62 ..."      /* 109x62 mm glass */
"M clock=25600 horizontal=480,60,42,60 vertical=640,10,4,10 default=1"
```

so the DSI raster is **480x640** on landscape glass, and the only mode the
connector advertises is `480x640` (`modetest -c`: "480x640 59.97 ... preferred,
driver"). Our panel driver uses exactly that.

**The 640x480 question.** GarlicUI is designed around a **640x480**
reference UI (`gui.h: SCALING_REFERENCE_WIDTH 640 / _HEIGHT 480`) and scales
it to whatever `SDL_GetVideoInfo()->current_w/h` reports — so it adapts to the
native mode rather than forcing one. GarlicOS's RetroArch also runs at the
native mode (`video_rotation = "0"`).

So: the raster is 480x640, and a 640x480 UI is obtained by **rotating the
framebuffer** — our driver exposes the DRM plane rotation property
(`DRM_MODE_ROTATE_0/90/180/270` in `sprd_dpu.c`), which is what the handoff
called "landscape is a DRM plane rotation, not a mode change". Nothing sets
that property for us yet: neither SDL2's kmsdrm backend nor wlroots touch it,
so the rotation has to come from the driver (or a small helper).

---

## 4. libinput has no gamepads — this is why sway could not work

The Arch-R launcher is **sway + bemenu**, and sway's input path is wlroots →
**libinput**. On this system:

* `libinput_udev_create_context()` returns **NULL** unless libinput is handed
  a pre-made udev context (probed with a small C program; wlroots passes NULL,
  so wlroots never creates its libinput context);
* even with a working context, libinput **does not enumerate our joystick**:
  libinput 1.32's capability list is `KEYBOARD, POINTER, TOUCH, TABLET_TOOL,
  TABLET_PAD, GESTURE, SWITCH` — **there is no gamepad capability**, so a
  device with ABS axes + BTN keys is simply ignored.

A device that *is* seen (the `gpio-keys-system` keyboard, the Goodix
touchscreen) works fine, which is why the failure looked mysterious.

**Workaround used:** SDL. SDL's joystick backend does not use libinput — it
reads `/dev/input/js*` directly. Verified on the device:

```
num joysticks: 1
  [0] name='RG405V Joypad' axes=4 buttons=17 hats=0
```

So SDL-based programs (GarlicUI, EmulationStation) and RetroArch's own udev
driver see the gamepad; Wayland compositors do not. That is the whole reason
the frontend is GarlicUI and not sway.

---

## 5. GarlicUI on our system

Deployed from the GarlicOS rootfs image (the SDL 1.2 addons are not packaged
for Arch/ALARM):

| file | from |
|---|---|
| `/usr/local/bin/garlicui` | GarlicOS rootfs (prebuilt aarch64) |
| `/usr/local/lib/garlicui/libSDL-1.2.so.0*`, `libSDL_image-1.2.so.0*`, `libSDL_ttf-2.0.so.0*`, `libSDL_gfx.so.13*` | GarlicOS rootfs |
| `libicuuc.so.70` + `libicudata.so.70` | GarlicOS rootfs (ICU version-tags its symbols, so a symlink to our icu 78 does **not** work) |
| `/usr/share/{icons,locale,library}` | GarlicOS rootfs |
| `/usr/share/oswald`, `fira-sans`, `noto-sans` (+ `/usr/share/fonts/*` symlinks) | GarlicOS rootfs |

Runs with:

```sh
LD_LIBRARY_PATH=/usr/local/lib/garlicui SDL_VIDEODRIVER=kmsdrm garlicui
```

It then owns the DRM master and draws the launcher on the panel.

**Open problem — the DRM master handover.** GarlicUI (SDL 1.2, kmsdrm) holds
the DRM master, so the RetroArch it spawns cannot take it (SDL2's kmsdrm
fails to become master and exits). The intended split is:

* GarlicUI on the **fbdev** (`SDL_VIDEODRIVER=fbcon` → `/dev/fb0`), which is
  scanned out while no DRM master is active, and
* RetroArch on **kmsdrm** (the master) while a game runs.

`SDL_VIDEODRIVER=fbcon` currently fails with *"Unable to open mouse"* —
SDL 1.2's fbcon driver insists on a mouse device and there is none on this
board. A uinput mouse (or making the touchscreen look like one) is the fix.

---

## 6. What we did *not* take from GarlicOS

* the vendor kernel and bootloader (we already have a mainline kernel and our
  own boot chain; the vendor stack has no GPU acceleration);
* the userspace merge daemon (`package/gamepad`) — the kernel now merges the
  devices for us;
* their `Internal Gamepad` autoconfig profile — ours is measured from the
  device and matches the R36S layout.

Their audio package (`package/audio/src/spreadtrum.c`) *was* taken: the
`S_*_P_CODEC` mixer switches that make the codec route work
(`artifacts/rg405v-audio-routes.sh`).
