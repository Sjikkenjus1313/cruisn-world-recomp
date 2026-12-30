// SPDX-License-Identifier: GPL-2.0-or-later
// Cruis'n World (USA) HLE OS Layer (libultra VI/PI/SI/SP/DP/AI/Mesg/Thread/EEPROM/Timer + CIC + llcvt)
#include "os_hle.hpp"
#include "audio_out.hpp"
#include "f3dex2.hpp"
#include "gl_renderer.hpp"
#include "recomp.h"
#include "funcs.h"
extern "C" recomp_func_t* lookup_recomp_func(uint32_t vram);
extern "C" int cw_rsp_audio_process(uint8_t* rdram, uint32_t dl_phys, uint32_t dl_size);

extern "C" int32_t* section_addresses = nullptr;

extern "C" recomp_func_t* get_function(int32_t vram) {
    return lookup_recomp_func(static_cast<uint32_t>(vram));
}

#ifndef _WIN32
#include <execinfo.h>
#endif

extern "C" void pause_self(uint8_t* rdram) {
    (void)rdram;
    std::fprintf(stderr, "[HLE] pause_self() hit (infinite branch in guest)!\n");
#ifndef _WIN32
    void* bt[24];
    int n = backtrace(bt, 24);
    backtrace_symbols_fd(bt, n, 2);
#endif
    std::fflush(stderr);
    while (cw_hle::g_running.load(std::memory_order_acquire)) {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    std::exit(0);
}

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <fstream>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>

namespace cw_hle {

std::vector<uint8_t> g_rom_be;
InputState g_input;
std::atomic<bool> g_running{true};
std::atomic<uint64_t> g_gfx_frames{0};
std::atomic<bool> g_vi_black{true};
std::atomic<bool> g_autotest_fast{false};

static constexpr uint32_t kRdramMask = 0x007FFFFFu;
static uint8_t g_eeprom[512] = {};  // 4Kbit EEPROM (64 x 8-byte blocks)
static std::string g_eeprom_path = "cruisn_world.eep";

void set_eeprom_path(const std::string& path) {
    if (!path.empty()) g_eeprom_path = path;
}

static void load_eeprom_from_disk() {
    std::memset(g_eeprom, 0xFF, sizeof(g_eeprom));
    std::ifstream f(g_eeprom_path, std::ios::binary);
    if (f) {
        f.read(reinterpret_cast<char*>(g_eeprom), sizeof(g_eeprom));
        if (f.gcount() == static_cast<std::streamsize>(sizeof(g_eeprom))) {
            std::printf("[Save] Loaded EEPROM (%s, 512 bytes)\n", g_eeprom_path.c_str());
            std::fflush(stdout);
        }
    }
}

static void save_eeprom_to_disk() {
    if (g_autotest_fast.load(std::memory_order_relaxed)) return;
    std::ofstream f(g_eeprom_path, std::ios::binary | std::ios::trunc);
    if (f) {
        f.write(reinterpret_cast<const char*>(g_eeprom), sizeof(g_eeprom));
        f.flush();
    }
}

// Save-safe in-RAM Cruis'n World unlockables state:
//   0x803BF344 (u8)  = Florida unlocked (MenuInfo + 0x154)
//   0x803BF345 (u8)  = Moon unlocked    (MenuInfo + 0x155)
//   0x803BF346 (u8)  = Bonus Championship unlocked (MenuInfo + 0x156)
//   0x803BEE78 (u16) = All 13 Secret Vehicles bitmask (0x1FFF)
//   0x803BEE42 + p*8 (u8) = Max unlocked Power Level (0..4 => Power Level 1..5) for P1..P4
//   0x803BEE43 + p*8 (u8) = Low 2 bits: Paint Shop unlock (0=locked, 1=one-tone, 2=custom two-tone);
//                           Upper 6 bits (>> 2): Currently selected Power Level (0..4 => LV 1..5)
struct UnlockSafetyState {
    bool tracks_active = false;
    uint8_t real_florida = 0;
    uint8_t real_moon = 0;
    uint8_t real_bonus_champ = 0;

    bool cars_active = false;
    uint16_t real_secret_cars = 0;

    bool power_active = false;
    uint8_t real_max_power[4] = {};
    uint8_t real_paint_unlock[4] = {};
};
static UnlockSafetyState g_unlock_state;
static uint32_t g_cur_fb_vram = 0x80200000u;
static uint32_t g_next_fb_vram = 0x80200000u;
static uint32_t g_retrace_msg_vram = 0x807F0000u;  // Holds OSScMsg { .type = 1 }
static uint32_t g_sc_cmd_q_vram = 0;
static bool g_audio_started = false;
static bool g_in_audio_step = false;
static uint32_t g_audio_stack_sp = 0x80395380u;
static uint64_t g_audio_tasks_done = 0;

struct ThreadRec {
    uint32_t id = 0;
    uint32_t entry = 0;
    uint32_t arg = 0;
    uint32_t sp = 0;
    int32_t  pri = 0;
    bool     started = false;
};
static std::unordered_map<uint32_t, ThreadRec> g_threads;

// Native shadow message queue state synchronized with RDRAM OSMesgQueue struct!
// Libultra OSMesgQueue layout (24 bytes):
//   +0x00: OSThread* mtqueue
//   +0x04: OSThread* fullqueue
//   +0x08: s32 validCount
//   +0x0C: s32 first
//   +0x10: s32 msgCount
//   +0x14: OSMesg* msg
static inline uint32_t r_u32(uint8_t* rdram, uint32_t vram) {
    uint32_t p = vram & kRdramMask;
    return *reinterpret_cast<uint32_t*>(rdram + (p & ~3u));
}
static inline void w_u32(uint8_t* rdram, uint32_t vram, uint32_t val) {
    uint32_t p = vram & kRdramMask;
    *reinterpret_cast<uint32_t*>(rdram + (p & ~3u)) = val;
}
static inline uint16_t r_u16(uint8_t* rdram, uint32_t vram) {
    uint32_t p = vram & kRdramMask;
    return *reinterpret_cast<uint16_t*>(rdram + ((p ^ 2u) & (kRdramMask - 1u)));
}
static inline void w_u16(uint8_t* rdram, uint32_t vram, uint16_t val) {
    uint32_t p = vram & kRdramMask;
    *reinterpret_cast<uint16_t*>(rdram + ((p ^ 2u) & (kRdramMask - 1u))) = val;
}
static inline void w_u8(uint8_t* rdram, uint32_t vram, uint8_t val) {
    uint32_t p = vram & kRdramMask;
    rdram[p ^ 3u] = val;
}
static inline uint8_t r_u8(uint8_t* rdram, uint32_t vram) {
    uint32_t p = vram & kRdramMask;
    return rdram[p ^ 3u];
}

static void mq_init(uint8_t* rdram, uint32_t mq, uint32_t msg_buf, int32_t count) {
    if ((mq & 0xFF000000u) != 0x80000000u) return;
    w_u32(rdram, mq + 0x00, 0);
    w_u32(rdram, mq + 0x04, 0);
    w_u32(rdram, mq + 0x08, 0);
    w_u32(rdram, mq + 0x0C, 0);
    w_u32(rdram, mq + 0x10, static_cast<uint32_t>(count));
    w_u32(rdram, mq + 0x14, msg_buf);
}

static int32_t mq_push(uint8_t* rdram, uint32_t mq, uint32_t msg, bool front = false) {
    if ((mq & 0xFF000000u) != 0x80000000u) return -1;
    int32_t valid = static_cast<int32_t>(r_u32(rdram, mq + 0x08));
    int32_t first = static_cast<int32_t>(r_u32(rdram, mq + 0x0C));
    int32_t count = static_cast<int32_t>(r_u32(rdram, mq + 0x10));
    uint32_t buf  = r_u32(rdram, mq + 0x14);
    if (count <= 0 || valid >= count) return -1;
    int32_t slot = 0;
    if (front) {
        first = (first - 1 + count) % count;
        slot = first;
        w_u32(rdram, mq + 0x0C, static_cast<uint32_t>(first));
    } else {
        slot = (first + valid) % count;
    }
    if ((buf & 0xFF000000u) == 0x80000000u) {
        w_u32(rdram, buf + static_cast<uint32_t>(slot * 4), msg);
    }
    w_u32(rdram, mq + 0x08, static_cast<uint32_t>(valid + 1));
    return 0;
}

static int32_t mq_pop(uint8_t* rdram, uint32_t mq, uint32_t out_ptr) {
    if ((mq & 0xFF000000u) != 0x80000000u) return -1;
    int32_t valid = static_cast<int32_t>(r_u32(rdram, mq + 0x08));
    int32_t first = static_cast<int32_t>(r_u32(rdram, mq + 0x0C));
    int32_t count = static_cast<int32_t>(r_u32(rdram, mq + 0x10));
    uint32_t buf  = r_u32(rdram, mq + 0x14);
    if (count <= 0 || valid <= 0) return -1;
    uint32_t val = 0;
    if ((buf & 0xFF000000u) == 0x80000000u) {
        val = r_u32(rdram, buf + static_cast<uint32_t>(first * 4));
    }
    first = (first + 1) % count;
    w_u32(rdram, mq + 0x0C, static_cast<uint32_t>(first));
    w_u32(rdram, mq + 0x08, static_cast<uint32_t>(valid - 1));
    if ((out_ptr & 0xFF000000u) == 0x80000000u) {
        w_u32(rdram, out_ptr, val);
    }
    return 0;
}

// Steady monotonic N64 counter clock (46.875 MHz = 93.75 MHz / 2)
static const auto g_boot_time = std::chrono::steady_clock::now();
static uint64_t g_synthetic_ticks = 0;

static uint64_t get_os_time_ticks() {
    if (g_autotest_fast.load(std::memory_order_relaxed)) {
        g_synthetic_ticks += 781250ull;  // ~16.67ms per query in fast autotest
        return g_synthetic_ticks;
    }
    auto now = std::chrono::steady_clock::now();
    auto us = std::chrono::duration_cast<std::chrono::microseconds>(now - g_boot_time).count();
    return static_cast<uint64_t>(us) * 46875ull / 1000ull;
}

static auto g_last_retrace_tp = std::chrono::steady_clock::now();
static auto g_last_vi_tp = std::chrono::steady_clock::now();

// Run one synchronous 60 Hz iteration of Cruis'n World's audio_thread (0x802ADFF0):
// 1) Increments VI retrace counter 0x80333470
// 2) Calls func_802AE150 (drains 32-slot SFX queue 0x803D1650, updates music/SFX,
//    pushes previous PCM via osAiSetNextBuffer, runs alAudioFrame, submits M_AUDTASK)
// 3) Pops audio_done_q (0x80393360), calls func_802AE360, updates last_buf (0x80333490)
static void step_audio_tick(uint8_t* rdram) {
    if (g_in_audio_step) return;
    g_in_audio_step = true;

    uint32_t cur_vi = r_u32(rdram, 0x80333470u);
    w_u32(rdram, 0x80333470u, cur_vi + 1u);

    if (g_audio_started) {
        uint32_t frame_idx = r_u32(rdram, 0x80333480u);
        uint32_t cur_buf   = r_u32(rdram, 0x80393168u + (frame_idx % 3u) * 4u);
        uint32_t prev_buf  = r_u32(rdram, 0x80333490u);

        if ((cur_buf & 0xFF000000u) == 0x80000000u) {
            recomp_context actx{};
            actx.r29 = S32(g_audio_stack_sp);
            actx.r4  = S32(cur_buf);
            actx.r5  = S32(prev_buf);
            func_802AE150(rdram, &actx);

            if (actx.r2 != 0) {
                uint32_t done_msg = 0;
                // Pop done message from audio_done_q (0x80393360)
                if (mq_pop(rdram, 0x80393360u, 0x807F0020u) == 0) {
                    done_msg = r_u32(rdram, 0x807F0020u);
                }
                uint32_t last_buf = cur_buf;
                if ((done_msg & 0xFF000000u) == 0x80000000u) {
                    uint32_t ptr = r_u32(rdram, done_msg + 4u);
                    if ((ptr & 0xFF000000u) == 0x80000000u) last_buf = ptr;
                }
                recomp_context dctx{};
                dctx.r29 = S32(g_audio_stack_sp);
                dctx.r4  = S32(last_buf);
                func_802AE360(rdram, &dctx);
                w_u32(rdram, 0x80333490u, last_buf);
            }
        }
    }

    g_in_audio_step = false;
}

// Advance 60 Hz VI ticks based on wall clock (or 1 tick in fast autotest)
static void sync_vi_ticks(uint8_t* rdram, bool wait_for_next) {
    if (g_in_audio_step) return;
    if (g_autotest_fast.load(std::memory_order_relaxed)) {
        step_audio_tick(rdram);
        return;
    }
    auto now = std::chrono::steady_clock::now();
    auto elapsed_us = std::chrono::duration_cast<std::chrono::microseconds>(now - g_last_vi_tp).count();
    if (elapsed_us < 16667 && wait_for_next) {
        auto target = g_last_vi_tp + std::chrono::microseconds(16667);
        std::this_thread::sleep_until(target);
        now = std::chrono::steady_clock::now();
        elapsed_us = std::chrono::duration_cast<std::chrono::microseconds>(now - g_last_vi_tp).count();
    }
    if (elapsed_us >= 16667) {
        int ticks = static_cast<int>(elapsed_us / 16667);
        if (ticks > 3) {
            // Clamp catch-up after window drag / menu pause to prevent audio burst
            g_last_vi_tp = now;
            ticks = 1;
        } else {
            g_last_vi_tp += std::chrono::microseconds(static_cast<int64_t>(ticks) * 16667);
        }
        for (int i = 0; i < ticks; ++i) {
            step_audio_tick(rdram);
        }
    }
}

static void handle_audio_sc_task(uint8_t* rdram, uint32_t task_vram) {
    uint32_t dl_vram   = r_u32(rdram, task_vram + 0x40);
    uint32_t dl_size   = r_u32(rdram, task_vram + 0x44);
    uint32_t task_msgq = r_u32(rdram, task_vram + 0x50);
    uint32_t task_msg  = r_u32(rdram, task_vram + 0x54);

    if ((dl_vram & 0xFF000000u) == 0x80000000u && dl_size > 0) {
        int rc = cw_rsp_audio_process(rdram, dl_vram & kRdramMask, dl_size);
        uint64_t n = ++g_audio_tasks_done;
        if (rc != 0 || n == 1 || n == 60) {
            std::printf("[RSP Audio #%llu] dl=0x%08X sz=%u rc=%d\n",
                        (unsigned long long)n, dl_vram, dl_size, rc);
            std::fflush(stdout);
        }
    }
    if (task_msgq != 0) {
        mq_push(rdram, task_msgq, task_msg);
    }
}

void init_rdram_from_rom(uint8_t* rdram) {
    std::memset(rdram, 0, 0x00800000u);
    load_eeprom_from_disk();
    g_unlock_state = UnlockSafetyState{};

    // Copy boot segment ROM 0x001000..0x0A6F80 -> VRAM 0x802AD400 (byteswapped for N64Recomp RDRAM layout!)
    const uint32_t rom_start = 0x001000u;
    const uint32_t rom_size  = 0x0A5F80u;
    const uint32_t phys_base = 0x002AD400u;
    for (uint32_t i = 0; i < rom_size && (rom_start + i) < g_rom_be.size(); ++i) {
        rdram[(phys_base + i) ^ 3u] = g_rom_be[rom_start + i];
    }

    // Standard N64 IPL3 / OS boot globals in low RDRAM (0x80000300..0x8000031C)
    w_u32(rdram, 0x80000300u, 1u);           // osTvType = OS_TV_NTSC
    w_u32(rdram, 0x80000304u, 0u);           // osRomType = Cart
    w_u32(rdram, 0x80000308u, 0xB0000000u);  // osRomBase
    w_u32(rdram, 0x8000030Cu, 0u);           // osResetType = cold
    w_u32(rdram, 0x80000310u, 6104u);        // CIC-6106/6104 check value (checked by 0x802E83A0)
    w_u32(rdram, 0x80000314u, 0u);           // osVersion
    w_u32(rdram, 0x80000318u, 0x00400000u);  // osMemSize = 4 MiB

    // IPL3 leftover magic words verified by Cruis'n World's CIC-6106 checks (including .seg_menu 0x80050400!)
    w_u32(rdram, 0x80000164u, 0x01EC6021u);
    w_u32(rdram, 0x800001BCu, 0x8FBF001Cu);
    w_u32(rdram, 0x80000234u, 0xAD130004u);
    w_u32(rdram, 0x800002B8u, 0x8941680Cu);

    // Prepare a small static OSScMsg { type = 1 (OS_SC_RETRACE_MSG) } in high expansion RAM (0x807F0000)
    // (Never use 0x80000400 which overlaps the N64 framebuffer!)
    g_retrace_msg_vram = 0x807F0000u;
    w_u16(rdram, g_retrace_msg_vram, 1u);
}

void notify_shutdown() {
    g_running.store(false, std::memory_order_release);
}

static void restore_career_unlockables(uint8_t* rdram) {
    if (g_unlock_state.tracks_active) {
        w_u8(rdram, 0x803BF344u, g_unlock_state.real_florida);
        w_u8(rdram, 0x803BF345u, g_unlock_state.real_moon);
        w_u8(rdram, 0x803BF346u, g_unlock_state.real_bonus_champ);
        g_unlock_state.tracks_active = false;
    }
    if (g_unlock_state.cars_active) {
        w_u16(rdram, 0x803BEE78u, g_unlock_state.real_secret_cars);
        g_unlock_state.cars_active = false;
    }
    if (g_unlock_state.power_active) {
        for (int p = 0; p < 4; ++p) {
            uint32_t addr_max = 0x803BEE42u + static_cast<uint32_t>(p * 8);
            uint32_t addr_cur = 0x803BEE43u + static_cast<uint32_t>(p * 8);
            w_u8(rdram, addr_max, g_unlock_state.real_max_power[p]);
            uint8_t cur = r_u8(rdram, addr_cur);
            uint8_t sel_lv = std::min<uint8_t>(static_cast<uint8_t>(cur >> 2), g_unlock_state.real_max_power[p]);
            w_u8(rdram, addr_cur, static_cast<uint8_t>((sel_lv << 2) | (g_unlock_state.real_paint_unlock[p] & 0x03u)));
        }
        g_unlock_state.power_active = false;
    }
}

static void sync_cruisn_world_unlockables(uint8_t* rdram, uint32_t overlay_seg) {
    // Only apply temporary unlock overrides while in menus (overlay_seg == 3);
    // keep real career bytes untouched during racing & before EEPROM saves!
    const bool in_menu = (overlay_seg == 3u);
    const bool want_tracks = in_menu && qol::g_settings.unlock_tracks;
    const bool want_cars   = in_menu && qol::g_settings.unlock_secret_cars;
    const bool want_power  = in_menu && qol::g_settings.unlock_upgrades;

    if (want_tracks) {
        if (!g_unlock_state.tracks_active) {
            g_unlock_state.real_florida     = r_u8(rdram, 0x803BF344u);
            g_unlock_state.real_moon        = r_u8(rdram, 0x803BF345u);
            g_unlock_state.real_bonus_champ = r_u8(rdram, 0x803BF346u);
            g_unlock_state.tracks_active = true;
        }
        w_u8(rdram, 0x803BF344u, 1u);
        w_u8(rdram, 0x803BF345u, 1u);
        w_u8(rdram, 0x803BF346u, 1u);
    } else if (g_unlock_state.tracks_active) {
        w_u8(rdram, 0x803BF344u, g_unlock_state.real_florida);
        w_u8(rdram, 0x803BF345u, g_unlock_state.real_moon);
        w_u8(rdram, 0x803BF346u, g_unlock_state.real_bonus_champ);
        g_unlock_state.tracks_active = false;
    }

    if (want_cars) {
        if (!g_unlock_state.cars_active) {
            g_unlock_state.real_secret_cars = r_u16(rdram, 0x803BEE78u);
            g_unlock_state.cars_active = true;
        }
        w_u16(rdram, 0x803BEE78u, static_cast<uint16_t>(g_unlock_state.real_secret_cars | 0x1FFFu));
    } else if (g_unlock_state.cars_active) {
        w_u16(rdram, 0x803BEE78u, g_unlock_state.real_secret_cars);
        g_unlock_state.cars_active = false;
    }

    if (want_power) {
        if (!g_unlock_state.power_active) {
            for (int p = 0; p < 4; ++p) {
                g_unlock_state.real_max_power[p]    = r_u8(rdram, 0x803BEE42u + static_cast<uint32_t>(p * 8));
                g_unlock_state.real_paint_unlock[p] = static_cast<uint8_t>(r_u8(rdram, 0x803BEE43u + static_cast<uint32_t>(p * 8)) & 0x03u);
            }
            g_unlock_state.power_active = true;
        }
        for (int p = 0; p < 4; ++p) {
            uint32_t addr_max = 0x803BEE42u + static_cast<uint32_t>(p * 8);
            uint32_t addr_cur = 0x803BEE43u + static_cast<uint32_t>(p * 8);
            w_u8(rdram, addr_max, 4u);  // Power Level 5 (max)
            // Unlock Custom Two-Tone Paint Shop (low 2 bits = 2) while preserving selected Power Level (upper 6 bits)
            uint8_t cur = r_u8(rdram, addr_cur);
            w_u8(rdram, addr_cur, static_cast<uint8_t>((cur & 0xFCu) | 0x02u));
        }
    } else if (g_unlock_state.power_active) {
        for (int p = 0; p < 4; ++p) {
            uint32_t addr_max = 0x803BEE42u + static_cast<uint32_t>(p * 8);
            uint32_t addr_cur = 0x803BEE43u + static_cast<uint32_t>(p * 8);
            w_u8(rdram, addr_max, g_unlock_state.real_max_power[p]);
            uint8_t cur = r_u8(rdram, addr_cur);
            // When entering a race (!in_menu), preserve chosen Power Level (upper 6 bits) so it takes effect on track;
            // when toggling upgrades OFF in the menu, clamp back to real career max power.
            uint8_t sel_lv = in_menu
                ? std::min<uint8_t>(static_cast<uint8_t>(cur >> 2), g_unlock_state.real_max_power[p])
                : static_cast<uint8_t>(cur >> 2);
            w_u8(rdram, addr_cur, static_cast<uint8_t>((sel_lv << 2) | (g_unlock_state.real_paint_unlock[p] & 0x03u)));
        }
        g_unlock_state.power_active = false;
    }
}

static void handle_gfx_sc_task(uint8_t* rdram, uint32_t task_vram) {
    uint32_t fb_vram = r_u32(rdram, task_vram + 0x0C);
    uint32_t dl_vram = r_u32(rdram, task_vram + 0x40);
    uint32_t dl_size = r_u32(rdram, task_vram + 0x44);

    if (fb_vram != 0) {
        g_cur_fb_vram = fb_vram;
        g_next_fb_vram = fb_vram;
    }

    // Menu overlay pointer at 0x80343C2C: non-zero when .seg_menu is loaded, 0 during racing!
    uint32_t menu_ov_ptr = r_u32(rdram, 0x80343C2Cu);
    uint32_t overlay_seg = (menu_ov_ptr == 0) ? 2u : 3u;

    sync_cruisn_world_unlockables(rdram, overlay_seg);

    if ((dl_vram & 0xFF000000u) == 0x80000000u) {
        f3dex2::g_state.execute_dl(rdram, dl_vram, overlay_seg, 0);
        glr::g_bridge.commit_scene();
    }

    uint64_t fnum = g_gfx_frames.fetch_add(1, std::memory_order_relaxed) + 1;
    if (fnum <= 10 || (fnum % 120) == 0) {
        std::printf("[GFX Frame #%llu] dl=0x%08X sz=%u fb=0x%08X seg=%u tris=%u rects=%u mvps=%zu cmds=%zu\n",
                    (unsigned long long)fnum, dl_vram, dl_size, fb_vram, overlay_seg,
                    f3dex2::g_state.tri_count, f3dex2::g_state.rect_count,
                    glr::g_bridge.prev_mvps.size(),
                    glr::g_bridge.published ? glr::g_bridge.published->cmds.size() : 0);
        std::fflush(stdout);
    }

    // Immediately notify main loop's gfx_done_q (0x80360778) just like event_thread (0x802ADA1C) would!
    mq_push(rdram, 0x80360778u, 0u);
}

}  // namespace cw_hle

using namespace cw_hle;

// ============================================================================
// Segment marker stubs
// ============================================================================
RECOMP_FUNC void seg_main_start(uint8_t* rdram, recomp_context* ctx) { (void)rdram; (void)ctx; }
RECOMP_FUNC void seg_menu_start(uint8_t* rdram, recomp_context* ctx) { (void)rdram; (void)ctx; }

// ============================================================================
// CIC-6106 / Anti-Piracy Hardware Checks (all return 1 = authentic ROM)
// ============================================================================
#define RETURN_ONE_STUB(fn) \
    RECOMP_FUNC void fn(uint8_t* rdram, recomp_context* ctx) { (void)rdram; ctx->r2 = 1; }

RETURN_ONE_STUB(func_802AD870)
RETURN_ONE_STUB(func_802AD898)
RETURN_ONE_STUB(func_802B2E70)
RETURN_ONE_STUB(func_802DBDF0)
RETURN_ONE_STUB(func_802DC1D0)
RETURN_ONE_STUB(func_802E83A0)
RETURN_ONE_STUB(func_802FA130)
RETURN_ONE_STUB(func_802FAAF0)
RETURN_ONE_STUB(func_802FE5D0)
RETURN_ONE_STUB(func_8030EC30)
RETURN_ONE_STUB(func_80313BF0)

// ============================================================================
// SGI IDO llcvt.s 64-bit float/double <-> int64/uint64 helpers
// ============================================================================
RECOMP_FUNC void func_8031DA30(uint8_t* rdram, recomp_context* ctx) {  // __d_to_ll
    (void)rdram;
    int64_t v = static_cast<int64_t>(ctx->f12.d);
    ctx->r2 = S32(static_cast<uint32_t>(static_cast<uint64_t>(v) >> 32));
    ctx->r3 = S32(static_cast<uint32_t>(static_cast<uint64_t>(v) & 0xFFFFFFFFu));
}
RECOMP_FUNC void func_8031DA4C(uint8_t* rdram, recomp_context* ctx) {  // __f_to_ll
    (void)rdram;
    int64_t v = static_cast<int64_t>(ctx->f12.fl);
    ctx->r2 = S32(static_cast<uint32_t>(static_cast<uint64_t>(v) >> 32));
    ctx->r3 = S32(static_cast<uint32_t>(static_cast<uint64_t>(v) & 0xFFFFFFFFu));
}
RECOMP_FUNC void func_8031DA68(uint8_t* rdram, recomp_context* ctx) {  // __d_to_ull
    (void)rdram;
    uint64_t v = static_cast<uint64_t>(ctx->f12.d);
    ctx->r2 = S32(static_cast<uint32_t>(v >> 32));
    ctx->r3 = S32(static_cast<uint32_t>(v & 0xFFFFFFFFu));
}
RECOMP_FUNC void func_8031DB08(uint8_t* rdram, recomp_context* ctx) {  // __f_to_ull
    (void)rdram;
    uint64_t v = static_cast<uint64_t>(ctx->f12.fl);
    ctx->r2 = S32(static_cast<uint32_t>(v >> 32));
    ctx->r3 = S32(static_cast<uint32_t>(v & 0xFFFFFFFFu));
}
RECOMP_FUNC void func_8031DBA4(uint8_t* rdram, recomp_context* ctx) {  // __ll_to_d
    (void)rdram;
    int64_t v = static_cast<int64_t>((static_cast<uint64_t>(static_cast<uint32_t>(ctx->r4)) << 32) |
                                      static_cast<uint32_t>(ctx->r5));
    ctx->f0.d = static_cast<double>(v);
}
RECOMP_FUNC void func_8031DBBC(uint8_t* rdram, recomp_context* ctx) {  // __ll_to_f
    (void)rdram;
    int64_t v = static_cast<int64_t>((static_cast<uint64_t>(static_cast<uint32_t>(ctx->r4)) << 32) |
                                      static_cast<uint32_t>(ctx->r5));
    ctx->f0.fl = static_cast<float>(v);
}
RECOMP_FUNC void func_8031DBD4(uint8_t* rdram, recomp_context* ctx) {  // __ull_to_d
    (void)rdram;
    uint64_t v = (static_cast<uint64_t>(static_cast<uint32_t>(ctx->r4)) << 32) |
                  static_cast<uint32_t>(ctx->r5);
    ctx->f0.d = static_cast<double>(v);
}
RECOMP_FUNC void func_8031DC08(uint8_t* rdram, recomp_context* ctx) {  // __ull_to_f
    (void)rdram;
    uint64_t v = (static_cast<uint64_t>(static_cast<uint32_t>(ctx->r4)) << 32) |
                  static_cast<uint32_t>(ctx->r5);
    ctx->f0.fl = static_cast<float>(v);
}

// ============================================================================
// Core Libultra OS HLE
// ============================================================================
RECOMP_FUNC void func_80319590(uint8_t* rdram, recomp_context* ctx) {  // osViBlack(u8 active)
    (void)rdram;
    g_vi_black.store((ctx->r4 & 0xFF) != 0, std::memory_order_relaxed);
}

RECOMP_FUNC void func_80319600(uint8_t* rdram, recomp_context* ctx) {  // osInitialize()
    (void)rdram; (void)ctx;
    std::printf("[HLE] osInitialize()\n");
    std::fflush(stdout);
}

RECOMP_FUNC void func_80319890(uint8_t* rdram, recomp_context* ctx) {  // osCreateThread
    uint32_t t_vram = static_cast<uint32_t>(ctx->r4);
    uint32_t id     = static_cast<uint32_t>(ctx->r5);
    uint32_t entry  = static_cast<uint32_t>(ctx->r6);
    uint32_t arg    = static_cast<uint32_t>(ctx->r7);
    uint32_t sp     = r_u32(rdram, static_cast<uint32_t>(ctx->r29) + 16u);
    int32_t  pri    = static_cast<int32_t>(r_u32(rdram, static_cast<uint32_t>(ctx->r29) + 20u));
    g_threads[t_vram] = ThreadRec{id, entry, arg, sp, pri, false};
    std::printf("[HLE] osCreateThread(t=0x%08X id=%u entry=0x%08X sp=0x%08X pri=%d)\n",
                t_vram, id, entry, sp, pri);
    std::fflush(stdout);
}

RECOMP_FUNC void func_803199E0(uint8_t* rdram, recomp_context* ctx) {  // osStartThread
    uint32_t t_vram = static_cast<uint32_t>(ctx->r4);
    auto it = g_threads.find(t_vram);
    if (it == g_threads.end() || it->second.started) return;
    it->second.started = true;
    uint32_t entry = it->second.entry;
    std::printf("[HLE] osStartThread(t=0x%08X entry=0x%08X)\n", t_vram, entry);
    std::fflush(stdout);

    // Run boot chain synchronously: boot(0x802AD450) -> idle(0x802AD4C0) -> mainproc(0x802AD8C0)
    // Audio thread (0x802ADFF0) is stepped synchronously at 60 Hz VI boundaries to avoid RDRAM data races!
    if (entry == 0x802ADFF0u) {
        g_audio_started = true;
        if (it->second.sp >= 0x80001000u && it->second.sp < 0x80800000u) {
            g_audio_stack_sp = it->second.sp - 0x60u;
        }
        g_last_vi_tp = std::chrono::steady_clock::now();
        return;
    }
    if (entry == 0x802AD4C0u || entry == 0x802AD8C0u) {
        recomp_context child{};
        child.r29 = S32(it->second.sp);
        child.r4  = S32(it->second.arg);
        recomp_func_t* fn = lookup_recomp_func(entry);
        if (fn) fn(rdram, &child);
    }
}

RECOMP_FUNC void func_80319B30(uint8_t* rdram, recomp_context* ctx) {  // osCreatePiManager
    (void)rdram; (void)ctx;
}
RECOMP_FUNC void func_80319CC0(uint8_t* rdram, recomp_context* ctx) {  // osSetThreadPri
    (void)rdram; (void)ctx;
}
RECOMP_FUNC void func_80319DA0(uint8_t* rdram, recomp_context* ctx) {  // osInvalDCache
    (void)rdram; (void)ctx;
}

RECOMP_FUNC void func_80319E50(uint8_t* rdram, recomp_context* ctx) {  // osPiStartDma
    // s32 osPiStartDma(OSIoMesg *mb, s32 priority, s32 direction, u32 devAddr, void *vAddr, u32 nbytes, OSMesgQueue *mq)
    uint32_t mb_vram = static_cast<uint32_t>(ctx->r4);
    uint32_t dir     = static_cast<uint32_t>(ctx->r6);
    uint32_t rom_off = static_cast<uint32_t>(ctx->r7) & 0x0FFFFFFFu;
    uint32_t dst_vram = r_u32(rdram, static_cast<uint32_t>(ctx->r29) + 16u);
    uint32_t nbytes   = r_u32(rdram, static_cast<uint32_t>(ctx->r29) + 20u);
    uint32_t mq_vram  = r_u32(rdram, static_cast<uint32_t>(ctx->r29) + 24u);

    if (dir == 0 && nbytes > 0) {  // OS_READ (ROM -> RDRAM)
        uint32_t phys = dst_vram & kRdramMask;
        for (uint32_t i = 0; i < nbytes; ++i) {
            if (rom_off + i < g_rom_be.size() && phys + i < 0x00800000u) {
                rdram[(phys + i) ^ 3u] = g_rom_be[rom_off + i];
            }
        }
        static int s_dma_logs = 0;
        if (s_dma_logs < 16) {
            ++s_dma_logs;
            std::printf("[HLE DMA #%d] ROM 0x%06X -> VRAM 0x%08X (0x%X bytes)\n",
                        s_dma_logs, rom_off, dst_vram, nbytes);
            std::fflush(stdout);
        }
    }
    if (mq_vram != 0) {
        mq_push(rdram, mq_vram, mb_vram);
    }
    ctx->r2 = 0;
}

// Helper: pause game loop while Settings/Unlockables/About menu is open,
// while allowing the in-game Music Player (Playable Album Jukebox) to run authentic N64 SSEQ audio live!
static void pause_menu_with_jukebox(uint8_t* rdram) {
    cw_audio::output().set_paused(true);
    bool jukebox_took_over = false;
    bool audio_unpaused = false;
    uint32_t saved_song = 0xFFFFFFFFu;
    uint16_t saved_vol = 0x7FFFu;
    int cur_track_idx = -1;
    uint32_t cur_dur_ms = 135000u;
    auto track_start_tp = std::chrono::steady_clock::now();
    auto next_tick = std::chrono::steady_clock::now();

    auto call_music_fn = [&](void (*fn)(uint8_t*, recomp_context*), uint32_t arg0) {
        if (!g_audio_started) return;
        recomp_context mctx{};
        mctx.r29 = S32(g_audio_stack_sp);
        mctx.r4  = S32(arg0);
        fn(rdram, &mctx);
    };

    auto start_track = [&](int track_id, bool is_auto_advance) {
        if (!g_audio_started) return;
        track_id = std::clamp(track_id, 0, qol::kJukeboxTrackCount - 1);
        if (!jukebox_took_over) {
            saved_song = r_u32(rdram, 0x803956D8u);
            saved_vol  = r_u16(rdram, 0x803956DCu);
            jukebox_took_over = true;
        }
        call_music_fn(func_803003E0, 0);        // Stop current song
        call_music_fn(func_80300448, 0x7FFFu);  // Ensure full music volume
        call_music_fn(func_80300374, static_cast<uint32_t>(track_id));  // Start authentic SSEQ track!
        cur_track_idx = track_id;
        cur_dur_ms = qol::JukeboxState::effective_track_duration_ms(track_id);
        track_start_tp = std::chrono::steady_clock::now();
        qol::g_jukebox.playing_idx.store(track_id, std::memory_order_relaxed);
        qol::g_jukebox.duration_ms.store(cur_dur_ms, std::memory_order_relaxed);
        qol::g_jukebox.elapsed_ms.store(0u, std::memory_order_relaxed);
        qol::g_jukebox.playing.store(true, std::memory_order_relaxed);
        if (is_auto_advance) {
            qol::g_jukebox.auto_sync_idx.store(track_id, std::memory_order_release);
        }
        if (!audio_unpaused) {
            cw_audio::output().set_paused(false);
            audio_unpaused = true;
            next_tick = std::chrono::steady_clock::now();
        }
        std::printf("[Jukebox] %s #%02d: %s (dur=%us, mode=%s)\n",
                    is_auto_advance ? "Auto-Next" : "Playing",
                    track_id + 1, qol::kJukeboxTracks[track_id].title,
                    cur_dur_ms / 1000u,
                    qol::g_jukebox.album_mode.load(std::memory_order_relaxed) ? "ALBUM" : "REPEAT");
        std::fflush(stdout);
    };

    while (qol::g_menu_open.load(std::memory_order_acquire) && g_running.load(std::memory_order_acquire)) {
        const bool jb_open = qol::g_jukebox.active.load(std::memory_order_acquire);
        if (!jb_open) {
            if (audio_unpaused) {
                if (jukebox_took_over && qol::g_jukebox.playing.load(std::memory_order_relaxed)) {
                    call_music_fn(func_803003E0, 0);
                    qol::g_jukebox.playing.store(false, std::memory_order_relaxed);
                    qol::g_jukebox.playing_idx.store(-1, std::memory_order_relaxed);
                    qol::g_jukebox.elapsed_ms.store(0u, std::memory_order_relaxed);
                }
                cur_track_idx = -1;
                cw_audio::output().set_paused(true);
                audio_unpaused = false;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(8));
            continue;
        }

        int cmd = qol::g_jukebox.pending_cmd.exchange(0, std::memory_order_acq_rel);
        if (cmd == 1 && g_audio_started) {
            start_track(qol::g_jukebox.pending_track.load(std::memory_order_relaxed), false);
        } else if (cmd == 2 && g_audio_started) {
            call_music_fn(func_803003E0, 0);
            qol::g_jukebox.playing.store(false, std::memory_order_relaxed);
            qol::g_jukebox.playing_idx.store(-1, std::memory_order_relaxed);
            qol::g_jukebox.elapsed_ms.store(0u, std::memory_order_relaxed);
            cur_track_idx = -1;
        }

        if (audio_unpaused && g_audio_started) {
            auto now = std::chrono::steady_clock::now();
            if (cur_track_idx >= 0 && qol::g_jukebox.playing.load(std::memory_order_relaxed)) {
                uint32_t el_ms = static_cast<uint32_t>(
                    std::chrono::duration_cast<std::chrono::milliseconds>(now - track_start_tp).count());
                qol::g_jukebox.elapsed_ms.store(el_ms, std::memory_order_relaxed);
                if (el_ms >= cur_dur_ms) {
                    if (qol::g_jukebox.album_mode.load(std::memory_order_relaxed)) {
                        int next_idx = (cur_track_idx + 1) % qol::kJukeboxTrackCount;
                        start_track(next_idx, true);
                    } else {
                        track_start_tp = now;
                        qol::g_jukebox.elapsed_ms.store(0u, std::memory_order_relaxed);
                    }
                }
            }
            if (now >= next_tick) {
                step_audio_tick(rdram);
                next_tick += std::chrono::microseconds(16667);
                if (now - next_tick > std::chrono::milliseconds(60)) {
                    next_tick = now + std::chrono::microseconds(16667);
                }
            } else {
                std::this_thread::sleep_for(std::chrono::milliseconds(2));
            }
        } else {
            std::this_thread::sleep_for(std::chrono::milliseconds(8));
        }
    }

    if (!g_running.load(std::memory_order_acquire)) std::exit(0);

    if (jukebox_took_over && g_audio_started) {
        call_music_fn(func_803003E0, 0);
        call_music_fn(func_80300448, saved_vol > 0 ? saved_vol : 0x7FFFu);
        if (saved_song < 14u) {
            call_music_fn(func_80300374, saved_song);
        }
        qol::g_jukebox.playing.store(false, std::memory_order_relaxed);
        qol::g_jukebox.playing_idx.store(-1, std::memory_order_relaxed);
        qol::g_jukebox.elapsed_ms.store(0u, std::memory_order_relaxed);
    }

    g_last_vi_tp = std::chrono::steady_clock::now();
    g_last_retrace_tp = g_last_vi_tp;
    cw_audio::output().set_paused(false);
}

RECOMP_FUNC void func_80319F60(uint8_t* rdram, recomp_context* ctx) {  // osRecvMesg(mq, msg, flag)
    uint32_t mq_vram  = static_cast<uint32_t>(ctx->r4);
    uint32_t msg_out  = static_cast<uint32_t>(ctx->r5);
    int32_t  flag     = static_cast<int32_t>(ctx->r6);

    if (!g_running.load(std::memory_order_acquire)) {
        std::exit(0);
    }

    // Try popping already-queued message first
    if (mq_pop(rdram, mq_vram, msg_out) == 0) {
        ctx->r2 = 0;
        return;
    }

    if (flag == 0) {  // OS_MESG_NOBLOCK
        ctx->r2 = S32(-1);
        return;
    }

    // OS_MESG_BLOCK on empty queue:
    // Retrace queue (0x80360790) -> pace frame smoothly at 60 Hz, step audio, & deliver OS_SC_RETRACE_MSG!
    if (mq_vram == 0x80360790u) {
        if (qol::g_menu_open.load(std::memory_order_acquire)) {
            pause_menu_with_jukebox(rdram);
        }

        sync_vi_ticks(rdram, true);

        if ((msg_out & 0xFF000000u) == 0x80000000u) {
            w_u32(rdram, msg_out, g_retrace_msg_vram);
        }
        ctx->r2 = 0;
        return;
    }

    // Any other blocking queue (e.g. gfx_done_q 0x80360778 or SI/PI done queue) -> deliver 0
    if ((msg_out & 0xFF000000u) == 0x80000000u) {
        w_u32(rdram, msg_out, 0u);
    }
    ctx->r2 = 0;
}

RECOMP_FUNC void func_8031A0A0(uint8_t* rdram, recomp_context* ctx) {  // osGetTime() -> u64 (v0=hi, v1=lo)
    // Pause loop & audio if settings menu is open while game is in a VI wait loop
    if (!g_in_audio_step && qol::g_menu_open.load(std::memory_order_acquire)) {
        pause_menu_with_jukebox(rdram);
    }

    // Advance 60 Hz VI ticks (and audio frame!) cleanly without busy-spinning 100% CPU
    if (!g_in_audio_step) {
        if (g_autotest_fast.load(std::memory_order_relaxed)) {
            sync_vi_ticks(rdram, false);
        } else {
            uint32_t before_vi = r_u32(rdram, 0x80333470u);
            sync_vi_ticks(rdram, false);
            if (r_u32(rdram, 0x80333470u) == before_vi) {
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
                sync_vi_ticks(rdram, false);
            }
        }
    }
    uint64_t t = get_os_time_ticks();
    ctx->r2 = S32(static_cast<uint32_t>(t >> 32));
    ctx->r3 = S32(static_cast<uint32_t>(t & 0xFFFFFFFFu));
}

RECOMP_FUNC void func_8031A130(uint8_t* rdram, recomp_context* ctx) {  // osWritebackDCacheAll
    (void)rdram; (void)ctx;
}

RECOMP_FUNC void func_8031A160(uint8_t* rdram, recomp_context* ctx) {  // osSendMesg(mq, msg, flag)
    uint32_t mq_vram  = static_cast<uint32_t>(ctx->r4);
    uint32_t msg_vram = static_cast<uint32_t>(ctx->r5);

    // Check if this is a Scheduler task submission (OSScTask at msg_vram)
    if ((msg_vram & 0xFF000000u) == 0x80000000u && (mq_vram == g_sc_cmd_q_vram || g_sc_cmd_q_vram == 0)) {
        uint32_t task_type = r_u32(rdram, msg_vram + 0x10);
        uint32_t task_msgq = r_u32(rdram, msg_vram + 0x50);
        if (task_type == 1u && task_msgq == 0x803607A8u) {
            g_sc_cmd_q_vram = mq_vram;
            handle_gfx_sc_task(rdram, msg_vram);
            ctx->r2 = 0;
            return;
        }
        if (task_type == 2u && (task_msgq == 0x80393360u || mq_vram == g_sc_cmd_q_vram)) {
            g_sc_cmd_q_vram = mq_vram;
            handle_audio_sc_task(rdram, msg_vram);
            ctx->r2 = 0;
            return;
        }
    }

    ctx->r2 = S32(mq_push(rdram, mq_vram, msg_vram, false));
}

RECOMP_FUNC void func_8031A2B0(uint8_t* rdram, recomp_context* ctx) {  // osCreateMesgQueue
    mq_init(rdram, static_cast<uint32_t>(ctx->r4), static_cast<uint32_t>(ctx->r5), static_cast<int32_t>(ctx->r6));
}

RECOMP_FUNC void func_8031A320(uint8_t* rdram, recomp_context* ctx) {  // osAiSetFrequency
    (void)rdram;
    uint32_t req = static_cast<uint32_t>(ctx->r4);
    if (req < 8000u || req > 48000u) req = 22050u;
    // Authentic N64 NTSC VI DAC clock quantization (48,681,812 Hz)
    uint32_t dac_rate = static_cast<uint32_t>(48681812.0 / static_cast<double>(req) + 0.5);
    if (dac_rate < 132u) dac_rate = 132u;
    uint32_t actual = 48681812u / dac_rate;
    std::printf("[HLE] osAiSetFrequency(req=%u) -> actual=%u Hz\n", req, actual);
    std::fflush(stdout);
    cw_audio::output().open(actual);
    ctx->r2 = S32(actual);
}
RECOMP_FUNC void func_8031A620(uint8_t* rdram, recomp_context* ctx) {  // osAiSetNextBuffer
    uint32_t vram   = static_cast<uint32_t>(ctx->r4);
    uint32_t nbytes = static_cast<uint32_t>(ctx->r5);
    if ((vram & 0xFF000000u) == 0x80000000u && nbytes >= 4u) {
        cw_audio::output().push_n64_rdram_pcm(rdram, vram & kRdramMask, nbytes);
    }
    ctx->r2 = 0;
}
RECOMP_FUNC void func_8031A6D0(uint8_t* rdram, recomp_context* ctx) {  // osAiGetLength
    // Adaptive N64 AI DMA remaining-bytes estimate so func_802AE150 stays locked to nominal frame_samples
    uint32_t extra = r_u32(rdram, 0x80395434u);
    uint32_t frame_s = r_u32(rdram, 0x803953F8u);
    if (frame_s < 64u || frame_s > 2048u) frame_s = 368u;
    uint32_t q_bytes = cw_audio::output().queued_bytes();
    uint32_t target_q = frame_s * 4u * 4u;  // ~66 ms target queue depth
    uint32_t rem_samples = extra + 16u;
    if (q_bytes > target_q + frame_s * 4u) {
        rem_samples = extra + 32u;  // Slightly trim frame size when queue is full
    } else if (q_bytes > 0 && q_bytes < target_q - frame_s * 4u) {
        rem_samples = extra;        // Slightly top up when queue is low
    }
    ctx->r2 = S32(rem_samples * 4u);
}

RECOMP_FUNC void func_8031EBF0(uint8_t* rdram, recomp_context* ctx) { (void)rdram; (void)ctx; }  // osWritebackDCache
RECOMP_FUNC void func_8031F660(uint8_t* rdram, recomp_context* ctx) { (void)rdram; (void)ctx; }  // osCreateViManager
RECOMP_FUNC void func_8031F9C0(uint8_t* rdram, recomp_context* ctx) { (void)rdram; (void)ctx; }  // osViSetMode
RECOMP_FUNC void func_8031FA30(uint8_t* rdram, recomp_context* ctx) { (void)rdram; (void)ctx; }  // osViSetSpecialFeatures
RECOMP_FUNC void func_8031FBF0(uint8_t* rdram, recomp_context* ctx) { (void)rdram; (void)ctx; }  // osSetEventMesg
RECOMP_FUNC void func_8031FC60(uint8_t* rdram, recomp_context* ctx) { (void)rdram; (void)ctx; }  // osViSetEvent
RECOMP_FUNC void func_8031FCD0(uint8_t* rdram, recomp_context* ctx) { (void)rdram; ctx->r2 = 0; }  // osSetIntMask
RECOMP_FUNC void func_8031FD70(uint8_t* rdram, recomp_context* ctx) { (void)rdram; ctx->r2 = 0; }  // osSpTaskYielded
RECOMP_FUNC void func_8031FDF0(uint8_t* rdram, recomp_context* ctx) { (void)rdram; ctx->r2 = S32(g_cur_fb_vram); }  // osViGetCurrentFramebuffer
RECOMP_FUNC void func_8031FE30(uint8_t* rdram, recomp_context* ctx) { (void)rdram; ctx->r2 = S32(g_next_fb_vram); }  // osViGetNextFramebuffer
RECOMP_FUNC void func_8031FE70(uint8_t* rdram, recomp_context* ctx) {  // osViSwapBuffer
    (void)rdram;
    g_next_fb_vram = static_cast<uint32_t>(ctx->r4);
}
RECOMP_FUNC void func_8031FFDC(uint8_t* rdram, recomp_context* ctx) { (void)rdram; (void)ctx; }  // osSpTaskLoad
RECOMP_FUNC void func_8032016C(uint8_t* rdram, recomp_context* ctx) { (void)rdram; (void)ctx; }  // osSpTaskYield
RECOMP_FUNC void func_803201B0(uint8_t* rdram, recomp_context* ctx) { (void)rdram; ctx->r2 = 0; }  // osDpSetNextBuffer
RECOMP_FUNC void func_80320260(uint8_t* rdram, recomp_context* ctx) {  // osJamMesg
    ctx->r2 = S32(mq_push(rdram, static_cast<uint32_t>(ctx->r4), static_cast<uint32_t>(ctx->r5), true));
}

// ============================================================================
// Controller / EEPROM / Controller Pak / Rumble Pak HLE
// ============================================================================
static void fill_cont_status(uint8_t* rdram, uint32_t status_vram) {
    if ((status_vram & 0xFF000000u) != 0x80000000u) return;
    for (int i = 0; i < 4; ++i) {
        uint32_t base = status_vram + static_cast<uint32_t>(i * 4);
        w_u16(rdram, base + 0, (i == 0) ? 0x0005u : 0x0000u);  // CONT_TYPE_NORMAL
        w_u8(rdram,  base + 2, 0x00u);                         // no pak in Phase 3
        w_u8(rdram,  base + 3, (i == 0) ? 0x00u : 0x08u);      // CONT_NO_RESPONSE_ERROR for P2-P4
    }
}

RECOMP_FUNC void func_80322FB0(uint8_t* rdram, recomp_context* ctx) {  // osContInit(mq, bitpattern, status)
    uint32_t bp_vram     = static_cast<uint32_t>(ctx->r5);
    uint32_t status_vram = static_cast<uint32_t>(ctx->r6);
    if ((bp_vram & 0xFF000000u) == 0x80000000u) {
        w_u8(rdram, bp_vram, 0x01u);  // Port 1 connected
    }
    fill_cont_status(rdram, status_vram);
    ctx->r2 = 0;
}

RECOMP_FUNC void func_80322F00(uint8_t* rdram, recomp_context* ctx) {  // osContStartQuery(mq)
    mq_push(rdram, static_cast<uint32_t>(ctx->r4), 0u);
    ctx->r2 = 0;
}

RECOMP_FUNC void func_80322F84(uint8_t* rdram, recomp_context* ctx) {  // osContGetQuery(status)
    fill_cont_status(rdram, static_cast<uint32_t>(ctx->r4));
}

RECOMP_FUNC void func_80320C20(uint8_t* rdram, recomp_context* ctx) {  // osContStartReadData(mq)
    mq_push(rdram, static_cast<uint32_t>(ctx->r4), 0u);
    ctx->r2 = 0;
}

RECOMP_FUNC void func_80320CAC(uint8_t* rdram, recomp_context* ctx) {  // osContGetReadData(pad)
    uint32_t pad_vram = static_cast<uint32_t>(ctx->r4);
    if ((pad_vram & 0xFF000000u) != 0x80000000u) return;
    uint16_t btns = g_input.buttons.load(std::memory_order_relaxed);
    int8_t   sx   = g_input.stick_x.load(std::memory_order_relaxed);
    int8_t   sy   = g_input.stick_y.load(std::memory_order_relaxed);

    // P1
    w_u16(rdram, pad_vram + 0, btns);
    w_u8(rdram,  pad_vram + 2, static_cast<uint8_t>(sx));
    w_u8(rdram,  pad_vram + 3, static_cast<uint8_t>(sy));
    w_u8(rdram,  pad_vram + 4, 0x00u);
    w_u8(rdram,  pad_vram + 5, 0x00u);
    // P2-P4 disconnected
    for (int i = 1; i < 4; ++i) {
        uint32_t b = pad_vram + static_cast<uint32_t>(i * 6);
        w_u16(rdram, b + 0, 0);
        w_u8(rdram,  b + 2, 0);
        w_u8(rdram,  b + 3, 0);
        w_u8(rdram,  b + 4, 0x08u);
        w_u8(rdram,  b + 5, 0);
    }
}

RECOMP_FUNC void func_803232F0(uint8_t* rdram, recomp_context* ctx) {  // osEepromProbe
    (void)rdram;
    ctx->r2 = 1;  // EEPROM_TYPE_4K
}

RECOMP_FUNC void func_80320E40(uint8_t* rdram, recomp_context* ctx) {  // osEepromLongRead(mq, addr, buf, nbytes)
    uint32_t blk      = static_cast<uint32_t>(ctx->r5) & 0xFFu;
    uint32_t buf_vram = static_cast<uint32_t>(ctx->r6);
    int32_t  nbytes   = static_cast<int32_t>(ctx->r7);
    uint32_t off = blk * 8u;
    for (int32_t i = 0; i < nbytes && (off + static_cast<uint32_t>(i)) < sizeof(g_eeprom); ++i) {
        w_u8(rdram, buf_vram + static_cast<uint32_t>(i), g_eeprom[off + static_cast<uint32_t>(i)]);
    }
    ctx->r2 = 0;
}

RECOMP_FUNC void func_80320ED0(uint8_t* rdram, recomp_context* ctx) {  // osEepromLongWrite(mq, addr, buf, nbytes)
    // Save-safe: restore real career bytes if temporary unlockables are active before committing EEPROM
    restore_career_unlockables(rdram);
    uint32_t blk      = static_cast<uint32_t>(ctx->r5) & 0xFFu;
    uint32_t buf_vram = static_cast<uint32_t>(ctx->r6);
    int32_t  nbytes   = static_cast<int32_t>(ctx->r7);
    uint32_t off = blk * 8u;
    for (int32_t i = 0; i < nbytes && (off + static_cast<uint32_t>(i)) < sizeof(g_eeprom); ++i) {
        g_eeprom[off + static_cast<uint32_t>(i)] = r_u8(rdram, buf_vram + static_cast<uint32_t>(i));
    }
    save_eeprom_to_disk();
    ctx->r2 = 0;
}

// osMotor* & osPfs* -> report PFS_ERR_NOPACK (1) cleanly for Phase 3
#define RETURN_NOPACK_STUB(fn) \
    RECOMP_FUNC void fn(uint8_t* rdram, recomp_context* ctx) { (void)rdram; ctx->r2 = 1; }

RETURN_NOPACK_STUB(func_803203E0)
RETURN_NOPACK_STUB(func_80320580)
RETURN_NOPACK_STUB(func_8032089C)
RETURN_NOPACK_STUB(func_80320FC0)
RETURN_NOPACK_STUB(func_80321110)
RETURN_NOPACK_STUB(func_80321260)
RETURN_NOPACK_STUB(func_80321550)
RETURN_NOPACK_STUB(func_80321B70)
RETURN_NOPACK_STUB(func_80321E10)
RETURN_NOPACK_STUB(func_8032216C)
RETURN_NOPACK_STUB(func_80322590)
RETURN_NOPACK_STUB(func_80322D40)

// ============================================================================
// Low-level COP0 / Cache / MMIO / Exception helpers
// ============================================================================
RECOMP_FUNC void func_80323390(uint8_t* rdram, recomp_context* ctx) { (void)rdram; ctx->r2 = 1; }  // __osDisableInt
RECOMP_FUNC void func_803233B0(uint8_t* rdram, recomp_context* ctx) { (void)rdram; (void)ctx; }    // __osRestoreInt
RECOMP_FUNC void func_80323540(uint8_t* rdram, recomp_context* ctx) {  // osVirtualToPhysical
    (void)rdram;
    ctx->r2 = S32(static_cast<uint32_t>(ctx->r4) & 0x1FFFFFFFu);
}
RECOMP_FUNC void func_80323EF0(uint8_t* rdram, recomp_context* ctx) { (void)rdram; (void)ctx; }  // osInvalICache
RECOMP_FUNC void func_80324D10(uint8_t* rdram, recomp_context* ctx) {  // osGetCount
    (void)rdram;
    ctx->r2 = S32(static_cast<uint32_t>(get_os_time_ticks()));
}

#define RETURN_ZERO_STUB(fn) \
    RECOMP_FUNC void fn(uint8_t* rdram, recomp_context* ctx) { (void)rdram; ctx->r2 = 0; }

RETURN_ZERO_STUB(func_803233D0)
RETURN_ZERO_STUB(func_80323510)
RETURN_ZERO_STUB(func_80323520)
RETURN_ZERO_STUB(func_80323530)
RETURN_ZERO_STUB(func_80323590)
RETURN_ZERO_STUB(func_803235F0)
RETURN_ZERO_STUB(func_80323B24)
RETURN_ZERO_STUB(func_80323C0C)
RETURN_ZERO_STUB(func_80323D0C)
RETURN_ZERO_STUB(func_80323D54)
RETURN_ZERO_STUB(func_80323D64)
RETURN_ZERO_STUB(func_80323F70)
RETURN_ZERO_STUB(func_80323FD0)
RETURN_ZERO_STUB(func_80324030)
RETURN_ZERO_STUB(func_803240D0)
RETURN_ZERO_STUB(func_80324310)
RETURN_ZERO_STUB(func_803243D0)
RETURN_ZERO_STUB(func_803244D0)
RETURN_ZERO_STUB(func_80325130)
RETURN_ZERO_STUB(func_803251F0)
RETURN_ZERO_STUB(func_8032A9F0)
RETURN_ZERO_STUB(func_8032AD50)
RETURN_ZERO_STUB(func_8032B070)
RETURN_ZERO_STUB(func_8032B080)
RETURN_ZERO_STUB(func_8032B0C0)
RETURN_ZERO_STUB(func_8032B150)
RETURN_ZERO_STUB(func_8032B180)
RETURN_ZERO_STUB(func_8032B5B0)
RETURN_ZERO_STUB(func_8032E1C0)
RETURN_ZERO_STUB(func_8032E894)
RETURN_ZERO_STUB(func_8032EBE0)
RETURN_ZERO_STUB(func_8032ED70)
RETURN_ZERO_STUB(func_8032EFB0)
