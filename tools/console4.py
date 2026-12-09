#!/usr/bin/env python3
# console4: raw termios via cfmakeraw, CR line endings, prompt-marker waits.
# usage: console4.py <device> <timeout_total>
# Login (root/root) is automatic if a login prompt is seen.
import os, sys, time, termios, base64, re

DEV = sys.argv[1] if len(sys.argv) > 1 else "/dev/ttyACM0"
TOTAL = float(sys.argv[2]) if len(sys.argv) > 2 else 60.0

fd = os.open(DEV, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
a = termios.tcgetattr(fd)
for flag in ("IGNBRK", "BRKINT", "PARMRK", "ISTRIP", "INLCR", "IGNCR", "ICRNL", "IXON"):
    a[0] &= ~getattr(termios, flag)
a[1] &= ~termios.OPOST
for flag in ("ECHO", "ECHONL", "ICANON", "ISIG", "IEXTEN"):
    a[3] &= ~getattr(termios, flag)
a[2] &= ~(termios.CSIZE | termios.PARENB)
a[2] |= termios.CS8
a[6][termios.VMIN] = 0
a[6][termios.VTIME] = 1
a[4] = a[5] = termios.B115200
termios.tcsetattr(fd, termios.TCSANOW, a)

buf = b""
def rd(w=1.0):
    global buf
    end = time.time() + w
    while time.time() < end:
        try:
            c = os.read(fd, 4096)
        except BlockingIOError:
            c = b""
        if c:
            buf += c
            end = time.time() + 0.6
    return buf.decode(errors="replace")

def wr(s):
    for i in range(0, len(s), 16):
        os.write(fd, s[i:i+16].encode())
        time.sleep(0.02)

def wait_for(pat, timeout):
    end = time.time() + timeout
    while time.time() < end:
        t = rd(0.8)
        if re.search(pat, t):
            return True
    return False

started = time.time()
# wake the line, then login if prompted
wr("\r")
rd(1.0)
if not wait_for(r"login:", 12):
    wr("\r")
    if not wait_for(r"login:", 8):
        sys.stderr.write("no login prompt seen; output so far:\n" + rd(1)[-400:])
        sys.exit(2)
wr("root")
wait_for(r"assword:", 10)
wr("root\r")
wait_for(r"[$#] ", 10)
if wait_for(r"[$#] ", 4):
    pass
# run the requested batch through base64 (no metachars), CR-terminated
snippet = sys.argv[3] if len(sys.argv) > 3 else "uname -r; systemctl is-system-running; ip -4 addr show wlan0 | grep inet"
b64 = base64.b64encode(snippet.encode()).decode()
wr("echo " + b64 + " | base64 -d | bash\r")
rd(2.0)
end = time.time() + TOTAL
while time.time() < end:
    rd(1.0)
print(rd(1.0)[-1500:])
