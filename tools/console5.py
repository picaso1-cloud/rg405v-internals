#!/usr/bin/env python3
# console5: persistent-session command runner over the USB serial console.
# usage: console5.py <device> "command" [wait_seconds]
import os, sys, time, termios, re

DEV = sys.argv[1] if len(sys.argv) > 1 else "/dev/ttyACM0"
CMD = sys.argv[2] if len(sys.argv) > 2 else "true"
WAIT = float(sys.argv[3]) if len(sys.argv) > 3 else 8.0
USER = os.environ.get("CONSOLE_USER", "root")
PW = os.environ.get("CONSOLE_PW", "root")

fd = os.open(DEV, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
a = termios.tcgetattr(fd)
for f in ("IGNBRK","BRKINT","PARMRK","ISTRIP","INLCR","IGNCR","ICRNL","IXON"): a[0] &= ~getattr(termios,f)
a[1] &= ~termios.OPOST
for f in ("ECHO","ECHONL","ICANON","ISIG","IEXTEN"): a[3] &= ~getattr(termios,f)
a[2] &= ~(termios.CSIZE|termios.PARENB); a[2] |= termios.CS8
a[6][termios.VMIN]=0; a[6][termios.VTIME]=1
a[4]=a[5]=termios.B115200
termios.tcsetattr(fd, termios.TCSANOW, a)

def rd(w):
    end=time.time()+w; out=b""
    while time.time()<end:
        try: c=os.read(fd,4096)
        except BlockingIOError: c=b""
        if c: out+=c; end=time.time()+0.7
    return out.decode(errors="replace")
def wr(s):
    time.sleep(0.3)
    for i in range(0,len(s),8):
        try:
            os.write(fd, s[i:i+8].encode())
        except BlockingIOError:
            time.sleep(0.3)
            os.write(fd, s[i:i+8].encode())
        time.sleep(0.03)
def wait(pat,t):
    end=time.time()+t; acc=""
    while time.time()<end:
        acc+=rd(0.7)
        if re.search(pat,acc[-400:]): return True
    return False

# if at a login prompt, log in
wr("\r"); rd(1.5)
if wait(r"login: ", 10):
    wr(USER)
    time.sleep(1.5)
    rd(0.3)
    wr("\n")
    wait(r"assword: ", 10)
    wr(PW)
    time.sleep(0.6)
    rd(0.2)
    wr("\n")
    wait(r"[$#] ", 12)

MARK = "CMDEND_" + os.urandom(2).hex()
wr(CMD + " ; echo " + MARK + "\r")
end = time.time() + WAIT
acc = ""
while time.time() < end:
    acc += rd(1.0)
    if MARK in acc: break
clean = re.sub(r"\]3008;[^\x1b]*\x1b\\\\?", "", acc)
clean = re.sub(r"\^\[\[[0-9;?!>]*[a-zA-Z]", "", clean)
clean = re.sub(r"\^\[\][^\x1b]*\x1b\\\\?", "", clean)
clean = re.sub(r"\^[A-Z]", "", clean)
print(clean.replace("\r",""))
