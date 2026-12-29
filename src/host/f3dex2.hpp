// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once
// Nintendo F3DEX2 (RSP Gfx ucode F3DEX fifo 2.04) Display List Processor
// Feeds our shared OpenGL 3.3 Core Renderer (glr::g_bridge + hd::g_tex_cache).
#include "gl_renderer.hpp"
#include "hd_graphics.hpp"
#include "qol_settings.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace f3dex2 {

static constexpr uint32_t kRdramSize = 0x00800000u;  // 8 MiB

static inline uint32_t rd_u32(const uint8_t* rdram, uint32_t phys) {
    phys &= (kRdramSize - 1u);
    return *reinterpret_cast<const uint32_t*>(rdram + (phys & ~3u));
}
static inline int16_t rd_s16(const uint8_t* rdram, uint32_t phys) {
    phys &= (kRdramSize - 1u);
    return *reinterpret_cast<const int16_t*>(rdram + ((phys ^ 2u) & (kRdramSize - 2u)));
}
static inline uint16_t rd_u16(const uint8_t* rdram, uint32_t phys) {
    phys &= (kRdramSize - 1u);
    return *reinterpret_cast<const uint16_t*>(rdram + ((phys ^ 2u) & (kRdramSize - 2u)));
}
static inline uint8_t rd_u8(const uint8_t* rdram, uint32_t phys) {
    phys &= (kRdramSize - 1u);
    return rdram[phys ^ 3u];
}
static inline int8_t rd_s8(const uint8_t* rdram, uint32_t phys) {
    return static_cast<int8_t>(rd_u8(rdram, phys));
}

struct RspTile {
    uint8_t  fmt = 0;
    uint8_t  siz = 2;
    uint16_t line = 0;
    uint16_t tmem = 0;
    uint8_t  pal = 0;
    uint8_t  cmt = 0, maskt = 0, shiftt = 0;
    uint8_t  cms = 0, masks = 0, shifts = 0;
    int      uls = 0, ult = 0, lrs = -1, lrt = -1;
};

struct RspLight {
    uint8_t r = 255, g = 255, b = 255;
    float dx = 0.0f, dy = 0.0f, dz = 1.0f;
};

struct RspVtx {
    float x = 0, y = 0, z = 0, w = 1;
    float ox = 0, oy = 0, oz = 0;
    float sx = 0, sy = 0, sz = 0;
    float s = 0, t = 0;
    uint8_t r = 255, g = 255, b = 255, a = 255;
    int32_t mvp_idx = -1;
    bool valid_w = false;
};

struct State {
    uint32_t segments[16] = {};
    uint32_t cimg_addr = 0;
    uint32_t zimg_addr = 0;
    uint32_t timg_addr = 0;
    uint8_t  timg_fmt = 0;
    uint8_t  timg_siz = 2;
    uint16_t timg_width = 32;

    uint16_t fill_color = 0x0001u;
    uint8_t  prim_r = 255, prim_g = 255, prim_b = 255, prim_a = 255;
    uint8_t  env_r  = 255, env_g  = 255, env_b  = 255, env_a  = 255;
    uint8_t  fog_r  = 180, fog_g  = 180, fog_b  = 200, fog_a  = 255;
    int16_t  fog_mul = 0, fog_off = 0;
    bool     fog_params_set = false;

    bool     cc_uses_tex = true;
    uint8_t  cc_a0 = 1, cc_b0 = 15, cc_c0 = 4, cc_d0 = 7;
    uint8_t  cc_Aa0 = 1, cc_Ab0 = 7, cc_Ac0 = 4, cc_Ad0 = 7;
    uint8_t  cc_a1 = 0, cc_b1 = 15, cc_c1 = 16, cc_d1 = 7;
    uint8_t  cc_Aa1 = 0, cc_Ab1 = 7, cc_Ac1 = 7, cc_Ad1 = 7;

    uint32_t geometry_mode = 0x00002205u;
    uint32_t othermode_l   = 0x00504240u;
    uint32_t othermode_h   = 0x00000000u;

    int      scissor_ulx = 0, scissor_uly = 0, scissor_lrx = 320, scissor_lry = 240;
    int      active_tile = 0;
    bool     tex_on = false;
    float    tex_scale_s = 1.0f, tex_scale_t = 1.0f;

    uint32_t rdphalf_1 = 0;
    uint32_t rdphalf_2 = 0;

    RspTile  tiles[8]{};
    uint8_t  tmem[4096]{};
    uint16_t tlut[256]{};
    bool     tlut_loaded = false;

    RspVtx   vtx[32]{};
    RspLight lights[10]{};  // lights[0..num_lights-1] = directional, lights[num_lights] = ambient
    int      num_lights = 0;

    float    proj_mtx[4][4]  = {{1,0,0,0},{0,1,0,0},{0,0,1,0},{0,0,0,1}};
    float    model_mtx[4][4] = {{1,0,0,0},{0,1,0,0},{0,0,1,0},{0,0,0,1}};
    float    model_stack[32][4][4]{};
    int      model_sp = 0;
    float    mvp_mtx[4][4]   = {{1,0,0,0},{0,1,0,0},{0,0,1,0},{0,0,0,1}};
    bool     is_perspective = false;

    float    vp_scale[3] = {160.0f, 120.0f, 511.0f};
    float    vp_trans[3] = {160.0f, 120.0f, 511.0f};

    uint64_t frame_count = 0;
    uint32_t tri_count = 0;
    uint32_t rect_count = 0;
    bool     sky_x0_covered[240]{};
    bool     unhandled_logged[256]{};

    static void mtx_mul(float out[4][4], const float a[4][4], const float b[4][4]) {
        float res[4][4];
        for (int r = 0; r < 4; ++r) {
            for (int c = 0; c < 4; ++c) {
                res[r][c] = a[r][0]*b[0][c] + a[r][1]*b[1][c] + a[r][2]*b[2][c] + a[r][3]*b[3][c];
            }
        }
        std::memcpy(out, res, sizeof(res));
    }

    void update_mvp() {
        mtx_mul(mvp_mtx, model_mtx, proj_mtx);
        is_perspective = (std::fabs(proj_mtx[2][3]) > 0.01f) ||
                         (std::fabs(mvp_mtx[0][3]) > 0.01f) ||
                         (std::fabs(mvp_mtx[1][3]) > 0.01f) ||
                         (std::fabs(mvp_mtx[2][3]) > 0.01f);
    }

    uint32_t resolve_addr(uint32_t seg_addr) const {
        uint32_t seg = (seg_addr >> 24) & 0x0Fu;
        uint32_t off = seg_addr & 0x00FFFFFFu;
        if (seg < 16 && segments[seg] != 0) {
            return (segments[seg] + off) & (kRdramSize - 1u);
        }
        return off & (kRdramSize - 1u);
    }

    static inline int wrap_coord(int c, int size, uint8_t cm, uint8_t mask) {
        if (size <= 0) size = 32;
        if (cm & 2) {
            if (c < 0) return 0;
            if (c >= size) return size - 1;
            return c;
        }
        int m = (mask > 0) ? (1 << mask) : size;
        int period = (cm & 1) ? (m * 2) : m;
        int w = ((period & (period - 1)) == 0)
            ? static_cast<int>(static_cast<unsigned>(c) & static_cast<unsigned>(period - 1))
            : ((c % period + period) % period);
        if ((cm & 1) && w >= m) w = period - 1 - w;
        return (w < size) ? w : (size - 1);
    }

