# ADI write race — root cause candidate — 2026-12-07 evening

Status: **strongest lead of the whole investigation**. Decisive vendor measurement done.
Next session: apply patch, rebuild Image, boot, hold-test. Everything below is the recipe.

## 1. What we proved today

### 1.1 Vendor kernel reads are CLEAN during holds (decisive)
- GammaOS, kprobe `p:rd_g sc27xx_adc_read+0x278 val=+0(%x19):s32 ch=%x23:s32`
  (+0x278 = just AFTER the `str w8,[x19]` raw-count store at file offset 0x1230 of their sc27xx_adc.ko).
- Ring buffer default overflows (cpu7 `overrun: 29000`) — every earlier GammaOS trace
  analysis (gfree/gcal/gdual "blend" claims) was evicted garbage. Lesson (again):
  **snapshot the trace every ~2 s into a file** and **filter `ch=2`** (joypad) — thermal/FGU
  interleave heavily (ch 0/1/14).
- Valid capture (gsnap method): during a 12 s right-stick-up hold the moving axis tracked its
  true rising value (1856→1892→1938→1996→2068→2150→2240→2330→2422 counts) while the other
  three slots stayed **dead stable at rest (±2 counts)**.
  ⇒ **GammaOS is clean at the raw kernel level. Our 7.2 blends at the raw level. Same register
  sequences. The difference is NOT userspace.** (User's Android-app theory disproved —
  gammapad/event7/sysfs `adc_*` files only expose cached kernel values; sysfs reads do NOT
  trigger conversions.)
- Real vendor poll rate = ~104 conversions/s (26 polls/s × 4 axes). Earlier 4.6–7.6/s rate
  numbers were eviction artifacts.

### 1.2 Our stack's rest reads are now perfect (en_idle)
- Module param `en_idle` (disconnect HC4052 between reads) + settle 50 µs–5 ms:
  rest = four distinct stable pads `[940(RY), 897(X), 938(Y), 794(RX)]` mV — first time ever
  with single samples. But **holds still blend** (~1300 = weighted average of all pads) ⇒
  held wiper charges a reservoir (bulk cap on ADC pin, τ seconds) while its conversion runs;
  en_idle can't prevent that.

### 1.3 The transport: PMIC rides the ADI bus
- PMIC node: our DTS `adi_bus: spi@100000` compatible `"sprd,ums512-adi"` (ums512.dtsi:2025);
  factory DTB: `/soc/aon/spi@32100000` compatible `"sprd,sharkl5pro-adi"` (macromorgan dts:1032).
  Both bind `drivers/spi/spi-sprd-adi.c` — NOT spi-sprd.c (CTL5 lead dead, again).
- spi-max-frequency 26 MHz both. Clocks identical. spi-sprd.c 657-line diff irrelevant.
- Config: `CONFIG_SPI_SPRD_ADI=y` → **builtin → fix requires Image rebuild** (~40 min).
  mkimage exists on laptop (`/usr/bin/mkimage`).

## 2. The root-cause candidate: 7.2 dropped the ADI write-completion sync

- 5.4 (reference tree, qogirn6pro variant): `sprd_adi_write_wait()` polls
  `REG_ADI_ARM_FIFO_STS` (base+0x30) bit31 (`BIT_ARM_WR_FREQ`) until the ARM write FIFO is
  idle (2000 tries) — called from `sprd_adi_write` **after** the data write, before returning.
  Comment: "we should wait success flag when write for adi r5px".
- 7.2: `struct sprd_adi_data = {slave_offset, slave_addr_size, read_check, restart}` — the
  `write_wait` member is GONE. `sprd_adi_write()` (drivers/spi/spi-sprd-adi.c ~263):
  hwspin → check_addr → drain_fifo → wait-not-full → `writel_relaxed(val, slave_vbase+reg)`
  → unlock. **Write returns with the transaction still in flight.**
- Real GammaOS kernel (Lzq_work RG405V tree, not the rg-rotate reference!): kallsyms shows
  `spi_sprd_adi` as a MODULE with the transfer_one architecture (same generation as 7.2)
  **and a live `sprd_adi_write_wait` symbol** — their kernel still has the sync path.
