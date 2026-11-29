#!/usr/bin/env python3
"""Generate a rocknix,generic-dsi `panel_description` from the stock Unisoc DT.

The RG405V vendor DT carries the panel init as `sprd,initial-command`: a byte
blob of `struct dsi_cmd_desc` records (4-byte header: dtype, delay, wc_h, wc_l).

    usage: gen-panel-desc.py [dts]

Reads `sprd,initial-command`, prints the panel_description lines. The G/M
values (lanes, rates, timings) are the RG405V panel's, read from the same
`lcds` node; adjust here if the panel changes.
"""
import re
import sys

DTS = sys.argv[1] if len(sys.argv) > 1 else "recon/20261108/rg405v-running.dts"

# RG405V panel: 480x640, 2 lanes, rgb888, 25.6 MHz pixel clock.
#   vendor sprd,phy-bit-clock = 0x59d80 (368000) -> 368 MHz lane rate
#   vendor sprd,phy-escape-clock = 0x4e20 (20000) -> 20 MHz
#   timings from /lcds/.../display-timings/timing0
#
# 2 lanes carry 480*640*24bpp*60Hz ~= 614 Mbit/s -> 307 Mbit/s per lane, and
# Unisoc programs the lane PLL ~20% above that: 368 MHz. Matches the vendor.
GLOBALS = ("G lanes=2 format=rgb888 size=109,62 flags=3 "
           "hs_rate=368000000 lp_rate=20000000 delays=5,50,120,100,50")
MODE = ("M clock=25600 horizontal=480,60,42,60 vertical=640,10,4,10 default=1")

# The driver sends sleep-out (0x11) and display-on (0x29) itself.
HANDLED_BY_DRIVER = {0x11, 0x29}


def main():
    src = open(DTS).read()
    m = re.search(r"sprd,initial-command\s*=\s*<([^>]*)>", src, re.S)
    if not m:
        sys.exit("no sprd,initial-command in %s" % DTS)

    cells = re.findall(r"0x[0-9a-fA-F]+", m.group(1))
    blob = b"".join(int(c, 16).to_bytes(4, "big") for c in cells)

    lines = ['"%s"' % GLOBALS, '"%s"' % MODE]
    off = 0
    while off + 4 <= len(blob):
        dtype = blob[off]
        length = (blob[off + 2] << 8) | blob[off + 3]
        payload = blob[off + 4:off + 4 + length]
        if len(payload) != length:
            sys.exit("truncated command at offset %d" % off)
        off += 4 + length
        if not payload:
            sys.exit("empty payload at offset %d" % off)

        cmd, data = payload[0], payload[1:]
        if cmd in HANDLED_BY_DRIVER:
            continue
        if cmd == 0x11 and not data:
            continue
        if data:
            lines.append('"I dcs=%02x data=%s"' % (cmd, data.hex()))
        else:
            # No-parameter DCS write: the driver's helper wants a data buffer,
            # so send the raw 0x05/0x13 sequence form instead.
            lines.append('"I seq=%02x"' % cmd)

    print(",\n".join('\t\t\t' + l for l in lines))


if __name__ == "__main__":
    main()
