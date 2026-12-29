// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <atomic>
#include <cstdint>
#include <string>
#include <vector>

namespace cw_hle {

struct InputState {
    std::atomic<uint16_t> buttons{0};
    std::atomic<int8_t>   stick_x{0};
    std::atomic<int8_t>   stick_y{0};
};

extern std::vector<uint8_t> g_rom_be;
extern InputState g_input;
extern std::atomic<bool> g_running;
extern std::atomic<uint64_t> g_gfx_frames;
extern std::atomic<bool> g_vi_black;
extern std::atomic<bool> g_autotest_fast;

// Set path for persistent 4Kbit EEPROM save file (cruisn_world.eep)
void set_eeprom_path(const std::string& path);

// Initialize RDRAM with ROM boot segment, static init DL, and CIC-6106 IPL3 values
void init_rdram_from_rom(uint8_t* rdram);

// Called by main thread to unblock/signal any waiting retrace if needed
void notify_shutdown();

}  // namespace cw_hle