    void sample_tmem(const RspTile& tile, int u, int v, uint8_t& r, uint8_t& g, uint8_t& b, uint8_t& a) const {
        int w = (tile.lrs >= tile.uls) ? (((tile.lrs - tile.uls) >> 2) + 1) : ((tile.masks > 0) ? (1 << tile.masks) : 32);
        int h = (tile.lrt >= tile.ult) ? (((tile.lrt - tile.ult) >> 2) + 1) : ((tile.maskt > 0) ? (1 << tile.maskt) : 32);
        if (w <= 0) w = (tile.masks > 0) ? (1 << tile.masks) : 32;
        if (h <= 0) h = (tile.maskt > 0) ? (1 << tile.maskt) : 32;

        u = wrap_coord(u, w, tile.cms, tile.masks);
        v = wrap_coord(v, h, tile.cmt, tile.maskt);

        uint32_t base_bytes = (tile.tmem * 8u) & 0xFFFu;
        uint32_t row_bytes  = tile.line * 8u;
        if (row_bytes == 0) {
            if (tile.siz == 2) row_bytes = w * 2;
            else if (tile.siz == 1) row_bytes = w;
            else if (tile.siz == 0) row_bytes = (w + 1) / 2;
            else row_bytes = w * 4;
        }
        // Authentic N64 RDP TMEM bank interleaving: odd scanlines swap 32-bit word halves (^ 4)
        const uint32_t odd_xor = (v & 1) ? 4u : 0u;

        if (tile.fmt == 0 && tile.siz == 2) {  // RGBA16 (5551)
            uint32_t idx = ((base_bytes + v * row_bytes + u * 2u) ^ odd_xor) & 0xFFEu;
            uint16_t px = static_cast<uint16_t>((tmem[idx] << 8) | tmem[idx + 1]);
            r = static_cast<uint8_t>(((px >> 11) & 0x1F) * 255 / 31);
            g = static_cast<uint8_t>(((px >> 6)  & 0x1F) * 255 / 31);
            b = static_cast<uint8_t>(((px >> 1)  & 0x1F) * 255 / 31);
            a = (px & 1) ? 255 : 0;
        } else if (tile.fmt == 0 && tile.siz == 3) {  // RGBA32
            uint32_t idx = ((base_bytes + v * row_bytes + u * 4u) ^ odd_xor) & 0xFFCu;
            r = tmem[idx]; g = tmem[idx + 1]; b = tmem[idx + 2]; a = tmem[idx + 3];
        } else if (tile.fmt == 2 && tile.siz == 1) {  // CI8
            uint32_t idx = ((base_bytes + v * row_bytes + u) ^ odd_xor) & 0xFFFu;
            uint8_t ci = tmem[idx];
            uint16_t c = tlut[ci];
            if (!tlut_loaded) {
                r = g = b = ci; a = (ci != 0) ? 255 : 0;
            } else if (((othermode_h >> 14) & 3u) == 3u) {  // G_TT_IA16
                r = g = b = static_cast<uint8_t>(c >> 8);
                a = static_cast<uint8_t>(c & 0xFF);
            } else {  // G_TT_RGBA16
                r = static_cast<uint8_t>(((c >> 11) & 0x1F) * 255 / 31);
                g = static_cast<uint8_t>(((c >> 6)  & 0x1F) * 255 / 31);
                b = static_cast<uint8_t>(((c >> 1)  & 0x1F) * 255 / 31);
                a = (c & 1) ? 255 : 0;
            }
        } else if (tile.fmt == 2 && tile.siz == 0) {  // CI4
            uint32_t idx = ((base_bytes + v * row_bytes + (u >> 1)) ^ odd_xor) & 0xFFFu;
            uint8_t bv = tmem[idx];
            uint8_t ci = (u & 1) ? (bv & 0x0F) : (bv >> 4);
            uint16_t c = tlut[(tile.pal * 16 + ci) & 0xFF];
            if (!tlut_loaded) {
                r = g = b = static_cast<uint8_t>(ci * 17); a = (ci != 0) ? 255 : 0;
            } else if (((othermode_h >> 14) & 3u) == 3u) {
                r = g = b = static_cast<uint8_t>(c >> 8);
                a = static_cast<uint8_t>(c & 0xFF);
            } else {
                r = static_cast<uint8_t>(((c >> 11) & 0x1F) * 255 / 31);
                g = static_cast<uint8_t>(((c >> 6)  & 0x1F) * 255 / 31);
                b = static_cast<uint8_t>(((c >> 1)  & 0x1F) * 255 / 31);
                a = (c & 1) ? 255 : 0;
            }
        } else if (tile.fmt == 3 && tile.siz == 2) {  // IA16
            uint32_t idx = ((base_bytes + v * row_bytes + u * 2u) ^ odd_xor) & 0xFFEu;
            r = g = b = tmem[idx];
            a = tmem[idx + 1];
        } else if (tile.fmt == 3 && tile.siz == 1) {  // IA8
            uint32_t idx = ((base_bytes + v * row_bytes + u) ^ odd_xor) & 0xFFFu;
            uint8_t bv = tmem[idx];
            r = g = b = static_cast<uint8_t>(((bv >> 4) & 0x0F) * 17);
            a = static_cast<uint8_t>((bv & 0x0F) * 17);
        } else if (tile.fmt == 3 && tile.siz == 0) {  // IA4
            uint32_t idx = ((base_bytes + v * row_bytes + (u >> 1)) ^ odd_xor) & 0xFFFu;
            uint8_t bv = tmem[idx];
            uint8_t nib = (u & 1) ? (bv & 0x0F) : (bv >> 4);
            r = g = b = static_cast<uint8_t>(((nib >> 1) & 0x07) * 255 / 7);
            a = (nib & 1) ? 255 : 0;
        } else if (tile.fmt == 4 && tile.siz == 1) {  // I8
            uint32_t idx = ((base_bytes + v * row_bytes + u) ^ odd_xor) & 0xFFFu;
            r = g = b = a = tmem[idx];
        } else if (tile.fmt == 4 && tile.siz == 0) {  // I4
            uint32_t idx = ((base_bytes + v * row_bytes + (u >> 1)) ^ odd_xor) & 0xFFFu;
            uint8_t bv = tmem[idx];
            uint8_t nib = (u & 1) ? (bv & 0x0F) : (bv >> 4);
            r = g = b = a = static_cast<uint8_t>(nib * 17);
        } else {
            r = g = b = a = 255;
        }
    }

