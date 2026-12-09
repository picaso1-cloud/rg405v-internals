# RG405V Mainline Linux Port — Complete Reproduction Guide

**Device:** Anbernic RG405V (Unisoc UMS512 / T618 "sharkl5pro", SC2730 PMIC, Mali-G52, 4 GB RAM, DSI panel `d53e6ea8966` 480×640 portrait-mounted, HC4052 analog mux for sticks, SGM4855 audio amp, aw32257 charger).
**Kernel:** mainline 7.2.9 (`linux-mainline-sprd`, crackerjacques lineage) + local patches.
**Status as of 2026-12-09:** boots, WiFi, sshd, sticks PERFECT, display (sway+rotation), ES-DE + zfront, Vulkan panfrost, fan hysteresis. Audio in progress (see §9).
**This document = everything needed to reproduce the port from scratch.**

---

## 0. Source trees on the dev laptop

| What | Path |
|---|---|
| Mainline kernel tree (7.2.9) | `/home/souhail/Andr36oid/rg405v-kernel/linux-mainline-sprd` |
| Vendor 5.4 kernel source (reference) | `/home/souhail/Andr36oid/rg-rotate-linux/vendor/linux-kernel-5-4-ums512` |
| Joypad module build dir | `/home/souhail/Andr36oid/rg405v-kernel/artifacts/rocknix-joypad/` |
| Firmware subset | `/home/souhail/Andr36oid/rg405v-kernel/artifacts/firmware/` (+ `/home/souhail/Andr36oid/rg-rotate-linux/src/initramfs/overlay/lib/firmware/`) |
| Padtest sources | `/home/souhail/Andr36oid/rg405v-kernel/artifacts/padtest/` (padtest.c, padtest_logger.c, stickmon.c) |
| ES-DE source | `/home/souhail/Andr36oid/es-de-src` |
| Factory DTB (decompiled) | `rg405v-internals/board-analysis/macromorgan-rg405v.dts` |
| Vendor modules (reference) | `rg405v-kernel/artifacts/vendor-singleadcjoy/` |

Toolchain: `aarch64-linux-gnu-gcc` (Arch host package `aarch64-linux-gnu-gcc`), `mkimage` (uboot-tools), `dtc`.

---

## 1. Kernel config (the exact recipe)

The config is NOT carried between machines — extract it from the deployed kernel so the Image stays byte-compatible with the rootfs modules (vermagic + module ABI):

```bash
tail -c +65 Image.uimg > Image.gz && gunzip Image.gz
scripts/extract-ikconfig Image > deployed.config
```

Then set:
```
CONFIG_LOCALVERSION="-edge-sprd-ums512"
# CONFIG_LOGO is not set        # tree lacks a logo ppm → build error otherwise
```

**CRITICAL:** move `.git` away before every build, or `LOCALVERSION+` gets a `+` appended → vermagic `7.2.9-edge-sprd-ums512+` → ALL modules fail to load ("vermagic mismatch"). Restore afterwards.
```bash
mv .git .git-hidden    # build
mv .git-hidden .git    # after
```

Config flags that matter (state that WORKS):
- `CONFIG_SPI_SPRD_ADI=y` (builtin — carries the ADI write-race patch, §2)
- `CONFIG_CRYPTO_USER_API_HASH=m` + `CONFIG_CRYPTO_USER_API_SKCIPHER=m` → build `crypto/algif_hash.ko algif_skcipher.ko` (needed by iwd; iwd fails with "No HMAC(SHA1) support" without them)
- Audio (§9): `CONFIG_SND_SOC_SPRD=y`, `CONFIG_SND_SOC_UNISOC_VBC_V4_SC2730=y`, `CONFIG_SND_SOC_SPRD_MCDT=y`, `CONFIG_SPRD_AGDSP=y`
- Everything else: keep identical to the deployed vendor-lineage config.

**Module-only rebuilds** (joypad etc.) do not need this — only ABI compat with the running kernel.

---

## 2. Kernel patch #1 — ADI write race (REQUIRED)

`drivers/spi/spi-sprd-adi.c` (PMIC bus — the SC2730 ADC registers ride on it). Mainline dropped 5.4's `sprd_adi_write_wait()`; without it, PMIC register writes (ADC CH_CFG/CHN_RUN) race with FIFO drain → conversions run with stale channel/scale → stick cross-contamination at the ADC level.

