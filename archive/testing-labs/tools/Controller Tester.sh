#!/bin/bash
# ArchR Tools entry: visual RG405V gamepad tester.
# Hold START+SELECT ~2 s to exit.

. /etc/profile

set_kill set "rg405v-padtest"

export SDL_VIDEODRIVER=wayland
export SDL_GAMECONTROLLERCONFIG_FILE=/storage/.config/SDL-GameControllerDB/gamecontrollerdb.txt

sway_fullscreen "rg405v-padtest" pgrep &
exec /usr/bin/rg405v-padtest
