# Moving the rootfs to Arch Linux ARM (aarch64)

Decision: **Arch Linux ARM becomes the userland; the kernel, DTB, initramfs and
boot chain stay exactly as they are.**

## Why Arch, with numbers

`archlinuxarm.org` publishes `retroarch 1.22.2-6` for **aarch64** in its official
repos, plus the cores that matter on a T618 — all native packages, no
cross-compiling:

| | |
|---|---|
| `retroarch` | 1.22.2-6 (Debian trixie ships 1.20.0) |
| PS1 | `libretro-pcsx-rearmed`, `libretro-beetle-psx` |
| N64 | `libretro-mupen64plus-next` |
| Dreamcast | `libretro-flycast` |
| MAME | `libretro-mame` |
| 8/16-bit | `libretro-snes9x`, `libretro-mgba`, `libretro-genesis-plus-gx`, `libretro-sameboy`, `libretro-desmume` |

For comparison, Debian trixie offers **12** `libretro-*` packages, and none of
PS1/N64/Dreamcast/MAME. That is the whole argument for Arch.

`emulationstation-de 3.5.0` is in the AUR for the console-style frontend later.

GPU is real: `eglinfo` reports `Mali-G52 r1 MC2 (Panfrost)`, **OpenGL ES 3.1**
(Mesa 27.0.0). No Mali blob is needed for a Bifrost G52 — the earlier "GPU lacks
firmware" note applies to CSF parts, not this one.

## What changes, and what does not

```
BootROM -> open SPL (eMMC boot0) -> SD U-Boot (p1)
        -> kernel + DTB + initramfs   (p2, unchanged)
              └─ switch_root -> /dev/mmcblk0p3   <-- ONLY this changes
```

So p2 (kernel, DTB, extlinux) and p1 (U-Boot) are not touched. The initramfs
already hands over to whatever filesystem is on p3, which is why the swap is
low-risk.

Things that must follow the kernel rather than the distro:

- the joypad module (`rocknix-singleadc-joypad.ko`, vermagic `7.2.9+`) —
  copied from the Armbian harvest into `/lib/modules/7.2.9+/extra`
- `/lib/firmware/sprd/wifi_board_config.ini` and `wcnmodem.bin` — these live in
  the **initramfs**, so they survive the rootfs swap untouched

## The bootstrap problem: Wi-Fi before pacman

The ALARM base tarball ships neither `wpa_supplicant` nor `iwd` (49,104 files,
checked), and pacman needs the network — but the network needs Wi-Fi.

**Chosen: extract `iwd` offline.** Checked both options by their real dependency
trees:

| bootstrap | pulls in |
|---|---|
| `wpa_supplicant` | `glibc, libdbus, libnl, openssl, pcsclite, readline` — and **pcsclite pulls polkit**, which is not in the base |
| **`iwd` + `ell`** | `ell` needs only `glibc, libgcc`, both present |

So the offline bundle is exactly two packages (`iwd 3.12-2`, `ell 0.83-1`),
untarred straight into the rootfs. Nothing else is pre-installed, which also
avoids a *partial upgrade*: pulling today's glibc or openssl from the rolling
repo into an older base image is how these migrations break.

iwd is also a fine long-term choice (it has `iwctl`, built-in auto-connect, and
`/var/lib/iwd/<ssid>.psk`), so the installer pre-seeds the credential from the
harvested wpa_supplicant config — the PSK goes on the card, never into git.

Everything else (`alsa-utils`, `i2c-tools`, `evtest`, `retroarch`, cores) waits
for `pacman`, because `alsa-utils` alone would drag in `perl`, `pciutils`,
`fftw` and `libsamplerate`.

After the keyring is initialised (`pacman-key --init && pacman-key --populate
archlinuxarm`), normal `pacman -S` takes over.

## ROCKNIX/GarlicOS binaries: what is worth importing

- **Cores**: libretro cores are plain shared objects with a C ABI. ROCKNIX's
  prebuilt aarch64 cores *would* load in Arch's RetroArch. But Arch's own
  packages are the same thing, maintained, and matched to its glibc — so prefer
  them.
