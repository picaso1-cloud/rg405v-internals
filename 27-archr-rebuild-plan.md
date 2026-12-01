# 27 — Rebuild plan: RG405V Linux firmware ("Arch-R"), functional from ready parts

**Date:** 2026-12-01 · **Status:** ACTIVE PLAN · supersedes the ad-hoc session ordering.
Sources: docs 20/21/22/24/26, `HANDOFF-ARCH-2026-12-01.md` §10–15, tonight's session results.
External reference: <https://wiki.nura.eco/wiki/Unisoc_Tiger_T610/T618_(UMS512)> (Anubis-blocked
2026-12-01, retry via cache — boot chain + U-Boot logic notes expected there).

## 0. Ground truth — what is proven and stays

| part | state |
|---|---|
| Boot chain | `BootROM → boot0 open SPL (fa259f, verified) → SD U-Boot (p1) → kernel 7.2.9 + DTB (p2) → rootfs (p3)`. No card → eMMC OS. **All iteration happens on the card; zero eMMC risk.** |
| Current system | Boots to `systemd running`; 12 thermal zones live; USB console gadget (`0525:a4a7`) autologin root. |
| eMMC | unchanged tonight except `boot0`; full factory PAC rollback on the laptop. |
| Userspace stack | `arch-overlay/` already has sway + archr + RetroArch + gamepad-bind + console services. |
| GPU | Panfrost + Mesa GLES 3.1 on the G52 (doc 22, measured) — no blob needed. |
| Known-open (mainline) | touch GT911 NACK, ADC sticks, audio unverified on 7.2.9, fan (no hwmon node), `iw scan` crashes CP2, reboot/shutdown unverified. |

**Lesson from tonight:** interactive serial-console work is fragile (bash line-editor + echo
overlap). All device control goes through **SSH**; serial is emergency-only, short commands,
base64-wrapped (`console3.py`).

## 1. Decision gate 0 — root on the eMMC OS: NOT NEEDED NOW

What still needs eMMC writes? `boot0` is done. Kernel/DTB/rootfs iteration lives on the card.
Root is only required for *future* eMMC writes (SPL/U-Boot update) — and we have three paths:

| path | state | verdict |
|---|---|---|
| GarlicOS (root by design) | works (boot0 write tonight), boot entry flaky | keep card as root tool |
| **GammaOS Next** (Magisk root, Android 14) | archive + extracted scripts on disk; fastbootd flash **proven on this device** (Nov-12 `log.txt`: every partition OKAY) | **the maintenance choice, when needed** |
| BROM | writes to `splloader` wedge the link, no commit (proven ×3) | dead |

**Verdict:** stay on factory Android (card-out OS) until the Linux rebuild needs an eMMC write or
GarlicOS stops working; then flash GammaOS Next Lite (10 min, `FlashPartitions.sh` + `EraseUserData.sh`,
does not touch the SD boot chain). No root work blocks the rebuild.

## 2. Phase A — Linux core (build order, acceptance per item)

| # | item | work | acceptance |
|---|---|---|---|
| A0 | reliable access | ssh over wlan0 (openssh already in image, IP from DHCP); serial = emergency only | non-interactive root shell + scp from laptop |
| A1 | display/panel | verify DRM/fbcon on boot (11-29 had a picture; tonight unverified); fix DTB if panel late/down | picture on panel every boot |
| A2 | buttons canonical | doc 26 code→label table; verify `singleadc-joypad` + `gpio-keys`; wire volume/brightness/home | every physical button emits the canonical code |
| A3 | fan | port `pwm-fan` node from vendor DT (`recon/vendor.dtb`) into our DTB; userspace temp→PWM curve | audible under load, silent idle |
| A4 | audio | sc2730 codec state file, speaker test | stereo audio out |
| A5 | Wi-Fi | wpa_supplicant profile; avoid `iw scan` (CP2 crash) — use `wpa_cli` | associates, ssh over wlan0 |
| A6 | touch + sticks | GT911 NACK debug (i2c), ADC stick calibration | touch + sticks usable |

Kernel/DTB changes are made in `rg405v-kernel`, flashed **to the card** (p1/p2), never the eMMC.

## 3. Phase B — boot speed & UX

- B1 `systemd-analyze` → trim units; measure wall-clock to launcher.
- B2 U-Boot `bootdelay=0` (p1 env), kernel `quiet`, Anbernic logo on panel from first paint.
- B3 verify reboot/shutdown + watchdog handover (11-29 open item).

## 4. Phase C — launcher & emulators (the product)

- C1 **rootfs decision:** prove A0–A5 on the current Armbian rootfs, then switch p3 to
  **Arch Linux ARM** (doc 22: native `retroarch` + PS1/N64/DC/MAME cores, Panfrost GLES 3.1;
  `arch-install.sh` ready; tarball must be downloaded). Kernel/DTB unchanged by the swap.
- C2 launcher: **ArchR** (revive `archr-sway.service` from the overlay), driven by the A2 map.
- C3 RetroArch + cores; per-core performance pass.
- C4 volume/brightness keys, charge LED, sleep behavior.

## 5. Phase D — stretch (deferred)

PanVK/Vulkan measurement (mainline only), Proton/FEX x86 experiment, GammaOS Next flash
(gate 0), card update script (`rsync`-able image delta).

## 6. Repo layout for the rebuild

- plan: this file (`27-archr-rebuild-plan.md`)
- kernel/DTB: `~/Andr36oid/rg405v-kernel/` (out/, dts/)
- card image + overlay + scripts: `~/Andr36oid/rg405v-kernel/artifacts/`
- state: `PROJECT-STATUS.md` updated per phase completion
- access tool: `/tmp/opencode/console3.py` — copy to `rg405v-internals/tools/` (survives /tmp wipes)

## 7. Security note

A GitHub token was pasted in chat; pushes use SSH (`git@github.com:picaso1-cloud/...`) and worked
all session — the token is **not needed and must not be stored in the repo**. Revoke it at
github.com/settings/tokens.
