// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
#include <SDL.h>
#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <string>

namespace qol {

struct Color4 {
    uint8_t r, g, b, a;
};

struct UiPainter {
    std::function<void(float x, float y, float w, float h, Color4 tl, Color4 tr, Color4 br, Color4 bl)> grad_rect;
    std::function<void(float x, float y, float w, float h, Color4 c)> fill_rect;
    std::function<void(int img_id, float x, float y, float w, float h, uint8_t alpha)> image;
    std::function<void(float x, float y, float px_size, const char* text, Color4 c, bool shadow)> text;
    std::function<float(float px_size, const char* text)> measure_text;
    bool has_live_race = false;
};

enum AspectMode : int {
    ASPECT_16_9 = 0,
    ASPECT_4_3 = 1,
};

enum FpsMode : int {
    FPS_SMOOTH_60 = 0,    // 60 FPS GPU-interpolated motion, authentic N64 30Hz gameplay speed & audio
    FPS_ORIGINAL_30 = 1,  // Rock-solid steady original N64 30 FPS
};

enum TexFilterMode : int {
    FILTER_BILINEAR = 0,
    FILTER_NEAREST = 1,
};

enum TexDetailMode : int {
    DETAIL_ARCADE_HD = 0,  // True 4x directional super-resolution + 5-bit de-banding + photo clarity
    DETAIL_CRISP = 1,      // Clean 2x crisp upscaling
    DETAIL_ORIGINAL = 2,   // Authentic 1x N64 texels
};

enum ColorMode : int {
    COLOR_ARCADE_VIVID = 0,
    COLOR_BALANCED = 1,
    COLOR_ORIGINAL_N64 = 2,
};

enum FogMode : int {
    FOG_ARCADE_LIGHT = 0,
    FOG_ORIGINAL_N64 = 1,
    FOG_OFF = 2,
};

struct Settings {
    bool fullscreen = true;  // Start in Fullscreen mode by default
    int aspect_mode = ASPECT_16_9;
    // 1=240p, 2=480p, 3=720p, 4=1080p, 5=Native (Auto up to 4K), 6=1440p (2K), 7=2160p (4K UHD)
    int res_scale = 5;
    bool msaa_4x = true;
    int fps_mode = FPS_SMOOTH_60;
    int tex_filter = FILTER_BILINEAR;
    int tex_detail = DETAIL_ARCADE_HD;
    int color_mode = COLOR_ARCADE_VIVID;
    int fog_mode = FOG_ARCADE_LIGHT;
    bool linear_present = true;
    bool show_fps = false;
    bool dump_textures = false;
    bool hd_textures = true;
    bool unlock_tracks = false;       // Unlock Florida, Moon (15 tracks) & Bonus Championship
    bool unlock_upgrades = false;     // Max Car Power Level (LV 1-5) & Two-Tone Paint in Car Select
    bool unlock_secret_cars = false;  // All 13 Secret Vehicles (25 total playable cars)

    void apply_arcade_preset() {
        aspect_mode = ASPECT_16_9;
        res_scale = 5;
        msaa_4x = true;
        fps_mode = FPS_SMOOTH_60;
        tex_filter = FILTER_BILINEAR;
        tex_detail = DETAIL_ARCADE_HD;
        color_mode = COLOR_ARCADE_VIVID;
        fog_mode = FOG_ARCADE_LIGHT;
        linear_present = true;
        hd_textures = true;
    }

    void apply_classic_preset() {
        aspect_mode = ASPECT_4_3;
        res_scale = 1;
        msaa_4x = false;
        fps_mode = FPS_ORIGINAL_30;
        tex_filter = FILTER_NEAREST;
        tex_detail = DETAIL_ORIGINAL;
        color_mode = COLOR_ORIGINAL_N64;
        fog_mode = FOG_ORIGINAL_N64;
        linear_present = false;
        hd_textures = false;
    }

    void resolve_render_size(int win_w, int win_h, int& out_w, int& out_h) const {
        const bool wide = (aspect_mode == ASPECT_16_9);
        if (res_scale == 5) {
            int rw = std::max(320, win_w);
            int rh = std::max(240, win_h);
            float target = target_aspect();
            float cur = static_cast<float>(rw) / static_cast<float>(rh);
            if (cur > target) rw = std::max(320, static_cast<int>(rh * target + 0.5f));
            else rh = std::max(240, static_cast<int>(rw / target + 0.5f));
            out_w = std::clamp(rw, 320, 3840);
            out_h = std::clamp(rh, 240, 2160);
            return;
        }
        switch (res_scale) {
            case 1: out_h = 240;  out_w = wide ? 426  : 320;  return;
            case 2: out_h = 480;  out_w = wide ? 854  : 640;  return;
            case 3: out_h = 720;  out_w = wide ? 1280 : 960;  return;
            case 4: out_h = 1080; out_w = wide ? 1920 : 1440; return;
            case 6: out_h = 1440; out_w = wide ? 2560 : 1920; return;
            case 7: out_h = 2160; out_w = wide ? 3840 : 2880; return;
            default: out_h = 720; out_w = wide ? 1280 : 960;  return;
        }
    }

    float target_aspect() const {
        if (aspect_mode == ASPECT_16_9) return 16.0f / 9.0f;
        return 4.0f / 3.0f;
    }
};

// ============================================================================
// Authentic N64 SSEQ Soundtrack Table (14 Tracks verified at ROM 0x803498F0)
// ============================================================================
struct JukeboxTrack {
    int id;
    const char* title;
    const char* rom_id;
    const char* stages;
    const char* style;
    int duration_sec;
};

static constexpr int kJukeboxTrackCount = 14;
inline constexpr JukeboxTrack kJukeboxTracks[kJukeboxTrackCount] = {
    {0,  "Title Theme",     "!TITLE",          "Title & Attract Screen",    "High-Energy Arcade Rock",      95},
    {1,  "World Map",       "!MAP",            "Menus / Car & Track Select","Upbeat Globe-Trotter Groove",  85},
    {2,  "Buy-In",          "!BUYIN",          "Continue / Post-Race",      "Fast Arcade Countdown",        45},
    {3,  "Trophy Fanfare",  "!GAM",            "Victory Podium / Ending",   "Championship Celebration",     55},
    {4,  "Asia Minor",      "!ASIA MINOR",     "China / Japan",             "East Asian Synth-Rock",       135},
    {5,  "Islander",        "!ISLANDER",       "Hawaii",                    "Tropical Steel-Drum Surf",    130},
    {6,  "Jungle Bump",     "!JUNGLE BUMP",    "Kenya / Australia",         "Tribal Percussion Funk",      130},
    {7,  "Cruis'n Shuffle", "!CRUIS'N SHUFFLE","New York",                  "Big-City Jazz-Rock Shuffle",  135},
    {8,  "Grunge Factor",   "!GRUNGE FACTOR",  "Germany / England / Moon",  "Driving 90s Electric Guitar", 135},
    {9,  "Euro House",      "!EURO HOUSE",     "Italy / France",            "90s European Club Dance",     135},
    {10, "The Chase",       "!THE CHASE",      "Russia",                    "Turbo Adrenaline Techno",     135},
    {11, "Schifter",        "!SCHIFTER",       "Florida",                   "Sunny Coastal Cruiser",       130},
    {12, "Cairo Cruis'n",   "!CAIRO CRUIS'N",  "Egypt",                     "Desert Mirage Beats",         130},
    {13, "Anijibi",         "!ANIJIBI",        "Mexico",                    "Fiesta Rhythm & Brass",       130},
};

struct JukeboxState {
    std::atomic<bool> active{false};
    std::atomic<bool> playing{false};
    std::atomic<bool> album_mode{true};         // true = Playable Album (auto-next), false = Repeat Track
    std::atomic<int> playing_idx{-1};
    std::atomic<int> pending_cmd{0};            // 0=none, 1=play track, 2=stop
    std::atomic<int> pending_track{0};
    std::atomic<uint32_t> elapsed_ms{0};
    std::atomic<uint32_t> duration_ms{135000};
    std::atomic<int> auto_sync_idx{-1};

    static uint32_t effective_track_duration_ms(int idx) {
        if (const char* env = std::getenv("CW_JUKEBOX_TEST_SEC")) {
            int sec = std::atoi(env);
            if (sec >= 1 && sec <= 300) return static_cast<uint32_t>(sec) * 1000u;
        }
        int clamped = std::clamp(idx, 0, kJukeboxTrackCount - 1);
        return static_cast<uint32_t>(kJukeboxTracks[clamped].duration_sec) * 1000u;
    }

    void request_play(int idx) {
        int clamped = std::clamp(idx, 0, kJukeboxTrackCount - 1);
        pending_track.store(clamped, std::memory_order_relaxed);
        pending_cmd.store(1, std::memory_order_release);
    }

    void request_play_album(int start_idx = 0) {
        album_mode.store(true, std::memory_order_relaxed);
        request_play(start_idx);
    }

    void toggle_album_mode() {
        bool cur = album_mode.load(std::memory_order_relaxed);
        album_mode.store(!cur, std::memory_order_relaxed);
    }