- **EmulationStation binary**: not worth it. ROCKNIX's ES is
  `ROCKNIX/emulationstation-next` built against their exact libboost/SDL2/vlc
  sonames; chasing those on Arch is more work than building ES-DE from the AUR.
- **ES configs**: `es_input.cfg` and `es_features.cfg` from
  `ROCKNIX/distribution:projects/ROCKNIX/packages/ui/emulationstation/config/`
  are plain data (controller mappings, system definitions) and are directly
  reusable. This is the part actually worth importing.
- **Kernel modules**: no. 5.4 vermagic, cannot load on 7.2.9.

## Rollback

Before the write, `rg405v-backup/armbian-config-2026-11-29/` holds the Armbian
configuration (wpa conf with the PSK, network unit, rc.local, ALSA state, ssh
key, the joypad `.ko`) and the 352-package dpkg selection list. p3's used data
is only ~1.2 GB, so a tarball of it is cheap insurance; the original
`base618-card.img` can recreate the Armbian rootfs if needed.

## First boot on Arch: what the journal said

The first Arch boot **succeeded**; the journal (read straight off the card)
shows:

```
Reached target Multi-User System        Reached target Graphical Interface
Reached target SSH Access Available     Started Serial Getty on ttyGS0
Started Getty on tty1                   Startup finished in 1min 18s
systemd-resolved: Using degraded feature set UDP ... for DNS server 192.168.1.1
```

iwd associated from the seeded PSK and networkd applied the static address
without any interaction. The only reason the system went away was
`logind: Power key pressed short -> Powering off` — a stray button press, which
is exactly the failure mode that has cost this project several boot cycles.
Fixed with `HandlePowerKey=ignore` + `HandlePowerKeyLongPress=poweroff`.

Two more things the first boot exposed, now handled in the overlay:

- **The panel needs a backlight write.** Nothing in Arch sets it, so the
  screen stays black; `arch-setup.sh` writes `brightness` for every
  `/sys/class/backlight/*/`.
- `Goodix-TS 3-0014: Direct firmware load for goodix_927_cfg.bin failed with
  error -2` — the GT911 driver wants a config blob that does not exist on this
  board. It is harmless (the chip's own config was read successfully and touch
  works), but it is expected noise.

## Files

- `artifacts/arch-install.sh` — formats p3, extracts the tarball, applies the
  overlay, copies the joypad module and credentials, enables units.
- `artifacts/arch-overlay/` — `/etc/fstab`, hostname, the network unit, and the
  joypad bind unit. It must contain **no `lib/` directory**: in Arch `/lib` is a
  symlink to `usr/lib`, so `cp -a` of an overlay `lib/` fails with
  "cannot overwrite non-directory". The joypad module is copied separately.

Installed and verified offline (2026-11-29): 2.1 GB used, `systemd`, `pacman`,
`iwctl` present, `/sbin/init -> usr/lib/systemd/systemd` (so `switch_root
/newroot /sbin/init` works), joypad `.ko` under `/lib/modules/7.2.9+/extra/`,
`/var/lib/iwd/Tenda_ED9470.psk` at mode 600, and `serial-getty@ttyGS0` +
`getty@tty1` enabled.

## Arch bring-up: what actually blocked it

Four separate things, all found the hard way. Worth reading before touching
another Unisoc/Arch install.

### 1. Wi-Fi needs the kernel's *user-space* crypto API

`iwd` starts by probing for `hmac(sha1)`, `cmac(aes)` etc. and refuses to run
without them ("No HMAC(SHA1) support found"). The algorithms were all present in
`/proc/crypto` — what was missing was the **userspace half** of the crypto API
that libkcapi/AF_ALG needs:

```
# CONFIG_CRYPTO_USER_API_HASH is not set
# CONFIG_CRYPTO_USER_API_SKCIPHER is not set
```

Enabled both. `wpa_supplicant` does not need this (it does the crypto in
userspace), which is why Wi-Fi worked under Armbian with the same driver.

