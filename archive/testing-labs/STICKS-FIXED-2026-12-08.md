# STICKS FIXED — fresh-card verification, 2026-12-08

**Status: analog sticks verified CLEAN on the fresh card.** All 8 directions
isolated at the raw ADC level; user confirms games feel correct.

## What is on the fresh card (32GB, clean618)

- Kernel #5 `7.2.9-edge-sprd-ums512` (ADI write-drain fix, commit `7b829ce8f`)
- DTB = deployed `5c98b926...` (ums512-rg405v-touch)
- Module matrix build `d43ad8c3` + crypto algif_hash/skcipher for iwd
- **NEW: `regulator_ignore_unused` on the kernel cmdline** (extlinux.conf,
  backup `extlinux.conf.bak-20261208`) — kernel logs
  `regulator: Not disabling unused regulators` at T+44 s
- `/etc/modprobe.d/rocknix-joypad.conf`:
  `en_idle=1 settle_us=50 adc_scale=1 read_samples=1 discard_first=0 xtalk=0 recal_disable=1 adc_clip_threshold=99999 flush_scale0=0 inject_k=1 inject_thresh=1400`
- On-screen monitor `/usr/bin/stickmon` (service `rg405v-stickmon`, tty1,
  writes `/var/log/stickmon.csv`), guided tester `/usr/bin/sticktest`
  (slot order **CH0=RY, CH1=RX, CH2=LY, CH3=LX**), 3 s countdown + 12 s window
  per round, logs `/var/log/sticktest-*.csv/.log/.summary`
- Wi-Fi CPE-C391 via iwd, ssh root/archr (PermitRootLogin yes)

## Verification data (this boot)

Rest pads `[837, 940, 809, 923]` (RY RX LY LX).

Guided test run `sticktest-20261208-124505` (matrix ON): 7/8 PASS, deltas of
other axes ≤135 mV while the held axis moves 612–801 mV. RIGHT-UP round was
missed by the user — covered instead by two dedicated 5 s holds:

| capture | RY (held) | RX | LY | LX | verdict |
|---|---|---|---|---|---|
| matrix **ON** (`VERIFY-rightup-20261208.csv`) | 1546–1570 | 913 | 802 | 917 | victims flat |
| matrix **OFF** (`RAW-rightup-matrixoff-20261208.csv`) | 1480–1552 | 934–942 | 800–804 | 917–921 | victims flat, raw |

Reported game values during the matrix-ON hold: `evRZ = −1792` (RY full
deflection), evX/evY/evZ = 0. `inject_fires` did not grow during the hold —
nothing to correct.

**The injection is GONE on this boot.** Yesterday on kernel #5 (ArchR card) the
same gesture dragged the three victims to 1200–1360 mV (62–80 % of excess).
Today, with the matrix disabled, they never move.

## What changed vs yesterday's blending boots

1. `regulator_ignore_unused` boot flag (new) — `regulator_init_complete()`
   would otherwise disable rails with no consumer ~30 s after boot. Current
   state: `vddldo0` 2.8 V, `vddldo1` 3.3 V, `vdd18_dcxo` all **enabled**
   (they reference nothing in the DTB, so without the flag they would be cut).
2. Fresh rootfs, no ArchR services.
3. Module = matrix build (behaviour with `inject_k=0` = old module disabled).

High-confidence root cause: the ~30 s regulator cleanup was cutting (or
brown-outing) a rail that feeds the HC4052 / stick divider; mid-conversion the
attenuated (scale-1) path then read a dragged node. Gemini flagged this first
(`vddcamio/vddcama0/vddldo0` missing always-on; `vddldo1` not in plain
`ums512-rg405v.dts` — but the `-touch` DTB we boot pins ldo1 already).

NOT yet proven: which exact rail matters. sysfs cannot disable regulators at
runtime (Permission denied), so the decisive experiment is booting **without**
the flag and repeating one right-up hold (expect the blend to return).

## Open

- [x] Boot-to-boot reproducibility: **CONFIRMED 2026-12-08 12:54** — second boot, flag on,
  matrix off (raw), right-up hold: RY 1554–1568, victims RX 915–968 / LY 800–802 /
  LX 948–950. Clean again (`RAW-rightup-boot2-20261208.csv`). evRZ −1800, evX/evY/evZ ≤27.
- [ ] Optional A/B: remove flag from extlinux.conf, reboot, verify blend returns → confirms root cause; then restore flag.
- [ ] Fan service not yet on this card (GPIO 779 + PWM0 script exists on ArchR card; copy over + real-heat 55/47 °C test).
- [ ] EmulationStation install (user's plan).
- [ ] Update AI-ASSIST-REPORT / RG405V-STICK-DATA with the resolution.

## Artifacts (laptop)

- `rg405v-internals/progress-2026-12-04/logs/VERIFY-rightup-20261208.csv` (matrix on, 10 Hz)
- `rg405v-internals/progress-2026-12-04/logs/RAW-rightup-matrixoff-20261208.csv`
- Device: `/var/log/sticktest-20261208-124505.*`, `/var/log/stickmon.csv`