    void request_stop() {
        pending_cmd.store(2, std::memory_order_release);
    }
};

inline Settings g_settings{};
inline JukeboxState g_jukebox{};
inline std::atomic<uint32_t> g_settings_gen{1};
inline std::atomic<bool> g_menu_open{false};
inline std::atomic<bool> g_quit_requested{false};

inline const char* kConfigFile = "cruisn_settings.ini";

inline void save_settings(const Settings& s) {
    std::ofstream f(kConfigFile, std::ios::trunc);
    if (!f) return;
    f << "# Cruis'n World Recomp Settings\n";
    f << "fullscreen=" << (s.fullscreen ? 1 : 0) << "\n";
    f << "aspect_mode=" << s.aspect_mode << "\n";
    f << "res_scale=" << s.res_scale << "\n";
    f << "msaa_4x=" << (s.msaa_4x ? 1 : 0) << "\n";
    f << "fps_mode=" << s.fps_mode << "\n";
    f << "tex_filter=" << s.tex_filter << "\n";
    f << "tex_detail=" << s.tex_detail << "\n";
    f << "color_mode=" << s.color_mode << "\n";
    f << "fog_mode=" << s.fog_mode << "\n";
    f << "linear_present=" << (s.linear_present ? 1 : 0) << "\n";
    f << "show_fps=" << (s.show_fps ? 1 : 0) << "\n";
    f << "dump_textures=" << (s.dump_textures ? 1 : 0) << "\n";
    f << "hd_textures=" << (s.hd_textures ? 1 : 0) << "\n";
    f << "unlock_tracks=" << (s.unlock_tracks ? 1 : 0) << "\n";
    f << "unlock_upgrades=" << (s.unlock_upgrades ? 1 : 0) << "\n";
    f << "unlock_secret_cars=" << (s.unlock_secret_cars ? 1 : 0) << "\n";
}

inline void load_settings(Settings& s) {
    std::ifstream f(kConfigFile);
    if (!f) return;
    std::string line;
    while (std::getline(f, line)) {
        if (line.empty() || line[0] == '#') continue;
        auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = line.substr(0, eq);
        int v = std::atoi(line.substr(eq + 1).c_str());
        if (k == "fullscreen") s.fullscreen = (v != 0);
        else if (k == "aspect_mode") s.aspect_mode = (v == 1) ? ASPECT_4_3 : ASPECT_16_9;
        else if (k == "res_scale") s.res_scale = std::clamp(v, 1, 7);
        else if (k == "msaa_4x") s.msaa_4x = (v != 0);
        else if (k == "fps_mode") s.fps_mode = std::clamp(v, 0, 1);
        else if (k == "tex_filter") s.tex_filter = std::clamp(v, 0, 1);
        else if (k == "tex_detail") s.tex_detail = std::clamp(v, 0, 2);
        else if (k == "color_mode") s.color_mode = std::clamp(v, 0, 2);
        else if (k == "fog_mode") s.fog_mode = std::clamp(v, 0, 2);
        else if (k == "linear_present") s.linear_present = (v != 0);
        else if (k == "show_fps") s.show_fps = (v != 0);
        else if (k == "dump_textures") s.dump_textures = (v != 0);
        else if (k == "hd_textures") s.hd_textures = (v != 0);
        else if (k == "unlock_tracks") s.unlock_tracks = (v != 0);
        else if (k == "unlock_upgrades") s.unlock_upgrades = (v != 0);
        else if (k == "unlock_secret_cars") s.unlock_secret_cars = (v != 0);
        else if (k == "unlock_secrets") {
            s.unlock_tracks = (v == 1 || v == 3);
            s.unlock_upgrades = (v == 1 || v == 2);
            s.unlock_secret_cars = (v == 1 || v == 2);
        }
    }
    g_settings_gen.fetch_add(1, std::memory_order_release);
}

inline SDL_Rect compute_present_rect(int win_w, int win_h, const Settings& s) {
    if (win_w <= 0 || win_h <= 0) return SDL_Rect{0, 0, 640, 480};
    const float target = s.target_aspect();
    const float win_aspect = static_cast<float>(win_w) / static_cast<float>(win_h);
    int dst_w = win_w;
    int dst_h = win_h;
    if (win_aspect > target) {
        dst_h = win_h;
        dst_w = static_cast<int>(win_h * target + 0.5f);
    } else {
        dst_w = win_w;
        dst_h = static_cast<int>(win_w / target + 0.5f);
    }
    dst_w = std::clamp(dst_w, 1, win_w);
    dst_h = std::clamp(dst_h, 1, win_h);
    return SDL_Rect{(win_w - dst_w) / 2, (win_h - dst_h) / 2, dst_w, dst_h};
}

// ============================================================================
// 3D Metallic Chrome + Cobalt Arcade Menu State & 4K SDF Renderer
// ============================================================================
struct MenuState {
    static constexpr int kPageSettings    = 0;
    static constexpr int kPageUnlockables = 1;
    static constexpr int kPageJukebox     = 2;
    static constexpr int kPageAbout       = 3;

    static constexpr int kItemCount       = 17;
    static constexpr int kUnlockItemCount = 4;
    static constexpr int kAboutTabCount   = 4;

    int page = kPageSettings;
    int selected = 0;
    int unlock_selected = 0;
    mutable int jukebox_selected = 0;
    int about_tab = 0;
    uint32_t last_pad_nav_ms = 0;
    bool prev_toggle_btn = false;

    void set_page(int new_page) {
        page = std::clamp(new_page, 0, 3);
        g_jukebox.active.store(page == kPageJukebox, std::memory_order_release);
    }

    void close_menu() {
        g_jukebox.active.store(false, std::memory_order_release);
        g_menu_open.store(false, std::memory_order_release);
    }

    static int cycle_res_scale(int cur, int dir) {
        static constexpr int kOrder[7] = {1, 2, 3, 4, 6, 7, 5};
        int idx = 6;
        for (int i = 0; i < 7; ++i) {
            if (kOrder[i] == cur) { idx = i; break; }
        }
        idx = (idx + (dir > 0 ? 1 : 6)) % 7;
        return kOrder[idx];
    }

    static const char* res_scale_label(int v) {
        switch (v) {
            case 1: return "240p (1x N64)";
            case 2: return "480p (2x)";
            case 3: return "720p (HD)";
            case 4: return "1080p (Full HD)";
            case 6: return "1440p (2K QHD)";
            case 7: return "2160p (4K UHD)";
            case 5: default: return "Native (Auto 4K)";
        }
    }

