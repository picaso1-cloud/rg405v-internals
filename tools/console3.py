#!/usr/bin/env python3
# RG405V USB-console runner: every batch is base64-wrapped (no shell metachars can wedge bash).
# usage: console3.py /dev/ttyACM0 "arbitrary shell snippet" [read_seconds]
import os, sys, time, termios, base64

DEV = sys.argv[1] if len(sys.argv) > 1 else "/dev/ttyACM0"
snippet = sys.argv[2] if len(sys.argv) > 1 else sys.argv[1]
secs = float(sys.argv[3]) if len(sys.argv) > 3 else 3.0

b64 = base64.b64encode(snippet.encode()).decode()
line = f"echo {b64} | base64 -d | bash"

fd = os.open(DEV, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
attrs = termios.tcgetattr(fd)
attrs[0] = attrs[1] = 0
attrs[2] = attrs[2] & ~(termios.ECHO | termios.ICANON)
attrs[6][termios.VMIN] = 0
attrs[6][termios.VTIME] = 1
attrs[4] = attrs[5] = termios.B115200
termios.tcsetattr(fd, termios.TCSANOW, attrs)
termios.tcflush(fd, termios.TCIOFLUSH)

def paced(data):
    for i in range(0, len(data), 24):
        os.write(fd, data[i:i+24])
        time.sleep(0.03)

paced(b"\n" + line.encode() + b"\n")

end = time.time() + secs
out = b""
while time.time() < end:
    try:
        chunk = os.read(fd, 4096)
    except OSError:
        chunk = b""
    if chunk:
        out += chunk
        end = max(end, time.time() + 1.2)
text = out.decode(errors="replace")
marker = "| bash"
i = text.rfind(marker)
sys.stdout.write(text[i+len(marker):] if i != -1 else text)
