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
| RetroArch | **installed** 1.22.2-6, was failing `libssl.so.4`; OpenSSL 4 now on disk |
| **In flight** | **`pacman -Syu` is running right now** (pid 534), currently installing `linux-firmware-*`. 421 packages from the seeded cache, no network needed. |
| Audio | worked under Armbian via mixer routes; **not yet re-applied on Arch** |

---

## 2. What is running right now (resume point)

A full system upgrade was started over the USB console:

```sh
nohup pacman -Syu --noconfirm --overwrite '*' --disable-download-timeout >/tmp/syu.log 2>&1 &
```

- log: `/tmp/syu.log` on the device
- cache: `/var/cache/pacman/pkg` has **421 packages (582 MB)**, seeded from the
  laptop — the upgrade downloads nothing
- last seen (~18:59): `upgrading linux-firmware-cirrus... / linux-firmware-intel...`
  (keyring population finished; it is now writing the 1.8 GB of packages)
- `pacman` has already replaced **OpenSSL 3 with 4** (`/usr/lib/libcrypto.so.4`,
  `libssl.so.4` exist). While the transaction runs, **new `pacman` invocations
  fail** with `libcrypto.so.3: cannot open shared object file` — that is expected,
  the running process has the old libs mapped.
- `systemd` 262 is in this batch → **reboot afterwards** before trusting the UI.

**First thing to do on resume:**

1. Read the console (`artifacts/con.py`) and check `tail -3 /tmp/syu.log`,
   `pgrep -c pacman`, and whether `/var/lib/pacman/db.lck` is gone.
2. If the transaction finished: `reboot` (see §8 — reboot is unreliable; use
   `systemctl poweroff` + power button if it hangs).
3. After the reboot: `systemctl status retroarch`, then install cores (§7).

---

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