Patch (commit `7b829ce8f` in the local tree): restore the post-write FIFO sync:
```c
#define REG_ADI_ARM_FIFO_STS   0x30
#define BIT_ARM_WR_FREQ        BIT(31)
```
after each `writel` in `sprd_adi_write()`, poll `REG_ADI_ARM_FIFO_STS` bit31 (up to 2000 tries) — byte-equivalent of 5.4's `sprd_adi_write_wait()`.

Proof this matters: GammaOS (5.4, has write_wait) reads the pads clean at raw level; unpatched 7.2 blended ±60-80% during holds with byte-identical register sequences. Full analysis: `progress-2026-12-04/ADI-WRITE-RACE-2026-12-07.md`.

---

## 3. Kernel Image build & packaging

```bash
cd linux-mainline-sprd
mv .git .git-hidden
# config: use extracted deployed.config + the flags from §1
make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- olddefconfig
make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- -j$(nproc) Image
make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- -j$(nproc) modules   # if module ABI changed
gzip -9c arch/arm64/boot/Image > /tmp/Image.gz
mkimage -A arm64 -O linux -T kernel -C gzip -a 0x80080000 -e 0x80080000 \
        -n "Linux 7.2.9-edge-sprd-ums512" -d /tmp/Image.gz /tmp/Image.uimg
mv .git-hidden .git
```
Sanity: `Linux version 7.2.9-edge-sprd-ums512` in `arch/arm64/boot/Image` strings, **no trailing `+`**. Deployed size was 41,503,232 bytes uncompressed for the original config — a wildly different size means config drift; re-extract (§1).

Out-of-tree modules (joypad):
```bash
make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- M=../artifacts/rocknix-joypad DEVICE=H700 modules
```
Deploy modules via `modules_install` + re-tar, or copy individual `.ko` into `/usr/lib/modules/7.2.9-edge-sprd-ums512/extra/` + `depmod -a`.

---

## 4. Device tree

Source: `arch/arm64/boot/dts/sprd/ums512-rg405v-touch.dts` (local file, derived from the factory DTB + rg-rotate work). Key nodes:
- panel `d53e6ea8966` (DSI, 480×640 portrait — rotation is handled in software, §7)
- `singleadc-joypad` node (§6)
- fixed regulators for sticks/fan
- factory DTB reference: `board-analysis/macromorgan-rg405v.dts` (the Android ground truth)

```bash
make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- dtbs
# output: arch/arm64/boot/dts/sprd/ums512-rg405v-touch.dtb
```
Known-good DTB sha256 `5c98b9266956dc64210640f9cfce8480ab2ddfa311b3a555dcdeb22e14655ed8`.

**Do not** remove `amux-channel-mapping` (the driver requires it; the vendor module hardcodes its own table instead). **Do not** add a `rotation` property — the vendor panel driver ignores it.

---

## 5. Boot partition & extlinux

SD layout: p1 uboot (16 MB raw), p2 BOOTFS (vfat, 512 MB), p3 rootfs (ext4).
p2 contents:
```
/Image.uimg                      # kernel (§3)
/dtb/base618/ums512-rg405v-touch.dtb
/extlinux/extlinux.conf
/initrd-fw.cpio.gz               # optional; vendor firmware + module early-load
```
`extlinux.conf` (working entry):
```
label base618
    linux /Image.uimg
    fdt /dtb/base618/ums512-rg405v-touch.dtb
    append root=PARTUUID=<rootfs-partuuid> rootwait rw console=ttyGS0,115200n8 console=tty0 fbcon=rotate:1 net.ifnames=0 clk_ignore_unused regulator_ignore_unused loglevel=7
```
- `fbcon=rotate:1` — console matches the physical landscape mount (panel is portrait).
- `clk_ignore_unused regulator_ignore_unused` — **REQUIRED for correct sticks**: `regulator_init_complete` cuts unconsumed LDO rails ~30 s after boot; one of them feeds the analog stick front-end → cross-axis injection appears ~40 s in. With the flag: sticks stay perfect for hours.
- USB serial gadget (`ttyGS0`) comes up via a usb-gadget service — primary debug channel.

Always keep backups on p2: `Image.uimg.bak-<tag>`, `extlinux.conf.bak-<tag>`.

---

## 6. Sticks / gamepad — the full setup

