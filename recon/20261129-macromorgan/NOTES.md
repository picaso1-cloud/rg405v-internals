# macromorgan's RG405V device trees (2026-11-29)

Source: <https://gist.github.com/macromorgan/26ce27f60b32f591aefc976bcb9a6a76>
("RG405V Device Trees", created 2023-09-05, by the ROCKNIX maintainer).

`rg405v.dts` is the **stock Android base DT** (ums512-1h10), `rg405v-overlay.dts`
is the **DTBO overlay this exact unit runs**. Saved verbatim here. This is the
same data we extracted from the device (`recon/20261108/rg405v-running.dts`),
but in clean, decompiled-and-labelled form, so it diffs readably.

## What is gold in it

### 1. GT911 touch — the full vendor config blob

```dts
touchscreen@14 {
        compatible = "goodix,gt9xx";
        reg = <0x14>;                    /* 7-bit 0x14 = 8-bit 0x28 */
        vdd-supply = <&vddldo1>;         /* the fixup maps it to LDO1 */
        vdd-voltage = <0x325aa0>;        /* 3.3 V */
        irq-gpios   = <&ap_gpio 0x90 0>; /* 144, ACTIVE_HIGH */
        reset-gpios = <&ap_gpio 0x91 0>; /* 145, ACTIVE_HIGH */
        touchscreen-size-x = <0x1e0>;    /* 480 */
        touchscreen-size-y = <0x280>;    /* 640 */
        goodix,int-sync     = <1>;       /* <-- reset sequence chooses the address */
        goodix,driver-send-cfg = <1>;    /* <-- the driver SENDS cfg, never reads it */
        goodix,cfg-group0 = [48 80 02 e0 ... f3 01];   /* 186 bytes */
};
```

Two things explain our `Error reading 1 bytes from 0x8140: -5`:

- **`int-sync = 1`**: the vendor reset sequence drives INT during reset, which is
  what makes a GT911 answer on **0x14** instead of 0x5D. Get the sequence wrong
  and every access to 0x14 NACKs — exactly `-EIO`.
- **`driver-send-cfg = 1` + a 186-byte `cfg-group0`**: this panel never uses its
  own NVRAM config; Android writes this table at probe. A driver that instead
  *reads* config from 0x8140 is asking a chip that was never given one.

`0x8140` is the GT911 config-read register. Mainline `goodix.c` reads it. So the
fix is probably not the rail at all: it is (a) the int-sync reset timing and
(b) sending the config table instead of reading it.

### 2. Sticks/buttons — the complete `singleadc-joypad` node

Everything the mainline port needs, in one place:

| property | gpio | note |
|---|---|---|
| `amux-a-gpios` | 0x24 = 36 | ACTIVE_LOW |
| `amux-b-gpios` | 0x25 = 37 | ACTIVE_LOW |
| `amux-en-gpios` | 0x0f = 15 | ACTIVE_LOW |
| `adc-power-ctl1..4` | 19, 21, 22, 24 | ACTIVE_LOW |
| `adc-power-en-gpios` | 0x10 = **16** | ACTIVE_LOW — matches our finding |
| `fan-power-en-gpios` | 0x8b = 139 | ACTIVE_LOW |
| `key-resetn` | 0x7e = 126 | KEY_HOME |
| sw1..sw17 | 26,25,97,86,116,112,88,113,55,87,124,14,1,3,2,20,23 | dpad, ABXY, select/start, back, TL/TR/TL2/TR2, thumbl/r |

Tuning: `button-adc-scale=2`, `deadzone=0xd8`, `fuzz=0x40`, `flat=0x20`,
`abs_*-tuning=0x190`, `poll-interval=4`.

Note `amux-*` and `adc-power-*-gpios` conflicts resolved in the fixups: all of
them point at `&ap_gpio`.

### 3. Wi-Fi/BT — `sprd-marlin3`

```dts
compatible = "unisoc,marlin3lite_sdio";
m2-wakeup-ap-gpios = <&ap_gpio 0x21 1>;   /* 33  */
reset-gpios        = <&ap_gpio 0x5f 1>;   /* 95  */
enable-gpios       = <&ap_gpio 0x8f 1>;   /* 143 */
m2-to-ap-irq-gpios = <&ap_gpio 0x5e 1>;   /* 94  */
avdd12-supply = vddwcn; avdd33-supply = vddwifipa; dcxo18-supply = vddsim2;
sprd,btwf-file-name = ".../by-name/wcnmodem";
```

Useful reference, **but not our current Wi-Fi bug**: the CP2 already boots in
mainline (`btwifi_download_firmware successfully`, `chipid=2355b001`), so
power/reset/enable are evidently fine. Our failure is `CMD_SCAN = 0x0b`
timing out, which points at the board config, not the GPIOs.

### 4. Panel / backlight / other

- backlight: `sprd,sharkl5pro-backlight`, `pwms = <&pwm 2 0x9c40>`, 880 levels
  to a max of `0x370` (880) — useful for the real brightness curve on mainline.
- panel node: `sprd,backlight`, `sprd,surface-width = 480`, `surface-height = 640`,
  `reset-gpio = <&ap_gpio 0x32 0>` (50).
- pinctrl: `gpio_144/145` are `EXTINT0/1` func4; `gpio_16` is `RFFE1_SDA` func4
  (so gpio 16 really is dual-purpose); `SCL3/SDA3` func4 exist but we must not
  add them (see 20-unisoc-mainline-kernel.md).

## Also shared

- **`dag7dev/awesome-anbernic`** — model list, useful for cross-checking variants.
- **GarlicOS v2.0.2** (<https://github.com/GarlicOS/buildroot/releases/tag/v2.0.2>)
  lists **Anbernic RG405V** as supported, with
  `GarlicOS/bootloader_anbernic_rg405`. That is a Buildroot **Linux** userspace
  on the same T618 board, installed by an APK that replaces the bootloader and
  boots an exFAT card with a `boot/init`. Known issues listed are only
  "no HW acceleration" and "audio stutter" — Wi-Fi is not among them.
  It is worth checking their kernel config/DTS as a working reference, and it is
  the same mechanism already analysed in `19-garlicos-bootloader-analysis.md`.
