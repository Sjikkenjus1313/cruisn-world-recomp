# Cruis'n World Recomp — Project Memory & Engineering Handoff

## 1. Project Goals & Long-Term Vision
- **Goal:** Native PC static recompilation of **Cruis'n World** (Nintendo 64, USA) for **Windows (x64)** and **Linux (x64)** — keeping everything **local in `R:\CruisnWorld`** until playable (no GitHub repo yet).
- **Feature Parity with Cruis'n USA Recomp (`v1.0.1`):**
  - Plug-and-play portable Windows ZIP (with all 6 DLLs: `SDL2.dll`, `SDL3.dll`, `libiconv-2.dll`, `libstdc++-6.dll`, `libgcc_s_seh-1.dll`, `libwinpthread-1.dll`) & Linux `.tar.gz`
  - Auto-detect legal ROM (`.z64` / `.v64` / `.n64`, any filename) inside `rom/` folder + in-memory verified ROM reads
  - Native **OpenGL 3.3** renderer extended for **F3DEX** microcode (240p → 480p → 720p → 1080p Full HD → 1440p 2K QHD → 2160p 4K UHD & Native Auto + Windows Per-Monitor v2 HiDPI + Hardware **4× MSAA**)
  - **Smooth 60 FPS** GPU 3D transform interpolation (flicker-free trees/signs/flags, authentic 30 Hz physics & audio) + **Original N64 30 FPS** toggle
  - True **16:9 Widescreen** (expanded horizontal 3D FOV, full-width skies/menus, unstretched HUD) + **4:3 Original**
  - Procedural **HD Smooth (4×)** directional super-resolution, **HD Crisp (2×)**, **Original N64 (1×)** — NO `bleed_transparent_rgb()`, NO double CPU+GPU CAS sharpening, mipmaps restricted strictly to active 3D racing (`is_racing == 1`) so menu cards stay razor-sharp, border-safe sky filtering with zero tile stripes
  - **Arcade Vivid / Balanced / Original N64** color grading & **Arcade Light / Original N64 / Off** fog with smooth horizon fade-in
  - Custom **HD Texture Packs** (`textures/<hash>.bmp`) + optional async texture dumper
  - Full authentic **Mupen64Plus RSP-HLE** audio (`SSEQ` sound engine)
  - Full **Controller Pak & EEPROM** career saves (100% save-safe!)
  - Full **Keyboard + Xbox/PS/Switch/8BitDo Gamepad (Stick + D-Pad + Triggers) + Generic USB Joystick / Arcade Fightstick** support with hot-plug
  - Dedicated **`Esc` / `F1` Settings Menu** + save-safe **`UNLOCKABLES` sub-menu** (All Tracks, Faster/Upgraded Cars, Secret Vehicles — plus Bonus Playable Traffic Vehicles if feasible!)
  - Custom Cruis'n World-inspired multi-res `.ico` embedded in `.exe` + `SDL_SetWindowIcon`
  - Clean-room source repo audit (`verify_clean_repo.py`) + `.recomp.json` for `recomp.fyi` when published
- **Long-Term Plan:** Build **Cruis'n World** and **Cruis'n Exotica** with shared renderer/audio/UI architecture so **Cruis'n USA + Cruis'n World + Cruis'n Exotica** can eventually ship together in **one unified Cruis'n Trilogy package**!

---

