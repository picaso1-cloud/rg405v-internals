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
