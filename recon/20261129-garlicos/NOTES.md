# GarlicOS 2.x for RG405V — what it actually is, and what it gives us

Upstream: <https://github.com/GarlicOS/buildroot> (v2.0.2, 2026-05-04, lists
**Anbernic RG405V** as supported) and
<https://github.com/GarlicOS/bootloader_anbernic_rg405>.

## It is NOT a mainline Linux port

Three repos, no kernel source:

| repo | contains |
|---|---|
| `GarlicOS/buildroot` | the **rootfs** (Buildroot): RetroArch, GarlicUI, and a few board tools |
| `GarlicOS/bootloader_anbernic_rg405` | a **prebuilt stock `vendor_boot.img`** (`base/vendor_boot.img`), DHTB keys, `dhtbsign.py`, plus `patches/` |
| `GarlicOS/init_template` | the `boot/init` script for the exFAT card |

The bootloader is the **stock Unisoc 5.4 Android kernel**, re-signed and patched
to boot a Buildroot rootfs — the same mechanism already analysed in
`19-garlicos-bootloader-analysis.md`. That is why the release notes say
"no HW-acceleration (yet)" and "audio stutter": it is the 2019-era vendor
kernel, and GPU acceleration means Android's Mali stack, which is not there.

So GarlicOS cannot be lifted as a mainline kernel. But its `patches/` folder is a
**complete vendor data dump for this exact board**, in git, which is worth more
than the OS.

## The inventory (`patches/`)

- `patches/lib/modules/` — the whole vendor 5.4 module set, including:
  `sc2355_sdio_wlan.ko`, `gt9xx_ts.ko`, `singleadcjoy.ko`,
  `snd-soc-sprd-{card,codec-sc2730,vbc-fe,vbc-v4}.ko`, `agdsp_access.ko`,
  `mali_gondul.ko`, `pwm-sprd.ko`, `leds-sc27xx-bltc.ko`, …
- `patches/firmware/` — `audio_structure`, `cvs`, `dsp_vbc`, `wcnmodem.bin`,
  `wifi_board_config{,_aa,.xpe}.ini`, `regulatory.db` (+`.p7s`), `gnssmodem.bin`, …
- `patches/first_stage_ramdisk/fstab.*`

Copied the ones that matter to
`rg405v-kernel/artifacts/vendor-garlicos/`:
`audio_structure`, `cvs`, `dsp_vbc`, `regulatory.db`,
`sc2355_sdio_wlan.ko`, `gt9xx_ts.ko`, `singleadcjoy.ko`.

## 1. The vendor Wi-Fi driver confirms our INI theory

`strings sc2355_sdio_wlan.ko`:

```
CMD_DOWNLOAD_INI
sprd-wlan: download the first section of ini fail,return
sprd-wlan: download the third section of ini fail,return
sprd-wlan: download the 4th section of ini fail,return
sprd-wlan: load ini data failed, return
LOAD_INI_DATA_FAILED
SPRD_CMD_STATUS_INI_INDEX_ERROR
wifi_board_config.ini
wifi_board_config_aa.ini
wifi_board_config.xpe.ini
```

Four sections, `CMD_DOWNLOAD_INI`, and a status code for a bad section index —
i.e. the mainline `hw_param.c` (SEC1, SEC2, SEC3=rf, SEC4=wifi_param) is the same
protocol the vendor driver speaks. If the CP2 needs calibration before it will
answer `CMD_SCAN`, supplying the INI is the right fix, which is what
`Image-rg405v-root5` does.

The vendor driver also ships a **second INI** for other antenna builds; the
selection is build-time, not a runtime property, so the plain
`wifi_board_config.ini` is the right first choice for this unit.

## 2. Audio: the missing mixer state, in full

`package/audio/src/spreadtrum.c` (copied here) is the board's audio bring-up,
and it is version-independent because it drives the ALSA controls our mainline
kernel already exposes. Two steps:

**(a) AGDSP init** — open `/dev/audio_pipe_voice`, send
`struct dsp_smsg { command = 0x33, channel = 2 }`, wait for the echo. Until that
completes, ALSA/MMAP is not functional.

**(b) The mixer sequence** (order matters):

```
agdsp_access_en = 1
VBC_IIS_TX0_WD_SEL = WD_24BIT
VBC_IIS_TX1_WD_SEL = WD_24BIT
VBC_MUX_DAC0_IIS_PORT_SEL = VBC_IIS_PORT_IIS0
VBC_MUX_DAC1_IIS_PORT_SEL = VBC_IIS_PORT_IIS0
VBC_MUX_IIS0_PORT_DO_SEL = IIS_DO_VAL_DAC0
VBC_MUX_IIS2_PORT_DO_SEL = IIS_DO_VAL_DAC2
VBC_MUX_IIS3_PORT_DO_SEL = IIS_DO_VAL_DAC2
ag_iis0_ext_sel = enable
S_NORMAL_AP01_P_CODEC SWITCH = 1
S_NORMAL_AP23_P_CODEC SWITCH = 1
S_FAST_P_CODEC SWITCH = 1
S_OFFLOAD_CODEC SWITCH = 1
S_VOICE_P_CODEC SWITCH = 1
S_VOIP_P_CODEC SWITCH = 1
S_FM_CODEC SWITCH = 1
S_LOOP_P_CODEC SWITCH = 1
S_FM_DSP_CODEC SWITCH = 1
S_VOICE_PCM_P SWITCH = 1
HP mix mode = 0
DAC LRCLK Select = invert
HPL EAR Sel = HPL
HPL Mixer DACLHPL Switch = 1
HPR Mixer DACRHPL Switch = 1
HPR Pin Switch = 1
Speaker Function = 1
Speaker1 Function = 1
VBC DAC0 DSP MDG Set = <array>
VBC DAC1 DSP MDG Set = <array>
VBC DAC0 AUD MDG Set = <array>
VBC DAC0 DG Set = <array>
VBC FM_MUTE_SMOOTHDG STEP = 1
Inter PA Config = 303
HPL Gain HPL Playback Volume = 6
HPR Gain HPR Playback Volume = 6
HeadPhone Function = 1
```

Headset handling is one more control: `Speaker Mute = <headphones_plugged_in>`,
with the jack state read from `/sys/kernel/headset/state`.

This supersedes "audio needs the mixer state (`DSP VBC Profile Select =
961216512`)" in the handoff — it is a real, ordered, complete list, and
`Inter PA Config = 303` is the speaker-amp setting that was missing.

## 3. Touch: the vendor driver module

`gt9xx_ts.ko` is the driver behind the `goodix,cfg-group0` blob in the
macromorgan overlay (see `../20261129-macromorgan/NOTES.md`). Two parameters
matter for our `-EIO` at 0x8140: `int-sync` (chooses the GT911 address, 0x14)
and `driver-send-cfg` (write the 186-byte table instead of reading it).

## 4. Gamepad

`package/gamepad/src/rg405.c` maps the kernel's input device to a uinput
gamepad, with per-axis min/max for the two sticks and the dpad. It is a
consumers-only view — the ADC node and `singleadcjoy.ko` parameters are what we
need for the kernel side, and those are in the macromorgan overlay.

## Licence

The Buildroot package sources are GPL-2.0/MIT per their headers. These copies
are kept as **third-party reference**, not as code to link against.
