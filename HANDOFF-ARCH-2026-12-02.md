# HANDOFF — 2026-12-02 · RG405V: working Arch handheld (launcher + tools), pre-port state

**Resume point after compaction.** Read with: `27-archr-rebuild-plan.md` (phases + log),
`28-archr-port-plan.md` (next strategic step), `26-rg405v-garlicos-live-observations.md`
(hardware facts), `24-rg405v-kernel-experience.md` (kernel port), doc 21 (boot chain).

## 1. Device state right now

| layer | state |
|---|---|
| **eMMC** | factory Android 12 v1.23 intact (card-out OS). `boot0` = **base618 open SPL** `fa259f…` (verified read-back 2026-12-01); `boot1` = stock `dc56ff3b…` (hardware fallback). GarlicOS `vbmeta`/`vendor_boot` still on eMMC (irrelevant to SD boot now). |
| **SD card** | our build: p1 U-Boot (DHTB, base618) · p2 FAT: 7.2.9 uImage + `ums512-rg405v-touch.dtb` (panel+fan+buttons+joypad nodes) + initrd · p3 ext4 (238 G): **Arch Linux ARM + full working stack** |
| **LAN** | `root@192.168.1.231`, ssh key `/home/souhail/.ssh/id_ed25519` (ed25519, generated 12-01) |
| **Serial** | `/dev/ttyACM0` on the laptop; gadget service in the rootfs; getty = **direct root bash** (no password) |
| **Fan** | silent at idle; `pwm1_enable` 0/2 on-off curve (58 °C on / 50 °C off) |
| **Boot UI** | sway (DSI-1 480×640, transform 90) + `archr-launcher-session.service` supervisor → launcher (97–160 ms first frame) |

## 2. Verified working (evidence-backed)

- **Display**: native 480×640 raster, landscape via sway transform 90 + `fbcon=rotate:1`.
  Working DTB = `ums512-rg405v-touch.dtb` (timings `480,197,2,249 / 640,26,2,22`, full vendor init
  sequence, RGB888, 2 lanes). The Rotate's 720×720 blob = the old "black/shadow" bug — never use it.
- **Wi-Fi**: wpa_supplicant (`wpa_supplicant-wlan0.service`), networks Tenda_ED9470_5G + ISLA BLANCA 1.
  **iwd is impossible on this kernel** (no AF_ALG → no algif_hash/skcipher). `wifictl` was rewritten
  over `wpa_cli` — contract: `scanlist --detail` → `ssid\tsecurity\tsignal\tconnected\tknown`
  (verified `Tenda_ED9470_5G\tWPA2\t-56\t1\t1`), `connect`, `forget`, `enable`, `disable`.
  `wpa_cli` binary deployed separately (it was missing).
- **Buttons**: `gpio-keys-gamepad` — all 18 codes (BTN_SOUTH/EAST/NORTH/WEST, TL/TR/TL2/TR2,
  START/SELECT, THUMBL/R, DPAD_UP/DOWN/LEFT/RIGHT) + `KEY_BACK` (gpio124) + `KEY_F10` Home (gpio126).
  evtest-verified. Launcher reacts (dpad navigates, Y = menu) — needs `SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS=1`.
- **Sticks**: `RG405V Joypad` (rocknix-singleadc-joypad, **external module** built for the exact
  kernel, 4 axes). Built with `CONFIG_LOCALVERSION="-edge-sprd-ums512"` +
  `include/generated/utsrelease.h` override (strip the `+`) → vermagic exact match. The joypad-adc DT
  node must NOT carry pinctrl (gpio-keys owns the pad mux; pin 143 conflict otherwise).
- **Launcher**: sway + supervisor session; catalog `/usr/share/archr/systems.cfg` (+ user copy in
  `/storage/.config/archr/`): tools, ports, gb, gbc, snes, psx, n64, ps2. **Rule: only systems with
  `game_count > 0` are listed**; empty dirs = hidden. `A`/`Y` swapped via
  `/storage/.config/SDL-GameControllerDB/gamecontrollerdb.txt` (GUID `19007b94010000000100000000010000`).
