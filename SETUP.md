# RG405V Setup Snapshot — 2026-12-09 00:57 (the state that WORKS)

Reproduce anytime: build per `RG405V-PORT-GUIDE.md`, then apply this exact configuration.
Verify against the MD5s/numbers below — if they match, you have this exact known-good state.

## 1. Deployed kernel & boot (p2)
| Artifact | Value |
|---|---|
| Kernel | `7.2.9-edge-sprd-ums512` ("audio2" build: +MCDT +AGDSP), Image.uimg **16096187 B, md5 `7814e16b3e5c4f1befe1986993ffd80f`**, Dec 9 00:33 |
| DTB | `/dtb/base618/ums512-rg405v-touch.dtb`, known-good sha256 `5c98b9266956dc64210640f9cfce8480ab2ddfa311b3a555dcdeb22e14655ed8` |
| extlinux | `default base618` |
| cmdline | `... fbcon=rotate:1 clk_ignore_unused regulator_ignore_unused` (both flags MANDATORY — sticks break without `regulator_ignore_unused`) |
| Card | 32 GB "clean618" (ALARM rootfs), root `archr`, static IP `192.168.1.231` on Tenda_ED9470_5G |

## 2. Gamepad module (the critical part)
| Artifact | Value |
|---|---|
| Module | `a8dcabdc90e74fd4e07bde8abd257a03` — cal-retry hardened build (joypad_open retries ≤10× until read is 400..5000 before accepting center) |
| Location | `/usr/lib/modules/7.2.9-edge-sprd-ums512/extra/rocknix-singleadc-joypad.ko`, vermagic clean (no `+`) |
| Backup | `.ko.bak-precalretry` (previous `93898be7...`) |

`/etc/modprobe.d/rocknix-joypad.conf` — EXACT working line:
```
options rocknix_singleadc_joypad en_idle=1 settle_us=50 adc_scale=1 read_samples=1 discard_first=0 xtalk=0 recal_disable=1 adc_clip_threshold=99999 flush_scale0=0 inject_k=0 inject_thresh=1400 inject_low=400 deadzone_override=60 inj_f_lo=0,0,0,0,180,0,0,0,0,0,0,0,0,0,140,0 tuning_p=158,132,117,141 tuning_n=148,134,156,136
```
**NO `cal_*` params** — auto-centering at every open is the proven behavior. Fixed cal values drift between boots (rest pads move ±30 mV) and cause off-center pointers.

### Meaning of each param (why it is what it is)
- `en_idle=1 settle_us=50` — mux EN toggling per poll, 50 µs settle (vendor-equivalent mechanics)
- `adc_scale=1 read_samples=1 discard_first=0` — one conversion per axis per poll (vendor-mirror; averaging is worse)
- `recal_disable=1` — no runtime re-centering (a hold while recal fires would steal the center)
- `adc_clip_threshold=99999 flush_scale0=0` — dual-range fallback fully disabled
- `inject_k=0` — coupling-matrix correction OFF (verified no measurable benefit; causes noise amplification when >0 with /(1000−f) math)
- `deadzone_override=60` — small deadzone so rest reads 0 but tiny drift still invisible
- `tuning_p=158,132,117,141 tuning_n=148,134,156,136` — per-slot per-direction gain to reach full ±32767 range (DTS tuning 400 = ×4 gain bomb was the "×4 pointer slam" root cause; per-direction because the analog rails are asymmetric: up reaches ~1736 mV, down only ~230 mV)

### Calibration data (this boot, slot order RY, RX, LY, LX)
- Rest pads: **[827, 948, 799, 915] mV** (drifts ±30 mV per boot — auto-cal handles it)
- Rails: full-up ≈1730 mV, full-down ≈230 mV, full-left(right stick) ≈1716 mV
- evdev extremes (SDL = evdev×18.2): X ±1363/1312, Y −1188/+1584, Z −1380/+1404, RZ −1254/+1173
- Axes: ABS_X=left-stick-X, ABS_Y=left-stick-Y, ABS_Z=right-stick-X, ABS_RZ=right-stick-Y
- Buttons: A b0, B b1, X b2, Y b3, L1 b4, R1 b5, Select b6(×2 reports), Start b7(×2), Back b9?? (b6/b7 double-report cosmetic), UP b10?, DOWN b11?, LEFT b12, RIGHT b13, L2 b312/BTN_TL2, R2 b313/BTN_TR2. **L3/R3 don't exist in hardware** (no stick clicks).

### Hard rules learned (do not violate)
1. **Never reload the module while an app holds the controller** — SDL apps go deaf/corner-painted. Restart frontend after any reload/reboot.
2. Module reload + `depmod -a` after replacing the .ko (boot-time load needs the index).
3. Debugfs `last` rows mix channel/slot indexing (`joypad_dbg[amux_ch]` vs `[nbtn]`, mapping `<3 2 1 0>`) — don't do cross-field arithmetic on it; evdev + user's eyes are ground truth.
4. sysfs array params print empty until set (`.num` quirk) — harmless, defaults still active.
5. `inject_thresh=1400` with `inject_k=0` = detector idle. If injection ever needs cancellation again, use `inject_k>0` ONLY with the plain-`c = v − drag` math (no ÷(1000−f)).