    void emit_tri(int i0, int i1, int i2) {
        if (i0 < 0 || i0 >= 32 || i1 < 0 || i1 >= 32 || i2 < 0 || i2 >= 32) return;
        const RspVtx& v0 = vtx[i0];
        const RspVtx& v1 = vtx[i1];
        const RspVtx& v2 = vtx[i2];
        ++tri_count;

        // F3DEX2 cull flags: G_CULL_FRONT = 0x00000200, G_CULL_BACK = 0x00000400
        bool cull_front = (geometry_mode & 0x00000200u) != 0;
        bool cull_back  = (geometry_mode & 0x00000400u) != 0;
        if (cull_front && cull_back) return;

        const bool z_cmp = (othermode_l & 0x00000010u) != 0;
        const bool z_upd = (othermode_l & 0x00000020u) != 0;
        uint32_t cycle_type = (othermode_h >> 20) & 3u;
        bool two_cycle = (cycle_type == 1u);
        bool copy_mode = (cycle_type == 2u);
        bool fog_enabled   = (geometry_mode & 0x00010000u) != 0;
        uint32_t zmode     = (othermode_l >> 10) & 0x3u;
        bool alpha_cutout  = ((othermode_l & 0x0003u) != 0) || ((othermode_l & 0x1000u) != 0);
        bool alpha_cvg_sel = (othermode_l & 0x2000u) != 0;
        bool cvg_x_alpha   = (othermode_l & 0x1000u) != 0;

        const RspTile& tile = tiles[active_tile & 7];
        float uls_f = tile.uls / 4.0f;
        float ult_f = tile.ult / 4.0f;
        float shift_s = 1.0f, shift_t = 1.0f;
        if (tile.shifts > 0 && tile.shifts <= 10) shift_s = 1.0f / static_cast<float>(1 << tile.shifts);
        else if (tile.shifts > 10) shift_s = static_cast<float>(1 << (16 - tile.shifts));
        if (tile.shiftt > 0 && tile.shiftt <= 10) shift_t = 1.0f / static_cast<float>(1 << tile.shiftt);
        else if (tile.shiftt > 10) shift_t = static_cast<float>(1 << (16 - tile.shiftt));

        const bool same_mvp = (v0.mvp_idx >= 0 && v0.mvp_idx == v1.mvp_idx && v0.mvp_idx == v2.mvp_idx);
        const bool use_3d_mvp = same_mvp;
        const bool use_clip_4d = (!use_3d_mvp) && (v0.valid_w && v1.valid_w && v2.valid_w);

        glr::DrawCmd cmd{};
        cmd.mvp_idx = use_3d_mvp ? v0.mvp_idx : (use_clip_4d ? -2 : -1);
        cmd.vp_tx = vp_trans[0]; cmd.vp_ty = vp_trans[1];
        cmd.vp_sx = vp_scale[0]; cmd.vp_sy = vp_scale[1];

        bool persp = false;
        if (use_3d_mvp && v0.mvp_idx < static_cast<int32_t>(glr::g_bridge.working->mvps.size())) {
            persp = glr::g_bridge.working->mvps[static_cast<size_t>(v0.mvp_idx)].is_perspective;
        } else {
            persp = is_perspective || (std::max({v0.w, v1.w, v2.w}) > 1.5f);
        }

        if (persp) {
            glr::g_bridge.frame_has_3d_persp = true;
            cmd.space_mode = glr::SPACE_3D_PERSP;
        } else if (!glr::g_bridge.frame_has_3d_persp) {
            cmd.space_mode = glr::SPACE_2D_FILL;
        } else {
            float mn_x = std::min({v0.sx, v1.sx, v2.sx});
            float mx_x = std::max({v0.sx, v1.sx, v2.sx});
            cmd.space_mode = (mn_x <= 16.0f && mx_x >= 304.0f) ? glr::SPACE_2D_FILL : glr::SPACE_2D_HUD;
        }

        const bool any_cc_tex = cc_uses_tex || copy_mode
            || (cc_Aa0 == 1 || cc_Aa0 == 2 || cc_Ab0 == 1 || cc_Ab0 == 2 || cc_Ac0 == 1 || cc_Ac0 == 2 || cc_Ad0 == 1 || cc_Ad0 == 2)
            || (two_cycle && (cc_a1 == 1 || cc_a1 == 2 || cc_b1 == 1 || cc_b1 == 2 ||
                              cc_c1 == 1 || cc_c1 == 2 || cc_c1 == 8 || cc_c1 == 9 ||
                              cc_d1 == 1 || cc_d1 == 2 ||
                              cc_Aa1 == 1 || cc_Aa1 == 2 || cc_Ab1 == 1 || cc_Ab1 == 2 ||
                              cc_Ac1 == 1 || cc_Ac1 == 2 || cc_Ad1 == 1 || cc_Ad1 == 2));
        if (any_cc_tex) {
            int tw = (tile.lrs >= tile.uls) ? (((tile.lrs - tile.uls) >> 2) + 1) : ((tile.masks > 0) ? (1 << tile.masks) : 32);
            int th = (tile.lrt >= tile.ult) ? (((tile.lrt - tile.ult) >> 2) + 1) : ((tile.maskt > 0) ? (1 << tile.maskt) : 32);
            if (tw <= 0) tw = (tile.masks > 0) ? (1 << tile.masks) : 32;
            if (th <= 0) th = (tile.maskt > 0) ? (1 << tile.maskt) : 32;
            const hd::CachedTex& ctex = hd::g_tex_cache.fetch(
                tile, tw, th, tmem, tlut, tlut_loaded, qol::g_settings,
                [&](int u, int v, uint8_t& r, uint8_t& g, uint8_t& b, uint8_t& a) {
                    sample_tmem(tile, u, v, r, g, b, a);
                });
            cmd.tex_hash = ctex.hash;
            cmd.tex_w = ctex.w;
            cmd.tex_h = ctex.h;
            cmd.tex_scale = ctex.scale;
            cmd.use_tex = 1;
            cmd.is_cutout = ctex.is_cutout ? 1 : 0;
            if (use_3d_mvp && v0.mvp_idx >= 0 && v0.mvp_idx < static_cast<int32_t>(glr::g_bridge.working->mvps.size())) {
                auto& me_ref = glr::g_bridge.working->mvps[static_cast<size_t>(v0.mvp_idx)];
                if (me_ref.tex_hash == 0) me_ref.tex_hash = ctex.hash;
            }
        }

        cmd.cms = tile.cms; cmd.cmt = tile.cmt; cmd.masks = tile.masks; cmd.maskt = tile.maskt;
        cmd.sc_ulx = scissor_ulx; cmd.sc_uly = scissor_uly;
        cmd.sc_lrx = scissor_lrx; cmd.sc_lry = scissor_lry;

        cmd.cc_a0 = cc_a0; cmd.cc_b0 = cc_b0; cmd.cc_c0 = cc_c0; cmd.cc_d0 = cc_d0;
        cmd.cc_Aa0 = cc_Aa0; cmd.cc_Ab0 = cc_Ab0; cmd.cc_Ac0 = cc_Ac0; cmd.cc_Ad0 = cc_Ad0;
        cmd.cc_a1 = cc_a1; cmd.cc_b1 = cc_b1; cmd.cc_c1 = cc_c1; cmd.cc_d1 = cc_d1;
        cmd.cc_Aa1 = cc_Aa1; cmd.cc_Ab1 = cc_Ab1; cmd.cc_Ac1 = cc_Ac1; cmd.cc_Ad1 = cc_Ad1;

        cmd.prim[0] = prim_r / 255.0f; cmd.prim[1] = prim_g / 255.0f;
        cmd.prim[2] = prim_b / 255.0f; cmd.prim[3] = prim_a / 255.0f;
        cmd.env[0]  = env_r  / 255.0f; cmd.env[1]  = env_g  / 255.0f;
        cmd.env[2]  = env_b  / 255.0f; cmd.env[3]  = env_a  / 255.0f;
        cmd.fog[0]  = fog_r  / 255.0f; cmd.fog[1]  = fog_g  / 255.0f;
        cmd.fog[2]  = fog_b  / 255.0f; cmd.fog[3]  = fog_a  / 255.0f;

        cmd.two_cycle = two_cycle ? 1 : 0;
        cmd.copy_mode = copy_mode ? 1 : 0;
        cmd.fog_enabled = (fog_enabled && fog_params_set) ? 1 : 0;
        cmd.z_cmp = z_cmp ? 1 : 0;
        cmd.z_upd = z_upd ? 1 : 0;
        cmd.zmode = static_cast<uint8_t>(zmode);
        cmd.cull_mode = cull_back ? 1 : (cull_front ? 2 : 0);
        cmd.alpha_cutout = alpha_cutout ? 1 : 0;
        cmd.alpha_cvg_sel = alpha_cvg_sel ? 1 : 0;
        cmd.cvg_x_alpha = cvg_x_alpha ? 1 : 0;
        cmd.is_xlu_blend = (zmode == 2u) ? 1 : 0;

        auto mk_v = [&](const RspVtx& v) -> glr::GlVertex {
            glr::GlVertex gv{};
            if (use_3d_mvp) {
                gv.x = v.ox; gv.y = v.oy; gv.z = v.oz; gv.w = 1.0f;
            } else if (use_clip_4d) {
                gv.x = v.x; gv.y = v.y; gv.z = v.z; gv.w = v.w;
            } else {
                gv.x = v.sx; gv.y = v.sy; gv.z = v.sz; gv.w = 1.0f;
            }
            gv.u = v.s * shift_s - uls_f;
            gv.v = v.t * shift_t - ult_f;
            gv.r = v.r / 255.0f;
            gv.g = v.g / 255.0f;
            gv.b = v.b / 255.0f;
            gv.a = v.a / 255.0f;
            return gv;
        };
        glr::g_bridge.working->push_tri(cmd, mk_v(v0), mk_v(v1), mk_v(v2));
    }

