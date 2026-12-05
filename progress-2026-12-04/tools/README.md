# ArchR Tools entries on the card

Installed on 2026-12-05:

```
/storage/.config/modules/Controller Tester.sh
/storage/.config/modules/gamelist.xml          (backup: gamelist.xml.bak-20261205)
```

The Tools system is defined in `/usr/share/archr/systems.cfg`:

```
<name>tools</name>
<path>/storage/.config/modules</path>
<extension>.sh</extension>
<command>/usr/bin/foot %ROM%</command>
<platform>tools</platform>
```

`Controller Tester.sh` follows the same pattern as `commander.sh` (File Manager)
and `Start M8C.sh`:

```sh
. /etc/profile
set_kill set "rg405v-padtest"
export SDL_VIDEODRIVER=wayland
export SDL_GAMECONTROLLERCONFIG_FILE=/storage/.config/SDL-GameControllerDB/gamecontrollerdb.txt
sway_fullscreen "rg405v-padtest" pgrep &
exec /usr/bin/rg405v-padtest
```

The Tools gamelist entry is named **Controller Tester**, genre Tool, using the
existing `./images/calibrate-gamepad.svg` icon. It appears under **Tools** in
the launcher (same category as File Manager / M8C) and launches the SDL2
tester directly; hold START+SELECT ~2 s to exit.

Note: the launcher logs `Cover ...svg: extension not recognized` for all tool
SVGs (File Manager/M8C too); it is cosmetic and does not block launching.