    void adjust(int dir, Settings& s, SDL_Window* win) {
        if (page == kPageUnlockables) {
            bool changed = true;
            switch (unlock_selected) {
                case 0: s.unlock_tracks = !s.unlock_tracks; break;
                case 1: s.unlock_upgrades = !s.unlock_upgrades; break;
                case 2: s.unlock_secret_cars = !s.unlock_secret_cars; break;
                case 3:
                    changed = false;
                    if (dir == 0 || dir < 0) set_page(kPageSettings);
                    break;
                default: changed = false; break;
            }
            if (changed) {
                g_settings_gen.fetch_add(1, std::memory_order_release);
                save_settings(s);
            }
            return;
        }

        if (page == kPageJukebox) {
            if (dir != 0) {
                jukebox_selected = (jukebox_selected + (dir > 0 ? 1 : kJukeboxTrackCount - 1)) % kJukeboxTrackCount;
                g_jukebox.request_play(jukebox_selected);
            } else {
                g_jukebox.request_play(jukebox_selected);
            }
            return;
        }

        if (page == kPageAbout) {
            if (dir != 0) {
                about_tab = (about_tab + (dir > 0 ? 1 : kAboutTabCount - 1)) % kAboutTabCount;
            }
            return;
        }

        bool changed = true;
        switch (selected) {
            case 0:  // Display Mode
                s.fullscreen = !s.fullscreen;
                if (win) SDL_SetWindowFullscreen(win, s.fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
                break;
            case 1:  // Aspect Ratio
                s.aspect_mode = (s.aspect_mode + 1) % 2;
                break;
            case 2:  // Internal Resolution
                s.res_scale = cycle_res_scale(s.res_scale, dir);
                break;
            case 3:  // Anti-Aliasing
                s.msaa_4x = !s.msaa_4x;
                break;
            case 4:  // Frame Rate
                s.fps_mode = (s.fps_mode + 1) % 2;
                break;
            case 5:  // Texture Filtering
                s.tex_filter = (s.tex_filter + 1) % 2;
                break;
            case 6:  // Texture Detail
                s.tex_detail = (s.tex_detail + (dir > 0 ? 1 : 2)) % 3;
                break;
            case 7:  // Arcade Color
                s.color_mode = (s.color_mode + (dir > 0 ? 1 : 2)) % 3;
                break;
            case 8:  // Distance Fog
                s.fog_mode = (s.fog_mode + (dir > 0 ? 1 : 2)) % 3;
                break;
            case 9:  // HD Texture Packs
                s.hd_textures = !s.hd_textures;
                break;
            case 10: // Dump Textures
                s.dump_textures = !s.dump_textures;
                break;
            case 11: // Show FPS
                s.show_fps = !s.show_fps;
                break;
            case 12: // Unlockables sub-menu
                changed = false;
                if (dir >= 0) {
                    unlock_selected = 0;
                    set_page(kPageUnlockables);
                }
                break;
            case 13: // Music Player (Jukebox)
                changed = false;
                if (dir >= 0) {
                    set_page(kPageJukebox);
                }
                break;
            case 14: // About the Game
                changed = false;
                if (dir >= 0) {
                    set_page(kPageAbout);
                }
                break;
            case 15: // Preset
                if (dir >= 0) s.apply_arcade_preset();
                else s.apply_classic_preset();
                break;
            case 16: // Resume Game
                changed = false;
                if (dir == 0) close_menu();
                break;
            default:
                changed = false;
                break;
        }
        if (changed) {
            g_settings_gen.fetch_add(1, std::memory_order_release);
            save_settings(s);
        }
    }

    bool handle_key(SDL_Keycode key, SDL_Keymod mod, Settings& s, SDL_Window* win) {
        if (key == SDLK_F11 || (key == SDLK_RETURN && (mod & KMOD_ALT))) {
            s.fullscreen = !s.fullscreen;
            if (win) SDL_SetWindowFullscreen(win, s.fullscreen ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
            g_settings_gen.fetch_add(1, std::memory_order_release);
            save_settings(s);
            return true;
        }
        if (key == SDLK_F1 || key == SDLK_ESCAPE) {
            if (g_menu_open.load(std::memory_order_acquire) && page != kPageSettings) {
                set_page(kPageSettings);
                return true;
            }
            bool now_open = !g_menu_open.load(std::memory_order_acquire);
            if (now_open) {
                set_page(kPageSettings);
                g_menu_open.store(true, std::memory_order_release);
            } else {
                close_menu();
            }
            return true;
        }
        if (!g_menu_open.load(std::memory_order_acquire)) {
            return false;
        }

        if (key == SDLK_TAB) {
            int dir = (mod & KMOD_SHIFT) ? 3 : 1;
            set_page((page + dir) % 4);
            return true;
        }
        if (key == SDLK_PAGEDOWN) {
            set_page((page + 1) % 4);
            return true;
        }
        if (key == SDLK_PAGEUP) {
            set_page((page + 3) % 4);
            return true;
        }

        if (page == kPageAbout) {
            if (key == SDLK_LEFT || key == SDLK_a) {
                about_tab = (about_tab + kAboutTabCount - 1) % kAboutTabCount;
                return true;
            }
            if (key == SDLK_RIGHT || key == SDLK_d || key == SDLK_SPACE || key == SDLK_RETURN) {
                about_tab = (about_tab + 1) % kAboutTabCount;
                return true;
            }
            if (key == SDLK_1) { about_tab = 0; return true; }
            if (key == SDLK_2) { about_tab = 1; return true; }
            if (key == SDLK_3) { about_tab = 2; return true; }
            if (key == SDLK_4) { about_tab = 3; return true; }
            if (key == SDLK_BACKSPACE) { set_page(kPageSettings); return true; }
            if (key == SDLK_q) { g_quit_requested.store(true, std::memory_order_release); return true; }
            return true;
        }

        if (page == kPageJukebox) {
            if (key == SDLK_UP || key == SDLK_w) {
                jukebox_selected = (jukebox_selected + kJukeboxTrackCount - 1) % kJukeboxTrackCount;
                return true;
            }
            if (key == SDLK_DOWN) {
                jukebox_selected = (jukebox_selected + 1) % kJukeboxTrackCount;
                return true;
            }
            if (key == SDLK_LEFT || key == SDLK_a) {
                adjust(-1, s, win);
                return true;
            }
            if (key == SDLK_RIGHT || key == SDLK_d) {
                adjust(+1, s, win);
                return true;
            }
            if (key == SDLK_RETURN || key == SDLK_SPACE) {
                g_jukebox.request_play(jukebox_selected);
                return true;
            }
            if (key == SDLK_p) {
                jukebox_selected = 0;
                g_jukebox.request_play_album(0);
                return true;
            }
            if (key == SDLK_m || key == SDLK_r) {
                g_jukebox.toggle_album_mode();
                return true;
            }
            if (key == SDLK_s || key == SDLK_x) {
                g_jukebox.request_stop();
                return true;
            }
            if (key == SDLK_BACKSPACE) {
                set_page(kPageSettings);
                return true;
            }
            if (key == SDLK_q) {
                g_quit_requested.store(true, std::memory_order_release);
                return true;
            }
            return true;
        }

        const int count = (page == kPageUnlockables) ? kUnlockItemCount : kItemCount;
        int& cur = (page == kPageUnlockables) ? unlock_selected : selected;
        if (key == SDLK_UP || key == SDLK_w) {
            cur = (cur + count - 1) % count;
            return true;
        }
        if (key == SDLK_DOWN || key == SDLK_s) {
            cur = (cur + 1) % count;
            return true;
        }
        if (key == SDLK_LEFT || key == SDLK_a) {
            adjust(-1, s, win);
            return true;
        }
        if (key == SDLK_RIGHT || key == SDLK_d) {
            adjust(+1, s, win);
            return true;
        }
        if (key == SDLK_BACKSPACE && page != kPageSettings) {
            set_page(kPageSettings);
            return true;
        }
        if (key == SDLK_RETURN || key == SDLK_SPACE) {
            if (page == kPageUnlockables) {
                if (unlock_selected == 3) set_page(kPageSettings);
                else adjust(+1, s, win);
            } else if (selected == 16) {
                close_menu();
            } else if (selected == 12 || selected == 13 || selected == 14) {
                adjust(0, s, win);
            } else {
                adjust(+1, s, win);
            }
            return true;
        }
        if (key == SDLK_q) {
            g_quit_requested.store(true, std::memory_order_release);
            return true;
        }
        return true;
    }

    void poll_gamepad(SDL_GameController* ctrl, Settings& s, SDL_Window* win) {
        if (!ctrl || !SDL_GameControllerGetAttached(ctrl)) return;
        const bool back = SDL_GameControllerGetButton(ctrl, SDL_CONTROLLER_BUTTON_BACK) != 0;
        const bool start = SDL_GameControllerGetButton(ctrl, SDL_CONTROLLER_BUTTON_START) != 0;
        const bool toggle = back && start;
        if (toggle && !prev_toggle_btn) {
            bool now_open = !g_menu_open.load(std::memory_order_acquire);
            if (now_open) {
                set_page(kPageSettings);
                g_menu_open.store(true, std::memory_order_release);
            } else {
                close_menu();
            }
        }
        prev_toggle_btn = toggle;
        if (!g_menu_open.load(std::memory_order_acquire)) return;

        uint32_t now = SDL_GetTicks();
        if (now - last_pad_nav_ms < 160u) return;

        int ly = SDL_GameControllerGetAxis(ctrl, SDL_CONTROLLER_AXIS_LEFTY);
        int lx = SDL_GameControllerGetAxis(ctrl, SDL_CONTROLLER_AXIS_LEFTX);
        bool up = SDL_GameControllerGetButton(ctrl, SDL_CONTROLLER_BUTTON_DPAD_UP) || ly < -16000;
        bool dn = SDL_GameControllerGetButton(ctrl, SDL_CONTROLLER_BUTTON_DPAD_DOWN) || ly > 16000;
        bool lf = SDL_GameControllerGetButton(ctrl, SDL_CONTROLLER_BUTTON_DPAD_LEFT) || lx < -16000;
        bool rt = SDL_GameControllerGetButton(ctrl, SDL_CONTROLLER_BUTTON_DPAD_RIGHT) || lx > 16000;
        bool lb = SDL_GameControllerGetButton(ctrl, SDL_CONTROLLER_BUTTON_LEFTSHOULDER) != 0;
        bool rb = SDL_GameControllerGetButton(ctrl, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER) != 0;
        bool btn_a = SDL_GameControllerGetButton(ctrl, SDL_CONTROLLER_BUTTON_A) != 0;
        bool btn_b = SDL_GameControllerGetButton(ctrl, SDL_CONTROLLER_BUTTON_B) != 0;
        bool btn_x = SDL_GameControllerGetButton(ctrl, SDL_CONTROLLER_BUTTON_X) != 0;
        bool btn_y = SDL_GameControllerGetButton(ctrl, SDL_CONTROLLER_BUTTON_Y) != 0;

        if (lb) { set_page((page + 3) % 4); last_pad_nav_ms = now; return; }
        if (rb) { set_page((page + 1) % 4); last_pad_nav_ms = now; return; }

        if (page == kPageAbout) {
            if (lf) { about_tab = (about_tab + kAboutTabCount - 1) % kAboutTabCount; last_pad_nav_ms = now; }
            else if (rt || btn_a) { about_tab = (about_tab + 1) % kAboutTabCount; last_pad_nav_ms = now; }
            else if (btn_b) { set_page(kPageSettings); last_pad_nav_ms = now; }
            return;
        }
        if (page == kPageJukebox) {
            if (up) { jukebox_selected = (jukebox_selected + kJukeboxTrackCount - 1) % kJukeboxTrackCount; last_pad_nav_ms = now; }
            else if (dn) { jukebox_selected = (jukebox_selected + 1) % kJukeboxTrackCount; last_pad_nav_ms = now; }
            else if (lf) { adjust(-1, s, win); last_pad_nav_ms = now; }
            else if (rt) { adjust(+1, s, win); last_pad_nav_ms = now; }
            else if (btn_a) { g_jukebox.request_play(jukebox_selected); last_pad_nav_ms = now; }
            else if (btn_y) { g_jukebox.toggle_album_mode(); last_pad_nav_ms = now; }
            else if (btn_x) { g_jukebox.request_stop(); last_pad_nav_ms = now; }
            else if (btn_b) { set_page(kPageSettings); last_pad_nav_ms = now; }
            return;
        }

        const int count = (page == kPageUnlockables) ? kUnlockItemCount : kItemCount;
        int& cur = (page == kPageUnlockables) ? unlock_selected : selected;
        if (up) { cur = (cur + count - 1) % count; last_pad_nav_ms = now; }
        else if (dn) { cur = (cur + 1) % count; last_pad_nav_ms = now; }
        else if (lf) { adjust(-1, s, win); last_pad_nav_ms = now; }
        else if (rt) { adjust(+1, s, win); last_pad_nav_ms = now; }
        else if (btn_a) {
            if (page == kPageUnlockables) adjust(unlock_selected == 3 ? 0 : +1, s, win);
            else adjust((selected == 12 || selected == 13 || selected == 14 || selected == 16) ? 0 : +1, s, win);
            last_pad_nav_ms = now;
        } else if (btn_b) {
            if (page != kPageSettings) set_page(kPageSettings);
            else close_menu();
            last_pad_nav_ms = now;
        }
    }

    // ------------------------------------------------------------------------
    // 3D Metallic Chrome / Glass UI Helper Primitives
    // ------------------------------------------------------------------------
    static void draw_bevel_box(const UiPainter& p, float x, float y, float w, float h, float b,
                               Color4 top_c, Color4 bot_c,
                               Color4 hi_c, Color4 lo_c) {
        p.grad_rect(x, y, w, h, top_c, top_c, bot_c, bot_c);
        p.fill_rect(x, y, w, b, hi_c);
        p.fill_rect(x, y, b, h, hi_c);
        p.fill_rect(x, y + h - b, w, b, lo_c);
        p.fill_rect(x + w - b, y, b, h, lo_c);
    }

    static void draw_chrome_card(const UiPainter& p, float x, float y, float w, float h, float s,
                                 Color4 top_bg = {14, 28, 60, 232}, Color4 bot_bg = {7, 14, 34, 240}) {
        float b = std::max(1.0f, 1.5f * s);
        // Subtle drop shadow
        p.fill_rect(x + 3.0f * s, y + 4.0f * s, w, h, {0, 0, 0, 95});
        // Outer metallic steel edge
        draw_bevel_box(p, x, y, w, h, b,
                       top_bg, bot_bg,
                       {160, 198, 236, 175}, {20, 34, 62, 230});
        // Subtle glossy top sheen
        p.grad_rect(x + b, y + b, w - 2.0f * b, h * 0.28f,
                    {195, 225, 255, 26}, {195, 225, 255, 26},
                    {195, 225, 255, 0}, {195, 225, 255, 0});
    }

    static void draw_framed_image(const UiPainter& p, int img_id, float x, float y, float w, float h,
                                  float s, const char* caption) {
        float b = std::max(1.5f, 2.2f * s);
        // Drop shadow
        p.fill_rect(x + 4.0f * s, y + 5.0f * s, w, h, {0, 0, 0, 130});
        // 3D brushed-chrome photo frame
        p.grad_rect(x, y, w, h,
                    {220, 232, 246, 255}, {180, 198, 222, 255},
                    {76, 92, 118, 255}, {118, 138, 166, 255});
        p.fill_rect(x + b, y + b, w - 2.0f * b, h - 2.0f * b, {8, 14, 28, 255});
        p.image(img_id, x + b + s, y + b + s, w - 2.0f * (b + s), h - 2.0f * (b + s), 255);
        // Specular top glass highlight over image
        p.grad_rect(x + b + s, y + b + s, w - 2.0f * (b + s), (h - 2.0f * b) * 0.22f,
                    {255, 255, 255, 34}, {255, 255, 255, 34},
                    {255, 255, 255, 0}, {255, 255, 255, 0});
        if (caption && *caption) {
            float ch = 20.0f * s;
            p.grad_rect(x + b + s, y + h - b - s - ch, w - 2.0f * (b + s), ch,
                        {6, 12, 28, 185}, {6, 12, 28, 185},
                        {4, 8, 20, 232}, {4, 8, 20, 232});
            p.text(x + b + 7.0f * s, y + h - b - s - ch + 3.0f * s, 12.0f * s, caption,
                   {212, 234, 255, 255}, true);
        }
    }

    static void draw_selection_pill(const UiPainter& p, float x, float y, float w, float h, float s) {
        float b = std::max(1.0f, 1.5f * s);
        // Warm golden-amber 3D metallic pill
        p.fill_rect(x + 2.0f * s, y + 3.0f * s, w, h, {0, 0, 0, 110});
        p.grad_rect(x, y, w, h,
                    {255, 224, 102, 250}, {255, 198, 52, 250},
                    {214, 134, 14, 250}, {238, 162, 24, 250});
        // Glossy top chrome reflection
        p.grad_rect(x + b, y + b, w - 2.0f * b, h * 0.45f,
                    {255, 252, 224, 105}, {255, 252, 224, 95},
                    {255, 230, 140, 12}, {255, 230, 140, 12});
        // Bevel outline
        p.fill_rect(x, y, w, b, {255, 248, 205, 240});
        p.fill_rect(x, y + h - b, w, b, {138, 76, 6, 240});
        // Left emerald/cyan racing accent tick
        p.fill_rect(x, y, 4.0f * s, h, {0, 225, 255, 255});
    }

    // ------------------------------------------------------------------------
    // Main 4K-Scalable 3D Metallic Menu Render Entrypoint
    // ------------------------------------------------------------------------
    void render(const UiPainter& p, int win_w, int win_h, const Settings& cfg, uint32_t ticks_ms) const {
        if (!g_menu_open.load(std::memory_order_acquire)) return;

        // Smooth backdrop vignette over paused live game
        p.grad_rect(0.0f, 0.0f, static_cast<float>(win_w), static_cast<float>(win_h),
                    {2, 7, 20, 178}, {3, 9, 24, 178},
                    {4, 11, 28, 210}, {2, 8, 22, 210});

        const float s = std::clamp(std::min(win_w / 1280.0f, win_h / 720.0f), 0.55f, 4.0f);
        const float pw = 1080.0f * s;
        const float ph = 656.0f * s;
        const float px = (static_cast<float>(win_w) - pw) * 0.5f;
        const float py = (static_cast<float>(win_h) - ph) * 0.5f;
        const float bezel = std::max(2.0f, 3.5f * s);

        // Outer ambient shadow
        p.fill_rect(px + 10.0f * s, py + 12.0f * s, pw, ph, {0, 0, 0, 155});

        // 3D Brushed Titanium-Chrome Outer Metallic Chassis
        p.grad_rect(px, py, pw, ph,
                    {224, 236, 252, 255}, {162, 182, 212, 255},
                    {58, 72, 98, 255}, {116, 136, 168, 255});
        // Inner dark metallic groove + deep midnight cobalt body
        p.fill_rect(px + bezel, py + bezel, pw - 2.0f * bezel, ph - 2.0f * bezel, {6, 12, 28, 255});
        const float ix = px + bezel + 1.5f * s;
        const float iy = py + bezel + 1.5f * s;
        const float iw = pw - 2.0f * (bezel + 1.5f * s);
        const float ih = ph - 2.0f * (bezel + 1.5f * s);
        p.grad_rect(ix, iy, iw, ih,
                    {12, 26, 62, 244}, {9, 20, 48, 244},
                    {5, 11, 28, 250}, {8, 17, 42, 248});

        // Subtle metallic sheen band across top half of chassis
        p.grad_rect(ix, iy, iw, ih * 0.35f,
                    {120, 185, 255, 20}, {40, 120, 220, 10},
                    {20, 60, 140, 0}, {40, 110, 220, 0});

        // ---------------- HEADER BAR ----------------
        const float hdr_h = 74.0f * s;
        p.grad_rect(ix, iy, iw, hdr_h,
                    {18, 48, 114, 255}, {10, 28, 76, 255},
                    {7, 18, 48, 255}, {14, 34, 84, 255});
        // Top glossy dome reflection on header
        p.grad_rect(ix, iy, iw, hdr_h * 0.46f,
                    {190, 225, 255, 42}, {150, 200, 255, 22},
                    {120, 180, 255, 4}, {120, 180, 255, 4});
        // Championship gold + racing crimson trim lines under header
        p.grad_rect(ix, iy + hdr_h - 4.0f * s, iw, 2.5f * s,
                    {255, 220, 95, 255}, {255, 178, 36, 255},
                    {225, 145, 20, 255}, {255, 210, 80, 255});
        p.grad_rect(ix, iy + hdr_h - 1.5f * s, iw, 1.5f * s,
                    {210, 28, 46, 255}, {0, 195, 235, 255},
                    {0, 195, 235, 255}, {210, 28, 46, 255});

        // Cruis'n World 3D Emblem Icon in Header
        const float ico_sz = 54.0f * s;
        const float ico_x = ix + 16.0f * s;
        const float ico_y = iy + 9.0f * s;
        p.grad_rect(ico_x - 2.0f * s, ico_y - 2.0f * s, ico_sz + 4.0f * s, ico_sz + 4.0f * s,
                    {255, 230, 128, 255}, {200, 145, 28, 255},
                    {110, 72, 12, 255}, {235, 186, 62, 255});
        p.image(0, ico_x, ico_y, ico_sz, ico_sz, 255);

        // Title & Subtitle
        p.text(ico_x + ico_sz + 14.0f * s, iy + 11.0f * s, 28.0f * s, "CRUIS'N WORLD",
               {255, 226, 102, 255}, true);
        p.text(ico_x + ico_sz + 15.0f * s, iy + 43.0f * s, 13.0f * s,
               "N64 STATIC RECOMPILATION  v1.01   |   PAUSED",
               {120, 224, 255, 255}, true);

        // Top-Right 4 Navigation Tab Pills
        static const char* kNavTabs[4] = {"SETTINGS", "UNLOCKABLES", "MUSIC PLAYER", "ABOUT GAME"};
        const float tab_w = 126.0f * s;
        const float tab_h = 34.0f * s;
        const float tab_gap = 7.0f * s;
        const float tabs_total = 4.0f * tab_w + 3.0f * tab_gap;
        const float tabs_x0 = ix + iw - tabs_total - 16.0f * s;
        const float tabs_y0 = iy + 18.0f * s;
        for (int t = 0; t < 4; ++t) {
            float tx = tabs_x0 + t * (tab_w + tab_gap);
            bool active = (t == page);
            if (active) {
                draw_selection_pill(p, tx, tabs_y0, tab_w, tab_h, s);
            } else {
                draw_bevel_box(p, tx, tabs_y0, tab_w, tab_h, std::max(1.0f, 1.2f * s),
                               {26, 52, 102, 220}, {14, 28, 62, 235},
                               {110, 155, 215, 160}, {8, 16, 36, 230});
            }
            float fsz = 12.0f * s;
            float tw = p.measure_text(fsz, kNavTabs[t]);
            Color4 tc = active ? Color4{12, 18, 36, 255} : Color4{204, 224, 250, 255};
            p.text(tx + (tab_w - tw) * 0.5f, tabs_y0 + (tab_h - fsz) * 0.5f - 1.0f * s,
                   fsz, kNavTabs[t], tc, !active);
        }

        // ---------------- BODY CONTENT AREA ----------------
        const float body_x = ix + 18.0f * s;
        const float body_y = iy + hdr_h + 12.0f * s;
        const float body_w = iw - 36.0f * s;
        const float foot_h = 34.0f * s;
        const float body_h = ih - hdr_h - foot_h - 22.0f * s;

        if (page == kPageSettings) {
            render_settings_page(p, body_x, body_y, body_w, body_h, s, cfg);
        } else if (page == kPageUnlockables) {
            render_unlockables_page(p, body_x, body_y, body_w, body_h, s, cfg);
        } else if (page == kPageJukebox) {
            render_jukebox_page(p, body_x, body_y, body_w, body_h, s, ticks_ms);
        } else {
            render_about_page(p, body_x, body_y, body_w, body_h, s);
        }

        // ---------------- FOOTER BAR ----------------
        const float fy = iy + ih - foot_h;
        p.grad_rect(ix, fy, iw, foot_h,
                    {10, 22, 52, 245}, {8, 18, 44, 245},
                    {5, 11, 28, 255}, {6, 13, 32, 255});
        p.fill_rect(ix, fy, iw, std::max(1.0f, 1.2f * s), {92, 138, 196, 165});

        const char* hint = "Arrows: Navigate/Change   Enter: Select   Tab / LB-RB: Switch Section   F11: Fullscreen   F1/Esc: Resume   Q: Quit";
        if (page == kPageJukebox) {
            hint = "Up/Down: Track   Enter: Play   P: Play Album   M/R: Album/Repeat   Left/Right: Skip   S/X: Stop   Esc: Back";
        } else if (page == kPageAbout) {
            hint = "Left/Right or 1-4: Switch About Tab   Tab / LB-RB: Switch Section   Backspace/Esc: Back to Settings";
        } else if (page == kPageUnlockables) {
            hint = "Up/Down: Select   Left/Right/Enter: Toggle   Tab / LB-RB: Switch Section   Backspace/Esc: Back";
        }
        p.text(ix + 18.0f * s, fy + 9.0f * s, 12.5f * s, hint, {172, 206, 246, 255}, true);
    }

private:
    // ------------------------------------------------------------------------
    // PAGE 0: MAIN SETTINGS
    // ------------------------------------------------------------------------
    void render_settings_page(const UiPainter& p, float bx, float by, float bw, float bh,
                              float s, const Settings& cfg) const {
        const float left_w = bw * 0.635f;
        const float right_x = bx + left_w + 16.0f * s;
        const float right_w = bw - left_w - 16.0f * s;

        draw_chrome_card(p, bx, by, left_w, bh, s);

        static const char* kAspects[2] = {"16:9 Widescreen", "4:3 Original"};
        static const char* kFps[2]     = {"Smooth 60 FPS", "Original N64 (30)"};
        static const char* kFilters[2] = {"Bilinear HD", "Nearest"};
        static const char* kDetails[3] = {"HD Smooth (4x)", "HD Crisp (2x)", "Original (1x)"};
        static const char* kColors[3]  = {"Arcade Vivid", "Balanced", "Original N64"};
        static const char* kFog[3]     = {"Arcade Light", "Original N64", "Off"};

        const int ucnt = (cfg.unlock_tracks ? 1 : 0) + (cfg.unlock_upgrades ? 1 : 0) + (cfg.unlock_secret_cars ? 1 : 0);
        const char* unlock_summary = (ucnt == 0) ? "Off  [Open >]"
                                   : (ucnt == 3) ? "All On  [Open >]"
                                                 : "Custom  [Open >]";

        const char* labels[kItemCount] = {
            "Display Mode",
            "Aspect Ratio",
            "Internal Resolution",
            "Anti-Aliasing",
            "Frame Rate",
            "Texture Filtering",
            "Texture Detail",
            "Arcade Color",
            "Distance Fog",
            "HD Texture Packs",
            "Dump Textures",
            "Show FPS Counter",
            "Unlockables",
            "Music Player (Jukebox)",
            "About the Game",
            "Graphics Preset",
            "Resume Game",
        };
        const char* vals[kItemCount] = {
            cfg.fullscreen ? "Fullscreen" : "Windowed",
            kAspects[std::clamp(cfg.aspect_mode, 0, 1)],
            res_scale_label(cfg.res_scale),
            cfg.msaa_4x ? "4x MSAA (Smooth)" : "Off",
            kFps[std::clamp(cfg.fps_mode, 0, 1)],
            kFilters[std::clamp(cfg.tex_filter, 0, 1)],
            kDetails[std::clamp(cfg.tex_detail, 0, 2)],
            kColors[std::clamp(cfg.color_mode, 0, 2)],
            kFog[std::clamp(cfg.fog_mode, 0, 2)],
            cfg.hd_textures ? "On (textures/)" : "Off",
            cfg.dump_textures ? "On (dump/)" : "Off",
            cfg.show_fps ? "On" : "Off",
            unlock_summary,
            "14 N64 Tracks  [Open >]",
            "History, OST & Controls  [Open >]",
            "< Classic  |  Arcade >",
            "Press Enter / Esc",
        };

        const float pad = 10.0f * s;
        const float row_h = (bh - 2.0f * pad) / static_cast<float>(kItemCount);
        const float fsz = 14.5f * s;

        for (int i = 0; i < kItemCount; ++i) {
            float ry = by + pad + i * row_h;
            bool sel = (i == selected);
            bool is_section = (i == 12 || i == 13 || i == 14);
            if (sel) {
                draw_selection_pill(p, bx + 8.0f * s, ry + 1.0f * s, left_w - 16.0f * s, row_h - 2.0f * s, s);
            } else if (i % 2 == 1) {
                p.fill_rect(bx + 10.0f * s, ry + 1.0f * s, left_w - 20.0f * s, row_h - 2.0f * s, {255, 255, 255, 8});
            }
            Color4 lcol = sel ? Color4{10, 16, 32, 255}
                        : is_section ? Color4{115, 232, 255, 255}
                        : Color4{226, 236, 252, 255};
            Color4 vcol = sel ? Color4{10, 16, 32, 255}
                        : (i == 16) ? Color4{128, 245, 168, 255}
                        : is_section ? Color4{255, 224, 108, 255}
                        : Color4{255, 214, 92, 255};
            float ty = ry + (row_h - fsz) * 0.5f - 1.0f * s;
            p.text(bx + 20.0f * s, ty, fsz, labels[i], lcol, !sel);
            float vw = p.measure_text(fsz, vals[i]);
            p.text(bx + left_w - 22.0f * s - vw, ty, fsz, vals[i], vcol, !sel);
        }

        // Right-hand Dashboard Card: Live Preview + Description + Quick Status
        draw_chrome_card(p, right_x, by, right_w, bh, s);
        const float img_w = right_w - 24.0f * s;
        const float img_h = img_w * (9.0f / 16.0f);
        draw_framed_image(p, 4, right_x + 12.0f * s, by + 12.0f * s, img_w, img_h, s,
                          "Live Game View (Paused)");

        static const char* kDescs[kItemCount][2] = {
            {"Switch between borderless Fullscreen", "and resizable Windowed mode (F11)."},
            {"True 16:9 widescreen projection or", "original 4:3 N64 CRT framing."},
            {"Internal GPU rendering resolution up", "to native 4K UHD (3840x2160)."},
            {"Hardware 4x Multisample Anti-Aliasing", "for smooth, jagged-free 3D edges."},
            {"60 FPS smooth GPU motion interpolation", "with authentic 30Hz physics & audio."},
            {"Bilinear HD filtering or crisp pixel", "nearest-neighbor texture sampling."},
            {"4x directional super-resolution shader", "with 5-bit de-banding & photo clarity."},
            {"Vibrant Midway arcade color grading", "or classic N64 color response."},
            {"Lighter arcade horizon atmosphere or", "original N64 draw-distance fog."},
            {"Auto-load custom PNG HD texture packs", "from the local textures/ folder."},
            {"Export decoded N64 textures to dump/", "for creating custom HD texture packs."},
            {"Display live frame-rate counter badge", "in the top-right corner during play."},
            {"Save-safe toggles for all 15 tracks,", "25 cars, Power LV 1-5 & Paint Shop."},
            {"Listen to all 14 authentic N64 music", "tracks live via the SSEQ sound engine."},
            {"Game history, OST guide, Arcade vs.", "N64 differences & full controls."},
            {"Instant switch between Classic N64", "and full 4K 60 FPS Arcade HD presets."},
            {"Return immediately to the race right", "where you left off (Esc / F1)."},
        };

        const float dy = by + img_h + 26.0f * s;
        p.text(right_x + 14.0f * s, dy, 13.5f * s, "OPTION DETAILS", {110, 222, 255, 255}, true);
        p.fill_rect(right_x + 14.0f * s, dy + 19.0f * s, right_w - 28.0f * s, std::max(1.0f, s), {90, 145, 210, 130});
        p.text(right_x + 14.0f * s, dy + 26.0f * s, 14.0f * s, labels[selected], {255, 222, 102, 255}, true);
        p.text(right_x + 14.0f * s, dy + 48.0f * s, 13.0f * s, kDescs[selected][0], {220, 232, 248, 255}, true);
        p.text(right_x + 14.0f * s, dy + 67.0f * s, 13.0f * s, kDescs[selected][1], {220, 232, 248, 255}, true);

        // Quick Status Spec Plate at bottom of right card
        const float sy = by + bh - 122.0f * s;
        draw_bevel_box(p, right_x + 12.0f * s, sy, right_w - 24.0f * s, 110.0f * s, std::max(1.0f, s),
                       {9, 20, 46, 230}, {5, 11, 28, 242},
                       {86, 130, 190, 140}, {4, 8, 18, 240});
        p.text(right_x + 22.0f * s, sy + 10.0f * s, 12.5f * s, "SYSTEM STATUS & SHORTCUTS", {120, 226, 255, 255}, true);
        char st1[96];
        std::snprintf(st1, sizeof(st1), "Render: %s  |  %s",
                      res_scale_label(cfg.res_scale), cfg.msaa_4x ? "4x MSAA" : "No AA");
        p.text(right_x + 22.0f * s, sy + 32.0f * s, 12.5f * s, st1, {235, 242, 255, 255}, true);
        p.text(right_x + 22.0f * s, sy + 52.0f * s, 12.5f * s, "Roster: 25 Cars (12 + 13 Secret)", {150, 242, 182, 255}, true);
        p.text(right_x + 22.0f * s, sy + 72.0f * s, 12.5f * s, "F11: Fullscreen   |   F12: Screenshot", {205, 220, 242, 255}, true);
        p.text(right_x + 22.0f * s, sy + 90.0f * s, 12.0f * s, "Tab / LB-RB: Jump Between Sections", {255, 214, 96, 255}, true);
    }

    // ------------------------------------------------------------------------
    // PAGE 1: UNLOCKABLES (VERIFIED 25 CARS + POWER LV 1-5 + 15 TRACKS)
    // ------------------------------------------------------------------------
    void render_unlockables_page(const UiPainter& p, float bx, float by, float bw, float bh,
                                 float s, const Settings& cfg) const {
        const float left_w = bw * 0.58f;
        const float right_x = bx + left_w + 16.0f * s;
        const float right_w = bw - left_w - 16.0f * s;

        draw_chrome_card(p, bx, by, left_w, bh, s);
        p.text(bx + 18.0f * s, by + 14.0f * s, 16.5f * s, "INSTANT SAVE-SAFE UNLOCKABLES",
               {255, 224, 102, 255}, true);
        p.text(bx + 18.0f * s, by + 37.0f * s, 12.5f * s,
               "Temporarily unlocks features in RAM without modifying your career save.",
               {176, 210, 246, 255}, true);

        struct UItem {
            const char* title;
            const char* subtitle;
            const char* state_str;
            bool enabled;
        };
        UItem items[kUnlockItemCount] = {
            {"All 15 Tracks + Bonus Championship",
             "Unlocks Florida, The Moon course & Bonus Championship.",
             cfg.unlock_tracks ? "ENABLED" : "OFF", cfg.unlock_tracks},
            {"Car Power Upgrades (LV 1-5) & Paint Shop",
             "Max LV 5 speed upgrades + Custom 2-Tone Paint.",
             cfg.unlock_upgrades ? "ENABLED" : "OFF", cfg.unlock_upgrades},
            {"All 13 Secret Vehicles (25 Total Cars)",
             "Unlocks all 13 hidden rides alongside 12 default cars.",
             cfg.unlock_secret_cars ? "ENABLED" : "OFF", cfg.unlock_secret_cars},
            {"Back to Settings",
             "Return to main graphics & system configuration.",
             "OPEN >", false},
        };

        const float card_y0 = by + 66.0f * s;
        const float card_h = 84.0f * s;
        const float card_gap = 12.0f * s;
        for (int i = 0; i < kUnlockItemCount; ++i) {
            float cy = card_y0 + i * (card_h + card_gap);
            bool sel = (i == unlock_selected);
            if (sel) {
                draw_selection_pill(p, bx + 14.0f * s, cy, left_w - 28.0f * s, card_h, s);
            } else {
                draw_bevel_box(p, bx + 14.0f * s, cy, left_w - 28.0f * s, card_h, std::max(1.0f, 1.3f * s),
                               {18, 36, 76, 232}, {10, 20, 48, 240},
                               {105, 148, 205, 150}, {6, 12, 28, 240});
            }
            Color4 tcol = sel ? Color4{12, 18, 34, 255} : Color4{236, 244, 255, 255};
            Color4 scol = sel ? Color4{28, 36, 58, 255} : Color4{172, 202, 238, 255};
            p.text(bx + 28.0f * s, cy + 16.0f * s, 16.0f * s, items[i].title, tcol, !sel);
            p.text(bx + 28.0f * s, cy + 44.0f * s, 12.5f * s, items[i].subtitle, scol, !sel);

            // Status pill on right of card
            float pill_w = 104.0f * s;
            float pill_h = 30.0f * s;
            float pill_x = bx + left_w - 28.0f * s - pill_w - 10.0f * s;
            float pill_y = cy + (card_h - pill_h) * 0.5f;
            Color4 p_top = (i == 3) ? Color4{30, 64, 124, 255}
                         : items[i].enabled ? Color4{34, 196, 112, 255} : Color4{60, 74, 102, 255};
            Color4 p_bot = (i == 3) ? Color4{16, 36, 76, 255}
                         : items[i].enabled ? Color4{16, 128, 68, 255} : Color4{34, 44, 66, 255};
            draw_bevel_box(p, pill_x, pill_y, pill_w, pill_h, std::max(1.0f, s),
                           p_top, p_bot, {220, 245, 255, 165}, {8, 16, 30, 220});
            float fsz = 13.0f * s;
            float sw = p.measure_text(fsz, items[i].state_str);
            p.text(pill_x + (pill_w - sw) * 0.5f, pill_y + (pill_h - fsz) * 0.5f - 1.0f * s,
                   fsz, items[i].state_str, {255, 255, 255, 255}, true);
        }

        // Right Pane: Showcase Art + Car Select Controls Guide + Save-Safe Badge
        draw_chrome_card(p, right_x, by, right_w, bh, s);
        const float img_w = right_w - 24.0f * s;
        const float img_h = img_w * (9.0f / 16.0f);
        draw_framed_image(p, 1, right_x + 12.0f * s, by + 12.0f * s, img_w, img_h, s,
                          "25 Vehicles Across 15 World Courses");

        float gy = by + img_h + 24.0f * s;
        p.text(right_x + 14.0f * s, gy, 14.0f * s, "HOW TO CUSTOMIZE CARS", {116, 226, 255, 255}, true);
        p.fill_rect(right_x + 14.0f * s, gy + 20.0f * s, right_w - 28.0f * s, std::max(1.0f, s), {90, 145, 210, 130});
        p.text(right_x + 14.0f * s, gy + 28.0f * s, 13.0f * s, "On the Car Select screen:", {235, 242, 255, 255}, true);
        p.text(right_x + 14.0f * s, gy + 50.0f * s, 13.0f * s, "Primary / Stripe Paint:", {255, 216, 94, 255}, true);
        p.text(right_x + 22.0f * s, gy + 69.0f * s, 12.5f * s, "Keyboard: Q / E    |    Gamepad: LB / RB", {215, 232, 252, 255}, true);
        p.text(right_x + 14.0f * s, gy + 94.0f * s, 13.0f * s, "Engine Power Level (LV 1 - LV 5):", {255, 216, 94, 255}, true);
        p.text(right_x + 22.0f * s, gy + 113.0f * s, 12.5f * s, "Keyboard: C / V    |    Gamepad: Y / RT / LT", {215, 232, 252, 255}, true);

        float by2 = by + bh - 68.0f * s;
        draw_bevel_box(p, right_x + 12.0f * s, by2, right_w - 24.0f * s, 56.0f * s, std::max(1.0f, s),
                       {16, 72, 48, 230}, {8, 42, 28, 242},
                       {110, 245, 175, 175}, {6, 24, 16, 240});
        p.text(right_x + 22.0f * s, by2 + 9.0f * s, 13.0f * s, "100% SAVE-SAFE & VERIFIED", {145, 255, 190, 255}, true);
        p.text(right_x + 22.0f * s, by2 + 30.0f * s, 12.0f * s, "Exact ROM roster: 12 Default + 13 Secret = 25 Cars", {224, 248, 236, 255}, true);
    }

    // ------------------------------------------------------------------------
    // PAGE 2: AUTHENTIC N64 MUSIC PLAYER (PLAYABLE ALBUM JUKEBOX)
    // ------------------------------------------------------------------------
    void render_jukebox_page(const UiPainter& p, float bx, float by, float bw, float bh,
                             float s, uint32_t ticks_ms) const {
        int synced = g_jukebox.auto_sync_idx.exchange(-1, std::memory_order_acq_rel);
        if (synced >= 0 && synced < kJukeboxTrackCount) {
            jukebox_selected = synced;
        }

        const float left_w = bw * 0.56f;
        const float right_x = bx + left_w + 16.0f * s;
        const float right_w = bw - left_w - 16.0f * s;

        const bool is_playing = g_jukebox.playing.load(std::memory_order_relaxed);
        const bool is_album   = g_jukebox.album_mode.load(std::memory_order_relaxed);
        const int playing_idx = g_jukebox.playing_idx.load(std::memory_order_relaxed);
        const uint32_t el_ms  = g_jukebox.elapsed_ms.load(std::memory_order_relaxed);
        const uint32_t dur_ms = std::max<uint32_t>(1000u, g_jukebox.duration_ms.load(std::memory_order_relaxed));

        // Left: 14-Track Interactive Album Playlist
        draw_chrome_card(p, bx, by, left_w, bh, s);
        p.text(bx + 16.0f * s, by + 11.0f * s, 14.5f * s, "OFFICIAL N64 SOUNDTRACK ALBUM  (14 TRACKS)",
               {255, 224, 102, 255}, true);
        p.fill_rect(bx + 14.0f * s, by + 33.0f * s, left_w - 28.0f * s, std::max(1.0f, s), {100, 152, 218, 140});

        const float list_y0 = by + 39.0f * s;
        const float row_h = (bh - 48.0f * s) / static_cast<float>(kJukeboxTrackCount);
        const float fsz = 14.0f * s;

        for (int i = 0; i < kJukeboxTrackCount; ++i) {
            float ry = list_y0 + i * row_h;
            bool sel = (i == jukebox_selected);
            bool cur_play = (is_playing && playing_idx == i);
            if (sel) {
                draw_selection_pill(p, bx + 10.0f * s, ry + 1.0f * s, left_w - 20.0f * s, row_h - 2.0f * s, s);
            } else if (cur_play) {
                draw_bevel_box(p, bx + 10.0f * s, ry + 1.0f * s, left_w - 20.0f * s, row_h - 2.0f * s,
                               std::max(1.0f, s), {18, 72, 108, 220}, {10, 46, 74, 232},
                               {80, 225, 255, 190}, {6, 22, 38, 220});
            } else if (i % 2 == 1) {
                p.fill_rect(bx + 12.0f * s, ry + 1.0f * s, left_w - 24.0f * s, row_h - 2.0f * s, {255, 255, 255, 8});
            }

            char num[16];
            std::snprintf(num, sizeof(num), cur_play ? "> %02d" : "  %02d", i + 1);
            Color4 ncol = sel ? Color4{12, 18, 34, 255}
                        : cur_play ? Color4{110, 255, 200, 255} : Color4{130, 178, 235, 255};
            Color4 tcol = sel ? Color4{12, 18, 34, 255}
                        : cur_play ? Color4{255, 255, 255, 255} : Color4{232, 240, 255, 255};
            Color4 scol = sel ? Color4{24, 34, 58, 255}
                        : cur_play ? Color4{165, 242, 255, 255} : Color4{158, 190, 230, 255};
            float ty = ry + (row_h - fsz) * 0.5f - 1.0f * s;
            p.text(bx + 18.0f * s, ty, fsz, num, ncol, !sel);
            p.text(bx + 66.0f * s, ty, fsz, kJukeboxTracks[i].title, tcol, !sel);
            char dur_tag[48];
            std::snprintf(dur_tag, sizeof(dur_tag), "%s  %d:%02d",
                          kJukeboxTracks[i].stages,
                          kJukeboxTracks[i].duration_sec / 60,
                          kJukeboxTracks[i].duration_sec % 60);
            float sw = p.measure_text(12.0f * s, dur_tag);
            p.text(bx + left_w - 20.0f * s - sw, ty + 1.0f * s, 12.0f * s, dur_tag, scol, !sel);
        }

        // Right: 3D Metallic Chrome Stereo Album Deck
        draw_chrome_card(p, right_x, by, right_w, bh, s);
        const float img_w = right_w - 24.0f * s;
        const float img_h = img_w * (9.0f / 16.0f);
        draw_framed_image(p, 2, right_x + 12.0f * s, by + 12.0f * s, img_w, img_h, s,
                          "Live Authentic N64 SSEQ Audio Synthesizer");

        // Recessed Dark-Glass VFD Now-Playing + Album Progress Display
        const float lcd_x = right_x + 12.0f * s;
        const float lcd_y = by + img_h + 16.0f * s;
        const float lcd_w = right_w - 24.0f * s;
        const float lcd_h = 142.0f * s;
        draw_bevel_box(p, lcd_x, lcd_y, lcd_w, lcd_h, std::max(1.5f, 1.8f * s),
                       {4, 12, 24, 250}, {7, 20, 38, 252},
                       {26, 48, 82, 255}, {132, 185, 240, 180});

        const int show_idx = (is_playing && playing_idx >= 0 && playing_idx < kJukeboxTrackCount)
                             ? playing_idx : jukebox_selected;
        const auto& tr = kJukeboxTracks[show_idx];

        p.text(lcd_x + 12.0f * s, lcd_y + 9.0f * s, 11.5f * s,
               is_playing ? "NOW PLAYING  [N64 SSEQ]"
                          : "READY  [ENTER: PLAY / P: ALBUM]",
               is_playing ? Color4{96, 255, 178, 255} : Color4{255, 206, 92, 255}, true);

        const char* mode_lbl = is_album ? "ALBUM: AUTO-NEXT" : "MODE: REPEAT 1";
        float mw = p.measure_text(10.5f * s, mode_lbl) + 16.0f * s;
        float mh = 18.0f * s;
        float mx = lcd_x + lcd_w - mw - 10.0f * s;
        float my = lcd_y + 7.0f * s;
        draw_bevel_box(p, mx, my, mw, mh, std::max(1.0f, s),
                       is_album ? Color4{22, 108, 168, 245} : Color4{146, 92, 22, 245},
                       is_album ? Color4{12, 62, 108, 250}  : Color4{92, 54, 12, 250},
                       is_album ? Color4{118, 226, 255, 210} : Color4{255, 222, 118, 210},
                       {6, 16, 30, 220});
        p.text(mx + 8.0f * s, my + 3.0f * s, 10.5f * s, mode_lbl, {255, 255, 255, 255}, true);

        char hdr[96];
        std::snprintf(hdr, sizeof(hdr), "%02d. %s", tr.id + 1, tr.title);
        p.text(lcd_x + 12.0f * s, lcd_y + 30.0f * s, 20.0f * s, hdr, {255, 232, 118, 255}, true);

        char meta1[128];
        std::snprintf(meta1, sizeof(meta1), "Stages: %s   (%s)", tr.stages, tr.rom_id);
        p.text(lcd_x + 12.0f * s, lcd_y + 58.0f * s, 12.0f * s, meta1, {168, 224, 255, 255}, true);
        char meta2[128];
        std::snprintf(meta2, sizeof(meta2), "Style: %s", tr.style);
        p.text(lcd_x + 12.0f * s, lcd_y + 77.0f * s, 12.0f * s, meta2, {212, 228, 246, 255}, true);

        // Album Track Progress Bar + Time + Up Next
        const float pb_x = lcd_x + 12.0f * s;
        const float pb_y = lcd_y + 100.0f * s;
        const float pb_w = lcd_w - 24.0f * s;
        const float pb_h = 9.0f * s;
        draw_bevel_box(p, pb_x, pb_y, pb_w, pb_h, std::max(1.0f, s),
                       {6, 14, 30, 250}, {10, 24, 48, 250},
                       {36, 68, 112, 220}, {122, 176, 235, 150});
        const uint32_t show_dur_ms = is_playing ? dur_ms : static_cast<uint32_t>(tr.duration_sec) * 1000u;
        const uint32_t show_el_ms  = is_playing ? std::min(el_ms, show_dur_ms) : 0u;
        float frac = (show_dur_ms > 0) ? std::clamp(static_cast<float>(show_el_ms) / static_cast<float>(show_dur_ms), 0.0f, 1.0f) : 0.0f;
        if (frac > 0.002f) {
            float fw = std::max(3.0f * s, (pb_w - 2.0f * s) * frac);
            p.grad_rect(pb_x + 1.0f * s, pb_y + 1.0f * s, fw, pb_h - 2.0f * s,
                        {68, 230, 255, 255}, {255, 218, 86, 255},
                        {24, 156, 214, 255}, {224, 148, 42, 255});
        }

        char tbuf[48];
        uint32_t el_s = show_el_ms / 1000u;
        uint32_t du_s = show_dur_ms / 1000u;
        std::snprintf(tbuf, sizeof(tbuf), "%u:%02u / %u:%02u", el_s / 60u, el_s % 60u, du_s / 60u, du_s % 60u);
        p.text(pb_x, pb_y + 14.0f * s, 11.5f * s, tbuf, {218, 236, 255, 255}, true);

        char nbuf[96];
        if (is_album) {
            int nxt = (show_idx + 1) % kJukeboxTrackCount;
            std::snprintf(nbuf, sizeof(nbuf), "UP NEXT: %02d. %s", nxt + 1, kJukeboxTracks[nxt].title);
        } else {
            std::snprintf(nbuf, sizeof(nbuf), "REPEAT: LOOPING TRACK #%02d", show_idx + 1);
        }
        float nw = p.measure_text(11.5f * s, nbuf);
        p.text(pb_x + pb_w - nw, pb_y + 14.0f * s, 11.5f * s, nbuf,
               is_album ? Color4{128, 238, 255, 255} : Color4{255, 218, 116, 255}, true);

        // Animated 24-Band Metallic LED Spectrum Equalizer
        const float eq_x = lcd_x;
        const float eq_y = lcd_y + lcd_h + 10.0f * s;
        const float eq_w = lcd_w;
        const float eq_h = 56.0f * s;
        draw_bevel_box(p, eq_x, eq_y, eq_w, eq_h, std::max(1.0f, 1.4f * s),
                       {5, 11, 24, 248}, {8, 18, 36, 252},
                       {40, 68, 110, 220}, {120, 170, 225, 160});

        constexpr int kBars = 24;
        const float pad_eq = 10.0f * s;
        const float gap_eq = 3.0f * s;
        const float bar_w = (eq_w - 2.0f * pad_eq - (kBars - 1) * gap_eq) / static_cast<float>(kBars);
        const float max_bh = eq_h - 14.0f * s;
        const float tsec = static_cast<float>(ticks_ms) * 0.001f;
        for (int b = 0; b < kBars; ++b) {
            float bx_bar = eq_x + pad_eq + b * (bar_w + gap_eq);
            float level = 0.08f;
            if (is_playing) {
                float f1 = std::sin(tsec * (4.2f + b * 0.37f) + show_idx * 1.1f);
                float f2 = std::cos(tsec * (7.5f + b * 0.21f) - b * 0.45f);
                float env = 0.85f - 0.35f * std::fabs((b - 11.5f) / 11.5f);
                level = std::clamp((0.46f + 0.32f * f1 + 0.22f * f2) * env, 0.14f, 0.98f);
            }
            float bh_bar = max_bh * level;
            float by_bar = eq_y + eq_h - 7.0f * s - bh_bar;
            Color4 top_c = (level > 0.78f) ? Color4{255, 86, 62, 255}
                         : (level > 0.50f) ? Color4{255, 214, 62, 255}
                         : Color4{48, 232, 255, 255};
            Color4 bot_c = {18, 178, 128, 255};
            p.grad_rect(bx_bar, by_bar, bar_w, bh_bar, top_c, top_c, bot_c, bot_c);
            p.fill_rect(bx_bar, by_bar, bar_w, std::max(1.5f, 2.2f * s), {255, 255, 240, 235});
        }

        // Bottom Controls Strip inside Right Deck
        const float cy = eq_y + eq_h + 9.0f * s;
        const char* jb_ctrl = "ENTER: Play  |  P: Album  |  M: Mode  |  L/R: Skip  |  S: Stop";
        float jcw = p.measure_text(11.5f * s, jb_ctrl);
        p.text(eq_x + (eq_w - jcw) * 0.5f, cy, 11.5f * s, jb_ctrl,
               {212, 230, 252, 255}, true);
    }

    // ------------------------------------------------------------------------
    // PAGE 3: ABOUT THE GAME (4 ILLUSTRATED TABS)
    // ------------------------------------------------------------------------
    void render_about_page(const UiPainter& p, float bx, float by, float bw, float bh, float s) const {
        static const char* kAboutTabs[kAboutTabCount] = {
            "1. OVERVIEW & WORLD TOUR",
            "2. SOUNDTRACK & AUDIO",
            "3. ARCADE vs. N64",
            "4. HOW TO PLAY & CONTROLS",
        };

        const float sub_h = 34.0f * s;
        const float gap = 10.0f * s;
        const float sub_w = (bw - (kAboutTabCount - 1) * gap) / static_cast<float>(kAboutTabCount);
        for (int t = 0; t < kAboutTabCount; ++t) {
            float tx = bx + t * (sub_w + gap);
            bool active = (t == about_tab);
            if (active) {
                draw_selection_pill(p, tx, by, sub_w, sub_h, s);
            } else {
                draw_bevel_box(p, tx, by, sub_w, sub_h, std::max(1.0f, 1.3f * s),
                               {22, 46, 94, 232}, {12, 26, 58, 242},
                               {112, 160, 222, 165}, {6, 14, 32, 235});
            }
            float fsz = 12.5f * s;
            float tw = p.measure_text(fsz, kAboutTabs[t]);
            Color4 tc = active ? Color4{12, 18, 34, 255} : Color4{212, 230, 252, 255};
            p.text(tx + (sub_w - tw) * 0.5f, by + (sub_h - fsz) * 0.5f - 1.0f * s,
                   fsz, kAboutTabs[t], tc, !active);
        }

        const float cy = by + sub_h + 12.0f * s;
        const float ch = bh - sub_h - 12.0f * s;

        if (about_tab == 0) {
            // TAB 0: OVERVIEW & WORLD TOUR
            const float left_w = bw * 0.565f;
            const float right_x = bx + left_w + 16.0f * s;
            const float right_w = bw - left_w - 16.0f * s;
            draw_chrome_card(p, bx, cy, left_w, ch, s);

            float ty = cy + 16.0f * s;
            float lx = bx + 18.0f * s;
            p.text(lx, ty, 19.0f * s, "CRUIS'N WORLD (1996 ARCADE / 1998 N64)", {255, 224, 102, 255}, true);
            ty += 29.0f * s;
            p.fill_rect(lx, ty, left_w - 36.0f * s, std::max(1.0f, s), {95, 150, 215, 140});
            ty += 12.0f * s;

            static const char* kLines[] = {
                "Developed by Midway Games (arcade, 1996) under Eugene Jarvis's team and",
                "expanded for Nintendo 64 by Eurocom (1998), Cruis'n World takes the fast,",
                "over-the-top wheelie-popping spirit of Cruis'n USA across the entire globe.",
                "",
                "GLOBAL 15-STAGE TOUR:",
                "Race through 14 iconic earthbound destinations - Hawaii, Japan, Egypt,",
                "China, Kenya, Australia, New York, Germany, England, France, Italy,",
                "Russia, Mexico, and Florida - plus the N64-exclusive low-gravity Moon!",
                "",
                "25 PLAYABLE VEHICLES:",
                "Choose from 12 starting machines (muscle cars, exotics, pickups & vans)",
                "and unlock 13 wild secret vehicles including police cruisers, a school bus,",
                "NYC taxi, monster truck, alien saucer, and high-speed prototypes.",
                "",
                "THIS STATIC RECOMPILATION (v1.01):",
                "A native C++ / OpenGL 3.3 Core recompilation bringing full 16:9 widescreen,",
                "4K UHD resolution, 4x MSAA, 60 FPS smooth motion, and live SSEQ audio!",
            };
            for (const char* line : kLines) {
                if (!line[0]) { ty += 8.0f * s; continue; }
                bool hdr = (std::strncmp(line, "GLOBAL", 6) == 0 ||
                            std::strncmp(line, "25 PLAYABLE", 11) == 0 ||
                            std::strncmp(line, "THIS STATIC", 11) == 0);
                p.text(lx, ty, hdr ? 14.0f * s : 13.0f * s, line,
                       hdr ? Color4{110, 228, 255, 255} : Color4{226, 236, 252, 255}, true);
                ty += (hdr ? 21.0f : 19.5f) * s;
            }

            // Right: Two Stacked 3D Chrome-Framed 16:9 Visuals
            draw_chrome_card(p, right_x, cy, right_w, ch, s);
            const float iw = right_w - 24.0f * s;
            const float ih_img = std::min(iw * (9.0f / 16.0f), (ch - 36.0f * s) * 0.5f);
            const float adj_w = ih_img * (16.0f / 9.0f);
            const float img_x = right_x + (right_w - adj_w) * 0.5f;
            draw_framed_image(p, 2, img_x, cy + 12.0f * s, adj_w, ih_img, s,
                              "World Tour Highway Tribute Art");
            draw_framed_image(p, 3, img_x, cy + ch - 12.0f * s - ih_img, adj_w, ih_img, s,
                              p.has_live_race ? "Live Gameplay Screenshot (Auto-Captured)"
                                              : "Live Game Frame (Play a Race to Capture!)");
        } else if (about_tab == 1) {
            // TAB 1: SOUNDTRACK & AUDIO
            const float left_w = bw * 0.52f;
            const float right_x = bx + left_w + 16.0f * s;
            const float right_w = bw - left_w - 16.0f * s;
            draw_chrome_card(p, bx, cy, left_w, ch, s);

            float ty = cy + 16.0f * s;
            float lx = bx + 18.0f * s;
            p.text(lx, ty, 19.0f * s, "THE CRUIS'N WORLD SOUNDTRACK", {255, 224, 102, 255}, true);
            ty += 29.0f * s;
            p.fill_rect(lx, ty, left_w - 36.0f * s, std::max(1.0f, s), {95, 150, 215, 140});
            ty += 12.0f * s;

            static const char* kOstLines[] = {
                "COMPOSER & AUDIO HERITAGE:",
                "Originally composed for Midway's 1996 arcade cabinet by",
                "Vince Pontarelli, the Cruis'n World OST pairs every country",
                "with a high-tempo regional groove - Hawaiian steel drums,",
                "Euro club house, Egyptian beats, and NYC jazz-rock shuffle.",
                "",
                "EUROCOM N64 ARRANGEMENT:",
                "For the 1998 Nintendo 64 release, Eurocom rebuilt all 14",
                "themes as compact sequence + ADPCM banks (SSEQ) mixed",
                "live by the N64 Reality Signal Processor at 22 kHz stereo.",
                "",
                "LISTEN LIVE IN THE MUSIC PLAYER:",
                "Open the Music Player tab at the top of this menu to play",
                "every authentic N64 track directly from your ROM's SSEQ",
                "sound engine with a live 24-band metallic equalizer!",
            };
            for (const char* line : kOstLines) {
                if (!line[0]) { ty += 9.0f * s; continue; }
                bool hdr = (std::strncmp(line, "COMPOSER", 8) == 0 ||
                            std::strncmp(line, "EUROCOM", 7) == 0 ||
                            std::strncmp(line, "LISTEN", 6) == 0);
                p.text(lx, ty, hdr ? 14.0f * s : 13.0f * s, line,
                       hdr ? Color4{110, 228, 255, 255} : Color4{226, 236, 252, 255}, true);
                ty += (hdr ? 21.5f : 19.5f) * s;
            }

            // Right: Coastal Showcase Art + Complete 14-Track Directory
            draw_chrome_card(p, right_x, cy, right_w, ch, s);
            const float iw = right_w - 24.0f * s;
            const float ih_img = std::min(iw * (9.0f / 16.0f), 178.0f * s);
            const float adj_w = ih_img * (16.0f / 9.0f);
            draw_framed_image(p, 1, right_x + (right_w - adj_w) * 0.5f, cy + 12.0f * s, adj_w, ih_img, s,
                              "Vince Pontarelli / Eurocom N64 14-Track OST");

            float ty2 = cy + ih_img + 22.0f * s;
            p.text(right_x + 16.0f * s, ty2, 13.5f * s, "COMPLETE 14-TRACK DIRECTORY", {255, 220, 96, 255}, true);
            ty2 += 22.0f * s;
            const float col2_x = right_x + right_w * 0.51f;
            for (int i = 0; i < 7; ++i) {
                char lbuf[64], rbuf[64];
                std::snprintf(lbuf, sizeof(lbuf), "%02d. %s", i + 1, kJukeboxTracks[i].title);
                std::snprintf(rbuf, sizeof(rbuf), "%02d. %s", i + 8, kJukeboxTracks[i + 7].title);
                p.text(right_x + 16.0f * s, ty2 + i * 21.5f * s, 12.5f * s, lbuf, {222, 236, 252, 255}, true);
                p.text(col2_x,              ty2 + i * 21.5f * s, 12.5f * s, rbuf, {222, 236, 252, 255}, true);
            }
        } else if (about_tab == 2) {
            // TAB 2: ARCADE vs N64 DIFFERENCES
            draw_chrome_card(p, bx, cy, bw, ch, s);
            p.text(bx + 18.0f * s, cy + 14.0f * s, 18.5f * s, "ARCADE (1996) vs. NINTENDO 64 (1998) vs. RECOMP v1.00",
                   {255, 224, 102, 255}, true);

            const float tx0 = bx + 16.0f * s;
            const float tw = bw - 32.0f * s;
            const float ty0 = cy + 46.0f * s;
            const float row_h = 34.0f * s;
            const float c0 = tx0 + 10.0f * s;
            const float c1 = tx0 + tw * 0.19f;
            const float c2 = tx0 + tw * 0.46f;
            const float c3 = tx0 + tw * 0.74f;

            // Table Header
            p.grad_rect(tx0, ty0, tw, row_h,
                        {26, 68, 138, 250}, {18, 46, 104, 250},
                        {12, 30, 74, 250}, {18, 42, 96, 250});
            p.text(c0, ty0 + 9.0f * s, 13.0f * s, "FEATURE", {255, 224, 102, 255}, true);
            p.text(c1, ty0 + 9.0f * s, 13.0f * s, "1996 ARCADE (MIDWAY)", {165, 215, 255, 255}, true);
            p.text(c2, ty0 + 9.0f * s, 13.0f * s, "1998 N64 (EUROCOM)", {165, 215, 255, 255}, true);
            p.text(c3, ty0 + 9.0f * s, 13.0f * s, "RECOMP v1.00 (PC)", {120, 255, 190, 255}, true);

            struct DiffRow { const char* f; const char* arc; const char* n64; const char* rec; };
            static constexpr DiffRow kRows[7] = {
                {"Courses",      "14 World Tracks",           "15 Tracks (+ The Moon!)",     "All 15 in 16:9 Widescreen"},
                {"Vehicles",     "12 Playable Rides",         "25 Rides (12 + 13 Secret)",   "All 25 + Instant Unlock"},
                {"Upgrades",     "No Upgrades / Basic Paint", "Power LV 1-5 & 2-Tone Paint", "Full Paint & LV 1-5 Ready"},
                {"Game Modes",   "Race & Cruise the World",   "+ Championship, Practice, 4P","Full EEPROM Career Saves"},
                {"Resolution",   "512x400 CRT Arcade",        "320x240 Composite / S-Video", "Up to 4K UHD + 4x MSAA"},
                {"Frame Rate",   "57 Hz Arcade Hardware",     "~25-30 FPS Variable",         "Locked 60 FPS Smooth GPU"},
                {"Soundtrack",   "Midway DCS Streamed Audio", "22 kHz N64 SSEQ Synth",       "Authentic SSEQ + Jukebox"},
            };

            for (int i = 0; i < 7; ++i) {
                float ry = ty0 + (i + 1) * row_h;
                p.fill_rect(tx0, ry, tw, row_h, (i % 2 == 0) ? Color4{12, 26, 56, 215} : Color4{18, 36, 74, 215});
                p.fill_rect(tx0, ry + row_h - 1.0f, tw, 1.0f, {70, 110, 165, 95});
                p.text(c0, ry + 9.0f * s, 13.0f * s, kRows[i].f,   {255, 220, 102, 255}, true);
                p.text(c1, ry + 9.0f * s, 12.5f * s, kRows[i].arc, {212, 226, 246, 255}, true);
                p.text(c2, ry + 9.0f * s, 12.5f * s, kRows[i].n64, {220, 236, 255, 255}, true);
                p.text(c3, ry + 9.0f * s, 12.5f * s, kRows[i].rec, {146, 250, 194, 255}, true);
            }

            // Bottom Showcase Banner Strip
            const float bot_y = ty0 + 8 * row_h + 12.0f * s;
            const float bot_h = cy + ch - bot_y - 12.0f * s;
            const float thumb_w = bot_h * (16.0f / 9.0f);
            draw_framed_image(p, 1, tx0, bot_y, thumb_w, bot_h, s, nullptr);
            draw_framed_image(p, 2, tx0 + tw - thumb_w, bot_y, thumb_w, bot_h, s, nullptr);
            const float mid_x = tx0 + thumb_w + 20.0f * s;
            p.text(mid_x, bot_y + 6.0f * s, 14.5f * s, "THE BEST OF BOTH WORLDS", {116, 230, 255, 255}, true);
            p.text(mid_x, bot_y + 29.0f * s, 12.5f * s,
                   "Eurocom's expanded N64 content (Moon, 25 cars, LV 1-5 &",
                   {226, 238, 252, 255}, true);
            p.text(mid_x, bot_y + 49.0f * s, 12.5f * s,
                   "Championship) now runs with silky 60 FPS arcade fluidity,",
                   {226, 238, 252, 255}, true);
            p.text(mid_x, bot_y + 69.0f * s, 12.5f * s,
                   "vibrant arcade colors, 16:9 widescreen & crisp 4K UHD!",
                   {150, 245, 192, 255}, true);
        } else {
            // TAB 3: HOW TO PLAY & CONTROLS
            const float left_w = bw * 0.49f;
            const float right_x = bx + left_w + 16.0f * s;
            const float right_w = bw - left_w - 16.0f * s;

            draw_chrome_card(p, bx, cy, left_w, ch, s);
            float lx = bx + 18.0f * s;
            float ty = cy + 15.0f * s;
            p.text(lx, ty, 17.5f * s, "DRIVING INSTRUCTIONS & PRO TIPS", {255, 224, 102, 255}, true);
            ty += 27.0f * s;
            p.fill_rect(lx, ty, left_w - 36.0f * s, std::max(1.0f, s), {95, 150, 215, 140});
            ty += 10.0f * s;

            static const char* kTips[] = {
                "WHEELIE TURBO BOOST:",
                "Double-tap Gas (Up / Space / A / RT) to pop a wheelie!",
                "Gives instant launch speed and lets you vault over rival traffic.",
                "",
                "MID-AIR 360 FLIPS (+2 SECONDS BONUS):",
                "Double-tap Gas right as you launch off hills, ramps, or jumps to",
                "perform front flips and barrel rolls. Land cleanly for +2s time!",
                "",
                "CHAMPIONSHIP & UNLOCK PROGRESSION:",
                "Win points across the World Championship (Beginner / Expert / Pro)",
                "to unlock Engine Power Levels (LV 1-5), Custom Two-Tone Paint,",
                "Florida, The Moon, and all 13 Secret Vehicles - or toggle them",
                "instantly in the save-safe Unlockables tab!",
                "",
                "CAR SELECT CUSTOMIZATION:",
                "Cycle body & racing stripe colors (Q/E or LB/RB) and tune your",
                "unlocked Engine Power Level LV 1-5 (C/V or Y/RT/LT).",
            };
            for (const char* line : kTips) {
                if (!line[0]) { ty += 7.0f * s; continue; }
                bool hdr = (line[std::strlen(line) - 1] == ':');
                p.text(lx, ty, hdr ? 13.5f * s : 12.5f * s, line,
                       hdr ? Color4{110, 228, 255, 255} : Color4{226, 236, 252, 255}, true);
                ty += (hdr ? 20.5f : 18.5f) * s;
            }

            // Right: Full Keyboard & Gamepad Controls Table + Framed Live Preview
            draw_chrome_card(p, right_x, cy, right_w, ch, s);
            float rx = right_x + 16.0f * s;
            float rty = cy + 15.0f * s;
            p.text(rx, rty, 17.5f * s, "KEYBOARD & GAMEPAD CONTROLS", {255, 224, 102, 255}, true);
            rty += 30.0f * s;

            struct CtrlRow { const char* act; const char* kb; const char* pad; };
            static constexpr CtrlRow kCtrls[9] = {
                {"Steer",              "Arrows / WASD",   "Left Stick / D-Pad"},
                {"Gas / Wheelie (2x)", "Up / Space / Z",  "A / RT"},
                {"Brake / Reverse",    "Down / X",        "B / X / LT"},
                {"Change Camera",      "Shift",           "Y"},
                {"Start / Pause",      "Enter",           "Start"},
                {"Car Paint (Select)", "Q / E",           "LB / RB"},
                {"Power LV (Select)",  "C / V",           "Y / RT / LT"},
                {"Recomp Menu",        "F1 / Esc",        "Back + Start"},
                {"Fullscreen / Shot",  "F11 / F12",       "Alt+Enter"},
            };

            const float cw = right_w - 32.0f * s;
            const float rh = 25.0f * s;
            p.grad_rect(rx, rty, cw, rh, {24, 62, 128, 245}, {16, 42, 94, 245}, {10, 26, 66, 245}, {16, 38, 86, 245});
            p.text(rx + 8.0f * s,      rty + 5.0f * s, 12.0f * s, "ACTION",   {255, 224, 102, 255}, true);
            p.text(rx + cw * 0.42f,    rty + 5.0f * s, 12.0f * s, "KEYBOARD", {156, 220, 255, 255}, true);
            p.text(rx + cw * 0.72f,    rty + 5.0f * s, 12.0f * s, "GAMEPAD",  {156, 220, 255, 255}, true);

            for (int i = 0; i < 9; ++i) {
                float y = rty + (i + 1) * rh;
                p.fill_rect(rx, y, cw, rh, (i % 2 == 0) ? Color4{11, 24, 52, 215} : Color4{17, 34, 70, 215});
                p.text(rx + 8.0f * s,   y + 5.0f * s, 12.0f * s, kCtrls[i].act, {236, 244, 255, 255}, true);
                p.text(rx + cw * 0.42f, y + 5.0f * s, 12.0f * s, kCtrls[i].kb,  {255, 218, 104, 255}, true);
                p.text(rx + cw * 0.72f, y + 5.0f * s, 12.0f * s, kCtrls[i].pad, {146, 244, 194, 255}, true);
            }

            const float f_y = rty + 10.0f * rh + 10.0f * s;
            const float f_h = cy + ch - f_y - 12.0f * s;
            const float f_w = std::min(cw, f_h * (16.0f / 9.0f));
            draw_framed_image(p, 3, rx + (cw - f_w) * 0.5f, f_y, f_w, f_h, s,
                              p.has_live_race ? "Live Race Preview" : "Arcade Racing Preview");
        }
    }
};

inline MenuState g_menu{};

}  // namespace qol