- Why this explains every single observation:
  - static `force_ch` clean at any scale (config never changes → stale config is correct)
  - blend only when mux cycles (CH_CFG rewrite races the CHN_RUN "start conversion" write;
    conversion runs with previous/torn channel+scale = previous mux state)
  - flush scale-flip experiments made it WORSE (2 config flips per axis = maximal race exposure)
  - insensitive to settle time, poll rate, scale choice, ctl levels, en_idle
  - vendor clean (writes sync'd), ours blended
  - occasional min-323 outliers (INT_CLR racing CHN_RUN)
- Caveat: could not kprobe-verify `write_wait` fires per write on GammaOS — tracefs got
  locked mid-session (Permission denied on tracefs writes as root, SELinux permissive;
  traced_probes respawned; likely Android perfetto tracefs lockdown). Verify next session
  if desired, but the patch is cheap enough to just try.

## 3. THE PATCH (next session, ~30 min + build)

In `rg405v-kernel/linux-mainline-sprd/drivers/spi/spi-sprd-adi.c`:
```c
/* after the REG defines block (0x28 RD_CMD, 0x2c RD_DATA, 0x34 STS): */
#define REG_ADI_ARM_FIFO_STS   0x30
#define BIT_ARM_WR_FREQ        BIT(31)
#define ADI_WRITE_TIMEOUT      2000
```
In `sprd_adi_write()`, after the `writel_relaxed(val, ...)` do-loop, before `out:`:
```c
	/* wait for the ADI ARM write FIFO to drain so the write reaches the
	 * PMIC before any dependent read/conversion is issued (restores the
	 * vendor 5.4 sprd_adi_write_wait behaviour, lost upstream). */
	{
		int wt = ADI_WRITE_TIMEOUT;
		u32 v;
		do {
			v = readl_relaxed(sadi->base + REG_ADI_ARM_FIFO_STS);
			if (!(v & BIT_ARM_WR_FREQ))
				break;
			cpu_relax();
		} while (--wt);
		if (wt == 0)
			ret = -EBUSY;
	}
```
Build:
```
cd rg405v-kernel/linux-mainline-sprd
make ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu- -j8 Image   # + dtbs if needed
# package as uImage like the current p2 /Image.uimg (mkimage exists on laptop)
```
Deploy: keep current p2 `/Image.uimg` as `.bak-prerace-<ts>`, write new one (or add an
extlinux label and switch `default`), reboot ArchR card, run the module hold test with
`en_idle=1 adc_scale=1 read_samples=1 discard_first=0 settle_us=50 xtalk=0 recal_disable=1`.
Success = holds read true independent values (X stays ~890 while RY reads ~1227 mV).

## 4. Device / artifact state at stop

- **Device boots GammaOS from eMMC** (ArchR SD card OUT — user has it). adb serial
  `79783730379533`, `su` works. GammaOS tracefs currently locked (see caveat) — probes
  `p:w sprd_adi_write` / `p:ww sprd_adi_write_wait` were defined but not yet run; kprobe_events
  write blocked by the lockdown. Reboot fixes it.
- Laptop: `/tmp/gsnap.txt` (valid vendor capture), `/tmp/adc_rep2.txt` (reported axis values),
  `/tmp/gfree.txt`, `/tmp/gdual.txt` (invalid/evicted), `/tmp/ghold*.txt` (invalid).
- ArchR card state (when reinserted): DTB `5c98b926…`, module `beca4b81…` (en_idle+rr params,
  sha256 beca4b81d64b4ef55fdf5ee5aa72855ee9eeadd53916043dd44a9e312538d44b), conf currently
  `settle_us=20 xtalk=0 recal_disable=1 adc_scale=1 read_samples=1 discard_first=0
  adc_clip_threshold=99999 flush_scale0=1`; backup `.ko.bak-preenidle-HHMM` on card p3.
- Spare CLEAN_ROOT SD build (p1+p2 done, rootfs pending) still on laptop reader list.

## 5. Open objectives
1. Patch + Image rebuild + boot + hold test (the recipe above).
2. If fixed: tune minimum safe config, final module params, Stick Logger full verify.
3. If NOT fixed: kprobe GammaOS `sprd_adi_write_wait` firing count per write (after tracefs
   unlock) and disassemble their spi_sprd_adi.ko (module file location still unknown —
   `find / -name "*adi*.ko"` deeper; or pull via /sys/module/spi_sprd_adi/sections).
4. Fan 55/47 °C real-heat verification (carried).
5. Docs: update AI-ASSIST-REPORT / RG405V-STICK-DATA with the ADI-race finding once confirmed.