### Hardware chain
Sticks → HC4052 4:1 analog mux (GPIOs `amux-en`=15, `amux-a`=36, `amux-b`=37, EN **active-low**) → SC2730 ADC ch2 (behind PMIC on the ADI/SPI bus). Power enable lines `adc-power-ctl1..4` = GPIO 19/21/22/24 (held high). Wipers: center ≈ 0.8–0.95 V, rails ≈ 0.23 V / 1.74 V.

### Driver
`artifacts/rocknix-joypad/rocknix-singleadc-joypad.c` — single-ADC polled joypad (upstream ROCKNIX driver, locally hardened). Slot order (debugfs axis0..3): **0=RY, 1=RX, 2=LY, 3=LX**. evdev mapping: RY→ABS_RZ, RX→ABS_Z, LY→ABS_Y, LX→ABS_X. Build: §3.

### DTS node essentials
```
amux-en-gpios      ACTIVE_LOW, GPIO15
amux-a/b-gpios     GPIO36/37
amux-channel-mapping = <3 2 1 0>
adc-power-ctl1..4  GPIO19/21/22/24
poll-interval      8          (125 Hz; 20-50 also fine)
abs-x/y/rx/ry-tuning = <400>  (see pitfall below — overridden by module params)
abs-*-fuzz = <...>  abs-*-flat = <216> (deadzone counts, scale=2 → ~108 mV)
```

### Module params — FINAL WORKING CONFIG
`/etc/modprobe.d/rocknix-joypad.conf`:
```
options rocknix_singleadc_joypad en_idle=1 settle_us=50 adc_scale=1 \
  read_samples=1 discard_first=0 xtalk=0 recal_disable=1 \
  adc_clip_threshold=99999 flush_scale0=0 \
  inject_k=0 inject_thresh=1400 inject_low=400 \
  inj_f=0,710,820,570,0,0,0,0,690,310,0,140,0,0,0,0 \
  inj_f_lo=0,0,0,0,180,0,0,0,0,0,0,0,0,0,140,0 \
  tuning_p=158,132,117,141 tuning_n=148,134,156,136 \
  deadzone_override=60
```
- `en_idle=1 settle_us=50` — mux idles EN-off between polls; 50 µs settle after each select (rest reads rock-stable).
- `adc_scale=1 read_samples=1 discard_first=0` — vendor-style single conversion per axis.
- `recal_disable=1` — no runtime recalibration (cal fixed at probe).
- `inject_k=0` — coupling matrix OFF (raw pads are clean since kernel ADI fix + regulator flag; params kept for emergencies).
- `tuning_p/tuning_n` — **per-slot, per-direction range compensation** (§6.1).
- `deadzone_override=60` — small center deadzone (counts).
- `xtalk=0 recal_disable=1` — legacy paths off.

### 6.1 Range calibration procedure (reproduce anytime)
The DTS ships `abs-*-tuning = <400>` → driver multiplies values by ×4 (`ADC_DATA_TUNING(x,p)=(x*p)/100`). ×4 saturates at ~25% travel and caused "corner-jump" pins when combined with any correction math. Instead:
1. Set neutral: `tuning_p=100,100,100,100 tuning_n=100,100,100,100` (overrides DTS).
2. Capture full-deflection extremes per direction with `evtest` (or the Controller Tester): note each axis' min/max (e.g. ABS_X −1363/+1312).
3. Per slot (order RY,RX,LY,LX) and direction: `factor = 1800 / |extreme| × 100`, add ~3% margin:
   `slot0(RY): p=158 n=148 | slot1(RX): p=132 n=134 | slot2(LY): p=117 n=156 | slot3(LX): p=141 n=136`
4. Write live via `/sys/module/rocknix_singleadc_joypad/parameters/tuning_{p,n}` and bake into the conf.

### 6.2 Pitfalls learned (do NOT re-learn these)
- **×4 DTS tuning gain** → saturation at 25% travel; combined with any error-correction → values slam ±1800 = pointer corner-jumps.
- **Matrix correction with `/(1000−f)` division** amplifies noise ×1/(1−f) (up to ×3.4) → phantom pins. Plain subtraction only.
- Module reload (`modprobe -r`) kills the evdev device: every running SDL/evtest app must be restarted afterwards.
- `debugfs .../last` fields can tear mid-poll (125 Hz) — don't debug off single snapshots; use `evtest` as ground truth.
- sysfs array params print EMPTY until explicitly set (`.num` counter quirk); code still uses the static defaults.
- Vendor-mirror params (scale1, 1 sample) + kernel ADI fix + regulator flag = clean raw pads; all injection "matrices" were only needed before those two fixes landed.