- **Settings menu**: opens (Network/Sound/Controls/Games/Region/Appearance/Achievements/System/Storage).
  Network page drives `wifictl` (now working). Audio = pipewire + pipewire-pulse (pactl connects;
  `XDG_RUNTIME_DIR=/var/run/0-runtime-dir`).
- **Emulators**: retroarch + gambatte, snes9x, pcsx_rearmed, mednafen_psx, mupen64plus_next,
  mednafen_supergrafx; **ARMSX2 libretro core** (PS2, nightly arm64) at
  `/usr/lib/libretro/armsx2_libretro.so`; `runemu.sh` deployed (launch contract).
- **Tools**: PortMaster full tree (`/usr/config/PortMaster`, 24 MB) + entry
  `/storage/roms/ports/PortMaster.sh` → `foot --fullscreen -e start_portmaster.sh`;
  moonlight `/usr/bin/moonlight`; `/storage/.config/modules/` = 18 ArchR tool scripts.
- **Volume keys**: `input.service` (input_sense) + `archr-osd` deployed; user confirmation pending.
- **pacman 7.1.0** works (sandbox disabled via `DisableSandboxFilesystem`/`Syscalls`).
  **Kernel protection**: `IgnorePkg = linux-aarch64 linux-aarch64-rc` + PreTransaction hook
  `/usr/local/bin/rg405v-kernel-guard` (aborts any distro-kernel transaction, verified exit=1).
- **Boot autostart**: `sway.service` + `archr-launcher-session.service` both enabled.

## 3. Open items / known issues

1. **Volume keys** not yet user-verified (service deployed, pipewire works).
2. **PortMaster via foot** — deployed, user test pending (was launched without a TTY before).
3. **Moonlight collection** visibility in the launcher pending confirmation (binary present).
4. **grim screenshots are black** on the rotated output (tooling only; user sees the real screen).
5. **HUD** (MangoHud in-game + always-on status bar) — not started (plan: doc 27 §12 C5).
6. **Deep sleep** — documented recipe (thwonp base618 docs/deep-sleep.md): CM4 `pm_sys` firmware,
   AGDSP cooperative off, USB PHY clock gate at suspend, `arm,no-tick-in-suspend`; target 3.3 mA.
   Kernel/DT work on our tree — not started.
7. **7.1 kernel (beebono tree)** build + `ums512-rg405v.dts` exist and compile; not yet boot-verified
   (the 7.2.9 vendor kernel is the proven one). The 7.1 tree has pwm-fan/joypad built-in.
8. **ArchR image port** (doc 28) = the agreed next strategic step. Recommendation: spare SD.
9. PS2 (ARMSX2) on T618 = slow; test only.
10. `systemd-networkd-wait-online` fails (expected without wired net) — harmless. `usb-gadget.service`
    shows failed due to the old `$$` escaping bug in its file (gadget works); the corrected unit is in
    the repo overlay.

## 4. Exact procedures (copied from tonight)

**Serial console** (autologin bash):
```
python3 rg405v-internals/tools/console5.py /dev/ttyACM0 "cmd; cmd" 20
# login flow: paced 16-byte writes, \r endings, cfmakeraw; see tools/console4.py
```

**Restart the UI session** (after changing userland files):
```
ssh root@192.168.1.231 "systemctl restart archr-launcher-session"
# full compositor restart: systemctl restart sway.service (kill-mode can hang → systemctl kill -s KILL sway)
```

**Screen capture** (works when grim cooperates):
```
ssh root@192.168.1.231 "XDG_RUNTIME_DIR=/var/run/0-runtime-dir WAYLAND_DISPLAY=wayland-1 grim /tmp/s.png"
scp root@192.168.1.231:/tmp/s.png /tmp/opencode/s.png   # then view the PNG
```