## 3. Display & frontends
- sway session (`rg405v-es.service`, active): `output DSI-1 transform 90`, execs `/usr/bin/rg405v-frontend-loop` (respawn supervisor)
- `/root/.config/frontend` = `zfront` (Zenith theme). ES-DE 4.0.0-alpha GLES build also installed — switch via the Frontend-*.sh ports entries or the config file
- **NEVER set ES-DE's ScreenRotate ≠ 0** (it persists in `/root/ES-DE/settings/es_settings.xml` and compounds with sway → sideways). Same for any SDL app: rotation belongs to sway only.
- Never `SDL_VIDEODRIVER=kmsdrm` (card0 is display-only → EGL_BAD_MATCH); wayland under sway is correct.
- Vulkan: `vulkan-panfrost` + `PAN_I_WANT_A_BROKEN_VULKAN_DRIVER=1` (baked in `/etc/environment`).

## 4. Services & network
- Active: `rg405v-es`, `rg405v-fan`, `seatd`; sshd, iwd, systemd-networkd (iwd-managed IP)
- Fan: `/usr/bin/rg405v-fanctl` + `rg405v-fan.service` (enabled) — ON 55 °C / OFF 47 °C, 5 s poll, GPIO 779 + pwm; verified by real-heat test (ON 56 °C → OFF 43 °C)
- WiFi: static `192.168.1.231` on Tenda_ED9470_5G (iwd `[IPv4]` in the .psk); DHCP elsewhere; helpers `/usr/bin/wifictl` (zfront menu), `/usr/bin/brightness`, `/usr/bin/volume`
- Serial: `/dev/ttyACM0` gadget (0525:a4a7), login root/**archr** via `console5.py`/`serlogin2.py`

## 5. Known open issues
- **Audio**: no soundcards — ASoC card parse fails at dai link 16 (`BE_NORMAL_AP01_CODEC`, `-517`): `vbc@33480000` (`vbc-v4` CPU DAI) never binds. Current kernel (audio2) has MCDT/AGDSP enabled — didn't unblock it. Next: diff our dtsi's 59 links vs factory's 21 (prune `sprd-sound-fe-be.dtsi`) or probe-enable remaining vbc deps.
- **L2/R2**: physical buttons fire (BTN_TL2/TR2) but ES-DE wizard skipped them; patch `es_input.xml` via SDL button-index probe when needed.
- **B/T**: not yet brought up/tested.
- **archr-launcher**: placeholder slot in the frontend switcher (Rust port pending).

## 6. Quick reproduction checklist
1. Build kernel/DTB per PORT-GUIDE §1-4 (extract config from deployed Image, ADI patch, hide `.git` during build).
2. ALARM rootfs: `root:archr`, sshd+iwd enabled, `algif_hash`+`algif_skcipher` modules (iwd needs them), `25-wlan.network` not needed (iwd IP config), sshd `PermitRootLogin yes`.
3. Deploy module + write the exact conf line from §2. Run `depmod -a`.
4. extlinux: `fbcon=rotate:1 clk_ignore_unused regulator_ignore_unused` on cmdline.
5. sway transform 90 + frontend config per §3; enable rg405v-es/fan/seatd.
6. Boot → check rest pads ~[830, 945, 800, 920] ±30 → tester shows centered pointers, full range, all buttons.

---

## 2026-12-09 LATE-NIGHT UPDATE — Home/Return button feature

**Feature** (user request): the physical home/return button (middle button) now works in zfront:
- **1 tap** = back/return in menus (maps to Action::B)
- **Hold ≥1 s** = opens the home panel (Resume/Quit/Save/Load — same as START+R1 default combo)

**How it works**:
- Button fires evdev `KEY_BACK (code 158)` on `/dev/input/event4` (joypad). ES wizard had labeled it "hotkeyenable" (button id 15).
- `zfront.homemenu.combo=home` in `/storage/.config/system/configs/system.cfg` selects it (new combo option).
- zfront patches (source `/root/zfront-src/src/`, binary rebuilt 2026-12-09 02:01, 4622376 B):
  - `homemenu.hpp`: `enum class Combo { ..., HomeKey }`
  - `homemenu.cpp`: `combo_from_setting("home")` → HomeKey; `combo_codes(HomeKey) = {158}`
  - `sdlr.cpp`: acts loop — `if (a == Action::Hotkey) a = Action::B;` (tap = back in menus; hold handled by homemenu watcher)
  - `menu_game.cpp`: HOME MENU BUTTONS choice now includes `{"home", "HOME BUTTON (hold)"}`
- In-game: tap does nothing, hold ≥1 s opens the panel (chord watcher reads raw evdev, kernel codes).

**Device state at shutdown (2026-12-09 ~02:00)**: kernel audio2 (`7.2.9-edge-sprd-ums512`), gamepad module a8dcabdc (cal-retry hardened) + final conf, zfront 4622376B (2026-12-09 02:01) with home-button feature, frontend=zfront, wifi Tenda_ED9470_5G (static 192.168.1.231), fan service enabled (55/47 °C), services rg405v-es + seatd active. Device powered OFF cleanly at end of session.

**Open for next session**: user verifies home button tap/hold on the real device; audio link-16 fix (vbc-v4 DAI binding); L2/R2 into es_input.xml; BT bring-up; archr-launcher Rust port; gamepad PER-STICK RANGE pass (SDL currently caps ~25-27k of ±32767).
