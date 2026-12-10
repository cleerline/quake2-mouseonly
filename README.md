# Quake II — Mouse-Only Edition

A fork of [Yamagi Quake II](https://github.com/yquake2/yquake2) adding **full, 100% keyboard-free gameplay and menu navigation** designed for a standard 3-button + scroll wheel mouse (tested on a Logitech M185).

All features are implemented natively in the C client input, HUD, and menu subsystems (`src/client/input/mouseonly.c`) and can be toggled on/off or switched between **4 selectable control presets** directly from **Options → Mouse-Only Options**.

---

## Features

- **4 Selectable Mouse-Only Presets** switchable live in-game
- **Comfortable `RMB + Scroll` Chord Support** (configurable: Jump/Crouch, Switch Weapons, or Speed/Reverse Gear)
- **100% Mouse-Only Menus, Cinematics & Console Escape** (never need to touch `Esc` or arrow keys)
- **Frame-Rate Independent Smoothed Strafing** (consistent feel at 60–240+ FPS)
- **Lightweight On-Screen HUD Indicators** (mode badge, 5-step throttle bar, `[FIRE]` / `[CROUCH]` status, and a 6-way Radial Wheel)
- **Clean Toggle Back to Vanilla Controls** (`mo_enable 0` restores standard Yamagi Quake II mouse + keyboard behavior)
- **Resizable Window Graphics Mode (`[Resizable ]` / `r_mode -3`)** — drag any window edge/corner (or maximize/snap) and Quake II renders natively at the exact window resolution in real time (e.g., `1279×467`) without restarting the renderer

---

## Resizable Window Mode

Enable live dynamic resolution scaling anytime:

1. Open **Video → video mode**, select **`[Resizable ]`**, and click **apply** (automatically switches to windowed mode), **or**
2. Run `r_mode -3; vid_fullscreen 0; vid_restart` in the console.

- Dragging any window border or corner re-renders the 3D scene, HUD, console, and open menus live at the exact pixel dimensions (`ref_gl3`, `ref_gles3`, and `ref_gl1` update instantly with zero reload; `ref_soft` cleanly restarts to the new size).
- Your last resized dimensions are saved automatically to `r_customwidth` and `r_customheight`.
- When opening menus or the console in resizable mode, the OS mouse cursor becomes visible so you can easily grab window edges, then hides again during gameplay.

---

## Menu & Pause Controls (All Presets)

| Input | Action |
| :--- | :--- |
| **Any Click** *(title demo / cutscene)* | Open Main Menu / skip cinematic |
| **Double Middle-Click** *(Presets 1–3)* | Open Pause / Main Menu (`Esc`) |
| **Quick Double-Tap Right-Click** *(Preset 4)* | Open Pause / Main Menu (`Esc`) |
| **Scroll Up / Down** | Move menu cursor Up / Down |
| **Left Click** | Select / Confirm (`Enter`) and cycle options |
| **Hold Right Click + Scroll Up / Down** | Adjust sliders & cycle options Left / Right |
| **Right Click Tap** *(no scroll)* | Go Back / Close Menu (`Esc`) *(also exits Console)* |

---

## Control Presets

Switch presets anytime in **Options → Mouse-Only Options → Control Preset** (or via `mo_preset 0..3`).

### 1. `hold-to-walk` *(Default — `mo_preset 0`)*
Classic instant stop-and-go movement with on-demand strafing.
- **Mouse X / Y:** Full freelook
- **Left Click:** Fire
- **Hold Right Click:** Move Forward *(steer by aiming; release to stop immediately)*
- **Hold Right Click + Scroll:** Wheel Up = **Jump**, Wheel Down = **Toggle Crouch** *(configurable)*
- **Scroll Alone:** Next / Previous Weapon
- **Middle Click:** Hold = **Strafe Mode** (`X` = strafe, `Y` = forward/back) • Short Tap = **Jump** • Double-Click = **Pause Menu**

### 2. `strafe + throttle` *(`mo_preset 1`)*
Hands-free cruise throttle with right-click dodge strafing.
- **Mouse X / Y:** Full freelook
- **Left Click:** Fire *(works while strafing)*
- **Scroll Alone:** 5-step Movement Throttle (`RUN` / `WALK` / `STOP` / `BACK` / `BACK++`)
- **Hold Right Click:** **Strafe Mode** (`X` = strafe, `Y` = forward/back or pitch)
- **Hold Right Click + Scroll:** Next / Previous Weapon *(configurable)*
- **Middle Click:** Short Tap = **Jump** • Hold = **Crouch** • Double-Click = **Pause Menu**

### 3. `toggle + radial` *(`mo_preset 2`)*
Low-strain toggle mode with an on-screen 6-way radial wheel.
- **Mouse X / Y:** Aim Mode = freelook • Strafe Mode = strafe + forward/back
- **Left Click:** Fire *(or confirm highlighted radial item)*
- **Right Click:** Tap = **Toggle Aim ↔ Strafe Mode** • Hold + Scroll = **Jump / Crouch** *(won't toggle mode)*
- **Scroll Alone:** Next / Previous Weapon
- **Middle Click:** Hold = **6-Way Radial Wheel** (`AUTO-WALK`, `USE ITEM`, `NEXT ITEM`, `CROUCH`, `QUICKSAVE`, `MENU`) • Short Tap = **Jump** • Double-Click = **Pause Menu**

### 4. `twin-strafe` *(`mo_preset 3`)*
Pure uninterrupted mouse look with dedicated left/right strafe buttons.
- **Mouse X / Y:** Always full freelook
- **Hold Left Click:** Strafe Left
- **Hold Right Click:** Strafe Right
- **Hold Left + Right Click Together:** Move Forward *(lift either finger to peel straight into a strafe)*
- **Tap Middle Click:** Toggle **Fire ON / OFF** *(shown as `[FIRE]` on the HUD)*
- **Scroll Down (alone):** Smooth Backpedal *(roll continuously to walk backward)*
- **Scroll Up (alone):** Stop backpedal if active, otherwise **Next Weapon**
- **Hold Right Click + Scroll:** Wheel Up = **Jump**, Wheel Down = **Toggle Crouch** *(configurable)*
- **Quick Double-Tap Right Click:** Open Pause / Main Menu (`Esc`)

---

## Console Variables (`cvars`)

All settings are saved automatically in `config.cfg` and exposed in **Options → Mouse-Only Options**:

| Cvar | Default | Values / Description |
| :--- | :--- | :--- |
| `mo_enable` | `1` | `0` = Off (vanilla), `1` = On |
| `mo_preset` | `0` | `0` = Hold-to-Walk, `1` = Strafe + Throttle, `2` = Toggle + Radial, `3` = Twin-Strafe |
| `mo_rmb_scroll` | `0` | `0` = Preset Default, `1` = Jump/Crouch, `2` = Switch Weapons, `3` = Speed/Reverse Gear |
| `mo_strafe_yaxis` | `0` | `0` = Forward/Back, `1` = Aim Up/Down (Pitch) while in Strafe Mode |
| `mo_strafe_sens` | `1.5` | `0.5`–`5.0` strafe responsiveness multiplier |
| `mo_doubleclick_ms` | `320` | `150`–`600` double-click window (ms) for opening Pause Menu |
| `mo_hud` | `1` | `0` = Hide, `1` = Show HUD mode badge, throttle bar & radial overlay |
| `r_mode` | `4` | Set to `-3` (with `vid_fullscreen 0`) for **Resizable Window Mode**; last size persists in `r_customwidth` / `r_customheight` |

---

## Quick Start (Windows Release)

> **Note:** Like upstream Yamagi Quake II, this release contains **only the open-source engine binaries**—you must own a copy of Quake II (Steam, GOG, or retail CD) to supply the `baseq2` game data (`pak0.pak`, `pak1.pak`, `pak2.pak`, etc.).

1. Download and extract the latest `quake2-mouseonly-win64-*.zip` from [Releases](https://github.com/cleerline/quake2-mouseonly/releases).
2. Either:
   - **Steam users:** Double-click `play-with-steam.bat` (or run `yquake2.exe -datadir "C:\Program Files (x86)\Steam\steamapps\common\Quake 2"`), **or**
   - **Portable setup:** Copy your `baseq2/pak0.pak` (and `pak1.pak`, `pak2.pak`, `players/`, `video/`) into the extracted `baseq2/` folder next to `game.dll`, then run `yquake2.exe`.
3. Mouse-Only Mode is enabled by default—click anywhere to enter the Main Menu, and customize presets under **Options → Mouse-Only Options**.

---

## Building from Source (Windows / MSVC)

1. Install **Visual Studio 2022/2026** (with Desktop C++ & CMake tools) and **Git**.
2. Download [dhewm3-libs](https://github.com/dhewm/dhewm3-libs) and extract `x86_64-w64-mingw32`.
3. Configure and build:

```powershell
cmake -A x64 -DSDL3_SUPPORT=OFF -DYQUAKE2LIBS="path/to/dhewm3-libs/x86_64-w64-mingw32" -S . -B build
cmake --build build --config Release --parallel
```

Copy `SDL2.dll`, `OpenAL32.dll`, and `libcurl-4.dll` (also as `curl.dll`) from `dhewm3-libs/x86_64-w64-mingw32/bin/` next to `build/release/Release/yquake2.exe`.

---

## Upstream & License

Based on [Yamagi Quake II](https://www.yamagi.org/quake2/) (built upon Icculus Quake II / id Software's Quake II 3.21), released under the **GNU General Public License v2.0**. See [LICENSE](LICENSE) and [doc/010_index.md](doc/010_index.md) for upstream documentation.
