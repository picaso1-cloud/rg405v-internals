#!/usr/bin/env python3
# Serial bulk transfer: stream a base64 file to the device via dd, verify by size.
# usage: xfer.py <device> <b64file>
import os, sys, time, termios

DEV, B64 = sys.argv[1], sys.argv[2]
data = open(B64, "rb").read()
total = len(data)

fd = os.open(DEV, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
a = termios.tcgetattr(fd)
for f in ("IGNBRK","BRKINT","PARMRK","ISTRIP","INLCR","IGNCR","ICRNL","IXON"): a[0] &= ~getattr(termios,f)
a[1] &= ~termios.OPOST
for f in ("ECHO","ECHONL","ICANON","ISIG","IEXTEN"): a[3] &= ~getattr(termios,f)
a[2] &= ~(termios.CSIZE|termios.PARENB); a[2] |= termios.CS8
a[6][termios.VMIN]=0; a[6][termios.VTIME]=1
a[4]=a[5]=termios.B115200
termios.tcsetattr(fd, termios.TCSANOW, a)

def wr(s, chunk=512, pause=0.005):
    for i in range(0, len(s), chunk):
        while True:
            try:
                os.write(fd, s[i:i+chunk].encode()); break
            except BlockingIOError:
                time.sleep(0.05)
        time.sleep(pause)

def rd(w=1.0):
    end=time.time()+w; out=b""
    while time.time()<end:
        try: c=os.read(fd,4096)
        except BlockingIOError: c=b""
        if c: out+=c; end=time.time()+0.5
    return out.decode(errors="replace")

# 1. kill echo, start receiver: exact byte count so dd terminates
wr("\rstty -echo\r"); rd(1)
blocks = (total + 4095) // 4096
wr(f"dd of=/tmp/wifi.b64 bs=4096 count={blocks} 2>/dev/null && echo XFER_RECV_DONE\r")
time.sleep(2); rd(1)

# 2. stream the base64 (it is 100-col lines, ~9k lines)
t0 = time.time()
sent = 0
for i in range(0, total, 6000):
    n = 0
    while n < 6000 and i+n < total:
        try:
            n += os.write(fd, data[i+n:i+n+6000-n])
        except BlockingIOError:
            time.sleep(0.05)
    sent = min(total, i+6000)
    time.sleep(0.15)
print(f"streamed {sent}/{total} in {time.time()-t0:.0f}s", flush=True)

# 3. wait for the receiver EOF (dd exits after exactly `blocks` 4K reads)
end = time.time() + 120
while time.time() < end:
    out = rd(3)
    if "XFER_RECV_DONE" in out:
        print("receiver done"); break
else:
    print("TIMEOUT waiting for dd", rd(1)[-100:]); sys.exit(1)

# 4. decode + install + load
wr("base64 -d /tmp/wifi.b64 > /tmp/wifi.tgz; sha256sum /tmp/wifi.tgz | cut -c1-16; ls -l /tmp/wifi.tgz | awk '{print $5}'\r")
rd(3)
out = rd(8)
print(out[-200:])
