# Cruis'n World Recomp (v1.0.1)

An unofficial native PC static recompilation of **Cruis'n World** (Nintendo 64, USA) for **Windows (x64)** and **Linux (x64)** — built with [N64Recomp](https://github.com/N64Recomp/N64Recomp), an F3DEX2 OpenGL 3.3 Core renderer, SDL2, and Mupen64Plus RSP-HLE audio.

> ### Community Testing & Feedback Welcome!
> **v1.00 (`v1.0.0`)** is our first plug-and-play public release! Bug reports, controller compatibility notes, 4K/widescreen impressions, and feature ideas are all warmly welcome on [GitHub Issues](https://github.com/Sjikkenjus1313/cruisn-world-recomp/issues).

> ### Part of the Cruis'n Trilogy Roadmap
> Following [**Cruis'n USA Recomp**](https://github.com/Sjikkenjus1313/cruisn-usa-recomp), **Cruis'n World Recomp** brings native 60 FPS, 4K UHD, 16:9 Widescreen, a 3D metallic 4K menu, live soundtrack Jukebox, and save-safe QoL enhancements to Cruis'n World — with **Cruis'n Exotica** planned next toward **one unified Cruis'n Trilogy package**.

> ### Legal Notice — Own Legal Copy Required
> This repository and its GitHub Releases contain **no copyrighted ROM images, textures, audio, or game assets**. You must supply your own legally obtained **Cruis'n World (USA)** cartridge dump to play.

---

## Quick Start (Plug & Play — No Compiling Required!)

1. Download the portable archive for your OS from [GitHub Releases](https://github.com/Sjikkenjus1313/cruisn-world-recomp/releases/latest):
   - **Windows (x64):** `cruisn-world-recomp-v1.0.1-windows-x64.zip`
   - **Linux (x64):** `cruisn-world-recomp-v1.0.1-linux-x64.tar.gz`
2. Extract the archive anywhere on your PC.
3. Place your own **legally obtained** **Cruis'n World (USA)** dump into the **`rom/`** folder (or alongside the executable):
   - Supports **`.z64`**, **`.v64`**, and **`.n64`** automatically (any filename — byte order is normalized automatically).
   - **Expected Size:** `12,582,912` bytes (12 MiB)
   - **Expected Big-Endian `.z64` SHA-256:** `5320594232f0c492a672464832425351bd06497c95fb243745e2493bc5df9c2c`
   - **Expected Big-Endian `.z64` SHA-1:** `6da1a6a2bda687d50e798d80c342948ad1738202`
4. Launch the game:
   - **Windows:** Double-click **`CruisnWorld.exe`** (starts in **Fullscreen** by default; press `F11` or `Alt+Enter` anytime to toggle windowed mode)
   - **Linux:** Run **`./CruisnWorld`** *(requires `libsdl2-2.0-0` and OpenGL 3.3)*

Career EEPROM saves (`cruisn_world.eep`) and display/QoL settings (`cruisn_settings.ini`) are stored automatically next to the executable.

---

## Highlights (v1.0.1)

- **Native F3DEX2 OpenGL 3.3 Core Renderer (Up to 4K UHD & HiDPI):**
  - Launches in **Fullscreen** by default and renders natively at **240p**, **480p**, **720p (HD)**, **1080p (Full HD)**, **1440p (2K QHD)**, **2160p (4K UHD)**, or **Native (Auto 4K)** with Windows Per-Monitor v2 HiDPI support and toggleable **Hardware 4× MSAA**.
  - Authentic N64 TMEM odd-row interleaving and overscan-compensated widescreen skies for seamless edge-to-edge visuals.
- **3D Metallic Chrome Menu with Razor-Sharp 4K SDF Fonts (`Esc` / `F1`):**
  - Custom Cruis'n World-themed brushed chrome, midnight cobalt, and specular gold 3D UI rendered with GPU **Signed Distance Field (SDF) fonts** that stay razor-sharp all the way to **4K UHD**.
  - Includes a dedicated **Cruis'n World Recomp application icon** embedded in `CruisnWorld.exe` and SDL2 window titlebar/taskbar.
- **Playable Album N64 Music Player / Jukebox (`Esc / F1 → MUSIC PLAYER`):**
  - Play all **14 official N64 soundtrack tracks** (*Title Theme*, *World Map*, *Buy-In*, *Trophy Fanfare*, *Asia Minor*, *Islander*, *Jungle Bump*, *Cruis'n Shuffle*, *Grunge Factor*, *Euro House*, *The Chase*, *Schifter*, *Cairo Cruis'n*, *Anijibi*) continuously as a **Playable Album** with automatic track-to-track progression (`ALBUM: AUTO-NEXT` or `REPEAT 1` via `M`/`R` or Gamepad `Y`, `P` to play album from Track #01), live track progress bar, "Up Next" preview, and an animated **24-band metallic spectrum equalizer** — automatically resuming your in-game music when you return to the race.
- **Illustrated `ABOUT THE GAME` Encyclopedia (`Esc / F1 → ABOUT GAME`):**
  - 4 illustrated tabs with framed showcase art and auto-captured live gameplay screenshots covering **Game History & World Tour**, **Soundtrack & Audio Heritage**, **1996 Arcade vs. 1998 N64 vs. Recomp v1.00 Differences**, and **Driving Instructions & Controls**.
- **Smooth 60 FPS Mode & Authentic 30 FPS Mode:**
  - **Smooth 60 FPS** GPU 3D transform interpolation delivers fluid 60 Hz+ motion at exact authentic N64 30 Hz physics and audio cadence, or switch anytime to **Original N64 (30 FPS)**.
- **True 16:9 Widescreen & 4:3 Original:**
  - Edge-to-edge **16:9 Widescreen** with expanded horizontal 3D FOV and unstretched HUD, or classic **4:3 Original**.
- **Arcade HD Texture Upscaling & Custom Texture Packs:**
  - Choose between **HD Smooth (4×)** directional super-resolution, **HD Crisp (2×)**, or **Original N64 (1×)**, plus **Arcade Vivid / Balanced / Original N64** color grading, **Arcade Light / Original N64 / Off** distance fog, custom PNG/BMP HD texture packs (`textures/`), and optional texture dumping (`dump/`).
- **Save-Safe `UNLOCKABLES` Sub-Menu (`Esc / F1 → UNLOCKABLES`):**
  - Independently toggle without ever modifying your career EEPROM save:
    - **All 15 Tracks + Bonus Championship:** Unlocks **Florida**, **The Moon**, and the **Bonus Championship**.
    - **Car Power Upgrades (LV 1–5) & Paint Shop:** Unlocks max **Power Level 5** (`C` / `V` or Gamepad `Y`/`RT` / `LT`) and **Custom Two-Tone Paint** (`Q` / `E` or Gamepad `LB` / `RB`) in Car Select.
    - **All 13 Secret Vehicles (25 Total Cars):** Unlocks all **13 hidden vehicles** alongside the **12 default vehicles** (**25 total playable vehicles** verified directly from the ROM roster).
- **Authentic Mupen64Plus RSP-HLE Stereo Audio (`22047 Hz`) & Persistent Saves:**
  - Full original music, announcer, engine, and SFX via ABI1 RSP-HLE, automatic `cruisn_world.eep` EEPROM career persistence, and hot-plug support for **Xbox / PlayStation / Switch / 8BitDo** gamepads and keyboard.

---

## Controls & In-Game Menu

| Keyboard | Controller | Action |
|---|---|---|
| `Esc` or `F1` | `Back + Start` | Open / Close **3D Menu** (Settings, Unlockables, Music Player, About) |
| `Tab` / `PgUp` / `PgDn` | `LB` / `RB` *(in menu)* | Jump between **Settings / Unlockables / Music Player / About** |
| `Alt + Enter` or `F11` | — | Toggle **Fullscreen / Windowed** |
| `F12` | — | Save Screenshot (`.bmp`) |
| `Left` / `Right` or `A` / `D` | Left Stick / D-Pad | Steer / Navigate Menus |
| `Up` / `W` / `Space` / `Z` | `A` / `RT` | Gas / Accelerate (**double-tap** for wheelie boost & mid-air 360° flips!) |
| `Down` / `S` / `X` | `B` / `X` / `LT` | Brake / Reverse / Back |
| `Shift` | `Y` *(in race)* | Change Camera View |
| `Enter` | `Start` | Start / Pause |
| `Q` / `E` | `LB` / `RB` | Gear Shift (Manual) / **Primary & Stripe Paint** in Car Select |
| `C` / `V` | `Y` / `RT` / `LT` *(menu)* | Camera / Radio / **Engine Power Level (LV 1–5)** in Car Select |

---

## Building from Source (Developers)

The git source tree contains **zero ROM bytes, zero generated game C files, and zero binaries** (verified by `python3 tools/verify_clean_repo.py`).

### Requirements
- **Python 3.11+**, **C/C++17 compiler** (`g++` / `gcc`), and **SDL2** development headers
- **N64Recomp** built from upstream commit `ffb39cdad1da5de07eaaa48bd1db4a89a7986771`

### Build Steps
1. Place your legally obtained **Cruis'n World (USA)** `.z64` dump in the project root as `Cruis'n World (USA).z64`.
2. Build for **Linux (x64)**:
   ```bash
   python3 build.py --recomp
   ```
3. Build for **Windows (x64 via MSYS2 UCRT64)**:
   ```bash
   python3 build.py --windows
   ```
   This embeds `src/host/cruisn_world.ico` via `windres.exe`, builds `build/windows/CruisnWorld.exe`, and bundles all 6 required MSYS2 UCRT64 runtime DLLs (`SDL2.dll`, `SDL3.dll`, `libiconv-2.dll`, `libstdc++-6.dll`, `libgcc_s_seh-1.dll`, `libwinpthread-1.dll`).

---

## License

- Host runtime and Mupen64Plus RSP-HLE components: **GPL-2.0-or-later** ([LICENSE](LICENSE)).
- See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) for all third-party licenses and pinned revisions (including DejaVu Sans Bold SDF font attribution).
