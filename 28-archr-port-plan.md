# 28 — Port plan: adopt the ArchR firmware image as the RG405V userland

**Decision (2026-12-02, user):** stop assembling the userland script-by-script. Take the ready
ArchR rootfs image (built for the RK3326 handheld family), strip the device/SoC-specific parts,
and swap in our proven RG405V pieces. Rationale: we have **proven every subsystem separately**
tonight — boot chain, display, Wi-Fi, SSH, fan, buttons, sticks, launcher session, RetroArch,
PortMaster, ARMSX2 core. What remains is the *integration work the ArchR distro already did*
(session, OSD, settings, updates, tool set). The value is in their tested integration, not in our
re-implementation.

## Source image facts

| item | value |
|---|---|
| file | `~/Andr36oid/rg353v-backup/arch-rootfs/archr-rootfs.img` |
| fs | ext4, label `ARCHR_ROOT`, UUID `59f779ff-6b9e-4c85-aabe-000c2905f049`, raw (no partition table) |
| size | 7.25 GiB |
| arch | aarch64 (works on our T618) |
| contains | launcher + session, OSD, input_sense, archr-config, tools/modules, PortMaster tree, moonlight, retroarch + cores, pipewire layout, pacman hooks, quirks |

## Keep (device-independent)

- launcher (archr-launcher), session supervisor, sway stack, OSD, input_sense
- archr-config, volume, wifictl (REPLACE with our wpa_cli version — see below), tools/modules
- PortMaster tree + scripts, moonlight, retroarch + cores, pipewire/wireplumber layout
- pacman hooks (kernel guard = OURS), autostart skeleton, locales
- /etc/profile.d ArchR function library (get_setting etc.) + 999-export mechanism

## Strip (RK3326/other-device specific)

- `/usr/lib/modules/*` and any kernel package files (we bring our own kernel + modules)
- `/lib/firmware` blobs for other SoCs (keep what our T618 needs: SC2355, AGDSP) — our firmware set
  is already staged and takes precedence
- RK3326 quirks in `/etc/profile.d/quirks/*` and device DT trees — keep only generic entries
- `/usr/lib/autostart` entries for RK3326-only hardware
- optional: `/home/ark` Debian chroot compat + box86 (RK3326 x86 shim) — box**64** is aarch64 and
  stays for potential x86_64/FEX path; box86 is irrelevant on ARM64-only

## Swap in (our proven RG405V pieces)

| piece | ours |
|---|---|
| kernel | 7.2.9-edge-sprd-ums512 (base618 tree) or 7.1.0-rc1 (beebono tree) |
| modules | matching `localversion` set (vermagic-exact; we now know the drill: `CONFIG_LOCALVERSION` + `utsrelease.h` override, `M=` external build works) |
| DTB | `ums512-rg405v-touch.dtb` (480×640 panel, 0x1e0×0x280, fan pwm ch0 + regulator GPIO 139, joypad-adc sticks, gpio-keys-gamepad) |
| boot chain | boot0 open SPL → SD U-Boot p1 → p2 kernel/DTB/initrd → p3 rootfs (unchanged) |
| display | `output DSI-1 mode 480x640 transform 90` (sway), fbcon=rotate:1 (console) |
| Wi-Fi | **wpa_supplicant** backend; `wifictl` = our wpa_cli implementation (iwd impossible: no AF_ALG) |
| fan | pwmfan `pwm1_enable` on/off curve (58 °C on, 50 °C off) — 2-wire fan, duty has no effect |
| sticks | rocknix-singleadc-joypad built as external module for the exact kernel (verified tonight: 4 axes) |
| buttons | gpio-keys-gamepad, canonical map (doc 26) + Home/KEY_F10 + Back/KEY_BACK |
| settings store | /storage/.config/system/configs/system.cfg + /storage/.config/archr/systems.cfg (our catalog: tools/ports/gb/gbc/snes/psx/n64/ps2) |
| kernel guard | IgnorePkg + PreTransaction hook (never install distro kernel) |

## Migration order (each step reversible)

1. **Copy** the ArchR image to a spare SD (or grow it onto our 238 GB card p3) — never destroy the
   running card.
2. Boot it with our current p1/p2 (kernel+DTB) — verify the launcher session comes up and the
   device-specific pieces (display rotation, Wi-Fi, fan, sticks, buttons) work with our glue over
   their userland.
3. Strip/replace in-place (list above), one group at a time, with a boot test after each.
4. ROMs → `/storage/roms/<system>`; keep the catalog from doc 27 §13.
5. Keep our current card image + all artifacts as the fallback (it works today).

## Known porting risks

- Their `/etc/profile.d/001-functions` + `050-sway.conf` force `XDG_RUNTIME_DIR=/var/run/0-runtime-dir`
  and sway must match (we hit this tonight).
- Their session supervisor needs our patched `archr-launcher-session` (positional args clobbered by
  the profile — patch in `artifacts/rootfs-overlay/usr/local/bin/`).
- Their `wifictl` is iwd-based → replace (ours is deployed and verified).
- RK3326 launch scripts assume emulator binaries that are =m for other SoCs; keep cores only.
- Deep sleep (03-power) still needs the CM4 pm_sys + AGDSP + USB PHY work from thwonp's doc — it is
  kernel/DT work on OUR tree, independent of the userland swap.
"""
