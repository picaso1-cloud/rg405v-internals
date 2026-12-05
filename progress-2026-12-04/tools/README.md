# ArchR Tools entries on the card

Installed on 2026-12-05:

```
/storage/.config/modules/Controller Tester.sh
/storage/.config/modules/Stick Logger.sh
/storage/.config/modules/gamelist.xml
  (backups: gamelist.xml.bak-20261205, gamelist.xml.bak-20261205b)
```

The Tools system is defined in `/usr/share/archr/systems.cfg`:

```
<name>tools</name>
<path>/storage/.config/modules</path>
<extension>.sh</extension>
<command>/usr/bin/foot %ROM%</command>
<platform>tools</platform>
```

Both entries follow the same pattern as `commander.sh` (File Manager) and
`Start M8C.sh`:

```sh
. /etc/profile
set_kill set "rg405v-padtest"     # or rg405v-padlog
export SDL_VIDEODRIVER=wayland
export SDL_GAMECONTROLLERCONFIG_FILE=/storage/.config/SDL-GameControllerDB/gamecontrollerdb.txt
sway_fullscreen "rg405v-padtest" pgrep &   # or rg405v-padlog
exec /usr/bin/rg405v-padtest              # or /usr/bin/rg405v-padlog
```

The Tools gamelist entries are named **Controller Tester** and
**Stick Logger**, genre Tool, both using the existing
`./images/calibrate-gamepad.svg` icon. They appear under **Tools** in the
launcher (same category as File Manager / M8C).

## Controller Tester

Visual tester: every button, both sticks, all axes, hat, MISSING list.
Hold START+SELECT ~2 s to exit. Unchanged from 2026-12-04.

## Stick Logger (new, 2026-12-05)

Clone of the tester, separate binary `/usr/bin/rg405v-padlog`, so the original
tester is never broken. The Tools entry launches it in normal tester view;
then:

1. **Hold Y for 5 s** — logger mode starts (progress bar).
2. **Center both sticks** for a 1.5 s baseline.
3. The app asks for 8 directions in turn:
   `LEFT_UP`, `LEFT_DOWN`, `LEFT_LEFT`, `LEFT_RIGHT`,
   `RIGHT_UP`, `RIGHT_DOWN`, `RIGHT_LEFT`, `RIGHT_RIGHT`.
4. Hold the requested direction once it is detected; it logs **3 s** at
   ~50 Hz, then advances to the next direction.
5. If a direction never registers:
   - **A** = mark it failed and skip immediately (also works during the wait);
   - **B** = abort the whole logger;
   - **Y hold 5 s** = stop the logger at any time.
6. At the end the screen shows the CSV + summary paths; **A** returns to the
   tester.

Logs (writable, pull over SSH/SFTP):

```
/storage/roms/ports/controller-logs/sticklog-YYYYMMDD-HHMMSS.csv
/storage/roms/ports/controller-logs/sticklog-YYYYMMDD-HHMMSS-summary.txt
```

CSV format:

```
time_ms,phase,gesture,sample,a0,a1,a2,a3,hat,btn_mask
```

- `a0/a1` = left X/Y, `a2/a3` = right X/Y (raw SDL joystick values,
  -32768..32767).
- `phase` = `baseline` or `capture`; `gesture` = `CENTER` / `LEFT_UP` / ...
- `btn_mask` = 64-bit hex bitmask of raw button indices.
- `#` comment lines carry the device name, axis/button/hat counts and gestures.

The summary prints, per gesture, min/max/mean/range for **all four axes** and
the **cross-talk** of every other axis as a percentage of the requested axis
range, plus failed/released-early flags. This is the data to compare with the
rooted-Android vendor capture.

Build (source `rg405v-kernel/artifacts/padtest/padtest_logger.c`):

```sh
cd rg405v-kernel/artifacts/padtest
./build-logger.sh        # CROSS/SYSROOT overridable
```

Note: the launcher logs `Cover ...svg: extension not recognized` for all tool
SVGs (File Manager/M8C too); it is cosmetic and does not block launching.


## Persistence (2026-12-05)

The launcher recreates `/storage/.config/modules` from the system template
`/usr/config/modules` at boot. Installing only in `/storage` is therefore
lost on reboot. Install the `.sh` files and `gamelist.xml` in **both**:

```
/usr/config/modules/Controller Tester.sh
/usr/config/modules/Stick Logger.sh
/usr/config/modules/gamelist.xml
/storage/.config/modules/Controller Tester.sh
/storage/.config/modules/Stick Logger.sh
/storage/.config/modules/gamelist.xml
```

This was tested with a reboot: both entries survived and the launcher loaded
`calibrate-gamepad.svg`.
