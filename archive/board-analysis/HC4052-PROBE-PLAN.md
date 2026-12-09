# HC4052 analog mux — identification + probe plan (2026-12-07)

## Chip identified (from rg405v-Board/rg405v-2.jpg)

**HC4052 4040001 YX022 19E** — SOIC-16, dual 4-channel analog multiplexer
(clone of 74HC4052; marking style matches Unisonic/UTC or similar Chinese HC4052).
Date code 19E = 2019. Crop evidence: `board-analysis/HC4052-closeup.png`,
`board-analysis/HC4052-area.png`.

This IS the AMUX from our DTS (`amux-a`, `amux-b`, `amux-en`, channel truth table
`case0 0/0 … case3 1/1`). The stick wipers come from the keys board (RC_K6_V1.3,
visible in rg405v-3.jpg) through FFC to this chip, then the mux common feeds the
SC2730 ADC ch2 pin. Second chip nearby (SGM4855 = SGMic Class-D audio amp,
speaker path — unrelated to ADC).

## Why this matters

74HC4052 datasheet facts that fit our mystery:

- **Ron at VCC = 3.3 V: ~100–250 Ω** (strongly signal-dependent) — adds to the
  ~10 kΩ pot source impedance the SC2730 S&H must charge through.
- **Charge injection** at switching (±1 pC typ on name-brand; *clones can be
  10–50× worse*) — dumped into the ADC node on EVERY mux change.
  On the scale-1 *internal attenuated path* (high-Z inside the PMIC) a few pC
  on ~10 pF = hundreds of mV, decaying slowly — exactly our contamination
  signature (builds τ≈0.3 s, decays 0.5–2.5 s, only on attenuated scale).
- **E̅ (pin 6) disable state**: ALL channels off, both commons FLOAT.
- **Off-channel leakage** into the common: nA-level at room temp (µA at 85 °C).
- **ESD protection diodes**: if VCC < signal voltage, inputs leak INTO VCC —
  direction-dependent coupling (only high pads leak) — our exact symptom!
  ⇒ therefore: **measure VCC first.**

## 74HC4052 SOIC-16 pinout (pin 1 at the dot)

| Pin | Name | Role | Pin | Name | Role |
|----|------|------|----|------|------|
| 1  | Y0   | B-group ch0 | 16 | VCC  | supply (**probe 1st**) |
| 2  | Y2   | B-group ch2 | 15 | X2   | A-group ch2 |
| 3  | ZY   | **B common** | 14 | X1   | A-group ch1 |
| 4  | Y3   | B-group ch3 | 13 | ZX   | **A common (ADC?)** |
| 5  | Y1   | B-group ch1 | 12 | X0   | A-group ch0 |
| 6  | E̅    | enable (LOW=on) = amux-en | 11 | X3 | A-group ch3 |
| 7  | VEE  | neg rail (GND if single) | 10 | S0 | select = amux-a |
| 8  | GND  | ground | 9  | S1   | select = amux-b |

Kernel truth table: case0 (S0=0,S1=0)→X0/Y0; case1 (1,0)→X1/Y1; case2 (0,1)→X2/Y2;
case3 (1,1)→X3/Y3. Axis order in driver: ch0=RY, ch1=RX, ch2=Y, ch3=X.

## Probe plan (device OPEN, running, DMM/scope)

Prep: boot ArchR as usual (module loaded, contamination reproducible:
hold RIGHT stick UP → other axes read ~1.2 V instead of ~0.9 V).

**P1 — VCC check (2 min, do first):**
- DMM DC: pin 16 → pin 8. Expect **3.3 V**.
- If ≈1.8 V → root cause candidate #1 (ESD-diode leakage + huge Ron);
  re-measure pot max voltage (should be ≤ VCC−0.3 V for a healthy design).

**P2 — commons during contamination (the decisive one):**
- Hold RIGHT stick fully UP (RY, mux case0) ~10 s while sampling.
- DMM/scope DC on **pin 13 (ZX)** and **pin 3 (ZY)**:
  - **~0.89 V steady** → analog path CLEAN; pollution is INSIDE the SC2730
    (internal scale-1 attenuator/S&H) ⇒ kernel-level fix only (supports the
    scale0-flush plan). No hardware touch needed.
  - **rises toward ~1.2 V** → pollution is in the EXTERNAL path (4052 injection/
    leakage/pot network) ⇒ hardware-fixable: e.g. 1–10 nF cap from pin 13 to GND
    (creates real RC, kills injection, low-impedance node for S&H), or slow the
    poll rate.
  - pin 3 rising too, while its channel is low ⇒ same injection node family.

**P3 — commons tied? (power OFF, continuity mode):**
- Pin 3 ↔ pin 13 continuity. If tied: the two groups share one ADC node
  (2+2 pot split or all-4-on-A + B tied) — architecture fact we lack.

**P4 — which pot on which switch (power OFF, continuity, optional but useful):**
- From each of the 4 wiper nets on the keys-FFC to pins 12/14/15/11 (X0..X3)
  and 1/5/2/4 (Y0..Y3). Confirms channel mapping AND whether all 4 pots sit on
  group A (then pin 3/ZY is spare — possibly used for headphone/vol detect).

**P5 — series R between mux common and ADC pin (optional, needs patience):**
- Trace pin 13 → series component → PMIC. DMM across it during the hold:
  voltage on both sides. Tells whether the ADC pin itself is dragged
  (injection downstream of the R) or only the mux side (leakage upstream).

Report back: numbers for P1/P2 (+P3 if easy). Any DMM with DC volts works;
a scope is only needed if DC numbers look borderline. Phone camera photos of
the pin-13 trace area would also help me map the network.

## Artifacts
- `HC4052-closeup.png` — chip marking crop (rg405v-2.jpg file coords box
  375,2125→800,2750)
- `HC4052-area.png` — wider neighborhood (330,1950→900,2800)
- `macromorgan-rg405v-overlay.dts` / `macromorgan-rg405v.dts` — macromorgan's
  gists (UART dump gist 80b24e9a…, device trees gist 26ce27f6…). His overlay is
  a decompiled vendor DTBO (joypad node amux-a=36, amux-b=37, amux-en=15 —
  matches our factory DTB). He is starting RG405V bring-up; no solution code
  there yet, but he's a future ally.
