#!/bin/bash
# RG405V first-boot setup: turn the plain Arch Linux ARM rootfs into a
# usable handheld. Runs once (marker: /var/lib/pacman/.rg405v-setup).
set -x
LOG=/var/log/arch-setup.log
exec >>"$LOG" 2>&1

echo "=== arch-setup $(date) ==="

# 1. keyring (may already be done by archarm-firstboot)
[ -f /var/lib/pacman/.rg405v-init ] || {
	pacman-key --init && pacman-key --populate archlinuxarm
	touch /var/lib/pacman/.rg405v-init
}

# 2. packages
# mesa gives EGL/GLES: without it there is no GL at all (Arch base ships
# none) and RetroArch cannot use the Mali-G52 through panfrost.
pacman -Syuu --noconfirm --needed --disable-download-timeout
pacman -S --noconfirm --needed \
	mesa retroarch \
	libretro-pcsx-rearmed libretro-beetle-psx libretro-mupen64plus-next \
	libretro-flycast libretro-snes9x libretro-mgba \
	libretro-genesis-plus-gx libretro-sameboy libretro-desmume \
	libretro-mame libretro-stella libretro-mame2003-plus \
	alsa-utils iw i2c-tools evtest

# 3. backlight: the panel is dark until something writes to it
for b in /sys/class/backlight/*/; do
	echo 200 > "$b/brightness" 2>/dev/null
done

# 4. the frontend, and the joypad bind
systemctl enable retroarch.service 2>/dev/null
systemctl enable rocknix-joypad-bind.service 2>/dev/null
systemctl enable rocknix-joypad-bind.service 2>/dev/null

touch /var/lib/pacman/.rg405v-setup
echo "=== arch-setup done $(date) ==="
