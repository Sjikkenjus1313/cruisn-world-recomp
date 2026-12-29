#!/usr/bin/env python3
"""Build Cruis'n World Recomp (Linux x64 & Windows x64 via MSYS2 UCRT64)."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import argparse
import os
import shutil
import subprocess
import sys

ROOT = Path(__file__).resolve().parent
RECOMP_FN_DIR = ROOT / "build" / "recomp" / "recomp_out" / "functions"
MSYS_UCRT_WSL = Path("/mnt/c/msys64/ucrt64")
WIN_DLLS = [
    "SDL2.dll",
    "SDL3.dll",
    "libiconv-2.dll",
    "libstdc++-6.dll",
    "libgcc_s_seh-1.dll",
    "libwinpthread-1.dll",
]


def to_win_path(p: Path) -> str:
    s = str(p.resolve())
    if s.startswith("/mnt/") and len(s) >= 7 and s[6] == "/":
        drive = s[5].upper()
        return f"{drive}:/{s[7:]}"
    return s


def detect_linux_sdl2():
    c = subprocess.run(["pkg-config", "--cflags", "sdl2"], capture_output=True, text=True)
    l = subprocess.run(["pkg-config", "--libs", "sdl2"], capture_output=True, text=True)
    if c.returncode == 0 and l.returncode == 0:
        return c.stdout.split(), l.stdout.split()
    return ["-I/usr/include/SDL2", "-D_REENTRANT"], ["-lSDL2"]


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--windows", action="store_true", help="Cross-build portable Windows x64 CruisnWorld.exe + 6 DLLs via MSYS2 UCRT64")
    ap.add_argument("--recomp", action="store_true", help="Re-run tools/prepare_recomp.py before compiling")
    ap.add_argument("--host-only", action="store_true", help="Only recompile host C++ files (os_hle.cpp, main.cpp) and relink")
    ap.add_argument("--jobs", type=int, default=min(8, os.cpu_count() or 4))
    args = ap.parse_args()

    if args.recomp or not (RECOMP_FN_DIR / "lookup.cpp").is_file():
        print("[1/3] Running prepare_recomp.py (ELF + N64Recomp + C++17 post-process)...", flush=True)
        subprocess.run([sys.executable, str(ROOT / "tools" / "prepare_recomp.py")], check=True)
        shutil.copy2(ROOT / "src" / "include" / "recomp.h", RECOMP_FN_DIR / "recomp.h")

    hle_src = ROOT / "third_party" / "mupen64plus-rsp-hle" / "src"

    if args.windows:
        if os.name == "nt":
            gxx = "C:/msys64/ucrt64/bin/g++.exe"
            gcc = "C:/msys64/ucrt64/bin/gcc.exe"
        else:
            gxx = str(MSYS_UCRT_WSL / "bin" / "g++.exe")
            gcc = str(MSYS_UCRT_WSL / "bin" / "gcc.exe")
        if not Path(gxx).is_file():
            raise RuntimeError(f"MSYS2 UCRT64 g++.exe not found at {gxx}")
        out_dir = ROOT / "build" / "windows"
        obj_dir = out_dir / "obj"
        exe_path = out_dir / "CruisnWorld.exe"
        fmt_path = to_win_path
        env = os.environ.copy()
        if os.name == "nt":
            env["PATH"] = r"C:\msys64\ucrt64\bin;" + env.get("PATH", "")

        common_inc = [
            "-I" + fmt_path(ROOT / "src" / "host"),
            "-I" + fmt_path(ROOT / "src" / "include"),
            "-I" + fmt_path(RECOMP_FN_DIR),
        ]
        win_defs = [
            "-D_WIN32_WINNT=0x0A00", "-DWINVER=0x0A00",
            "-DNOMINMAX", "-DWIN32_LEAN_AND_MEAN", "-DSDL_MAIN_HANDLED",
            "-Wa,-mbig-obj",
        ]
        recomp_flags = ["-std=c++17", "-O2", "-w", *win_defs, *common_inc, "-x", "c++"]
        host_flags = [
            "-std=c++17", "-O2", "-Wall", "-Wno-unused-function", "-pthread",
            *win_defs, "-IC:/msys64/ucrt64/include/SDL2", *common_inc,
        ]
        c_flags = [
            "-std=gnu99", "-O2", "-fwrapv", "-fno-strict-aliasing", "-w",
            "-D_WIN32_WINNT=0x0A00", "-DWINVER=0x0A00",
            "-I" + fmt_path(hle_src),
        ]
        link_tail = ["-LC:/msys64/ucrt64/lib", "-lSDL2", "-lopengl32", "-Wl,--gc-sections", "-mwindows"]
    else:
        gxx = "g++"
        gcc = "gcc"
        out_dir = ROOT / "build"
        obj_dir = out_dir / "obj"
        exe_path = out_dir / "CruisnWorld"
        fmt_path = lambda p: str(p.resolve())
        env = os.environ.copy()
        sdl_cflags, sdl_libs = detect_linux_sdl2()
        common_inc = [
            "-I" + fmt_path(ROOT / "src" / "host"),
            "-I" + fmt_path(ROOT / "src" / "include"),
            "-I" + fmt_path(RECOMP_FN_DIR),
        ]
        recomp_flags = ["-std=c++17", "-O2", "-w", *common_inc, "-x", "c++"]
        host_flags = ["-std=c++17", "-O2", "-Wall", "-Wno-unused-function", "-pthread", *sdl_cflags, *common_inc]
        c_flags = [
            "-std=gnu99", "-O2", "-fwrapv", "-fno-strict-aliasing", "-w",
            "-I" + fmt_path(hle_src),
        ]
        link_tail = [*sdl_libs, "-lGL", "-ldl"]

    def run_tool(argv):
        if args.windows and os.name != "nt":
            # Invoke MSYS2 UCRT64 g++.exe / gcc.exe through Windows cmd.exe so Windows PATH and gcc prefix resolve cc1/cc1plus
            tool_name = Path(argv[0]).name
            win_argv = [tool_name, *argv[1:]]
            cmdline = "set PATH=C:\\msys64\\ucrt64\\bin;C:\\Windows\\System32 && " + subprocess.list2cmdline(win_argv)
            return subprocess.run(
                ["/mnt/c/Windows/System32/cmd.exe", "/c", cmdline],
                stdin=subprocess.DEVNULL, cwd="/mnt/c", capture_output=True, text=True,
            )
        return subprocess.run(argv, env=env, stdin=subprocess.DEVNULL, capture_output=True, text=True)

    obj_dir.mkdir(parents=True, exist_ok=True)

    units = []
    for cpath in sorted(RECOMP_FN_DIR.glob("funcs_*.c")):
        units.append((cpath.stem, cpath, gxx, recomp_flags, False))
    units.append(("lookup", RECOMP_FN_DIR / "lookup.cpp", gxx, recomp_flags, False))
    units.append(("rsp_audio", ROOT / "src" / "host" / "rsp_audio.c", gcc, c_flags, True))
    units.append(("rsp_alist", hle_src / "alist.c", gcc, c_flags, True))
    units.append(("rsp_alist_audio", hle_src / "alist_audio.c", gcc, c_flags, True))
    units.append(("rsp_core_audio", hle_src / "audio.c", gcc, c_flags, True))
    units.append(("rsp_memory", hle_src / "memory.c", gcc, c_flags, True))
    units.append(("os_hle", ROOT / "src" / "host" / "os_hle.cpp", gxx, host_flags, True))
    units.append(("main", ROOT / "src" / "main.cpp", gxx, host_flags, True))

    def compile_one(item):
        stem, src, compiler, flags, is_host = item
        obj = obj_dir / f"{stem}.o"
        if args.host_only and not is_host and obj.is_file():
            return obj
        if not is_host and obj.is_file() and obj.stat().st_mtime >= src.stat().st_mtime:
            return obj
        cmd = [compiler, *flags, "-c", fmt_path(src), "-o", fmt_path(obj)]
        r = run_tool(cmd)
        if r.returncode != 0:
            raise RuntimeError(f"Compile failed for {stem} ({src}):\n{r.stderr[:2500]}")
        return obj

    print(f"[2/3] Compiling {len(units)} translation units for {'Windows x64' if args.windows else 'Linux x64'} ({args.jobs} jobs)...", flush=True)
    with ThreadPoolExecutor(max_workers=args.jobs) as pool:
        objs = list(pool.map(compile_one, units))

    if args.windows:
        rc_path = ROOT / "src" / "host" / "cruisn_world.rc"
        windres = MSYS_UCRT_WSL / "bin" / "windres.exe" if os.name != "nt" else Path("C:/msys64/ucrt64/bin/windres.exe")
        if rc_path.is_file() and windres.is_file():
            res_obj = obj_dir / "cruisn_world_icon.res.o"
            r_rc = run_tool([str(windres), "-I", fmt_path(ROOT / "src" / "host"), fmt_path(rc_path), "-O", "coff", "-o", fmt_path(res_obj)])
            if r_rc.returncode != 0:
                raise RuntimeError(f"windres failed:\n{r_rc.stderr[:1000]}")
            objs.append(res_obj)

    print(f"[3/3] Linking {exe_path} ({len(objs)} objects)...", flush=True)
    link_cmd = [gxx, "-pthread", "-o", fmt_path(exe_path), *[fmt_path(o) for o in objs], *link_tail]
    r = run_tool(link_cmd)
    if r.returncode != 0:
        raise RuntimeError(f"Link failed:\n{r.stderr[:3000]}")

    if args.windows:
        for dll in WIN_DLLS:
            src_dll = MSYS_UCRT_WSL / "bin" / dll
            if not src_dll.is_file():
                raise RuntimeError(f"Missing required Windows DLL: {src_dll}")
            shutil.copy2(src_dll, out_dir / dll)
        print(f"Bundled {len(WIN_DLLS)} Windows runtime DLLs into {out_dir}", flush=True)

    print(f"SUCCESS: Built {exe_path}", flush=True)


if __name__ == "__main__":
    main()