### 6.3 Verification tools (on rootfs)
- `/usr/bin/padtest` — SDL Controller Tester (GL, 640×480 landscape under sway); `padtest_logger` logs CSV of reported values.
- `/usr/bin/stickmon` — tty1 ANSI stick monitor + CSV.
- `evtest /dev/input/event4` — raw evdev.
- `/sys/kernel/debug/rocknix-singleadc-joypad/last` — per-slot raw/processed/final/reported.
- Tester + logger also exposed as **Ports** entries in the frontend.

---

## 7. Display / UI stack

- Panel reports 480×640 portrait; physical mount is landscape → **sway** runs the session with `output DSI-1 transform 90`. NEVER also set ES-DE's `ScreenRotate` (it persists internally in `/root/ES-DE/settings/es_settings.xml` and compounds with sway → sideways/upside-down; keep it `0`).
- `seatd` enabled; `/etc/systemd/system/rg405v-es.service`: `Environment=SDL_VIDEODRIVER=wayland XDG_SESSION_TYPE=wayland XDG_RUNTIME_DIR=/run/user/0 HOME=/root`, `ExecStartPre=mkdir -p /run/user/0`, `ExecStart=sway`, `Restart=always`. Sway config execs `/usr/bin/rg405v-frontend-loop` (supervisor that respawns after frontend theme changes exit).
- Frontends: **ES-DE** 4.0.0-alpha GLES build (`cmake -B build -DGLES=ON`; needs Khronos GLES1 headers in `/usr/include/GLES` + unbundled FreeImage 3.18 from AUR recipe: patch unbundle + libraw-0.20/0.21, empty PluginG3.cpp/JPEGTransform.cpp, gensrclist.sh, make -f Makefile.gnu) and **zfront** (from Zenith; menus for WiFi/BT/sound/display) — switchable via `/usr/bin/rg405v-frontend` reading `/root/.config/frontend`.
- EGL gotcha: two DRM cards — card0 = sprd-drm display-only (no render), card1 = panfrost (render). Anything opening a GBM surface on card0 dies with `EGL_BAD_MATCH`. Under sway/wayland everything is fine; never use `SDL_VIDEODRIVER=kmsdrm` with this kernel.
- Vulkan: `pacman -S vulkan-panfrost`; panvk needs `PAN_I_WANT_A_BROKEN_VULKAN_DRIVER=1` (Mali-G52 = Bifrost "untested" gate) — bake into `/etc/environment` + service env.
- ROMs at `/root/ROMs/ports/*.sh` + gamelist at `/root/ES-DE/gamelists/ports/gamelist.xml` (ES-DE 4.0 central gamelists dir; ROMDirectory empty = `~/ROMs` lowercase!).

---

## 8. WiFi / sshd

- ALARM kernel lacks `CRYPTO_USER_API_HASH/SKCIPHER` → build `crypto/algif_hash.ko` + `crypto/algif_skcipher.ko` from the same tree (`.git` hidden!), install to `/usr/lib/modules/.../kernel/crypto/`, load via `/etc/modules-load.d/algif.conf`. Without them iwd refuses to start.
- Firmware: `usr/lib/firmware/{wcnmodem.bin,agdsp.bin,pm_sys.bin,gnssmodem.bin,bt_configure_pskey.ini,bt_configure_rf.ini,wifi_board_config*.ini}` + `sprd/` + `/system/etc/firmware -> /usr/lib/firmware` symlink. Missing wcnmodem.bin = WCN power-on retry loop flooding the console.
- `iwd` + `ell` (from **extra** repo); network configs as `/var/lib/iwd/<SSID>.psk`; static IP per network via `[IPv4]` section in the `.psk` + `EnableNetworkConfiguration=true` in `/etc/iwd/main.conf` (Tenda home = 192.168.1.231 static).
- sshd: `PermitRootLogin yes` + `PasswordAuthentication yes` in `/etc/ssh/sshd_config.d/10-rootpw.conf` (ALARM default forbids root password login). Deploy password: root/archr.
- `pacman` needs `--disable-sandbox` (Landlock unsupported on 7.2 config) + mirrorlist pinned to `fl.us.mirror.archlinuxarm.org`, `SigLevel = Never`.
- `hostname` binary absent on ALARM — use `cat /etc/hostname`.

