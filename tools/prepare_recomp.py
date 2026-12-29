#!/usr/bin/env python3
"""Phase 2: Package Cruis'n World (USA) into big-endian MIPS ELF32, discover all
functions accurately (JALs + callbacks + prologues + branch-closure merge),
generate recomp.toml, and invoke N64Recomp.
"""
from pathlib import Path
import struct
import subprocess
import sys

ROOT = Path(__file__).resolve().parent.parent
ROM_PATH = ROOT / "Cruis'n World (USA).z64"
BUILD_DIR = ROOT / "build"
RECOMP_DIR = BUILD_DIR / "recomp"
N64RECOMP_BIN = Path("/home/geoff/N64CUSA_native/build/N64Recomp")

# (sec_name, rom_start, size, vram, is_exec)
SEGS = [
    (".seg_menu",        0x0A7040, 0x018E50, 0x80050400, True),
    (".seg_menu_rodata", 0x0BFE90, 0x001410, 0x80069250, False),
    (".seg_main",        0x001000, 0x083DD0, 0x802AD400, True),
    (".seg_main_data",   0x084DD0, 0x0221B0, 0x803311D0, False),
]

# Functions to stub in N64Recomp and implement via C++ HLE (or no-op/return-1)
STUB_ADDRS = {
    # Boot / CIC-6106 anti-piracy hardware checks (return 1)
    0x802AD870,  # SP IMEM check
    0x802AD898,  # SP DMEM check
    0x802E83A0,  # 0x80000310 check
    0x802B2E70,  # 0xA0000164 check
    0x8030EC30,  # 0xA00002B8 check
    0x802FE5D0,  # 0xA0000234 check
    0x802FA130,  # 0xA00001BC check
    0x80313BF0,  # PI MMIO ROM 0x458/0x45C check
    0x802FAAF0,  # PI MMIO ROM 0x710 check
    0x802DC1D0,  # PI MMIO ROM 0x52C check
    0x802DBDF0,  # PI DMA 16-byte check

    # Core libultra OS / Threads / Mesg / PI / VI / SI / SP / DP / AI / Cache / Timer
    0x80319590,  # osViBlack
    0x80319600,  # osInitialize
    0x80319890,  # osCreateThread
    0x803199E0,  # osStartThread
    0x80319B30,  # osCreatePiManager
    0x80319CC0,  # osSetThreadPri
    0x80319DA0,  # osInvalDCache
    0x80319E50,  # osPiStartDma
    0x80319F60,  # osRecvMesg
    0x8031A0A0,  # osGetTime
    0x8031A130,  # osWritebackDCacheAll
    0x8031A160,  # osSendMesg
    0x8031A2B0,  # osCreateMesgQueue
    0x8031A320,  # osAiSetFrequency
    0x8031A620,  # osAiSetNextBuffer
    0x8031A6D0,  # osAiGetLength
    0x8031EBF0,  # osWritebackDCache
    0x8031F660,  # osCreateViManager
    0x8031F9C0,  # osViSetMode
    0x8031FA30,  # osViSetSpecialFeatures
    0x8031FBF0,  # osSetEventMesg
    0x8031FC60,  # osViSetEvent
    0x8031FCD0,  # osSetIntMask
    0x8031FD70,  # osSpTaskYielded
    0x8031FDF0,  # osViGetCurrentFramebuffer
    0x8031FE30,  # osViGetNextFramebuffer
    0x8031FE70,  # osViSwapBuffer
    0x8031FFDC,  # osSpTaskLoad / StartGo
    0x8032016C,  # osSpTaskYield
    0x803201B0,  # osDpSetNextBuffer
    0x80320260,  # osJamMesg
    0x80320C20,  # osContStartReadData
    0x80320CAC,  # osContGetReadData
    0x80320E40,  # osEepromLongRead
    0x80320ED0,  # osEepromLongWrite
    0x80322FB0,  # osContInit
    0x803232F0,  # osEepromProbe
    0x80322F00,  # osContStartQuery
    0x80322F84,  # osContGetQuery
    0x803203E0,  # osMotorStart
    0x80320580,  # osMotorStop
    0x8032089C,  # osMotorInit
    0x80320FC0,  # osPfs*
    0x80321110,  # osPfs*
    0x80321260,  # osPfs*
    0x80321550,  # osPfs*
    0x80321B70,  # osPfs*
    0x80321E10,  # osPfs*
    0x8032216C,  # osPfs*
    0x80322590,  # osPfs*
    0x80322D40,  # osPfs*
    0x80323390,  # __osDisableInt
    0x803233B0,  # __osRestoreInt
    0x80323540,  # osVirtualToPhysical
    0x80323EF0,  # osInvalICache
    0x80324D10,  # osGetCount

    # SGI IDO llcvt.s 64-bit float/double <-> long long helpers (implemented in C++)
    0x8031DA30,  # __d_to_ll
    0x8031DA4C,  # __f_to_ll
    0x8031DA68,  # __d_to_ull
    0x8031DB08,  # __f_to_ull
    0x8031DBA4,  # __ll_to_d
    0x8031DBBC,  # __ll_to_f
    0x8031DBD4,  # __ull_to_d
    0x8031DC08,  # __ull_to_f

    # Also stub low-level COP0/MMIO/exception helpers inside libultra so N64Recomp never chokes on COP0/TLB/cache ops
    0x803233D0,
    0x80323510,
    0x80323520,
    0x80323530,
    0x80323590,
    0x80323B24,
    0x80323C0C,
    0x80323D0C,
    0x80323D54,
    0x80323D64,
    0x80323F70,
    0x80323FD0,
    0x80324030,
    0x803240D0,
    0x80324310,
    0x803243D0,
    0x803244D0,
    0x80325130,
    0x803251F0,
    0x8032A9F0,
    0x8032AD50,
    0x8032B070,
    0x8032B080,
    0x8032B0C0,
    0x8032B150,
    0x8032B180,
    0x8032B5B0,
    0x8032E1C0,
    0x8032E894,
    0x8032EBE0,
    0x8032ED70,
    0x8032EFB0,
}


