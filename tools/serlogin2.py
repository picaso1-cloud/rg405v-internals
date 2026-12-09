#!/usr/bin/env python3
"""Robust USB-serial (ttyACM gadget) login + command runner for the RG405V fresh card.

Usage:
    python3 serlogin2.py [--port /dev/ttyACM0] [--wait SECONDS] "cmd1" "cmd2" ...

Login creds come from env CONSOLE_USER (default root) / CONSOLE_PW (default archr).
Retries login up to 5 times because getty races right after boot are common.
Prints each command output up to a CMDEND marker; strips ANSI/CR noise.
"""
import os
import re
import sys
import termios
import time

DEV = '/dev/ttyACM0'
USER = os.environ.get('CONSOLE_USER', 'root')
PW = os.environ.get('CONSOLE_PW', 'archr')
MARK = 'CMDEND_z9q7'

args = sys.argv[1:]
wait = 6.0
port = DEV
cmds = []
idx = 0
while idx < len(args):
    if args[idx] == '--wait':
        wait = float(args[idx + 1])
        idx += 2
    elif args[idx] == '--port':
        port = args[idx + 1]
        idx += 2
    else:
        cmds.append(args[idx])
        idx += 1

fd = os.open(port, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
attrs = termios.tcgetattr(fd)
attrs[0] = 0
attrs[1] = 6
attrs[2] = 0xcbd
attrs[3] = 0x18b0
attrs[4] = termios.B115200
attrs[5] = termios.B115200
termios.tcsetattr(fd, termios.TCSANOW, attrs)

buf = b''


def drain(t=1.0):
    global buf
    end = time.time() + t
    while time.time() < end:
        try:
            data = os.read(fd, 4096)
            if data:
                buf += data
                end = time.time() + 0.3
        except (BlockingIOError, OSError):
            time.sleep(0.05)
    return buf[-800:].decode(errors='replace')


def send(text):
    for ch in text:
        os.write(fd, ch.encode())
        time.sleep(0.015)


def clean(raw):
    raw = re.sub(r'\x1b\][^\x07\x1b]*(\x07|\x1b\\)', '', raw)
    raw = re.sub(r'\x1b\[[0-9;?]*[a-zA-Z]', '', raw)
    raw = re.sub(r'\x1b[()][0-9A-B]', '', raw)
    raw = raw.replace('\r', '')
    return raw


logged = False
drain(0.5)
buf = b''
send('\n')
time.sleep(1.2)
for _attempt in range(5):
    last = drain(1.5)
    if 'login:' in last:
        send(USER + '\n')
        time.sleep(0.9)
        last = drain(2)
    if 'assword' in last:
        send(PW + '\n')
        time.sleep(1.3)
        last = drain(2)
    if re.search(r'[#$] $', last) or '~]#' in last:
        logged = True
        break
    send('\n')
    time.sleep(1.0)

if not logged:
    print('LOGIN_FAILED')
    sys.exit(1)

for c in cmds:
    buf = b''
    # Quote-split the marker so the local echo of the command line never
    # contains the literal marker (which would end the wait instantly).
    send(c + ' ; echo CMDEND"_z9q7"\n')
    end = time.time() + wait
    while time.time() < end:
        drain(0.5)
        if MARK in buf.decode(errors='replace'):
            break
    out = clean(buf.decode(errors='replace'))
    if MARK in out:
        out = out.split(MARK)[0]
    lines = [ln for ln in out.split('\n') if ln.strip() and not ln.strip().startswith('echo ')]
    print('\n'.join(lines[-60:]))
    print('---')