    void draw_texrect(int ulx_fp, int uly_fp, int lrx_fp, int lry_fp, int tile_idx,
                      int16_t s_fp, int16_t t_fp, int16_t dsdx_fp, int16_t dtdy_fp, bool flip) {
        ++rect_count;
        uint32_t cycle_type = (othermode_h >> 20) & 3u;
        bool two_cycle = (cycle_type == 1u);
        bool copy_mode = (cycle_type == 2u);

        float x0 = static_cast<float>(ulx_fp) / 4.0f;
        float y0 = static_cast<float>(uly_fp) / 4.0f;
        float x1 = static_cast<float>(lrx_fp) / 4.0f + (copy_mode ? 1.0f : 0.0f);
        float y1 = static_cast<float>(lry_fp) / 4.0f + (copy_mode ? 1.0f : 0.0f);
        if (x1 <= x0 || y1 <= y0) return;

        // Extend sky/backdrop edge tiles past N64 CRT 8px left & 312px right overscan to full 0..320px width.
        // Cruis'n World's scrolling sky uses 20x 16px-wide columns starting at x in [-7..+7]; whenever the
        // leftmost column starts at x0 in [1..7] (inside N64 CRT overscan), [0..x0] was left uncovered black.
        float left_ext = 0.0f;
        bool edge_clamped = false;
        if (!glr::g_bridge.frame_has_3d_persp) {
            if (glr::g_bridge.working->is_racing) {
                int iy0 = std::clamp(static_cast<int>(std::floor(y0)), 0, 239);
                int iy1 = std::clamp(static_cast<int>(std::ceil(y1)), 0, 240);
                int iym = std::clamp((iy0 + iy1) / 2, 0, 239);
                if (x0 <= 0.0f) {
                    for (int y = iy0; y < iy1; ++y) sky_x0_covered[y] = true;
                } else if (x0 <= 16.0f && !sky_x0_covered[iym]) {
                    left_ext = x0;
                    x0 = 0.0f;
                    edge_clamped = true;
                    for (int y = iy0; y < iy1; ++y) sky_x0_covered[y] = true;
                }
                if (x1 >= 311.5f && x1 < 320.0f) {
                    x1 = 320.0f;
                    edge_clamped = true;
                }
            } else if (x1 >= 308.0f && x1 < 320.0f) {
                x1 = 320.0f;
                edge_clamped = true;
            }
        }

        const RspTile& tile = tiles[tile_idx & 7];
        float uls_f = tile.uls / 4.0f;
        float ult_f = tile.ult / 4.0f;
        float s_start = static_cast<float>(s_fp) / 32.0f;
        float t_start = static_cast<float>(t_fp) / 32.0f;
        float dsdx = static_cast<float>(dsdx_fp) / 1024.0f;
        float dtdy = static_cast<float>(dtdy_fp) / 1024.0f;
        if (copy_mode) dsdx *= 0.25f;
        if (left_ext > 0.0f) {
            if (flip) t_start -= left_ext * dtdy;
            else      s_start -= left_ext * dsdx;
        }

        float shift_s = 1.0f, shift_t = 1.0f;
        if (tile.shifts > 0 && tile.shifts <= 10) shift_s = 1.0f / static_cast<float>(1 << tile.shifts);
        else if (tile.shifts > 10) shift_s = static_cast<float>(1 << (16 - tile.shifts));
        if (tile.shiftt > 0 && tile.shiftt <= 10) shift_t = 1.0f / static_cast<float>(1 << tile.shiftt);
        else if (tile.shiftt > 10) shift_t = static_cast<float>(1 << (16 - tile.shiftt));

        int tw = (tile.lrs >= tile.uls) ? (((tile.lrs - tile.uls) >> 2) + 1) : ((tile.masks > 0) ? (1 << tile.masks) : 32);
        int th = (tile.lrt >= tile.ult) ? (((tile.lrt - tile.ult) >> 2) + 1) : ((tile.maskt > 0) ? (1 << tile.maskt) : 32);
        if (tw <= 0) tw = (tile.masks > 0) ? (1 << tile.masks) : 32;
        if (th <= 0) th = (tile.maskt > 0) ? (1 << tile.maskt) : 32;
        const hd::CachedTex& ctex = hd::g_tex_cache.fetch(
            tile, tw, th, tmem, tlut, tlut_loaded, qol::g_settings,
            [&](int u, int v, uint8_t& r, uint8_t& g, uint8_t& b, uint8_t& a) {
                sample_tmem(tile, u, v, r, g, b, a);
            });

        glr::DrawCmd cmd{};
        cmd.mvp_idx = -1;
        const bool fill_wide = (!glr::g_bridge.frame_has_3d_persp) || (x0 <= 16.0f && x1 >= 304.0f);
        cmd.space_mode = fill_wide ? glr::SPACE_2D_FILL : glr::SPACE_2D_HUD;
        cmd.tex_hash = ctex.hash;
        cmd.tex_w = ctex.w;
        cmd.tex_h = ctex.h;
        cmd.tex_scale = ctex.scale;
        cmd.use_tex = 1;
        cmd.is_cutout = ctex.is_cutout ? 1 : 0;
        cmd.cms = (edge_clamped && !flip) ? static_cast<uint8_t>(tile.cms | 2u) : tile.cms;
        cmd.cmt = (edge_clamped &&  flip) ? static_cast<uint8_t>(tile.cmt | 2u) : tile.cmt;
        cmd.masks = tile.masks; cmd.maskt = tile.maskt;
        cmd.sc_ulx = scissor_ulx; cmd.sc_uly = scissor_uly;
        cmd.sc_lrx = scissor_lrx; cmd.sc_lry = scissor_lry;

        cmd.cc_a0 = cc_a0; cmd.cc_b0 = cc_b0; cmd.cc_c0 = cc_c0; cmd.cc_d0 = cc_d0;
        cmd.cc_Aa0 = cc_Aa0; cmd.cc_Ab0 = cc_Ab0; cmd.cc_Ac0 = cc_Ac0; cmd.cc_Ad0 = cc_Ad0;
        cmd.cc_a1 = cc_a1; cmd.cc_b1 = cc_b1; cmd.cc_c1 = cc_c1; cmd.cc_d1 = cc_d1;
        cmd.cc_Aa1 = cc_Aa1; cmd.cc_Ab1 = cc_Ab1; cmd.cc_Ac1 = cc_Ac1; cmd.cc_Ad1 = cc_Ad1;
        cmd.prim[0] = prim_r / 255.0f; cmd.prim[1] = prim_g / 255.0f;
        cmd.prim[2] = prim_b / 255.0f; cmd.prim[3] = prim_a / 255.0f;
        cmd.env[0]  = env_r  / 255.0f; cmd.env[1]  = env_g  / 255.0f;
        cmd.env[2]  = env_b  / 255.0f; cmd.env[3]  = env_a  / 255.0f;
        cmd.fog[0]  = fog_r  / 255.0f; cmd.fog[1]  = fog_g  / 255.0f;
        cmd.fog[2]  = fog_b  / 255.0f; cmd.fog[3]  = fog_a  / 255.0f;
        cmd.two_cycle = two_cycle ? 1 : 0;
        cmd.copy_mode = copy_mode ? 1 : 0;
        cmd.is_texrect = 1;
        cmd.alpha_cutout = ((othermode_l & 0x0003u) != 0 || (othermode_l & 0x1000u) != 0) ? 1 : 0;
        cmd.alpha_cvg_sel = (othermode_l & 0x2000u) != 0 ? 1 : 0;
        cmd.cvg_x_alpha = (othermode_l & 0x1000u) != 0 ? 1 : 0;
        uint32_t zmode = (othermode_l >> 10) & 3u;
        cmd.is_xlu_blend = (zmode == 2u) ? 1 : 0;

        float dx = x1 - x0;
        float dy = y1 - y0;
        auto uv_at = [&](float px, float py, float& uo, float& vo) {
            float cs = flip ? (s_start + py * dsdx) : (s_start + px * dsdx);
            float ct = flip ? (t_start + px * dtdy) : (t_start + py * dtdy);
            uo = cs * shift_s - uls_f;
            vo = ct * shift_t - ult_f;
        };
        float u00, v00, u10, v10, u11, v11, u01, v01;
        uv_at(0.0f, 0.0f, u00, v00);
        uv_at(dx,   0.0f, u10, v10);
        uv_at(dx,   dy,   u11, v11);
        uv_at(0.0f, dy,   u01, v01);

        glr::GlVertex q0{x0, y0, 0.0f, 1.0f, u00, v00, 1, 1, 1, 1};
        glr::GlVertex q1{x1, y0, 0.0f, 1.0f, u10, v10, 1, 1, 1, 1};
        glr::GlVertex q2{x1, y1, 0.0f, 1.0f, u11, v11, 1, 1, 1, 1};
        glr::GlVertex q3{x0, y1, 0.0f, 1.0f, u01, v01, 1, 1, 1, 1};
        glr::g_bridge.working->push_quad(cmd, q0, q1, q2, q3);
    }