## 2. Target ROM (Verified Locally)
- **File:** `R:\CruisnWorld\Cruis'n World (USA).z64` (`/mnt/r/CruisnWorld/Cruis'n World (USA).z64`)
- **Size:** `12,582,912` bytes (12 MiB), big-endian `.z64`
- **Title / ID / Rev:** `CRUIS'N WORLD` | `NUS-NCWE-USA` (`NCWE`) | Rev `0`
- **CIC:** `CIC-6106` (Header PC `0x804AD400` → real boot PC `0x802AD400` after `-0x200000` CIC-6106 offset)
- **SHA-256:** `5320594232f0c492a672464832425351bd06497c95fb243745e2493bc5df9c2c`
- **SHA-1:** `6da1a6a2bda687d50e798d80c342948ad1738202`
- **CRC32:** `a123769f`
- **Engine Signatures:**
  - **100% uncompressed MIPS code** in `0x001000..0x0C0000` (~768 KB across boot/main + overlays, zero compressed code segments — same Eurocom family layout as Cruis'n USA!)
  - Microcode: **F3DEX** (`RSP Gfx` at `0x0A69D9`)
  - Audio: **`SSEQ`** sequence bank (`0x65CE5E`, same family as Cruis'n USA!)

---

## 3. Existing Reference Code & Toolchains on This Machine
- **Cruis'n USA Reference Repo (v1.0.1):** `/mnt/r/CruisnCodex/release-staging` (`R:\CruisnCodex\release-staging`)
  - Reusable host components:
    - `src/host/gl_renderer.hpp` (OpenGL 3.3 renderer, 4× MSAA, 4K UHD, 60 FPS interpolation, 16:9 widescreen, smooth horizon fade)
    - `src/host/hd_graphics.hpp` (4× directional super-resolution, 2× crisp, 1× original, HD BMP texture pack loader/dumper)
    - `src/host/qol_settings.hpp` (`Esc`/`F1` pause menu + `UNLOCKABLES` sub-menu + gamepad/joystick menu nav)
    - `src/host/controller100.hpp` (gamepad/joystick mapping)
    - `third_party/mupen64plus-rsp-hle/` (GPL-2.0 RSP-HLE audio renderer)
    - `third_party/n64recomp/` (N64Recomp header patcher & pin)
    - `tools/frontend/elf_builder.py` (pure-Python MIPS ELF packager for N64Recomp)
    - `build.py` (dual Linux + Windows MSYS2 UCRT64 build script + `windres` icon embedding)
- **Installed Toolchains:**
  - **N64Recomp (Linux):** `/home/geoff/N64CUSA_native/build/N64Recomp`
  - **Linux C++:** `g++` / `gcc` + `libsdl2-dev` + OpenGL
  - **Windows C++:** MSYS2 UCRT64 at `C:\msys64\ucrt64\bin` (`g++.exe`, `gcc.exe`, `windres.exe`, `SDL2.dll`, `SDL3.dll`, `libiconv-2.dll`, `libstdc++-6.dll`, `libgcc_s_seh-1.dll`, `libwinpthread-1.dll`)

---

## 4. Lessons Learned from Cruis'n USA (Never Repeat These Pitfalls!)
1. **Menu Sharpness:** NEVER use `bleed_transparent_rgb()` or extra cutout sharpening on 2D UI; restrict mipmaps strictly to active 3D racing (`is_racing == 1`).
2. **Sky Tile Seams:** Use border gradient extrapolation and clean bilinear on opaque `TEXRECT`s.
3. **60 FPS Flicker:** Match moving/animated/waving objects using Pass 1 exact `(vtx_key, tex_hash)` + Pass 2A animated-texture match by `vtx_key` + Pass 2B waving-geometry match by `tex_hash` + spatial fade guard + overlay decal polygon offset (`-1, -1`).
4. **Windows Packaging:** MSYS2's `SDL2.dll` is `sdl2-compat`, so ALWAYS bundle `SDL3.dll` + `libiconv-2.dll` alongside `SDL2.dll`, `libstdc++-6.dll`, `libgcc_s_seh-1.dll`, and `libwinpthread-1.dll` — and always smoke-test the unpacked ZIP with `PATH=C:\Windows\System32;C:\Windows`.
5. **Save Safety:** Keep unlockables strictly temporary in-RAM while on menus and restore real career bytes on exit — never corrupt EEPROM / Controller Pak saves.
6. **Clean Source Tree:** Never commit ROM bytes, generated `funcs_*.c` units, saves, or binaries to git; verify with `verify_clean_repo.py`.

---

## 5. Cruis'n World Bring-Up Phases
1. **Phase 1 — ROM & Segment Mapping (COMPLETE):** Mapped `.seg_main` (`0x001000..0x084DD0` → `0x802AD400`, BSS `0x80353380..0x803E7AE0`), `.seg_menu` (`0x0A7040..0x0BFE90` → `0x80050400`, non-overlapping with `.seg_main`; racing loads track *data* into `0x80050400`), static init DL (`0x0A6F80..0x0A7040` → `0x803E7AE0`), all 11 CIC-6106 anti-piracy checks, standard `osCreateScheduler` (`0x802FB3B0`) / `OSScTask` flow, and all libultra OS/audio/VI/PI/SI/SP/EEPROM/PFS symbols. Documented in `docs/PHASE1_SEGMENT_MAP.md`.
2. **Phase 2 — N64Recomp Static Recompilation (COMPLETE):** Built pure-Python MIPS ELF32 packager + function/callback/jump-table discoverer in `tools/prepare_recomp.py` (1,535 functions across `.seg_main` and `.seg_menu`, 52 switch jump tables, 110 OS/CIC/llcvt stubs). `N64Recomp` exits cleanly with 0 errors and all 34 C++17 translation units compile & link cleanly via `build.py`.
3. **Phase 3 — First Boot & F3DEX2 OpenGL 3.3 Renderer (COMPLETE):** Implemented clean HLE OS layer (`src/host/os_hle.cpp`), 60 Hz VI retrace sync (`0x80333470`), and full **F3DEX2** (`RSP Gfx ucode F3DEX fifo 2.04`) display list processor (`src/host/f3dex2.hpp`) with authentic N64 TMEM odd-row 32-bit bank interleaving (`dxt` swap in `G_LOADBLOCK`, odd-row swap in `G_LOADTILE`, `^ 4` unswap in `sample_tmem`), lighting, and 16:9 overscan expansion feeding our shared OpenGL 3.3 Core renderer (`src/host/gl_renderer.hpp`). Verified boot → Title Screen → Main Menu → Select Track → Select Car → active playable Hawaii race (`101 MPH`, 5th place, tire smoke, zero crashes, zero unhandled opcodes, zero unmapped indirect targets).
4. **Phase 4 — Audio & Saves (COMPLETE):** Wired Cruis'n World's native `audio_thread` (`0x802ADFF0` -> `func_802AE150` / `func_802AE360`) synchronously at 60 Hz VI boundaries, integrated Mupen64Plus RSP-HLE ABI1 (`alist_process_audio` via `src/host/rsp_audio.c`), and added adaptive-PLL SDL2 stereo 16-bit audio output (`src/host/audio_out.hpp`, `22047 Hz`). Added persistent 4Kbit EEPROM saving (`cruisn_world.eep`) and fixed delayed-prologue split in `AdvanceLevel()` (`0x80050554`) for full multi-track progression.
5. **Phase 5 — Full QoL, Unlockables & GitHub Prep (IN PROGRESS):** Wired save-safe Cruis'n World `UNLOCKABLES` sub-menu (`0x803BF344..46` Florida/Moon/Bonus Championship, `0x803BEE42+p*8` Power Level 1–5, `0x803BEE78` all 13 secret vehicles = 25 total cars) and staged clean local GitHub repository (`README.md`, `LICENSE`, `THIRD_PARTY_NOTICES.md`, `.gitignore`, Rule-05-compliant `.recomp.json`, `tools/verify_clean_repo.py`). Remaining before public release: community playtesting, optional custom `.ico`, and portable release ZIPs.
