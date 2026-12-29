# Third-Party Notices and Source Pins

This project builds a native Windows and Linux executable locally from a user-supplied, legally obtained **Cruis'n World (Nintendo 64, USA)** cartridge image. No Nintendo, Midway, or Eurocom copyrighted game code, ROM images, or game assets are included in this repository.

## Project License

- **Host runtime (`src/`)**: Licensed under the **GNU General Public License v2.0 or later (GPL-2.0-or-later)**. See [`LICENSE`](LICENSE).
- **Standalone build and preparation tools (`build.py`, `tools/`)**: Independently authored project tooling under MIT / GPL-2.0-or-later as noted in individual file SPDX headers.

## Bundled Third-Party Source

### Mupen64Plus RSP-HLE
- **Location**: `third_party/mupen64plus-rsp-hle/`
- **Upstream**: https://github.com/mupen64plus/mupen64plus-rsp-hle
- **Pinned Commit**: `b6881507aeb419751bbc923366d06f08b6b398ae` (unmodified)
- **License**: GPL-2.0-or-later (see `third_party/mupen64plus-rsp-hle/LICENSES`)

### DejaVu Sans Bold (Pre-baked SDF UI Font Atlas)
- **Location**: `src/host/ui_font_sdf.hpp`
- **Upstream**: https://dejavu-fonts.github.io/
- **License**: Bitstream Vera Fonts License / Arev Fonts License (permissive open-source license; glyphs pre-baked into a Signed Distance Field texture atlas for 4K scalable UI rendering)

## External Build & Runtime Dependencies (Supplied/Built Locally by User)

### N64Recomp (Static Recompiler CLI)
- **Upstream**: https://github.com/N64Recomp/N64Recomp
- **Pinned Commit**: `ffb39cdad1da5de07eaaa48bd1db4a89a7986771`
- **License**: MIT
- **Submodules**: `rabbitizer` (MIT), `ELFIO` (MIT), `fmt` (MIT), `tomlplusplus` (MIT), `sljit` (BSD-2-Clause)

### SDL2
- **Upstream**: https://github.com/libsdl-org/SDL
- **License**: zlib License
- Linked dynamically against the system/MSYS2 SDL2 installation.

### Toolchain Runtime Libraries
- On Linux, links against system `libstdc++`, `libgcc`, `pthread`, `dl`, and `SDL2`.
- On Windows (MSYS2 UCRT64), links against MSYS2 UCRT64 `SDL2` and GCC runtime libraries (`libgcc_s_seh-1`, `libstdc++-6`, `libwinpthread-1`, `libiconv-2`). No MinGW/SDL2 DLLs are distributed in this source repository.
