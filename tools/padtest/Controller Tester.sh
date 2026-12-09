#!/bin/bash
# ArchR port: visual RG405V gamepad tester.
# Hold START+SELECT for ~2 s to exit (also Esc/Q on a keyboard).
export SDL_VIDEODRIVER=${SDL_VIDEODRIVER:-wayland}
export SDL_GAMECONTROLLERCONFIG_FILE=${SDL_GAMECONTROLLERCONFIG_FILE:-/usr/config/SDL-GameControllerDB/gamecontrollerdb.txt}
exec /usr/bin/rg405v-padtest
