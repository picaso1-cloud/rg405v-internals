#!/bin/bash
# ArchR Tools entry: RG405V guided stick logger (clone of Controller Tester).
# In the app: hold Y 5s to start; A skips a dead direction; B aborts;
# hold Y 5s again to stop. Logs go to /storage/roms/ports/controller-logs/.

. /etc/profile

set_kill set "rg405v-padlog"

export SDL_VIDEODRIVER=wayland
export SDL_GAMECONTROLLERCONFIG_FILE=/storage/.config/SDL-GameControllerDB/gamecontrollerdb.txt

sway_fullscreen "rg405v-padlog" pgrep &
exec /usr/bin/rg405v-padlog
