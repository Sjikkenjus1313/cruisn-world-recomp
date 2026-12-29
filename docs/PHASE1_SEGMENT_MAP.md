# Cruis'n World (USA) — Phase 1 ROM & Segment Map

## ROM Identification
- **File:** `Cruis'n World (USA).z64` (12,582,912 bytes / `0xC00000`)
- **Title / ID / Rev:** `CRUIS'N WORLD` / `NCWE` / Rev `0`
- **SHA-256:** `5320594232f0c492a672464832425351bd06497c95fb243745e2493bc5df9c2c`
- **CIC:** `CIC-6106` (Header PC `0x804AD400` -> real boot PC `0x802AD400`)
- **Microcode:** `RSP Gfx ucode F3DEX fifo 2.04` (string at ROM `0x0A69D9`)
- **Audio:** `SSEQ` sequence bank at ROM `0x65CE5E` + `aspMain` (`0x80332630` / `0x803530C0`)

## Memory & Segment Layout (100% Uncompressed, Zero Overlapping Code Segments)
| Segment | ROM Range | Size | VRAM Range | Description |
|---|---|---|---|---|
| `.seg_main` (`.text`) | `0x001000..0x084DD0` | `0x083DD0` | `0x802AD400..0x803311D0` | Main resident game code + libultra + libaudio |
| `.seg_main_data` | `0x084DD0..0x0A6F80` | `0x0221B0` | `0x803311D0..0x80353380` | `rspboot`, `gspF3DEX_fifo`, `aspMain`, `.data`, `.rodata` |
| `.seg_main_bss` | *(zeroed by boot)* | `0x094760` | `0x80353380..0x803E7AE0` | Main BSS |
| Static Init DL | `0x0A6F80..0x0A7040` | `0x0000C0` | `0x803E7AE0..0x803E7BA0` | F3DEX init display list DMA'd by `mainproc` |
| `.seg_menu` (`.text`) | `0x0A7040..0x0BFE90` | `0x018E50` | `0x80050400..0x80069250` | Menu/frontend code overlay (loaded by `0x802E0098`) |
| `.seg_menu_rodata` | `0x0BFE90..0x0C12A0` | `0x001410` | `0x80069250..0x8006A660` | Menu strings, float constants, jump tables |

During racing (`0x80303180`), track spline/layout **data** (not code, table at `0x8034A450` stride `0x3C`) is DMA'd into `0x80050400`. All executable code in the entire ROM has unique non-overlapping VRAM addresses.

## Boot & Thread Architecture
- `0x802AD400`: Entrypoint — zeroes BSS `0x80353380..0x803E7AE0`, sets `sp = 0x80150400`, jumps to `0x802AD450`
- `0x802AD450`: `boot()` — calls `osViBlack(1)`, `osInitialize()`, creates & starts `idle` (`0x802AD4C0`)
- `0x802AD4C0`: `idle()` — starts PI manager, creates & starts `mainproc` (`0x802AD8C0`)
- `0x802AD8C0`: `mainproc()` — DMAs static DL, runs CIC checks, calls `osCreateScheduler` (`0x802FB3B0`), creates event thread (`0x802ADA1C`), calibrates VI (`0x802AD638`), initializes audio (`0x802AE694` -> thread `0x802ADFF0`), initializes controllers (`0x8031796C`), enters main game loop (`0x802E0A90`)
- `0x802AD560`: Synchronous ROM DMA helper (`dma_read(vram_dst, rom_src, size)`)
- `0x802AD6EC`: Submits `OSScTask` (type 1 GFX, F3DEX) to scheduler task queue
- `0x802E0098`: Loads `.seg_menu` overlay (`0x0A7040..0x0C12A0` -> `0x80050400`)

## CIC-6106 / Anti-Piracy Checks (11 bits checked at `0x802E0C2C..0x802E0D98` -> `0x803BDE2C`)
1. `0x802AD870`: SP IMEM[0] (`0xA4001000`) == `6104`
2. `0x802AD898`: SP DMEM[0] (`0xA4000000`) == `0xFFFFFFFF`
3. `0x802E83A0`: `*(0x80000310)` == `6104`
4. `0x802B2E70`: `*(0xA0000164)` == `0x01EC6021`
5. `0x8030EC30`: `*(0xA00002B8)` == `0x8941680C`
6. `0x802FE5D0`: `*(0xA0000234)` == `0xAD130004`
7. `0x802FA130`: `*(0xA00001BC)` == `0x8FBF001C`
8. `0x80313BF0`: PI MMIO read `0xB0000458`/`0xB000045C` (`0x0260`/`0xBCD5`)
9. `0x802FAAF0`: PI MMIO read `0xB0000710` (`0x926A`)
10. `0x802DC1D0`: PI MMIO read `0xB000052C` (`0xEE82`)
11. `0x802DBDF0`: PI DMA 16-byte ROM verification

## Identified Libultra OS Functions
- `0x80319590`: `osViBlack`
- `0x80319600`: `osInitialize`
- `0x80319890`: `osCreateThread`
- `0x803199E0`: `osStartThread`
- `0x80319B30`: `osCreatePiManager`
- `0x80319CC0`: `osSetThreadPri`
- `0x80319DA0`: `osInvalDCache`
- `0x80319E50`: `osPiStartDma`
- `0x80319F60`: `osRecvMesg`
- `0x8031A0A0`: `osGetTime`
- `0x8031A130`: `osWritebackDCacheAll`
- `0x8031A160`: `osSendMesg`
- `0x8031A2B0`: `osCreateMesgQueue`
- `0x8031A320`: `osAiSetFrequency`
- `0x8031A620`: `osAiSetNextBuffer`
- `0x8031A6D0`: `osAiGetLength`
- `0x8031EBF0`: `osWritebackDCache`
- `0x8031F660`: `osCreateViManager`
- `0x8031F9C0`: `osViSetMode`
- `0x8031FA30`: `osViSetSpecialFeatures`
- `0x8031FBF0`: `osSetEventMesg`
- `0x8031FC60`: `osViSetEvent`
- `0x8031FCD0`: `osSetIntMask`
- `0x8031FD70`: `osSpTaskYielded`
- `0x8031FDF0`: `osViGetCurrentFramebuffer`
- `0x8031FE30`: `osViGetNextFramebuffer`
- `0x8031FE70`: `osViSwapBuffer`
- `0x8031FFDC`: `osSpTaskLoad` / `osSpTaskStartGo`
- `0x8032016C`: `osSpTaskYield`
- `0x803201B0`: `osDpSetNextBuffer`
- `0x80320260`: `osJamMesg`
- `0x80320C20`: `osContStartReadData`
- `0x80320CAC`: `osContGetReadData`
- `0x80320E40`: `osEepromLongRead`
- `0x80320ED0`: `osEepromLongWrite`
- `0x80322FB0`: `osContInit`
- `0x803232F0`: `osEepromProbe`
- `0x80323390`: `__osDisableInt`
- `0x803233B0`: `__osRestoreInt`
- `0x80323540`: `osVirtualToPhysical`
- `0x80323EF0`: `osInvalICache`
- `0x80324D10`: `osGetCount`
