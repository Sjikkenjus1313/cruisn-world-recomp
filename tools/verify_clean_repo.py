#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Verify that tracked/committable files contain no ROM images, generated game C units, saves, or binaries."""
from pathlib import Path as P
import subprocess
import sys

ROOT = P(__file__).resolve().parent.parent
FORBIDDEN_EXTS = {".z64", ".n64", ".v64", ".rom", ".exe", ".dll", ".o", ".obj", ".so", ".a", ".eep", ".mpk", ".sav", ".wav", ".bmp"}
FORBIDDEN_DIRS = {"recomp_out"}
SKIP_DIRS = {"build", ".git", "__pycache__", "rom", "shots", "textures", "textures_dump"}


def get_files():
    if (ROOT / ".git").exists():
        r = subprocess.run(
            ["git", "-C", str(ROOT), "ls-files", "--cached", "--others", "--exclude-standard"],
            capture_output=True, text=True, check=True,
        )
        return [ROOT / line for line in r.stdout.splitlines() if line.strip()]
    return [p for p in sorted(ROOT.rglob("*")) if p.is_file() and not any(part in SKIP_DIRS for part in p.relative_to(ROOT).parts)]


def main() -> int:
    violations = []
    files = get_files()
    for p in files:
        if not p.exists():
            continue
        rel = p.relative_to(ROOT)
        if any(part in FORBIDDEN_DIRS for part in rel.parts):
            violations.append(f"forbidden dir: {rel}")
            continue
        if p.suffix.lower() in FORBIDDEN_EXTS:
            violations.append(f"forbidden ext ({p.suffix}): {rel}")
        if p.name.startswith("funcs_") and p.suffix == ".c":
            violations.append(f"generated game C unit: {rel}")
        if p.name in {"lookup.cpp", "funcs.h", "recomp_overlays.inl", "cruisn_world.elf"}:
            violations.append(f"generated ROM artifact: {rel}")
    if violations:
        print("CLEAN REPO AUDIT FAILED:")
        for v in violations:
            print("  -", v)
        return 1
    print(f"CLEAN REPO AUDIT PASS: {len(files)} committable files, 0 forbidden items")
    return 0


if __name__ == "__main__":
    sys.exit(main())
