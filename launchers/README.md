# Launchers — builds & patches

Saved launcher work so it survives device swaps.

## zfront (current frontend)

zfront is the ROCKNIX-fork frontend from
[`zenmode-adri/Zenith`](https://github.com/zenmode-adri/Zenith)
(`projects/ROCKNIX/packages/ui/zfront/sources`, C++/CMake, SDL2).
Built on-device for aarch64: `cmake -S . -B build -G Ninja
-DCMAKE_BUILD_TYPE=Release && ninja -C build -j2`.

### Home/return button patch (2026-12-09)

The device's middle home/return button fires evdev `KEY_BACK (158)`. These four
patched files (copy back over the same paths in `src/` and rebuild) give:

- **1 tap** = back/return in menus
- **Hold ~1 s** = home panel (Resume/Quit/Save/Load), also in-game
- Settings ▸ Game options ▸ "HOME MENU BUTTONS" now offers `HOME BUTTON (hold)`
  (`zfront.homemenu.combo=home` in `system.cfg`)

| File | Change |
| --- | --- |
| `homemenu.hpp` | `enum class Combo { …, HomeKey }` |
| `homemenu.cpp` | `combo_from_setting("home")` → `HomeKey`; `combo_codes(HomeKey) → {158}` |
| `sdlr.cpp` | UI acts loop: `if (a == Action::Hotkey) a = Action::B;` (tap = back in menus) |
| `menu_game.cpp` | combo choice list gains `{"home", "HOME BUTTON (hold)"}` |

Device config line: `zfront.homemenu.combo=home` in
`/storage/.config/system/configs/system.cfg`.

Build tip: the main `zfront` binary links **first** in ninja dependency order —
`ninja -C build zfront -j4` beats rebuilding all 139 test targets.

## ES-DE (EmulationStation Desktop Edition)

Version: 4.0.0-alpha (r53), built with the **GLES** renderer for Mali/panfrost.

Recipe (aarch64 ALARM):

1. Source: gitlab.com/es-de/emulationstation-de archive tarball
2. Dependencies: `pacman -S --disable-sandbox base-devel cmake ninja
   sdl2-compat sdl2_image sdl2_ttf ffmpeg poppler pugixml libraw jxrlib openexr
   libgit2 bluez bluez-libs` + FreeImage (built from AUR 3.18.0 recipe with
   unbundle + libraw patches, `libfreeimage-3.18.0.so` → `/usr/lib`,
   `FreeImage.h` → `/usr/include`) + Khronos GLES1 headers in `/usr/include/GLES/`
3. `cmake -B build-gles -DGLES=ON -DCMAKE_BUILD_TYPE=Release -G Ninja` (the
   `-DGLES=ON` flag is mandatory — plain desktop-GL build fails with
   `EGL_BAD_MATCH` on panfrost)
4. `ninja -C build-gles -j2` + install → `/usr/bin/es-de`

## Frontend switcher

`/usr/bin/rg405v-frontend` reads `/root/.config/frontend` (`zfront` | `es-de` |
`archr-launcher`) and `rg405v-frontend-loop` respawns it after theme changes
(zfront exits by design on theme switch). zfront exits → launcher cycle.
