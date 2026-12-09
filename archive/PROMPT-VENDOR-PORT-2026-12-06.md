# Chatbot prompt — reverse engineering and porting vendor `singleadcjoy.ko`

Copy everything below this line into the chatbot.

---

Act as a Linux kernel and embedded reverse-engineering engineer. Help me port the Anbernic RG405V vendor analog-stick driver (`singleadcjoy.ko`) to a modern mainline kernel, and tell me how to reverse engineer the vendor module safely.

## Device and stack

- Anbernic RG405V, Unisoc T618 / `ums512` (sharkl5pro), SC2730 PMIC, 4 GB RAM, 640×480.
- 4 analog channels come from the PMIC ADC through an external 4:1 analog mux. Two sticks, two axes each.
- Vendor OS: Android 12/GammaOS Next on a vendor **5.4** kernel. Vendor module: `singleadcjoy.ko`, loaded as `singleadcjoy`; it exposes `retrogame_joypad` and a virtual `Xbox Wireless Controller` through `gammapad`.
- Target OS: ArchR/ROCKNIX, mainline **7.2.9-edge-sprd-ums512** (aarch64), with a ported ROCKNIX `rocknix-singleadc-joypad` driver.
- I have the vendor `.ko` **with symbols** but no source. I also have `vmlinux`/`System.map` for the vendor kernel if needed.

## What works

On vendor 5.4, the sticks are clean in every direction:

- Each requested axis reaches about ±1800 ADC counts.
- Non-requested axes stay at 0.
- Right-down reaches full range.
- Vendor registers `adc_lx/ly/rx/ry`, `adc_cal` = `[164, -28, 230, -2]`, ADC scale 2, and all `remapkey_*` = 0.
- Vendor `singleadcjoy` appears to read one selected mux channel, apply calibration and per-axis deadzone/tuning, and report ABS values.

On mainline 7.2 with my port:

- `xtalk=0`: pushing up or left makes **all four axes go strongly negative** (lockstep); pushing down or right is clean.
- `xtalk=1`: a measured 4×4 matrix masks the up/left coupling but distorts the clean down/right directions.
- `settle_us` tested at 20, 3000, 50,000 and 100,000 µs: no fix.
- `read_samples=4` + `discard_first=1` (my new diagnostic parameters): no fix; latest log still shows up/left all-axis negative.
- GPIO trace showed the mux selects once per poll, `amux-en` stays asserted, and the 50 ms run really had ~50 ms between selects; power lines do not toggle.
- Raw `force_ch` capture with 50 ms per channel looked clean, which is why I suspected settling; but normal polling at 50 ms is still dirty.
- DTS: `amux-a` = GPIO36, `amux-b` = GPIO37, `amux-en` = GPIO15 active-low, `adc-power-ctl1..4` = GPIO19/21/22/24, `adc-power-en` = GPIO16; ctl1 is high. `joypad_pins_amux` forces the RF pads to function 4.
- Current driver source: `rocknix-singleadc-joypad.c`; it uses `iio_read_channel_processed()` and per-axis `joypad_adc_read()`.

## Goal

Port the vendor algorithm/driver to mainline 7.2, or extract enough of it to fix my driver. I do **not** want a generic “write a new driver” answer. I want a concrete plan for:

1. Recovering the vendor module’s logic from the `.ko`.
2. Determining whether its source is available under GPL.
3. Mapping the vendor mux/read/calibration/math/report path to mainline APIs.
4. Producing a minimal, testable C port or a precise diff against my driver.
5. Explaining why the vendor is clean and my port is not.

## Questions to answer, in order

1. **Triage the `.ko`.** What can we learn without source? Give exact commands for `modinfo`, `readelf`, `nm`, `objdump`, `strings`, BTF/DWARF, and section layout. How do we tell whether the module has symbols, BTF, or debug info?
2. **GPL/source path.** How do we check the module license and find the corresponding vendor GPL source? What names should we search for (`singleadcjoy.c`, `retrogame_joypad`, `sc27xx_adc`, `sprd_adc`, `amux`, `adc_cal`)? What should we ask Anbernic/Unisoc for?
3. **Static reverse engineering.** Give a Ghidra/rizin/radare2 workflow for an aarch64 kernel module. How do we identify init/exit, platform driver, file operations, IIO calls, GPIO calls, input reporting, and constant tables?
4. **Dynamic oracle.** How do we instrument the **vendor 5.4** kernel to observe the real sequence: `ftrace`, kprobes, `trace_printk`, `/proc/kallsyms`, sysfs, `getevent`, `adc_*`, `amux_debug`, `remapkey_*`? What is safe on a handheld?
5. **API mapping.** List the 5.4→7.2 changes that matter: IIO consumer API, `gpiod_*`, `input-polldev`, platform driver remove signature, `MODULE_IMPORT_NS`, PWM, regulator, `devm_*`, and module versioning/vermagic. Confirm that loading the 5.4 `.ko` on 7.2 is not viable.
6. **Algorithm diff.** From vendor behavior and disassembly, reconstruct the exact sequence: mux select → enable/power → settle → sample count → raw/processed conversion → calibration → deadzone → tuning → clamp → ABS report. What constants and order should I look for?
7. **Why is my port sign-selective?** Rank hypotheses for “negative directions couple all axes, positive directions are clean,” considering mux charge injection, ADC sample-and-hold, previous-channel stale data, read order, common ground, and calibration.
8. **Minimal port.** Give a concrete C skeleton or a diff plan for `rocknix-singleadc-joypad.c`. Prefer reusing the vendor logic over inventing a new model. Include what to remove (`xtalk`, `cal` hacks, etc.).
9. **Test plan.** What tests prove the port matches vendor: all 8 directions, both sticks, raw vs final values, repeatability, no cross-talk, no saturation, suspend/resume? What logs should I capture?
10. **Risks and legal.** What are the GPL/legal and bricking risks, and what should I avoid?

## Useful starting points

- Vendor module directory: `rg405v-kernel/artifacts/vendor-singleadcjoy/`
- My driver: `rg405v-kernel/artifacts/rocknix-joypad/rocknix-singleadc-joypad.c`
- DTS: `rg405v-kernel/linux-mainline-sprd/arch/arm64/boot/dts/sprd/ums512-rg405v-touch.dts`
- Vendor capture notes: `rg405v-internals/GAMMAOS-STICK-CAPTURE-2026-12-05.md`
- Kernel comparison: `rg405v-internals/KERNEL-COMPARE-GAMEPAD-2026-12-04.md`
- Known related work: `x213212/rg40xxv-mainline` (`singleadc-joypad` + docs/porting), `Hi5808/zH-Operation-Systems` (RG405M downstream profile), `macromorgan` vendor DTS gist, `dag7dev/awesome-anbernic`.
- Vendor symbols/driver names: `singleadcjoy`, `retrogame_joypad`, `adc_cal`, `adc_lx/ly/rx/ry`, `amux_debug`, `remapkey_*`.

## Output format

- Start with the **three most likely reasons** the vendor is clean and my port is not, each with evidence and a falsifying test.
- Then give a **step-by-step reverse-engineering plan** with exact commands.
- Then give a **port plan** with API mapping and a C skeleton/diff outline.
- Separate **facts** from **hypotheses**; mark uncertainty.
- Do not recommend loading the 5.4 `.ko` on 7.2.
- Do not propose a userspace translation layer as the primary fix.