**Build an external module for the running kernel** (the sticks recipe):
```
cd ~/Andr36oid/rg405v-kernel/linux-mainline-sprd
sed -i 's/^CONFIG_LOCALVERSION=""/CONFIG_LOCALVERSION="-edge-sprd-ums512"/' .config
make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- olddefconfig prepare
sed -i 's/7\.2\.9-edge-sprd-ums512+/7.2.9-edge-sprd-ums512/' include/generated/utsrelease.h
# then make -C . M=<dir with Kbuild + .c> modules  → deploy to /lib/modules/$(uname -r)/extra/<exact-name>.ko
```

**Rebuild + stage the DTB** (SIGPIPE hazard: never pipe dtc into head):
```
gcc -E -nostdinc -undef -x assembler-with-cpp -I arch/arm64/boot/dts -I arch/arm64/boot/dts/sprd \
  -I include arch/arm64/boot/dts/sprd/ums512-rg405v-touch.dts > /tmp/t.i.dts
scripts/dtc/dtc -I dts -O dtb -o /tmp/ums512-rg405v-touch.dtb /tmp/t.i.dts 2>/tmp/dtc.log
# scp → device: mount /dev/mmcblk0p2 /mnt; cp → /mnt/dtb/base618/ums512-rg405v-touch.dtb; umount; reboot
```

**Launcher data paths**: settings `/storage/.config/system/configs/system.cfg`; catalog
`/usr/share/archr/systems.cfg` + `/storage/.config/archr/systems.cfg`; ROMs
`/storage/roms/<system>/`; cache `/storage/.cache/archr-launcher/` (delete to force rebuild);
log `/var/log/archr-launcher-session.log`; module scripts `/storage/.config/modules/`.

**Recovery (proven)**: device dark → BROM (`1782:4d00`, power off + hold Home/Back + plug):
```
spd_dump --wait 25 fdl fdl1 0x5500 fdl fdl2 0x9efffe00 exec \
  rawdata 0 blk_size 65535 write_part misc <PAC>/misc.img set_active b
```
Full restore: SPD Upgrade Tool + factory PAC (Windows VM). Boot0 restore image:
`rg405v-backup/boot-slots-2026-11-28/splloader-boot0.img` (`dc56ff3b…`).

## 5. Next actions (in order)

1. User verification round: volume keys, PortMaster (foot), Moonlight collection, A/Y orientation.
2. Commit the current userland state; keep the working card as the fallback image.
3. **ArchR port on a spare SD** (doc 28).
4. HUD (doc 27 C5) + input test page (C6).
5. Deep sleep (CM4 pm_sys + AGDSP + USB PHY) — kernel/DT.
6. Real ROMs into `/storage/roms/<system>/`.

## 6. Artifact index (laptop)

| what | path |
|---|---|
| kernel tree (7.2.9, working) | `~/Andr36oid/rg405v-kernel/linux-mainline-sprd` |
| kernel tree (7.1 beebono) | `~/Andr36oid/rg-rotate-linux/src/linux-7-1-sprd` |
| RG405V dts (both trees) | `arch/arm64/boot/dts/sprd/ums512-rg405v-touch.dts` + `-dts` variants |
| proven card image (base) | `~/Andr36oid/rg405v-kernel/artifacts/base618/base618-card.img` (+.xz) |
| ArchR rootfs image (port source) | `~/Andr36oid/rg353v-backup/arch-rootfs/archr-rootfs.img` |
| ArchR distro repo | `~/Andr36oid/Arch-R` (scripts: `projects/ArchR/packages/archr/sources/scripts/`) |
| launcher repo (built on device too) | `~/Andr36oid/…` clone at `/root/archr-launcher` on device |
| overlay (all deployed files) | `rg405v-kernel/artifacts/rootfs-overlay/` |
| ARMSX2 core | `~/Andr36oid/downloads/armsx2-linux-arm64-libretro-sha[c727c2d13c]/armsx2_libretro.so` |
| pacman/arch pkgs | `~/Andr36oid/downloads/archpkgs/` |
| tools | `rg405v-internals/tools/console5.py`, `tools/xfer.py`, `tools/console3.py` |
| boot0/1 backups | `rg405v-backup/boot0|boot1-backup-2026-12-01.bin` |