    void execute_dl(const uint8_t* rdram, uint32_t dl_vram, uint32_t overlay_seg, int depth = 0) {
        if (depth > 18) return;
        if (depth == 0) {
            ++frame_count;
            tri_count = 0;
            rect_count = 0;
            model_sp = 0;
            std::memset(sky_x0_covered, 0, sizeof(sky_x0_covered));
            scissor_ulx = 0; scissor_uly = 0; scissor_lrx = 320; scissor_lry = 240;
            glr::g_bridge.begin_dl(overlay_seg);
        }

        uint32_t pc = resolve_addr(dl_vram);
        static const bool tex_dbg = (std::getenv("CW_TEX_DBG") != nullptr);
        const bool log_this = tex_dbg && (frame_count == 660 || frame_count == 240);
        int log_budget = 80;
        for (int step = 0; step < 65536; ++step) {
            if (pc + 8 > kRdramSize) break;
            uint32_t w0 = rd_u32(rdram, pc);
            uint32_t w1 = rd_u32(rdram, pc + 4);
            pc += 8;
            uint8_t op = static_cast<uint8_t>(w0 >> 24);
            if (log_this && log_budget > 0 &&
                (op == 0xFD || op == 0xF5 || op == 0xF4 || op == 0xF3 || op == 0xF2 || op == 0xF0 || op == 0xE4 || op == 0xE5 || op == 0xFC)) {
                --log_budget;
                std::printf("[TEXDBG F%llu d=%d] op=0x%02X w0=0x%08X w1=0x%08X\n",
                            (unsigned long long)frame_count, depth, op, w0, w1);
                std::fflush(stdout);
            }

            switch (op) {
                case 0x00:  // G_NOOP
                case 0xE6:  // G_RDPLOADSYNC
                case 0xE7:  // G_RDPPIPESYNC
                case 0xE8:  // G_RDPTILESYNC
                case 0xE9:  // G_RDPFULLSYNC
                case 0xD6:  // G_DMA_IO
                case 0xDD:  // G_LOAD_UCODE
                case 0xEA:  // G_SETKEYGB
                case 0xEB:  // G_SETKEYR
                case 0xEC:  // G_SETCONVERT
                case 0xEE:  // G_SETPRIMDEPTH
                case 0xF9:  // G_SETBLENDCOLOR
                    break;

                case 0xDF:  // G_ENDDL
                    return;

                case 0xDE: {  // G_DL
                    uint8_t branch = static_cast<uint8_t>((w0 >> 16) & 0xFF);
                    if (branch == 0) {
                        execute_dl(rdram, w1, overlay_seg, depth + 1);
                    } else {
                        pc = resolve_addr(w1);
                    }
                    break;
                }

                case 0xE1:  // G_RDPHALF_1
                    rdphalf_1 = w1;
                    break;

                case 0xF1:  // G_RDPHALF_2
                    rdphalf_2 = w1;
                    break;

                case 0x04: {  // G_BRANCH_Z (F3DEX2)
                    int vidx = static_cast<int>(((w0 >> 12) & 0xFFF) >> 1);
                    if (vidx >= 0 && vidx < 32) {
                        // Compare transformed Z against w1 (fixed point)
                        float z_val = vtx[vidx].sz;
                        float z_lim = static_cast<float>(static_cast<int32_t>(w1)) / 65536.0f;
                        if (z_val <= z_lim) {
                            pc = resolve_addr(rdphalf_1);
                        }
                    }
                    break;
                }

                case 0x03:  // G_CULLDL (conservative: do not cull)
                    break;

                case 0xDA: {  // G_MTX (F3DEX2)
                    // F3DEX2 params: bit0 = NOPUSH (1=nopush, 0=push!), bit1 = LOAD, bit2 = PROJECTION
                    uint8_t params = static_cast<uint8_t>(w0 & 0xFF);
                    bool push = (params & 0x01) == 0;
                    bool load = (params & 0x02) != 0;
                    bool proj = (params & 0x04) != 0;
                    uint32_t addr = resolve_addr(w1);
                    if (addr + 64 <= kRdramSize) {
                        float m[4][4];
                        for (int r = 0; r < 4; ++r) {
                            for (int c = 0; c < 4; ++c) {
                                int off = (r * 4 + c) * 2;
                                int16_t ip = rd_s16(rdram, addr + off);
                                uint16_t fp = rd_u16(rdram, addr + 32 + off);
                                int32_t fixed = (static_cast<int32_t>(ip) << 16) | fp;
                                m[r][c] = static_cast<float>(fixed) / 65536.0f;
                            }
                        }
                        if (proj) {
                            if (load) std::memcpy(proj_mtx, m, sizeof(m));
                            else mtx_mul(proj_mtx, m, proj_mtx);
                        } else {
                            if (push && model_sp < 31) {
                                std::memcpy(model_stack[model_sp++], model_mtx, sizeof(model_mtx));
                            }
                            if (load) std::memcpy(model_mtx, m, sizeof(m));
                            else mtx_mul(model_mtx, m, model_mtx);
                        }
                        update_mvp();
                    }
                    break;
                }

                case 0xD8: {  // G_POPMTX (F3DEX2)
                    int count = std::max(1, static_cast<int>(w1 / 64));
                    while (count-- > 0 && model_sp > 0) {
                        std::memcpy(model_mtx, model_stack[--model_sp], sizeof(model_mtx));
                    }
                    update_mvp();
                    break;
                }

                case 0xD9: {  // G_GEOMETRYMODE (F3DEX2)
                    uint32_t clear_mask = w0 & 0x00FFFFFFu;
                    geometry_mode = (geometry_mode & clear_mask) | w1;
                    break;
                }

                case 0xD7: {  // G_TEXTURE (F3DEX2)
                    active_tile = (w0 >> 8) & 0x07;
                    tex_on = (w0 & 0xFF) != 0;
                    uint16_t sc_s = static_cast<uint16_t>((w1 >> 16) & 0xFFFFu);
                    uint16_t sc_t = static_cast<uint16_t>(w1 & 0xFFFFu);
                    tex_scale_s = (sc_s == 0xFFFFu || sc_s == 0) ? 1.0f : (static_cast<float>(sc_s) / 65536.0f);
                    tex_scale_t = (sc_t == 0xFFFFu || sc_t == 0) ? 1.0f : (static_cast<float>(sc_t) / 65536.0f);
                    break;
                }

                case 0xDB: {  // G_MOVEWORD (F3DEX2)
                    uint8_t index = static_cast<uint8_t>((w0 >> 16) & 0xFF);
                    uint16_t offset = static_cast<uint16_t>(w0 & 0xFFFF);
                    if (index == 0x06) {  // G_MW_SEGMENT
                        uint32_t seg_idx = offset / 4;
                        if (seg_idx < 16) segments[seg_idx] = w1 & 0x00FFFFFFu;
                    } else if (index == 0x08) {  // G_MW_FOG
                        fog_mul = static_cast<int16_t>((w1 >> 16) & 0xFFFFu);
                        fog_off = static_cast<int16_t>(w1 & 0xFFFFu);
                        fog_params_set = true;
                    } else if (index == 0x02) {  // G_MW_NUMLIGHT
                        num_lights = std::clamp(static_cast<int>(w1 / 24), 0, 8);
                    } else if (index == 0x0A) {  // G_MW_LIGHTCOL
                        int li = offset / 24;
                        if (li >= 0 && li < 10 && (offset % 24) == 0) {
                            lights[li].r = static_cast<uint8_t>((w1 >> 24) & 0xFF);
                            lights[li].g = static_cast<uint8_t>((w1 >> 16) & 0xFF);
                            lights[li].b = static_cast<uint8_t>((w1 >> 8)  & 0xFF);
                        }
                    }
                    break;
                }

                case 0xDC: {  // G_MOVEMEM (F3DEX2)
                    uint8_t index  = static_cast<uint8_t>(w0 & 0xFF);
                    uint8_t offset = static_cast<uint8_t>(((w0 >> 8) & 0xFF) * 8);
                    uint32_t addr  = resolve_addr(w1);
                    if (index == 0x08 && addr + 16 <= kRdramSize) {  // G_MV_VIEWPORT
                        vp_scale[0] = static_cast<float>(rd_s16(rdram, addr + 0))  / 4.0f;
                        vp_scale[1] = static_cast<float>(rd_s16(rdram, addr + 2))  / 4.0f;
                        vp_scale[2] = static_cast<float>(rd_s16(rdram, addr + 4))  / 4.0f;
                        vp_trans[0] = static_cast<float>(rd_s16(rdram, addr + 8))  / 4.0f;
                        vp_trans[1] = static_cast<float>(rd_s16(rdram, addr + 10)) / 4.0f;
                        vp_trans[2] = static_cast<float>(rd_s16(rdram, addr + 12)) / 4.0f;
                    } else if (index == 0x0A && addr + 16 <= kRdramSize) {  // G_MV_LIGHT
                        int li = (offset >= 48) ? ((offset - 48) / 24) : -1;
                        if (li >= 0 && li < 10) {
                            lights[li].r = rd_u8(rdram, addr + 0);
                            lights[li].g = rd_u8(rdram, addr + 1);
                            lights[li].b = rd_u8(rdram, addr + 2);
                            float dx = static_cast<float>(rd_s8(rdram, addr + 8));
                            float dy = static_cast<float>(rd_s8(rdram, addr + 9));
                            float dz = static_cast<float>(rd_s8(rdram, addr + 10));
                            float len = std::sqrt(dx*dx + dy*dy + dz*dz);
                            if (len > 1e-4f) { dx /= len; dy /= len; dz /= len; }
                            lights[li].dx = dx; lights[li].dy = dy; lights[li].dz = dz;
                        }
                    }
                    break;
                }

                case 0x01: {  // G_VTX (F3DEX2)
                    int n = static_cast<int>((w0 >> 12) & 0xFF);
                    int vend = static_cast<int>((w0 & 0xFF) >> 1);
                    int v0_idx = vend - n;
                    uint32_t addr = resolve_addr(w1);
                    if (v0_idx < 0) v0_idx = 0;

                    glr::MvpEntry me{};
                    std::memcpy(me.model, model_mtx, sizeof(me.model));
                    std::memcpy(me.proj,  proj_mtx,  sizeof(me.proj));
                    std::memcpy(me.mvp,   mvp_mtx,   sizeof(me.mvp));
                    me.vtx_key = (static_cast<uint64_t>(addr) << 8) | static_cast<uint64_t>(n & 0xFF);
                    me.is_perspective = is_perspective;
                    me.vp_tx = vp_trans[0]; me.vp_ty = vp_trans[1];
                    me.vp_sx = vp_scale[0]; me.vp_sy = vp_scale[1];
                    me.fog_mul = static_cast<float>(fog_mul);
                    me.fog_off = static_cast<float>(fog_off);
                    me.fog_vtx = ((geometry_mode & 0x00010000u) != 0 && fog_params_set);
                    int32_t cur_mvp_idx = glr::g_bridge.working->push_mvp(me);

                    const bool do_lighting = (geometry_mode & 0x00020000u) != 0;
                    const bool do_texgen   = (geometry_mode & 0x00040000u) != 0;

                    float sum_ox = 0, sum_oy = 0, sum_oz = 0, sum_w = 0;
                    int loaded_n = 0;
                    uint64_t geom_hash = 14695981039346656037ull ^ static_cast<uint64_t>(n & 0xFF);

                    for (int i = 0; i < n && (v0_idx + i) < 32; ++i) {
                        uint32_t va = addr + static_cast<uint32_t>(i * 16);
                        if (va + 16 > kRdramSize) break;
                        int16_t raw_x = rd_s16(rdram, va + 0);
                        int16_t raw_y = rd_s16(rdram, va + 2);
                        int16_t raw_z = rd_s16(rdram, va + 4);
                        int16_t raw_s = rd_s16(rdram, va + 8);
                        int16_t raw_t = rd_s16(rdram, va + 10);

                        float vx = static_cast<float>(raw_x);
                        float vy = static_cast<float>(raw_y);
                        float vz = static_cast<float>(raw_z);
                        geom_hash = (geom_hash ^ ((static_cast<uint64_t>(static_cast<uint16_t>(raw_x)) << 32) |
                                                  (static_cast<uint64_t>(static_cast<uint16_t>(raw_y)) << 16) |
                                                   static_cast<uint64_t>(static_cast<uint16_t>(raw_z)))) * 1099511628211ull;
                        sum_ox += vx; sum_oy += vy; sum_oz += vz;
                        ++loaded_n;

                        float cx = vx*mvp_mtx[0][0] + vy*mvp_mtx[1][0] + vz*mvp_mtx[2][0] + mvp_mtx[3][0];
                        float cy = vx*mvp_mtx[0][1] + vy*mvp_mtx[1][1] + vz*mvp_mtx[2][1] + mvp_mtx[3][1];
                        float cz = vx*mvp_mtx[0][2] + vy*mvp_mtx[1][2] + vz*mvp_mtx[2][2] + mvp_mtx[3][2];
                        float cw = vx*mvp_mtx[0][3] + vy*mvp_mtx[1][3] + vz*mvp_mtx[2][3] + mvp_mtx[3][3];
                        sum_w += cw;

                        RspVtx& dst = vtx[v0_idx + i];
                        dst.ox = vx; dst.oy = vy; dst.oz = vz;
                        dst.mvp_idx = cur_mvp_idx;
                        dst.x = cx; dst.y = cy; dst.z = cz; dst.w = cw;
                        dst.valid_w = (std::fabs(cw) > 1e-5f);
                        if (dst.valid_w) {
                            float ecw = (cw < 0.01f) ? 0.01f : cw;
                            dst.sx = vp_trans[0] + (cx / ecw) * vp_scale[0];
                            dst.sy = vp_trans[1] - (cy / ecw) * vp_scale[1];
                            dst.sz = vp_trans[2] + (cz / ecw) * vp_scale[2];
                        } else {
                            dst.sx = 160.0f + vx; dst.sy = 120.0f - vy; dst.sz = 0.5f; dst.w = 1.0f;
                        }

                        dst.s = (static_cast<float>(raw_s) * tex_scale_s) / 32.0f;
                        dst.t = (static_cast<float>(raw_t) * tex_scale_t) / 32.0f;

                        if (do_lighting) {
                            float nx = static_cast<float>(rd_s8(rdram, va + 12)) / 127.0f;
                            float ny = static_cast<float>(rd_s8(rdram, va + 13)) / 127.0f;
                            float nz = static_cast<float>(rd_s8(rdram, va + 14)) / 127.0f;
                            // Transform normal by modelview 3x3
                            float wnx = nx*model_mtx[0][0] + ny*model_mtx[1][0] + nz*model_mtx[2][0];
                            float wny = nx*model_mtx[0][1] + ny*model_mtx[1][1] + nz*model_mtx[2][1];
                            float wnz = nx*model_mtx[0][2] + ny*model_mtx[1][2] + nz*model_mtx[2][2];
                            float nlen = std::sqrt(wnx*wnx + wny*wny + wnz*wnz);
                            if (nlen > 1e-4f) { wnx /= nlen; wny /= nlen; wnz /= nlen; }

                            float lr = lights[num_lights].r;
                            float lg = lights[num_lights].g;
                            float lb = lights[num_lights].b;
                            for (int li = 0; li < num_lights; ++li) {
                                float dot = wnx*lights[li].dx + wny*lights[li].dy + wnz*lights[li].dz;
                                if (dot > 0.0f) {
                                    lr += dot * lights[li].r;
                                    lg += dot * lights[li].g;
                                    lb += dot * lights[li].b;
                                }
                            }
                            dst.r = static_cast<uint8_t>(std::clamp(static_cast<int>(lr), 0, 255));
                            dst.g = static_cast<uint8_t>(std::clamp(static_cast<int>(lg), 0, 255));
                            dst.b = static_cast<uint8_t>(std::clamp(static_cast<int>(lb), 0, 255));

                            if (do_texgen) {
                                dst.s = ((wnx + 1.0f) * 0.5f) * 1024.0f * tex_scale_s;
                                dst.t = ((wny + 1.0f) * 0.5f) * 1024.0f * tex_scale_t;
                            }
                        } else {
                            dst.r = rd_u8(rdram, va + 12);
                            dst.g = rd_u8(rdram, va + 13);
                            dst.b = rd_u8(rdram, va + 14);
                        }

                        if ((geometry_mode & 0x00010000u) != 0 && fog_params_set) {
                            float ndc_z = (cw > 0.01f) ? (cz / cw) : 1.0f;
                            int fv = static_cast<int>(ndc_z * static_cast<float>(fog_mul) + static_cast<float>(fog_off));
                            dst.a = static_cast<uint8_t>(std::clamp(fv, 0, 255));
                        } else {
                            dst.a = rd_u8(rdram, va + 15);
                        }
                    }

                    if (loaded_n > 0 && cur_mvp_idx >= 0 && cur_mvp_idx < static_cast<int32_t>(glr::g_bridge.working->mvps.size())) {
                        auto& me_out = glr::g_bridge.working->mvps[static_cast<size_t>(cur_mvp_idx)];
                        float inv_n = 1.0f / static_cast<float>(loaded_n);
                        float mox = sum_ox * inv_n, moy = sum_oy * inv_n, moz = sum_oz * inv_n;
                        me_out.cam_x = mox*model_mtx[0][0] + moy*model_mtx[1][0] + moz*model_mtx[2][0] + model_mtx[3][0];
                        me_out.cam_y = mox*model_mtx[0][1] + moy*model_mtx[1][1] + moz*model_mtx[2][1] + model_mtx[3][1];
                        me_out.cam_z = mox*model_mtx[0][2] + moy*model_mtx[1][2] + moz*model_mtx[2][2] + model_mtx[3][2];
                        me_out.mean_w = sum_w * inv_n;
                        me_out.vtx_key = geom_hash | 0x8000000000000000ull;
                    }
                    break;
                }

                case 0x02: {  // G_MODIFYVTX (F3DEX2)
                    uint8_t where = static_cast<uint8_t>((w0 >> 16) & 0xFF);
                    int vidx = static_cast<int>((w0 & 0xFFFF) >> 1);
                    if (vidx >= 0 && vidx < 32) {
                        if (where == 0x10) {  // G_MWO_POINT_RGBA
                            vtx[vidx].r = static_cast<uint8_t>((w1 >> 24) & 0xFF);
                            vtx[vidx].g = static_cast<uint8_t>((w1 >> 16) & 0xFF);
                            vtx[vidx].b = static_cast<uint8_t>((w1 >> 8)  & 0xFF);
                            vtx[vidx].a = static_cast<uint8_t>(w1 & 0xFF);
                        } else if (where == 0x14) {  // G_MWO_POINT_ST
                            vtx[vidx].s = static_cast<float>(static_cast<int16_t>((w1 >> 16) & 0xFFFF)) / 32.0f;
                            vtx[vidx].t = static_cast<float>(static_cast<int16_t>(w1 & 0xFFFF)) / 32.0f;
                        } else if (where == 0x18) {  // G_MWO_POINT_XYSCREEN
                            vtx[vidx].sx = static_cast<float>(static_cast<int16_t>((w1 >> 16) & 0xFFFF)) / 4.0f;
                            vtx[vidx].sy = static_cast<float>(static_cast<int16_t>(w1 & 0xFFFF)) / 4.0f;
                            vtx[vidx].mvp_idx = -1;
                        } else if (where == 0x1C) {  // G_MWO_POINT_ZSCREEN
                            vtx[vidx].sz = static_cast<float>(static_cast<int16_t>((w1 >> 16) & 0xFFFF));
                        }
                    }
                    break;
                }

                case 0x05: {  // G_TRI1 (F3DEX2)
                    int i0 = static_cast<int>(((w0 >> 16) & 0xFF) >> 1);
                    int i1 = static_cast<int>(((w0 >> 8)  & 0xFF) >> 1);
                    int i2 = static_cast<int>((w0 & 0xFF) >> 1);
                    emit_tri(i0, i1, i2);
                    break;
                }

                case 0x06:    // G_TRI2 (F3DEX2)
                case 0x07: {  // G_QUAD (F3DEX2 - same encoding as G_TRI2!)
                    int i0 = static_cast<int>(((w0 >> 16) & 0xFF) >> 1);
                    int i1 = static_cast<int>(((w0 >> 8)  & 0xFF) >> 1);
                    int i2 = static_cast<int>((w0 & 0xFF) >> 1);
                    int j0 = static_cast<int>(((w1 >> 16) & 0xFF) >> 1);
                    int j1 = static_cast<int>(((w1 >> 8)  & 0xFF) >> 1);
                    int j2 = static_cast<int>((w1 & 0xFF) >> 1);
                    emit_tri(i0, i1, i2);
                    emit_tri(j0, j1, j2);
                    break;
                }

                case 0xE2: {  // G_SETOTHERMODE_L (F3DEX2)
                    uint32_t len = (w0 & 0xFFu) + 1u;
                    uint32_t sft = 32u - len - ((w0 >> 8) & 0xFFu);
                    uint32_t mask = (len >= 32u) ? 0xFFFFFFFFu : (((1u << len) - 1u) << sft);
                    othermode_l = (othermode_l & ~mask) | (w1 & mask);
                    break;
                }

                case 0xE3: {  // G_SETOTHERMODE_H (F3DEX2)
                    uint32_t len = (w0 & 0xFFu) + 1u;
                    uint32_t sft = 32u - len - ((w0 >> 8) & 0xFFu);
                    uint32_t mask = (len >= 32u) ? 0xFFFFFFFFu : (((1u << len) - 1u) << sft);
                    othermode_h = (othermode_h & ~mask) | (w1 & mask);
                    break;
                }

                case 0xFF:  // G_SETCIMG
                    cimg_addr = resolve_addr(w1);
                    break;

                case 0xFE:  // G_SETZIMG
                    zimg_addr = resolve_addr(w1);
                    break;

                case 0xFD:  // G_SETTIMG
                    timg_fmt   = static_cast<uint8_t>((w0 >> 21) & 0x07);
                    timg_siz   = static_cast<uint8_t>((w0 >> 19) & 0x03);
                    timg_width = static_cast<uint16_t>((w0 & 0x0FFF) + 1);
                    timg_addr  = resolve_addr(w1);
                    break;

                case 0xF5: {  // G_SETTILE
                    int t = (w1 >> 24) & 0x07;
                    tiles[t].fmt    = static_cast<uint8_t>((w0 >> 21) & 0x07);
                    tiles[t].siz    = static_cast<uint8_t>((w0 >> 19) & 0x03);
                    tiles[t].line   = static_cast<uint16_t>((w0 >> 9)  & 0x01FF);
                    tiles[t].tmem   = static_cast<uint16_t>(w0 & 0x01FF);
                    tiles[t].pal    = static_cast<uint8_t>((w1 >> 20) & 0x0F);
                    tiles[t].cmt    = static_cast<uint8_t>((w1 >> 18) & 0x03);
                    tiles[t].maskt  = static_cast<uint8_t>((w1 >> 14) & 0x0F);
                    tiles[t].shiftt = static_cast<uint8_t>((w1 >> 10) & 0x0F);
                    tiles[t].cms    = static_cast<uint8_t>((w1 >> 8)  & 0x03);
                    tiles[t].masks  = static_cast<uint8_t>((w1 >> 4)  & 0x0F);
                    tiles[t].shifts = static_cast<uint8_t>((w1 >> 0)  & 0x0F);
                    if (t == 0) active_tile = 0;
                    break;
                }

                case 0xF2: {  // G_SETTILESIZE
                    int t = (w1 >> 24) & 0x07;
                    tiles[t].uls = (w0 >> 12) & 0x0FFF;
                    tiles[t].ult = w0 & 0x0FFF;
                    tiles[t].lrs = (w1 >> 12) & 0x0FFF;
                    tiles[t].lrt = w1 & 0x0FFF;
                    active_tile = t;
                    break;
                }

                case 0xF4: {  // G_LOADTILE
                    int t   = (w1 >> 24) & 0x07;
                    int uls = (w0 >> 12) & 0x0FFF;
                    int ult = w0 & 0x0FFF;
                    int lrs = (w1 >> 12) & 0x0FFF;
                    int lrt = w1 & 0x0FFF;
                    tiles[t].uls = uls; tiles[t].ult = ult;
                    tiles[t].lrs = lrs; tiles[t].lrt = lrt;
                    int u0 = uls >> 2, v0_t = ult >> 2;
                    int u1 = lrs >> 2, v1_t = lrt >> 2;
                    int w_tex = std::max(1, u1 - u0 + 1);
                    int h_tex = std::max(1, v1_t - v0_t + 1);
                    uint32_t dst_tmem = (tiles[t].tmem * 8u) & 0xFFFu;
                    uint32_t dst_row_bytes = tiles[t].line * 8u;
                    if (dst_row_bytes == 0) {
                        uint32_t raw_rb = (timg_siz == 2) ? (w_tex * 2) :
                                          (timg_siz == 1) ? w_tex :
                                          (timg_siz == 0) ? ((w_tex + 1) / 2) : (w_tex * 4);
                        dst_row_bytes = (raw_rb + 7u) & ~7u;
                    }
                    for (int row = 0; row < h_tex && row < 256; ++row) {
                        uint32_t src_row_off = 0, copy_bytes = 0;
                        if (timg_siz == 2) { src_row_off = ((v0_t + row) * timg_width + u0) * 2; copy_bytes = w_tex * 2; }
                        else if (timg_siz == 1) { src_row_off = (v0_t + row) * timg_width + u0; copy_bytes = w_tex; }
                        else if (timg_siz == 0) { src_row_off = ((v0_t + row) * timg_width + u0) / 2; copy_bytes = (w_tex + 1) / 2; }
                        else { src_row_off = ((v0_t + row) * timg_width + u0) * 4; copy_bytes = w_tex * 4; }
                        if (copy_bytes > 4096) copy_bytes = 4096;
                        const uint32_t odd_xor = (row & 1) ? 4u : 0u;
                        for (uint32_t b = 0; b < copy_bytes && (timg_addr + src_row_off + b) < kRdramSize; ++b) {
                            uint32_t dst_off = ((dst_tmem + static_cast<uint32_t>(row) * dst_row_bytes + b) ^ odd_xor) & 0xFFFu;
                            tmem[dst_off] = rd_u8(rdram, timg_addr + src_row_off + b);
                        }
                    }
                    break;
                }

                case 0xF3: {  // G_LOADBLOCK (with authentic N64 dxt odd-row 32-bit word swap!)
                    int t = (w1 >> 24) & 0x07;
                    int uls = (w0 >> 12) & 0x0FFF;
                    int lrs = (w1 >> 12) & 0x0FFF;
                    uint32_t dxt = w1 & 0x0FFFu;
                    int n_texels = std::max(1, lrs - uls + 1);
                    uint8_t load_siz = tiles[t].siz;
                    int bytes_to_copy = n_texels * 2;
                    int src_byte_off = uls * 2;
                    if (load_siz == 1) { bytes_to_copy = n_texels; src_byte_off = uls; }
                    else if (load_siz == 0) { bytes_to_copy = (n_texels + 1) / 2; src_byte_off = uls / 2; }
                    else if (load_siz == 3) { bytes_to_copy = n_texels * 4; src_byte_off = uls * 4; }
                    if (bytes_to_copy > 4096) bytes_to_copy = 4096;
                    uint32_t dst_tmem = (tiles[t].tmem * 8u) & 0xFFFu;
                    uint32_t line_fp = 0;
                    for (int b = 0; b < bytes_to_copy && (timg_addr + src_byte_off + b) < kRdramSize; ++b) {
                        uint32_t odd_xor = ((line_fp >> 11) & 1u) ? 4u : 0u;
                        tmem[((dst_tmem + static_cast<uint32_t>(b)) ^ odd_xor) & 0xFFFu] = rd_u8(rdram, timg_addr + src_byte_off + b);
                        if ((b & 7) == 7) {
                            line_fp += dxt;
                        }
                    }
                    break;
                }

                case 0xF0: {  // G_LOADTLUT
                    int t = (w1 >> 24) & 0x07;
                    int uls = (w0 >> 12) & 0x0FFF;
                    int lrs = (w1 >> 12) & 0x0FFF;
                    int count = std::clamp(((lrs - uls) >> 2) + 1, 1, 256);
                    int tlut_base = (tiles[t].tmem >= 0x100) ? ((tiles[t].tmem - 0x100) & 0xFF) : 0;
                    for (int c = 0; c < count && (timg_addr + c * 2) < kRdramSize; ++c) {
                        uint16_t val = rd_u16(rdram, timg_addr + c * 2);
                        tlut[(tlut_base + c) & 0xFF] = val;
                        if (val != 0) tlut_loaded = true;
                    }
                    break;
                }

                case 0xF7:  // G_SETFILLCOLOR
                    fill_color = static_cast<uint16_t>(w1 & 0xFFFFu);
                    break;

                case 0xFA:  // G_SETPRIMCOLOR
                    prim_r = static_cast<uint8_t>((w1 >> 24) & 0xFF);
                    prim_g = static_cast<uint8_t>((w1 >> 16) & 0xFF);
                    prim_b = static_cast<uint8_t>((w1 >> 8)  & 0xFF);
                    prim_a = static_cast<uint8_t>(w1 & 0xFF);
                    break;

                case 0xFB:  // G_SETENVCOLOR
                    env_r = static_cast<uint8_t>((w1 >> 24) & 0xFF);
                    env_g = static_cast<uint8_t>((w1 >> 16) & 0xFF);
                    env_b = static_cast<uint8_t>((w1 >> 8)  & 0xFF);
                    env_a = static_cast<uint8_t>(w1 & 0xFF);
                    break;

                case 0xF8:  // G_SETFOGCOLOR
                    fog_r = static_cast<uint8_t>((w1 >> 24) & 0xFF);
                    fog_g = static_cast<uint8_t>((w1 >> 16) & 0xFF);
                    fog_b = static_cast<uint8_t>((w1 >> 8)  & 0xFF);
                    fog_a = static_cast<uint8_t>(w1 & 0xFF);
                    break;

                case 0xFC: {  // G_SETCOMBINE
                    cc_a0  = (w0 >> 20) & 0x0F;
                    cc_c0  = (w0 >> 15) & 0x1F;
                    cc_Aa0 = (w0 >> 12) & 0x07;
                    cc_Ac0 = (w0 >> 9)  & 0x07;
                    cc_a1  = (w0 >> 5)  & 0x0F;
                    cc_c1  = (w0 >> 0)  & 0x1F;
                    cc_b0  = (w1 >> 28) & 0x0F;
                    cc_b1  = (w1 >> 24) & 0x0F;
                    cc_Aa1 = (w1 >> 21) & 0x07;
                    cc_Ac1 = (w1 >> 18) & 0x07;
                    cc_d0  = (w1 >> 15) & 0x07;
                    cc_Ab0 = (w1 >> 12) & 0x07;
                    cc_Ad0 = (w1 >> 9)  & 0x07;
                    cc_d1  = (w1 >> 6)  & 0x07;
                    cc_Ab1 = (w1 >> 3)  & 0x07;
                    cc_Ad1 = (w1 >> 0)  & 0x07;
                    cc_uses_tex = (cc_a0 == 1 || cc_a0 == 2 || cc_b0 == 1 || cc_b0 == 2 ||
                                   cc_c0 == 1 || cc_c0 == 2 || cc_c0 == 8 || cc_c0 == 9 ||
                                   cc_d0 == 1 || cc_d0 == 2);
                    if (!cc_uses_tex) {
                        if (cc_Ad0 == 1) cc_Ad0 = 6;
                        if (cc_Ad1 == 1) cc_Ad1 = 6;
                    }
                    break;
                }

                case 0xED:  // G_SETSCISSOR
                    scissor_ulx = std::clamp(static_cast<int>((w0 >> 12) & 0xFFF) >> 2, 0, 320);
                    scissor_uly = std::clamp(static_cast<int>(w0 & 0xFFF) >> 2, 0, 240);
                    scissor_lrx = std::clamp(static_cast<int>((w1 >> 12) & 0xFFF) >> 2, 0, 320);
                    scissor_lry = std::clamp(static_cast<int>(w1 & 0xFFF) >> 2, 0, 240);
                    // Expand full-screen N64 CRT overscan scissor (e.g. 8,8..312,232) to full 320x240
                    if (scissor_ulx <= 12 && scissor_uly <= 12 && scissor_lrx >= 308 && scissor_lry >= 228) {
                        scissor_ulx = 0; scissor_uly = 0;
                        scissor_lrx = 320; scissor_lry = 240;
                    }
                    break;

                case 0xE4:    // G_TEXRECT
                case 0xE5: {  // G_TEXRECTFLIP
                    if (pc + 16 <= kRdramSize) {
                        uint32_t w3 = rd_u32(rdram, pc + 4);
                        uint32_t w5 = rd_u32(rdram, pc + 12);
                        pc += 16;
                        int lrx_fp = (w0 >> 12) & 0x0FFF;
                        int lry_fp = w0 & 0x0FFF;
                        int tile_i = (w1 >> 24) & 0x07;
                        int ulx_fp = (w1 >> 12) & 0x0FFF;
                        int uly_fp = w1 & 0x0FFF;
                        int16_t s_fp = static_cast<int16_t>((w3 >> 16) & 0xFFFF);
                        int16_t t_fp = static_cast<int16_t>(w3 & 0xFFFF);
                        int16_t dsdx_fp = static_cast<int16_t>((w5 >> 16) & 0xFFFF);
                        int16_t dtdy_fp = static_cast<int16_t>(w5 & 0xFFFF);
                        draw_texrect(ulx_fp, uly_fp, lrx_fp, lry_fp, tile_i, s_fp, t_fp, dsdx_fp, dtdy_fp, op == 0xE5);
                    }
                    break;
                }

                case 0xF6: {  // G_FILLRECT
                    // Ignore depth-buffer clears (when cimg_addr == zimg_addr)
                    if (cimg_addr != 0 && cimg_addr != zimg_addr) {
                        uint32_t cycle_type = (othermode_h >> 20) & 3u;
                        bool is_fill_cyc = (cycle_type == 3u);
                        int lrx = static_cast<int>((w0 >> 12) & 0xFFF) >> 2;
                        int lry = static_cast<int>(w0 & 0xFFF) >> 2;
                        int ulx = static_cast<int>((w1 >> 12) & 0xFFF) >> 2;
                        int uly = static_cast<int>(w1 & 0xFFF) >> 2;
                        ulx = std::clamp(ulx, 0, 320);
                        uly = std::clamp(uly, 0, 240);
                        lrx = std::clamp(lrx, 0, 320);
                        lry = std::clamp(lry, 0, 240);
                        float x0 = static_cast<float>(ulx);
                        float y0 = static_cast<float>(uly);
                        float x1 = static_cast<float>(is_fill_cyc ? std::min(320, lrx + 1) : lrx);
                        float y1 = static_cast<float>(is_fill_cyc ? std::min(240, lry + 1) : lry);
                        const bool is_black_overscan =
                            is_fill_cyc &&
                            (qol::g_settings.aspect_mode == qol::ASPECT_16_9) &&
                            ((fill_color & 0xFFFEu) == 0u) &&
                            ((ulx <= 4 && lrx <= 24) || (ulx >= 296 && lrx >= 316));
                        if (!is_black_overscan && x1 > x0 && y1 > y0) {
                            glr::DrawCmd cmd{};
                            cmd.mvp_idx = -1;
                            const bool wide_fill = (!glr::g_bridge.frame_has_3d_persp) || (x0 <= 16.0f && x1 >= 304.0f);
                            cmd.space_mode = wide_fill ? glr::SPACE_2D_FILL : glr::SPACE_2D_HUD;
                            cmd.sc_ulx = scissor_ulx; cmd.sc_uly = scissor_uly;
                            cmd.sc_lrx = scissor_lrx; cmd.sc_lry = scissor_lry;
                            if (is_fill_cyc) {
                                float fr = (((fill_color >> 11) & 0x1F) * 255 / 31) / 255.0f;
                                float fg = (((fill_color >> 6)  & 0x1F) * 255 / 31) / 255.0f;
                                float fb = (((fill_color >> 1)  & 0x1F) * 255 / 31) / 255.0f;
                                cmd.is_fillrect = 1;
                                glr::g_bridge.working->push_quad(
                                    cmd,
                                    glr::GlVertex{x0, y0, 0.0f, 1.0f, 0, 0, fr, fg, fb, 1.0f},
                                    glr::GlVertex{x1, y0, 0.0f, 1.0f, 0, 0, fr, fg, fb, 1.0f},
                                    glr::GlVertex{x1, y1, 0.0f, 1.0f, 0, 0, fr, fg, fb, 1.0f},
                                    glr::GlVertex{x0, y1, 0.0f, 1.0f, 0, 0, fr, fg, fb, 1.0f});
                            } else {
                                // 1-cycle / 2-cycle FILLRECT uses color combiner (e.g., translucent fade overlays)
                                cmd.is_fillrect = 0;
                                cmd.use_tex = 0;
                                cmd.two_cycle = (cycle_type == 1u) ? 1 : 0;
                                cmd.cc_a0 = cc_a0; cmd.cc_b0 = cc_b0; cmd.cc_c0 = cc_c0; cmd.cc_d0 = cc_d0;
                                cmd.cc_Aa0 = cc_Aa0; cmd.cc_Ab0 = cc_Ab0; cmd.cc_Ac0 = cc_Ac0; cmd.cc_Ad0 = cc_Ad0;
                                cmd.cc_a1 = cc_a1; cmd.cc_b1 = cc_b1; cmd.cc_c1 = cc_c1; cmd.cc_d1 = cc_d1;
                                cmd.cc_Aa1 = cc_Aa1; cmd.cc_Ab1 = cc_Ab1; cmd.cc_Ac1 = cc_Ac1; cmd.cc_Ad1 = cc_Ad1;
                                cmd.prim[0] = prim_r / 255.0f; cmd.prim[1] = prim_g / 255.0f;
                                cmd.prim[2] = prim_b / 255.0f; cmd.prim[3] = prim_a / 255.0f;
                                cmd.env[0]  = env_r  / 255.0f; cmd.env[1]  = env_g  / 255.0f;
                                cmd.env[2]  = env_b  / 255.0f; cmd.env[3]  = env_a  / 255.0f;
                                cmd.is_xlu_blend = 1;
                                glr::g_bridge.working->push_quad(
                                    cmd,
                                    glr::GlVertex{x0, y0, 0.0f, 1.0f, 0, 0, 1, 1, 1, 1},
                                    glr::GlVertex{x1, y0, 0.0f, 1.0f, 0, 0, 1, 1, 1, 1},
                                    glr::GlVertex{x1, y1, 0.0f, 1.0f, 0, 0, 1, 1, 1, 1},
                                    glr::GlVertex{x0, y1, 0.0f, 1.0f, 0, 0, 1, 1, 1, 1});
                            }
                        }
                    }
                    break;
                }

                default:
                    if (!unhandled_logged[op]) {
                        unhandled_logged[op] = true;
                        std::fprintf(stderr, "[F3DEX2] Unhandled opcode 0x%02X (w0=0x%08X w1=0x%08X)\n", op, w0, w1);
                        std::fflush(stderr);
                    }
                    break;
            }
        }
    }
};

inline State g_state{};

}  // namespace f3dex2