def align4(n: int) -> int:
    return (n + 3) & ~3


def build_mips_elf(rom_bytes: bytes) -> bytes:
    SHT_NULL, SHT_PROGBITS, SHT_SYMTAB, SHT_STRTAB = 0, 1, 2, 3
    SHF_ALLOC, SHF_EXECINSTR = 0x2, 0x4
    STB_GLOBAL, STT_FUNC, STT_OBJECT = 1, 2, 1

    shstr_parts = [b"\x00"]
    shstr_off = {}
    def add_shstr(name: str) -> int:
        if name not in shstr_off:
            shstr_off[name] = sum(len(x) for x in shstr_parts)
            shstr_parts.append(name.encode("ascii") + b"\x00")
        return shstr_off[name]

    str_parts = [b"\x00"]
    str_off = {}
    def add_str(name: str) -> int:
        if name not in str_off:
            str_off[name] = sum(len(x) for x in str_parts)
            str_parts.append(name.encode("ascii") + b"\x00")
        return str_off[name]

    for sec_name, _, _, _, is_exec in SEGS:
        add_shstr(sec_name)
        if is_exec:
            add_str(sec_name[1:] + "_start")
    for meta in (".symtab", ".strtab", ".shstrtab"):
        add_shstr(meta)

    strtab_bytes = b"".join(str_parts)
    shstrtab_bytes = b"".join(shstr_parts)

    sym_entries = [struct.pack(">IIIBBH", 0, 0, 0, 0, 0, 0)]
    for idx, (sec_name, _, size, vram, is_exec) in enumerate(SEGS, start=1):
        if is_exec:
            sym_name = sec_name[1:] + "_start"
            st_info = (STB_GLOBAL << 4) | STT_FUNC
            sym_entries.append(struct.pack(">IIIBBH", str_off[sym_name], vram, size, st_info, 0, idx))
    symtab_bytes = b"".join(sym_entries)

    ehdr_size = 52
    phoff = ehdr_size
    phentsize = 32
    phnum = len(SEGS)
    cursor = ehdr_size + phnum * phentsize
    body = bytearray()

    sec_offsets = {}
    for sec_name, rom_off, size, _, _ in SEGS:
        pad = align4(cursor) - cursor
        body.extend(b"\x00" * pad)
        cursor += pad
        sec_offsets[sec_name] = cursor
        chunk = rom_bytes[rom_off:rom_off + size]
        assert len(chunk) == size
        body.extend(chunk)
        cursor += size

    pad = align4(cursor) - cursor
    body.extend(b"\x00" * pad)
    cursor += pad
    symtab_off = cursor
    body.extend(symtab_bytes)
    cursor += len(symtab_bytes)

    strtab_off = cursor
    body.extend(strtab_bytes)
    cursor += len(strtab_bytes)

    shstrtab_off = cursor
    body.extend(shstrtab_bytes)
    cursor += len(shstrtab_bytes)

    pad = align4(cursor) - cursor
    body.extend(b"\x00" * pad)
    cursor += pad
    shoff = cursor

    shdrs = [struct.pack(">10I", 0, SHT_NULL, 0, 0, 0, 0, 0, 0, 0, 0)]
    for sec_name, _, size, vram, is_exec in SEGS:
        flags = SHF_ALLOC | (SHF_EXECINSTR if is_exec else 0)
        shdrs.append(struct.pack(">10I", shstr_off[sec_name], SHT_PROGBITS, flags, vram, sec_offsets[sec_name], size, 0, 0, 4, 0))

    sym_shidx = len(SEGS) + 1
    str_shidx = len(SEGS) + 2
    shstr_shidx = len(SEGS) + 3
    shdrs.append(struct.pack(">10I", shstr_off[".symtab"], SHT_SYMTAB, 0, 0, symtab_off, len(symtab_bytes), str_shidx, 1, 4, 16))
    shdrs.append(struct.pack(">10I", shstr_off[".strtab"], SHT_STRTAB, 0, 0, strtab_off, len(strtab_bytes), 0, 0, 1, 0))
    shdrs.append(struct.pack(">10I", shstr_off[".shstrtab"], SHT_STRTAB, 0, 0, shstrtab_off, len(shstrtab_bytes), 0, 0, 1, 0))

    phdrs = []
    for sec_name, _, size, vram, is_exec in SEGS:
        pflags = 5 if is_exec else 4
        phdrs.append(struct.pack(">8I", 1, sec_offsets[sec_name], vram, vram, size, size, pflags, 4))

    e_ident = b"\x7fELF\x01\x02\x01" + b"\x00" * 9
    ehdr = e_ident + struct.pack(
        ">HHIIIIIHHHHHH",
        2, 8, 1, 0x802AD400, phoff, shoff, 0x20001001,
        52, phentsize, phnum, 40, len(shdrs), shstr_shidx
    )
    return ehdr + b"".join(phdrs) + bytes(body) + b"".join(shdrs)