---

## 9. Audio (status: kernel rebuilt, deploy test pending)

- Board: SC2730 codec + SGM4855 speaker amp; machine driver `vbc-rxpx-codec-sc27xx` (sound@0, `sprd-sound-fe-be.dtsi` = 59 FE/BE links; factory Android uses 21).
- Required config (all `=y`): `SND_SOC_SPRD`, `SND_SOC_UNISOC_VBC_V4_SC2730` (vendor 5.4 BSP stack faithfully ported upstream: audio-smsg, audio_mem, agdsp_access, AGCP dmaengine PCM, FE DAIs, VBC v4 DAI, SC2730 codec), **`SND_SOC_SPRD_MCDT`**, **`SPRD_AGDSP`** (audio-DSP comms; several DAI links defer −517 without it → card never registers).
- Symptom before fix: `asoc_sprd_card sound@0: ASoC: get dai name for 'cpu' failed(-517)`, `/proc/asound/` empty. FE DAIs/platform drivers bound but the CARD fails at link 16.
- Kernel #audio2 = MCDT + AGDSP enabled (Image-audio2.uimg). If the card still fails: prune `sprd-sound-fe-be.dtsi` to the factory's 21-link set (§4 reference), or probe-enable remaining deps (AGCP dma driver is present — agcp_dma channels already in DT).

---

## 10. Fan

2-pin fan, no tach. AP GPIO 139 = **global 779** (the `fan_power` fixed regulator gates it; `pwm-fan` probe fails −EBUSY in this config — we drive GPIO+PWM directly).
`/usr/bin/rg405v-fanctl` (systemd `rg405v-fan.service`): unbinds `regulator-fan-power`, exports GPIO 779, drives high/low, PWM `pwmchip0/pwm0` period 40000 (full on = duty 40000), hysteresis ON 55 °C / OFF 47 °C (max of thermal zones), 5 s poll, 30 s min dwell, trap restores regulator on stop. Real-heat verified: ON at 56 °C, OFF at 43 °C.

---

## 11. Debug toolbox (hard-won)

- **USB serial**: `/dev/ttyACM0` (0525:a4a7) — `console5.py` / `serlogin2.py` (login retry ×5, env `CONSOLE_USER`/`CONSOLE_PW`, pw `archr`). Serial login defaults root/root — fresh cards use archr.
- **File transfer over serial**: `xz -9` → `base64 -w 700` → `echo <chunk> >> /tmp/k.b64` per line → `base64 -d` + `xz -d` → md5 verify (~8 KB/s). Over WiFi: `sshpass -p archr scp` (scp prompts without sshpass!).
- **Background over ssh**: plain `nohup ... &` dies with the session → `setsid nohup ... &`.
- **pkill trap**: `pkill -f X` inside an ssh one-liner kills the remote shell itself (pattern matches own cmdline) — split into its own call.
- Captures: `date +` `cat` loop into a file (4–5 Hz), or `evtest` for evdev truth; always snapshot BEFORE asking the user to act; **GET READY → ready → one-line GO protocol** for physical tests (user reads slowly, generous timing, ~10 s lead-in before gesture windows).
- User-facing monitors: stickmon (tty1), Controller Tester (Ports entry).
- GammaOS reference (adb serial 79783730379533): vendor `adc values` sysfs, `amux_debug` (pin-select + read, ÷1.955), tracefs available on 5.4 for kprobes (`echo 1 > tracing_on` first!).

---

## 12. Open issues (2026-12-09)

1. Audio: verify audio2 kernel registers `/proc/asound/cards` (reboot done; check pending).
2. L2/R2 exist on GPIO but ES-DE wizard skipped them — patch `es_input.xml` with explicit button indexes.
3. L3/R3: hardware lacks stick-click switches (no GPIO) — document as absent, not a bug.
4. `archr-launcher` port (Rust) still a placeholder slot in the frontend switcher.
5. Bluetooth bring-up test (bluez installed, firmware .ini present, driver untested).
6. "Wild pointer" seen once in Stick Logger display layer (raw pads proven clean) — cosmetic, low priority.

*All device paths use the clean618 card layout (p2=/boot vfat, p3=/ ext4). Host tooling and full session history: `rg405v-internals/progress-2026-12-04/`.*
