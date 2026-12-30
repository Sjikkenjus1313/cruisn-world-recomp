// SPDX-License-Identifier: GPL-2.0-or-later
// Cruis'n World (USA) Static Recompilation — Native SDL2 + OpenGL 3.3 Core Host
#ifndef SDL_MAIN_HANDLED
#define SDL_MAIN_HANDLED
#endif
#include "audio_out.hpp"
#include "controller100.hpp"
#include "cruisn_world_icon_rgba.hpp"
#include "f3dex2.hpp"
#include "gl_renderer.hpp"
#include "hd_graphics.hpp"
#include "os_hle.hpp"
#include "qol_settings.hpp"
#include "recomp.h"
#include "funcs.h"

#include <SDL.h>
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

static constexpr uint16_t BTN_CRIGHT = 0x0001;
static constexpr uint16_t BTN_CLEFT  = 0x0002;
static constexpr uint16_t BTN_CDOWN  = 0x0004;
static constexpr uint16_t BTN_CUP    = 0x0008;
static constexpr uint16_t BTN_R      = 0x0010;
static constexpr uint16_t BTN_L      = 0x0020;
static constexpr uint16_t BTN_DRIGHT = 0x0100;
static constexpr uint16_t BTN_DLEFT  = 0x0200;
static constexpr uint16_t BTN_DDOWN  = 0x0400;
static constexpr uint16_t BTN_DUP    = 0x0800;
static constexpr uint16_t BTN_START  = 0x1000;
static constexpr uint16_t BTN_Z      = 0x2000;
static constexpr uint16_t BTN_B      = 0x4000;
static constexpr uint16_t BTN_A      = 0x8000;

static void sigint_handler(int) {
    cw_hle::notify_shutdown();
    std::_Exit(0);
}

static bool load_and_normalize_rom(const fs::path& p, std::vector<uint8_t>& out) {
    std::ifstream f(p, std::ios::binary | std::ios::ate);
    if (!f) return false;
    auto sz = f.tellg();
    if (sz != 12582912) return false;
    out.resize(static_cast<size_t>(sz));
    f.seekg(0);
    if (!f.read(reinterpret_cast<char*>(out.data()), sz)) return false;

    // Normalize .v64 (byte-swapped 16-bit) or .n64 (little-endian 32-bit) to big-endian .z64
    if (out[0] == 0x37 && out[1] == 0x80 && out[2] == 0x40 && out[3] == 0x12) {
        for (size_t i = 0; i + 1 < out.size(); i += 2) std::swap(out[i], out[i + 1]);
    } else if (out[0] == 0x40 && out[1] == 0x12 && out[2] == 0x37 && out[3] == 0x80) {
        for (size_t i = 0; i + 3 < out.size(); i += 4) {
            std::swap(out[i], out[i + 3]);
            std::swap(out[i + 1], out[i + 2]);
        }
    }
    if (!(out[0] == 0x80 && out[1] == 0x37 && out[2] == 0x12 && out[3] == 0x40)) return false;
    // Verify NCWE (Cruis'n World USA)
    if (std::memcmp(&out[0x3B], "NCWE", 4) != 0) return false;
    return true;
}

static fs::path find_rom(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "--rom" && i + 1 < argc) {
            return fs::path(argv[i + 1]);
        }
    }
    std::vector<fs::path> dirs;
    if (argc > 0 && argv[0] && argv[0][0]) {
        std::error_code ec;
        fs::path exe_dir = fs::weakly_canonical(fs::path(argv[0]), ec).parent_path();
        if (!exe_dir.empty()) {
            dirs.push_back(exe_dir / "rom");
            dirs.push_back(exe_dir);
            dirs.push_back(exe_dir.parent_path());
            dirs.push_back(exe_dir.parent_path().parent_path());
        }
    }
    dirs.push_back(fs::current_path() / "rom");
    dirs.push_back(fs::current_path());
    dirs.push_back(fs::current_path().parent_path());
    dirs.push_back(fs::current_path().parent_path().parent_path());
    for (const auto& d : dirs) {
        std::error_code ec;
        if (d.empty() || !fs::is_directory(d, ec)) continue;
        for (const auto& ent : fs::directory_iterator(d, ec)) {
            if (!ent.is_regular_file(ec)) continue;
            auto ext = ent.path().extension().string();
            for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (ext == ".z64" || ext == ".v64" || ext == ".n64") {
                std::vector<uint8_t> tmp;
                if (load_and_normalize_rom(ent.path(), tmp)) {
                    return ent.path();
                }
            }
        }
    }
    return {};
}