def discover_segment_functions(rom_bytes: bytes, sec_name: str, rom_start: int, size: int, vram_base: int, all_jals: set[int], all_code_refs: set[int]):
    """Discover exact non-overlapping function (vram, size) ranges covering an executable segment."""
    n = size // 4
    words = struct.unpack(f">{n}I", rom_bytes[rom_start:rom_start + size])
    vram_end = vram_base + size

    # 1. Seed starts from:
    #   - segment start
    #   - all JAL targets in this segment
    #   - all stub addrs in this segment
    #   - all code refs (lui+addiu / data pointers) that are NOT in the middle of a function body
    #   - all instruction starts right after `jr ra` + delay slot (+ optional nops)
    starts = {vram_base}
    for a in all_jals:
        if vram_base <= a < vram_end:
            starts.add(a)
    for a in STUB_ADDRS:
        if vram_base <= a < vram_end:
            starts.add(a)

    # Scan for `jr ra` + delay slot -> next non-nop instruction as candidate start
    after_jr_starts = set()
    for i in range(n - 2):
        if words[i] == 0x03E00008:  # jr ra
            j = i + 2  # skip delay slot
            while j < n and words[j] == 0:
                j += 1
            if j < n:
                after_jr_starts.add(vram_base + j * 4)

    # Also find `addiu sp, sp, -N` prologues where preceded by jr ra+delay/nop or aligned
    prologue_starts = set()
    for i in range(n):
        w = words[i]
        if (w & 0xFFFF8000) == 0x27BD8000:  # addiu sp, sp, -N
            # Check if previous instruction is nop or delay slot of jr ra
            if i == 0 or words[i - 1] == 0 or (i >= 2 and words[i - 2] == 0x03E00008):
                prologue_starts.add(vram_base + i * 4)

    starts |= after_jr_starts
    starts |= prologue_starts

    # Add code refs that look like function starts (aligned & preceded by nop/jr ra+delay, never mid-basic-block!)
    for a in all_code_refs:
        if vram_base <= a < vram_end and (a & 3) == 0:
            i = (a - vram_base) // 4
            if i == 0 or words[i - 1] == 0 or (i >= 2 and words[i - 2] == 0x03E00008):
                starts.add(a)

    # 2. Control-flow branch closure:
    # A conditional/unconditional branch (BEQ/BNE/BLEZ/BGTZ/BLTZ/BGEZ/BC1F/BC1T/etc.) or J within a function
    # must stay inside the same function! If instruction at `pc` branches to `tgt` across a candidate start `s`
    # (and `s` is NOT a known JAL target or STUB), remove `s`!
    def branch_target(idx: int, w: int):
        op = w >> 26
        if op in (4, 5, 6, 7, 20, 21, 22, 23):  # beq/bne/blez/bgtz/beql/bnel/blezl/bgtzl
            imm = w & 0xFFFF
            if imm >= 0x8000: imm -= 0x10000
            return vram_base + (idx + 1 + imm) * 4
        if op == 1:  # REGIMM (bltz/bgez/bltzl/bgezl, exclude *al)
            rt = (w >> 16) & 31
            if rt in (0, 1, 2, 3):
                imm = w & 0xFFFF
                if imm >= 0x8000: imm -= 0x10000
                return vram_base + (idx + 1 + imm) * 4
        if op == 0x11 and ((w >> 21) & 31) == 8:  # BC1F/BC1T/BC1FL/BC1TL
            imm = w & 0xFFFF
            if imm >= 0x8000: imm -= 0x10000
            return vram_base + (idx + 1 + imm) * 4
        return None

    hard_starts = (
        {vram_base}
        | (all_jals & set(range(vram_base, vram_end, 4)))
        | (STUB_ADDRS & set(range(vram_base, vram_end, 4)))
        | prologue_starts
    )

    # Remove any non-hard start that is inside the span of a branch
    changed = True
    while changed:
        changed = False
        sorted_starts = sorted(starts)
        to_remove = set()
        for fi, fstart in enumerate(sorted_starts):
            fend = sorted_starts[fi + 1] if fi + 1 < len(sorted_starts) else vram_end
            i0 = (fstart - vram_base) // 4
            i1 = (fend - vram_base) // 4
            for i in range(i0, i1):
                tgt = branch_target(i, words[i])
                if tgt is not None and vram_base <= tgt < vram_end:
                    lo, hi = (fstart, tgt) if tgt >= fstart else (tgt, fstart)
                    # Any start strictly in (lo, hi] that isn't a hard_start should be merged!
                    for s in sorted_starts:
                        if lo < s <= hi and s not in hard_starts:
                            to_remove.add(s)
                            changed = True
        if to_remove:
            starts -= to_remove

    # Detect switch jump tables in the segment's OWN rodata/data:
    # IMPORTANT: Cross-segment pointer tables (e.g. .seg_main_data pointing into .seg_menu)
    # are ALWAYS function-pointer callback tables (such as Championship Results/Awards!), NEVER switch jump tables!
    jtbl_targets = []
    cross_seg_callbacks = set()
    for dsec, drom, dsz, dvram, is_exec in SEGS:
        if is_exec:
            continue
        dn = dsz // 4
        dwords = struct.unpack(f">{dn}I", rom_bytes[drom:drom + dsz])
        is_same_seg_data = (
            (sec_name == ".seg_menu" and dsec == ".seg_menu_rodata") or
            (sec_name == ".seg_main" and dsec == ".seg_main_data")
        )
        if not is_same_seg_data:
            for dw in dwords:
                if vram_base <= dw < vram_end and (dw & 3) == 0:
                    i = (dw - vram_base) // 4
                    if i == 0 or words[i - 1] == 0 or (i >= 2 and words[i - 2] == 0x03E00008):
                        cross_seg_callbacks.add(dw)
            continue
        run = []
        for dw in dwords:
            if vram_base <= dw < vram_end and (dw & 3) == 0:
                run.append(dw)
            else:
                if len(run) >= 3:
                    jtbl_targets.append(run)
                run = []
        if len(run) >= 3:
            jtbl_targets.append(run)

    starts |= cross_seg_callbacks
    hard_starts |= cross_seg_callbacks

    for run in jtbl_targets:
        lo, hi = min(run), max(run)
        # Skip function-pointer callback tables (if any entry is a function prologue or JAL target)
        if any(x in hard_starts for x in run):
            continue
        if hi - lo < 0x3000:
            for s in list(starts):
                if lo <= s <= hi and s not in hard_starts:
                    starts.discard(s)

    # Post-pass: merge any fall-through split where a function does not end with a control-flow transfer
    # (e.g., delayed `addiu $sp` prologues like AdvanceLevel at 0x80050554, or `ctc1`+`nop` FPU hazards at 0x8032FFE8).
    def is_ctrl_terminator(w: int) -> bool:
        op = w >> 26
        if op == 2:  # j
            return True
        if op == 0 and (w & 0x3F) in (8, 13):  # jr / break
            return True
        if op in (4, 20):  # beq / beql with rs == rt (unconditional b)
            rs = (w >> 21) & 31
            rt = (w >> 16) & 31
            if rs == rt:
                return True
        return False

    jal_or_stub = (
        {vram_base}
        | (all_jals & set(range(vram_base, vram_end, 4)))
        | (STUB_ADDRS & set(range(vram_base, vram_end, 4)))
    )
    merged = True
    while merged:
        merged = False
        sorted_starts = sorted(starts)
        to_remove = set()
        for fi, fstart in enumerate(sorted_starts):
            if fi + 1 >= len(sorted_starts):
                continue
            fend = sorted_starts[fi + 1]
            if fstart in STUB_ADDRS or fend in jal_or_stub:
                continue
            i0 = (fstart - vram_base) // 4
            i1 = (fend - vram_base) // 4
            last = i1 - 1
            while last > i0 and words[last] == 0:
                last -= 1
            tail_start = max(i0, last - 2)
            if not any(is_ctrl_terminator(words[k]) for k in range(tail_start, last + 1)):
                to_remove.add(fend)
                merged = True
        if to_remove:
            starts -= to_remove

    sorted_starts = sorted(starts)
    funcs = []
    for fi, fstart in enumerate(sorted_starts):
        fend = sorted_starts[fi + 1] if fi + 1 < len(sorted_starts) else vram_end
        # Trim trailing zero nops beyond alignment only if there are lots, actually N64Recomp handles trailing nops fine,
        # just ensure size >= 4 and is multiple of 4
        sz = fend - fstart
        # Special case: if a function is in STUB_ADDRS, N64Recomp stubs it cleanly regardless of size,
        # and trimming trailing pure-0 padding at the very end is clean
        funcs.append((sec_name, fstart, sz))
    return funcs