### 2. `olddefconfig` silently strips the SoC support

See `20-unisoc-mainline-kernel.md` — `make olddefconfig` deletes
`CONFIG_ARCH_SPRD`, `DRM_SPRD`, `PANFROST`, `GOODIX` and friends, producing a
kernel with no display/GPU/touch. Build without it.

### 3. Changing `.config` invalidates the initramfs modules

The initramfs embeds `.ko` files built against the previous config. After a
config change their vermagic no longer matches and the boot log says
`modprobe sc23xx_wlan_sdio FAILED` — no Wi-Fi, no GPU, no fan. Fix:

```sh
make O=build -j6 modules
cp build/.../*.ko artifacts/initramfs/lib/modules/7.2.9+/
rm -f build/usr/initramfs_data.cpio*     # kbuild does not notice content changes
make O=build -j6 Image
```

### 4. pacman 7's download sandbox needs Landlock

```
error: restricting filesystem access failed because Landlock is not supported by the kernel!
error: switching to sandbox user 'alpm' failed!
error: failed to synchronize all databases (failed to retrieve some files)
```

Our kernel has no `CONFIG_SECURITY_LANDLOCK`, so the sandbox cannot start and
every download aborts. pacman.conf ships the escape hatches commented out:

```
DisableSandboxFilesystem
DisableSandboxSyscalls
```

Uncomment both (`/etc/pacman.conf`) and `pacman -Sy` works.

### 5. The Wi-Fi AP must be WPA2, not WPA3

`iwd` reports:

```
Network is WPA3-Personal...
Can't use SAE, trying WPA2
event: connect-failed, reason: 15     (4-way handshake timeout)
```

The driver cannot register 802.11 auth frames
(`Could not register frame watch type 00b0: -22`), so **SAE is impossible**.
Against a WPA3-only AP the fallback to WPA2-PSK fails at the handshake. This is
a driver feature gap, not a password problem: use a WPA2 (or WPA2/WPA3 mixed)
network. A WPA2 AP connects immediately and gets DHCP.

### 6. Regulatory domain

The default `00` (world) domain blocks 5 GHz, which shows up as
`connect-failed, status: 1` before the handshake even starts. Fixes:

- put `regulatory.db` in the **rootfs** `/lib/firmware/` too (ours only lived in
  the initramfs, so the kernel could not load it after `switch_root`)
- `/etc/iwd/main.conf`:

```
[General]
Country=MA
```

### Offline package transfer (the fast path)

The device's Wi-Fi is slow and flaky ("Operation too slow. Less than 1
bytes/sec"), and the ALARM repo has moved well past the base image. Downloading
a transaction twice is wasted time, so:

1. On the device, get the exact download list without fetching:
   `pacman -Syu --print --overwrite '*' > /tmp/upg.txt` (or `pacman -Sp <pkgs>`)
2. Pull the `http://` lines off over the USB console.
3. Fetch them on the laptop with `xargs -P 10 curl -O`.
4. Copy into `p3:/var/cache/pacman/pkg` (`artifacts/seed-pkgcache.sh`).
5. `pacman -Syu --overwrite '*'` on the device then installs entirely from cache.

Two things that bite:

- **`pacman -Sy` needs the download sandbox disabled** (see Landlock above), and
  the mirror list must be reachable; `pacman -Sp/--print` still works with the
  sandbox off.
- `--overwrite '*'` is needed because the ALARM base image's package database
  does not own files that exist on disk (`openssl-3: /usr/lib/libssl.so.3
  exists in filesystem`).

### The base image is older than the repo

`retroarch` from the repo links `libssl.so.4`; the base image ships
`libssl.so.3`, so it fails at exec:

```
/usr/bin/retroarch: error while loading shared libraries: libssl.so.4
```

The same applies to `wpa_supplicant` (which is why it was not a usable fallback
for iwd). Any package installed from the rolling repo assumes the current
libraries, so the base image has to be brought up to date with
`pacman -Syu` (421 MB / 1.8 GB installed for this image) before anything
GUI-related will run.
