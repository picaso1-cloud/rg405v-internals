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

The ALARM base tarball does not ship `wpa_supplicant`, and pacman needs the
network — but the network needs Wi-Fi. Two ways out:

1. **Offline package extraction** (chosen): download the aarch64 packages on the
   laptop and untar them into the rootfs. `wpa_supplicant` depends on
   `glibc, libdbus, libnl, openssl, pcsclite, readline`; the base system already
   has most of those, so the bundle is small.
2. USB-Ethernet gadget (`g_ether`) from the initramfs would give pacman a wire,
   but it needs a kernel config change and an init change — more moving parts
   than warranted for one package.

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
  joypad bind unit.