def main():
    rom_bytes = ROM_PATH.read_bytes()
    assert len(rom_bytes) == 12582912

    RECOMP_DIR.mkdir(parents=True, exist_ok=True)
    (RECOMP_DIR / "recomp_out" / "functions").mkdir(parents=True, exist_ok=True)

    # 1. Build ELF
    elf_bytes = build_mips_elf(rom_bytes)
    elf_path = RECOMP_DIR / "cruisn_world.elf"
    elf_path.write_bytes(elf_bytes)
    print(f"Wrote {elf_path} ({len(elf_bytes)} bytes)")

    # 2. Collect ALL JAL targets + lui/addiu code references across both exec segments
    all_jals = set()
    all_code_refs = set()
    exec_ranges = [(vram, vram + sz) for _, _, sz, vram, ex in SEGS if ex]
    def in_exec(a: int) -> bool:
        return any(lo <= a < hi for lo, hi in exec_ranges)

    for sec_name, rom_start, size, vram_base, is_exec in SEGS:
        if not is_exec:
            continue
        n = size // 4
        words = struct.unpack(f">{n}I", rom_bytes[rom_start:rom_start + size])
        # Track recent LUI values per register to find lui+addiu function pointers
        lui_val = {}
        for i, w in enumerate(words):
            op = w >> 26
            if op == 3:  # JAL
                tgt = ((w & 0x03FFFFFF) << 2) | 0x80000000
                if in_exec(tgt):
                    all_jals.add(tgt)
            elif op == 0x0F:  # LUI rt, imm
                rt = (w >> 16) & 31
                lui_val[rt] = (w & 0xFFFF) << 16
            elif op == 0x09:  # ADDIU rt, rs, imm
                rs = (w >> 21) & 31
                rt = (w >> 16) & 31
                if rs in lui_val:
                    imm = w & 0xFFFF
                    if imm >= 0x8000: imm -= 0x10000
                    addr = (lui_val[rs] + imm) & 0xFFFFFFFF
                    if in_exec(addr):
                        all_code_refs.add(addr)
                if rt != rs:
                    lui_val.pop(rt, None)
            elif op == 0x0D:  # ORI rt, rs, imm
                rs = (w >> 21) & 31
                rt = (w >> 16) & 31
                if rs in lui_val:
                    addr = (lui_val[rs] | (w & 0xFFFF)) & 0xFFFFFFFF
                    if in_exec(addr):
                        all_code_refs.add(addr)
                if rt != rs:
                    lui_val.pop(rt, None)

    # Also collect function pointers from .data/.rodata
    for sec_name, rom_start, size, vram_base, is_exec in SEGS:
        if is_exec:
            continue
        n = size // 4
        words = struct.unpack(f">{n}I", rom_bytes[rom_start:rom_start + size])
        for w in words:
            if in_exec(w) and (w & 3) == 0:
                all_code_refs.add(w)

    print(f"Found {len(all_jals)} JAL targets and {len(all_code_refs)} code pointer refs")

    # 3. Discover functions in each executable segment
    all_funcs = []
    for sec_name, rom_start, size, vram_base, is_exec in SEGS:
        if not is_exec:
            continue
        funcs = discover_segment_functions(rom_bytes, sec_name, rom_start, size, vram_base, all_jals, all_code_refs)
        print(f"  {sec_name}: {len(funcs)} functions")
        all_funcs.extend(funcs)

    # 4. Generate recomp.toml
    # Automatically stub any function containing COP0 (mfc0/mtc0/tlb/eret) or CACHE instructions
    auto_stubs = set()
    seg_by_name = {s[0]: s for s in SEGS}
    for sec_name, vram, sz in all_funcs:
        _, srom, _, svram, _ = seg_by_name[sec_name]
        off = srom + (vram - svram)
        ws = struct.unpack(f">{sz//4}I", rom_bytes[off:off + sz])
        for w in ws:
            op = w >> 26
            if op == 0x10 or op == 0x2F:  # COP0 or CACHE
                auto_stubs.add(vram)
                break

    stub_names = ["seg_main_start", "seg_menu_start"]
    func_addr_set = {v for _, v, _ in all_funcs}
    combined_stubs = (STUB_ADDRS | auto_stubs) & func_addr_set
    for a in sorted(combined_stubs):
        stub_names.append(f"func_{a:08X}")
    print(f"Auto-stubbed {len(auto_stubs - STUB_ADDRS)} extra COP0/CACHE functions: {[hex(a) for a in sorted(auto_stubs - STUB_ADDRS)]}")

    lines = [
        '[input]',
        'elf_path = "cruisn_world.elf"',
        'rom_file_path = "cruisn_world.elf"',
        'output_func_path = "recomp_out/functions"',
        'use_absolute_symbols = true',
        '',
        '[patches]',
        'stubs = [',
    ]
    for s in stub_names:
        lines.append(f'    "{s}",')
    lines.append(']')
    lines.append('')

    for sec_name, vram, sz in all_funcs:
        lines.append('[[input.manual_funcs]]')
        lines.append(f'name = "func_{vram:08X}"')
        lines.append(f'section = "{sec_name}"')
        lines.append(f'vram = {vram}')
        lines.append(f'size = {sz}')
        lines.append('')

    toml_path = RECOMP_DIR / "recomp.toml"
    toml_path.write_text("\n".join(lines))
    print(f"Wrote {toml_path} ({len(all_funcs)} manual_funcs, {len(stub_names)} stubs)")

    # 5. Run N64Recomp!
    print(f"Running {N64RECOMP_BIN}...")
    res = subprocess.run([str(N64RECOMP_BIN), "recomp.toml"], cwd=RECOMP_DIR, capture_output=True, text=True, timeout=180)
    print(f"N64Recomp exited with code {res.returncode}")
    if res.stdout:
        print("--- STDOUT (first 80 lines) ---")
        print("\n".join(res.stdout.splitlines()[:80]))
    if res.stderr:
        print("--- STDERR (first 80 lines) ---")
        print("\n".join(res.stderr.splitlines()[:80]))
    (RECOMP_DIR / "n64recomp.log").write_text(res.stdout + "\n=== STDERR ===\n" + res.stderr)
    if res.returncode != 0:
        return res.returncode

    # 6. Post-process generated funcs_*.c:
    #    - Hoist `gpr jr_addend_XXXXXXXX = ...;` declarations to the top of each function so C++17 `goto`
    #      never crosses a variable initialization.
    #    - Replace `0 = MEM_...;` (dummy MIPS loads into $zero) with `(void)(MEM_...);`
    #    - Cast `&lo, &hi` in `DDIV(...)` to `(int64_t*)` for strict C++17
    import re
    fn_dir = RECOMP_DIR / "recomp_out" / "functions"
    jr_re = re.compile(r"^(\s*)gpr (jr_addend_[0-9A-Fa-f]+) = (.*)$")
    zero_assign_re = re.compile(r"^(\s*)0 = (.+);$")
    ddiv_re = re.compile(r"DDIV\((.+), &lo, &hi\);")
    fn_hdr_re = re.compile(r"^RECOMP_FUNC void (\w+)\(uint8_t\* rdram, recomp_context\* ctx\) \{$")
    stub_name_set = set(stub_names)
    hoisted_total = 0
    stripped_stubs = 0
    for cpath in sorted(fn_dir.glob("funcs_*.c")):
        lines_in = cpath.read_text().splitlines()
        out_lines = []
        i = 0
        while i < len(lines_in):
            mh = fn_hdr_re.match(lines_in[i])
            if mh:
                fname = mh.group(1)
                # Collect whole function until matching `}` or `;}` at col 0
                j = i + 1
                while j < len(lines_in) and lines_in[j] not in ("}", ";}"):
                    j += 1
                if fname in stub_name_set:
                    stripped_stubs += 1
                    i = j + 1
                    continue
                body = lines_in[i + 1:j]
                decls = []
                new_body = []
                for ln in body:
                    m = jr_re.match(ln)
                    if m:
                        indent, varname, rhs = m.groups()
                        if varname not in decls:
                            decls.append(varname)
                        new_body.append(f"{indent}{varname} = {rhs}")
                        hoisted_total += 1
                    else:
                        mz = zero_assign_re.match(ln)
                        if mz:
                            ln = f"{mz.group(1)}(void)({mz.group(2)});"
                        elif "DDIV(" in ln:
                            ln = ddiv_re.sub(r"DDIV(\1, (int64_t*)&lo, (int64_t*)&hi);", ln)
                        new_body.append(ln)
                out_lines.append(lines_in[i])
                for d in decls:
                    out_lines.append(f"    gpr {d} = 0;")
                out_lines.extend(new_body)
                if j < len(lines_in):
                    out_lines.append(lines_in[j])
                i = j + 1
            else:
                out_lines.append(lines_in[i])
                i += 1
        cpath.write_text("\n".join(out_lines) + "\n")
    print(f"Post-processed funcs_*.c: hoisted {hoisted_total} jr_addend decls, stripped {stripped_stubs} stub bodies for HLE")

    # 7. Generate lookup.cpp mapping EVERY function VRAM -> recomp_func_t*
    lookup_lines = [
        '#include "recomp.h"',
        '#include "funcs.h"',
        '#include <cstdio>',
        '#include <cstdint>',
        '#include <unordered_map>',
        '',
        'static void cw_missing_func(uint8_t* rdram, recomp_context* ctx) {',
        '    (void)rdram; (void)ctx;',
        '}',
        '',
        'static const std::unordered_map<uint32_t, recomp_func_t*>& get_func_map() {',
        '    static const std::unordered_map<uint32_t, recomp_func_t*> m = {',
    ]
    for _, vram, _ in sorted(all_funcs, key=lambda x: x[1]):
        lookup_lines.append(f'        {{ 0x{vram:08X}u, &func_{vram:08X} }},')
    lookup_lines.extend([
        '    };',
        '    return m;',
        '}',
        '',
        'extern "C" recomp_func_t* lookup_recomp_func(uint32_t vram) {',
        '    const auto& m = get_func_map();',
        '    auto it = m.find(vram);',
        '    if (it != m.end()) return it->second;',
        '    static int s_miss_logs = 0;',
        '    if (s_miss_logs < 64) {',
        '        std::fprintf(stderr, "[LOOKUP_FUNC] Unmapped indirect target 0x%08X\\n", vram);',
        '        std::fflush(stderr);',
        '        ++s_miss_logs;',
        '    }',
        '    return &cw_missing_func;',
        '}',
        '',
        'extern "C" void switch_error(const char* func, uint32_t vram, uint32_t jtbl) {',
        '    std::fprintf(stderr, "[SWITCH_ERROR] %s at 0x%08X (jtbl 0x%08X)\\n", func, vram, jtbl);',
        '    std::fflush(stderr);',
        '}',
        '',
        'extern "C" void do_break(uint32_t code) {',
        '    std::fprintf(stderr, "[MIPS_BREAK] code=%u\\n", code);',
        '    std::fflush(stderr);',
        '}',
        '',
        'extern "C" void recomp_syscall_handler(uint8_t* rdram, recomp_context* ctx, int32_t instruction_vram) {',
        '    (void)rdram; (void)ctx;',
        '    std::fprintf(stderr, "[SYSCALL] at 0x%08X\\n", (uint32_t)instruction_vram);',
        '    std::fflush(stderr);',
        '}',
        '',
    ])
    (fn_dir / "lookup.cpp").write_text("\n".join(lookup_lines))
    print(f"Wrote {fn_dir / 'lookup.cpp'} ({len(all_funcs)} entries)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
