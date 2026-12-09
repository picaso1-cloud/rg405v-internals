# RG405V Linux Port — Sources & References

Everything that was used to build the working RG405V Linux port (mainline
kernel 7.2.9, Arch Linux ARM rootfs, fixed analog sticks, ES-DE + zfront).

## Kernel

| Source | What it gave us |
| --- | --- |
| [`thwonp/linux-mainline-sprd`](https://github.com/thwonp/linux-mainline-sprd) | **The kernel we build** (7.2.9, branch with UMS512/T618 support, Armbian sprd family heritage). Build recipes in [PORT-GUIDE.md](PORT-GUIDE.md) |
| [`crackerjacques/linux-mainline-sprd`](https://github.com/crackerjacques/linux-mainline-sprd) | Armbian sprd family trees (`armbian-73`, `armbian-74`, `armbian-729`, `rg-rotate-experiments`) — DT/driver cross-reference, RG Rotate port |
| `rg-rotate-linux` (local mirror) | Armbian RG Rotate build tree: vendor 5.4 source at `vendor/linux-kernel-5-4-ums512/`, initramfs firmware overlay (`src/initramfs/overlay/lib/firmware/`) |
| [`archanaberry/advan-vxtux-6.18.52`](https://github.com/archanaberry/advan-vxtux-6.18.52) | VXTux 6.18.52 for a sibling Unisoc handheld — same PMIC (SC2730), upstream-identical ADC driver; good "second opinion" tree |
| GammaOS Next v1.1 (eMMC) | Vendor 5.4.161 reference: their `sc27xx_adc.ko` is byte-identical C to upstream; `spi_sprd_adi` module keeps `sprd_adi_write_wait` (the ADI write-drain we ported into 7.2, commit `7b829ce8f`) |
| macromorgan gists: [UART bootlog](https://gist.github.com/macromorgan/80b24e9a9ab2a652b089b0baa15e9aa1) · [DTB/DTBO](https://gist.github.com/macromorgan/26ce27f60b32f591aefc976bcb9a6a76) | Stock boot log + decompiled factory device tree (joypad node, panel, PMIC) — saved locally in `archive/board-analysis/` |

## Rootfs (clean618 card)

| Source | What it gave us |
| --- | --- |
| [`ArchLinuxARM-aarch64-latest.tar.gz`](https://fl.us.mirror.archlinuxarm.org/os/ArchLinuxARM-aarch64-latest.tar.gz) | The rootfs (os.archlinuxarm.org is often down; the `fl.us.` mirror works). Extract with `bsdtar -xpf`. Notes: `pacman` needs `--disable-sandbox` (no Landlock on 7.2.9), SigLevel=Never avoids unsigned-db friction |
| Factory Wi-Fi creds | Converted wpa_supplicant blocks → `/var/lib/iwd/*.psk` files (iwd format: `[Security] Passphrase=...`, chmod 600) |

## Gamepad driver

| Source | What it gave us |
| --- | --- |
| ROCKNIX `rocknix-singleadc-joypad` (upstream singleadc-joypad lineage) | The driver we forked; our tuned version lives in the sibling `rg405v-kernel` repo (`artifacts/rocknix-joypad/rocknix-singleadc-joypad.c`) and as `archive/testing-labs/rocknix-singleadc-joypad.c` snapshot |
| Vendor `singleadcjoy.ko` (5.4, pulled from GammaOS `vendor_dlkm`) | Ground truth for amux select (`en=0` then table, 10–20 µs settle), per-axis deadzone/tuning math, sysfs shape |
| GammaOS live captures | Clean-axes reference measurements while root-causing the stick blend |

## Display / graphics

| Source | What it gave us |
| --- | --- |
| Mesa `panfrost` + `vulkan-panfrost` (ALARM packages) | GLES 3.1 (works), Vulkan 1.3 on Mali-G52 (works with `PAN_I_WANT_A_BROKEN_VULKAN_DRIVER=1` for Bifrost v7) |
| [ES-DE](https://gitlab.com/es-de/emulationstation-de) | Frontend. Build recipe in [launchers/README.md](launchers/README.md) (`-DGLES=ON`, FreeImage 3.18.0 unbundled) |
| [`zenmode-adri/Zenith`](https://github.com/zenmode-adri/Zenith) | zfront frontend source (ROCKNIX fork UI) + `es-theme-zenith`; our patches in [launchers/](launchers/) |
| [`archr-linux/archr-launcher`](https://github.com/archr-linux/archr-launcher) | Rust launcher (future port; needs systems.cfg/runemu.sh ecosystem) |
| sway + cage + seatd | Wayland stack: sway as session compositor (`output DSI-1 transform 90`), cage for single-app kiosk testing |

## Firmware / extras

| Source | What it gave us |
| --- | --- |
| `rg405v-kernel/artifacts/firmware/` + rg-rotate initramfs overlay | Unisoc Wi-Fi firmware: `wcnmodem.bin`, `agdsp.bin`, `pm_sys.bin`, BT pskey/rf configs, `sprd/` subdir — required in `/usr/lib/firmware/` or the WCN driver retries forever |
| [Khronos OpenGL ES 1.x headers](https://github.com/KhronosGroup/OpenGL-Registry/tree/main/api/GLES) | Needed for ES-DE's GLES build (`/usr/include/GLES/`) |
| AUR `freeimage` (FreeImage 3.18.0 + unbundle + libraw patches) | ES-DE dependency; ALARM has no freeimage package |
| [`bmdhacks/malisx2`](https://github.com/bmdhacks/malisx2) | Evaluated, NOT applicable (targets ARM kbase, not panfrost) — noted here to avoid re-evaluating |

## Related projects

- [`dag7dev/awesome-anbernic`](https://github.com/dag7dev/awesome-anbernic) — Anbernic model/project index
- [cinque.dk turborelic note](https://cinque.dk/bomba/posts/turborelic-rg353v-yocto/) — RG353V Yocto approach (Rockchip, pattern only)
- GammaOS issues #154/#185 — community stick reports on the same panel/ADC stack