static void poll_input(SDL_GameController* pad, bool is_racing) {
    const uint8_t* ks = SDL_GetKeyboardState(nullptr);
    uint16_t btns = 0;
    int8_t sx = 0, sy = 0;

    if (ks[SDL_SCANCODE_LEFT]  || ks[SDL_SCANCODE_A]) { btns |= BTN_DLEFT;  sx = -80; }
    if (ks[SDL_SCANCODE_RIGHT] || ks[SDL_SCANCODE_D]) { btns |= BTN_DRIGHT; sx =  80; }
    if (ks[SDL_SCANCODE_UP]    || ks[SDL_SCANCODE_W]) {
        // In Cruis'n World, A (0x8000) is Gas/Accelerate (double-tap A for wheelie/boost!)
        if (is_racing) { btns |= BTN_A; sy = 80; }
        else { btns |= BTN_DUP; sy = 80; }
    }
    if (ks[SDL_SCANCODE_DOWN]  || ks[SDL_SCANCODE_S]) {
        // In Cruis'n World, B (0x4000) is Brake
        if (is_racing) { btns |= BTN_B; sy = -80; }
        else { btns |= BTN_DDOWN; sy = -80; }
    }
    if (ks[SDL_SCANCODE_RETURN] || ks[SDL_SCANCODE_KP_ENTER]) btns |= BTN_START;
    if (ks[SDL_SCANCODE_SPACE]  || ks[SDL_SCANCODE_Z] || ks[SDL_SCANCODE_J]) {
        btns |= BTN_A;
    }
    if (ks[SDL_SCANCODE_X] || ks[SDL_SCANCODE_K] || ks[SDL_SCANCODE_BACKSPACE]) {
        btns |= BTN_B;
    }
    if (ks[SDL_SCANCODE_LSHIFT] || ks[SDL_SCANCODE_RSHIFT]) btns |= BTN_Z;
    if (ks[SDL_SCANCODE_Q]) btns |= BTN_L;
    if (ks[SDL_SCANCODE_E]) btns |= BTN_R;
    if (ks[SDL_SCANCODE_C]) btns |= BTN_CUP;
    if (ks[SDL_SCANCODE_V]) btns |= BTN_CDOWN;
    if (ks[SDL_SCANCODE_1]) btns |= BTN_CLEFT;
    if (ks[SDL_SCANCODE_2]) btns |= BTN_CRIGHT;

    if (pad) {
        cusa100pad::Input in{};
        in.lx = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTX);
        in.ly = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_LEFTY);
        in.lt = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_TRIGGERLEFT);
        in.rt = SDL_GameControllerGetAxis(pad, SDL_CONTROLLER_AXIS_TRIGGERRIGHT);
        in.a  = SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_A) != 0;
        in.b  = SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_B) != 0;
        in.x  = SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_X) != 0;
        in.y  = SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_Y) != 0;
        in.lb = SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_LEFTSHOULDER) != 0;
        in.rb = SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER) != 0;
        in.start = SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_START) != 0;
        in.back  = SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_BACK) != 0;
        if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_DPAD_LEFT))  in.lx = -30000;
        if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_DPAD_RIGHT)) in.lx =  30000;
        if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_DPAD_UP))    in.ly = -30000;
        if (SDL_GameControllerGetButton(pad, SDL_CONTROLLER_BUTTON_DPAD_DOWN))  in.ly =  30000;
        auto g = cusa100pad::map(in, is_racing, BTN_A, BTN_B);
        if (is_racing) {
            // Map A / RT -> Gas (BTN_A), B / X / LT -> Brake (BTN_B) for Cruis'n World
            if (in.a || in.rt > 4000) btns |= BTN_A;
            if (in.b || in.x || in.lt > 4000) btns |= BTN_B;
            if (in.y) btns |= BTN_Z;
            if (in.start) btns |= BTN_START;
            if (in.lb) btns |= BTN_L;
            if (in.rb) btns |= BTN_R;
            if (g.x != 0) sx = g.x;
        } else {
            btns |= g.buttons;
            if (in.b) btns |= BTN_B;
            if (in.lb) btns |= BTN_L;                  // Car Select: Primary Paint Color
            if (in.rb) btns |= BTN_R;                  // Car Select: Secondary / Stripe Paint Color
            if (in.y || in.rt > 4000) btns |= BTN_CUP; // Car Select: Power Level Up (LV 1-5)
            if (in.lt > 4000) btns |= BTN_CDOWN;       // Car Select: Power Level Down (LV 1-5)
            if (g.x != 0) sx = g.x;
            if (g.y != 0) sy = g.y;
        }
    }

    cw_hle::g_input.buttons.store(btns, std::memory_order_relaxed);
    cw_hle::g_input.stick_x.store(sx, std::memory_order_relaxed);
    cw_hle::g_input.stick_y.store(sy, std::memory_order_relaxed);
}

int main(int argc, char** argv) {
    std::signal(SIGINT, sigint_handler);

    fs::path rom_path = find_rom(argc, argv);
    if (rom_path.empty() || !load_and_normalize_rom(rom_path, cw_hle::g_rom_be)) {
        const char* msg = "Could not locate valid Cruis'n World (USA) ROM (.z64/.v64/.n64).\n"
                          "Place your legal ROM in ./rom/ or alongside CruisnWorld.exe.";
        std::fprintf(stderr, "ERROR: %s\n", msg);
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Cruis'n World Recomp", msg, nullptr);
        return 1;
    }
    std::printf("[CruisnWorld] Loaded ROM: %s (%zu bytes)\n", rom_path.string().c_str(), cw_hle::g_rom_be.size());
    std::fflush(stdout);

    if (argc > 0 && argv[0] && argv[0][0]) {
        std::error_code ec;
        fs::path exe_dir = fs::weakly_canonical(fs::path(argv[0]), ec).parent_path();
        if (!exe_dir.empty()) {
            cw_hle::set_eeprom_path((exe_dir / "cruisn_world.eep").string());
        }
    }

    qol::load_settings(qol::g_settings);
    const bool autotest = (std::getenv("CW_AUTOTEST") != nullptr);
    if (std::getenv("CW_AUTOTEST_FAST") != nullptr) {
        cw_hle::g_autotest_fast.store(true, std::memory_order_relaxed);
    }
    const char* shot_dir_env = std::getenv("CW_SHOT_DIR");
    std::string shot_dir = shot_dir_env ? shot_dir_env : "shots";
    const bool autotest_audio = (std::getenv("CW_AUTOTEST_AUDIO") != nullptr);
    if (autotest) {
        if (!autotest_audio) cw_audio::output().set_headless(true);
        fs::create_directories(shot_dir);
        qol::g_settings.res_scale = 3;  // Crisp 1280x720 for verification screenshots
        qol::g_settings.aspect_mode = qol::ASPECT_16_9;
    }

    SDL_SetHint(SDL_HINT_WINDOWS_DPI_AWARENESS, "permonitorv2");
    uint32_t sdl_flags = SDL_INIT_VIDEO | SDL_INIT_GAMECONTROLLER | SDL_INIT_EVENTS;
    if (!autotest || autotest_audio) sdl_flags |= SDL_INIT_AUDIO;
    if (SDL_Init(sdl_flags) != 0) {
        std::fprintf(stderr, "[SDL] Init failed: %s\n", SDL_GetError());
        return 1;
    }

    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);

    int init_w = 1280, init_h = 720;
    if (const char* ew = std::getenv("CW_WIN_W")) init_w = std::clamp(std::atoi(ew), 320, 3840);
    if (const char* eh = std::getenv("CW_WIN_H")) init_h = std::clamp(std::atoi(eh), 240, 2160);
    uint32_t win_flags = SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI;
    if (autotest) {
        win_flags |= SDL_WINDOW_HIDDEN;
    } else if (qol::g_settings.fullscreen) {
        win_flags |= SDL_WINDOW_FULLSCREEN_DESKTOP;
    }
    SDL_Window* win = SDL_CreateWindow("Cruis'n World Recomp v1.01",
                                       SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                       init_w, init_h, win_flags);
    if (!win) {
        std::fprintf(stderr, "[SDL] CreateWindow failed: %s\n", SDL_GetError());
        SDL_Quit();
        return 1;
    }
    // Set embedded Cruis'n World window / taskbar icon
    if (SDL_Surface* icon_surf = SDL_CreateRGBSurfaceFrom(
            const_cast<uint8_t*>(cw_icon::kRgba),
            cw_icon::kWidth, cw_icon::kHeight, 32, cw_icon::kWidth * 4,
            0x000000FFu, 0x0000FF00u, 0x00FF0000u, 0xFF000000u)) {
        SDL_SetWindowIcon(win, icon_surf);
        SDL_FreeSurface(icon_surf);
    }
    SDL_GLContext gl_ctx = SDL_GL_CreateContext(win);
    if (!gl_ctx) {
        std::fprintf(stderr, "[SDL] GL Context failed: %s\n", SDL_GetError());
        SDL_DestroyWindow(win);
        SDL_Quit();
        return 1;
    }
    SDL_GL_SetSwapInterval(autotest ? 0 : 1);

    glr::Renderer renderer;
    if (!renderer.init()) {
        std::fprintf(stderr, "[GL] Renderer init failed.\n");
        SDL_GL_DeleteContext(gl_ctx);
        SDL_DestroyWindow(win);
        SDL_Quit();
        return 1;
    }
    std::printf("[GL] OpenGL 3.3 Core renderer initialized (%s / %s)\n",
                reinterpret_cast<const char*>(glGetString(GL_VENDOR)),
                reinterpret_cast<const char*>(glGetString(GL_RENDERER)));
    std::fflush(stdout);

    SDL_GameController* pad = nullptr;
    for (int i = 0; i < SDL_NumJoysticks(); ++i) {
        if (SDL_IsGameController(i)) {
            pad = SDL_GameControllerOpen(i);
            if (pad) break;
        }
    }

    // Allocate 8 MiB RDRAM and initialize boot segment + CIC-6106 IPL3 state
    std::vector<uint8_t> rdram(0x00800000u, 0);
    cw_hle::init_rdram_from_rom(rdram.data());

    // Launch EmuThread at real boot entrypoint 0x802AD400!
    std::thread emu_thread([&]() {
        recomp_context ctx{};
        ctx.r29 = S32(0x80150400u);
        std::printf("[EmuThread] Starting func_802AD400...\n");
        std::fflush(stdout);
        func_802AD400(rdram.data(), &ctx);
        std::printf("[EmuThread] func_802AD400 returned!\n");
        std::fflush(stdout);
    });
    emu_thread.detach();

    uint64_t last_rendered_serial = 0;
    auto last_frame_tp = std::chrono::steady_clock::now();
    auto fps_window_tp = last_frame_tp;
    uint32_t fps_frames = 0;
    float cur_fps = 60.0f;
    std::shared_ptr<const glr::SceneFrame> cur_scene;
    uint64_t autotest_max_frames = 900;
    if (const char* mf = std::getenv("CW_AUTOTEST_FRAMES")) {
        autotest_max_frames = static_cast<uint64_t>(std::max(60, std::atoi(mf)));
    }
    const bool menu_shot_mode = (std::getenv("CW_MENU_SHOT") != nullptr);
    const bool jb_autotest_mode = (std::getenv("CW_JUKEBOX_AUTOTEST") != nullptr);
    bool jb_autotest_started = false;
    auto jb_autotest_tp = std::chrono::steady_clock::now();
    bool menu_shots_done = false;
    uint64_t last_shot_frame = 0;

    while (cw_hle::g_running.load(std::memory_order_acquire) &&
           !qol::g_quit_requested.load(std::memory_order_acquire)) {
        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_QUIT) {
                cw_hle::notify_shutdown();
            } else if (ev.type == SDL_KEYDOWN && !ev.key.repeat) {
                if (ev.key.keysym.sym == SDLK_F12) {
                    std::string p = "screenshot_" + std::to_string(cw_hle::g_gfx_frames.load()) + ".bmp";
                    renderer.save_scene_screenshot_bmp(p);
                    std::printf("[Screenshot] Saved %s\n", p.c_str());
                    std::fflush(stdout);
                } else {
                    qol::g_menu.handle_key(ev.key.keysym.sym, static_cast<SDL_Keymod>(ev.key.keysym.mod), qol::g_settings, win);
                }
            } else if (ev.type == SDL_CONTROLLERDEVICEADDED && !pad) {
                pad = SDL_GameControllerOpen(ev.cdevice.which);
            } else if (ev.type == SDL_CONTROLLERDEVICEREMOVED && pad) {
                if (SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pad)) == ev.cdevice.which) {
                    SDL_GameControllerClose(pad);
                    pad = nullptr;
                }
            }
        }

        uint64_t gframes = cw_hle::g_gfx_frames.load(std::memory_order_relaxed);
        bool is_racing = (cur_scene && cur_scene->is_racing);

        if (autotest) {
            // Scripted input sequence to progress Boot -> Title -> Mode/Track/Car Select -> Race!
            uint16_t btns = 0;
            int8_t sx = 0, sy = 0;
            if (!is_racing) {
                // Periodically tap START / A to advance past logos, title screen, and menus
                uint64_t phase = gframes % 40;
                if (gframes >= 40 && phase >= 10 && phase < 18) {
                    btns = (gframes < 180) ? BTN_START : BTN_A;
                }
                if (gframes >= 180 && phase >= 26 && phase < 32) {
                    btns = BTN_START;
                }
            } else {
                // Active race! Hold Gas (BTN_A in Cruis'n World!) and steer gently!
                btns = BTN_A;
                sy = 80;
                if ((gframes / 60) % 2 == 0) sx = 10;
                else sx = -10;
            }
            cw_hle::g_input.buttons.store(btns, std::memory_order_relaxed);
            cw_hle::g_input.stick_x.store(sx, std::memory_order_relaxed);
            cw_hle::g_input.stick_y.store(sy, std::memory_order_relaxed);
        } else {
            qol::g_menu.poll_gamepad(pad, qol::g_settings, win);
            if (!qol::g_menu_open.load(std::memory_order_acquire)) {
                poll_input(pad, is_racing);
            } else {
                cw_hle::g_input.buttons.store(0, std::memory_order_relaxed);
                cw_hle::g_input.stick_x.store(0, std::memory_order_relaxed);
                cw_hle::g_input.stick_y.store(0, std::memory_order_relaxed);
            }
        }

        uint64_t cur_serial = 0;
        {
            std::lock_guard<std::mutex> lk(glr::g_bridge.mtx);
            if (glr::g_bridge.published) {
                cur_scene = glr::g_bridge.published;
                cur_serial = glr::g_bridge.serial;
            }
        }
        if (cur_serial != last_rendered_serial) {
            last_rendered_serial = cur_serial;
            last_frame_tp = std::chrono::steady_clock::now();
        }

        int dw = 1280, dh = 720;
        SDL_GL_GetDrawableSize(win, &dw, &dh);
        if (dw < 1 || dh < 1) { dw = 1280; dh = 720; }

        const bool fast_headless = cw_hle::g_autotest_fast.load(std::memory_order_relaxed);
        bool take_shot = false;
        if (autotest && cur_scene && gframes > 0 && gframes != last_shot_frame) {
            take_shot = (gframes == 140 || gframes == 280 || gframes == 360 ||
                         gframes == 440 || gframes == 600 || gframes == 750 ||
                         gframes == 1500 || gframes == 2500 ||
                         gframes == autotest_max_frames - 1);
        }

        if (cur_scene && (!fast_headless || take_shot)) {
            float interp_t = 1.0f;
            if (qol::g_settings.fps_mode == qol::FPS_SMOOTH_60 && cur_scene->interp_ready && !autotest) {
                auto elapsed_us = std::chrono::duration_cast<std::chrono::microseconds>(
                    std::chrono::steady_clock::now() - last_frame_tp).count();
                interp_t = std::clamp(static_cast<float>(elapsed_us) / 33333.0f, 0.0f, 1.0f);
            }
            int fbw = 0, fbh = 0;
            renderer.render_frame(*cur_scene, interp_t, dw, dh, qol::g_settings, false, fbw, fbh);

            if (take_shot) {
                last_shot_frame = gframes;
                char buf[256];
                std::snprintf(buf, sizeof(buf), "%s/frame_%04llu_seg%u.bmp",
                              shot_dir.c_str(), (unsigned long long)gframes, cur_scene->overlay_seg);
                renderer.save_scene_screenshot_bmp(buf);
                std::printf("[Autotest] Saved %s (racing=%d cmds=%zu verts=%zu)\n",
                            buf, cur_scene->is_racing ? 1 : 0, cur_scene->cmds.size(), cur_scene->verts.size());
                std::fflush(stdout);
            }
        } else if (!cur_scene && !fast_headless) {
            glViewport(0, 0, dw, dh);
            glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
            glClear(GL_COLOR_BUFFER_BIT);
        }

        const bool menu_open = qol::g_menu_open.load(std::memory_order_acquire);
        if (menu_open || qol::g_settings.show_fps) {
            renderer.begin_ui();
            auto painter = renderer.make_ui_painter();
            if (menu_open) {
                qol::g_menu.render(painter, dw, dh, qol::g_settings, SDL_GetTicks());
            } else if (qol::g_settings.show_fps) {
                const float sc = std::clamp(std::min(dw / 1280.0f, dh / 720.0f), 0.7f, 4.0f);
                char fps_buf[32];
                std::snprintf(fps_buf, sizeof(fps_buf), "%.0f FPS", cur_fps);
                float fsz = 16.0f * sc;
                float tw = painter.measure_text(fsz, fps_buf);
                float bw = tw + 18.0f * sc;
                float bh = fsz + 10.0f * sc;
                float bx = static_cast<float>(dw) - bw - 14.0f * sc;
                float by = 12.0f * sc;
                painter.grad_rect(bx, by, bw, bh,
                                  {14, 30, 68, 210}, {10, 22, 52, 210},
                                  {6, 14, 34, 228}, {8, 18, 42, 228});
                painter.fill_rect(bx, by, bw, std::max(1.0f, 1.5f * sc), {255, 212, 86, 235});
                painter.text(bx + 9.0f * sc, by + 4.5f * sc, fsz, fps_buf, {120, 255, 190, 255}, true);
            }
            renderer.flush_ui(dw, dh);
        }

        if (jb_autotest_mode && !jb_autotest_started && cur_scene && gframes >= 90) {
            jb_autotest_started = true;
            jb_autotest_tp = std::chrono::steady_clock::now();
            qol::g_menu.page = qol::MenuState::kPageJukebox;
            qol::g_menu.jukebox_selected = 7;  // Start at #08 "Cruis'n Shuffle"
            qol::g_jukebox.active.store(true, std::memory_order_release);
            qol::g_menu_open.store(true, std::memory_order_release);
            qol::g_jukebox.request_play_album(7);
            std::printf("[JukeboxTest] Opened ESC Jukebox & started Playable Album at track #08\n");
            std::fflush(stdout);
        }
        if (jb_autotest_mode && jb_autotest_started) {
            auto jb_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - jb_autotest_tp).count();
            if (jb_ms >= 8500) {
                if (cur_scene) {
                    renderer.begin_ui();
                    auto pt = renderer.make_ui_painter();
                    qol::g_menu.render(pt, dw, dh, qol::g_settings, 12345u);
                    renderer.flush_ui(dw, dh);
                    std::string full = shot_dir + "/jukebox_album.bmp";
                    renderer.save_window_screenshot_bmp(full, dw, dh);
                    std::printf("[JukeboxTest] Saved %s (playing_idx=%d, elapsed_ms=%u)\n",
                                full.c_str(),
                                qol::g_jukebox.playing_idx.load(),
                                qol::g_jukebox.elapsed_ms.load());
                    std::fflush(stdout);
                }
                qol::g_menu.close_menu();
                break;
            }
        }

        if (menu_shot_mode && !menu_shots_done && cur_scene && gframes >= 145) {
            menu_shots_done = true;
            qol::g_menu_open.store(true, std::memory_order_release);
            auto snap_page = [&](const char* fname, int pg, int ab_tab, bool jb_play) {
                qol::g_menu.page = pg;
                qol::g_menu.about_tab = ab_tab;
                qol::g_jukebox.active.store(pg == qol::MenuState::kPageJukebox, std::memory_order_release);
                if (jb_play) {
                    qol::g_menu.jukebox_selected = 7;
                    qol::g_jukebox.request_play(7);
                    std::this_thread::sleep_for(std::chrono::milliseconds(140));
                }
                int fbw = 0, fbh = 0;
                renderer.render_frame(*cur_scene, 1.0f, dw, dh, qol::g_settings, false, fbw, fbh);
                renderer.begin_ui();
                auto pt = renderer.make_ui_painter();
                qol::g_menu.render(pt, dw, dh, qol::g_settings, 12345u);
                renderer.flush_ui(dw, dh);
                std::string full = shot_dir + "/" + fname;
                renderer.save_window_screenshot_bmp(full, dw, dh);
                std::printf("[MenuShot] Saved %s (%dx%d)\n", full.c_str(), dw, dh);
                std::fflush(stdout);
            };
            snap_page("menu_0_settings.bmp",    qol::MenuState::kPageSettings,    0, false);
            snap_page("menu_1_unlockables.bmp", qol::MenuState::kPageUnlockables, 0, false);
            snap_page("menu_2_jukebox.bmp",     qol::MenuState::kPageJukebox,     0, true);
            snap_page("menu_3_about_0.bmp",     qol::MenuState::kPageAbout,       0, false);
            snap_page("menu_3_about_1.bmp",     qol::MenuState::kPageAbout,       1, false);
            snap_page("menu_3_about_2.bmp",     qol::MenuState::kPageAbout,       2, false);
            snap_page("menu_3_about_3.bmp",     qol::MenuState::kPageAbout,       3, false);
            qol::g_menu.close_menu();
            break;
        }

        ++fps_frames;
        auto now_fps = std::chrono::steady_clock::now();
        auto fps_ms = std::chrono::duration_cast<std::chrono::milliseconds>(now_fps - fps_window_tp).count();
        if (fps_ms >= 400) {
            cur_fps = static_cast<float>(fps_frames) * 1000.0f / static_cast<float>(fps_ms);
            fps_frames = 0;
            fps_window_tp = now_fps;
        }

        if (!fast_headless || take_shot) {
            SDL_GL_SwapWindow(win);
        } else {
            std::this_thread::sleep_for(std::chrono::microseconds(200));
        }
        if (!cur_scene) {
            std::this_thread::sleep_for(std::chrono::milliseconds(4));
        }

        if (autotest && gframes >= autotest_max_frames) {
            std::printf("[Autotest] Reached %llu frames, exiting cleanly.\n", (unsigned long long)gframes);
            std::fflush(stdout);
            break;
        }
    }

    cw_hle::notify_shutdown();
    cw_audio::output().close();
    renderer.shutdown();
    if (pad) SDL_GameControllerClose(pad);
    SDL_GL_DeleteContext(gl_ctx);
    SDL_DestroyWindow(win);
    SDL_Quit();
    std::_Exit(0);
}
