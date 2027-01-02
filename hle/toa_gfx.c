#ifndef HLE_HOST
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/io/dirent.h>
#include <psp2/io/fcntl.h>
extern void *sceDmacMemcpy(void *pDestination, const void *pSource, SceSize uiSize);
#ifdef __ARM_NEON
#include <arm_neon.h>
#endif
#include "gxv.h"
#include "gxv3d.h"
#include "gxv_shaders.h"
#ifndef TOA_GPU_SKIN4
#define TOA_GPU_SKIN4 1
#endif
#ifndef TOA_WAVE9_DMA_FAST
#define TOA_WAVE9_DMA_FAST 1
#endif
#ifndef TOA_WAVE10_C1_SPIN
#define TOA_WAVE10_C1_SPIN 1
#endif
#ifndef TOA_WAVE12B_P16_LUT
#define TOA_WAVE12B_P16_LUT 1
#endif
#ifndef TOA_WAVE12B_SWZ_DIRECT
#define TOA_WAVE12B_SWZ_DIRECT 1
#endif
#ifndef TOA_WAVE12B_PEND_1024
#define TOA_WAVE12B_PEND_1024 1
#endif
#ifndef TOA_WAVE13_CLUT_FAST
#define TOA_WAVE13_CLUT_FAST 1
#endif
#ifndef TOA_WAVE13_SUBPAGE_SWZ
#define TOA_WAVE13_SUBPAGE_SWZ 0 /* Disabled: sub-page direct swizzle LUTs assume full 128-wide GS pages, garbling 64x64/32x32 HUD portraits & icons on eviction */
#endif
#ifndef TOA_WAVE14_DMA_FAST
#define TOA_WAVE14_DMA_FAST 1
#endif
#ifndef TOA_WAVE14_C0_PROF
#define TOA_WAVE14_C0_PROF 1
#endif
#ifndef TOA_WAVE17_PEND_FAST
#define TOA_WAVE17_PEND_FAST 1 /* Wave 34: re-enabled with Wave 23 chronological order + Wave 25 refcount + Wave 30 partial evict */
#endif
#ifndef TOA_WAVE17_SRC_TEX_CACHE
#define TOA_WAVE17_SRC_TEX_CACHE 1 /* Wave 26: Re-enabled with TOA_WAVE18_DSRC_SAFE + TOA_WAVE23_DSRC_8WAY + TOA_WAVE23_PEND_ORDER_FIX to stop spell tbp0-shift texture thrashing */
#endif
#ifndef TOA_WAVE18_DSRC_SAFE
#define TOA_WAVE18_DSRC_SAFE 1 /* Key s_dsrc_tex by chash, disable in-place d_swap, track L1 frame ptr */
#endif
#ifndef TOA_WAVE18_CUTOUT_TRANS_ONLY
#define TOA_WAVE18_CUTOUT_TRANS_ONLY 1 /* Only convert zw=1 a1=0x44 to aref=96 cutout when texture actually has alpha */
#endif
#ifndef TOA_WAVE19_SAFE_ZC
#define TOA_WAVE19_SAFE_ZC 0 /* Dialed back: snapshot/bwp guard worsened texture artifacts */
#endif
#ifndef TOA_WAVE20_ZERO_ALPHA_CULL
#define TOA_WAVE20_ZERO_ALPHA_CULL 1 /* Skip blended 3D draws whose VU1 fade alpha g_vu_mem[0x3fb].w == 0 (e.g. hidden Luke inside Albiore) */
#endif
#ifndef TOA_WAVE20_SKY_BLEND
#define TOA_WAVE20_SKY_BLEND 1 /* Keep skybox/cloud dome (mpg=0x744) & scrolling FX (mpg=0x56c) smoothly alpha-blended & bilinear instead of hard aref=96 cutout */
#endif
#ifndef TOA_WAVE21_VU1_UV_MAT
#define TOA_WAVE21_VU1_UV_MAT 1 /* Apply VU1 affine UV matrix (g_vu_mem[0x3BC..0x3BE] / [0x3C3..0x3C5]) for scrolling clouds, ocean, tornado, waterfalls & FX */
#endif
#ifndef TOA_WAVE21_CULL_YPAD
#define TOA_WAVE21_CULL_YPAD 1 /* Add 24px Y guard padding to non-skinned frustum pre-cull to prevent overworld edge/hill flickering */
#endif
#ifndef TOA_WAVE21_SAFE_REF_ZC
#define TOA_WAVE21_SAFE_REF_ZC 1 /* Do not zero-copy REF/REFE/REFS within 512KB of tadr (volatile per-frame DMA scratch arena) */
#endif
#ifndef TOA_WAVE21_FENCE_FLUSH
#define TOA_WAVE21_FENCE_FLUSH 1 /* Flush Core 2 3D batch before releasing Core 0 at ch==7 frame fence so hle_ram ping-pong buffers cannot race */
#endif
#ifndef TOA_WAVE22_NO_ZC_RACE
#define TOA_WAVE22_NO_ZC_RACE 0 /* Reverted: cleared of rock blinking and caused major FPS drops; zero-copy is NOT the culprit */
#endif
#ifndef TOA_WAVE22_AUTO_VOL_ZC
#define TOA_WAVE22_AUTO_VOL_ZC 1 /* Auto-detect mutating 64KB hle_ram pages via 3-word signature; keep static assets zero-copy for full FPS while copying volatile pages & <512B packets inline */
#endif
#ifndef TOA_WAVE22_AUTO_VOL_COALESCE
#define TOA_WAVE22_AUTO_VOL_COALESCE 1 /* Coalesce nearby volatile 64KB pages (+/-16 pages) with +/-4 page padding so dynamic heap arenas lock down in 1-2 hits instead of flickering per newly touched chunk */
#endif
#ifndef TOA_WAVE22_SAFE_PEND_COPY
#define TOA_WAVE22_SAFE_PEND_COPY 1 /* Always snapshot pending texture uploads into s_pend_buf instead of holding raw hle_ram pointers until draw time, preventing Core 0 staging-buffer overwrites from baking corrupted tiles into cached textures */
#endif
#ifndef TOA_WAVE22_P4_SPAN_FIX
#define TOA_WAVE22_P4_SPAN_FIX 1 /* Fix PSMT4 sub-page block span (32x32->3 blks, 32x64/64x64->12 blks) so bottom halves of 4-bit textures flush & hash completely */
#endif
#ifndef TOA_WAVE23_AABB_CACHE
#define TOA_WAVE23_AABB_CACHE 1 /* Restored: wireframes confirm rock geometry is always drawn; issue is CLUT/VRAM shift */
#endif
#ifndef TOA_WAVE23_NEON_DMA_COPY
#define TOA_WAVE23_NEON_DMA_COPY 0 /* Dialed back: unaligned vld1q/vst1q was +1.0ms/f slower than Vita newlib LDMIA/STMIA memcpy on Cortex-A9 */
#endif
#ifndef TOA_WAVE23_ZC_MIN128
#define TOA_WAVE23_ZC_MIN128 0 /* Dialed back: only moved ~15KB/f to ZC while adding zc_sig3 overhead */
#endif
#ifndef TOA_WAVE23_ZC_INLINE_PKT
#define TOA_WAVE23_ZC_INLINE_PKT 0 /* Dialed back: zero-copying id==1/2/5 cnt/next/call DMA command buffers races on cutscene/camera buffer reuse, blinking rocks & Jade cutscene textures */
#endif
#ifndef TOA_WAVE23_TEX_8WAY
#define TOA_WAVE23_TEX_8WAY 1 /* Bump s_vtex from 4-way (2048) to 8-way (4096) to stop same-frame P8 CLUT-variant thrashing (evsf=57, rec=122) during spell bursts */
#endif
#ifndef TOA_WAVE23_DSRC_8WAY
#define TOA_WAVE23_DSRC_8WAY 1 /* Bump s_dsrc_tex from 4-way (1024) to 8-way (2048) to cut direct-texture misses during Nebilim spell bursts */
#endif
#ifndef TOA_WAVE23_AUTO_VOL_FIX
#define TOA_WAVE23_AUTO_VOL_FIX 1 /* Restored: only 2 ZC_VOLATILE_PAGE hits in full Nebilim run */
#endif
#ifndef TOA_WAVE23_ZC_SHADOW_PROBE
#define TOA_WAVE23_ZC_SHADOW_PROBE 0 /* Dialed back with TOA_WAVE23_ZC_INLINE_PKT */
#endif
#ifndef TOA_WAVE23_PEND_ORDER_FIX
#define TOA_WAVE23_PEND_ORDER_FIX 1 /* Preserve strict chronological GS upload order in flush_pending_uploads_range via backward transitive overlap expansion */
#endif
#ifndef TOA_WAVE24_RING_REWIND
#define TOA_WAVE24_RING_REWIND 1 /* Rewind empty Core 0->1 DMA ring back to offset 0 to keep working set hot in Vita L2 cache & TLB */
#endif
#ifndef TOA_WAVE24_ZC_SAMPLE
#define TOA_WAVE24_ZC_SAMPLE 1 /* After 8 clean checks on a 64KB page, sample zc_sig3 1-in-8 frames to cut Core 0 cold-DRAM misses by ~87% */
#endif
#ifndef TOA_WAVE24_DMA_PREFETCH
#define TOA_WAVE24_DMA_PREFETCH 1 /* Prefetch upcoming inline DMA segments in hle.dma_copy loop */
#endif
#ifndef TOA_WAVE25_PEND_REFCOUNT
#define TOA_WAVE25_PEND_REFCOUNT 1 /* Exact per-page refcount on s_pend_page_mask + bounded range swizzle to eliminate O(885) stale scans */
#endif
#ifndef TOA_WAVE26_DSRC_ORIG_PTR
#define TOA_WAVE26_DSRC_ORIG_PTR 1 /* Preserve guest RAM src_ptr in u->zc_key even when TOA_WAVE22_SAFE_PEND_COPY snapshots <=128KB uploads, so spell textures hit s_dsrc_tex across tbp0 shifts */
#endif
#ifndef TOA_WAVE28_GPU_SKIN_FAST
#define TOA_WAVE28_GPU_SKIN_FAST 1 /* Specialized 32-bit packed vertex loop + prefetch for gpu_skin (cuts Core 2 sk=9.4-10.9ms) */
#endif
#ifndef TOA_WAVE28_TEX_DIM_REUSE
#define TOA_WAVE28_TEX_DIM_REUSE 1 /* Prefer evicting a matching (w,h,fmt) old-frame s_vtex slot to cut gxv_tex_destroy/create churn */
#endif
#ifndef TOA_WAVE29_SAMEF_PAL_COPY
#define TOA_WAVE29_SAMEF_PAL_COPY 1 /* Fast pixel-copy from pix_samef on same-frame CLUT-cycled spell textures (skips VRAM flush + PS2 unswizzle) */
#endif
#ifndef TOA_WAVE30_PEND_PARTIAL_EVICT
#define TOA_WAVE30_PEND_PARTIAL_EVICT 1 /* Partial oldest-evict on PEND_BUF_BYTES overflow + metadata-only dead compact (kills 858->369 sawtooth spikes) */
#endif
#ifndef TOA_WAVE30_MPG47_FAST_VERT
#define TOA_WAVE30_MPG47_FAST_VERT 1 /* Single-pass strip vertex packing in exec_mpg47 (1x RGBA/Z per vertex instead of 3x) */
#endif
#ifndef TOA_WAVE31_PEND_2048
#define TOA_WAVE31_PEND_2048 1 /* Double PEND_UP_MAX 1024->2048 & lower oldest-evict batch 256->64 to stop spell-burst 24.5MB swizzle storms */
#endif
#ifndef TOA_WAVE31_EXACT_CLUT_SPAN
#define TOA_WAVE31_EXACT_CLUT_SPAN 1 /* Flush exact CLUT block span (1/3/6 blks) instead of hardcoded 16 blks to stop false transitive cascades */
#endif
#ifndef TOA_WAVE32_PEND_SUBRECT
#define TOA_WAVE32_PEND_SUBRECT 1 /* Enqueue small PSMCT32 sub-rect uploads (16x16 CLUTs) into s_pend_up to eliminate fr=2245 (24.9MB) flush storms */
#endif
#ifndef TOA_WAVE32_2D_ATEST
#define TOA_WAVE32_2D_ATEST 1 /* Honor PS2 TEST_1 alpha-test on non-blended textured 2D draws in exec_mpg47 (fixes loading dots black box) */
#endif
#ifndef TOA_WAVE33_DIRECT_HISTORY
#define TOA_WAVE33_DIRECT_HISTORY 1 /* Preserve zc_key direct-tex metadata across s_pend_up flushes so s_dsrc_tex still hits (99.8% hit rate) */
#endif
#ifndef TOA_WAVE33_SUBRECT_DEDUP
#define TOA_WAVE33_SUBRECT_DEDUP 1 /* Deduplicate identical is_clut==2 sub-rects & compact dead holes on sub-rect enqueues */
#endif
#ifndef TOA_WAVE34_ADD_FX_B2W
#define TOA_WAVE34_ADD_FX_B2W 1 /* Allow PS2 0xFF000000 uncolored-mesh sentinel -> white on additive (GXV_BLEND_ONE) FX ONLY when ALL vertices have zero RGB (fixes Guardian without breaking gradient light rays whose outer vertices fade to 0x80000000/0xFF000000) */
#endif
static inline int toa_all_black_rgb(const uint32_t *colp, uint32_t n) {
    for (uint32_t k = 0; k < n; k++) {
        if ((colp[k] & 0x00FFFFFFu) != 0u) return 0;
    }
    return n != 0u;
}
extern void hle_sysc_top3_str(char *buf, size_t sz, uint32_t frames);
typedef struct { float x, y, z; float u, v; uint32_t col; } ToaV3d;
typedef struct {
    float x, y, z;
    float u, v;
    int8_t nx, ny, nz, pad;
    uint8_t idx[4];
    uint8_t w[4];
} ToaV3dSkin4; /* 32 bytes == sizeof(GxvVert), fits in-place in B->out */
static int s_v3d_ready = 0, s_v3d_layout = -1;
static int s_v3d_skin4_ready = 0, s_v3d_skin4_layout = -1;
static uint32_t s_draws_v3d = 0;
static float s_v3d_last_m[16];
static float s_v3d_last_vp0 = 0.0f, s_v3d_last_vp1 = 0.0f, s_v3d_last_vp2 = 0.0f;
static int s_v3d_cam_valid = 0;
static GxvShaderSet s_gxv_sh;
static int s_gxv_ready = 0, s_gxv_tex = 0;
static uint32_t s_vita_fb[512 * 448];
#endif
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "hle.h"

static uint8_t g_vram[4 * 1024 * 1024];
static uint64_t g_alpha1 = 0x44;
static uint64_t g_tex1 = 0x20ULL;
#ifndef TOA_ATEST_FAST_OPAQUE
#define TOA_ATEST_FAST_OPAQUE 1
#endif
static uint64_t g_test1 = 0x0000000000030000ULL;
static int g_zmsk = 0;
static uint32_t s_atest_fast_blend = 0u, s_atest_fast_opq = 0u;
static inline void apply_ps2_atest(GxvState *st, int textured, int blend, uint8_t has_trans) {
    uint32_t ate = (uint32_t)(g_test1 & 1u);
    uint32_t atst = (uint32_t)((g_test1 >> 1) & 7u);
    uint32_t aref = (uint32_t)((g_test1 >> 4) & 0xFFu);
    uint32_t afail = (uint32_t)((g_test1 >> 12) & 3u);
    if (textured && ate && afail == 0u && atst != 1u) {
        uint8_t gxv_aref = (uint8_t)((aref >= 0x80u) ? 255u : (aref << 1));
        /* Blended zwrite-off spell/particle draws with low aref are near-invisible at low alpha;
           use GXV_AT_ALWAYS so GXM picks the fast no-discard fragment program on SGX543. */
#if TOA_ATEST_FAST_OPAQUE
        if (blend && g_zmsk && ((atst == 6u && aref <= 8u) || (atst == 5u && aref <= 9u))) {
            st->atest = GXV_AT_ALWAYS;
            st->aref = 0;
            s_atest_fast_blend++;
            return;
        }
        /* Opaque textures (every used texel has alpha >= 240) with non-blended GREATER/GEQUAL
           alpha test are guaranteed to pass 100% of pixels — skip discard FP on SGX543. */
        if (!blend && !has_trans && ((atst == 6u && gxv_aref < 240u) || (atst == 5u && gxv_aref <= 240u))) {
            st->atest = GXV_AT_ALWAYS;
            st->aref = 0;
            s_atest_fast_opq++;
            return;
        }
#else
        if (blend && g_zmsk && ((atst == 6u && aref == 0u) || (atst == 5u && aref <= 1u))) {
            st->atest = GXV_AT_ALWAYS;
            st->aref = 0;
            return;
        }
#endif
        static const uint8_t map[8] = {
            GXV_AT_NEVER, GXV_AT_ALWAYS, GXV_AT_LESS, GXV_AT_LEQUAL,
            GXV_AT_EQUAL, GXV_AT_GEQUAL, GXV_AT_GREATER, GXV_AT_NOTEQUAL
        };
        st->atest = map[atst];
        st->aref = gxv_aref;
    } else if (blend && g_zmsk) {
        st->atest = GXV_AT_ALWAYS;
        st->aref = 0;
    } else {
#if TOA_ATEST_FAST_OPAQUE
        if (textured && !blend && (!ate || atst == 1u)) {
            st->atest = GXV_AT_ALWAYS;
            st->aref = 0;
            if (has_trans) s_atest_fast_opq++;
        } else {
            st->atest = (textured && (blend || has_trans)) ? GXV_AT_GREATER : GXV_AT_ALWAYS;
            st->aref = blend ? 16 : 64;
        }
#else
        st->atest = (textured && (blend || has_trans)) ? GXV_AT_GREATER : GXV_AT_ALWAYS;
        st->aref = blend ? 16 : 64;
#endif
    }
}
#ifdef HLE_HOST
static uint32_t g_fb[512 * 448];
#endif
static uint32_t g_seen_dpsm, g_seen_tpsm, g_seen_cpsm;

static const uint8_t blk32[32] = {
     0, 1, 4, 5,16,17,20,21,  2, 3, 6, 7,18,19,22,23,
     8, 9,12,13,24,25,28,29, 10,11,14,15,26,27,30,31
};
static const uint8_t blk16[32] = {
     0, 2, 8,10, 1, 3, 9,11,  4, 6,12,14, 5, 7,13,15,
    16,18,24,26,17,19,25,27, 20,22,28,30,21,23,29,31
};
static const uint8_t blk8[32] = {
     0, 1, 4, 5,16,17,20,21,  2, 3, 6, 7,18,19,22,23,
     8, 9,12,13,24,25,28,29, 10,11,14,15,26,27,30,31
};
static const uint8_t blk4[32] = {
     0, 2, 8,10, 1, 3, 9,11,  4, 6,12,14, 5, 7,13,15,
    16,18,24,26,17,19,25,27, 20,22,28,30,21,23,29,31
};
static const uint8_t col32[16] = { 0,1,4,5,8,9,12,13, 2,3,6,7,10,11,14,15 };
static const uint8_t col16[32] = {
     0, 1, 4, 5, 8, 9,12,13,  0, 1, 4, 5, 8, 9,12,13,
     2, 3, 6, 7,10,11,14,15,  2, 3, 6, 7,10,11,14,15
};
static const uint8_t col8[2][4][16] = {
    { { 0, 1, 4, 5, 8, 9,12,13, 16,17,20,21,24,25,28,29},
      { 2, 3, 6, 7,10,11,14,15, 18,19,22,23,26,27,30,31},
      {32,33,36,37,40,41,44,45, 48,49,52,53,56,57,60,61},
      {34,35,38,39,42,43,46,47, 50,51,54,55,58,59,62,63} },
    { { 8, 9,12,13, 0, 1, 4, 5, 24,25,28,29,16,17,20,21},
      {10,11,14,15, 2, 3, 6, 7, 26,27,30,31,18,19,22,23},
      {40,41,44,45,32,33,36,37, 56,57,60,61,48,49,52,53},
      {42,43,46,47,34,35,38,39, 58,59,62,63,50,51,54,55} }
};
static const uint8_t col4[2][4][32] = {
    { { 0, 1, 4, 5, 8, 9,12,13,  2, 3, 6, 7,10,11,14,15, 16,17,20,21,24,25,28,29, 18,19,22,23,26,27,30,31},
      {32,33,36,37,40,41,44,45, 34,35,38,39,42,43,46,47, 48,49,52,53,56,57,60,61, 50,51,54,55,58,59,62,63},
      {64,65,68,69,72,73,76,77, 66,67,70,71,74,75,78,79, 80,81,84,85,88,89,92,93, 82,83,86,87,90,91,94,95},
      {96,97,100,101,104,105,108,109, 98,99,102,103,106,107,110,111, 112,113,116,117,120,121,124,125, 114,115,118,119,122,123,126,127} },
    { { 8, 9,12,13, 0, 1, 4, 5, 10,11,14,15, 2, 3, 6, 7, 24,25,28,29,16,17,20,21, 26,27,30,31,18,19,22,23},
      {40,41,44,45,32,33,36,37, 42,43,46,47,34,35,38,39, 56,57,60,61,48,49,52,53, 58,59,62,63,50,51,54,55},
      {72,73,76,77,64,65,68,69, 74,75,78,79,66,67,70,71, 88,89,92,93,80,81,84,85, 90,91,94,95,82,83,86,87},
      {104,105,108,109,96,97,100,101, 106,107,110,111,98,99,102,103, 120,121,124,125,112,113,116,117, 122,123,126,127,114,115,118,119} }
};
/* Note: PS2 PSMT4 maps nibbles linearly in 4-bit groups inside each 32-bit word:
   use exact bit-swizzle helper below for both upload and read */

static uint16_t s_p32_page_lut[32][64];
static int s_p32_lut_ready = 0;
static void init_p32_page_lut(void) {
    if (s_p32_lut_ready) return;
    for (uint32_t y = 0; y < 32u; y++) {
        uint32_t by = (y >> 3) * 8u;
        uint32_t col = (y & 7u) >> 1;
        uint32_t cy = (y & 1u) * 8u;
        for (uint32_t x = 0; x < 64u; x++) {
            uint32_t blk = (uint32_t)blk32[by + (x >> 3)];
            uint32_t px = (uint32_t)col32[cy + (x & 7u)];
            s_p32_page_lut[y][x] = (uint16_t)(blk * 256u + col * 64u + px * 4u);
        }
    }
    s_p32_lut_ready = 1;
}
static inline uint32_t addr32(uint32_t bp, uint32_t bw, uint32_t x, uint32_t y) {
    if (!s_p32_lut_ready) init_p32_page_lut();
    uint32_t page = (y >> 5) * (bw ? bw : 1u) + (x >> 6);
    return (((bp + (page << 5)) << 8) + (uint32_t)s_p32_page_lut[y & 31u][x & 63u]) & 0x3FFFFCu;
}

#if TOA_WAVE12B_P16_LUT
static uint16_t s_p16_page_lut[64][64];
static int s_p16_lut_ready = 0;
static void init_p16_page_lut(void) {
    if (s_p16_lut_ready) return;
    for (uint32_t y = 0; y < 64u; y++) {
        uint32_t by = (y >> 3) * 4u;
        uint32_t col = (y & 7u) >> 1;
        uint32_t cy = (y & 1u) * 8u;
        for (uint32_t x = 0; x < 64u; x++) {
            uint32_t blk  = (uint32_t)blk16[by + (x >> 4)];
            uint32_t word = (uint32_t)col32[cy + (x & 7u)];
            uint32_t half = (x >> 3) & 1u;
            s_p16_page_lut[y][x] = (uint16_t)(blk * 256u + col * 64u + word * 4u + half * 2u);
        }
    }
    s_p16_lut_ready = 1;
}
#endif
static inline uint32_t addr16(uint32_t bp, uint32_t bw, uint32_t x, uint32_t y) {
    /* Exact PS2 GS PSMCT16 column layout: x=0..7 -> low u16, x=8..15 -> high u16 of col32 word */
    uint32_t page = (y >> 6) * (bw ? bw : 1u) + (x >> 6);
    uint32_t blk  = bp + (page << 5) + blk16[((y & 63u) >> 3) * 4u + ((x & 63u) >> 4)];
    uint32_t col  = (y & 7u) >> 1;
    uint32_t word = col32[(y & 1u) * 8u + (x & 7u)];
    uint32_t half = (x >> 3) & 1u;
    return (blk * 256u + col * 64u + word * 4u + half * 2u) & 0x3FFFFEu;
}

static uint16_t s_p8_page_lut[64][128];
static int s_p8_lut_ready = 0;
static void init_p8_page_lut(void) {
    if (s_p8_lut_ready) return;
    for (uint32_t y = 0; y < 64u; y++) {
        uint32_t by = (y >> 4) * 8u;
        uint32_t col = (y & 15u) >> 2;
        int cy = (int)(y & 3u);
        for (uint32_t x = 0; x < 128u; x++) {
            uint32_t blk = (uint32_t)blk8[by + (x >> 4)];
            int cx = (int)(x & 15u);
            int xx = cx ^ ((((cy >> 1) ^ ((int)col & 1)) & 1) << 2);
            int word = col32[(cy & 1) * 8 + (xx & 7)];
            int lane = ((cy >> 1) & 1) | (((cx >> 3) & 1) << 1);
            s_p8_page_lut[y][x] = (uint16_t)(blk * 256u + col * 64u + (uint32_t)word * 4u + (uint32_t)lane);
        }
    }
    s_p8_lut_ready = 1;
}
static inline uint32_t addr8(uint32_t bp, uint32_t bw, uint32_t x, uint32_t y) {
    if (!s_p8_lut_ready) init_p8_page_lut();
    uint32_t bwp = (bw < 2u) ? 1u : (bw >> 1);
    uint32_t page = (y >> 6) * bwp + (x >> 7);
    return (((bp + (page << 5)) << 8) + (uint32_t)s_p8_page_lut[y & 63u][x & 127u]) & 0x3FFFFFu;
}

static uint16_t s_p4_page_lut[128][128];
static int s_p4_lut_ready = 0;
static void init_p4_page_lut(void) {
    if (s_p4_lut_ready) return;
    for (uint32_t y = 0; y < 128u; y++) {
        uint32_t by = (y >> 4) * 4u;
        uint32_t col = (y & 15u) >> 2;
        int cy = (int)(y & 3u);
        for (uint32_t x = 0; x < 128u; x++) {
            uint32_t blk = (uint32_t)blk4[by + (x >> 5)];
            int cx = (int)(x & 31u);
            int xx = cx ^ ((((cy >> 1) ^ ((int)col & 1)) & 1) << 2);
            int word = col32[(cy & 1) * 8 + (xx & 7)];
            int nib_in_word = ((cx >> 3) << 1) | ((cy >> 1) & 1);
            uint32_t nib = (uint32_t)(word * 8 + nib_in_word);
            s_p4_page_lut[y][x] = (uint16_t)((blk * 256u + col * 64u) * 2u + nib);
        }
    }
    s_p4_lut_ready = 1;
}
static inline uint32_t addr4_nib(uint32_t bp, uint32_t bw, uint32_t x, uint32_t y) {
    if (!s_p4_lut_ready) init_p4_page_lut();
    uint32_t bwp = (bw < 2u) ? 1u : (bw >> 1);
    uint32_t page = (y >> 7) * bwp + (x >> 7);
    return ((((bp + (page << 5)) << 8) << 1) + (uint32_t)s_p4_page_lut[y & 127u][x & 127u]) & 0x7FFFFFu;
}
#if TOA_WAVE12B_SWZ_DIRECT
static uint8_t s_p8_from_p32_y[64][128];
static uint8_t s_p8_from_p32_xb[64][128];
static int s_p8_from_p32_ready = 0;
static void init_p8_from_p32_lut(void) {
    if (s_p8_from_p32_ready) return;
    if (!s_p32_lut_ready) init_p32_page_lut();
    if (!s_p8_lut_ready) init_p8_page_lut();
    uint16_t inv[2048];
    for (uint32_t uy = 0; uy < 32u; uy++)
        for (uint32_t ux = 0; ux < 64u; ux++)
            inv[s_p32_page_lut[uy][ux] >> 2] = (uint16_t)((uy << 6) | ux);
    for (uint32_t ty = 0; ty < 64u; ty++) {
        for (uint32_t tx = 0; tx < 128u; tx++) {
            uint32_t boff = (uint32_t)s_p8_page_lut[ty][tx];
            uint16_t p = inv[boff >> 2];
            s_p8_from_p32_y[ty][tx]  = (uint8_t)(p >> 6);
            s_p8_from_p32_xb[ty][tx] = (uint8_t)(((p & 63u) << 2) | (boff & 3u));
        }
    }
    s_p8_from_p32_ready = 1;
}
static uint8_t s_p4_from_p16_y[128][128];
static uint8_t s_p4_from_p16_xn[128][128];
static int s_p4_from_p16_ready = 0;
static void init_p4_from_p16_lut(void) {
    if (s_p4_from_p16_ready) return;
#if TOA_WAVE12B_P16_LUT
    if (!s_p16_lut_ready) init_p16_page_lut();
#endif
    if (!s_p4_lut_ready) init_p4_page_lut();
    uint16_t inv[4096];
    for (uint32_t uy = 0; uy < 64u; uy++) {
        for (uint32_t ux = 0; ux < 64u; ux++) {
#if TOA_WAVE12B_P16_LUT
            uint32_t hoff = (uint32_t)s_p16_page_lut[uy][ux];
#else
            uint32_t hoff = addr16(0u, 1u, ux, uy);
#endif
            inv[hoff >> 1] = (uint16_t)((uy << 6) | ux);
        }
    }
    for (uint32_t ty = 0; ty < 128u; ty++) {
        for (uint32_t tx = 0; tx < 128u; tx++) {
            uint32_t noff = (uint32_t)s_p4_page_lut[ty][tx];
            uint16_t p = inv[noff >> 2];
            s_p4_from_p16_y[ty][tx]  = (uint8_t)(p >> 6);
            s_p4_from_p16_xn[ty][tx] = (uint8_t)(((p & 63u) << 2) | (noff & 3u));
        }
    }
    s_p4_from_p16_ready = 1;
}
#endif

static uint64_t g_texa = 0x0000008000008000ULL;
static uint32_t g_zbp = 0xFFFFFFFFu;
static inline uint32_t rgba16_to_32(uint16_t p) {
    uint32_t r = ((p & 0x1F) << 3) | ((p & 0x1F) >> 2);
    uint32_t g = (((p >> 5) & 0x1F) << 3) | (((p >> 5) & 0x1F) >> 2);
    uint32_t b = (((p >> 10) & 0x1F) << 3) | (((p >> 10) & 0x1F) >> 2);
    uint32_t a;
    if (((g_texa >> 15) & 1u) && (p & 0x7FFFu) == 0u) a = 0u;
    else a = (p & 0x8000u) ? (uint32_t)((g_texa >> 32) & 0xFFu) : (uint32_t)(g_texa & 0xFFu);
    return r | (g << 8) | (b << 16) | (a << 24);
}

static inline uint32_t read_clut(uint32_t cbp, uint32_t cpsm, uint32_t idx, int is4) {
    if (is4 && idx < 16) {
        int cx = idx & 7, cy = idx >> 3;
        if (cpsm == 0x02) {
            uint16_t v; memcpy(&v, g_vram + addr16(cbp, 1, cx, cy), 2);
            return rgba16_to_32(v);
        }
        uint32_t v; memcpy(&v, g_vram + addr32(cbp, 1, cx, cy), 4);
        return v;
    }
    uint32_t i = (idx & ~0x18u) | ((idx & 8u) << 1) | ((idx & 16u) >> 1);
    int cx = i & 15, cy = i >> 4;
    if (cpsm == 0x02) {
        uint16_t v; memcpy(&v, g_vram + addr16(cbp, 1, cx, cy), 2);
        return rgba16_to_32(v);
    }
    uint32_t v; memcpy(&v, g_vram + addr32(cbp, 1, cx, cy), 4);
    return v;
}
static inline uint32_t clut_blk_span(uint32_t tpsm, uint32_t cpsm, uint32_t csa) {
#if TOA_WAVE31_EXACT_CLUT_SPAN
    if (tpsm != 0x13u && tpsm != 0x1Bu && csa == 0u) return 1u;
    return (cpsm == 0x02u) ? 3u : 6u;
#else
    (void)tpsm; (void)cpsm; (void)csa;
    return 16u;
#endif
}

static uint32_t g_dbp, g_dbw, g_dpsm, g_dsax, g_dsay, g_rrw, g_rrh, g_trx_x, g_trx_y, g_trx_active;
static uint32_t g_sbp = 0;
static uint32_t g_fbp, g_fbw, g_fpsm, g_fbmsk, g_tbp0, g_tbw, g_tpsm, g_tw, g_th, g_tcc, g_tfx, g_cbp, g_cpsm, g_csa;
static int s_snap_arm = 0, s_snap_2d = 0;
static uint32_t g_cur_prim, g_cur_rgba, g_xyoff_x, g_xyoff_y;
static int g_frame_no, g_dumped_frames;
static uint32_t g_prev_fbp = 0, g_prev_fbw = 8, g_draw_fbp = 0;

static float g_vu_const[3][4];
static uint64_t g_vu_giftag_lo, g_clamp1 = 0;
static float g_vu_verts[1024][4];
static uint32_t g_vu_vcount;

static void dump_ppm(int fno) {
    char path[256];
    snprintf(path, sizeof path, "frames/frame_%04d.ppm", fno);
    FILE *f = fopen(path, "wb");
    if (!f) return;
    fprintf(f, "P6\n512 448\n255\n");
    static uint8_t row[512 * 3];
    for (int y = 0; y < 448; y++) {
        for (int x = 0; x < 512; x++) {
            uint32_t c; memcpy(&c, g_vram + addr32(g_draw_fbp, g_prev_fbw ? g_prev_fbw : 8, x, y), 4);
            row[x * 3 + 0] = (uint8_t)(c & 0xFF);
            row[x * 3 + 1] = (uint8_t)((c >> 8) & 0xFF);
            row[x * 3 + 2] = (uint8_t)((c >> 16) & 0xFF);
        }
        fwrite(row, 1, 512 * 3, f);
    }
    fclose(f);
    g_dumped_frames++;
}

static inline uint32_t fetch_texel(int tx, int ty, int tw, int th, int wms, int wmt) {
    if (wms == 0) tx &= (tw - 1); else { if (tx < 0) tx = 0; if (tx >= tw) tx = tw - 1; }
    if (wmt == 0) ty &= (th - 1); else { if (ty < 0) ty = 0; if (ty >= th) ty = th - 1; }
    if (g_tpsm == 0x00) {
        uint32_t c; memcpy(&c, g_vram + addr32(g_tbp0, g_tbw, tx, ty), 4);
        return c;
    } else if (g_tpsm == 0x02) {
        uint16_t c; memcpy(&c, g_vram + addr16(g_tbp0, g_tbw, tx, ty), 2);
        return rgba16_to_32(c);
    } else if (g_tpsm == 0x13) {
        return read_clut(g_cbp, g_cpsm, ((uint32_t)g_vram[addr8(g_tbp0, g_tbw, tx, ty)] + g_csa * 16u) & 0xFFu, 0);
    } else if (g_tpsm == 0x14) {
        uint32_t na = addr4_nib(g_tbp0, g_tbw, tx, ty);
        uint8_t idx = (na & 1) ? (g_vram[na >> 1] >> 4) : (g_vram[na >> 1] & 0xF);
        return read_clut(g_cbp, g_cpsm, (idx + g_csa * 16u) & 0xFFu, (g_csa == 0));
    }
    return 0x80FFFFFFu;
}

static inline uint32_t sample_tex(float u, float v) {
    int tw = 1 << (g_tw ? g_tw : 8), th = 1 << (g_th ? g_th : 8);
    int wms = (int)(g_clamp1 & 3u), wmt = (int)((g_clamp1 >> 2) & 3u);
    float fx = u * tw - 0.5f, fy = v * th - 0.5f;
    int x0 = (int)floorf(fx), y0 = (int)floorf(fy);
    int wx = (int)((fx - x0) * 256.0f), wy = (int)((fy - y0) * 256.0f);
    if (wx < 0) wx = 0; else if (wx > 256) wx = 256;
    if (wy < 0) wy = 0; else if (wy > 256) wy = 256;
    uint32_t c00 = fetch_texel(x0,     y0,     tw, th, wms, wmt);
    uint32_t c10 = fetch_texel(x0 + 1, y0,     tw, th, wms, wmt);
    uint32_t c01 = fetch_texel(x0,     y0 + 1, tw, th, wms, wmt);
    uint32_t c11 = fetch_texel(x0 + 1, y0 + 1, tw, th, wms, wmt);
    int w00 = (256 - wx) * (256 - wy), w10 = wx * (256 - wy);
    int w01 = (256 - wx) * wy,         w11 = wx * wy;
    uint32_t r = (((c00 & 0xFF)*w00 + (c10 & 0xFF)*w10 + (c01 & 0xFF)*w01 + (c11 & 0xFF)*w11) >> 16) & 0xFFu;
    uint32_t g = ((((c00>>8)&0xFF)*w00 + ((c10>>8)&0xFF)*w10 + ((c01>>8)&0xFF)*w01 + ((c11>>8)&0xFF)*w11) >> 16) & 0xFFu;
    uint32_t b = ((((c00>>16)&0xFF)*w00 + ((c10>>16)&0xFF)*w10 + ((c01>>16)&0xFF)*w01 + ((c11>>16)&0xFF)*w11) >> 16) & 0xFFu;
    uint32_t a = ((((c00>>24)&0xFF)*w00 + ((c10>>24)&0xFF)*w10 + ((c01>>24)&0xFF)*w01 + ((c11>>24)&0xFF)*w11) >> 16) & 0xFFu;
    return r | (g << 8) | (b << 16) | (a << 24);
}

static int g_f720_log = 0;

#ifndef HLE_HOST
static uint32_t g_vram_gen = 1;
static uint32_t g_page_gen[512];
#define BLK_HASH_SZ 2048
static uint32_t g_blk_gen[16384];
static uint32_t g_page_max_gen[512];
static uint32_t g_vram_write_seq = 1;
static uint32_t g_blk_tdbp[BLK_HASH_SZ];
static uint64_t g_blk_thash[BLK_HASH_SZ];
static uint32_t g_blk_tgen[BLK_HASH_SZ];
static uint32_t g_blk_tvalid_seq[BLK_HASH_SZ];
static uint16_t g_blk_tnb[BLK_HASH_SZ];
static uint32_t g_blk_cdbp[BLK_HASH_SZ];
static uint64_t g_blk_chash[BLK_HASH_SZ];
static uint32_t g_blk_cgen[BLK_HASH_SZ];
static uint32_t g_blk_cvalid_seq[BLK_HASH_SZ];
static uint16_t g_blk_cnb[BLK_HASH_SZ];
/* Pass 4B: dedicated upload-source hash tables (never overwritten by vram_hash_tex/clut) */
static uint32_t g_blk_tsdbp[BLK_HASH_SZ];
static uint64_t g_blk_tshash[BLK_HASH_SZ];
static uint32_t g_blk_tsgen[BLK_HASH_SZ];
static uint32_t g_blk_tsvalid_seq[BLK_HASH_SZ];
static uint16_t g_blk_tsnb[BLK_HASH_SZ];
static uint32_t g_blk_csdbp[BLK_HASH_SZ];
static uint64_t g_blk_cshash[BLK_HASH_SZ];
static uint32_t g_blk_csgen[BLK_HASH_SZ];
static uint32_t g_blk_csvalid_seq[BLK_HASH_SZ];
static uint16_t g_blk_csnb[BLK_HASH_SZ];
/* Pass 26: page-level max-gen summary makes blk_range_valid() 32x faster */
static inline void blk_touch_range(uint32_t bp, uint32_t nb, uint32_t g) {
    g_vram_write_seq++;
    for (uint32_t k = 0; k < nb; k++) {
        uint32_t b = (bp + k) & 0x3FFFu;
        g_blk_gen[b] = g;
        uint32_t p = b >> 5;
        if (g > g_page_max_gen[p]) g_page_max_gen[p] = g;
    }
}
static inline int blk_range_valid(uint32_t bp, uint32_t nb, uint32_t g) {
    if (!g || !nb) return 0;
    uint32_t k = 0;
    while (k < nb) {
        uint32_t b = (bp + k) & 0x3FFFu;
        uint32_t p = b >> 5;
        uint32_t rem = 32u - (b & 31u);
        uint32_t step = (nb - k < rem) ? (nb - k) : rem;
        if (g_page_max_gen[p] > g) {
            for (uint32_t j = 0; j < step; j++) {
                if (g_blk_gen[(b + j) & 0x3FFFu] > g) return 0;
            }
        }
        k += step;
    }
    return 1;
}
static inline uint64_t blk_get_thash(uint32_t bp) {
    uint32_t idx = (bp * 2654435761u) >> 21;
    for (uint32_t k = 0; k < 4; k++) {
        uint32_t s = (idx + k) & (BLK_HASH_SZ - 1u);
        if (g_blk_tdbp[s] == (bp | 0x80000000u)) {
            if (!g_blk_thash[s]) return 0ULL;
            if (g_blk_tvalid_seq[s] == g_vram_write_seq) return g_blk_thash[s];
            if (blk_range_valid(bp, g_blk_tnb[s], g_blk_tgen[s])) {
                g_blk_tvalid_seq[s] = g_vram_write_seq;
                return g_blk_thash[s];
            }
            return 0ULL;
        }
    }
    return 0ULL;
}
static inline void blk_set_thash(uint32_t bp, uint64_t h, uint32_t nb, uint32_t g) {
    uint32_t key = bp | 0x80000000u;
    uint32_t idx = (bp * 2654435761u) >> 21;
    uint32_t dst = idx;
    for (uint32_t k = 0; k < 4; k++) {
        uint32_t s = (idx + k) & (BLK_HASH_SZ - 1u);
        if (g_blk_tdbp[s] == key || g_blk_tdbp[s] == 0u) { dst = s; break; }
    }
    g_blk_tdbp[dst] = key; g_blk_thash[dst] = h; g_blk_tgen[dst] = g; g_blk_tnb[dst] = (uint16_t)(nb > 16384u ? 16384u : nb);
    g_blk_tvalid_seq[dst] = h ? g_vram_write_seq : 0u;
}
static inline uint64_t blk_get_chash(uint32_t bp) {
    uint32_t idx = (bp * 2654435761u) >> 21;
    for (uint32_t k = 0; k < 4; k++) {
        uint32_t s = (idx + k) & (BLK_HASH_SZ - 1u);
        if (g_blk_cdbp[s] == (bp | 0x80000000u)) {
            if (!g_blk_chash[s]) return 0ULL;
            if (g_blk_cvalid_seq[s] == g_vram_write_seq) return g_blk_chash[s];
            if (blk_range_valid(bp, g_blk_cnb[s], g_blk_cgen[s])) {
                g_blk_cvalid_seq[s] = g_vram_write_seq;
                return g_blk_chash[s];
            }
            return 0ULL;
        }
    }
    return 0ULL;
}
static inline void blk_set_chash(uint32_t bp, uint64_t h, uint32_t nb, uint32_t g) {
    uint32_t key = bp | 0x80000000u;
    uint32_t idx = (bp * 2654435761u) >> 21;
    uint32_t dst = idx;
    for (uint32_t k = 0; k < 4; k++) {
        uint32_t s = (idx + k) & (BLK_HASH_SZ - 1u);
        if (g_blk_cdbp[s] == key || g_blk_cdbp[s] == 0u) { dst = s; break; }
    }
    g_blk_cdbp[dst] = key; g_blk_chash[dst] = h; g_blk_cgen[dst] = g; g_blk_cnb[dst] = (uint16_t)(nb > 16384u ? 16384u : nb);
    g_blk_cvalid_seq[dst] = h ? g_vram_write_seq : 0u;
}
static inline uint64_t blk_get_tsrc_hash(uint32_t bp) {
    uint32_t idx = (bp * 2654435761u) >> 21;
    for (uint32_t k = 0; k < 4; k++) {
        uint32_t s = (idx + k) & (BLK_HASH_SZ - 1u);
        if (g_blk_tsdbp[s] == (bp | 0x80000000u)) {
            if (!g_blk_tshash[s]) return 0ULL;
            if (g_blk_tsvalid_seq[s] == g_vram_write_seq) return g_blk_tshash[s];
            if (blk_range_valid(bp, g_blk_tsnb[s], g_blk_tsgen[s])) {
                g_blk_tsvalid_seq[s] = g_vram_write_seq;
                return g_blk_tshash[s];
            }
            return 0ULL;
        }
    }
    return 0ULL;
}
static inline void blk_set_tsrc_hash(uint32_t bp, uint64_t h, uint32_t nb, uint32_t g) {
    uint32_t key = bp | 0x80000000u;
    uint32_t idx = (bp * 2654435761u) >> 21;
    uint32_t dst = idx;
    for (uint32_t k = 0; k < 4; k++) {
        uint32_t s = (idx + k) & (BLK_HASH_SZ - 1u);
        if (g_blk_tsdbp[s] == key || g_blk_tsdbp[s] == 0u) { dst = s; break; }
    }
    g_blk_tsdbp[dst] = key; g_blk_tshash[dst] = h; g_blk_tsgen[dst] = g; g_blk_tsnb[dst] = (uint16_t)(nb > 16384u ? 16384u : nb);
    g_blk_tsvalid_seq[dst] = h ? g_vram_write_seq : 0u;
}
static inline uint64_t blk_get_csrc_hash(uint32_t bp) {
    uint32_t idx = (bp * 2654435761u) >> 21;
    for (uint32_t k = 0; k < 4; k++) {
        uint32_t s = (idx + k) & (BLK_HASH_SZ - 1u);
        if (g_blk_csdbp[s] == (bp | 0x80000000u)) {
            if (!g_blk_cshash[s]) return 0ULL;
            if (g_blk_csvalid_seq[s] == g_vram_write_seq) return g_blk_cshash[s];
            if (blk_range_valid(bp, g_blk_csnb[s], g_blk_csgen[s])) {
                g_blk_csvalid_seq[s] = g_vram_write_seq;
                return g_blk_cshash[s];
            }
            return 0ULL;
        }
    }
    return 0ULL;
}
static inline void blk_set_csrc_hash(uint32_t bp, uint64_t h, uint32_t nb, uint32_t g) {
    uint32_t key = bp | 0x80000000u;
    uint32_t idx = (bp * 2654435761u) >> 21;
    uint32_t dst = idx;
    for (uint32_t k = 0; k < 4; k++) {
        uint32_t s = (idx + k) & (BLK_HASH_SZ - 1u);
        if (g_blk_csdbp[s] == key || g_blk_csdbp[s] == 0u) { dst = s; break; }
    }
    g_blk_csdbp[dst] = key; g_blk_cshash[dst] = h; g_blk_csgen[dst] = g; g_blk_csnb[dst] = (uint16_t)(nb > 16384u ? 16384u : nb);
    g_blk_csvalid_seq[dst] = h ? g_vram_write_seq : 0u;
}
#define MAX_OFF_FBP 32
static uint32_t s_off_fbp[MAX_OFF_FBP];
static uint32_t s_off_fbp_n = 0;
static inline void mark_offscreen_fbp(uint32_t fbp) {
    for (uint32_t i = 0; i < s_off_fbp_n; i++) if (s_off_fbp[i] == fbp) return;
    if (s_off_fbp_n < MAX_OFF_FBP) s_off_fbp[s_off_fbp_n++] = fbp;
}
static inline void clear_offscreen_fbp_range(uint32_t dbp, uint32_t nb) {
    uint32_t i = 0;
    while (i < s_off_fbp_n) {
        uint32_t dist = (s_off_fbp[i] - dbp) & 0x3FFFu;
        if (dist < nb) { s_off_fbp[i] = s_off_fbp[--s_off_fbp_n]; }
        else { i++; }
    }
}
static inline int is_offscreen_tbp(uint32_t tbp) {
    if (g_zbp != 0xFFFFFFFFu && tbp == g_zbp) return 1;
    for (uint32_t i = 0; i < s_off_fbp_n; i++) if (s_off_fbp[i] == tbp) return 1;
    return 0;
}
static uint32_t s_host_ct32_bmp[16];
static inline void mark_host_ct32(uint32_t bp, int is_ct32) {
    uint32_t pg = (bp >> 5) & 511u;
    if (is_ct32) s_host_ct32_bmp[pg >> 5] |= (1u << (pg & 31u));
    else         s_host_ct32_bmp[pg >> 5] &= ~(1u << (pg & 31u));
}
static inline void mark_host_ct32_range(uint32_t bp, uint32_t bw, uint32_t w, uint32_t h, int is_ct32) {
    uint32_t bwp = bw ? bw : 1u;
    uint32_t px = (w + 63u) >> 6; if (!px) px = 1u;
    uint32_t py = (h + 31u) >> 5; if (!py) py = 1u;
    uint32_t np = py * bwp;
    if (px > bwp) np = py * px;
    if (np > 64u) np = 64u;
    uint32_t p0 = (bp >> 5) & 511u;
    for (uint32_t i = 0; i < np; i++) {
        uint32_t pg = (p0 + i) & 511u;
        if (is_ct32) s_host_ct32_bmp[pg >> 5] |= (1u << (pg & 31u));
        else         s_host_ct32_bmp[pg >> 5] &= ~(1u << (pg & 31u));
    }
}
static inline int is_host_ct32_page(uint32_t bp) {
    uint32_t pg = (bp >> 5) & 511u;
    return (int)((s_host_ct32_bmp[pg >> 5] >> (pg & 31u)) & 1u);
}
static uint32_t s_skip_offtex = 0;
#define SEEN_HASH_SZ 1024
static uint64_t s_seen_thash[SEEN_HASH_SZ];
static inline int seen_thash_has(uint64_t h) {
    uint32_t idx = (uint32_t)(h ^ (h >> 32)) & (SEEN_HASH_SZ - 1u);
    for (uint32_t k = 0; k < 8; k++) {
        uint64_t v = s_seen_thash[(idx + k) & (SEEN_HASH_SZ - 1u)];
        if (v == h) return 1;
        if (v == 0) return 0;
    }
    return 0;
}
static inline void seen_thash_add(uint64_t h) {
    if (!h) return;
    uint32_t idx = (uint32_t)(h ^ (h >> 32)) & (SEEN_HASH_SZ - 1u);
    for (uint32_t k = 0; k < 8; k++) {
        uint32_t slot = (idx + k) & (SEEN_HASH_SZ - 1u);
        if (s_seen_thash[slot] == h || s_seen_thash[slot] == 0) { s_seen_thash[slot] = h; return; }
    }
    s_seen_thash[idx] = h;
}
typedef struct {
    uint32_t tbp0, tbw, tpsm, tw, th, cbp, cpsm, csa, tgen, cgen, age;
    uint64_t thash, chash, rgn_key;
    int tex, fmt, w, h;
    uint8_t has_trans, min_a, max_a;
    uint8_t used_bits[32];
    uint32_t frame, created_frame;
    uint8_t created_mode, clut_swaps;
} VitaTexEnt;
#ifndef TOA_WAVE11_TEX_CACHE
#define TOA_WAVE11_TEX_CACHE 1
#endif
#ifndef TOA_WAVE11_DIRECT_TEX
#define TOA_WAVE11_DIRECT_TEX 1
#endif
#ifndef TOA_WAVE23_FULL_TEX_HASH
#define TOA_WAVE23_FULL_TEX_HASH 0 /* Reverted: cleared of Nebilim blink (same gpx 2c62aaf7/648b9050) and caused 11.2 FPS combat stalls */
#endif
#if TOA_WAVE11_TEX_CACHE
#define VITA_TEX_SETS 512
#else
#define VITA_TEX_SETS 256
#endif
#if TOA_WAVE23_TEX_8WAY
#define VITA_TEX_WAYS 8
#else
#define VITA_TEX_WAYS 4
#endif
#define VITA_TEX_MAX  (VITA_TEX_SETS * VITA_TEX_WAYS)
static VitaTexEnt s_vtex[VITA_TEX_MAX];
static uint32_t s_vtex_age = 1;
#if TOA_WAVE17_SRC_TEX_CACHE
typedef struct {
    const uint8_t *src_ptr;
    uint32_t src_bytes, tpsm, tbw, tw, th, direct_mode;
    uint32_t cbp, cpsm, csa, cgen, age, frame;
    uint64_t thash, chash;
    int tex, fmt, w, h;
    uint8_t has_trans, min_a, max_a;
    uint8_t used_bits[32];
} DirectSrcTexEnt;
#define DSRC_TEX_SETS 256u
#if TOA_WAVE23_DSRC_8WAY
#define DSRC_TEX_WAYS 8u
#else
#define DSRC_TEX_WAYS 4u
#endif
#define DSRC_TEX_MAX  (DSRC_TEX_SETS * DSRC_TEX_WAYS)
static DirectSrcTexEnt s_dsrc_tex[DSRC_TEX_MAX];
static uint32_t s_dsrc_hits = 0, s_dsrc_cs = 0, s_dsrc_miss = 0, s_dsrc_hist_hits = 0;
#endif
static uint32_t s_tex_tmp[512 * 512];
static uint8_t  s_tex_p8[512 * 512];
static uint32_t s_tex_hits, s_tex_miss, s_tex_miss_m0, s_tex_clut_swap, s_tex_fail, s_draws_2d, s_draws_3d, s_skip_fbp;
static uint32_t s_tm_p8, s_tm_p4, s_tm_p32, s_tm_oth, s_tm_rgn, s_tm_evsf, s_tm_recreate, s_tm_direct;
static uint32_t s_uv2_skip, s_uv16_cnt, g_seen_clamp;
static int g_has_uv = 0;
static uint64_t s_us_3d, s_us_tex, s_us_up, s_us_pres, s_last_pres_us;
static volatile uint64_t s_us_c1wait, s_us_c0stall, s_us_dma, s_dma_bytes, s_dma_zc_bytes, s_dma_us_walk, s_dma_us_copy, s_dma_m0_bytes;
static uint64_t s_dma_id_b[8] = {0}, s_ret_zc_b = 0, s_ret_cp_b = 0;
static uint32_t s_ret_min = 0xFFFFFFFFu, s_ret_max = 0u, s_last_tadr = 0u;
extern volatile uint64_t g_c0_us_intr;
extern uint64_t hle_stat_switches, hle_stat_syscalls, hle_stat_intr;
static uint64_t s_prev_sw = 0, s_prev_sysc = 0, s_prev_ic = 0;
static volatile uint32_t s_dma_calls, s_dma_ovf;

static inline uint32_t vita_pack_rgba(const float c[4]) {
    int r = (int)(c[0] * 2.0f), g = (int)(c[1] * 2.0f), b = (int)(c[2] * 2.0f), a = (int)(c[3] * 2.0f);
    if (r < 0) r = 0; else if (r > 255) r = 255;
    if (g < 0) g = 0; else if (g > 255) g = 255;
    if (b < 0) b = 0; else if (b > 255) b = 255;
    if (a < 0) a = 0; else if (a > 255) a = 255;
    return (uint32_t)r | ((uint32_t)g << 8) | ((uint32_t)b << 16) | ((uint32_t)a << 24);
}

static uint8_t s_last_tex_trans = 1, s_last_min_a = 255, s_last_max_a = 255, s_last_tex_src = 0;
static uint32_t s_last_born_f = 0; static uint8_t s_last_born_m = 0, s_last_born_cs = 0;
static uint64_t s_last_thash = 0, s_last_chash = 0;
static float s_last_uv_su = 1.0f, s_last_uv_sv = 1.0f;
static int s_defer_tex[512];
static int s_defer_tex_n = 0;
static int s_m0_logged = 0;
#ifndef TOA_PSMT8_CSA_OFFSET
#define TOA_PSMT8_CSA_OFFSET 1
#endif
static int vita_build_pal(uint32_t pal[256], const uint8_t used_bits[32], uint8_t *out_min_a, uint8_t *out_max_a) {
    int has_t = 0;
    uint32_t mina = 255u, maxa = 0u;
    if (g_tpsm == 0x13 || g_tpsm == 0x1B) {
        for (uint32_t i = 0; i < 256; i++) {
#if TOA_PSMT8_CSA_OFFSET
            uint32_t c = read_clut(g_cbp, g_cpsm, (i + g_csa * 16u) & 0xFFu, 0);
#else
            uint32_t c = read_clut(g_cbp, g_cpsm, i, 0);
#endif
            uint32_t a = (c >> 24) & 0xFFu;
            a = (a >= 0x80u) ? 255u : (a << 1);
            if (!used_bits || (used_bits[i >> 3] & (1u << (i & 7u)))) {
                if (a < 240u) has_t = 1;
                if (a < mina) mina = a;
                if (a > maxa) maxa = a;
            }
            pal[i] = (c & 0x00FFFFFFu) | (a << 24);
        }
    } else {
        for (uint32_t i = 0; i < 16; i++) {
            uint32_t c = read_clut(g_cbp, g_cpsm, (i + g_csa * 16u) & 0xFFu, (g_csa == 0));
            uint32_t a = (c >> 24) & 0xFFu;
            a = (a >= 0x80u) ? 255u : (a << 1);
            if (!used_bits || (used_bits[i >> 3] & (1u << (i & 7u)))) {
                if (a < 240u) has_t = 1;
                if (a < mina) mina = a;
                if (a > maxa) maxa = a;
            }
            pal[i] = (c & 0x00FFFFFFu) | (a << 24);
        }
    }
    if (out_min_a) *out_min_a = (uint8_t)mina;
    if (out_max_a) *out_max_a = (uint8_t)maxa;
    return has_t;
}

static void j3d_flush(void);
static inline void b3d_flush(void);
static inline void ink_flush(void);
static uint64_t vram_hash_tex(uint32_t tbp, uint32_t tbw, uint32_t tpsm, int full_w, int full_h, uint32_t *out_nb) {
    uint32_t px_cnt, py_cnt, bwp;
    if (tpsm == 0x13) {
        bwp = (tbw < 2u) ? 1u : (tbw >> 1);
        px_cnt = ((uint32_t)full_w + 127u) >> 7;
        py_cnt = ((uint32_t)full_h + 63u) >> 6;
    } else if (tpsm == 0x14) {
        bwp = (tbw < 2u) ? 1u : (tbw >> 1);
        px_cnt = ((uint32_t)full_w + 127u) >> 7;
        py_cnt = ((uint32_t)full_h + 127u) >> 7;
    } else if (tpsm == 0x00 || tpsm == 0x1B || tpsm == 0x24 || tpsm == 0x2C) {
        bwp = tbw ? tbw : 1u;
        px_cnt = ((uint32_t)full_w + 63u) >> 6;
        py_cnt = ((uint32_t)full_h + 31u) >> 5;
    } else {
        *out_nb = 0;
        return 0ULL;
    }
    if (!px_cnt) px_cnt = 1u;
    if (!py_cnt) py_cnt = 1u;
    uint32_t nb_blk = ((py_cnt - 1u) * bwp + px_cnt) << 5;
    /* Pass 4B: exact contiguous sub-page block count avoids hashing/watching CLUTs packed in upper page blocks */
    if (px_cnt == 1u && py_cnt == 1u) {
        if (tpsm == 0x13u) {
            if (full_w <= 32 && full_h <= 16) nb_blk = 2u;
            else if (full_w <= 32 && full_h <= 32) nb_blk = 4u;
            else if (full_w <= 64 && full_h <= 32) nb_blk = 8u;
            else if (full_w <= 64 && full_h <= 64) nb_blk = 16u;
        } else if (tpsm == 0x14u) {
#if TOA_WAVE22_P4_SPAN_FIX
            if (full_w <= 32 && full_h <= 16) nb_blk = 1u;
            else if (full_w <= 32 && full_h <= 32) nb_blk = 3u;
            else if (full_w <= 64 && full_h <= 32) nb_blk = 4u;
            else if (full_w <= 64 && full_h <= 64) nb_blk = 12u;
            else if (full_w <= 128 && full_h <= 64) nb_blk = 16u;
#else
            if (full_w <= 32 && full_h <= 32) nb_blk = 2u;
            else if (full_w <= 64 && full_h <= 32) nb_blk = 4u;
            else if (full_w <= 64 && full_h <= 64) nb_blk = 8u;
            else if (full_w <= 128 && full_h <= 64) nb_blk = 16u;
#endif
        } else if (tpsm == 0x00u || tpsm == 0x1Bu || tpsm == 0x24u || tpsm == 0x2Cu) {
            if (full_w <= 16 && full_h <= 16) nb_blk = 4u;
            else if (full_w <= 32 && full_h <= 16) nb_blk = 8u;
            else if (full_w <= 32 && full_h <= 32) nb_blk = 16u;
        }
    }
    if (nb_blk > 4096u) { *out_nb = 0; return 0ULL; }
    uint32_t total_pages = px_cnt * py_cnt;
#if TOA_WAVE23_FULL_TEX_HASH
    uint32_t step = 8u;
#else
    uint32_t step = (total_pages >= 4u) ? 128u : 64u;
#endif
    uint64_t h = 0xCBF29CE484222325ULL ^ ((uint64_t)tpsm << 56) ^ ((uint64_t)full_w << 32) ^ (uint64_t)full_h ^ ((uint64_t)tbw << 16);
    if (total_pages == 1u && nb_blk < 32u) {
        uint32_t pbase = (tbp << 8) & 0x3FFFFFu;
        uint32_t nbytes = nb_blk << 8;
        if (pbase + nbytes <= 0x400000u) {
            const uint8_t *pg = g_vram + pbase;
            for (uint32_t off = 0; off < nbytes; off += step) {
                uint64_t v; memcpy(&v, pg + off, 8);
                h ^= v; h *= 0x9E3779B97F4A7C15ULL;
            }
        }
    } else {
        for (uint32_t py = 0; py < py_cnt; py++) {
            uint32_t row_blk = py * bwp;
            for (uint32_t px = 0; px < px_cnt; px++) {
                uint32_t pbase = ((tbp + ((row_blk + px) << 5)) << 8) & 0x3FFFFFu;
                if (pbase + 8192u <= 0x400000u) {
                    const uint8_t *pg = g_vram + pbase;
                    for (uint32_t off = 0; off < 8192u; off += step) {
                        uint64_t v; memcpy(&v, pg + off, 8);
                        h ^= v; h *= 0x9E3779B97F4A7C15ULL;
                    }
                }
            }
        }
    }
    *out_nb = nb_blk;
    return (h ^ (h >> 33)) | 1ULL;
}

static uint64_t vram_hash_clut(uint32_t cbp, uint32_t tpsm, uint32_t *out_nb) {
    uint32_t nb_blk = (tpsm == 0x13 || tpsm == 0x1B) ? 4u : 1u;
    uint32_t nbytes = nb_blk << 8;
    uint32_t base = (cbp << 8) & 0x3FFFFFu;
    if (base + nbytes > 0x400000u) { *out_nb = 0; return 0ULL; }
    const uint8_t *p = g_vram + base;
    uint64_t h = 0xCBF29CE484222325ULL ^ nbytes;
    for (uint32_t off = 0; off < nbytes; off += 8u) {
        uint64_t v; memcpy(&v, p + off, 8);
        h ^= v; h *= 0x9E3779B97F4A7C15ULL;
    }
    *out_nb = nb_blk;
    return (h ^ (h >> 33)) | 1ULL;
}

#ifdef TOA_PERF_DETAIL
#define PROF_T0(v) uint64_t v = sceKernelGetProcessTimeWide()
#define PROF_ADD(acc, v) ((acc) += sceKernelGetProcessTimeWide() - (v))
#else
#define PROF_T0(v) ((void)0)
#define PROF_ADD(acc, v) ((void)0)
#endif
static uint64_t s_p1_up = 0, s_p1_cull = 0, s_p1_tex = 0, s_p1_enq = 0, s_p1_emit = 0, s_p1_c2w = 0, s_p1_vif = 0;
static uint64_t s_p2_stat = 0, s_p2_skin = 0, s_p1_steal = 0;
static uint64_t s_p1_gif = 0, s_p1_vum = 0, s_p1_tail = 0, s_p1_mpg47 = 0, s_p1_p3 = 0, s_p1_c1b = 0, s_p1_c2s = 0;
static uint32_t s_p1_nseg = 0, s_p1_zcm = 0, s_p1_zcr = 0, s_p1_zcc = 0, s_p1_zcl = 0, s_p1_tvh = 0, s_p1_tvc = 0, s_p1_steal_n = 0;
#define P1_ON() ((g_frame_no % 30) == 15)
#define P1_T0(v) uint64_t v = P1_ON() ? sceKernelGetProcessTimeWide() : 0ULL
#define P1_ADD(acc, v) do { if (v) (acc) += sceKernelGetProcessTimeWide() - (v); } while (0)
static void flush_pending_uploads(void);
static void flush_pending_uploads_range(uint32_t lo, uint32_t hi);
static uint64_t pend_lookup_hash(uint32_t bp, uint32_t is_clut);
static const uint8_t *pend_lookup_direct(uint32_t bp, uint32_t bw, uint32_t psm, uint32_t w, uint32_t h, uint32_t span, uint32_t min_bytes, int *out_mode, const uint8_t **out_zc_ptr, uint32_t *out_nbytes, uint64_t *out_hash, int *out_hist_only);
static uint32_t pend_get_cnt(void);
static void pend_debug_match(uint32_t bp, uint32_t span, uint32_t *odpsm, uint32_t *odbw, uint32_t *orrw, uint32_t *orrh);
static inline uint32_t tex_blk_span(uint32_t tbw, uint32_t tpsm, int full_w, int full_h) {
    if (tpsm == 0x13u) {
        if (full_w <= 32 && full_h <= 16) return 2u;
        if (full_w <= 32 && full_h <= 32) return 4u;
        if (full_w <= 64 && full_h <= 32) return 8u;
        if (full_w <= 64 && full_h <= 64) return 16u;
    } else if (tpsm == 0x14u) {
#if TOA_WAVE22_P4_SPAN_FIX
        if (full_w <= 32 && full_h <= 16) return 1u;
        if (full_w <= 32 && full_h <= 32) return 3u;
        if (full_w <= 64 && full_h <= 32) return 4u;
        if (full_w <= 64 && full_h <= 64) return 12u;
        if (full_w <= 128 && full_h <= 64) return 16u;
#else
        if (full_w <= 32 && full_h <= 32) return 2u;
        if (full_w <= 64 && full_h <= 32) return 4u;
        if (full_w <= 64 && full_h <= 64) return 8u;
        if (full_w <= 128 && full_h <= 64) return 16u;
#endif
    } else if (tpsm == 0x00u || tpsm == 0x1Bu || tpsm == 0x24u || tpsm == 0x2Cu) {
        if (full_w <= 16 && full_h <= 16) return 4u;
        if (full_w <= 32 && full_h <= 16) return 8u;
        if (full_w <= 32 && full_h <= 32) return 16u;
    }
    uint32_t pw = (tpsm == 0x13u || tpsm == 0x14u) ? 128u : 64u;
    uint32_t ph = (tpsm == 0x00u) ? 32u : (tpsm == 0x14u) ? 128u : 64u;
    uint32_t bwp = (tpsm == 0x13u || tpsm == 0x14u) ? ((tbw < 2u) ? 1u : (tbw >> 1)) : (tbw ? tbw : 1u);
    uint32_t px_p = ((uint32_t)full_w + pw - 1u) / pw;
    uint32_t py_p = ((uint32_t)full_h + ph - 1u) / ph;
    uint32_t span_p = (py_p > 0u ? (py_p - 1u) * bwp : 0u) + px_p;
    uint32_t nb = span_p * 32u;
    return (nb < 32u) ? 32u : nb;
}
static uint32_t s_vt_gen = 0xFFFFFFFFu, s_vt_tbp0, s_vt_tbw, s_vt_tpsm, s_vt_tw, s_vt_th;
static uint32_t s_vt_cbp, s_vt_cpsm, s_vt_csa;
static uint64_t s_vt_clamp1;
static int      s_vt_tex = 0;
static uint32_t *s_vt_frame_ptr = NULL;
static float    s_vt_su = 1.0f, s_vt_sv = 1.0f;
static uint8_t  s_vt_trans = 0, s_vt_mina = 0, s_vt_maxa = 0;
static inline void vtex_cache_store(int tex, uint8_t tr, uint8_t mina, uint8_t maxa, uint32_t *frame_ptr) {
    s_vt_gen = g_vram_gen; s_vt_tbp0 = g_tbp0; s_vt_tbw = g_tbw; s_vt_tpsm = g_tpsm;
    s_vt_tw = g_tw; s_vt_th = g_th; s_vt_cbp = g_cbp; s_vt_cpsm = g_cpsm; s_vt_csa = g_csa;
    s_vt_clamp1 = g_clamp1; s_vt_tex = tex; s_vt_frame_ptr = frame_ptr; s_vt_su = s_last_uv_su; s_vt_sv = s_last_uv_sv;
    s_vt_trans = tr; s_vt_mina = mina; s_vt_maxa = maxa;
}
/* Hash-based HD Texture Pack Loader (ux0:data/toa/textures/<16-hex-thash>.tga).
   Zero I/O and single-branch skip when folder is absent or empty. */
#define HD_TEX_SLOTS 1024u
static uint64_t  s_hd_hashes[HD_TEX_SLOTS];
static int       s_hd_inited = 0, s_hd_cnt = 0;
static uint32_t *s_hd_buf = NULL;
static uint8_t   s_hd_row[1024 * 4];
static void hd_tex_init(void) {
    s_hd_inited = 1;
    SceUID dfd = sceIoDopen("ux0:data/toa/textures");
    if (dfd < 0) return;
    SceIoDirent dir;
    memset(&dir, 0, sizeof(dir));
    while (sceIoDread(dfd, &dir) > 0) {
        const char *nm = dir.d_name;
        size_t len = strlen(nm);
        if (len == 20u && nm[16] == '.' &&
            (nm[17] == 't' || nm[17] == 'T') &&
            (nm[18] == 'g' || nm[18] == 'G') &&
            (nm[19] == 'a' || nm[19] == 'A')) {
            uint64_t hv = 0ULL;
            int ok = 1;
            for (int k = 0; k < 16; k++) {
                char c = nm[k];
                uint64_t d;
                if (c >= '0' && c <= '9') d = (uint64_t)(c - '0');
                else if (c >= 'a' && c <= 'f') d = (uint64_t)(c - 'a' + 10);
                else if (c >= 'A' && c <= 'F') d = (uint64_t)(c - 'A' + 10);
                else { ok = 0; break; }
                hv = (hv << 4) | d;
            }
            if (ok && hv != 0ULL && s_hd_cnt < 768) {
                uint32_t idx = (uint32_t)(hv ^ (hv >> 32)) & (HD_TEX_SLOTS - 1u);
                while (s_hd_hashes[idx] != 0ULL && s_hd_hashes[idx] != hv)
                    idx = (idx + 1u) & (HD_TEX_SLOTS - 1u);
                if (s_hd_hashes[idx] == 0ULL) {
                    s_hd_hashes[idx] = hv;
                    s_hd_cnt++;
                }
            }
        }
        memset(&dir, 0, sizeof(dir));
    }
    sceIoDclose(dfd);
    if (s_hd_cnt > 0) LOG("HD_TEX: indexed %d overrides in ux0:data/toa/textures\n", s_hd_cnt);
}
static inline int hd_tex_has(uint64_t thash) {
    if (__builtin_expect(!s_hd_inited, 0)) hd_tex_init();
    if (__builtin_expect(s_hd_cnt == 0 || !thash, 1)) return 0;
    uint32_t idx = (uint32_t)(thash ^ (thash >> 32)) & (HD_TEX_SLOTS - 1u);
    while (s_hd_hashes[idx] != 0ULL) {
        if (s_hd_hashes[idx] == thash) return 1;
        idx = (idx + 1u) & (HD_TEX_SLOTS - 1u);
    }
    return 0;
}
static int hd_tex_load(uint64_t thash, int *out_w, int *out_h, uint8_t *out_mina, uint8_t *out_maxa) {
    char path[96];
    snprintf(path, sizeof(path), "ux0:data/toa/textures/%016llx.tga", (unsigned long long)thash);
    SceUID fd = sceIoOpen(path, SCE_O_RDONLY, 0);
    if (fd < 0) return 0;
    uint8_t hdr[18];
    if (sceIoRead(fd, hdr, 18) != 18) { sceIoClose(fd); return 0; }
    uint8_t id_len = hdr[0], img_type = hdr[2], bpp = hdr[16], desc = hdr[17];
    int w = (int)hdr[12] | ((int)hdr[13] << 8);
    int h = (int)hdr[14] | ((int)hdr[15] << 8);
    if (img_type != 2u || (bpp != 24u && bpp != 32u) || w < 1 || h < 1 || w > 1024 || h > 1024) {
        sceIoClose(fd); return 0;
    }
    if (id_len > 0u) {
        uint8_t skip[256];
        if (sceIoRead(fd, skip, id_len) != id_len) { sceIoClose(fd); return 0; }
    }
    if (!s_hd_buf) {
        s_hd_buf = (uint32_t *)malloc(1024u * 1024u * sizeof(uint32_t));
        if (!s_hd_buf) { sceIoClose(fd); return 0; }
    }
    int top_down = (desc & 0x20u) != 0u;
    int bpp_bytes = (bpp == 32u) ? 4 : 3;
    int row_bytes = w * bpp_bytes;
    uint32_t mina = 255u, maxa = 0u;
    for (int y = 0; y < h; y++) {
        if (sceIoRead(fd, s_hd_row, row_bytes) != row_bytes) { sceIoClose(fd); return 0; }
        uint32_t *dst = s_hd_buf + (uint32_t)(top_down ? y : (h - 1 - y)) * (uint32_t)w;
        const uint8_t *src = s_hd_row;
        if (bpp_bytes == 4) {
            for (int x = 0; x < w; x++, src += 4) {
                uint32_t a = src[3];
                if (a < mina) mina = a;
                if (a > maxa) maxa = a;
                dst[x] = (uint32_t)src[2] | ((uint32_t)src[1] << 8) | ((uint32_t)src[0] << 16) | (a << 24);
            }
        } else {
            mina = maxa = 255u;
            for (int x = 0; x < w; x++, src += 3)
                dst[x] = (uint32_t)src[2] | ((uint32_t)src[1] << 8) | ((uint32_t)src[0] << 16) | 0xFF000000u;
        }
    }
    sceIoClose(fd);
    *out_w = w; *out_h = h; *out_mina = (uint8_t)mina; *out_maxa = (uint8_t)maxa;
    return 1;
}
static int vita_get_tex(void) {
    PROF_T0(t0);
    if (s_vt_tex > 0 && s_vt_gen == g_vram_gen && s_vt_tbp0 == g_tbp0 && s_vt_tbw == g_tbw &&
        s_vt_tpsm == g_tpsm && s_vt_tw == g_tw && s_vt_th == g_th && s_vt_clamp1 == g_clamp1 &&
        s_vt_cbp == g_cbp && s_vt_cpsm == g_cpsm && s_vt_csa == g_csa) {
#if TOA_WAVE18_DSRC_SAFE
        if (s_vt_frame_ptr) *s_vt_frame_ptr = (uint32_t)g_frame_no;
#endif
        s_last_uv_su = s_vt_su; s_last_uv_sv = s_vt_sv;
        s_last_tex_trans = s_vt_trans; s_last_min_a = s_vt_mina; s_last_max_a = s_vt_maxa; s_last_tex_src = 1;
        s_tex_hits++;
        PROF_ADD(s_us_tex, t0);
        return s_vt_tex;
    }
    int is_pal = (g_tpsm == 0x13 || g_tpsm == 0x14 || g_tpsm == 0x1B || g_tpsm == 0x24 || g_tpsm == 0x2C);
    uint32_t tp0 = (g_tbp0 >> 5) & 511u;
    uint32_t cp0 = (g_cbp >> 5) & 511u;
    uint32_t tgen = g_page_gen[tp0];
    uint32_t cgen = is_pal ? g_page_gen[cp0] : 0;
    int full_w = 1 << (g_tw ? g_tw : 8), full_h = 1 << (g_th ? g_th : 8);
    if (full_w > 512) full_w = 512; if (full_h > 512) full_h = 512;
    uint32_t wms = (uint32_t)(g_clamp1 & 3u), wmt = (uint32_t)((g_clamp1 >> 2) & 3u);
    uint32_t minu = (uint32_t)((g_clamp1 >> 4) & 0x3FFu), maxu = (uint32_t)((g_clamp1 >> 14) & 0x3FFu);
    uint32_t minv = (uint32_t)((g_clamp1 >> 24) & 0x3FFu), maxv = (uint32_t)((g_clamp1 >> 34) & 0x3FFu);
    int use_rgn_u = (wms == 3u && minu < (uint32_t)full_w && ((minu & (minu + 1u)) == 0u) && (minu + 1u) >= 8u);
    int use_rgn_v = (wmt == 3u && minv < (uint32_t)full_h && ((minv & (minv + 1u)) == 0u) && (minv + 1u) >= 8u);
    int tw = use_rgn_u ? (int)(minu + 1u) : full_w;
    int th = use_rgn_v ? (int)(minv + 1u) : full_h;
    uint64_t rgn_key = (use_rgn_u || use_rgn_v)
        ? (((uint64_t)(use_rgn_u ? (minu | (maxu << 10)) : 0u)) |
           ((uint64_t)(use_rgn_v ? (minv | (maxv << 10)) : 0u) << 20) |
           ((uint64_t)use_rgn_u << 40) | ((uint64_t)use_rgn_v << 41))
        : 0ULL;
    s_last_uv_su = use_rgn_u ? ((float)full_w / (float)tw) : 1.0f;
    s_last_uv_sv = use_rgn_v ? ((float)full_h / (float)th) : 1.0f;
    uint64_t thash = blk_get_thash(g_tbp0);
    if (!thash) {
        thash = pend_lookup_hash(g_tbp0, 0u);
        if (!thash) {
            if (P1_ON()) s_p1_tvh++;
            flush_pending_uploads_range(g_tbp0, g_tbp0 + tex_blk_span(g_tbw, g_tpsm, full_w, full_h));
            uint32_t nb_blk = 0;
            thash = vram_hash_tex(g_tbp0, g_tbw, g_tpsm, full_w, full_h, &nb_blk);
            if (thash && nb_blk) blk_set_thash(g_tbp0, thash, nb_blk, g_vram_gen);
        }
    }
    uint64_t _ch = is_pal ? blk_get_chash(g_cbp) : 0ULL;
    if (is_pal && !_ch) {
        _ch = pend_lookup_hash(g_cbp, 1u);
        if (!_ch) {
            if (P1_ON()) s_p1_tvc++;
            flush_pending_uploads_range(g_cbp, g_cbp + clut_blk_span(g_tpsm, g_cpsm, g_csa));
            uint32_t nb_cblk = 0;
            _ch = vram_hash_clut(g_cbp, g_tpsm, &nb_cblk);
            if (_ch && nb_cblk) blk_set_chash(g_cbp, _ch, nb_cblk, g_vram_gen);
        }
    }
    uint64_t chash = _ch ? (_ch ^ ((uint64_t)g_csa << 48) ^ ((uint64_t)g_cpsm << 56)) : 0ULL;
    s_last_thash = thash; s_last_chash = chash;
#ifndef TOA_WAVE11B_TBP_HASH
#define TOA_WAVE11B_TBP_HASH 1
#endif
    uint32_t h;
    if (thash) {
        uint64_t kh = thash ^ (rgn_key * 0xBF58476D1CE4E5B9ULL)
#if !TOA_WAVE13_CLUT_FAST
                    ^ (chash * 0x9E3779B97F4A7C15ULL)
#endif
#if TOA_WAVE11B_TBP_HASH
                    ^ ((uint64_t)g_tbp0 * 0x517CC1B727220A95ULL)
#endif
                    ^ ((uint64_t)g_tpsm << 40) ^ ((uint64_t)g_tw << 48) ^ ((uint64_t)g_th << 52);
        h = (uint32_t)(kh ^ (kh >> 32));
    } else {
        uint32_t key_cbp = is_pal ? g_cbp : 0u;
        uint32_t key_csa = is_pal ? g_csa : 0u;
        h = (g_tbp0 * 2654435761u) ^ (key_cbp * 40503u) ^ (key_csa * 131u) ^ (g_tpsm * 17u) ^ (g_tw << 4) ^ g_th ^ (uint32_t)(rgn_key ^ (rgn_key >> 21));
    }
    int base = (int)(h & (VITA_TEX_SETS - 1u)) * VITA_TEX_WAYS;
    int oldest = base; uint32_t old_age = 0xFFFFFFFFu;
    int oldest_oldf = -1; uint32_t old_age_oldf = 0xFFFFFFFFu;
#if TOA_WAVE13_CLUT_FAST
    int pix_oldf = -1; uint32_t pix_oldf_age = 0xFFFFFFFFu;
    int pix_samef = -1; uint32_t pix_samef_age = 0xFFFFFFFFu;
#endif
#if TOA_WAVE28_TEX_DIM_REUSE
    int oldest_dim_oldf = -1; uint32_t old_age_dim_oldf = 0xFFFFFFFFu;
    int want_fmt = is_pal ? GXV_TEX_P8 : GXV_TEX_RGBA8;
#endif
    uint32_t cur_fno = (uint32_t)g_frame_no;
    for (int j = 0; j < VITA_TEX_WAYS; j++) {
        VitaTexEnt *e = &s_vtex[base + j];
        if (e->tex > 0 && e->tpsm == g_tpsm && e->tbw == g_tbw && e->tw == g_tw && e->th == g_th && e->rgn_key == rgn_key) {
            if (thash && e->thash == thash && e->tbp0 == g_tbp0) {
                if (!is_pal || (chash ? (e->chash == chash) : (e->cbp == g_cbp && e->cpsm == g_cpsm && e->csa == g_csa && e->cgen == cgen))) {
                    e->age = ++s_vtex_age; e->frame = cur_fno; s_tex_hits++; s_last_tex_trans = e->has_trans; s_last_min_a = e->min_a; s_last_max_a = e->max_a; s_last_tex_src = 2;
                    s_last_born_f = e->created_frame; s_last_born_m = e->created_mode; s_last_born_cs = e->clut_swaps;
                    vtex_cache_store(e->tex, e->has_trans, e->min_a, e->max_a, &e->frame);
                    PROF_ADD(s_us_tex, t0);
                    return e->tex;
                }
#if TOA_WAVE13_CLUT_FAST
                if (is_pal && e->fmt == GXV_TEX_P8) {
                    if (e->frame != cur_fno && e->age < pix_oldf_age) { pix_oldf = base + j; pix_oldf_age = e->age; }
                    else if (e->frame == cur_fno && e->age < pix_samef_age) { pix_samef = base + j; pix_samef_age = e->age; }
                }
#endif
            } else if (!thash && e->thash == 0 && e->tbp0 == g_tbp0 && e->tbw == g_tbw &&
                       (!is_pal || (e->cbp == g_cbp && e->cpsm == g_cpsm && e->csa == g_csa))) {
                if (e->tgen == tgen && e->cgen == cgen) {
                    e->age = ++s_vtex_age; e->frame = cur_fno; s_tex_hits++; s_last_tex_trans = e->has_trans; s_last_min_a = e->min_a; s_last_max_a = e->max_a; s_last_tex_src = 3;
                    vtex_cache_store(e->tex, e->has_trans, e->min_a, e->max_a, &e->frame);
                    PROF_ADD(s_us_tex, t0);
                    return e->tex;
                }
                if (is_pal && e->tgen == tgen && e->cgen != cgen) {
                    flush_pending_uploads_range(g_cbp, g_cbp + clut_blk_span(g_tpsm, g_cpsm, g_csa));
                    j3d_flush(); b3d_flush(); ink_flush();
                    uint32_t pal[256]; e->has_trans = (uint8_t)vita_build_pal(pal, e->used_bits, &e->min_a, &e->max_a); s_last_tex_trans = e->has_trans; s_last_min_a = e->min_a; s_last_max_a = e->max_a; s_last_tex_src = 4;
                    gxv_tex_palette(e->tex, pal, (g_tpsm == 0x13 || g_tpsm == 0x1B) ? 256u : 16u);
                    e->cgen = cgen; e->age = ++s_vtex_age; e->frame = cur_fno; e->clut_swaps++; s_tex_clut_swap++;
                    s_last_born_f = e->created_frame; s_last_born_m = e->created_mode; s_last_born_cs = e->clut_swaps;
                    vtex_cache_store(e->tex, e->has_trans, e->min_a, e->max_a, &e->frame);
                    PROF_ADD(s_us_tex, t0);
                    return e->tex;
                }
                if (e->frame != cur_fno) { oldest_oldf = base + j; old_age_oldf = 0; }
                else if (e->age < old_age) { oldest = base + j; old_age = e->age; }
                continue;
            }
        }
        if (e->tex <= 0) { oldest_oldf = base + j; old_age_oldf = 0; oldest = base + j; old_age = 0; }
        else if (e->frame != cur_fno) {
            if (e->age < old_age_oldf) { oldest_oldf = base + j; old_age_oldf = e->age; }
#if TOA_WAVE28_TEX_DIM_REUSE
            if (e->w == tw && e->h == th && e->fmt == want_fmt && e->age < old_age_dim_oldf) {
                oldest_dim_oldf = base + j; old_age_dim_oldf = e->age;
            }
#endif
        } else if (e->age < old_age) { oldest = base + j; old_age = e->age; }
    }
#if TOA_WAVE13_CLUT_FAST
    if (is_pal && thash) {
        int swap_idx = (pix_oldf >= 0) ? pix_oldf : ((oldest_oldf < 0 && pix_samef >= 0) ? pix_samef : -1);
        if (swap_idx >= 0) {
            VitaTexEnt *e = &s_vtex[swap_idx];
            flush_pending_uploads_range(g_cbp, g_cbp + clut_blk_span(g_tpsm, g_cpsm, g_csa));
            if (e->frame == cur_fno) { j3d_flush(); b3d_flush(); ink_flush(); }
            uint32_t pal[256]; e->has_trans = (uint8_t)vita_build_pal(pal, e->used_bits, &e->min_a, &e->max_a);
            s_last_tex_trans = e->has_trans; s_last_min_a = e->min_a; s_last_max_a = e->max_a;
            gxv_tex_palette(e->tex, pal, (g_tpsm == 0x13 || g_tpsm == 0x1B) ? 256u : 16u);
            e->cbp = g_cbp; e->cpsm = g_cpsm; e->csa = g_csa; e->cgen = cgen; e->chash = chash;
            e->age = ++s_vtex_age; e->frame = cur_fno; e->clut_swaps++; s_tex_clut_swap++; s_last_tex_src = 5;
            s_last_born_f = e->created_frame; s_last_born_m = e->created_mode; s_last_born_cs = e->clut_swaps;
            vtex_cache_store(e->tex, e->has_trans, e->min_a, e->max_a, &e->frame);
            PROF_ADD(s_us_tex, t0);
            return e->tex;
        }
    }
#endif
#if TOA_WAVE28_TEX_DIM_REUSE
    if (oldest_oldf >= 0) oldest = (s_vtex[oldest_oldf].tex > 0 && oldest_dim_oldf >= 0) ? oldest_dim_oldf : oldest_oldf;
#else
    if (oldest_oldf >= 0) oldest = oldest_oldf;
#endif
#if TOA_WAVE29_SAMEF_PAL_COPY && TOA_WAVE13_CLUT_FAST
    if (is_pal && thash && pix_samef >= 0 && oldest_oldf >= 0 && oldest != pix_samef) {
        VitaTexEnt *src_e = &s_vtex[pix_samef];
        VitaTexEnt *e = &s_vtex[oldest];
        if (src_e->tex > 0 && src_e->w == tw && src_e->h == th && src_e->fmt == GXV_TEX_P8) {
            flush_pending_uploads_range(g_cbp, g_cbp + clut_blk_span(g_tpsm, g_cpsm, g_csa));
            if (e->tex <= 0 || e->w != tw || e->h != th || e->fmt != GXV_TEX_P8) {
                s_tm_recreate++;
                if (e->tex > 0) { if (s_vt_tex == e->tex) s_vt_tex = 0; gxv_tex_destroy(e->tex); }
                e->tex = gxv_tex_create_fmt((unsigned)tw, (unsigned)th, GXV_TEX_P8);
                e->w = tw; e->h = th; e->fmt = GXV_TEX_P8;
            }
            if (e->tex > 0 && gxv_tex_copy_pixels(e->tex, src_e->tex) == 0) {
                memcpy(e->used_bits, src_e->used_bits, sizeof(e->used_bits));
                uint32_t pal[256];
                e->has_trans = (uint8_t)vita_build_pal(pal, e->used_bits, &e->min_a, &e->max_a);
                s_last_tex_trans = e->has_trans; s_last_min_a = e->min_a; s_last_max_a = e->max_a;
                gxv_tex_palette(e->tex, pal, (g_tpsm == 0x13 || g_tpsm == 0x1B) ? 256u : 16u);
                e->tbp0 = g_tbp0; e->tbw = g_tbw; e->tpsm = g_tpsm; e->tw = g_tw; e->th = g_th;
                e->cbp = g_cbp; e->cpsm = g_cpsm; e->csa = g_csa; e->tgen = tgen; e->cgen = cgen;
                e->thash = thash; e->chash = chash; e->rgn_key = rgn_key;
                e->age = ++s_vtex_age; e->frame = cur_fno;
                e->created_frame = cur_fno; e->created_mode = 6; e->clut_swaps = 0;
                s_tex_clut_swap++; s_last_tex_src = 6;
                s_last_born_f = e->created_frame; s_last_born_m = e->created_mode; s_last_born_cs = 0;
                seen_thash_add(thash);
                vtex_cache_store(e->tex, e->has_trans, e->min_a, e->max_a, &e->frame);
                PROF_ADD(s_us_tex, t0);
                return e->tex;
            }
        }
    }
#endif
    static int s_tmd_log = 0;
    int _tmd = (__builtin_expect(s_tex_miss >= 300u && s_tmd_log < 10, 0));
    uint64_t _tm0 = 0, _tm1 = 0, _tm2 = 0;
    uint32_t _pcnt_pre = _tmd ? pend_get_cnt() : 0u;
    uint32_t _udpsm = 0xFFu, _udbw = 0u, _urrw = 0u, _urrh = 0u;
    if (_tmd) _tm0 = sceKernelGetProcessTimeWide();
    uint32_t tspan = tex_blk_span(g_tbw, g_tpsm, full_w, full_h);
    if (_tmd) pend_debug_match(g_tbp0, tspan, &_udpsm, &_udbw, &_urrw, &_urrh);
    const uint8_t *direct_src = NULL;
    const uint8_t *direct_zc_ptr = NULL;
    uint32_t direct_nbytes = 0u;
    uint64_t direct_hash = 0ULL;
    int direct_mode = 0;
    int direct_hist_only = 0;
#if TOA_WAVE11_DIRECT_TEX
    if (rgn_key == 0ULL && (g_tpsm == 0x13u || g_tpsm == 0x14u || g_tpsm == 0x00u)) {
        uint32_t need_b = (g_tpsm == 0x00u) ? ((uint32_t)tw * (uint32_t)th * 4u)
                        : (g_tpsm == 0x14u) ? (((uint32_t)tw * (uint32_t)th + 1u) >> 1)
                        : ((uint32_t)tw * (uint32_t)th);
        direct_src = pend_lookup_direct(g_tbp0, g_tbw, g_tpsm, (uint32_t)tw, (uint32_t)th, tspan, need_b, &direct_mode, &direct_zc_ptr, &direct_nbytes, &direct_hash, &direct_hist_only);
    }
#endif
#if TOA_WAVE17_SRC_TEX_CACHE
    if (is_pal && rgn_key == 0ULL && direct_src && direct_zc_ptr && direct_mode >= 1 && direct_mode <= 3 && chash != 0ULL && !hd_tex_has(thash)) {
        uint64_t dkh = direct_hash ^ ((uint64_t)(uintptr_t)direct_zc_ptr * 0x9E3779B97F4A7C15ULL)
                     ^ ((uint64_t)direct_nbytes * 0xBF58476D1CE4E5B9ULL)
#if TOA_WAVE18_DSRC_SAFE
                     ^ (chash * 0x517CC1B727220A95ULL)
#endif
                     ^ ((uint64_t)g_tpsm << 40) ^ ((uint64_t)g_tw << 48) ^ ((uint64_t)g_th << 52) ^ ((uint64_t)direct_mode << 56);
        uint32_t dh = (uint32_t)(dkh ^ (dkh >> 32));
        uint32_t dbase = (dh & (DSRC_TEX_SETS - 1u)) * DSRC_TEX_WAYS;
        int d_oldest = (int)dbase; uint32_t d_old_age = 0xFFFFFFFFu;
        int d_oldest_oldf = -1; uint32_t d_old_age_oldf = 0xFFFFFFFFu;
#if !TOA_WAVE18_DSRC_SAFE
        int d_pix_oldf = -1; uint32_t d_pix_oldf_age = 0xFFFFFFFFu;
        int d_pix_samef = -1; uint32_t d_pix_samef_age = 0xFFFFFFFFu;
#endif
        for (uint32_t dj = 0; dj < DSRC_TEX_WAYS; dj++) {
            DirectSrcTexEnt *de = &s_dsrc_tex[dbase + dj];
            if (de->tex > 0 && de->src_ptr == direct_zc_ptr && de->src_bytes == direct_nbytes && de->thash == direct_hash &&
                de->tpsm == g_tpsm && de->tbw == g_tbw && de->tw == g_tw && de->th == g_th && de->direct_mode == (uint32_t)direct_mode) {
                if (de->chash == chash) {
                    de->age = ++s_vtex_age; de->frame = cur_fno;
                    s_dsrc_hits++; s_tex_hits++;
                    if (direct_hist_only) s_dsrc_hist_hits++;
                    s_last_tex_trans = de->has_trans; s_last_min_a = de->min_a; s_last_max_a = de->max_a; s_last_tex_src = 6;
                    vtex_cache_store(de->tex, de->has_trans, de->min_a, de->max_a, &de->frame);
                    PROF_ADD(s_us_tex, t0);
                    return de->tex;
                }
#if !TOA_WAVE18_DSRC_SAFE
                if (de->frame != cur_fno && de->age < d_pix_oldf_age) { d_pix_oldf = (int)(dbase + dj); d_pix_oldf_age = de->age; }
                else if (de->frame == cur_fno && de->age < d_pix_samef_age) { d_pix_samef = (int)(dbase + dj); d_pix_samef_age = de->age; }
#endif
            }
            if (de->tex <= 0) { d_oldest_oldf = (int)(dbase + dj); d_old_age_oldf = 0; d_oldest = (int)(dbase + dj); d_old_age = 0; }
            else if (de->frame != cur_fno && de->age < d_old_age_oldf) { d_oldest_oldf = (int)(dbase + dj); d_old_age_oldf = de->age; }
            else if (de->age < d_old_age) { d_oldest = (int)(dbase + dj); d_old_age = de->age; }
        }
#if TOA_WAVE33_DIRECT_HISTORY
        if (direct_hist_only) {
            direct_src = NULL;
            goto dsrc_fallthrough;
        }
#endif
#if !TOA_WAVE18_DSRC_SAFE
        int d_swap = (d_pix_oldf >= 0) ? d_pix_oldf : ((d_oldest_oldf < 0 && d_pix_samef >= 0) ? d_pix_samef : -1);
        if (d_swap >= 0) {
            DirectSrcTexEnt *de = &s_dsrc_tex[d_swap];
            flush_pending_uploads_range(g_cbp, g_cbp + clut_blk_span(g_tpsm, g_cpsm, g_csa));
            if (de->frame == cur_fno) { j3d_flush(); b3d_flush(); ink_flush(); }
            uint32_t pal[256]; de->has_trans = (uint8_t)vita_build_pal(pal, de->used_bits, &de->min_a, &de->max_a);
            s_last_tex_trans = de->has_trans; s_last_min_a = de->min_a; s_last_max_a = de->max_a;
            gxv_tex_palette(de->tex, pal, (g_tpsm == 0x13 || g_tpsm == 0x1B) ? 256u : 16u);
            de->cbp = g_cbp; de->cpsm = g_cpsm; de->csa = g_csa; de->cgen = cgen; de->chash = chash;
            de->age = ++s_vtex_age; de->frame = cur_fno; s_dsrc_cs++; s_tex_clut_swap++; s_last_tex_src = 7;
            vtex_cache_store(de->tex, de->has_trans, de->min_a, de->max_a, &de->frame);
            PROF_ADD(s_us_tex, t0);
            return de->tex;
        }
#endif
        if (d_oldest_oldf >= 0) d_oldest = d_oldest_oldf;
        DirectSrcTexEnt *de = &s_dsrc_tex[d_oldest];
        if (de->tex > 0 && de->frame == cur_fno) {
            s_tm_evsf++;
            if (s_defer_tex_n < 512) { if (s_vt_tex == de->tex) { s_vt_tex = 0; s_vt_frame_ptr = NULL; } s_defer_tex[s_defer_tex_n++] = de->tex; de->tex = 0; }
            else { j3d_flush(); b3d_flush(); ink_flush(); }
        }
        flush_pending_uploads_range(g_cbp, g_cbp + clut_blk_span(g_tpsm, g_cpsm, g_csa));
        s_dsrc_miss++; s_tex_miss++; s_tm_direct++;
        if (g_tpsm == 0x13u) s_tm_p8++; else if (g_tpsm == 0x14u) s_tm_p4++; else s_tm_oth++;
        if (de->tex <= 0 || de->w != tw || de->h != th || de->fmt != GXV_TEX_P8) {
            s_tm_recreate++;
            if (de->tex > 0) { if (s_vt_tex == de->tex) { s_vt_tex = 0; s_vt_frame_ptr = NULL; } gxv_tex_destroy(de->tex); }
            de->tex = gxv_tex_create_fmt((unsigned)tw, (unsigned)th, GXV_TEX_P8);
            de->w = tw; de->h = th; de->fmt = GXV_TEX_P8;
        }
        if (de->tex <= 0) { s_tex_fail++; PROF_ADD(s_us_tex, t0); return 0; }
        memset(de->used_bits, 0, sizeof(de->used_bits));
        const uint8_t *up_buf = s_tex_p8;
        if (g_tpsm == 0x13 && direct_mode == 1) {
            uint32_t npix = (uint32_t)tw * (uint32_t)th;
            uint8_t used[256]; memset(used, 0, sizeof(used));
            for (uint32_t i = 0; i < npix; i++) used[direct_src[i]] = 1;
            for (uint32_t bi = 0; bi < 256u; bi++) if (used[bi]) de->used_bits[bi >> 3] |= (uint8_t)(1u << (bi & 7u));
            up_buf = direct_src;
#if TOA_WAVE12B_SWZ_DIRECT
        } else if (g_tpsm == 0x13 && direct_mode == 2) {
            if (!s_p8_from_p32_ready) init_p8_from_p32_lut();
            uint32_t stride = (uint32_t)tw * 2u;
            uint8_t used[256]; memset(used, 0, sizeof(used));
            for (uint32_t ty = 0; ty < (uint32_t)th; ty++) {
                uint8_t *dst_row = s_tex_p8 + ty * (uint32_t)tw;
                const uint8_t *src_py = direct_src + ((ty >> 6) << 5) * stride;
                const uint8_t *iy_row = s_p8_from_p32_y[ty & 63u];
                const uint8_t *ix_row = s_p8_from_p32_xb[ty & 63u];
                for (uint32_t tx0 = 0; tx0 < (uint32_t)tw; tx0 += 128u) {
                    uint32_t chunk = ((uint32_t)tw - tx0 < 128u) ? ((uint32_t)tw - tx0) : 128u;
                    const uint8_t *src_pg = src_py + (tx0 << 1);
                    uint8_t *dr = dst_row + tx0;
                    for (uint32_t x = 0; x < chunk; x++) {
                        uint8_t idx = src_pg[(uint32_t)iy_row[x] * stride + ix_row[x]];
                        dr[x] = idx; used[idx] = 1;
                    }
                }
            }
            for (uint32_t bi = 0; bi < 256u; bi++) if (used[bi]) de->used_bits[bi >> 3] |= (uint8_t)(1u << (bi & 7u));
#endif
        } else if (g_tpsm == 0x14 && direct_mode == 1) {
            uint32_t npix = (uint32_t)tw * (uint32_t)th;
            uint16_t used_mask = 0u;
            uint32_t nbytes = npix >> 1;
            for (uint32_t i = 0; i < nbytes; i++) {
                uint8_t b = direct_src[i];
                uint8_t lo = b & 0x0Fu, hi = b >> 4;
                s_tex_p8[i * 2u] = lo; s_tex_p8[i * 2u + 1u] = hi;
                used_mask |= (uint16_t)((1u << lo) | (1u << hi));
            }
            if (npix & 1u) { uint8_t lo = direct_src[nbytes] & 0x0Fu; s_tex_p8[npix - 1u] = lo; used_mask |= (uint16_t)(1u << lo); }
            de->used_bits[0] = (uint8_t)(used_mask & 0xFFu); de->used_bits[1] = (uint8_t)(used_mask >> 8);
#if TOA_WAVE12B_SWZ_DIRECT
        } else if (g_tpsm == 0x14 && direct_mode == 3) {
            if (!s_p4_from_p16_ready) init_p4_from_p16_lut();
            uint32_t stride = (uint32_t)tw;
            uint16_t used_mask = 0u;
            for (uint32_t ty = 0; ty < (uint32_t)th; ty++) {
                uint8_t *dst_row = s_tex_p8 + ty * (uint32_t)tw;
                const uint8_t *src_py = direct_src + ((ty >> 7) << 6) * stride;
                const uint8_t *iy_row = s_p4_from_p16_y[ty & 127u];
                const uint8_t *ix_row = s_p4_from_p16_xn[ty & 127u];
                for (uint32_t tx0 = 0; tx0 < (uint32_t)tw; tx0 += 128u) {
                    uint32_t chunk = ((uint32_t)tw - tx0 < 128u) ? ((uint32_t)tw - tx0) : 128u;
                    const uint8_t *src_pg = src_py + tx0;
                    uint8_t *dr = dst_row + tx0;
                    for (uint32_t x = 0; x < chunk; x++) {
                        uint8_t xn = ix_row[x];
                        uint8_t b = src_pg[(uint32_t)iy_row[x] * stride + (xn >> 1)];
                        uint8_t idx = (xn & 1u) ? (b >> 4) : (b & 0x0Fu);
                        dr[x] = idx; used_mask |= (uint16_t)(1u << idx);
                    }
                }
            }
            de->used_bits[0] = (uint8_t)(used_mask & 0xFFu); de->used_bits[1] = (uint8_t)(used_mask >> 8);
#endif
        }
        uint32_t pal[256]; de->has_trans = (uint8_t)vita_build_pal(pal, de->used_bits, &de->min_a, &de->max_a);
        s_last_tex_trans = de->has_trans; s_last_min_a = de->min_a; s_last_max_a = de->max_a;
        int _ru = gxv_tex_update(de->tex, up_buf, (unsigned)tw);
        int _rp = gxv_tex_palette(de->tex, pal, (g_tpsm == 0x13 || g_tpsm == 0x1B) ? 256u : 16u);
        if (_ru < 0 || _rp < 0) LOG("GXV_TEX_ERR tex=%d ru=%d rp=%d tbp=0x%x %dx%d\n", de->tex, _ru, _rp, g_tbp0, tw, th);
        de->src_ptr = direct_zc_ptr; de->src_bytes = direct_nbytes; de->thash = direct_hash;
        de->tpsm = g_tpsm; de->tbw = g_tbw; de->tw = g_tw; de->th = g_th; de->direct_mode = (uint32_t)direct_mode;
        de->cbp = g_cbp; de->cpsm = g_cpsm; de->csa = g_csa; de->cgen = cgen; de->chash = chash;
        de->age = ++s_vtex_age; de->frame = cur_fno;
        if (thash) seen_thash_add(thash); s_last_tex_src = 8;
        vtex_cache_store(de->tex, de->has_trans, de->min_a, de->max_a, &de->frame);
        PROF_ADD(s_us_tex, t0);
        return de->tex;
    }
#if TOA_WAVE33_DIRECT_HISTORY
dsrc_fallthrough:
#endif
#endif
    if (direct_hist_only) direct_src = NULL;
    if (!direct_src) flush_pending_uploads_range(g_tbp0, g_tbp0 + tspan);
    else s_tm_direct++;
    if (is_pal) flush_pending_uploads_range(g_cbp, g_cbp + clut_blk_span(g_tpsm, g_cpsm, g_csa));
    if (_tmd) _tm1 = sceKernelGetProcessTimeWide();
    s_tex_miss++;
    if (!thash) s_tex_miss_m0++;
    if (g_tpsm == 0x13u) s_tm_p8++;
    else if (g_tpsm == 0x14u) s_tm_p4++;
    else if (g_tpsm == 0x00u) s_tm_p32++;
    else s_tm_oth++;
    if (rgn_key != 0ULL) s_tm_rgn++;
    int fmt = is_pal ? GXV_TEX_P8 : GXV_TEX_RGBA8;
    VitaTexEnt *e = &s_vtex[oldest];
    if (e->tex > 0 && e->frame == cur_fno) {
        s_tm_evsf++;
        if (s_defer_tex_n < 512) { s_defer_tex[s_defer_tex_n++] = e->tex; e->tex = 0; }
        else { j3d_flush(); b3d_flush(); ink_flush(); }
    }
    if (__builtin_expect(rgn_key == 0ULL && hd_tex_has(thash), 0)) {
        int hd_w = 0, hd_h = 0;
        uint8_t hd_mina = 255u, hd_maxa = 255u;
        if (hd_tex_load(thash, &hd_w, &hd_h, &hd_mina, &hd_maxa)) {
            if (e->tex <= 0 || e->w != hd_w || e->h != hd_h || e->fmt != GXV_TEX_RGBA8) {
                if (e->tex > 0) { if (s_vt_tex == e->tex) s_vt_tex = 0; gxv_tex_destroy(e->tex); }
                e->tex = gxv_tex_create_fmt((unsigned)hd_w, (unsigned)hd_h, GXV_TEX_RGBA8);
                e->w = hd_w; e->h = hd_h; e->fmt = GXV_TEX_RGBA8;
            }
            if (e->tex > 0) {
                e->has_trans = (uint8_t)(hd_mina < 240u); e->min_a = hd_mina; e->max_a = hd_maxa;
                s_last_tex_trans = e->has_trans; s_last_min_a = e->min_a; s_last_max_a = e->max_a;
                gxv_tex_update(e->tex, s_hd_buf, (unsigned)hd_w * 4u);
                goto tex_done;
            }
        }
    }
    int _did_rec = 0;
    if (e->tex <= 0 || e->w != tw || e->h != th || e->fmt != fmt) {
        s_tm_recreate++; _did_rec = 1;
        if (e->tex > 0) { if (s_vt_tex == e->tex) s_vt_tex = 0; gxv_tex_destroy(e->tex); }
        e->tex = gxv_tex_create_fmt((unsigned)tw, (unsigned)th, fmt);
        e->w = tw; e->h = th; e->fmt = fmt;
    }
    if (_tmd) {
        _tm2 = sceKernelGetProcessTimeWide();
        s_tmd_log++;
        LOG("TEX_MISS_D f=%d tbp=0x%x tbw=%u psm=0x%x %dx%d th=%08x ch=%08x pcnt=%u dir=%d up(psm=0x%x bw=%u %ux%u) rec=%d fl_us=%u al_us=%u\n",
            g_frame_no, g_tbp0, g_tbw, g_tpsm, tw, th, (unsigned)thash, (unsigned)chash,
            _pcnt_pre, direct_mode, _udpsm, _udbw, _urrw, _urrh, _did_rec, (unsigned)(_tm1 - _tm0), (unsigned)(_tm2 - _tm1));
    }
    if (e->tex <= 0) { s_tex_fail++; PROF_ADD(s_us_tex, t0); return 0; }
    if (is_pal) {
        memset(e->used_bits, 0, sizeof(e->used_bits));
        if (rgn_key != 0ULL) {
            uint32_t mw = (uint32_t)(full_w - 1), mh = (uint32_t)(full_h - 1);
            for (uint32_t ty = 0; ty < (uint32_t)th; ty++) {
                uint32_t sy = (use_rgn_v ? ((ty & minv) | maxv) : ty) & mh;
                uint8_t *dst_row = s_tex_p8 + ty * (uint32_t)tw;
                for (uint32_t tx = 0; tx < (uint32_t)tw; tx++) {
                    uint32_t sx = (use_rgn_u ? ((tx & minu) | maxu) : tx) & mw;
                    uint8_t idx;
                    if (g_tpsm == 0x13) idx = g_vram[addr8(g_tbp0, g_tbw, sx, sy)];
                    else if (g_tpsm == 0x1B) idx = g_vram[addr32(g_tbp0, g_tbw, sx, sy) + 3u];
                    else if (g_tpsm == 0x24 || g_tpsm == 0x2C) { uint8_t b = g_vram[addr32(g_tbp0, g_tbw, sx, sy) + 3u]; idx = (g_tpsm == 0x2C) ? (b >> 4) : (b & 0x0Fu); }
                    else { uint32_t na = addr4_nib(g_tbp0, g_tbw, sx, sy); idx = (na & 1) ? (g_vram[na >> 1] >> 4) : (g_vram[na >> 1] & 0x0Fu); }
                    dst_row[tx] = idx;
                    e->used_bits[idx >> 3] |= (uint8_t)(1u << (idx & 7u));
                }
            }
        } else if (g_tpsm == 0x13 && direct_src && direct_mode == 1) {
            uint32_t npix = (uint32_t)tw * (uint32_t)th;
            uint8_t used[256]; memset(used, 0, sizeof(used));
            for (uint32_t i = 0; i < npix; i++) used[direct_src[i]] = 1;
            for (uint32_t bi = 0; bi < 256u; bi++) if (used[bi]) e->used_bits[bi >> 3] |= (uint8_t)(1u << (bi & 7u));
            uint32_t pal[256]; e->has_trans = (uint8_t)vita_build_pal(pal, e->used_bits, &e->min_a, &e->max_a); s_last_tex_trans = e->has_trans; s_last_min_a = e->min_a; s_last_max_a = e->max_a;
            int _ru = gxv_tex_update(e->tex, direct_src, (unsigned)tw);
            int _rp = gxv_tex_palette(e->tex, pal, 256u);
            if (_ru < 0 || _rp < 0) LOG("GXV_TEX_ERR tex=%d ru=%d rp=%d tbp=0x%x %dx%d\n", e->tex, _ru, _rp, g_tbp0, tw, th);
            goto tex_done;
#if TOA_WAVE12B_SWZ_DIRECT
        } else if (g_tpsm == 0x13 && direct_src && direct_mode == 2) {
            if (!s_p8_from_p32_ready) init_p8_from_p32_lut();
            uint32_t stride = (uint32_t)tw * 2u;
            uint8_t used[256]; memset(used, 0, sizeof(used));
            for (uint32_t ty = 0; ty < (uint32_t)th; ty++) {
                uint8_t *dst_row = s_tex_p8 + ty * (uint32_t)tw;
                const uint8_t *src_py = direct_src + ((ty >> 6) << 5) * stride;
                const uint8_t *iy_row = s_p8_from_p32_y[ty & 63u];
                const uint8_t *ix_row = s_p8_from_p32_xb[ty & 63u];
                for (uint32_t tx0 = 0; tx0 < (uint32_t)tw; tx0 += 128u) {
                    uint32_t chunk = ((uint32_t)tw - tx0 < 128u) ? ((uint32_t)tw - tx0) : 128u;
                    const uint8_t *src_pg = src_py + (tx0 << 1);
                    uint8_t *dr = dst_row + tx0;
                    for (uint32_t x = 0; x < chunk; x++) {
                        uint8_t idx = src_pg[(uint32_t)iy_row[x] * stride + ix_row[x]];
                        dr[x] = idx;
                        used[idx] = 1;
                    }
                }
            }
            for (uint32_t bi = 0; bi < 256u; bi++) if (used[bi]) e->used_bits[bi >> 3] |= (uint8_t)(1u << (bi & 7u));
#endif
        } else if (g_tpsm == 0x13) {
            if (!s_p8_lut_ready) init_p8_page_lut();
            uint32_t bwp = (g_tbw < 2u) ? 1u : (g_tbw >> 1);
            uint8_t used[256]; memset(used, 0, sizeof(used));
            for (uint32_t ty = 0; ty < (uint32_t)th; ty++) {
                uint8_t *dst_row = s_tex_p8 + ty * (uint32_t)tw;
                const uint16_t *lut_row = s_p8_page_lut[ty & 63u];
                uint32_t py_bwp = (ty >> 6) * bwp;
                for (uint32_t tx0 = 0; tx0 < (uint32_t)tw; tx0 += 128u) {
                    uint32_t chunk = ((uint32_t)tw - tx0 < 128u) ? ((uint32_t)tw - tx0) : 128u;
                    uint32_t pbase = ((g_tbp0 + ((py_bwp + (tx0 >> 7)) << 5)) << 8) & 0x3FFFFFu;
                    if (pbase + 8192u <= 0x400000u) {
                        const uint8_t *pg = g_vram + pbase;
                        uint8_t *dr = dst_row + tx0;
                        for (uint32_t x = 0; x < chunk; x++) {
                            uint8_t idx = pg[lut_row[x]];
                            dr[x] = idx;
                            used[idx] = 1;
                        }
                    } else {
                        uint8_t *dr = dst_row + tx0;
                        for (uint32_t x = 0; x < chunk; x++) {
                            uint8_t idx = g_vram[(pbase + lut_row[x]) & 0x3FFFFFu];
                            dr[x] = idx;
                            used[idx] = 1;
                        }
                    }
                }
            }
            for (uint32_t bi = 0; bi < 256u; bi++) if (used[bi]) e->used_bits[bi >> 3] |= (uint8_t)(1u << (bi & 7u));
        } else if (g_tpsm == 0x1B) {
            for (uint32_t ty = 0; ty < (uint32_t)th; ty++)
                for (uint32_t tx = 0; tx < (uint32_t)tw; tx++) {
                    uint8_t idx = g_vram[addr32(g_tbp0, g_tbw, tx, ty) + 3u];
                    s_tex_p8[ty * (uint32_t)tw + tx] = idx;
                    e->used_bits[idx >> 3] |= (uint8_t)(1u << (idx & 7u));
                }
        } else if (g_tpsm == 0x24 || g_tpsm == 0x2C) {
            int hi4 = (g_tpsm == 0x2C);
            for (uint32_t ty = 0; ty < (uint32_t)th; ty++)
                for (uint32_t tx = 0; tx < (uint32_t)tw; tx++) {
                    uint8_t b = g_vram[addr32(g_tbp0, g_tbw, tx, ty) + 3u];
                    uint8_t idx = hi4 ? (b >> 4) : (b & 0x0Fu);
                    s_tex_p8[ty * (uint32_t)tw + tx] = idx;
                    e->used_bits[idx >> 3] |= (uint8_t)(1u << (idx & 7u));
                }
        } else if (g_tpsm == 0x14 && direct_src && direct_mode == 1) {
            uint32_t npix = (uint32_t)tw * (uint32_t)th;
            uint16_t used_mask = 0u;
            uint32_t nbytes = npix >> 1;
            for (uint32_t i = 0; i < nbytes; i++) {
                uint8_t b = direct_src[i];
                uint8_t lo = b & 0x0Fu, hi = b >> 4;
                s_tex_p8[i * 2u] = lo;
                s_tex_p8[i * 2u + 1u] = hi;
                used_mask |= (uint16_t)((1u << lo) | (1u << hi));
            }
            if (npix & 1u) {
                uint8_t lo = direct_src[nbytes] & 0x0Fu;
                s_tex_p8[npix - 1u] = lo;
                used_mask |= (uint16_t)(1u << lo);
            }
            e->used_bits[0] = (uint8_t)(used_mask & 0xFFu);
            e->used_bits[1] = (uint8_t)(used_mask >> 8);
#if TOA_WAVE12B_SWZ_DIRECT
        } else if (g_tpsm == 0x14 && direct_src && direct_mode == 3) {
            if (!s_p4_from_p16_ready) init_p4_from_p16_lut();
            uint32_t stride = (uint32_t)tw;
            uint16_t used_mask = 0u;
            for (uint32_t ty = 0; ty < (uint32_t)th; ty++) {
                uint8_t *dst_row = s_tex_p8 + ty * (uint32_t)tw;
                const uint8_t *src_py = direct_src + ((ty >> 7) << 6) * stride;
                const uint8_t *iy_row = s_p4_from_p16_y[ty & 127u];
                const uint8_t *ix_row = s_p4_from_p16_xn[ty & 127u];
                for (uint32_t tx0 = 0; tx0 < (uint32_t)tw; tx0 += 128u) {
                    uint32_t chunk = ((uint32_t)tw - tx0 < 128u) ? ((uint32_t)tw - tx0) : 128u;
                    const uint8_t *src_pg = src_py + tx0;
                    uint8_t *dr = dst_row + tx0;
                    for (uint32_t x = 0; x < chunk; x++) {
                        uint8_t xn = ix_row[x];
                        uint8_t b = src_pg[(uint32_t)iy_row[x] * stride + (xn >> 1)];
                        uint8_t idx = (xn & 1u) ? (b >> 4) : (b & 0x0Fu);
                        dr[x] = idx;
                        used_mask |= (uint16_t)(1u << idx);
                    }
                }
            }
            e->used_bits[0] = (uint8_t)(used_mask & 0xFFu);
            e->used_bits[1] = (uint8_t)(used_mask >> 8);
#endif
        } else {
            /* Fast page-LUT PSMT4 (4-bit) unswizzle: avoids per-pixel addr4_nib() */
            if (!s_p4_lut_ready) init_p4_page_lut();
            uint32_t bwp = (g_tbw < 2u) ? 1u : (g_tbw >> 1);
            uint16_t used_mask = 0u;
            for (uint32_t ty = 0; ty < (uint32_t)th; ty++) {
                uint8_t *dst_row = s_tex_p8 + ty * (uint32_t)tw;
                const uint16_t *lut_row = s_p4_page_lut[ty & 127u];
                uint32_t py_bwp = (ty >> 7) * bwp;
                for (uint32_t tx0 = 0; tx0 < (uint32_t)tw; tx0 += 128u) {
                    uint32_t chunk = ((uint32_t)tw - tx0 < 128u) ? ((uint32_t)tw - tx0) : 128u;
                    uint32_t pbase = ((g_tbp0 + ((py_bwp + (tx0 >> 7)) << 5)) << 8) & 0x3FFFFFu;
                    uint8_t *dr = dst_row + tx0;
                    if (pbase + 8192u <= 0x400000u) {
                        const uint8_t *pg = g_vram + pbase;
                        for (uint32_t x = 0; x < chunk; x++) {
                            uint16_t nib = lut_row[x];
                            uint8_t b = pg[nib >> 1];
                            uint8_t idx = (nib & 1u) ? (b >> 4) : (b & 0x0Fu);
                            dr[x] = idx;
                            used_mask |= (uint16_t)(1u << idx);
                        }
                    } else {
                        for (uint32_t x = 0; x < chunk; x++) {
                            uint16_t nib = lut_row[x];
                            uint8_t b = g_vram[(pbase + (uint32_t)(nib >> 1)) & 0x3FFFFFu];
                            uint8_t idx = (nib & 1u) ? (b >> 4) : (b & 0x0Fu);
                            dr[x] = idx;
                            used_mask |= (uint16_t)(1u << idx);
                        }
                    }
                }
            }
            e->used_bits[0] = (uint8_t)(used_mask & 0xFFu);
            e->used_bits[1] = (uint8_t)(used_mask >> 8);
        }
        uint32_t pal[256]; e->has_trans = (uint8_t)vita_build_pal(pal, e->used_bits, &e->min_a, &e->max_a); s_last_tex_trans = e->has_trans; s_last_min_a = e->min_a; s_last_max_a = e->max_a;
        int _ru = gxv_tex_update(e->tex, s_tex_p8, (unsigned)tw);
        int _rp = gxv_tex_palette(e->tex, pal, (g_tpsm == 0x13 || g_tpsm == 0x1B) ? 256u : 16u);
        if (_ru < 0 || _rp < 0) LOG("GXV_TEX_ERR tex=%d ru=%d rp=%d tbp=0x%x %dx%d\n", e->tex, _ru, _rp, g_tbp0, tw, th);
    } else {
        uint32_t mina = 255u, maxa = 0u;
        if (g_tpsm == 0x00u && direct_src) {
            uint32_t npix = (uint32_t)tw * (uint32_t)th;
            const uint32_t *src32 = (const uint32_t *)direct_src;
            for (uint32_t i = 0; i < npix; i++) {
                uint32_t c = src32[i];
                uint32_t a = (c >> 24) & 0xFFu;
                a = (a >= 0x80u) ? 255u : (a << 1);
                if (a < mina) mina = a;
                if (a > maxa) maxa = a;
                s_tex_tmp[i] = (c & 0x00FFFFFFu) | (a << 24);
            }
        } else if (g_tpsm == 0x00u && rgn_key == 0ULL) {
            if (!s_p32_lut_ready) init_p32_page_lut();
            uint32_t bw = g_tbw ? g_tbw : 1u;
            for (uint32_t ty = 0; ty < (uint32_t)th; ty++) {
                uint32_t *dst_row = s_tex_tmp + ty * (uint32_t)tw;
                const uint16_t *lut_row = s_p32_page_lut[ty & 31u];
                uint32_t py_bw = (ty >> 5) * bw;
                for (uint32_t tx0 = 0; tx0 < (uint32_t)tw; tx0 += 64u) {
                    uint32_t chunk = ((uint32_t)tw - tx0 < 64u) ? ((uint32_t)tw - tx0) : 64u;
                    uint32_t pbase = ((g_tbp0 + ((py_bw + (tx0 >> 6)) << 5)) << 8) & 0x3FFFFCu;
                    uint32_t *dr = dst_row + tx0;
                    if (pbase + 8192u <= 0x400000u) {
                        const uint8_t *pg = g_vram + pbase;
                        for (uint32_t x = 0; x < chunk; x++) {
                            uint32_t c = *(const uint32_t *)(pg + lut_row[x]);
                            uint32_t a = (c >> 24) & 0xFFu;
                            a = (a >= 0x80u) ? 255u : (a << 1);
                            if (a < mina) mina = a;
                            if (a > maxa) maxa = a;
                            dr[x] = (c & 0x00FFFFFFu) | (a << 24);
                        }
                    } else {
                        for (uint32_t x = 0; x < chunk; x++) {
                            uint32_t c = *(const uint32_t *)(g_vram + ((pbase + lut_row[x]) & 0x3FFFFCu));
                            uint32_t a = (c >> 24) & 0xFFu;
                            a = (a >= 0x80u) ? 255u : (a << 1);
                            if (a < mina) mina = a;
                            if (a > maxa) maxa = a;
                            dr[x] = (c & 0x00FFFFFFu) | (a << 24);
                        }
                    }
                }
            }
        } else {
            uint32_t mw = (uint32_t)(full_w - 1), mh = (uint32_t)(full_h - 1);
            for (uint32_t ty = 0; ty < (uint32_t)th; ty++) {
                uint32_t sy = rgn_key ? ((use_rgn_v ? ((ty & minv) | maxv) : ty) & mh) : ty;
                for (uint32_t tx = 0; tx < (uint32_t)tw; tx++) {
                    uint32_t sx = rgn_key ? ((use_rgn_u ? ((tx & minu) | maxu) : tx) & mw) : tx;
                    uint32_t c = 0xFFFFFFFFu;
                    if (g_tpsm == 0x00) memcpy(&c, g_vram + addr32(g_tbp0, g_tbw, sx, sy), 4);
                    else if (g_tpsm == 0x02) { uint16_t v16; memcpy(&v16, g_vram + addr16(g_tbp0, g_tbw, sx, sy), 2); c = rgba16_to_32(v16); }
                    uint32_t a = (c >> 24) & 0xFFu;
                    a = (a >= 0x80u) ? 255u : (a << 1);
                    if (a < mina) mina = a;
                    if (a > maxa) maxa = a;
                    s_tex_tmp[ty * (uint32_t)tw + tx] = (c & 0x00FFFFFFu) | (a << 24);
                }
            }
        }
        e->has_trans = (uint8_t)(mina < 240u); e->min_a = (uint8_t)mina; e->max_a = (uint8_t)maxa;
        s_last_tex_trans = e->has_trans; s_last_min_a = e->min_a; s_last_max_a = e->max_a;
        gxv_tex_update(e->tex, s_tex_tmp, (unsigned)tw * 4u);
    }
tex_done:
    e->tbp0 = g_tbp0; e->tbw = g_tbw; e->tpsm = g_tpsm; e->tw = g_tw; e->th = g_th;
    e->cbp = g_cbp; e->cpsm = g_cpsm; e->csa = g_csa; e->tgen = tgen; e->cgen = cgen;
    e->thash = thash; e->chash = chash; e->rgn_key = rgn_key;
    e->age = ++s_vtex_age; e->frame = cur_fno;
    e->created_frame = cur_fno; e->created_mode = (uint8_t)(direct_src ? direct_mode : 0); e->clut_swaps = 0;
    s_last_born_f = e->created_frame; s_last_born_m = e->created_mode; s_last_born_cs = 0;
    if (thash) seen_thash_add(thash); s_last_tex_src = 9;
    vtex_cache_store(e->tex, e->has_trans, e->min_a, e->max_a, &e->frame);
    PROF_ADD(s_us_tex, t0);
    return e->tex;
}
#endif

#ifndef HLE_HOST
static GxvVert s_b3d[4096];
static unsigned s_b3d_n;
static GxvState s_b3d_st;
static void j3d_flush(void);
static inline void b3d_flush(void) {
    if (s_b3d_n) {
        s_draws_3d++;
        gxv_draw(GXV_TRIANGLES, s_b3d, s_b3d_n, &s_b3d_st);
        s_b3d_n = 0;
    }
}
static GxvVert s_ink[4096];
static unsigned s_ink_n;
static GxvState s_ink_st;
static inline void ink_flush(void) {
    if (s_ink_n) {
        gxv_draw(GXV_TRIANGLES, s_ink, s_ink_n, &s_ink_st);
        s_ink_n = 0;
    }
}
#endif
#ifndef HLE_HOST
static inline uint32_t ps2_apply_alpha1(GxvState *st, int blend) {
    if (!blend) { st->blend = 0; st->src = GXV_BLEND_SRCALPHA; st->dst = GXV_BLEND_INVSRCALPHA; return 0xFFFFFFFFu; }
    uint32_t B = (uint32_t)((g_alpha1 >> 2) & 3u);
    uint32_t C = (uint32_t)((g_alpha1 >> 4) & 3u);
    uint32_t D = (uint32_t)((g_alpha1 >> 6) & 3u);
    st->blend = 1;
    st->src = GXV_BLEND_SRCALPHA;
    st->dst = (B == 2u && D == 1u) ? GXV_BLEND_ONE : GXV_BLEND_INVSRCALPHA;
    if (C == 2u) {
        uint32_t fa = (uint32_t)((g_alpha1 >> 32) & 0xFFu);
        return (fa >= 0x80u) ? 255u : (fa << 1);
    }
    return 0xFFFFFFFFu;
}
#endif
static void draw_tri(float x0, float y0, float u0, float v0, float c0[4],
                     float x1, float y1, float u1, float v1, float c1[4],
                     float x2, float y2, float u2, float v2, float c2[4],
                     int textured, int blend) {
#ifndef HLE_HOST
    if (s_gxv_ready) {
        GxvVert gv[3] = {
            {x0, y0, 0.5f, 1.f, vita_pack_rgba(c0), u0, v0, 1.f},
            {x1, y1, 0.5f, 1.f, vita_pack_rgba(c1), u1, v1, 1.f},
            {x2, y2, 0.5f, 1.f, vita_pack_rgba(c2), u2, v2, 1.f},
        };
        GxvState st; memset(&st, 0, sizeof(st));
        st.tex = textured ? vita_get_tex() : 0;
        st.linear = ((g_tex1 >> 5) & 1u) ? 1 : 0;
        st.addr_u = ((g_clamp1 & 3u) == 0u || (g_clamp1 & 3u) == 3u) ? GXV_ADDR_WRAP : GXV_ADDR_CLAMP;
        st.addr_v = (((g_clamp1 >> 2) & 3u) == 0u || ((g_clamp1 >> 2) & 3u) == 3u) ? GXV_ADDR_WRAP : GXV_ADDR_CLAMP;
        uint32_t fix_a = ps2_apply_alpha1(&st, blend);
        if (fix_a != 0xFFFFFFFFu) {
            if (fix_a == 0u && ((g_alpha1 >> 6) & 3u) == 1u) return;
            for (int _k = 0; _k < 3; _k++) gv[_k].rgba = (gv[_k].rgba & 0x00FFFFFFu) | (fix_a << 24);
        }
        st.atest = GXV_AT_ALWAYS;
        st.zfunc = GXV_Z_OFF; st.zwrite = 0;
        st.space = GXV_SPACE_GUEST; st.cull = GXV_CULL_NONE; st.color_write = 1;
        j3d_flush(); b3d_flush(); ink_flush();
        gxv_draw(GXV_TRIANGLES, gv, 3, &st);
        return;
    }
#endif

    int minx = (int)floorf(fminf(x0, fminf(x1, x2)));
    int maxx = (int)ceilf (fmaxf(x0, fmaxf(x1, x2)));
    int miny = (int)floorf(fminf(y0, fminf(y1, y2)));
    int maxy = (int)ceilf (fmaxf(y0, fmaxf(y1, y2)));
    int bwpx = (int)((g_fbw ? g_fbw : 8) * 64);
    if (minx < 0) minx = 0; if (maxx >= bwpx) maxx = bwpx - 1;
    if (miny < 0) miny = 0; if (maxy > 511) maxy = 511;
    float area = (x1 - x0) * (y2 - y0) - (y1 - y0) * (x2 - x0);
    if (fabsf(area) < 0.001f) return;
    float inv = 1.0f / area;
    for (int y = miny; y <= maxy; y++) {
        float py = y + 0.5f;
        for (int x = minx; x <= maxx; x++) {
            float px = x + 0.5f;
            float w0 = ((x1 - px) * (y2 - py) - (y1 - py) * (x2 - px)) * inv;
            float w1 = ((x2 - px) * (y0 - py) - (y2 - py) * (x0 - px)) * inv;
            float w2 = 1.0f - w0 - w1;
            if (w0 < -0.001f || w1 < -0.001f || w2 < -0.001f) continue;
            float cr = (c0[0]*w0 + c1[0]*w1 + c2[0]*w2);
            float cg = (c0[1]*w0 + c1[1]*w1 + c2[1]*w2);
            float cb = (c0[2]*w0 + c1[2]*w1 + c2[2]*w2);
            float ca = (c0[3]*w0 + c1[3]*w1 + c2[3]*w2);
            uint32_t r, g, b, a;
            if (textured) {
                uint32_t tc = sample_tex(u0*w0 + u1*w1 + u2*w2, v0*w0 + v1*w1 + v2*w2);
                r = (uint32_t)(((tc & 0xFF) * cr) / 128.0f);
                g = (uint32_t)((((tc >> 8) & 0xFF) * cg) / 128.0f);
                b = (uint32_t)((((tc >> 16) & 0xFF) * cb) / 128.0f);
                a = (uint32_t)((((tc >> 24) & 0xFF) * ca) / 128.0f);
            } else {
                r = (uint32_t)(cr * 2.0f); g = (uint32_t)(cg * 2.0f); b = (uint32_t)(cb * 2.0f); a = (uint32_t)ca;
            }
            if (r > 255) r = 255; if (g > 255) g = 255; if (b > 255) b = 255;
            if (blend) {
                if (a > 128) a = 128;
                uint32_t va = addr32(g_fbp, g_fbw ? g_fbw : 8, x, y); uint32_t dst; memcpy(&dst, g_vram + va, 4);
                uint32_t dr = dst & 0xFF, dg = (dst >> 8) & 0xFF, db = (dst >> 16) & 0xFF;
                uint32_t A = g_alpha1 & 3u, B = (g_alpha1 >> 2) & 3u, C = (g_alpha1 >> 4) & 3u, D = (g_alpha1 >> 6) & 3u;
                uint32_t fa = (C == 2) ? (uint32_t)((g_alpha1 >> 32) & 0xFFu) : a;
                if (fa > 128) fa = 128;
                if (A == 0 && B == 2 && D == 1) {
                    r = dr + ((r * fa) >> 7); g = dg + ((g * fa) >> 7); b = db + ((b * fa) >> 7);
                    if (r > 255) r = 255; if (g > 255) g = 255; if (b > 255) b = 255;
                } else {
                    r = (r * fa + dr * (128 - fa)) >> 7;
                    g = (g * fa + dg * (128 - fa)) >> 7;
                    b = (b * fa + db * (128 - fa)) >> 7;
                }
            }
            { uint32_t outp = r | (g << 8) | (b << 16) | ((a > 128 ? 128 : a) << 24); memcpy(g_vram + addr32(g_fbp, g_fbw ? g_fbw : 8, x, y), &outp, 4); }
        }
    }
}

extern volatile int g_vita_turbo;
volatile int g_voronoi_fast = 0;
volatile int g_auto_load_turbo = 0;
extern volatile uint64_t g_last_disc_read_frame;
extern volatile uint32_t g_vita_resume_gen;
static uint32_t s_frm_voronoi_skip = 0, s_frm_3d_prev = 0, s_frm_2d_prev = 0;
static int s_voronoi_tex = 0, s_voronoi_captured = 0, s_voronoi_log = 0, s_had_3d_prev = 0;
static inline float mpg47_z(float pz) {
    if (pz <= 0.0f) return 0.5f;
    float z = pz * (1.0f / 65535.0f);
    return (z > 1.0f) ? 1.0f : z;
}
static int s_shot_wire_pend = 0, s_shot_dbg_cnt = 0;
static void exec_mpg47(void) {
#ifndef HLE_HOST
    if (__builtin_expect(g_vita_turbo, 0) && (g_frame_no & 3u) != 0u) return;
#endif
    if (g_fbp == 0 || g_fbp == 0xe00u) g_draw_fbp = g_fbp;
    if (g_fbp == 0x3a60u || g_tbp0 == 0x3a60u) return;
    if (!((g_vu_giftag_lo >> 51) & 1) && g_vu_verts[2][0] == 0.0f && g_vu_verts[2][1] == 0.0f && g_vu_verts[2][2] == 0.0f && g_vu_verts[2][3] >= 250.0f) return;
    
    uint32_t nverts = g_vu_vcount / 4;
    if (nverts < 3) return;
    uint32_t prim = (uint32_t)((g_vu_giftag_lo >> 47) & 0x7FFu);
    int ptype = prim & 7, textured = (prim >> 4) & 1, blend = (prim >> 6) & 1;
    float sc = g_vu_const[2][0];
    if (sc <= 0.0f) sc = 0.5f;
    /* PS2 GS textured MODULATE divides RGB by 128 (so vcol=128 is 100% brightness), and DECAL ignores vcol RGB */
    float rgb_sc = textured ? (sc * 2.0f) : sc;
    int decal_rgb = (textured && g_tfx == 1u);
#ifndef HLE_HOST
    if (s_gxv_ready) {
        if (g_fbp != 0 && g_fbp != 0xe00u) { mark_offscreen_fbp(g_fbp); s_skip_fbp++; return; }
        int use_voronoi_tex = 0;
        if (textured && (g_tbp0 == 0 || g_tbp0 == 0xe00u || g_tbp0 == g_fbp || is_offscreen_tbp(g_tbp0))) {
            if (__builtin_expect(s_shot_wire_pend, 0) && s_shot_dbg_cnt < 96 &&
                !(textured && (g_tbp0 == 0x2300u || g_tbp0 == 0x2440u || g_tbp0 == 0x2680u))) {
                s_shot_dbg_cnt++;
                LOG("SHOT_2D_SKIP_OFFTEX f=%d tbp=0x%x fbp=0x%x zbp=0x%x bl=%d a1=0x%llx nv=%u\n",
                    g_frame_no, g_tbp0, g_fbp, g_zbp, blend, (unsigned long long)g_alpha1, nverts);
            }
            s_skip_offtex++; return;
        }
        static GxvVert gv2[1024];
        unsigned nv = 0, adc_skips = 0;
        if (ptype == 1 || ptype == 2) {
            uint32_t step = (ptype == 1) ? 2u : 1u;
            for (uint32_t i = 0; i + 1 < nverts && nv + 6 <= 1024; i += step) {
                float *p0 = g_vu_verts[i*4], *t0 = g_vu_verts[i*4+1], *c0 = g_vu_verts[i*4+2];
                float *p1 = g_vu_verts[(i+1)*4], *t1 = g_vu_verts[(i+1)*4+1], *c1 = g_vu_verts[(i+1)*4+2];
                uint32_t w0, w1; memcpy(&w0, &p0[3], 4); memcpy(&w1, &p1[3], 4);
                if (w1 & 0x8000u) continue;
                float dx = p1[0] - p0[0], dy = p1[1] - p0[1];
                float len = sqrtf(dx*dx + dy*dy);
                if (len < 1e-4f) continue;
                /* Skip Victory-screen pt=1 untextured fullscreen diagonal artifact (0,448)-(512,0) */
                if (ptype == 1 && !textured && fabsf(dx) > 400.0f && fabsf(dy) > 400.0f) continue;
                float nx = -dy * (0.75f / len), ny = dx * (0.75f / len);
                float k0[4] = { decal_rgb ? 128.0f : c0[0]*rgb_sc, decal_rgb ? 128.0f : c0[1]*rgb_sc, decal_rgb ? 128.0f : c0[2]*rgb_sc, c0[3]*sc };
                float k1[4] = { decal_rgb ? 128.0f : c1[0]*rgb_sc, decal_rgb ? 128.0f : c1[1]*rgb_sc, decal_rgb ? 128.0f : c1[2]*rgb_sc, c1[3]*sc };
                uint32_t col0 = vita_pack_rgba(k0), col1 = vita_pack_rgba(k1);
                float z0 = mpg47_z(p0[2]), z1 = mpg47_z(p1[2]);
                GxvVert a = {p0[0]+nx, p0[1]+ny, z0, 1.f, col0, t0[0], t0[1], 1.f};
                GxvVert b = {p0[0]-nx, p0[1]-ny, z0, 1.f, col0, t0[0], t0[1], 1.f};
                GxvVert c_ = {p1[0]+nx, p1[1]+ny, z1, 1.f, col1, t1[0], t1[1], 1.f};
                GxvVert d_ = {p1[0]-nx, p1[1]-ny, z1, 1.f, col1, t1[0], t1[1], 1.f};
                gv2[nv++] = a; gv2[nv++] = b; gv2[nv++] = c_;
                gv2[nv++] = b; gv2[nv++] = d_; gv2[nv++] = c_;
            }
        } else if (ptype == 6) {
            for (uint32_t i = 0; i + 1 < nverts && nv + 6 <= 1024; i += 2) {
                float *p0 = g_vu_verts[i*4], *t0 = g_vu_verts[i*4+1];
                float *p1 = g_vu_verts[(i+1)*4], *t1 = g_vu_verts[(i+1)*4+1], *c1 = g_vu_verts[(i+1)*4+2];
                float k1[4] = { decal_rgb ? 128.0f : c1[0]*rgb_sc, decal_rgb ? 128.0f : c1[1]*rgb_sc, decal_rgb ? 128.0f : c1[2]*rgb_sc, c1[3]*sc };
                uint32_t col = vita_pack_rgba(k1);
                float z1 = mpg47_z(p1[2]);
                GxvVert a = {p0[0], p0[1], z1, 1.f, col, t0[0], t0[1], 1.f};
                GxvVert b = {p1[0], p0[1], z1, 1.f, col, t1[0], t0[1], 1.f};
                GxvVert c_ = {p0[0], p1[1], z1, 1.f, col, t0[0], t1[1], 1.f};
                GxvVert d_ = {p1[0], p1[1], z1, 1.f, col, t1[0], t1[1], 1.f};
                gv2[nv++] = a; gv2[nv++] = b; gv2[nv++] = c_;
                gv2[nv++] = b; gv2[nv++] = d_; gv2[nv++] = c_;
            }
        } else {
#if TOA_WAVE30_MPG47_FAST_VERT
            if (ptype == 4) {
                GxvVert v0, v1;
                { float *p0 = g_vu_verts[0], *t0 = g_vu_verts[1], *c0 = g_vu_verts[2];
                  float k0[4] = { decal_rgb ? 128.0f : c0[0]*rgb_sc, decal_rgb ? 128.0f : c0[1]*rgb_sc, decal_rgb ? 128.0f : c0[2]*rgb_sc, c0[3]*sc };
                  v0 = (GxvVert){p0[0], p0[1], mpg47_z(p0[2]), 1.f, vita_pack_rgba(k0), t0[0], t0[1], 1.f}; }
                { float *p1 = g_vu_verts[4], *t1 = g_vu_verts[5], *c1 = g_vu_verts[6];
                  float k1[4] = { decal_rgb ? 128.0f : c1[0]*rgb_sc, decal_rgb ? 128.0f : c1[1]*rgb_sc, decal_rgb ? 128.0f : c1[2]*rgb_sc, c1[3]*sc };
                  v1 = (GxvVert){p1[0], p1[1], mpg47_z(p1[2]), 1.f, vita_pack_rgba(k1), t1[0], t1[1], 1.f}; }
                for (uint32_t i = 2; i < nverts && nv + 3 <= 1024; i++) {
                    float *p2 = g_vu_verts[i*4], *t2 = g_vu_verts[i*4+1], *c2 = g_vu_verts[i*4+2];
                    float k2[4] = { decal_rgb ? 128.0f : c2[0]*rgb_sc, decal_rgb ? 128.0f : c2[1]*rgb_sc, decal_rgb ? 128.0f : c2[2]*rgb_sc, c2[3]*sc };
                    GxvVert v2 = {p2[0], p2[1], mpg47_z(p2[2]), 1.f, vita_pack_rgba(k2), t2[0], t2[1], 1.f};
                    uint32_t w2; memcpy(&w2, &p2[3], 4);
                    if (!(w2 & 0x8000u)) {
                        gv2[nv++] = v0; gv2[nv++] = v1; gv2[nv++] = v2;
                    } else {
                        adc_skips++;
                    }
                    v0 = v1; v1 = v2;
                }
            } else
#endif
            for (uint32_t i = 0; i + 2 < nverts && nv + 3 <= 1024; ) {
                uint32_t i0, i1, i2;
                if (ptype == 3 || (ptype == 5 && (nverts % 3u) == 0u)) { i0 = i; i1 = i + 1; i2 = i + 2; i += 3; }
                else if (ptype == 4) { i0 = i; i1 = i + 1; i2 = i + 2; i += 1; }
                else { i0 = 0; i1 = i + 1; i2 = i + 2; i += 1; }
                float *p0 = g_vu_verts[i0*4], *t0 = g_vu_verts[i0*4+1], *c0 = g_vu_verts[i0*4+2];
                float *p1 = g_vu_verts[i1*4], *t1 = g_vu_verts[i1*4+1], *c1 = g_vu_verts[i1*4+2];
                float *p2 = g_vu_verts[i2*4], *t2 = g_vu_verts[i2*4+1], *c2 = g_vu_verts[i2*4+2];
                if (ptype == 4) {
                    uint32_t w2; memcpy(&w2, &p2[3], 4);
                    if (w2 & 0x8000u) { adc_skips++; continue; }
                }
                float k0[4] = { decal_rgb ? 128.0f : c0[0]*rgb_sc, decal_rgb ? 128.0f : c0[1]*rgb_sc, decal_rgb ? 128.0f : c0[2]*rgb_sc, c0[3]*sc };
                float k1[4] = { decal_rgb ? 128.0f : c1[0]*rgb_sc, decal_rgb ? 128.0f : c1[1]*rgb_sc, decal_rgb ? 128.0f : c1[2]*rgb_sc, c1[3]*sc };
                float k2[4] = { decal_rgb ? 128.0f : c2[0]*rgb_sc, decal_rgb ? 128.0f : c2[1]*rgb_sc, decal_rgb ? 128.0f : c2[2]*rgb_sc, c2[3]*sc };
                gv2[nv++] = (GxvVert){p0[0], p0[1], mpg47_z(p0[2]), 1.f, vita_pack_rgba(k0), t0[0], t0[1], 1.f};
                gv2[nv++] = (GxvVert){p1[0], p1[1], mpg47_z(p1[2]), 1.f, vita_pack_rgba(k1), t1[0], t1[1], 1.f};
                gv2[nv++] = (GxvVert){p2[0], p2[1], mpg47_z(p2[2]), 1.f, vita_pack_rgba(k2), t2[0], t2[1], 1.f};
            }
        }
        if (nv) {
            /* Bind captured 3D framebuffer ONLY for battle-start Voronoi glass shards (tbp=0x3c60, tpsm=0x00, a1=0xa) */
            if (textured && g_tpsm == 0x00u && !is_host_ct32_page(g_tbp0)) {
                if (g_alpha1 == 0xau && s_voronoi_captured && s_voronoi_tex > 0) {
                    use_voronoi_tex = 1;
                } else {
                    s_skip_offtex++; return;
                }
            }
            GxvState st; memset(&st, 0, sizeof(st));
            if (use_voronoi_tex) {
                st.tex = s_voronoi_tex;
                s_last_tex_trans = 0;
                st.linear = 1;
                st.addr_u = GXV_ADDR_CLAMP; st.addr_v = GXV_ADDR_CLAMP;
                if (s_voronoi_log < 6) {
                    s_voronoi_log++;
                    LOG("VORONOI_2D f=%d pt=%d tbp=0x%x tpsm=0x%x tw=%u th=%u nv=%u uv0=(%.3f,%.3f) c0=0x%08x a1=0x%llx t1=0x%llx\n",
                        g_frame_no, ptype, g_tbp0, g_tpsm, g_tw, g_th, nv, gv2[0].u, gv2[0].v, gv2[0].rgba,
                        (unsigned long long)g_alpha1, (unsigned long long)g_test1);
                }
            } else {
                st.tex = textured ? vita_get_tex() : 0;
                if (textured && (s_last_uv_su != 1.0f || s_last_uv_sv != 1.0f)) {
                    float su = s_last_uv_su, sv = s_last_uv_sv;
                    for (unsigned k = 0; k < nv; k++) { gv2[k].u *= su; gv2[k].v *= sv; }
                }
                st.linear = 0;
                st.addr_u = ((g_clamp1 & 3u) == 0u || (g_clamp1 & 3u) == 3u) ? GXV_ADDR_WRAP : GXV_ADDR_CLAMP;
                st.addr_v = (((g_clamp1 >> 2) & 3u) == 0u || ((g_clamp1 >> 2) & 3u) == 3u) ? GXV_ADDR_WRAP : GXV_ADDR_CLAMP;
            }
            uint32_t fix_a = ps2_apply_alpha1(&st, blend);
            if (fix_a != 0xFFFFFFFFu) {
                if (fix_a == 0u && ((g_alpha1 >> 6) & 3u) == 1u) return;
                for (unsigned _k = 0; _k < nv; _k++) gv2[_k].rgba = (gv2[_k].rgba & 0x00FFFFFFu) | (fix_a << 24);
            }
            st.atest = GXV_AT_ALWAYS;
            st.zfunc = GXV_Z_OFF; st.zwrite = 0;
            st.space = GXV_SPACE_GUEST; st.cull = GXV_CULL_NONE; st.color_write = 1;
            uint32_t ate = (uint32_t)(g_test1 & 1u);
            uint32_t atst = (uint32_t)((g_test1 >> 1) & 7u);
            uint32_t aref = (uint32_t)((g_test1 >> 4) & 0xFFu);
            uint32_t afail = (uint32_t)((g_test1 >> 12) & 3u);
            uint32_t zte = (uint32_t)((g_test1 >> 16) & 1u);
            uint32_t ztst = (uint32_t)((g_test1 >> 17) & 3u);
            int rgb_masked = ((g_fbmsk & 0x00FFFFFFu) == 0x00FFFFFFu);
            int zb_only = 0;
            /* PS2 GS TEST_1: ATE=1 && ATST=0 (NEVER): AFAIL=0 (KEEP) writes nothing; AFAIL=2 (ZB_ONLY) writes Z only (e.g. minimap Z-clear) */
            if (ate && atst == 0u) {
                if (afail == 0u) rgb_masked = 1;
                else if (afail == 2u) {
                    if (!g_zmsk) { zb_only = 1; st.color_write = 0; st.zwrite = 1; st.zfunc = GXV_Z_OFF; st.atest = GXV_AT_ALWAYS; }
                    else rgb_masked = 1;
                }
            } else if (textured && ate && atst == 4u && aref == 0u && afail == 0u && zte && ztst == 1u && !g_zmsk) {
                /* Circular minimap Z-mask (t1=0x30009): write Z=11000 only where mask texture alpha == 0 (outside circle) */
                st.atest = GXV_AT_EQUAL; st.aref = 0; st.zfunc = GXV_Z_OFF; st.zwrite = 1; st.color_write = 0;
            } else {
                if (zte && (ztst == 2u || ztst == 3u)) {
                    /* Z-clipped 2D draw (e.g. square minimap & red dot t1=0x5101b): GEQUAL/GREATER clips pixels outside circular mask */
                    st.zfunc = (ztst == 3u) ? GXV_Z_GREATER : GXV_Z_GEQUAL; st.zwrite = 0;
                }
#if TOA_WAVE32_2D_ATEST
                if (textured && !blend && ate && afail == 0u && atst != 1u && s_last_tex_trans) {
                    static const uint8_t amap[8] = {
                        GXV_AT_NEVER, GXV_AT_ALWAYS, GXV_AT_LESS, GXV_AT_LEQUAL,
                        GXV_AT_EQUAL, GXV_AT_GEQUAL, GXV_AT_GREATER, GXV_AT_NOTEQUAL
                    };
                    st.atest = amap[atst];
                    st.aref = (uint8_t)((aref >= 0x80u) ? 255u : (aref << 1));
                }
#endif
            }
            {
                float _x0 = gv2[0].x, _x1 = gv2[0].x, _y0 = gv2[0].y, _y1 = gv2[0].y;
                for (unsigned _k = 1; _k < nv; _k++) {
                    if (gv2[_k].x < _x0) _x0 = gv2[_k].x; if (gv2[_k].x > _x1) _x1 = gv2[_k].x;
                    if (gv2[_k].y < _y0) _y0 = gv2[_k].y; if (gv2[_k].y > _y1) _y1 = gv2[_k].y;
                }
                float _dx = _x1 - _x0, _dy = _y1 - _y0;
                if (!textured && !rgb_masked && !zb_only && _dx > 400.0f && _dy > 400.0f) {
                    uint32_t _c = gv2[0].rgba;
                    /* Skip redundant 4.5s post-battle white overlay while 3D overworld is already live */
                    if (g_alpha1 == 0x9u && (_c & 0x00FFFFFFu) == 0x00FFFFFFu && (s_draws_3d > s_frm_3d_prev)) {
                        return;
                    }
                    /* Fast-forward battle-start Voronoi blank white backdrop (3d==0, a1=0xa, c0=0xffffffff) */
                    if (g_alpha1 == 0xau && _c == 0xFFFFFFFFu) {
                        s_frm_voronoi_skip++;
                    }
                    if ((_c & 0xFFu) >= 200u && ((_c >> 8) & 0xFFu) >= 200u && ((_c >> 16) & 0xFFu) >= 200u && ((_c >> 24) & 0xFFu) > 0u) {
                        static int s_wf_last = -100;
                        if (g_frame_no - s_wf_last >= 15 || g_frame_no < s_wf_last) {
                            s_wf_last = g_frame_no;
                            LOG("WHITE_FADE f=%d c0=0x%08x a1=0x%llx t1=0x%llx 3d=%u vskip=%u\n",
                                g_frame_no, _c, (unsigned long long)g_alpha1, (unsigned long long)g_test1,
                                s_draws_3d - s_frm_3d_prev, s_frm_voronoi_skip);
                        }
                    }
                }
                if (__builtin_expect(s_shot_wire_pend, 0) && s_shot_dbg_cnt < 96) {
                    if (!textured || ptype == 1 || ptype == 2 || _dx > 200.0f || _dy > 200.0f || (_x1 > 340.0f && _y1 > 260.0f)) {
                        s_shot_dbg_cnt++;
                        uint32_t _p0 = 0, _p1 = 0, _p15 = 0;
                        if (textured && (g_tpsm == 0x13u || g_tpsm == 0x14u)) {
                            int _is4 = (g_tpsm == 0x14u && g_csa == 0u);
                            _p0  = read_clut(g_cbp, g_cpsm, (0u  + g_csa * 16u) & 0xFFu, _is4);
                            _p1  = read_clut(g_cbp, g_cpsm, (1u  + g_csa * 16u) & 0xFFu, _is4);
                            _p15 = read_clut(g_cbp, g_cpsm, (15u + g_csa * 16u) & 0xFFu, _is4);
                        }
                        LOG("SHOT_2D f=%d pt=%d tex=%d bl=%d tbp=0x%x tpsm=0x%x cbp=0x%x cpsm=0x%x csa=%u tcc=%u texa=0x%llx p=%08x/%08x/%08x fbp=0x%x a1=0x%llx t1=0x%llx nv=%u c0=0x%08x z=%.4f zmsk=%d fbmsk=0x%x bb=(%.0f,%.0f)-(%.0f,%.0f) msk=%d\n",
                            g_frame_no, ptype, textured, blend, g_tbp0, g_tpsm, g_cbp, g_cpsm, g_csa, g_tcc,
                            (unsigned long long)g_texa, _p0, _p1, _p15, g_fbp,
                            (unsigned long long)g_alpha1, (unsigned long long)g_test1,
                            nv, gv2[0].rgba, g_vu_verts[0][2], g_zmsk, g_fbmsk, _x0, _y0, _x1, _y1, rgb_masked);
                    }
                }
            }
            if (!rgb_masked || zb_only) { j3d_flush(); b3d_flush(); ink_flush(); s_draws_2d++; gxv_draw(GXV_TRIANGLES, gv2, nv, &st); }
        }
        return;
    }
#endif
    for (uint32_t i = 0; i + 2 < nverts; ) {
        uint32_t i0, i1, i2;
        if (ptype == 3) { i0 = i; i1 = i + 1; i2 = i + 2; i += 3; }
        else if (ptype == 4) { i0 = i; i1 = i + 1; i2 = i + 2; i += 1; }
        else { i0 = 0; i1 = i + 1; i2 = i + 2; i += 1; }
        float *p0 = g_vu_verts[i0*4], *t0 = g_vu_verts[i0*4+1], *c0 = g_vu_verts[i0*4+2];
        float *p1 = g_vu_verts[i1*4], *t1 = g_vu_verts[i1*4+1], *c1 = g_vu_verts[i1*4+2];
        float *p2 = g_vu_verts[i2*4], *t2 = g_vu_verts[i2*4+1], *c2 = g_vu_verts[i2*4+2];
        float k0[4] = { c0[0]*sc, c0[1]*sc, c0[2]*sc, c0[3]*sc };
        float k1[4] = { c1[0]*sc, c1[1]*sc, c1[2]*sc, c1[3]*sc };
        float k2[4] = { c2[0]*sc, c2[1]*sc, c2[2]*sc, c2[3]*sc };
        draw_tri(p0[0], p0[1], t0[0], t0[1], k0,
                 p1[0], p1[1], t1[0], t1[1], k1,
                 p2[0], p2[1], t2[0], t2[1], k2, textured, blend);
    }
}

#ifndef HLE_HOST
static inline uint64_t fast_hash64(const uint8_t *p, uint32_t nb) {
#if TOA_WAVE23_FULL_TEX_HASH
    uint32_t h0 = 0x811C9DC5u ^ nb;
    uint32_t h1 = 0x9E3779B1u ^ (nb * 0x85EBCA77u);
    uint32_t h2 = 0xC2B2AE3Du ^ (nb * 0x27D4EB2Fu);
    uint32_t h3 = 0x165667B1u ^ (nb * 0x1B873593u);
    uint32_t i = 0;
    for (; i + 16u <= nb; i += 16u) {
        uint32_t v0, v1, v2, v3;
        memcpy(&v0, p + i, 4);
        memcpy(&v1, p + i + 4u, 4);
        memcpy(&v2, p + i + 8u, 4);
        memcpy(&v3, p + i + 12u, 4);
        h0 = (h0 ^ v0) * 0x9E3779B1u;
        h1 = (h1 ^ v1) * 0x85EBCA77u;
        h2 = (h2 ^ v2) * 0xC2B2AE3Du;
        h3 = (h3 ^ v3) * 0x27D4EB2Fu;
    }
    for (; i + 4u <= nb; i += 4u) {
        uint32_t v; memcpy(&v, p + i, 4);
        h0 = (h0 ^ v) * 0x9E3779B1u;
    }
    for (; i < nb; i++) {
        h1 = (h1 ^ p[i]) * 0x85EBCA77u;
    }
    uint32_t lo = (h0 ^ (h2 >> 13) ^ (h2 << 19)) * 0x85EBCA6Bu;
    uint32_t hi = (h1 ^ (h3 >> 15) ^ (h3 << 17)) * 0xC2B2AE35u;
    lo ^= lo >> 16; hi ^= hi >> 16;
    return (((uint64_t)hi << 32) | (uint64_t)lo) | 1ULL;
#else
    uint64_t h = 0xCBF29CE484222325ULL ^ nb;
    uint32_t step = (nb >= 32768u) ? 512u : (nb >= 4096u) ? 128u : 16u;
    uint32_t i = 0;
    for (; i + 8u <= nb; i += step) {
        uint64_t v; memcpy(&v, p + i, 8);
        h ^= v; h *= 0x9E3779B97F4A7C15ULL;
    }
    if (nb >= 8u) { uint64_t v; memcpy(&v, p + nb - 8u, 8); h ^= v; h *= 0x9E3779B97F4A7C15ULL; }
    return (h ^ (h >> 33)) | 1ULL;
#endif
}
#endif
#ifndef HLE_HOST
#define SUB_HASH_SETS 512u
#define SUB_HASH_WAYS 4u
#define SUB_HASH_SZ   (SUB_HASH_SETS * SUB_HASH_WAYS)
static uint64_t s_sub_key[SUB_HASH_SZ];
static uint64_t s_sub_hash[SUB_HASH_SZ];
static uint32_t s_sub_gen[SUB_HASH_SZ];
static uint32_t g_page_full_gen[512];
static uint8_t s_trx_buf[1048576];
static uint32_t s_trx_buf_len = 0, s_trx_buf_need = 0;
static int s_trx_buf_on = 0;
static uint32_t s_up_hit = 0, s_up_swz = 0, s_up_swz_kb = 0, s_up_tbuf_kb = 0, s_up_pend_kb = 0;
static uint32_t s_up_swz_fo = 0, s_up_swz_fr = 0, s_up_swz_fa = 0, s_up_swz_fs = 0, s_up_swz_dr = 0;
static uint64_t s_us_c2w = 0, s_us_emit = 0;
static uint32_t s_3d_jobs = 0, s_3d_culled = 0, s_3d_empty = 0, s_3d_skin = 0;
static uint32_t s_up_big_kb = 0, s_up_big_dbp = 0, s_up_big_dbw = 0, s_up_big_dpsm = 0;
static uint32_t s_up_big_dx = 0, s_up_big_dy = 0, s_up_big_rw = 0, s_up_big_rh = 0, s_up_big_nqw = 0;
#endif
#ifndef HLE_HOST
#if TOA_WAVE31_PEND_2048
#define PEND_UP_MAX    2048u
#elif TOA_WAVE12B_PEND_1024
#define PEND_UP_MAX    1024u
#else
#define PEND_UP_MAX    512u
#endif
#define PEND_BUF_BYTES (4u << 20)
static inline int in_hle_ram(const void *p, size_t nb) {
    uintptr_t a = (uintptr_t)p, lo = (uintptr_t)hle_ram;
    return (a >= lo && (a - lo) <= (32u << 20) - nb);
}
typedef struct {
    uint32_t dbp, dbw, dpsm, rrw, rrh, nb, off, nbytes;
    uint64_t hash;
    const uint8_t *ptr;
#if TOA_WAVE19_SAFE_ZC || TOA_WAVE26_DSRC_ORIG_PTR
    const uint8_t *zc_key;
#endif
#if TOA_WAVE32_PEND_SUBRECT
    uint32_t orig_dbp;
    uint16_t dsax, dsay;
#endif
#if TOA_WAVE33_DIRECT_HISTORY
    uint32_t gen;
#endif
    uint8_t  dead, is_clut;
} PendUp;
static PendUp   s_pend_up[PEND_UP_MAX];
static uint32_t s_pend_cnt = 0;
#if TOA_WAVE33_DIRECT_HISTORY
#define DIRECT_HIST_SZ 1024u
typedef struct {
    uint32_t dbp, nb, gen, dbw, dpsm, rrw, rrh, nbytes;
    const uint8_t *zc_key;
    uint64_t hash;
} DirectHistEnt;
static DirectHistEnt s_dhist[DIRECT_HIST_SZ];
static inline void direct_hist_record(const PendUp *u) {
#if TOA_WAVE19_SAFE_ZC || TOA_WAVE26_DSRC_ORIG_PTR
    if (!u->is_clut && u->zc_key && u->hash != 0ULL && u->nb > 0u) {
        DirectHistEnt *h = &s_dhist[(u->dbp >> 4) & (DIRECT_HIST_SZ - 1u)];
        h->dbp = u->dbp; h->nb = u->nb; h->gen = u->gen;
        h->dbw = u->dbw; h->dpsm = u->dpsm; h->rrw = u->rrw; h->rrh = u->rrh;
        h->nbytes = u->nbytes; h->zc_key = u->zc_key; h->hash = u->hash;
    }
#else
    (void)u;
#endif
}
#endif
static uint8_t *s_pend_buf = NULL;
static uint32_t s_pend_top = 0;
#if TOA_WAVE17_PEND_FAST
static uint64_t s_pend_page_mask[8];
#if TOA_WAVE25_PEND_REFCOUNT
static uint16_t s_pend_page_ref[512];
#endif
static uint32_t s_pend_live = 0;
static inline void pend_mask_set(uint32_t dbp, uint32_t nb) {
    uint32_t p0 = (dbp >> 5) & 511u;
    uint32_t p1 = (dbp + (nb ? nb - 1u : 0u)) >> 5;
    if (p1 >= 512u) p1 = 511u;
    for (uint32_t p = p0; p <= p1; p++) {
        s_pend_page_mask[p >> 6] |= (1ULL << (p & 63u));
#if TOA_WAVE25_PEND_REFCOUNT
        s_pend_page_ref[p]++;
#endif
    }
}
#if TOA_WAVE25_PEND_REFCOUNT
static inline void pend_mask_clr(uint32_t dbp, uint32_t nb) {
    uint32_t p0 = (dbp >> 5) & 511u;
    uint32_t p1 = (dbp + (nb ? nb - 1u : 0u)) >> 5;
    if (p1 >= 512u) p1 = 511u;
    for (uint32_t p = p0; p <= p1; p++) {
        if (s_pend_page_ref[p] > 0u && --s_pend_page_ref[p] == 0u)
            s_pend_page_mask[p >> 6] &= ~(1ULL << (p & 63u));
    }
}
#endif
static inline int pend_mask_test_range(uint32_t lo, uint32_t hi) {
    if (!s_pend_live) return 0;
    if (hi > 16384u) return 1;
    uint32_t p0 = (lo >> 5) & 511u;
    uint32_t p1 = ((hi > lo) ? (hi - 1u) : lo) >> 5;
    if (p1 >= 512u) p1 = 511u;
    uint32_t w0 = p0 >> 6, w1 = p1 >> 6;
    if (w0 == w1) {
        uint64_t m = (~0ULL << (p0 & 63u)) & (~0ULL >> (63u - (p1 & 63u)));
        return (s_pend_page_mask[w0] & m) != 0ULL;
    }
    if (s_pend_page_mask[w0] & (~0ULL << (p0 & 63u))) return 1;
    for (uint32_t w = w0 + 1u; w < w1; w++) if (s_pend_page_mask[w]) return 1;
    return (s_pend_page_mask[w1] & (~0ULL >> (63u - (p1 & 63u)))) != 0ULL;
}
static inline int pend_mask_test_blk(uint32_t bp) {
    if (!s_pend_live) return 0;
    uint32_t p = (bp >> 5) & 511u;
    return (s_pend_page_mask[p >> 6] & (1ULL << (p & 63u))) != 0ULL;
}
#endif

static void gs_swizzle_full(const uint8_t *p, uint32_t nbytes,
                            uint32_t dbp, uint32_t dbw, uint32_t dpsm,
                            uint32_t rrw, uint32_t rrh) {
    uint32_t trx_x = 0, trx_y = 0;
    if (dpsm == 0x00) {
        if (!s_p32_lut_ready) init_p32_page_lut();
        uint32_t bw = dbw ? dbw : 1u;
        uint32_t npix = nbytes >> 2;
        const uint32_t *src32 = (const uint32_t *)p;
        while (npix > 0u && trx_y < rrh) {
            uint32_t py_bw = (trx_y >> 5) * bw;
            const uint16_t *lut = s_p32_page_lut[trx_y & 31u];
            uint32_t row_rem = rrw - trx_x;
            uint32_t row_take = (npix < row_rem) ? npix : row_rem;
            uint32_t xx = trx_x, rem = row_take;
            while (rem > 0u) {
                uint32_t xoff = xx & 63u;
                uint32_t chunk = 64u - xoff;
                if (chunk > rem) chunk = rem;
                uint32_t pbase = ((dbp + ((py_bw + (xx >> 6)) << 5)) << 8) & 0x3FFFFCu;
                const uint16_t *lp = lut + xoff;
                if (pbase + 8192u <= 0x400000u) {
                    uint8_t *pg = g_vram + pbase;
                    for (uint32_t k = 0; k < chunk; k++) *(uint32_t *)(pg + lp[k]) = src32[k];
                } else {
                    for (uint32_t k = 0; k < chunk; k++) *(uint32_t *)(g_vram + ((pbase + lp[k]) & 0x3FFFFCu)) = src32[k];
                }
                src32 += chunk; xx += chunk; rem -= chunk;
            }
            npix -= row_take; trx_x += row_take;
            if (trx_x >= rrw) { trx_x = 0; trx_y++; }
        }
    } else if (dpsm == 0x02) {
#if TOA_WAVE12B_P16_LUT
        if (!s_p16_lut_ready) init_p16_page_lut();
        uint32_t bw = dbw ? dbw : 1u;
        uint32_t npix = nbytes >> 1;
        const uint16_t *src16 = (const uint16_t *)p;
        while (npix > 0u && trx_y < rrh) {
            uint32_t py_bw = (trx_y >> 6) * bw;
            const uint16_t *lut = s_p16_page_lut[trx_y & 63u];
            uint32_t row_rem = rrw - trx_x;
            uint32_t row_take = (npix < row_rem) ? npix : row_rem;
            uint32_t xx = trx_x, rem = row_take;
            while (rem > 0u) {
                uint32_t xoff = xx & 63u;
                uint32_t chunk = 64u - xoff;
                if (chunk > rem) chunk = rem;
                uint32_t pbase = ((dbp + ((py_bw + (xx >> 6)) << 5)) << 8) & 0x3FFFFEu;
                const uint16_t *lp = lut + xoff;
                if (pbase + 8192u <= 0x400000u) {
                    uint8_t *pg = g_vram + pbase;
                    for (uint32_t k = 0; k < chunk; k++) *(uint16_t *)(pg + lp[k]) = src16[k];
                } else {
                    for (uint32_t k = 0; k < chunk; k++) *(uint16_t *)(g_vram + ((pbase + lp[k]) & 0x3FFFFEu)) = src16[k];
                }
                src16 += chunk; xx += chunk; rem -= chunk;
            }
            npix -= row_take; trx_x += row_take;
            if (trx_x >= rrw) { trx_x = 0; trx_y++; }
        }
#else
        for (uint32_t b = 0; b + 2 <= nbytes; b += 2) {
            if (trx_y >= rrh) break;
            *(uint16_t *)(g_vram + addr16(dbp, dbw, trx_x, trx_y)) = *(const uint16_t *)(p + b);
            if (++trx_x >= rrw) { trx_x = 0; trx_y++; }
        }
#endif
    } else if (dpsm == 0x13) {
        if (!s_p8_lut_ready) init_p8_page_lut();
        uint32_t bwp = (dbw < 2u) ? 1u : (dbw >> 1);
        uint32_t npix = nbytes;
        const uint8_t *src8 = p;
        while (npix > 0u && trx_y < rrh) {
            uint32_t py_bwp = (trx_y >> 6) * bwp;
            const uint16_t *lut = s_p8_page_lut[trx_y & 63u];
            uint32_t row_rem = rrw - trx_x;
            uint32_t row_take = (npix < row_rem) ? npix : row_rem;
            uint32_t xx = trx_x, rem = row_take;
            while (rem > 0u) {
                uint32_t xoff = xx & 127u;
                uint32_t chunk = 128u - xoff;
                if (chunk > rem) chunk = rem;
                uint32_t pbase = ((dbp + ((py_bwp + (xx >> 7)) << 5)) << 8) & 0x3FFFFFu;
                const uint16_t *lp = lut + xoff;
                if (pbase + 8192u <= 0x400000u) {
                    uint8_t *pg = g_vram + pbase;
                    for (uint32_t k = 0; k < chunk; k++) pg[lp[k]] = src8[k];
                } else {
                    for (uint32_t k = 0; k < chunk; k++) g_vram[(pbase + lp[k]) & 0x3FFFFFu] = src8[k];
                }
                src8 += chunk; xx += chunk; rem -= chunk;
            }
            npix -= row_take; trx_x += row_take;
            if (trx_x >= rrw) { trx_x = 0; trx_y++; }
        }
    } else if (dpsm == 0x14) {
        if (!s_p4_lut_ready) init_p4_page_lut();
        uint32_t bwp = (dbw < 2u) ? 1u : (dbw >> 1);
        uint32_t npix = nbytes << 1;
        uint32_t src_idx = 0u;
        while (npix > 0u && trx_y < rrh) {
            uint32_t py_bwp = (trx_y >> 7) * bwp;
            const uint16_t *lut = s_p4_page_lut[trx_y & 127u];
            uint32_t row_rem = rrw - trx_x;
            uint32_t row_take = (npix < row_rem) ? npix : row_rem;
            uint32_t xx = trx_x, rem = row_take;
            while (rem > 0u) {
                uint32_t xoff = xx & 127u;
                uint32_t chunk = 128u - xoff;
                if (chunk > rem) chunk = rem;
                uint32_t pbase = ((dbp + ((py_bwp + (xx >> 7)) << 5)) << 8) & 0x3FFFFFu;
                const uint16_t *lp = lut + xoff;
                if (pbase + 8192u <= 0x400000u) {
                    uint8_t *pg = g_vram + pbase;
                    for (uint32_t k = 0; k < chunk; k++, src_idx++) {
                        uint8_t nib = (src_idx & 1u) ? (p[src_idx >> 1] >> 4) : (p[src_idx >> 1] & 0x0Fu);
                        uint16_t no = lp[k];
                        uint8_t *dst = pg + (no >> 1);
                        if (no & 1u) *dst = (*dst & 0x0Fu) | (uint8_t)(nib << 4);
                        else         *dst = (*dst & 0xF0u) | nib;
                    }
                } else {
                    for (uint32_t k = 0; k < chunk; k++, src_idx++) {
                        uint8_t nib = (src_idx & 1u) ? (p[src_idx >> 1] >> 4) : (p[src_idx >> 1] & 0x0Fu);
                        uint16_t no = lp[k];
                        uint8_t *dst = g_vram + ((pbase + (uint32_t)(no >> 1)) & 0x3FFFFFu);
                        if (no & 1u) *dst = (*dst & 0x0Fu) | (uint8_t)(nib << 4);
                        else         *dst = (*dst & 0xF0u) | nib;
                    }
                }
                xx += chunk; rem -= chunk;
            }
            npix -= row_take; trx_x += row_take;
            if (trx_x >= rrw) { trx_x = 0; trx_y++; }
        }
    }
}

#if TOA_WAVE32_PEND_SUBRECT
static void gs_swizzle_p32_subrect(const uint8_t *p, uint32_t nbytes,
                                   uint32_t dbp, uint32_t dbw,
                                   uint32_t dsax, uint32_t dsay,
                                   uint32_t rrw, uint32_t rrh) {
    if (!s_p32_lut_ready) init_p32_page_lut();
    uint32_t bw = dbw ? dbw : 1u;
    uint32_t npix = nbytes >> 2;
    const uint32_t *src32 = (const uint32_t *)p;
    uint32_t trx_x = 0, trx_y = 0;
    while (npix > 0u && trx_y < rrh) {
        uint32_t yy = dsay + trx_y;
        uint32_t py_bw = (yy >> 5) * bw;
        const uint16_t *lut = s_p32_page_lut[yy & 31u];
        uint32_t row_rem = rrw - trx_x;
        uint32_t row_take = (npix < row_rem) ? npix : row_rem;
        uint32_t xx = dsax + trx_x, rem = row_take;
        while (rem > 0u) {
            uint32_t xoff = xx & 63u;
            uint32_t chunk = 64u - xoff;
            if (chunk > rem) chunk = rem;
            uint32_t pbase = ((dbp + ((py_bw + (xx >> 6)) << 5)) << 8) & 0x3FFFFCu;
            const uint16_t *lp = lut + xoff;
            if (pbase + 8192u <= 0x400000u) {
                uint8_t *pg = g_vram + pbase;
                for (uint32_t k = 0; k < chunk; k++) *(uint32_t *)(pg + lp[k]) = src32[k];
            } else {
                for (uint32_t k = 0; k < chunk; k++) *(uint32_t *)(g_vram + ((pbase + lp[k]) & 0x3FFFFCu)) = src32[k];
            }
            src32 += chunk; xx += chunk; rem -= chunk;
        }
        npix -= row_take; trx_x += row_take;
        if (trx_x >= rrw) { trx_x = 0; trx_y++; }
    }
}
static inline void gs_swizzle_pend(const PendUp *u) {
#if TOA_WAVE33_DIRECT_HISTORY
    direct_hist_record(u);
#endif
    const uint8_t *src = u->ptr ? u->ptr : (s_pend_buf + u->off);
    if (u->is_clut == 2u) gs_swizzle_p32_subrect(src, u->nbytes, u->orig_dbp, u->dbw, u->dsax, u->dsay, u->rrw, u->rrh);
    else gs_swizzle_full(src, u->nbytes, u->dbp, u->dbw, u->dpsm, u->rrw, u->rrh);
}
#else
static inline void gs_swizzle_pend(const PendUp *u) {
#if TOA_WAVE33_DIRECT_HISTORY
    direct_hist_record(u);
#endif
    gs_swizzle_full(u->ptr ? u->ptr : (s_pend_buf + u->off), u->nbytes, u->dbp, u->dbw, u->dpsm, u->rrw, u->rrh);
}
#endif
static void flush_pending_uploads(void) {
    if (!s_pend_cnt) return;
    uint32_t cnt = s_pend_cnt;
    s_pend_cnt = 0;
#if TOA_WAVE17_PEND_FAST
    s_pend_live = 0;
    memset(s_pend_page_mask, 0, sizeof(s_pend_page_mask));
#if TOA_WAVE25_PEND_REFCOUNT
    memset(s_pend_page_ref, 0, sizeof(s_pend_page_ref));
#endif
#endif
    for (uint32_t i = 0; i < cnt; i++) {
        const PendUp *u = &s_pend_up[i];
        if (u->dead) continue;
        s_up_swz++; s_up_swz_fa++;
        s_up_swz_kb += (u->nbytes + 1023u) >> 10;
        gs_swizzle_pend(u);
    }
    s_pend_top = 0;
}

static void flush_pending_uploads_range(uint32_t lo, uint32_t hi) {
    if (!s_pend_cnt) return;
    if (hi > 16384u) { flush_pending_uploads(); return; }
#if TOA_WAVE17_PEND_FAST
    if (!pend_mask_test_range(lo, hi)) return;
#endif
#if TOA_WAVE23_PEND_ORDER_FIX
    static uint8_t mark[PEND_UP_MAX];
    uint32_t cnt = s_pend_cnt;
    uint32_t r_lo = lo, r_hi = hi;
    uint32_t any = 0u;
    uint32_t first_m = cnt, last_m = 0u;
    for (int i = (int)cnt - 1; i >= 0; i--) {
        const PendUp *u = &s_pend_up[i];
        if (!u->dead && u->dbp < r_hi && r_lo < u->dbp + u->nb) {
            mark[i] = 1u;
            if (!any) last_m = (uint32_t)i;
            first_m = (uint32_t)i;
            any = 1u;
            if (u->dbp < r_lo) r_lo = u->dbp;
            if (u->dbp + u->nb > r_hi) r_hi = u->dbp + u->nb;
        } else {
            mark[i] = 0u;
        }
    }
    if (!any) return;
    for (uint32_t i = first_m; i <= last_m; i++) {
        if (!mark[i]) continue;
        PendUp *u = &s_pend_up[i];
        u->dead = 1;
#if TOA_WAVE17_PEND_FAST
        if (s_pend_live > 0u) s_pend_live--;
#if TOA_WAVE25_PEND_REFCOUNT
        pend_mask_clr(u->dbp, u->nb);
#endif
#endif
        s_up_swz++; s_up_swz_fr++;
        s_up_swz_kb += (u->nbytes + 1023u) >> 10;
        gs_swizzle_pend(u);
    }
#else
    for (uint32_t i = 0; i < s_pend_cnt; i++) {
        PendUp *u = &s_pend_up[i];
        if (u->dead) continue;
        if (u->dbp < hi && lo < u->dbp + u->nb) {
            u->dead = 1;
#if TOA_WAVE17_PEND_FAST
            if (s_pend_live > 0u) s_pend_live--;
#if TOA_WAVE25_PEND_REFCOUNT
            pend_mask_clr(u->dbp, u->nb);
#endif
#endif
            s_up_swz++; s_up_swz_fr++;
            s_up_swz_kb += (u->nbytes + 1023u) >> 10;
            gs_swizzle_pend(u);
        }
    }
#endif
#if TOA_WAVE17_PEND_FAST && TOA_WAVE25_PEND_REFCOUNT
    if (s_pend_live == 0u) {
        s_pend_cnt = 0u;
        s_pend_top = 0u;
        memset(s_pend_page_mask, 0, sizeof(s_pend_page_mask));
        memset(s_pend_page_ref, 0, sizeof(s_pend_page_ref));
        return;
    }
#endif
    while (s_pend_cnt > 0u && s_pend_up[s_pend_cnt - 1u].dead) s_pend_cnt--;
    if (s_pend_cnt == 0u) {
        s_pend_top = 0u;
#if TOA_WAVE17_PEND_FAST
        s_pend_live = 0u;
        memset(s_pend_page_mask, 0, sizeof(s_pend_page_mask));
#if TOA_WAVE25_PEND_REFCOUNT
        memset(s_pend_page_ref, 0, sizeof(s_pend_page_ref));
#endif
#endif
    }
}

static void pend_upload_compact_ex(int compact_buf) {
    uint32_t dst_i = 0, dst_off = 0;
#if TOA_WAVE17_PEND_FAST
    memset(s_pend_page_mask, 0, sizeof(s_pend_page_mask));
#if TOA_WAVE25_PEND_REFCOUNT
    memset(s_pend_page_ref, 0, sizeof(s_pend_page_ref));
#endif
#endif
    for (uint32_t i = 0; i < s_pend_cnt; i++) {
        PendUp *u = &s_pend_up[i];
        if (u->dead) continue;
        if (compact_buf && !u->ptr) {
            uint32_t need = (u->nbytes + 15u) & ~15u;
            if (dst_off != u->off) memmove(s_pend_buf + dst_off, s_pend_buf + u->off, u->nbytes);
            u->off = dst_off;
            dst_off += need;
        }
        if (dst_i != i) s_pend_up[dst_i] = *u;
#if TOA_WAVE17_PEND_FAST
        pend_mask_set(u->dbp, u->nb);
#endif
        dst_i++;
    }
    s_pend_cnt = dst_i;
    if (compact_buf || dst_i == 0u) s_pend_top = dst_off;
#if TOA_WAVE17_PEND_FAST
    s_pend_live = dst_i;
#endif
}
static inline void pend_upload_compact(void) { pend_upload_compact_ex(1); }

#if TOA_WAVE17_PEND_FAST
static void pend_flush_oldest(uint32_t max_flush) {
    uint32_t flushed = 0;
    for (uint32_t i = 0; i < s_pend_cnt && flushed < max_flush; i++) {
        PendUp *u = &s_pend_up[i];
        if (u->dead) continue;
        u->dead = 1;
        if (s_pend_live > 0u) s_pend_live--;
#if TOA_WAVE25_PEND_REFCOUNT
        pend_mask_clr(u->dbp, u->nb);
#endif
        s_up_swz++; s_up_swz_fo++;
        s_up_swz_kb += (u->nbytes + 1023u) >> 10;
        gs_swizzle_pend(u);
        flushed++;
    }
    pend_upload_compact();
}
#if TOA_WAVE30_PEND_PARTIAL_EVICT
static void pend_flush_for_space(uint32_t need) {
    uint32_t target = need + (512u << 10);
    if (target > PEND_BUF_BYTES) target = need;
    uint32_t freed = 0u;
    for (uint32_t i = 0; i < s_pend_cnt && freed < target; i++) {
        PendUp *u = &s_pend_up[i];
        if (u->dead) continue;
        u->dead = 1;
        if (s_pend_live > 0u) s_pend_live--;
#if TOA_WAVE25_PEND_REFCOUNT
        pend_mask_clr(u->dbp, u->nb);
#endif
        if (!u->ptr) freed += (u->nbytes + 15u) & ~15u;
        s_up_swz++; s_up_swz_fs++;
        s_up_swz_kb += (u->nbytes + 1023u) >> 10;
        gs_swizzle_pend(u);
    }
    pend_upload_compact();
    if (s_pend_top + need > PEND_BUF_BYTES) flush_pending_uploads();
}
#endif
#endif
#if TOA_WAVE19_SAFE_ZC
static void pend_snapshot_zc(void) {
    if (!s_pend_cnt || !s_pend_buf) return;
    int any_zc = 0;
    for (uint32_t i = 0; i < s_pend_cnt; i++) {
        if (!s_pend_up[i].dead && s_pend_up[i].ptr) { any_zc = 1; break; }
    }
    if (!any_zc) return;
    for (uint32_t i = 0; i < s_pend_cnt; i++) {
        PendUp *u = &s_pend_up[i];
        if (u->dead || !u->ptr) continue;
        uint32_t need = (u->nbytes + 15u) & ~15u;
        if (s_pend_top + need > PEND_BUF_BYTES) {
            pend_upload_compact();
            if (s_pend_top + need > PEND_BUF_BYTES) {
#if TOA_WAVE17_PEND_FAST && TOA_WAVE30_PEND_PARTIAL_EVICT
                pend_flush_for_space(need);
                if (s_pend_top + need > PEND_BUF_BYTES) return;
#else
                flush_pending_uploads();
                return;
#endif
            }
            i = 0xFFFFFFFFu;
            continue;
        }
        u->off = s_pend_top;
        memcpy(s_pend_buf + u->off, u->ptr, u->nbytes);
        s_pend_top += need;
        u->ptr = NULL;
    }
}
#endif

static uint64_t pend_lookup_hash(uint32_t bp, uint32_t is_clut) {
#if TOA_WAVE17_PEND_FAST
    if (!pend_mask_test_blk(bp)) return 0ULL;
#endif
    for (int i = (int)s_pend_cnt - 1; i >= 0; i--) {
        const PendUp *u = &s_pend_up[i];
        if (u->dead) continue;
        if (u->dbp == bp && u->is_clut == (uint8_t)is_clut && u->hash != 0ULL) {
            return u->hash;
        }
        /* If a newer live upload overlaps bp, we cannot safely use an older hash */
        if (u->dbp <= bp && bp < u->dbp + u->nb) return 0ULL;
    }
    return 0ULL;
}

static uint32_t pend_get_cnt(void) { return s_pend_cnt; }
static void pend_debug_match(uint32_t bp, uint32_t span, uint32_t *odpsm, uint32_t *odbw, uint32_t *orrw, uint32_t *orrh) {
    uint32_t hi = bp + span;
    for (int i = (int)s_pend_cnt - 1; i >= 0; i--) {
        const PendUp *u = &s_pend_up[i];
        if (u->dead) continue;
        if (u->dbp < hi && bp < u->dbp + u->nb) {
            *odpsm = u->dpsm; *odbw = u->dbw; *orrw = u->rrw; *orrh = u->rrh;
            return;
        }
    }
}
static const uint8_t *pend_lookup_direct(uint32_t bp, uint32_t bw, uint32_t psm, uint32_t w, uint32_t h, uint32_t span, uint32_t min_bytes, int *out_mode, const uint8_t **out_zc_ptr, uint32_t *out_nbytes, uint64_t *out_hash, int *out_hist_only) {
    uint32_t hi = bp + span;
    if (out_mode) *out_mode = 0;
    if (out_zc_ptr) *out_zc_ptr = NULL;
    if (out_nbytes) *out_nbytes = 0u;
    if (out_hash) *out_hash = 0ULL;
    if (out_hist_only) *out_hist_only = 0;
#if TOA_WAVE17_PEND_FAST
    if (pend_mask_test_range(bp, hi))
#endif
    for (int i = (int)s_pend_cnt - 1; i >= 0; i--) {
        const PendUp *u = &s_pend_up[i];
        if (u->dead) continue;
        if (u->dbp < hi && bp < u->dbp + u->nb) {
            if (!u->is_clut && u->dbp == bp) {
#if TOA_WAVE19_SAFE_ZC || TOA_WAVE26_DSRC_ORIG_PTR
                const uint8_t *zck = u->zc_key;
#else
                const uint8_t *zck = u->ptr;
#endif
                if (u->dbw == bw && u->dpsm == psm && u->rrw == w && u->rrh == h && u->nbytes >= min_bytes) {
                    if (out_mode) *out_mode = 1;
                    if (out_zc_ptr) *out_zc_ptr = zck;
                    if (out_nbytes) *out_nbytes = u->nbytes;
                    if (out_hash) *out_hash = u->hash;
                    return u->ptr ? u->ptr : (s_pend_buf + u->off);
                }
#if TOA_WAVE12B_SWZ_DIRECT
                uint32_t bwp = (bw < 2u) ? 1u : (bw >> 1);
                uint32_t ubw = u->dbw ? u->dbw : 1u;
#if TOA_WAVE19_SAFE_ZC
                int bwp_ok = (bwp >= (w >> 7));
#else
                int bwp_ok = 1;
#endif
#if TOA_WAVE13_SUBPAGE_SWZ
                if (psm == 0x13u && u->dpsm == 0x00u && ubw == bwp && bwp_ok &&
                    w >= 16u && h >= 16u && (w & 15u) == 0u && (h & 15u) == 0u &&
                    (w <= 128u || (w & 127u) == 0u) && (h <= 64u || (h & 63u) == 0u) &&
                    u->rrw == (w >> 1) && u->rrh == (h >> 1) && u->nbytes >= min_bytes) {
                    if (out_mode) *out_mode = 2;
                    if (out_zc_ptr) *out_zc_ptr = zck;
                    if (out_nbytes) *out_nbytes = u->nbytes;
                    if (out_hash) *out_hash = u->hash;
                    return u->ptr ? u->ptr : (s_pend_buf + u->off);
                }
                if (psm == 0x14u && u->dpsm == 0x02u && ubw == bwp && bwp_ok &&
                    w >= 32u && h >= 16u && (w & 31u) == 0u && (h & 15u) == 0u &&
                    (w <= 128u || (w & 127u) == 0u) && (h <= 128u || (h & 127u) == 0u) &&
                    u->rrw == (w >> 1) && u->rrh == (h >> 1) && u->nbytes >= min_bytes) {
                    if (out_mode) *out_mode = 3;
                    if (out_zc_ptr) *out_zc_ptr = zck;
                    if (out_nbytes) *out_nbytes = u->nbytes;
                    if (out_hash) *out_hash = u->hash;
                    return u->ptr ? u->ptr : (s_pend_buf + u->off);
                }
#else
                if (psm == 0x13u && u->dpsm == 0x00u && ubw == bwp && bwp_ok &&
                    (w & 127u) == 0u && (h & 63u) == 0u &&
                    u->rrw == (w >> 1) && u->rrh == (h >> 1) && u->nbytes >= min_bytes) {
                    if (out_mode) *out_mode = 2;
                    if (out_zc_ptr) *out_zc_ptr = zck;
                    if (out_nbytes) *out_nbytes = u->nbytes;
                    if (out_hash) *out_hash = u->hash;
                    return u->ptr ? u->ptr : (s_pend_buf + u->off);
                }
                if (psm == 0x14u && u->dpsm == 0x02u && ubw == bwp && bwp_ok &&
                    (w & 127u) == 0u && (h & 127u) == 0u &&
                    u->rrw == (w >> 1) && u->rrh == (h >> 1) && u->nbytes >= min_bytes) {
                    if (out_mode) *out_mode = 3;
                    if (out_zc_ptr) *out_zc_ptr = zck;
                    if (out_nbytes) *out_nbytes = u->nbytes;
                    if (out_hash) *out_hash = u->hash;
                    return u->ptr ? u->ptr : (s_pend_buf + u->off);
                }
#endif
#endif
            }
            return NULL;
        }
    }
#if TOA_WAVE33_DIRECT_HISTORY
    {
        const DirectHistEnt *dh = &s_dhist[(bp >> 4) & (DIRECT_HIST_SZ - 1u)];
        if (dh->dbp == bp && dh->zc_key && blk_range_valid(dh->dbp, dh->nb, dh->gen)) {
            int hmode = 0;
            if (dh->dbw == bw && dh->dpsm == psm && dh->rrw == w && dh->rrh == h && dh->nbytes >= min_bytes) {
                hmode = 1;
            } else {
#if TOA_WAVE12B_SWZ_DIRECT
                uint32_t bwp = (bw < 2u) ? 1u : (bw >> 1);
                uint32_t ubw = dh->dbw ? dh->dbw : 1u;
#if TOA_WAVE19_SAFE_ZC
                int bwp_ok = (bwp >= (w >> 7));
#else
                int bwp_ok = 1;
#endif
                if (psm == 0x13u && dh->dpsm == 0x00u && ubw == bwp && bwp_ok &&
                    w >= 16u && h >= 16u && (w & 15u) == 0u && (h & 15u) == 0u &&
                    (w <= 128u || (w & 127u) == 0u) && (h <= 64u || (h & 63u) == 0u) &&
                    dh->rrw == (w >> 1) && dh->rrh == (h >> 1) && dh->nbytes >= min_bytes) {
                    hmode = 2;
                } else if (psm == 0x14u && dh->dpsm == 0x02u && ubw == bwp && bwp_ok &&
                    w >= 32u && h >= 16u && (w & 31u) == 0u && (h & 15u) == 0u &&
                    (w <= 128u || (w & 127u) == 0u) && (h <= 128u || (h & 127u) == 0u) &&
                    dh->rrw == (w >> 1) && dh->rrh == (h >> 1) && dh->nbytes >= min_bytes) {
                    hmode = 3;
                }
#endif
            }
            if (hmode) {
                if (out_mode) *out_mode = hmode;
                if (out_zc_ptr) *out_zc_ptr = dh->zc_key;
                if (out_nbytes) *out_nbytes = dh->nbytes;
                if (out_hash) *out_hash = dh->hash;
                if (out_hist_only) *out_hist_only = 1;
                return dh->zc_key;
            }
        }
    }
#endif
    return NULL;
}

static int pend_upload_enqueue_ex(const uint8_t *p, uint32_t full_bytes, uint32_t blk_lo, uint32_t nb, uint64_t hash, uint8_t is_clut, uint16_t dsax, uint16_t dsay) {
    if (full_bytes == 0u || full_bytes > PEND_BUF_BYTES) return 0;
    if (!s_pend_buf) {
        s_pend_buf = (uint8_t *)malloc(PEND_BUF_BYTES);
        if (!s_pend_buf) return 0;
    }
    uint32_t end_blk = blk_lo + nb;
    if (is_clut != 2u) {
#if TOA_WAVE17_PEND_FAST
        if (pend_mask_test_range(blk_lo, end_blk)) {
            for (uint32_t i = 0; i < s_pend_cnt; i++) {
                if (!s_pend_up[i].dead && s_pend_up[i].dbp >= blk_lo && (s_pend_up[i].dbp + s_pend_up[i].nb) <= end_blk) {
                    s_pend_up[i].dead = 1;
                    if (s_pend_live > 0u) s_pend_live--;
#if TOA_WAVE25_PEND_REFCOUNT
                    pend_mask_clr(s_pend_up[i].dbp, s_pend_up[i].nb);
#endif
                }
            }
        }
#else
        for (uint32_t i = 0; i < s_pend_cnt; i++) {
            if (!s_pend_up[i].dead && s_pend_up[i].dbp >= blk_lo && (s_pend_up[i].dbp + s_pend_up[i].nb) <= end_blk) {
                s_pend_up[i].dead = 1;
            }
        }
#endif
    }
#if TOA_WAVE33_SUBRECT_DEDUP && TOA_WAVE32_PEND_SUBRECT
    else {
#if TOA_WAVE17_PEND_FAST
        if (pend_mask_test_range(blk_lo, end_blk))
#endif
        for (uint32_t i = 0; i < s_pend_cnt; i++) {
            PendUp *ou = &s_pend_up[i];
            if (!ou->dead && ou->is_clut == 2u && ou->orig_dbp == g_dbp && ou->dsax == dsax && ou->dsay == dsay &&
                ou->rrw == g_rrw && ou->rrh == g_rrh && ou->dpsm == g_dpsm && ou->dbw == g_dbw) {
                ou->dead = 1;
#if TOA_WAVE17_PEND_FAST
                if (s_pend_live > 0u) s_pend_live--;
#if TOA_WAVE25_PEND_REFCOUNT
                pend_mask_clr(ou->dbp, ou->nb);
#endif
#endif
            }
        }
    }
#endif
#if TOA_WAVE17_PEND_FAST
#if TOA_WAVE30_PEND_PARTIAL_EVICT
    if (s_pend_cnt >= 64u && (s_pend_live * 2u < s_pend_cnt)) pend_upload_compact_ex(s_pend_top > ((PEND_BUF_BYTES * 3u) >> 2));
#else
    if (s_pend_cnt >= 64u && (s_pend_live * 2u < s_pend_cnt)) pend_upload_compact();
#endif
#endif
#if TOA_WAVE22_SAFE_PEND_COPY
    uint32_t aligned_b = (full_bytes + 15u) & ~15u;
    int zc = (full_bytes <= 131072u && s_pend_top + aligned_b <= (512u << 10)) ? 0 : in_hle_ram(p, full_bytes);
#else
    int zc = in_hle_ram(p, full_bytes);
#endif
    uint32_t need = zc ? 0u : ((full_bytes + 15u) & ~15u);
    if (s_pend_cnt >= PEND_UP_MAX || (!zc && s_pend_top + need > PEND_BUF_BYTES)) {
        pend_upload_compact();
        if (s_pend_cnt >= PEND_UP_MAX || (!zc && s_pend_top + need > PEND_BUF_BYTES)) {
#if TOA_WAVE17_PEND_FAST
#if TOA_WAVE30_PEND_PARTIAL_EVICT
            if (!zc && s_pend_top + need > PEND_BUF_BYTES) pend_flush_for_space(need);
            else pend_flush_oldest(TOA_WAVE31_PEND_2048 ? 64u : 256u);
#else
            if (!zc && s_pend_top + need > PEND_BUF_BYTES) flush_pending_uploads();
            else pend_flush_oldest(TOA_WAVE31_PEND_2048 ? 64u : 256u);
#endif
#else
            flush_pending_uploads();
#endif
        }
    }
    uint32_t off = 0xFFFFFFFFu;
    if (!zc) {
        off = s_pend_top;
        memcpy(s_pend_buf + off, p, full_bytes);
        s_up_pend_kb += (full_bytes + 1023u) >> 10;
        s_pend_top = off + need;
    }
    PendUp *u = &s_pend_up[s_pend_cnt++];
    u->dbp = blk_lo; u->dbw = g_dbw; u->dpsm = g_dpsm;
    u->rrw = g_rrw; u->rrh = g_rrh; u->nb = nb;
    u->off = off; u->nbytes = full_bytes; u->hash = hash; u->ptr = zc ? p : NULL; u->dead = 0; u->is_clut = is_clut;
#if TOA_WAVE32_PEND_SUBRECT
    u->orig_dbp = g_dbp; u->dsax = dsax; u->dsay = dsay;
#else
    (void)dsax; (void)dsay;
#endif
#if TOA_WAVE33_DIRECT_HISTORY
    u->gen = g_vram_gen;
#endif
#if TOA_WAVE19_SAFE_ZC || TOA_WAVE26_DSRC_ORIG_PTR
#if TOA_WAVE26_DSRC_ORIG_PTR
    u->zc_key = in_hle_ram(p, full_bytes) ? p : NULL;
#else
    u->zc_key = zc ? p : NULL;
#endif
#endif
#if TOA_WAVE17_PEND_FAST
    s_pend_live++;
    pend_mask_set(blk_lo, nb);
#endif
    return 1;
}
static inline int pend_upload_enqueue(const uint8_t *p, uint32_t full_bytes, uint32_t nb, uint64_t hash, uint8_t is_clut) {
    return pend_upload_enqueue_ex(p, full_bytes, g_dbp, nb, hash, is_clut, 0u, 0u);
}
#endif
static void gs_upload_image(const uint8_t *p, uint32_t nqw) {
    if (!g_trx_active || !g_rrw || !g_rrh) return;
#ifndef HLE_HOST
    if (s_trx_buf_on) {
        uint32_t nb = nqw * 16u;
        uint32_t rem = s_trx_buf_need - s_trx_buf_len;
        uint32_t take = (nb < rem) ? nb : rem;
        if (take) { memcpy(s_trx_buf + s_trx_buf_len, p, take); s_trx_buf_len += take; s_up_tbuf_kb += (take + 1023u) >> 10; }
        if (s_trx_buf_len < s_trx_buf_need) return;
        s_trx_buf_on = 0;
        p = s_trx_buf;
        nqw = (s_trx_buf_need + 15u) >> 4;
    }
    if (g_trx_x != 0 || g_trx_y != 0) flush_pending_uploads();
    if (g_trx_x == 0 && g_trx_y == 0) {
        uint32_t full_bytes = (g_dpsm == 0) ? (g_rrw * g_rrh * 4u)
                            : (g_dpsm == 2) ? (g_rrw * g_rrh * 2u)
                            : (g_dpsm == 0x14) ? ((g_rrw * g_rrh + 1u) >> 1)
                            : (g_rrw * g_rrh);
        uint32_t p0 = (g_dbp >> 5) & 511u;
        uint32_t pw = (g_dpsm == 0x13u || g_dpsm == 0x14u) ? 128u : 64u;
        uint32_t ph = (g_dpsm == 0x00u) ? 32u : (g_dpsm == 0x14u) ? 128u : 64u;
        uint32_t bwp = (g_dpsm == 0x13u || g_dpsm == 0x14u) ? ((g_dbw < 2u) ? 1u : (g_dbw >> 1)) : (g_dbw ? g_dbw : 1u);
        uint32_t px_p = (g_dsax + g_rrw + pw - 1u) / pw;
        uint32_t py_p = (g_dsay + g_rrh + ph - 1u) / ph;
        uint32_t span_p = (py_p > 0u ? (py_p - 1u) * bwp : 0u) + px_p;
        uint32_t np = (full_bytes + 8191u) >> 13;
        if (span_p > np) np = span_p;
        if (np < 1u) np = 1u;
        if (np > 64u) np = 64u;
        int is_full = (nqw * 16u >= full_bytes && full_bytes > 0);
        if (!is_full && full_bytes > 0 && full_bytes <= sizeof(s_trx_buf)) {
            uint32_t nb = nqw * 16u;
            memcpy(s_trx_buf, p, nb);
            s_up_tbuf_kb += (nb + 1023u) >> 10;
            s_trx_buf_len = nb;
            s_trx_buf_need = full_bytes;
            s_trx_buf_on = 1;
            return;
        }
        uint32_t nb = (full_bytes + 255u) >> 8;
        uint32_t exact_span = (g_dsax == 0 && g_dsay == 0) ? tex_blk_span(g_dbw, g_dpsm, (int)g_rrw, (int)g_rrh) : (span_p * 32u);
        if (exact_span > nb) nb = exact_span;
        if (nb < 1u) nb = 1u;
        if (nb > 16384u) nb = 16384u;
        clear_offscreen_fbp_range(g_dbp, nb);
        if (g_dsax == 0 && g_dsay == 0 && is_full && (g_dpsm == 0x13 || g_dpsm == 0x14 || full_bytes > 1024u)) {
            uint64_t h = fast_hash64(p, full_bytes) ^ ((uint64_t)g_dpsm << 56) ^ ((uint64_t)g_dbw << 48) ^ ((uint64_t)g_rrw << 32) ^ g_rrh;
            if (blk_get_tsrc_hash(g_dbp) == h || blk_get_thash(g_dbp) == h) {
                s_up_hit++;
                g_trx_active = 0;
                return;
            }
            uint32_t g = ++g_vram_gen;
            for (uint32_t k = 0; k < np; k++) {
                uint32_t pk = (p0 + k) & 511u;
                g_page_gen[pk] = g;
                g_page_full_gen[pk] = g;
            }
            blk_touch_range(g_dbp, nb, g);
            blk_set_thash(g_dbp, h, nb, g);
            blk_set_tsrc_hash(g_dbp, h, nb, g);
            if (pend_upload_enqueue(p, full_bytes, nb, h, 0u)) { g_trx_active = 0; return; }
        } else if (g_dsax == 0 && g_dsay == 0 && is_full && full_bytes <= 1024u) {
            uint64_t ch = fast_hash64(p, full_bytes);
            if (blk_get_csrc_hash(g_dbp) == ch || blk_get_chash(g_dbp) == ch) {
                s_up_hit++;
                g_trx_active = 0;
                return;
            }
            uint32_t g = ++g_vram_gen;
            for (uint32_t k = 0; k < np; k++) {
                uint32_t pk = (p0 + k) & 511u;
                g_page_gen[pk] = g;
                g_page_full_gen[pk] = g;
            }
            blk_touch_range(g_dbp, nb, g);
            blk_set_chash(g_dbp, ch, nb, g);
            blk_set_csrc_hash(g_dbp, ch, nb, g);
            if (pend_upload_enqueue(p, full_bytes, nb, ch, 1u)) { g_trx_active = 0; return; }
        } else {
            /* Pass 31: validate s_sub_hash against exact block generations (fixes stale hits when overlapping sub-rects overwrite VRAM!) */
            uint32_t sub_lo = g_dbp + (g_dsay / ph) * bwp * 32u;
            uint32_t sub_hi = g_dbp + nb;
            if (sub_lo >= sub_hi) sub_lo = g_dbp;
            int is_small_p32 = (g_dpsm == 0x00u && g_rrw <= 64u && g_rrh <= 32u);
            uint32_t blks[64];
            uint32_t nblks = 0;
            uint32_t min_b = 0xFFFFFFFFu, max_b = 0u;
            if (is_small_p32) {
                uint32_t y0 = g_dsay & ~7u, y1 = g_dsay + g_rrh;
                uint32_t x0 = g_dsax & ~7u, x1 = g_dsax + g_rrw;
                for (uint32_t yy = y0; yy < y1; yy += 8u) {
                    for (uint32_t xx = x0; xx < x1; xx += 8u) {
                        uint32_t b = (addr32(g_dbp, g_dbw, (int)xx, (int)yy) >> 8) & 0x3FFFu;
                        if (nblks < 64u) blks[nblks++] = b;
                        if (b < min_b) min_b = b;
                        if (b > max_b) max_b = b;
                    }
                }
            }
            uint64_t skey = 0, sh = 0;
            uint32_t si = 0;
            if (is_full && full_bytes > 0u) {
                skey = ((uint64_t)g_dbp << 44) ^ ((uint64_t)g_dbw << 38) ^ ((uint64_t)g_dsax << 32) ^ ((uint64_t)g_dsay << 20) ^ ((uint64_t)g_rrw << 10) ^ g_rrh ^ ((uint64_t)g_dpsm << 58);
                sh = fast_hash64(p, full_bytes) ^ skey;
                uint32_t sbase = ((uint32_t)((skey * 11400714819323198485ULL) >> 55) & (SUB_HASH_SETS - 1u)) * SUB_HASH_WAYS;
                uint32_t best_w = sbase, best_gen = 0xFFFFFFFFu;
                for (uint32_t w = 0; w < SUB_HASH_WAYS; w++) {
                    uint32_t slot = sbase + w;
                    if (s_sub_gen[slot] != 0u && s_sub_key[slot] == skey) {
                        best_w = slot;
                        if (s_sub_hash[slot] == sh) {
                            uint32_t expected_gen = s_sub_gen[slot];
                            int sub_valid;
                            if (is_small_p32 && nblks > 0u) {
                                sub_valid = 1;
                                for (uint32_t k = 0; k < nblks; k++) {
                                    if (g_blk_gen[blks[k]] > expected_gen) { sub_valid = 0; break; }
                                }
                            } else {
                                sub_valid = blk_range_valid(sub_lo, sub_hi - sub_lo, expected_gen);
                            }
                            if (sub_valid) {
                                s_up_hit++;
                                g_trx_active = 0;
                                return;
                            }
                        }
                        break;
                    }
                    if (s_sub_gen[slot] < best_gen) { best_gen = s_sub_gen[slot]; best_w = slot; }
                }
                si = best_w;
            }
            if (is_small_p32) {
                uint32_t g = ++g_vram_gen;
                if (is_full && full_bytes > 0u) {
                    s_sub_key[si] = skey; s_sub_hash[si] = sh; s_sub_gen[si] = g;
                } else {
                    for (uint32_t k = 0; k < np; k++) g_page_full_gen[(p0 + k) & 511u] = g;
                }
                for (uint32_t k = 0; k < np; k++) g_page_gen[(p0 + k) & 511u] = g;
                g_vram_write_seq++;
                for (uint32_t k = 0; k < nblks; k++) {
                    uint32_t b = blks[k];
                    g_blk_gen[b] = g;
                    uint32_t p_i = b >> 5;
                    if (g > g_page_max_gen[p_i]) g_page_max_gen[p_i] = g;
                }
                if (g_dsax == 0u && g_dsay == 0u) {
                    blk_set_thash(g_dbp, 0ULL, 0u, 0u);
                    blk_set_chash(g_dbp, 0ULL, 0u, 0u);
                }
#if TOA_WAVE32_PEND_SUBRECT
                if (is_full && full_bytes > 0u && nblks > 0u && pend_upload_enqueue_ex(p, full_bytes, min_b, (max_b + 1u) - min_b, 0ULL, 2u, (uint16_t)g_dsax, (uint16_t)g_dsay)) {
                    g_trx_active = 0;
                    return;
                }
#endif
                if (nblks > 0u) flush_pending_uploads_range(min_b, max_b + 1u);
            } else {
                flush_pending_uploads_range(sub_lo, sub_hi);
                uint32_t g = ++g_vram_gen;
                if (is_full && full_bytes > 0u) {
                    s_sub_key[si] = skey; s_sub_hash[si] = sh; s_sub_gen[si] = g;
                } else {
                    for (uint32_t k = 0; k < np; k++) {
                        uint32_t pk = (p0 + k) & 511u;
                        g_page_full_gen[pk] = g;
                    }
                }
                for (uint32_t k = 0; k < np; k++) g_page_gen[(p0 + k) & 511u] = g;
                blk_touch_range(g_dbp, nb, g);
                blk_set_thash(g_dbp, 0ULL, 0u, 0u);
                blk_set_chash(g_dbp, 0ULL, 0u, 0u);
            }
        }
    }
    s_up_swz++; s_up_swz_dr++;
    {
        uint32_t kb = (nqw * 16u + 1023u) >> 10;
        s_up_swz_kb += kb;
        if (kb > s_up_big_kb) {
            s_up_big_kb = kb; s_up_big_dbp = g_dbp; s_up_big_dbw = g_dbw; s_up_big_dpsm = g_dpsm;
            s_up_big_dx = g_dsax; s_up_big_dy = g_dsay; s_up_big_rw = g_rrw; s_up_big_rh = g_rrh; s_up_big_nqw = nqw;
        }
    }
#endif
    uint32_t nbytes = nqw * 16;
    if (g_dpsm == 0x00) {
        if (!s_p32_lut_ready) init_p32_page_lut();
        uint32_t bw = g_dbw ? g_dbw : 1u;
        uint32_t npix = nbytes >> 2;
        const uint32_t *src32 = (const uint32_t *)p;
        while (npix > 0u && g_trx_y < g_rrh) {
            uint32_t yy = g_dsay + g_trx_y;
            uint32_t py_bw = (yy >> 5) * bw;
            const uint16_t *lut = s_p32_page_lut[yy & 31u];
            uint32_t row_rem = g_rrw - g_trx_x;
            uint32_t row_take = (npix < row_rem) ? npix : row_rem;
            uint32_t xx = g_dsax + g_trx_x;
            uint32_t rem = row_take;
            while (rem > 0u) {
                uint32_t xoff = xx & 63u;
                uint32_t chunk = 64u - xoff;
                if (chunk > rem) chunk = rem;
                uint32_t pbase = ((g_dbp + ((py_bw + (xx >> 6)) << 5)) << 8) & 0x3FFFFCu;
                const uint16_t *lp = lut + xoff;
                if (pbase + 8192u <= 0x400000u) {
                    uint8_t *pg = g_vram + pbase;
                    for (uint32_t k = 0; k < chunk; k++) *(uint32_t *)(pg + lp[k]) = src32[k];
                } else {
                    for (uint32_t k = 0; k < chunk; k++) *(uint32_t *)(g_vram + ((pbase + lp[k]) & 0x3FFFFCu)) = src32[k];
                }
                src32 += chunk; xx += chunk; rem -= chunk;
            }
            npix -= row_take;
            g_trx_x += row_take;
            if (g_trx_x >= g_rrw) { g_trx_x = 0; g_trx_y++; }
        }
    } else if (g_dpsm == 0x02) {
        for (uint32_t b = 0; b + 2 <= nbytes; b += 2) {
            if (g_trx_y >= g_rrh) break;
            *(uint16_t *)(g_vram + addr16(g_dbp, g_dbw, g_dsax + g_trx_x, g_dsay + g_trx_y)) = *(const uint16_t *)(p + b);
            if (++g_trx_x >= g_rrw) { g_trx_x = 0; g_trx_y++; }
        }
    } else if (g_dpsm == 0x13) {
        if (!s_p8_lut_ready) init_p8_page_lut();
        uint32_t bwp = (g_dbw < 2u) ? 1u : (g_dbw >> 1);
        uint32_t npix = nbytes;
        const uint8_t *src8 = p;
        while (npix > 0u && g_trx_y < g_rrh) {
            uint32_t yy = g_dsay + g_trx_y;
            uint32_t py_bwp = (yy >> 6) * bwp;
            const uint16_t *lut = s_p8_page_lut[yy & 63u];
            uint32_t row_rem = g_rrw - g_trx_x;
            uint32_t row_take = (npix < row_rem) ? npix : row_rem;
            uint32_t xx = g_dsax + g_trx_x;
            uint32_t rem = row_take;
            while (rem > 0u) {
                uint32_t xoff = xx & 127u;
                uint32_t chunk = 128u - xoff;
                if (chunk > rem) chunk = rem;
                uint32_t pbase = ((g_dbp + ((py_bwp + (xx >> 7)) << 5)) << 8) & 0x3FFFFFu;
                const uint16_t *lp = lut + xoff;
                if (pbase + 8192u <= 0x400000u) {
                    uint8_t *pg = g_vram + pbase;
                    for (uint32_t k = 0; k < chunk; k++) pg[lp[k]] = src8[k];
                } else {
                    for (uint32_t k = 0; k < chunk; k++) g_vram[(pbase + lp[k]) & 0x3FFFFFu] = src8[k];
                }
                src8 += chunk; xx += chunk; rem -= chunk;
            }
            npix -= row_take;
            g_trx_x += row_take;
            if (g_trx_x >= g_rrw) { g_trx_x = 0; g_trx_y++; }
        }
    } else if (g_dpsm == 0x14) {
        for (uint32_t b = 0; b < nbytes; b++) {
            for (int k = 0; k < 2; k++) {
                if (g_trx_y >= g_rrh) break;
                uint8_t nib = k ? (p[b] >> 4) : (p[b] & 0xF);
                uint32_t na = addr4_nib(g_dbp, g_dbw, (int)(g_dsax + g_trx_x), (int)(g_dsay + g_trx_y));
                if (na & 1) g_vram[na >> 1] = (g_vram[na >> 1] & 0x0F) | (nib << 4);
                else        g_vram[na >> 1] = (g_vram[na >> 1] & 0xF0) | nib;
                if (++g_trx_x >= g_rrw) { g_trx_x = 0; g_trx_y++; }
            }
        }
    }
}


#ifndef HLE_HOST
static void parse_gif(const uint8_t *p, uint32_t nqw);
static void parse_vif1(const uint32_t *w, uint32_t nw);

#define GFX_RING_BYTES (12u << 20)
static uint8_t *s_ring_buf;
static inline int in_ring_buf(const void *p, size_t nb) {
    if (!s_ring_buf) return 0;
    uintptr_t a = (uintptr_t)p, lo = (uintptr_t)s_ring_buf;
    return (a >= lo && (a - lo) <= GFX_RING_BYTES - nb);
}
static inline int in_stable_buf(const void *p, size_t nb) {
    return in_hle_ram(p, nb) || in_ring_buf(p, nb);
}
static volatile uint32_t s_ring_wr, s_ring_rd;
static volatile int s_c1_sleeping = 0, s_c0_sleeping = 0;
static SceUID s_gfx_thr = -1, s_sema_data = -1, s_sema_space = -1, s_sema_init = -1;
static SceUID s_c2_thr = -1, s_c2_go = -1, s_c2_done = -1;
static int gfx_core2_thread(SceSize args, void *argp);
static char *s_init_err;
static unsigned s_init_errlen;
static volatile int s_init_rc;

static inline void gfx_ring_commit(uint32_t next_wr) {
    __sync_synchronize();
    s_ring_wr = next_wr;
    __sync_synchronize();
    if (s_c1_sleeping) sceKernelSignalSema(s_sema_data, 1);
}
static uint8_t *gfx_ring_reserve(uint32_t ch, uint32_t nbytes, uint32_t *out_next_wr) {
    uint32_t padded = (nbytes + 15u) & ~15u;
    uint32_t need = 16u + padded;
    for (;;) {
        uint32_t wr = s_ring_wr;
        uint32_t rd = s_ring_rd;
        uint32_t used = (wr >= rd) ? (wr - rd) : (GFX_RING_BYTES - rd + wr);
        if (used > (8192u << 10) && need < (64u << 10)) {
            s_c0_sleeping = 1; __sync_synchronize();
            uint32_t rd2 = s_ring_rd;
            uint32_t used2 = (wr >= rd2) ? (wr - rd2) : (GFX_RING_BYTES - rd2 + wr);
            if (used2 <= (8192u << 10)) { s_c0_sleeping = 0; continue; }
            uint32_t _wk = hle_where; hle_where = 0xF0000022u;
            uint64_t tw0 = sceKernelGetProcessTimeWide();
            SceUInt to = 1000;
            sceKernelWaitSema(s_sema_space, 1, &to);
            s_c0_sleeping = 0;
            s_us_c0stall += sceKernelGetProcessTimeWide() - tw0;
            hle_where = _wk;
            continue;
        }
        if (wr >= rd) {
#if TOA_WAVE24_RING_REWIND
            if (wr == rd && wr >= (256u << 10)) {
                uint32_t *hdr = (uint32_t *)(s_ring_buf + wr);
                hdr[0] = 0u; hdr[1] = 0u; /* rewind empty ring to 0 for L2 cache locality */
                gfx_ring_commit(0u);
                continue;
            }
#endif
            uint32_t tail = GFX_RING_BYTES - wr;
            if (tail >= need + 16u) {
                uint32_t *hdr = (uint32_t *)(s_ring_buf + wr);
                hdr[0] = ch; hdr[1] = nbytes;
                *out_next_wr = wr + need;
                return s_ring_buf + wr + 16u;
            }
            if (rd > need + 16u || (wr == rd && wr > 0u)) {
                uint32_t *hdr = (uint32_t *)(s_ring_buf + wr);
                hdr[0] = 0u; hdr[1] = 0u; /* wrap marker */
                gfx_ring_commit(0u);
                continue;
            }
        } else {
            if (rd - wr > need + 16u) {
                uint32_t *hdr = (uint32_t *)(s_ring_buf + wr);
                hdr[0] = ch; hdr[1] = nbytes;
                *out_next_wr = wr + need;
                return s_ring_buf + wr + 16u;
            }
        }
        s_c0_sleeping = 1; __sync_synchronize();
        if (s_ring_rd != rd) { s_c0_sleeping = 0; continue; }
        uint32_t _wk = hle_where; hle_where = 0xF0000022u;
        uint64_t tw0 = sceKernelGetProcessTimeWide();
        SceUInt to = 1000;
        sceKernelWaitSema(s_sema_space, 1, &to);
        s_c0_sleeping = 0;
        s_us_c0stall += sceKernelGetProcessTimeWide() - tw0;
        hle_where = _wk;
    }
}
/* Pass 31 + Wave 14B: inline small-block fast path (8..64B) avoids libc memcpy PLT overhead */
static inline void dma_memcpy_fast(void *dst_v, const void *src_v, uint32_t nb) {
#if defined(__ARM_NEON) && TOA_WAVE23_NEON_DMA_COPY
    uint8_t *d = (uint8_t *)dst_v;
    const uint8_t *s = (const uint8_t *)src_v;
    if (nb >= 64u) {
        while (nb >= 64u) {
            __builtin_prefetch(s + 128, 0, 0);
            uint8x16_t q0 = vld1q_u8(s);
            uint8x16_t q1 = vld1q_u8(s + 16);
            uint8x16_t q2 = vld1q_u8(s + 32);
            uint8x16_t q3 = vld1q_u8(s + 48);
            vst1q_u8(d, q0);
            vst1q_u8(d + 16, q1);
            vst1q_u8(d + 32, q2);
            vst1q_u8(d + 48, q3);
            d += 64; s += 64; nb -= 64u;
        }
    }
    while (nb >= 16u) {
        vst1q_u8(d, vld1q_u8(s));
        d += 16; s += 16; nb -= 16u;
    }
    if (nb >= 8u) { uint64_t v0; memcpy(&v0, s, 8); memcpy(d, &v0, 8); d += 8; s += 8; nb -= 8u; }
    if (nb) memcpy(d, s, nb);
    return;
#elif TOA_WAVE14_DMA_FAST
    if (nb <= 64u) {
        uint8_t *d = (uint8_t *)dst_v;
        const uint8_t *s = (const uint8_t *)src_v;
        while (nb >= 16u) {
            uint64_t v0, v1;
            memcpy(&v0, s, 8); memcpy(&v1, s + 8, 8);
            memcpy(d, &v0, 8); memcpy(d + 8, &v1, 8);
            d += 16; s += 16; nb -= 16u;
        }
        if (nb >= 8u) { uint64_t v0; memcpy(&v0, s, 8); memcpy(d, &v0, 8); d += 8; s += 8; nb -= 8u; }
        if (nb) memcpy(d, s, nb);
        return;
    }
#else
    if (nb == 8u) { uint64_t v; memcpy(&v, src_v, 8); memcpy(dst_v, &v, 8); return; }
#endif
    if (nb) memcpy(dst_v, src_v, nb);
}
/* Pass 29: true 1-frame double-buffer fence (triggered once per GS_DISPFB2 flip) */
static volatile uint32_t s_frm_prod = 0, s_frm_cons = 0;
static uint32_t s_frm_fences = 0;
void toa_gfx_frame_fence(void) {
    if (!s_gxv_ready || !s_ring_buf) return;
    uint32_t next_wr;
    (void)gfx_ring_reserve(7u, 0u, &next_wr);
    __sync_synchronize();
    s_frm_prod++;
    s_frm_fences++;
    gfx_ring_commit(next_wr);
    while ((uint32_t)(s_frm_prod - s_frm_cons) > 1u) {
        s_c0_sleeping = 1; __sync_synchronize();
        if ((uint32_t)(s_frm_prod - s_frm_cons) <= 1u) { s_c0_sleeping = 0; break; }
        uint32_t _wk = hle_where; hle_where = 0xF0000023u;
        uint64_t tw0 = sceKernelGetProcessTimeWide();
        SceUInt to = 1000;
        sceKernelWaitSema(s_sema_space, 1, &to);
        s_c0_sleeping = 0;
        s_us_c0stall += sceKernelGetProcessTimeWide() - tw0;
        hle_where = _wk;
    }
}
/* Drain Core 1 worker completely before Core 0 takes exclusive ownership of GXM (e.g. FMV playback) */
void toa_gfx_drain_ring(void) {
    if (!s_gxv_ready || !s_ring_buf) return;
    uint32_t next_wr;
    (void)gfx_ring_reserve(7u, 0u, &next_wr);
    __sync_synchronize();
    s_frm_prod++;
    gfx_ring_commit(next_wr);
    while (s_frm_prod != s_frm_cons || s_ring_rd != s_ring_wr) {
        s_c0_sleeping = 1; __sync_synchronize();
        if (s_frm_prod == s_frm_cons && s_ring_rd == s_ring_wr) { s_c0_sleeping = 0; break; }
        SceUInt to = 1000;
        sceKernelWaitSema(s_sema_space, 1, &to);
        s_c0_sleeping = 0;
    }
}
static void gfx_ring_push(uint32_t ch, const void *src, uint32_t nbytes) {
    uint32_t next_wr;
    uint8_t *dst = gfx_ring_reserve(ch, nbytes, &next_wr);
    dma_memcpy_fast(dst, src, nbytes);
    gfx_ring_commit(next_wr);
}

#if TOA_WAVE22_AUTO_VOL_ZC
typedef struct { uint32_t nb; uint32_t off; uint32_t sig; } GfxSegDesc;
static volatile uint8_t s_vol_page[512]; /* 1 byte per 64KB page of 32MB hle_ram */
#if TOA_WAVE24_ZC_SAMPLE
static uint8_t s_zc_clean_cnt[512];
static uint32_t s_zc_dma_epoch = 0u;
#endif
static uint32_t s_vol_page_hits = 0u;
static inline uint32_t zc_sig3(const uint8_t *p, uint32_t nb) {
    uint32_t a = 0u, b = 0u, c = 0u;
    if (nb >= 4u) {
        memcpy(&a, p, 4);
        memcpy(&b, p + ((nb >> 1) & ~3u), 4);
        memcpy(&c, p + (nb - 4u), 4);
    }
    return a ^ (b * 2654435761u) ^ (c * 2246822519u);
}
static inline int zc_pages_clean(uint32_t off, uint32_t nb) {
    uint32_t p0 = off >> 16;
    uint32_t p1 = (off + nb - 1u) >> 16;
    if (p1 >= 512u) return 0;
    for (uint32_t p = p0; p <= p1; p++) {
        if (s_vol_page[p] == 1u) return 0;
    }
    return 1;
}
#if TOA_WAVE23_ZC_SHADOW_PROBE
static inline int zc_pages_verified(uint32_t off, uint32_t nb) {
    uint32_t p0 = off >> 16;
    uint32_t p1 = (off + nb - 1u) >> 16;
    if (p1 >= 512u) return 0;
    for (uint32_t p = p0; p <= p1; p++) {
        if (s_vol_page[p] != 2u) return 0;
    }
    return 1;
}
static inline void zc_mark_verified(uint32_t off, uint32_t nb) {
    uint32_t p0 = off >> 16;
    uint32_t p1 = (off + nb - 1u) >> 16;
    if (p1 >= 512u) p1 = 511u;
    for (uint32_t p = p0; p <= p1; p++) {
        if (s_vol_page[p] == 0u) s_vol_page[p] = 2u;
    }
}
#endif
static void zc_mark_volatile(uint32_t off, uint32_t nb, uint32_t base_ch, uint32_t s0, uint32_t s1) {
    uint32_t p0 = off >> 16;
    uint32_t p1 = (off + nb - 1u) >> 16;
    if (p1 >= 512u) p1 = 511u;
#if TOA_WAVE23_AUTO_VOL_FIX
    {
        int already = 1;
        for (uint32_t p = p0; p <= p1; p++) {
            if (s_vol_page[p] != 1u) { already = 0; break; }
        }
        if (already) return;
    }
#endif
#if TOA_WAVE22_AUTO_VOL_COALESCE
#if TOA_WAVE23_AUTO_VOL_FIX
    const uint32_t rad = 8u, pad = 1u;
#else
    const uint32_t rad = 16u, pad = 4u;
#endif
    uint32_t lo = (p0 > rad) ? (p0 - rad) : 0u;
    uint32_t hi = (p1 + rad < 512u) ? (p1 + rad) : 511u;
    uint32_t span_lo = p0, span_hi = p1;
    int near_vol = 0;
    for (uint32_t p = lo; p <= hi; p++) {
        if (p >= p0 && p <= p1) continue;
        if (s_vol_page[p] == 1u) {
            near_vol = 1;
            if (p < span_lo) span_lo = p;
            if (p > span_hi) span_hi = p;
        }
    }
    if (near_vol) {
        p0 = (span_lo > pad) ? (span_lo - pad) : 0u;
        p1 = (span_hi + pad < 512u) ? (span_hi + pad) : 511u;
    }
#endif
    int newly = 0;
    for (uint32_t p = p0; p <= p1; p++) {
        if (s_vol_page[p] != 1u) { s_vol_page[p] = 1u; newly = 1; }
    }
    if (newly) {
        s_vol_page_hits++;
        if (s_vol_page_hits <= 32u) {
            LOG("ZC_VOLATILE_PAGE #%u ch=%u p=0x%03x..0x%03x off=0x%07x nb=%u sig=%08x->%08x\n", s_vol_page_hits, base_ch, p0, p1, off, nb, s0, s1);
        }
    }
}
#else
typedef struct { uint32_t nb; uint32_t off; } GfxSegDesc;
#endif
static uint8_t *s_c1_buf = NULL;
static size_t s_c1_cap = 0;
static uint32_t s_gif_img_rem = 0;
static uint32_t s_vif_cl = 1, s_vif_wl = 1, s_vif_direct_rem = 0;
static uint32_t s_vif_tail[4096];
static uint32_t s_vif_tail_n = 0;
static int      s_p3_masked  = 0;
static uint8_t *s_p3_buf     = NULL;
static size_t   s_p3_cap     = 0;
static uint32_t s_p3_nbytes  = 0;
static int      s_p3_is_seg  = 0;
static int      s_p3_active  = 0;
static uint32_t s_p3_seg_i   = 0;
static uint32_t s_p3_inl_off = 0;
static uint32_t s_p3_qw_off  = 0;
static uint32_t s_p3_img_rem = 0;
static int      s_p3_tag_eop = 0;
static void p3_step_packet(void);
static void p3_drain_all(void);
static void p3_park(const uint8_t *payload, uint32_t nbytes, int is_seg) {
    if (s_p3_active) p3_drain_all();
    if (!nbytes) return;
    if (nbytes > s_p3_cap) {
        size_t nc = s_p3_cap ? s_p3_cap : 65536u;
        while (nc < nbytes) nc <<= 1;
        uint8_t *nbuf = (uint8_t *)realloc(s_p3_buf, nc);
        if (!nbuf) return;
        s_p3_buf = nbuf; s_p3_cap = nc;
    }
    memcpy(s_p3_buf, payload, nbytes);
    s_p3_nbytes = nbytes; s_p3_is_seg = is_seg; s_p3_active = 1;
    s_p3_seg_i = 0; s_p3_inl_off = 0; s_p3_qw_off = 0;
    s_p3_img_rem = 0; s_p3_tag_eop = 0;
}
static int parse_vif1_tail_zc(const uint32_t *w, uint32_t nw);
static void vif1_flush_ring_ptrs(void);
static void parse_seg_stream(uint32_t base_ch, const uint8_t *payload, uint32_t nbytes) {
    if (nbytes < 8u) return;
    uint32_t seg_n, tot_b;
    memcpy(&seg_n, payload, 4); memcpy(&tot_b, payload + 4, 4);
    if (!tot_b || 8u + seg_n * (uint32_t)sizeof(GfxSegDesc) > nbytes) return;
    P1_T0(_p1ss);
    const GfxSegDesc *descs = (const GfxSegDesc *)(payload + 8u);
    const uint8_t *inl = payload + 8u + seg_n * (uint32_t)sizeof(GfxSegDesc);
    s_gif_img_rem = 0;
    s_vif_cl = 1; s_vif_wl = 1; s_vif_direct_rem = 0; s_vif_tail_n = 0;
    for (uint32_t i = 0; i < seg_n; i++) {
        uint32_t nb = descs[i].nb, off = descs[i].off;
        int is_probe = (off != 0xFFFFFFFFu && (off & 0x80000000u) != 0u);
        const uint8_t *src = (off == 0xFFFFFFFFu || is_probe) ? inl : (hle_ram + off);
        if (off == 0xFFFFFFFFu || is_probe) inl += nb;
        if (!nb) continue;
#if TOA_WAVE22_AUTO_VOL_ZC
        if (off != 0xFFFFFFFFu && !is_probe && nb >= 4u
#if TOA_WAVE24_ZC_SAMPLE
            && descs[i].sig != 0u
#endif
        ) {
            uint32_t s1 = zc_sig3(src, nb);
#if TOA_WAVE24_ZC_SAMPLE
            s1 |= 1u;
#endif
            if (s1 != descs[i].sig) zc_mark_volatile(off, nb, base_ch, descs[i].sig, s1);
        }
#endif
        if (base_ch == 2u) {
            parse_gif(src, nb >> 4);
        } else if (base_ch == 1u) {
            uint32_t nw = nb >> 2;
            if (s_vif_tail_n == 0u) {
                parse_vif1((const uint32_t *)src, nw);
            } else if (s_vif_tail_n == 1u && parse_vif1_tail_zc((const uint32_t *)src, nw)) {
                /* Pass 23: zero-copy TTE UNPACK/MPG in hle_ram OR s_ring_buf! */
            } else {
                uint32_t comb_b = (s_vif_tail_n + nw) * 4u;
                if (comb_b > s_c1_cap) {
                    size_t nc = s_c1_cap ? s_c1_cap : 65536u;
                    while (nc < comb_b) nc <<= 1;
                    uint8_t *nbuf = (uint8_t *)realloc(s_c1_buf, nc);
                    if (!nbuf) { s_vif_tail_n = 0; return; }
                    s_c1_buf = nbuf; s_c1_cap = nc;
                }
                uint32_t tn = s_vif_tail_n;
                s_vif_tail_n = 0;
                P1_T0(_p1cb);
                memcpy(s_c1_buf, s_vif_tail, tn * 4u);
                memcpy(s_c1_buf + tn * 4u, src, nb);
                P1_ADD(s_p1_c1b, _p1cb);
                parse_vif1((const uint32_t *)s_c1_buf, tn + nw);
            }
        }
#if TOA_WAVE22_AUTO_VOL_ZC
        if (is_probe && nb >= 4u) {
#if TOA_WAVE23_ZC_SHADOW_PROBE
            uint32_t poff = off & 0x01FFFFFFu;
            uint32_t s2 = zc_sig3(hle_ram + poff, nb);
            if (s2 != descs[i].sig) zc_mark_volatile(poff, nb, base_ch, descs[i].sig, s2);
            else zc_mark_verified(poff, nb);
#endif
        } else if (off != 0xFFFFFFFFu && nb >= 4u
#if TOA_WAVE24_ZC_SAMPLE
                   && descs[i].sig != 0u
#endif
        ) {
            uint32_t s2 = zc_sig3(src, nb);
#if TOA_WAVE24_ZC_SAMPLE
            s2 |= 1u;
#endif
            if (s2 != descs[i].sig) zc_mark_volatile(off, nb, base_ch, descs[i].sig, s2);
        }
#endif
    }
    if (base_ch == 1u) {
        vif1_flush_ring_ptrs();
        P1_ADD(s_p1_vif, _p1ss);
    }
    s_gif_img_rem = 0; s_vif_direct_rem = 0; s_vif_tail_n = 0;
}

static int gfx_worker_thread(SceSize args, void *argp) {
    (void)args; (void)argp;
    if (s_init_err && s_init_errlen) s_init_err[0] = 0;
    if (gxv_shaders_get(&s_gxv_sh, "ux0:data/toa/shaders", s_init_err, s_init_errlen) < 0) {
        gxv_shaders_fatal_screen(s_init_err, 5000);
        s_init_rc = -1; sceKernelSignalSema(s_sema_init, 1); return 0;
    }
    GxvConfig c;
    memset(&c, 0, sizeof(c));
    c.guest_w = 512;
    c.guest_h = 448;
    c.vp_gxp = s_gxv_sh.vp;
    c.fp_gxp = s_gxv_sh.fp;
    c.fp_opaque_gxp = s_gxv_sh.fo;
    c.vertex_arena_bytes = 8u << 20;
    c.clear_depth = 0.0f;
    c.debug = 0; /* Triple-buffered (nbuf=3): prevents >16.7ms spell GPU spikes from snapping 60->30 FPS */
    if (gxv_init(&c) < 0) { s_init_rc = -2; sceKernelSignalSema(s_sema_init, 1); return 0; }
    if (gxv3d_init(s_gxv_sh.v3d_unlit, s_gxv_sh.v3d_lit, s_gxv_sh.v3d_skin, 3u << 20) == 0) {
        Gxv3dLayout lay;
        memset(&lay, 0, sizeof(lay));
        lay.stride = (uint16_t)sizeof(ToaV3d);
        lay.pos_fmt = GXV3D_F32; lay.pos_off = 0;  lay.pos_scale = 1.0f;
        lay.uv_fmt  = GXV3D_F32; lay.uv_off  = 12; lay.uv_scale  = 1.0f;
        lay.col_off = 20;
        s_v3d_layout = gxv3d_layout(&lay);
        s_v3d_ready = (s_v3d_layout >= 0);
#if TOA_GPU_SKIN4
        if (s_v3d_ready && s_gxv_sh.v3d_skin4 && gxv3d_init_skin4(s_gxv_sh.v3d_skin4) == 0) {
            Gxv3dLayout slay;
            memset(&slay, 0, sizeof(slay));
            slay.stride    = (uint16_t)sizeof(ToaV3dSkin4);
            slay.pos_fmt   = GXV3D_F32; slay.pos_off = 0;  slay.pos_scale = 1.0f;
            slay.uv_fmt    = GXV3D_F32; slay.uv_off  = 12; slay.uv_scale  = 1.0f;
            slay.col_off   = 0xFF;
            slay.nrm_fmt   = GXV3D_S8;  slay.nrm_off = 20; slay.nrm_scale = 1.0f / 127.0f;
            slay.idx_off   = 24;
            slay.w_fmt     = GXV3D_U8;  slay.w_off   = 28; slay.w_count   = 4; slay.w_scale = 1.0f / 255.0f;
            s_v3d_skin4_layout = gxv3d_layout(&slay);
            s_v3d_skin4_ready = (s_v3d_skin4_layout >= 0);
            LOG("GXV3D: skin4 init ok layout=%d\n", s_v3d_skin4_layout);
        }
#endif
        { extern void toa_init_strip_lut_once(void); toa_init_strip_lut_once(); }
        LOG("GXV3D: init ok layout=%d\n", s_v3d_layout);
    } else {
        s_v3d_ready = 0;
        LOG("GXV3D: init failed\n");
    }
    if (gxv_frame_begin() < 0) { s_init_rc = -3; sceKernelSignalSema(s_sema_init, 1); return 0; }
    s_gxv_tex = 1;
    s_gxv_ready = 1;
    gxv_clear(0xFF402010u, 1, 0, 0.f);
    gxv_frame_end();
    s_v3d_cam_valid = 0;
    gxv_frame_begin();
    s_init_rc = s_gxv_tex;
    sceKernelSignalSema(s_sema_init, 1);

    for (;;) {
        uint32_t rd = s_ring_rd;
        uint32_t wr = s_ring_wr;
        if (rd == wr) {
#if TOA_WAVE10_C1_SPIN
            for (int _sp = 0; _sp < 1024; _sp++) {
                if (s_ring_rd != s_ring_wr) break;
                __asm__ volatile("yield");
            }
            if (s_ring_rd != s_ring_wr) continue;
#endif
            s_c1_sleeping = 1;
            __sync_synchronize();
            if (s_ring_rd != s_ring_wr) { s_c1_sleeping = 0; continue; }
            uint64_t tw0 = sceKernelGetProcessTimeWide();
            SceUInt to = 2000;
            sceKernelWaitSema(s_sema_data, 1, &to);
            s_c1_sleeping = 0;
            s_us_c1wait += sceKernelGetProcessTimeWide() - tw0;
            continue;
        }
        __sync_synchronize();
        const uint32_t *hdr = (const uint32_t *)(s_ring_buf + rd);
        uint32_t ch = hdr[0], nbytes = hdr[1];
        if (ch == 0u) {
            __sync_synchronize();
            s_ring_rd = 0u;
            __sync_synchronize();
            if (s_c0_sleeping) sceKernelSignalSema(s_sema_space, 1);
            continue;
        }
        const uint8_t *payload = s_ring_buf + rd + 16u;
        if (ch == 5u) {
            uint32_t m = 0; if (nbytes >= 4u) memcpy(&m, payload, 4);
            s_p3_masked = (int)(m & 1u);
            if (!s_p3_masked && s_p3_active) p3_drain_all();
        } else if (ch == 2u) {
            if (s_p3_masked) { p3_park(payload, nbytes, 0); }
            else { if (s_p3_active) p3_drain_all(); s_gif_img_rem = 0; parse_gif(payload, nbytes >> 4); s_gif_img_rem = 0; }
        } else if (ch == 4u) {
            if (s_p3_masked) { p3_park(payload, nbytes, 1); }
            else { if (s_p3_active) p3_drain_all(); parse_seg_stream(2u, payload, nbytes); }
        } else if (ch == 1u) {
            s_gif_img_rem = 0; s_vif_cl = 1; s_vif_wl = 1; s_vif_direct_rem = 0; s_vif_tail_n = 0;
            parse_vif1((const uint32_t *)payload, nbytes >> 2);
            vif1_flush_ring_ptrs();
            s_gif_img_rem = 0; s_vif_direct_rem = 0; s_vif_tail_n = 0;
            if (!s_p3_masked && s_p3_active) p3_drain_all();
        } else if (ch == 3u) {
            parse_seg_stream(1u, payload, nbytes);
            if (!s_p3_masked && s_p3_active) p3_drain_all();
        } else if (ch == 7u) {
#if TOA_WAVE21_FENCE_FLUSH
            j3d_flush();
#endif
            __sync_synchronize();
            s_frm_cons++;
            __sync_synchronize();
            if (s_c0_sleeping) sceKernelSignalSema(s_sema_space, 1);
        }
        uint32_t padded = (nbytes + 15u) & ~15u;
        __sync_synchronize();
        s_ring_rd = rd + 16u + padded;
        __sync_synchronize();
        if (s_c0_sleeping) sceKernelSignalSema(s_sema_space, 1);
    }
    return 0;
}

int toa_vita_gfx_init(char *err, unsigned errlen) {
    if (s_gxv_ready) return s_gxv_tex;
    s_ring_buf = (uint8_t *)malloc(GFX_RING_BYTES);
    if (!s_ring_buf) return -4;
    s_ring_wr = s_ring_rd = 0;
    s_sema_data  = sceKernelCreateSema("toa_gd", 0, 0, 1, NULL);
    s_sema_space = sceKernelCreateSema("toa_gs", 0, 0, 1, NULL);
    s_sema_init  = sceKernelCreateSema("toa_gi", 0, 0, 1, NULL);
    s_init_err = err; s_init_errlen = errlen; s_init_rc = 0;
    s_c2_go   = sceKernelCreateSema("toa_c2g", 0, 0, 16, NULL);
    s_c2_done = sceKernelCreateSema("toa_c2d", 0, 0, 16, NULL);
    s_c2_thr  = sceKernelCreateThread("toa_gfx_c2", gfx_core2_thread, 0x10000100, 0x40000, 0, 0x40000, NULL);
    if (s_c2_thr >= 0) sceKernelStartThread(s_c2_thr, 0, NULL);
    s_gfx_thr = sceKernelCreateThread("toa_gfx_w", gfx_worker_thread, 0x10000100, 0x40000, 0, 0x20000, NULL);
    if (s_gfx_thr < 0) return -5;
    sceKernelStartThread(s_gfx_thr, 0, NULL);
    sceKernelWaitSema(s_sema_init, 1, NULL);
    LOG("BUILD: %s %s FLAGS(full_hash=%d direct_tex=%d clut_fast=%d tex8=%d dsrc=%d/%d dorig=%d aabb=%d auto_vol=%d zc_inl=%d pord=%d ringrw=%d zcsmp=%d pfast=%d pref=%d w28s=%d w28t=%d w29p=%d w30p=%d w30m=%d w31p=%d w31c=%d w32s=%d w32a=%d w33d=%d w33r=%d w34b=%d w35=1 w36=1 w37=1 w38=1)\n",
        __DATE__, __TIME__, TOA_WAVE23_FULL_TEX_HASH, TOA_WAVE11_DIRECT_TEX, TOA_WAVE13_CLUT_FAST,
        TOA_WAVE23_TEX_8WAY, TOA_WAVE17_SRC_TEX_CACHE, TOA_WAVE23_DSRC_8WAY, TOA_WAVE26_DSRC_ORIG_PTR, TOA_WAVE23_AABB_CACHE, TOA_WAVE23_AUTO_VOL_FIX, TOA_WAVE23_ZC_INLINE_PKT, TOA_WAVE23_PEND_ORDER_FIX,
        TOA_WAVE24_RING_REWIND, TOA_WAVE24_ZC_SAMPLE, TOA_WAVE17_PEND_FAST, TOA_WAVE25_PEND_REFCOUNT, TOA_WAVE28_GPU_SKIN_FAST, TOA_WAVE28_TEX_DIM_REUSE, TOA_WAVE29_SAMEF_PAL_COPY, TOA_WAVE30_PEND_PARTIAL_EVICT, TOA_WAVE30_MPG47_FAST_VERT, TOA_WAVE31_PEND_2048, TOA_WAVE31_EXACT_CLUT_SPAN, TOA_WAVE32_PEND_SUBRECT, TOA_WAVE32_2D_ATEST, TOA_WAVE33_DIRECT_HISTORY, TOA_WAVE33_SUBRECT_DEDUP, TOA_WAVE34_ADD_FX_B2W);
    return s_init_rc;
}
extern uint32_t svc_pad_last_buttons(void);
static int s_dbg_render_mode = 0; /* 0=normal, 1=3D wireframe+notex, 2=3D flat notex */
static int s_dbg_combo_prev = 0;
static int s_snap_down_prev = 0, s_snap_draws = 0, s_snap_dumps = 0, s_snap_van_done = 0;
static uint64_t s_snap_seen[24];
static uint32_t s_snap_dumped_tbp[2];

static void snap_dump_vram_tex(const char *path) {
    flush_pending_uploads();
    int full_w = 1 << (g_tw ? g_tw : 8), full_h = 1 << (g_th ? g_th : 8);
    if (full_w > 512) full_w = 512; if (full_h > 512) full_h = 512;
    FILE *df = fopen(path, "wb");
    if (!df) return;
    fprintf(df, "P6\n%d %d\n255\n", full_w, full_h);
    uint32_t pal[256];
    int is_pal = (g_tpsm == 0x13 || g_tpsm == 0x14 || g_tpsm == 0x1B || g_tpsm == 0x24 || g_tpsm == 0x2C);
    if (is_pal) vita_build_pal(pal, NULL, NULL, NULL);
    static uint8_t drow[512 * 3];
    for (int dy = 0; dy < full_h; dy++) {
        for (int dx = 0; dx < full_w; dx++) {
            uint32_t c = 0xFFFFFFFFu;
            if (g_tpsm == 0x13) c = pal[g_vram[addr8(g_tbp0, g_tbw, (uint32_t)dx, (uint32_t)dy)]];
            else if (g_tpsm == 0x14) {
                uint32_t na = addr4_nib(g_tbp0, g_tbw, (uint32_t)dx, (uint32_t)dy);
                uint8_t idx = (na & 1) ? (g_vram[na >> 1] >> 4) : (g_vram[na >> 1] & 0x0Fu);
                c = pal[idx & 15u];
            } else if (g_tpsm == 0x00) memcpy(&c, g_vram + addr32(g_tbp0, g_tbw, (uint32_t)dx, (uint32_t)dy), 4);
            else if (g_tpsm == 0x02) { uint16_t v16; memcpy(&v16, g_vram + addr16(g_tbp0, g_tbw, (uint32_t)dx, (uint32_t)dy), 2); c = rgba16_to_32(v16); }
            drow[dx * 3 + 0] = (uint8_t)(c & 0xFFu);
            drow[dx * 3 + 1] = (uint8_t)((c >> 8) & 0xFFu);
            drow[dx * 3 + 2] = (uint8_t)((c >> 16) & 0xFFu);
        }
        fwrite(drow, 1, (size_t)full_w * 3u, df);
    }
    fclose(df);
    LOG("SNAP_PPM %s f=%d tbp=0x%x tbw=%u tpsm=0x%x %dx%d cbp=0x%x clm=0x%llx\n",
        path, g_frame_no, g_tbp0, g_tbw, g_tpsm, full_w, full_h, g_cbp, (unsigned long long)g_clamp1);
}

extern uint64_t hle_frame;
extern int hle_vblank_hz;
extern volatile int g_vita_turbo;
extern int sceDisplayWaitVblankStart(void);
static void vita_present_frame(void) {
    if (!s_gxv_ready) return;
    extern volatile int g_toa_overlay_open;
    uint32_t frm_3d = s_draws_3d - s_frm_3d_prev;
    s_frm_3d_prev = s_draws_3d;
    uint32_t frm_2d = s_draws_2d - s_frm_2d_prev;
    s_frm_2d_prev = s_draws_2d;
    if (frm_3d > 0u) {
        s_had_3d_prev = 1; s_voronoi_captured = 0; s_voronoi_log = 0;
    } else if (s_had_3d_prev && !s_voronoi_captured) {
        /* Capture the last live 3D frame BEFORE gxv_frame_end() overwrites G.presented with a black/loading frame */
        if (!s_voronoi_tex) s_voronoi_tex = gxv_tex_create(256, 256);
        if (s_voronoi_tex > 0 && gxv_capture_fb(s_voronoi_tex) == 0) s_voronoi_captured = 1;
    }
    s_frm_voronoi_skip = 0u;
    g_voronoi_fast = 0;
    /* Auto-Loading Turbo: uncap VBlank during pure black/loading screens with active disc reads */
    g_auto_load_turbo = (frm_3d == 0u && frm_2d <= 8u && !g_toa_overlay_open &&
                         g_last_disc_read_frame > 0ull && hle_frame >= g_last_disc_read_frame &&
                         (hle_frame - g_last_disc_read_frame) <= 30ull) ? 1 : 0;
    if (__builtin_expect(g_vita_turbo, 0) && (g_frame_no & 3u) != 0u) return;
    static uint32_t s_shot_idx = 0;
    static int s_dual_shot_state = 0;      /* 0=idle, 1=save wireframe shot & restore */
    static int s_dual_shot_saved_mode = 0;
    int take_shot = 0;
    {
        static int s_dbg_combo_prev = 0;
        static int s_shot_combo_prev = 0;
        uint32_t btn = svc_pad_last_buttons();
        int wcombo = ((btn & 0x0011u) == 0x0011u); /* SCE_CTRL_SELECT | SCE_CTRL_UP */
        if (wcombo && !s_dbg_combo_prev && s_dual_shot_state == 0) {
            s_dbg_render_mode = (s_dbg_render_mode + 1) % 3;
            gxv_set_wireframe(s_dbg_render_mode == 1);
            LOG("DBG_RENDER_MODE=%d (0=norm 1=wire+notex 2=flat+notex)\n", s_dbg_render_mode);
        }
        s_dbg_combo_prev = wcombo;
        int scombo = ((btn & 0x0041u) == 0x0041u); /* SCE_CTRL_SELECT | SCE_CTRL_DOWN */
        if (scombo && !s_shot_combo_prev && s_dual_shot_state == 0) {
            take_shot = 1;
            s_shot_wire_pend = 3;
            s_shot_dbg_cnt = 0;
        }
        s_shot_combo_prev = scombo;
    }
    j3d_flush(); b3d_flush(); ink_flush();
    if (__builtin_expect(s_shot_wire_pend > 0, 0)) {
        LOG("SHOT_FRM f=%d fbp=0x%x prev=0x%x d2d=%u d3d=%u sk_fbp=%u sk_off=%u fbmsk=0x%x t1=0x%llx\n",
            g_frame_no, g_fbp, g_prev_fbp, s_draws_2d, frm_3d, s_skip_fbp, s_skip_offtex, g_fbmsk, (unsigned long long)g_test1);
        s_shot_wire_pend--;
        s_shot_dbg_cnt = 0;
    }
    for (int _di = 0; _di < s_defer_tex_n; _di++) { if (s_vt_tex == s_defer_tex[_di]) { s_vt_tex = 0; s_vt_frame_ptr = NULL; } gxv_tex_destroy(s_defer_tex[_di]); }
    s_defer_tex_n = 0;
#if TOA_WAVE19_SAFE_ZC
    pend_snapshot_zc();
#endif
    {
        extern volatile int g_toa_overlay_open;
        extern void toa_overlay_tick(void);
        extern void toa_overlay_draw(void);
        toa_overlay_tick();
        if (g_toa_overlay_open) toa_overlay_draw();
    }
    uint64_t tp0 = sceKernelGetProcessTimeWide();
    gxv_frame_end();
    if (s_dual_shot_state == 1) {
        extern int gxv_save_screenshot(const char *path);
        char spath[96];
        snprintf(spath, sizeof(spath), "ux0:data/toa/shots/shot_%04u_f%d_wire.ppm", s_shot_idx, g_frame_no);
        gxv_save_screenshot(spath);
        s_dbg_render_mode = s_dual_shot_saved_mode;
        gxv_set_wireframe(s_dbg_render_mode == 1);
        s_dual_shot_state = 0;
    } else if (take_shot) {
        extern int gxv_save_screenshot(const char *path);
        char spath[96];
        snprintf(spath, sizeof(spath), "ux0:data/toa/shots/shot_%04u_f%d_norm.ppm", ++s_shot_idx, g_frame_no);
        gxv_save_screenshot(spath);
        s_dual_shot_saved_mode = s_dbg_render_mode;
        s_dbg_render_mode = 1;
        gxv_set_wireframe(1);
        s_dual_shot_state = 1;
    }
    /* Pass 21b: pace real wall-clock to virtual PS2 VBlanks (bypassed during SELECT+R turbo) */
    {
        static uint64_t s_pace_t0 = 0, s_pace_hf0 = 0;
        static uint32_t s_vpf_rgen = 0;
        uint64_t now_p = sceKernelGetProcessTimeWide();
        uint64_t hf = hle_frame;
        /* Pass 21c: SLUS-21386 is USA NTSC 60 Hz (hle_sched.c defaults hle_vblank_hz=50 PAL) */
        uint64_t vb_us = 16667ULL;
        if (s_vpf_rgen != g_vita_resume_gen) {
            s_vpf_rgen = g_vita_resume_gen;
            s_pace_t0 = 0;
        }
        if (g_vita_turbo || g_voronoi_fast || g_auto_load_turbo) {
            s_pace_t0 = 0;
        } else if (!s_pace_t0 || hf < s_pace_hf0) {
            s_pace_t0 = now_p;
            s_pace_hf0 = hf;
        } else {
            uint64_t ps2_us = (hf - s_pace_hf0) * vb_us;
            uint64_t real_us = now_p - s_pace_t0;
            if (real_us > ps2_us + 50000ULL || ps2_us > real_us + 100000ULL) {
                /* Fell behind (heavy town / loading) or virtual clock jumped during unpresented load: re-anchor */
                s_pace_t0 = now_p;
                s_pace_hf0 = hf;
            } else {
                int _waits = 0;
                uint32_t _wk = hle_where; hle_where = 0xF0000024u;
                while (real_us + 4000ULL < ps2_us && _waits < 4) {
                    sceDisplayWaitVblankStart();
                    now_p = sceKernelGetProcessTimeWide();
                    real_us = now_p - s_pace_t0;
                    _waits++;
                }
                hle_where = _wk;
            }
        }
    }
    s_v3d_cam_valid = 0;
    gxv_frame_begin();
    gxv_clear(0xFF000000u, 1, 1, 0.0f);
    (void)tp0;
    if (g_frame_no > 0 && (g_frame_no % 30) == 0) {
        static uint64_t s_p30_t0 = 0;
        static GxvStats s_p30_gs = {0};
        uint64_t now30 = sceKernelGetProcessTimeWide();
        GxvStats gs; gxv_stats(&gs);
        if (s_p30_t0 > 0 && now30 > s_p30_t0) {
            uint64_t dt_us = now30 - s_p30_t0;
            uint32_t fps10 = (uint32_t)((300000000ULL + dt_us / 2ULL) / dt_us);
            if (fps10 < 560u || (g_frame_no % 150) == 0) {
                uint32_t d_gxm = gs.gxm_draws - s_p30_gs.gxm_draws;
                uint32_t d_opq = gs.fp_opaque_draws - s_p30_gs.fp_opaque_draws;
                uint32_t d_dsc = gs.fp_discard_draws - s_p30_gs.fp_discard_draws;
                uint32_t d_vtx = gs.verts - s_p30_gs.verts;
                uint32_t d_beg = gs.us_begin - s_p30_gs.us_begin;
                uint32_t d_end = gs.us_end - s_p30_gs.us_end;
                uint32_t d_dq  = gs.us_dq - s_p30_gs.us_dq;
                uint32_t d_gtx = gs.us_tex - s_p30_gs.us_tex;
                LOG("PERF30 f=%d fps=%u.%u dt=%ums | d2d=%u d3d=%u(v3d=%u) gxm=%u(opq=%u dsc=%u atf=%u/%u) vtx=%u | tex=%u/%u(cs=%u) | c0s=%ums c1w=%ums dma=%ums | gxm_ms(b=%u e=%u dq=%u tx=%u) | p1_us(vif=%u gif=%u up=%u cu=%u eq=%u tex=%u em=%u c2w=%u stl=%u st=%u sk=%u)\n",
                    g_frame_no, fps10 / 10u, fps10 % 10u, (unsigned)(dt_us / 1000ULL),
                    s_draws_2d / 30u, s_draws_3d / 30u, s_draws_v3d / 30u, d_gxm / 30u, d_opq / 30u, d_dsc / 30u,
                    s_atest_fast_blend / 30u, s_atest_fast_opq / 30u, d_vtx / 30u,
                    s_tex_hits / 30u, s_tex_miss, s_tex_clut_swap,
                    (unsigned)(s_us_c0stall / 1000ULL), (unsigned)(s_us_c1wait / 1000ULL), (unsigned)(s_us_dma / 1000ULL),
                    d_beg / 1000u, d_end / 1000u, d_dq / 1000u, d_gtx / 1000u,
                    (unsigned)s_p1_vif, (unsigned)s_p1_gif, (unsigned)s_p1_up, (unsigned)s_p1_cull, (unsigned)s_p1_enq, (unsigned)s_p1_tex,
                    (unsigned)s_p1_emit, (unsigned)s_p1_c2w, (unsigned)s_p1_steal, (unsigned)s_p2_stat, (unsigned)s_p2_skin);
                if (s_tex_miss >= 100u) {
#if TOA_WAVE17_SRC_TEX_CACHE
                    LOG("TEX_MISS f=%d tot=%u m0=%u p8=%u p4=%u p32=%u oth=%u rgn=%u evsf=%u rec=%u dir=%u dsrc=%u/%u/%u(h=%u) pcnt=%u\n",
                        g_frame_no, s_tex_miss, s_tex_miss_m0, s_tm_p8, s_tm_p4, s_tm_p32, s_tm_oth,
                        s_tm_rgn, s_tm_evsf, s_tm_recreate, s_tm_direct, s_dsrc_hits, s_dsrc_cs, s_dsrc_miss, s_dsrc_hist_hits, s_pend_cnt);
#else
                    LOG("TEX_MISS f=%d tot=%u m0=%u p8=%u p4=%u p32=%u oth=%u rgn=%u evsf=%u rec=%u dir=%u\n",
                        g_frame_no, s_tex_miss, s_tex_miss_m0, s_tm_p8, s_tm_p4, s_tm_p32, s_tm_oth,
                        s_tm_rgn, s_tm_evsf, s_tm_recreate, s_tm_direct);
#endif
                }
                if (s_p1_vif >= 25000u) {
                    LOG("P1_BREAK f=%d vif=%u mpg47=%u p3=%u vum=%u tail=%u c1b=%u c2s=%u nseg=%u tvh=%u tvc=%u\n",
                        g_frame_no, (unsigned)s_p1_vif, (unsigned)s_p1_mpg47, (unsigned)s_p1_p3,
                        (unsigned)s_p1_vum, (unsigned)s_p1_tail, (unsigned)s_p1_c1b, (unsigned)s_p1_c2s,
                        s_p1_nseg, s_p1_tvh, s_p1_tvc);
                }
                if (s_p1_up >= 5000u) {
                    LOG("UP_PROF f=%d up=%u swz=%u(%uKB fo=%u fr=%u fa=%u fs=%u dr=%u) hit=%u pkb=%u tbkb=%u ptop=%uKB big=%uKB(dbp=0x%x %ux%u psm=%u)\n",
                        g_frame_no, (unsigned)s_p1_up, s_up_swz, s_up_swz_kb, s_up_swz_fo, s_up_swz_fr, s_up_swz_fa, s_up_swz_fs, s_up_swz_dr,
                        s_up_hit, s_up_pend_kb, s_up_tbuf_kb,
                        s_pend_top >> 10, s_up_big_kb, s_up_big_dbp, s_up_big_rw, s_up_big_rh, s_up_big_dpsm);
                }
#if TOA_WAVE14_C0_PROF
                {
                    uint64_t d_sysc = hle_stat_syscalls - s_prev_sysc;
                    uint64_t d_sw   = hle_stat_switches - s_prev_sw;
                    uint64_t d_ic   = hle_stat_intr     - s_prev_ic;
                    char s3[96];
                    hle_sysc_top3_str(s3, sizeof(s3), 30u);
                    LOG("C0_PROF f=%d dma(n=%u/f kb=%u/f zc=%u/f m0=%u/f w=%uus/f cp=%uus/f) sysc=%u/f[%s] sw=%u/f ic=%u/f\n",
                        g_frame_no, s_dma_calls / 30u,
                        (unsigned)(s_dma_bytes / (30u * 1024u)), (unsigned)(s_dma_zc_bytes / (30u * 1024u)),
                        (unsigned)(s_dma_m0_bytes / (30u * 1024u)),
                        (unsigned)(s_dma_us_walk / 30u), (unsigned)(s_dma_us_copy / 30u),
                        (unsigned)(d_sysc / 30u), s3, (unsigned)(d_sw / 30u), (unsigned)(d_ic / 30u));
                }
#endif
            }
        }
        s_p30_t0 = now30;
        s_p30_gs = gs;
        s_prev_sysc = hle_stat_syscalls; s_prev_sw = hle_stat_switches; s_prev_ic = hle_stat_intr;
        s_draws_2d = s_draws_3d = s_draws_v3d = s_frm_3d_prev = s_frm_2d_prev = 0;
        s_atest_fast_blend = s_atest_fast_opq = 0;
        s_tex_hits = s_tex_miss = s_tex_miss_m0 = s_tex_clut_swap = 0;
        s_tm_p8 = s_tm_p4 = s_tm_p32 = s_tm_oth = s_tm_rgn = s_tm_evsf = s_tm_recreate = s_tm_direct = 0;
#if TOA_WAVE17_SRC_TEX_CACHE
        s_dsrc_hits = s_dsrc_cs = s_dsrc_miss = s_dsrc_hist_hits = 0;
#endif
        s_us_c0stall = s_us_c1wait = s_us_dma = 0;
        s_dma_calls = 0; s_dma_bytes = s_dma_zc_bytes = s_dma_m0_bytes = s_dma_us_walk = s_dma_us_copy = 0;
        s_p1_up = s_p1_cull = s_p1_tex = s_p1_enq = s_p1_emit = s_p1_c2w = s_p1_vif = s_p1_gif = s_p2_stat = s_p2_skin = s_p1_steal = 0;
        s_p1_vum = s_p1_tail = s_p1_mpg47 = s_p1_p3 = s_p1_c1b = s_p1_c2s = 0;
        s_p1_nseg = s_p1_tvh = s_p1_tvc = 0;
        s_up_hit = s_up_swz = s_up_swz_kb = s_up_tbuf_kb = s_up_pend_kb = s_up_big_kb = 0;
        s_up_swz_fo = s_up_swz_fr = s_up_swz_fa = s_up_swz_fs = s_up_swz_dr = 0;
    }
}
#endif

static void gs_write_reg(uint32_t addr, uint64_t v) {
    switch (addr) {
    case 0x00: g_cur_prim = (uint32_t)(v & 0x7FFu); break;
    case 0x01: g_cur_rgba = (uint32_t)(v & 0xFFFFFFFFu); break;
    case 0x05:
        if ((g_cur_prim & 7u) == 6 && !(g_cur_prim & 0x50u) && (g_fbp == 0u || g_fbp == 0xe00u) && g_xyoff_x == 0 && g_xyoff_y == 0 && (v & 0xFFFFu) == 0x2000u) {
            int rgb_masked = ((g_fbmsk & 0x00FFFFFFu) == 0x00FFFFFFu);
            int zb_only = ((g_test1 & 1u) && (((g_test1 >> 1) & 7u) == 0u) && (((g_test1 >> 12) & 3u) == 2u));
            if (rgb_masked || zb_only) {
#ifndef HLE_HOST
                if (s_gxv_ready && !g_zmsk) {
                    j3d_flush(); b3d_flush(); ink_flush();
                    gxv_clear(0u, 0, 1, 0.0f);
                    static int s_mzc_last = -100;
                    if (g_frame_no - s_mzc_last >= 60 || g_frame_no < s_mzc_last) {
                        s_mzc_last = g_frame_no;
                        LOG("MID_ZCLEAR f=%d fbp=0x%x fbmsk=0x%x t1=0x%llx\n",
                            g_frame_no, g_fbp, g_fbmsk, (unsigned long long)g_test1);
                    }
                }
#endif
                break;
            }
            #ifdef HLE_HOST
                if (g_frame_no==240||g_frame_no==420||g_frame_no==720||g_frame_no==780||g_frame_no==840||g_frame_no==900||g_frame_no==1000||g_frame_no==1200||g_frame_no==1300||g_frame_no==1500||g_frame_no==1800||g_frame_no==2100||g_frame_no==2400) dump_ppm(g_frame_no);
#else
                vita_present_frame();
#endif
            g_frame_no++;
            g_prev_fbp = g_fbp; g_prev_fbw = g_fbw ? g_fbw : 8; 
#ifdef HLE_HOST
{ uint32_t z=0; for(int cy=0;cy<448;cy++) for(int cx=0;cx<512;cx++) memcpy(g_vram+addr32(g_fbp,g_prev_fbw,cx,cy),&z,4); }
#endif

        }
        break;
    case 0x06:
        g_tbp0 = (uint32_t)(v & 0x3FFFu);
        g_tbw  = (uint32_t)((v >> 14) & 0x3Fu);
        g_tpsm = (uint32_t)((v >> 20) & 0x3Fu);
        g_tw   = (uint32_t)((v >> 26) & 0xFu);
        g_th   = (uint32_t)((v >> 30) & 0xFu);
        g_tcc  = (uint32_t)((v >> 34) & 1u);
        g_tfx  = (uint32_t)((v >> 35) & 3u);
        g_cbp  = (uint32_t)((v >> 37) & 0x3FFFu);
        g_cpsm = (uint32_t)((v >> 51) & 0xFu);
        g_csa  = (uint32_t)((v >> 56) & 0x1Fu);
        if (g_tpsm < 32) g_seen_tpsm |= (1u << g_tpsm);
        if (g_cpsm < 32) g_seen_cpsm |= (1u << g_cpsm);
        break;
    case 0x08: g_clamp1 = v; g_seen_clamp |= (1u << ((uint32_t)(v & 3u) | (((uint32_t)((v >> 2) & 3u)) << 2))); break;
    case 0x14: g_tex1 = v; break;
    case 0x18: g_xyoff_x = (uint32_t)(v & 0xFFFFu); g_xyoff_y = (uint32_t)((v >> 32) & 0xFFFFu); break;
    case 0x42: g_alpha1 = v; break;
    case 0x47: g_test1 = v; break;
    case 0x3B: g_texa = v; break;
    case 0x4E: g_zbp = (uint32_t)(v & 0x1FFu) * 32u; g_zmsk = (int)((v >> 32) & 1u); break;
    case 0x4C: g_fbp = (uint32_t)(v & 0x1FFu) * 32; g_fbw = (uint32_t)((v >> 16) & 0x3Fu); g_fpsm = (uint32_t)((v >> 24) & 0x3Fu); g_fbmsk = (uint32_t)(v >> 32); mark_host_ct32(g_fbp, 0); break;
    case 0x50:
        g_sbp = (uint32_t)(v & 0x3FFFu);
        g_dbp = (uint32_t)((v >> 32) & 0x3FFFu);
        g_dbw = (uint32_t)((v >> 48) & 0x3Fu);
        g_dpsm = (uint32_t)((v >> 56) & 0x3Fu);
        if (g_dpsm < 32) g_seen_dpsm |= (1u << g_dpsm);
        break;
    case 0x51: g_dsax = (uint32_t)((v >> 32) & 0x7FFu); g_dsay = (uint32_t)((v >> 48) & 0x7FFu); break;
    case 0x52: g_rrw = (uint32_t)(v & 0xFFFu); g_rrh = (uint32_t)((v >> 32) & 0xFFFu); break;
    case 0x53: g_trx_x = g_trx_y = 0; g_trx_active = ((v & 3u) == 0);
#ifndef HLE_HOST
        s_trx_buf_on = 0;
        if ((v & 3u) == 0u) {
            mark_host_ct32_range(g_dbp, g_dbw, g_rrw, g_rrh, (g_dpsm == 0x00u && g_rrw > 0u && g_rrh > 0u));
        } else if ((v & 3u) == 2u) {
            mark_host_ct32_range(g_dbp, g_dbw, g_rrw, g_rrh, 0);
            if (__builtin_expect(s_shot_wire_pend, 0) && s_shot_dbg_cnt < 96) {
                s_shot_dbg_cnt++;
                LOG("SHOT_TRX2 f=%d sbp=0x%x dbp=0x%x dpsm=0x%x rr=%ux%u\n", g_frame_no, g_sbp, g_dbp, g_dpsm, g_rrw, g_rrh);
            }
            if (g_dbp != 0u && g_dbp != 0xe00u && (g_sbp < 0x1c00u || is_offscreen_tbp(g_sbp))) {
                mark_offscreen_fbp(g_dbp);
            }
        }
#endif
        break;
    }
}

static uint32_t *g_buf;
static size_t g_buf_cap;
static void buf_ensure(size_t nw) {
    if (nw <= g_buf_cap) return;
    size_t nc = g_buf_cap ? g_buf_cap : 65536;
    while (nc < nw) nc *= 2;
    g_buf = (uint32_t *)realloc(g_buf, nc * 4);
    g_buf_cap = nc;
}
static inline const uint8_t *gfx_ptr(uint32_t a) {
    if (a & 0x80000000u) return hle_spr + (a & 0x3FF0u);
    uint32_t p = a & 0x1FFFFFF0u;
    return (p < 0x02000000u) ? (hle_ram + p) : NULL;
}

static void parse_gif(const uint8_t *p, uint32_t nqw) {
    uint32_t i = 0;
#ifndef HLE_HOST
    if (s_gif_img_rem > 0u) {
        uint32_t take = (s_gif_img_rem <= nqw) ? s_gif_img_rem : nqw;
        PROF_T0(_tu);
        gs_upload_image(p, take);
        PROF_ADD(s_us_up, _tu);
        s_gif_img_rem -= take;
        i += take;
    }
#endif
    while (i < nqw) {
        uint64_t lo, hi;
        memcpy(&lo, p + i * 16, 8);
        memcpy(&hi, p + i * 16 + 8, 8);
        i++;
        uint32_t nloop = (uint32_t)(lo & 0x7FFFu);
        uint32_t flg   = (uint32_t)((lo >> 58) & 3u);
        uint32_t nreg  = (uint32_t)((lo >> 60) & 0xFu);
        if (nreg == 0) nreg = 16;
        if ((lo >> 46) & 1u) g_cur_prim = (uint32_t)((lo >> 47) & 0x7FFu);
        if (flg == 2 || flg == 3) {
            uint32_t take = (i + nloop <= nqw) ? nloop : (nqw - i);
            {
#ifndef HLE_HOST
 PROF_T0(_tu); P1_T0(_p1u2); gs_upload_image(p + i * 16, take); PROF_ADD(s_us_up, _tu); P1_ADD(s_p1_up, _p1u2);
 s_gif_img_rem = nloop - take;
#else
 gs_upload_image(p + i * 16, take);
#endif
 }
            i += take;
        } else if (flg == 0) {
            for (uint32_t l = 0; l < nloop && i < nqw; l++) {
                for (uint32_t r = 0; r < nreg && i < nqw; r++, i++) {
                    uint32_t reg = (uint32_t)((hi >> (r * 4)) & 0xFu);
                    if (reg == 0xE) {
                        uint64_t dlo, dhi;
                        memcpy(&dlo, p + i * 16, 8);
                        memcpy(&dhi, p + i * 16 + 8, 8);
                        gs_write_reg((uint32_t)(dhi & 0xFFu), dlo);
                    } else if (reg == 0x0) {
                        uint64_t dlo; memcpy(&dlo, p + i * 16, 8);
                        gs_write_reg(0x00, dlo);
                    } else if (reg == 0x5) {
                        uint64_t dlo; memcpy(&dlo, p + i * 16, 8);
                        gs_write_reg(0x05, dlo);
                    }
                }
            }
        } else {
            uint32_t q = (nloop * nreg + 1) / 2;
            i += (i + q <= nqw) ? q : (nqw - i);
        }
    }
}

#ifndef HLE_HOST
static void p3_step_packet(void) {
    if (!s_p3_active) return;
    uint32_t seg_n = 1u;
    const GfxSegDesc *descs = NULL;
    const uint8_t *inl_base = NULL;
    if (s_p3_is_seg) {
        if (s_p3_nbytes < 8u) { s_p3_active = 0; return; }
        memcpy(&seg_n, s_p3_buf, 4);
        if (8u + seg_n * (uint32_t)sizeof(GfxSegDesc) > s_p3_nbytes) { s_p3_active = 0; return; }
        descs = (const GfxSegDesc *)(s_p3_buf + 8u);
        inl_base = s_p3_buf + 8u + seg_n * (uint32_t)sizeof(GfxSegDesc);
    }
    while (s_p3_seg_i < seg_n) {
        const uint8_t *src;
        uint32_t nqw;
        if (s_p3_is_seg) {
            uint32_t nb = descs[s_p3_seg_i].nb;
            uint32_t off = descs[s_p3_seg_i].off;
            int is_probe = (off != 0xFFFFFFFFu && (off & 0x80000000u) != 0u);
            src = (off == 0xFFFFFFFFu || is_probe) ? (inl_base + s_p3_inl_off) : (hle_ram + off);
#if TOA_WAVE22_AUTO_VOL_ZC
            if (is_probe && s_p3_qw_off == 0u && nb >= 4u) {
#if TOA_WAVE23_ZC_SHADOW_PROBE
                uint32_t poff = off & 0x01FFFFFFu;
                uint32_t s1 = zc_sig3(hle_ram + poff, nb);
                if (s1 != descs[s_p3_seg_i].sig) zc_mark_volatile(poff, nb, 2u, descs[s_p3_seg_i].sig, s1);
                else zc_mark_verified(poff, nb);
#endif
            } else if (off != 0xFFFFFFFFu && s_p3_qw_off == 0u && nb >= 4u
#if TOA_WAVE24_ZC_SAMPLE
                       && descs[s_p3_seg_i].sig != 0u
#endif
            ) {
                uint32_t s1 = zc_sig3(src, nb);
#if TOA_WAVE24_ZC_SAMPLE
                s1 |= 1u;
#endif
                if (s1 != descs[s_p3_seg_i].sig) zc_mark_volatile(off, nb, 2u, descs[s_p3_seg_i].sig, s1);
            }
#endif
            nqw = nb >> 4;
            if (nqw == 0u) {
                if (off == 0xFFFFFFFFu || is_probe) s_p3_inl_off += nb;
                s_p3_seg_i++; s_p3_qw_off = 0;
                continue;
            }
        } else {
            src = s_p3_buf;
            nqw = s_p3_nbytes >> 4;
            if (nqw == 0u) { s_p3_active = 0; return; }
        }
        uint32_t i = s_p3_qw_off;
        int hit_eop = 0;
        if (s_p3_img_rem > 0u && i < nqw) {
            uint32_t take = (s_p3_img_rem <= (nqw - i)) ? s_p3_img_rem : (nqw - i);
            PROF_T0(_tu); P1_T0(_p1u2);
            gs_upload_image(src + i * 16u, take);
            PROF_ADD(s_us_up, _tu); P1_ADD(s_p1_up, _p1u2);
            s_p3_img_rem -= take;
            i += take;
            if (s_p3_img_rem == 0u && s_p3_tag_eop) {
                s_p3_tag_eop = 0;
                hit_eop = 1;
            }
        }
        while (!hit_eop && i < nqw) {
            uint64_t lo, hi;
            memcpy(&lo, src + i * 16u, 8);
            memcpy(&hi, src + i * 16u + 8, 8);
            i++;
            uint32_t nloop = (uint32_t)(lo & 0x7FFFu);
            uint32_t eop   = (uint32_t)((lo >> 15) & 1u);
            uint32_t flg   = (uint32_t)((lo >> 58) & 3u);
            uint32_t nreg  = (uint32_t)((lo >> 60) & 0xFu);
            if (nreg == 0u) nreg = 16u;
            if ((lo >> 46) & 1u) g_cur_prim = (uint32_t)((lo >> 47) & 0x7FFu);
            if (flg == 2u || flg == 3u) {
                uint32_t take = (i + nloop <= nqw) ? nloop : (nqw - i);
                if (take > 0u) {
                    PROF_T0(_tu); P1_T0(_p1u2);
                    gs_upload_image(src + i * 16u, take);
                    PROF_ADD(s_us_up, _tu); P1_ADD(s_p1_up, _p1u2);
                }
                i += take;
                s_p3_img_rem = nloop - take;
                if (s_p3_img_rem == 0u) {
                    if (eop) hit_eop = 1;
                } else {
                    s_p3_tag_eop = (int)eop;
                }
            } else if (flg == 0u) {
                for (uint32_t l = 0; l < nloop && i < nqw; l++) {
                    for (uint32_t r = 0; r < nreg && i < nqw; r++, i++) {
                        uint32_t reg = (uint32_t)((hi >> (r * 4)) & 0xFu);
                        if (reg == 0xEu) {
                            uint64_t dlo, dhi;
                            memcpy(&dlo, src + i * 16u, 8);
                            memcpy(&dhi, src + i * 16u + 8, 8);
                            gs_write_reg((uint32_t)(dhi & 0xFFu), dlo);
                        } else if (reg == 0x0u) {
                            uint64_t dlo; memcpy(&dlo, src + i * 16u, 8);
                            gs_write_reg(0x00, dlo);
                        } else if (reg == 0x5u) {
                            uint64_t dlo; memcpy(&dlo, src + i * 16u, 8);
                            gs_write_reg(0x05, dlo);
                        }
                    }
                }
                if (eop) hit_eop = 1;
            } else {
                uint32_t q = (nloop * nreg + 1u) / 2u;
                i += (i + q <= nqw) ? q : (nqw - i);
                if (eop) hit_eop = 1;
            }
        }
        if (i >= nqw) {
            if (s_p3_is_seg && (descs[s_p3_seg_i].off == 0xFFFFFFFFu || (descs[s_p3_seg_i].off & 0x80000000u) != 0u))
                s_p3_inl_off += descs[s_p3_seg_i].nb;
            s_p3_seg_i++;
            s_p3_qw_off = 0;
        } else {
            s_p3_qw_off = i;
        }
        if (hit_eop) break;
    }
    if (s_p3_seg_i >= seg_n) {
        s_p3_active = 0;
        s_p3_img_rem = 0;
        s_p3_tag_eop = 0;
    }
}
static void p3_drain_all(void) {
    int guard = 0;
    while (s_p3_active && guard++ < 4096) p3_step_packet();
    s_p3_active = 0; s_p3_img_rem = 0; s_p3_tag_eop = 0;
}
#endif

static uint32_t g_vu_mem[1024][4];
#define IS_SKIN_MPG(m) ((m) == 0x5b1u || (m) == 0x789u)
static uint32_t g_mpg_end = 0, g_dumped_mask = 0;
#if TOA_WAVE21_VU1_UV_MAT
static uint32_t g_mpg_uv_base = 0;
static inline void mpg_scan_uv_base(uint32_t imm, const uint32_t *ins, uint32_t q) {
    if (imm == 0u) g_mpg_uv_base = 0u;
    for (uint32_t k = 0; k < q; k++) {
        uint32_t lo = ins[k * 2u];
        if ((lo & 0xFFE0FFFFu) == 0x018003C3u) { g_mpg_uv_base = 0x3C3u; }
        else if ((lo & 0xFFE0FFFFu) == 0x018003BCu && g_mpg_uv_base != 0x3C3u) { g_mpg_uv_base = 0x3BCu; }
    }
}
#endif
static uint32_t g_last_pos[256][3], g_last_uv[256][2], g_last_col[256];
static uint32_t g_last_n = 0;
static int g_has_col = 0, g_has_skin = 0, g_has_nrm = 0;
static int8_t g_last_nrm[256][3];
static uint32_t g_last_skin[256][4], g_bone_base = 0, g_bone_cnt = 0;
static const float (*g_pos_ptr)[3] = (const float (*)[3])g_last_pos;
static const float (*g_uv_ptr)[2] = (const float (*)[2])g_last_uv;
static const uint32_t *g_col_ptr = g_last_col;
static const int8_t (*g_nrm_ptr)[3] = g_last_nrm;
static const uint32_t (*g_skin_ptr)[4] = g_last_skin;
static uint32_t g_skin_n = 0, g_uv_n = 0, g_nrm_n = 0, g_col_n = 0;
static const uint32_t *g_uv_raw = NULL;
static uint8_t g_uv_fmt = 0; /* 0=F32_2, 1=F32_4, 2=S16_2, 3=S16_4 */
static inline void materialize_uv_to_last(void) {
    if (!g_has_uv || g_uv_fmt == 0) return;
    uint32_t tk = g_uv_n < 256u ? g_uv_n : 256u;
    if (g_uv_fmt == 1) {
        for (uint32_t k = 0; k < tk; k++) memcpy(&g_last_uv[k][0], g_uv_raw + k * 4u, 8);
    } else if (g_uv_fmt == 2) {
        for (uint32_t k = 0; k < tk; k++) {
            uint32_t pk = g_uv_raw[k];
            float fu = (float)(int16_t)(pk & 0xFFFFu) * (1.0f / 4096.0f);
            float fv = (float)(int16_t)(pk >> 16) * (1.0f / 4096.0f);
            memcpy(&g_last_uv[k][0], &fu, 4); memcpy(&g_last_uv[k][1], &fv, 4);
        }
    } else if (g_uv_fmt == 3) {
        for (uint32_t k = 0; k < tk; k++) {
            uint32_t pk = g_uv_raw[k * 2u];
            float fu = (float)(int16_t)(pk & 0xFFFFu) * (1.0f / 4096.0f);
            float fv = (float)(int16_t)(pk >> 16) * (1.0f / 4096.0f);
            memcpy(&g_last_uv[k][0], &fu, 4); memcpy(&g_last_uv[k][1], &fv, 4);
        }
    }
    g_uv_ptr = (const float (*)[2])g_last_uv; g_uv_fmt = 0;
}

#ifdef HLE_HOST
static float g_zbuf[512 * 448];
static uint32_t g_zbuf_frame = 0xFFFFFFFFu;
#endif
static int g_3d_log = 0;

static void draw_tri_3d(float x0, float y0, float z0, float u0, float v0, const float c0[4],
                        float x1, float y1, float z1, float u1, float v1, const float c1[4],
                        float x2, float y2, float z2, float u2, float v2, const float c2[4],
                        int textured, int blend) {
#ifndef HLE_HOST
    if (s_gxv_ready) {
        float w0 = (z0 > 1e-6f) ? (1.0f / z0) : 1.0f;
        float w1 = (z1 > 1e-6f) ? (1.0f / z1) : 1.0f;
        float w2 = (z2 > 1e-6f) ? (1.0f / z2) : 1.0f;
        GxvVert gv[3] = {
            {x0, y0, z0, w0, vita_pack_rgba(c0), u0, v0, 1.f},
            {x1, y1, z1, w1, vita_pack_rgba(c1), u1, v1, 1.f},
            {x2, y2, z2, w2, vita_pack_rgba(c2), u2, v2, 1.f},
        };
        GxvState st; memset(&st, 0, sizeof(st));
        s_last_tex_trans = 0;
        st.tex = textured ? vita_get_tex() : 0;
        st.linear = 1;
        st.addr_u = ((g_clamp1 & 3u) == 0u || (g_clamp1 & 3u) == 3u) ? GXV_ADDR_WRAP : GXV_ADDR_CLAMP;
        st.addr_v = (((g_clamp1 >> 2) & 3u) == 0u || ((g_clamp1 >> 2) & 3u) == 3u) ? GXV_ADDR_WRAP : GXV_ADDR_CLAMP;
        uint32_t fix_a = ps2_apply_alpha1(&st, blend);
        if (fix_a != 0xFFFFFFFFu) {
            if (fix_a == 0u && ((g_alpha1 >> 6) & 3u) == 1u) return;
            for (int _k = 0; _k < 3; _k++) gv[_k].rgba = (gv[_k].rgba & 0x00FFFFFFu) | (fix_a << 24);
        }
        apply_ps2_atest(&st, textured, 0, s_last_tex_trans);
        st.zfunc = GXV_Z_GEQUAL; st.zwrite = blend ? 0 : 1;
        st.space = GXV_SPACE_GUEST; st.cull = GXV_CULL_NONE; st.color_write = 1;
        gxv_draw(GXV_TRIANGLES, gv, 3, &st);
        return;
    }
#endif

#ifdef HLE_HOST
    if (g_zbuf_frame != g_frame_no) { memset(g_zbuf, 0, sizeof(g_zbuf)); g_zbuf_frame = g_frame_no; }
    int minx = (int)floorf(fminf(x0, fminf(x1, x2)));
    int maxx = (int)ceilf(fmaxf(x0, fmaxf(x1, x2)));
    int miny = (int)floorf(fminf(y0, fminf(y1, y2)));
    int maxy = (int)ceilf(fmaxf(y0, fmaxf(y1, y2)));
    if (minx < 0) minx = 0; if (miny < 0) miny = 0;
    if (maxx > 511) maxx = 511; if (maxy > 447) maxy = 447;
    if (minx > maxx || miny > maxy) return;
    float area = (x1 - x0)*(y2 - y0) - (x2 - x0)*(y1 - y0);
    if (fabsf(area) < 0.01f) return;
    float invA = 1.0f / area;
    for (int y = miny; y <= maxy; y++) {
        for (int x = minx; x <= maxx; x++) {
            float px = x + 0.5f, py = y + 0.5f;
            float w0 = ((x1 - px)*(y2 - py) - (x2 - px)*(y1 - py)) * invA;
            float w1 = ((x2 - px)*(y0 - py) - (x0 - px)*(y2 - py)) * invA;
            float w2 = 1.0f - w0 - w1;
            if (w0 < 0.0f || w1 < 0.0f || w2 < 0.0f) continue;
            float iz = z0*w0 + z1*w1 + z2*w2;
            int idx = y * 512 + x;
            if (iz < g_zbuf[idx]) continue;
            float invz = (iz > 1e-8f) ? (1.0f / iz) : 1.0f;
            float cr = c0[0]*w0 + c1[0]*w1 + c2[0]*w2;
            float cg = c0[1]*w0 + c1[1]*w1 + c2[1]*w2;
            float cb = c0[2]*w0 + c1[2]*w1 + c2[2]*w2;
            float ca = c0[3]*w0 + c1[3]*w1 + c2[3]*w2;
            uint32_t r, g, b, a;
            if (textured) {
                float u = (u0*z0*w0 + u1*z1*w1 + u2*z2*w2) * invz;
                float v = (v0*z0*w0 + v1*z1*w1 + v2*z2*w2) * invz;
                uint32_t tc = sample_tex(u, v);
                r = (uint32_t)(((tc & 0xFF) * cr) / 128.0f);
                g = (uint32_t)((((tc >> 8) & 0xFF) * cg) / 128.0f);
                b = (uint32_t)((((tc >> 16) & 0xFF) * cb) / 128.0f);
                a = (uint32_t)((((tc >> 24) & 0xFF) * ca) / 128.0f);
            } else {
                r = (uint32_t)cr; g = (uint32_t)cg; b = (uint32_t)cb; a = (uint32_t)ca;
            }
            if (a == 0 && textured) continue;
            if (r > 255) r = 255; if (g > 255) g = 255; if (b > 255) b = 255;
            uint32_t va = addr32(g_fbp, g_fbw, x, y);
            if (!g_zmsk) g_zbuf[idx] = iz;
            if (blend) {
                uint32_t A = g_alpha1 & 3u, B = (g_alpha1 >> 2) & 3u, C = (g_alpha1 >> 4) & 3u, D = (g_alpha1 >> 6) & 3u;
                uint32_t fa = (C == 2) ? (uint32_t)((g_alpha1 >> 32) & 0xFFu) : a;
                if (fa > 128) fa = 128;
                uint32_t dst; memcpy(&dst, g_vram + va, 4);
                uint32_t dr = dst & 0xFF, dg = (dst >> 8) & 0xFF, db = (dst >> 16) & 0xFF;
                if (A == 0 && B == 2 && D == 1) {
                    r = dr + ((r * fa) >> 7); g = dg + ((g * fa) >> 7); b = db + ((b * fa) >> 7);
                    if (r > 255) r = 255; if (g > 255) g = 255; if (b > 255) b = 255;
                } else if (A == 0 && B == 1 && D == 1) {
                    r = (r * fa + dr * (128 - fa)) >> 7;
                    g = (g * fa + dg * (128 - fa)) >> 7;
                    b = (b * fa + db * (128 - fa)) >> 7;
                }
            }
            uint32_t out = r | (g << 8) | (b << 16) | 0xFF000000u;
            memcpy(g_vram + va, &out, 4);
        }
    }
#endif
}

#ifndef HLE_HOST
#define J3D_MAX_JOBS  32u
#define J3D_MAX_VERTS 4096u
#define J3D_MAX_OUT   8192u
#define J3D_MAX_OOUT  4096u
#define J3D_BONE_POOL 2048u

typedef struct {
    uint32_t v_off, n;
    uint32_t o_off, o_nv, oi_off, oi_ni;
    uint32_t oo_off, oo_nv, ooi_off, ooi_ni;
    uint32_t b_off, b_cnt;
    uint32_t mpg_end, am, skin_lamb;
    uint8_t  is_skin, use_col, has_nrm, has_outline, prim_type, uv_fmt, use_tint, gpu_static, gpu_skin, use_strip_lut, has_uv_mat;
    uint16_t tint_r, tint_g, tint_b, tint_a;
    GxvState st;
    float    m[4][4];
    float    nm[3][4];
    float    vp0, vp1, vp2;
    float    lx, ly, lz;
    float    uv_su, uv_sv;
    float    uv_m00, uv_m01, uv_tx, uv_m10, uv_m11, uv_ty;
    const float (*pos_p)[3];
    const float (*uv_p)[2];
    const uint32_t *col_p;
    const int8_t (*nrm_p)[3];
    const uint32_t (*skin_p)[4];
} Exec3dJob;

typedef struct {
    Exec3dJob jobs[J3D_MAX_JOBS];
    float     pos[J3D_MAX_VERTS][3];
    float     uv[J3D_MAX_VERTS][2];
    uint32_t  col[J3D_MAX_VERTS];
    int8_t    nrm[J3D_MAX_VERTS][3];
    uint32_t  skin[J3D_MAX_VERTS][4];
    float     bones[J3D_BONE_POOL][4];
    GxvVert   out[J3D_MAX_VERTS];
    uint16_t  oidx[J3D_MAX_OUT];
    GxvVert   oout[J3D_MAX_VERTS];
    uint16_t  ooidx[J3D_MAX_OOUT];
    uint32_t  nj, vtop, otop, oitop, ootop, ooitop, btop;
    uint32_t  last_bone_gen, last_bone_base, last_bone_off, last_bone_cnt;
} J3dBuf;
static uint32_t s_bone_gen = 1u;
static uint16_t s_m_idx[J3D_MAX_OUT];
static uint16_t s_o_idx[J3D_MAX_OOUT];

/* Pass 17: 8-slot J3dBuf ring queue between Core 1 and Core 2 */
#ifndef TOA_SKIN_BONE_CACHE
#define TOA_SKIN_BONE_CACHE 1
#endif
#ifndef TOA_C1_C2_WORK_ASSIST
#define TOA_C1_C2_WORK_ASSIST 1
#endif
#ifndef TOA_SKIN_4WIDE_USECOL
#define TOA_SKIN_4WIDE_USECOL 1
#endif
#define J3D_NBUF 8u
static J3dBuf s_jbuf[J3D_NBUF];
static int    s_jcur = 0;
static uint32_t s_j_prod = 0, s_j_emit = 0;
static volatile uint32_t s_c2_cons = 0;
static volatile uint32_t s_c2_q_start[J3D_NBUF], s_c2_q_end[J3D_NBUF];
#if TOA_C1_C2_WORK_ASSIST
static volatile uint32_t s_c2_q_next[J3D_NBUF];
#endif
#if defined(__ARM_NEON) && TOA_SKIN_BONE_CACHE
#define TOA_BONE_CACHE_MAX 64u
typedef struct {
    float32x4_t cm0, cm1, cm2, cm3;
    float blx, bly, blz;
    float onx0, onx1, onx2;
    float ony0, ony1, ony2;
} ToaBoneCacheEntry;
static inline void toa_bone_cache_fill(ToaBoneCacheEntry *e, const float *bm,
                                       float32x4_t m0, float32x4_t m1, float32x4_t m2, float32x4_t m3,
                                       int has_nrm, int has_outline, float lx, float ly, float lz,
                                       const float jm[4][4]) {
    e->cm0 = vmlaq_n_f32(vmlaq_n_f32(vmulq_n_f32(m0, bm[0]), m1, bm[1]), m2, bm[2]);
    e->cm1 = vmlaq_n_f32(vmlaq_n_f32(vmulq_n_f32(m0, bm[4]), m1, bm[5]), m2, bm[6]);
    e->cm2 = vmlaq_n_f32(vmlaq_n_f32(vmulq_n_f32(m0, bm[8]), m1, bm[9]), m2, bm[10]);
    e->cm3 = vmlaq_n_f32(vmlaq_n_f32(vmlaq_n_f32(m3, m0, bm[12]), m1, bm[13]), m2, bm[14]);
    if (has_nrm) {
        e->blx = (bm[0]*lx + bm[1]*ly + bm[2]*lz) * (1.0f / 127.0f);
        e->bly = (bm[4]*lx + bm[5]*ly + bm[6]*lz) * (1.0f / 127.0f);
        e->blz = (bm[8]*lx + bm[9]*ly + bm[10]*lz) * (1.0f / 127.0f);
        if (has_outline) {
            e->onx0 = bm[0]*jm[0][0] + bm[1]*jm[1][0] + bm[2]*jm[2][0];
            e->onx1 = bm[4]*jm[0][0] + bm[5]*jm[1][0] + bm[6]*jm[2][0];
            e->onx2 = bm[8]*jm[0][0] + bm[9]*jm[1][0] + bm[10]*jm[2][0];
            e->ony0 = bm[0]*jm[0][1] + bm[1]*jm[1][1] + bm[2]*jm[2][1];
            e->ony1 = bm[4]*jm[0][1] + bm[5]*jm[1][1] + bm[6]*jm[2][1];
            e->ony2 = bm[8]*jm[0][1] + bm[9]*jm[1][1] + bm[10]*jm[2][1];
        }
    }
}
#endif

static inline float fast_rsqrtf(float x) {
#ifdef __ARM_NEON
    float32x2_t v = vdup_n_f32(x);
    float32x2_t e = vrsqrte_f32(v);
    e = vmul_f32(e, vrsqrts_f32(vmul_f32(v, e), e));
    return vget_lane_f32(e, 0);
#else
    return 1.0f / sqrtf(x);
#endif
}

#ifndef TOA_GPU_STATIC_TURBO
#define TOA_GPU_STATIC_TURBO 1
#endif

#if TOA_GPU_STATIC_TURBO
static uint16_t s_strip_lut[256 * 3];
#endif
void toa_init_strip_lut_once(void) {
#if TOA_GPU_STATIC_TURBO
    for (uint32_t j = 0; j < 254u; j++) {
        uint32_t o = j * 3u;
        s_strip_lut[o + 0u] = (uint16_t)j;
        if (j & 1u) { s_strip_lut[o + 1u] = (uint16_t)(j + 2u); s_strip_lut[o + 2u] = (uint16_t)(j + 1u); }
        else        { s_strip_lut[o + 1u] = (uint16_t)(j + 1u); s_strip_lut[o + 2u] = (uint16_t)(j + 2u); }
    }
#endif
}

static void exec_3d_run_job(J3dBuf *B, Exec3dJob *jb) {
    uint32_t n = jb->n, vo = jb->v_off;
    if (jb->gpu_static) {
        jb->use_strip_lut = 0;
        if (n < 3u) { jb->o_nv = 0; jb->oi_ni = 0; return; }
        ToaV3d *dst = (ToaV3d *)(B->out + jb->o_off);
        uint16_t *idst = B->oidx + jb->oi_off;
        const float (*pos)[3] = jb->pos_p;
        const float (*uv)[2] = jb->uv_p;
        const uint32_t *uv16 = (const uint32_t *)jb->uv_p;
        const uint32_t *colp = jb->col_p;
        const int8_t (*nrmp)[3] = jb->nrm_p;
        int use_col = jb->use_col, has_nrm = jb->has_nrm, use_tint = jb->use_tint, has_uv_mat = jb->has_uv_mat;
        int uv_is_s16 = (jb->uv_fmt == 2), has_tex = (jb->st.tex != 0);
        uint32_t am = jb->am, tr = jb->tint_r, tg = jb->tint_g, tb = jb->tint_b, ta = jb->tint_a;
        float su = jb->uv_su, sv = jb->uv_sv;
        float su16 = su * (1.0f / 4096.0f), sv16 = sv * (1.0f / 4096.0f);
#ifndef TOA_NEON_STATIC_PACK
#define TOA_NEON_STATIC_PACK 1
#endif
#if TOA_GPU_STATIC_TURBO
        if (__builtin_expect(!use_tint && !has_nrm && !uv_is_s16 && !has_uv_mat, 1)) {
            uint32_t k = 0;
#if defined(__ARM_NEON) && TOA_NEON_STATIC_PACK
            float32x4_t vsu = vdupq_n_f32(su), vsv = vdupq_n_f32(sv);
            float au[4], av[4];
            if (!use_col) {
                uint32_t vc = 0xFFFFFFFFu | am;
                for (; k + 4u <= n; k += 4u) {
                    float32x4x2_t vuv = vld2q_f32(&uv[k][0]);
                    vst1q_f32(au, vmulq_f32(vuv.val[0], vsu));
                    vst1q_f32(av, vmulq_f32(vuv.val[1], vsv));
                    for (uint32_t j = 0; j < 4u; j++) {
                        uint32_t idx = k + j;
                        dst[idx].x = pos[idx][0]; dst[idx].y = pos[idx][1]; dst[idx].z = pos[idx][2];
                        dst[idx].u = au[j]; dst[idx].v = av[j]; dst[idx].col = vc;
                    }
                }
            } else if (has_tex) {
                for (; k + 4u <= n; k += 4u) {
                    float32x4x2_t vuv = vld2q_f32(&uv[k][0]);
                    vst1q_f32(au, vmulq_f32(vuv.val[0], vsu));
                    vst1q_f32(av, vmulq_f32(vuv.val[1], vsv));
                    for (uint32_t j = 0; j < 4u; j++) {
                        uint32_t idx = k + j;
                        uint32_t c = colp[idx];
                        if ((c & 0x00FFFFFFu) == 0u && (c & 0xFF000000u) >= 0x7F000000u) c |= 0x00FFFFFFu;
                        dst[idx].x = pos[idx][0]; dst[idx].y = pos[idx][1]; dst[idx].z = pos[idx][2];
                        dst[idx].u = au[j]; dst[idx].v = av[j]; dst[idx].col = c | am;
                    }
                }
            } else {
                for (; k + 4u <= n; k += 4u) {
                    float32x4x2_t vuv = vld2q_f32(&uv[k][0]);
                    vst1q_f32(au, vmulq_f32(vuv.val[0], vsu));
                    vst1q_f32(av, vmulq_f32(vuv.val[1], vsv));
                    for (uint32_t j = 0; j < 4u; j++) {
                        uint32_t idx = k + j;
                        dst[idx].x = pos[idx][0]; dst[idx].y = pos[idx][1]; dst[idx].z = pos[idx][2];
                        dst[idx].u = au[j]; dst[idx].v = av[j]; dst[idx].col = colp[idx] | am;
                    }
                }
            }
#endif
            if (!use_col) {
                uint32_t vc = 0xFFFFFFFFu | am;
                for (; k < n; k++) {
                    dst[k].x = pos[k][0]; dst[k].y = pos[k][1]; dst[k].z = pos[k][2];
                    dst[k].u = uv[k][0] * su; dst[k].v = uv[k][1] * sv;
                    dst[k].col = vc;
                }
            } else if (has_tex) {
                for (; k < n; k++) {
                    uint32_t c = colp[k];
                    if ((c & 0x00FFFFFFu) == 0u && (c & 0xFF000000u) >= 0x7F000000u) c |= 0x00FFFFFFu;
                    dst[k].x = pos[k][0]; dst[k].y = pos[k][1]; dst[k].z = pos[k][2];
                    dst[k].u = uv[k][0] * su; dst[k].v = uv[k][1] * sv;
                    dst[k].col = c | am;
                }
            } else {
                for (; k < n; k++) {
                    dst[k].x = pos[k][0]; dst[k].y = pos[k][1]; dst[k].z = pos[k][2];
                    dst[k].u = uv[k][0] * su; dst[k].v = uv[k][1] * sv;
                    dst[k].col = colp[k] | am;
                }
            }
        } else
#if defined(__ARM_NEON) && TOA_NEON_STATIC_PACK
        if (!use_tint && has_nrm && !uv_is_s16 && !has_uv_mat) {
            float llx = jb->nm[0][0]*jb->lx + jb->nm[0][1]*jb->ly + jb->nm[0][2]*jb->lz;
            float lly = jb->nm[1][0]*jb->lx + jb->nm[1][1]*jb->ly + jb->nm[1][2]*jb->lz;
            float llz = jb->nm[2][0]*jb->lx + jb->nm[2][1]*jb->ly + jb->nm[2][2]*jb->lz;
            float ll2 = llx*llx + lly*lly + llz*llz;
            if (ll2 > 1e-8f) { float ill = fast_rsqrtf(ll2) * (1.0f / 127.0f); llx *= ill; lly *= ill; llz *= ill; }
            else { llx = lly = llz = 0.0f; }
            float32x4_t vsu = vdupq_n_f32(su), vsv = vdupq_n_f32(sv);
            float au[4], av[4], andotl[4];
            uint32_t k = 0;
            for (; k + 4u <= n; k += 4u) {
                float32x4x2_t vuv = vld2q_f32(&uv[k][0]);
                vst1q_f32(au, vmulq_f32(vuv.val[0], vsu));
                vst1q_f32(av, vmulq_f32(vuv.val[1], vsv));
                int32_t inx[4] = { nrmp[k][0], nrmp[k+1][0], nrmp[k+2][0], nrmp[k+3][0] };
                int32_t iny[4] = { nrmp[k][1], nrmp[k+1][1], nrmp[k+2][1], nrmp[k+3][1] };
                int32_t inz[4] = { nrmp[k][2], nrmp[k+1][2], nrmp[k+2][2], nrmp[k+3][2] };
                float32x4_t vnd = vmlaq_n_f32(vmlaq_n_f32(vmulq_n_f32(vcvtq_f32_s32(vld1q_s32(inx)), llx),
                                  vcvtq_f32_s32(vld1q_s32(iny)), lly), vcvtq_f32_s32(vld1q_s32(inz)), llz);
                vst1q_f32(andotl, vnd);
                for (uint32_t j = 0; j < 4u; j++) {
                    uint32_t idx = k + j;
                    uint32_t c = use_col ? colp[idx] : 0xFFFFFFFFu;
                    if (use_col && has_tex && (c & 0x00FFFFFFu) == 0u && (c & 0xFF000000u) >= 0x7F000000u) c |= 0x00FFFFFFu;
                    float nd = andotl[j];
                    uint32_t lum256 = (nd > 0.0f) ? (uint32_t)(153.6f + 115.2f * nd) : 154u;
                    uint32_t vc;
                    if (c == 0xFFFFFFFFu) {
                        uint32_t lum = (lum256 > 255u) ? 255u : lum256;
                        vc = (lum * 0x00010101u) | 0xFF000000u | am;
                    } else {
                        uint32_t ir = ((c & 0xFFu) * lum256) >> 8;
                        uint32_t ig = (((c >> 8) & 0xFFu) * lum256) >> 8;
                        uint32_t ib = (((c >> 16) & 0xFFu) * lum256) >> 8;
                        if (ir > 255u) ir = 255u; if (ig > 255u) ig = 255u; if (ib > 255u) ib = 255u;
                        vc = ir | (ig << 8) | (ib << 16) | (c & 0xFF000000u) | am;
                    }
                    dst[idx].x = pos[idx][0]; dst[idx].y = pos[idx][1]; dst[idx].z = pos[idx][2];
                    dst[idx].u = au[j]; dst[idx].v = av[j]; dst[idx].col = vc;
                }
            }
            for (; k < n; k++) {
                uint32_t c = use_col ? colp[k] : 0xFFFFFFFFu;
                if (use_col && has_tex && (c & 0x00FFFFFFu) == 0u && (c & 0xFF000000u) >= 0x7F000000u) c |= 0x00FFFFFFu;
                float nd = (float)nrmp[k][0] * llx + (float)nrmp[k][1] * lly + (float)nrmp[k][2] * llz;
                uint32_t lum256 = (nd > 0.0f) ? (uint32_t)(153.6f + 115.2f * nd) : 154u;
                uint32_t vc;
                if (c == 0xFFFFFFFFu) {
                    uint32_t lum = (lum256 > 255u) ? 255u : lum256;
                    vc = (lum * 0x00010101u) | 0xFF000000u | am;
                } else {
                    uint32_t ir = ((c & 0xFFu) * lum256) >> 8;
                    uint32_t ig = (((c >> 8) & 0xFFu) * lum256) >> 8;
                    uint32_t ib = (((c >> 16) & 0xFFu) * lum256) >> 8;
                    if (ir > 255u) ir = 255u; if (ig > 255u) ig = 255u; if (ib > 255u) ib = 255u;
                    vc = ir | (ig << 8) | (ib << 16) | (c & 0xFF000000u) | am;
                }
                dst[k].x = pos[k][0]; dst[k].y = pos[k][1]; dst[k].z = pos[k][2];
                dst[k].u = uv[k][0] * su; dst[k].v = uv[k][1] * sv; dst[k].col = vc;
            }
        } else
#endif
#endif
        {
            float llx = 0.0f, lly = 0.0f, llz = 0.0f;
            if (has_nrm && !use_tint) {
                llx = jb->nm[0][0]*jb->lx + jb->nm[0][1]*jb->ly + jb->nm[0][2]*jb->lz;
                lly = jb->nm[1][0]*jb->lx + jb->nm[1][1]*jb->ly + jb->nm[1][2]*jb->lz;
                llz = jb->nm[2][0]*jb->lx + jb->nm[2][1]*jb->ly + jb->nm[2][2]*jb->lz;
                float ll2 = llx*llx + lly*lly + llz*llz;
                if (ll2 > 1e-8f) { float ill = fast_rsqrtf(ll2) * (1.0f / 127.0f); llx *= ill; lly *= ill; llz *= ill; }
                else { llx = lly = llz = 0.0f; }
            }
#ifndef TOA_NO_FX_BLACK_TO_WHITE
#define TOA_NO_FX_BLACK_TO_WHITE 1
#endif
            int _allow_b2w = (use_col && has_tex && (!TOA_NO_FX_BLACK_TO_WHITE || !(jb->st.blend && !jb->st.zwrite) || (TOA_WAVE34_ADD_FX_B2W && jb->st.blend && jb->st.dst == GXV_BLEND_ONE && toa_all_black_rgb(colp, n))));
            for (uint32_t k = 0; k < n; k++) {
                uint32_t c = use_col ? colp[k] : 0xFFFFFFFFu;
                if (_allow_b2w && (c & 0x00FFFFFFu) == 0u && (c & 0xFF000000u) >= 0x7F000000u) c |= 0x00FFFFFFu;
                uint32_t vc;
                if (use_tint) {
                    uint32_t ir = ((c & 0xFFu) * tr) >> 8;
                    uint32_t ig = (((c >> 8) & 0xFFu) * tg) >> 8;
                    uint32_t ib = (((c >> 16) & 0xFFu) * tb) >> 8;
                    uint32_t ia = (((c >> 24) & 0xFFu) * ta) >> 8;
                    if (ir > 255u) ir = 255u; if (ig > 255u) ig = 255u;
                    if (ib > 255u) ib = 255u; if (ia > 255u) ia = 255u;
                    vc = ir | (ig << 8) | (ib << 16) | (ia << 24) | am;
                } else if (!has_nrm) {
                    vc = c | am;
                } else {
                    float ndotl = (float)nrmp[k][0] * llx + (float)nrmp[k][1] * lly + (float)nrmp[k][2] * llz;
                    uint32_t lum256 = (ndotl > 0.0f) ? (uint32_t)(153.6f + 115.2f * ndotl) : 154u;
                    if (c == 0xFFFFFFFFu) {
                        uint32_t lum = (lum256 > 255u) ? 255u : lum256;
                        vc = (lum * 0x00010101u) | 0xFF000000u | am;
                    } else {
                        uint32_t ir = ((c & 0xFFu) * lum256) >> 8;
                        uint32_t ig = (((c >> 8) & 0xFFu) * lum256) >> 8;
                        uint32_t ib = (((c >> 16) & 0xFFu) * lum256) >> 8;
                        if (ir > 255u) ir = 255u; if (ig > 255u) ig = 255u; if (ib > 255u) ib = 255u;
                        vc = ir | (ig << 8) | (ib << 16) | (c & 0xFF000000u) | am;
                    }
                }
                float u_, v_;
                if (__builtin_expect(has_uv_mat, 0)) {
                    float ru, rv;
                    if (__builtin_expect(uv_is_s16, 0)) {
                        uint32_t pk = uv16[k];
                        ru = (float)(int16_t)(pk & 0xFFFFu) * (1.0f / 4096.0f);
                        rv = (float)(int16_t)(pk >> 16) * (1.0f / 4096.0f);
                    } else {
                        ru = uv[k][0]; rv = uv[k][1];
                    }
                    u_ = ru * jb->uv_m00 + rv * jb->uv_m01 + jb->uv_tx;
                    v_ = ru * jb->uv_m10 + rv * jb->uv_m11 + jb->uv_ty;
                } else if (__builtin_expect(uv_is_s16, 0)) {
                    uint32_t pk = uv16[k];
                    u_ = (float)(int16_t)(pk & 0xFFFFu) * su16;
                    v_ = (float)(int16_t)(pk >> 16) * sv16;
                } else {
                    u_ = uv[k][0] * su;
                    v_ = uv[k][1] * sv;
                }
                dst[k].x = pos[k][0]; dst[k].y = pos[k][1]; dst[k].z = pos[k][2];
                dst[k].u = u_; dst[k].v = v_;
                dst[k].col = vc;
            }
        }
        uint32_t ni = 0;
        int cull_a0 = (jb->st.blend && !jb->st.zwrite && am == 0u);
        if (jb->prim_type == 4u) {
#if TOA_GPU_STATIC_TURBO
            if (__builtin_expect(!cull_a0 && n <= 256u, 1)) {
                ni = (n - 2u) * 3u;
                jb->use_strip_lut = 1;
            } else {
                for (uint32_t j = 0; j + 2u < n; j++) {
                    if (cull_a0 && (((dst[j].col | dst[j+1].col | dst[j+2].col) & 0xFF000000u) == 0u)) continue;
                    idst[ni++] = (uint16_t)j;
                    if (j & 1u) { idst[ni++] = (uint16_t)(j + 2u); idst[ni++] = (uint16_t)(j + 1u); }
                    else        { idst[ni++] = (uint16_t)(j + 1u); idst[ni++] = (uint16_t)(j + 2u); }
                }
            }
#else
            for (uint32_t j = 0; j + 2u < n; j++) {
                if ((pos[j][0] == pos[j+1][0] && pos[j][1] == pos[j+1][1] && pos[j][2] == pos[j+1][2]) ||
                    (pos[j+1][0] == pos[j+2][0] && pos[j+1][1] == pos[j+2][1] && pos[j+1][2] == pos[j+2][2]) ||
                    (pos[j][0] == pos[j+2][0] && pos[j][1] == pos[j+2][1] && pos[j][2] == pos[j+2][2])) continue;
                if (cull_a0 && (((dst[j].col | dst[j+1].col | dst[j+2].col) & 0xFF000000u) == 0u)) continue;
                idst[ni++] = (uint16_t)j;
                if (j & 1u) { idst[ni++] = (uint16_t)(j + 2u); idst[ni++] = (uint16_t)(j + 1u); }
                else        { idst[ni++] = (uint16_t)(j + 1u); idst[ni++] = (uint16_t)(j + 2u); }
            }
#endif
        } else {
            for (uint32_t j = 0; j + 2u < n; j += 3u) {
                if (cull_a0 && (((dst[j].col | dst[j+1].col | dst[j+2].col) & 0xFF000000u) == 0u)) continue;
                idst[ni++] = (uint16_t)j;
                idst[ni++] = (uint16_t)(j + 1u);
                idst[ni++] = (uint16_t)(j + 2u);
            }
        }
        jb->o_nv = ni ? n : 0;
        jb->oi_ni = ni;
        return;
    }
#if TOA_GPU_SKIN4
    if (jb->gpu_skin) {
        jb->use_strip_lut = 0;
        if (n < 3u) { jb->o_nv = 0; jb->oi_ni = 0; jb->oo_nv = 0; jb->ooi_ni = 0; return; }
        ToaV3dSkin4 *dst = (ToaV3dSkin4 *)(B->out + jb->o_off);
        uint16_t *idst = B->oidx + jb->oi_off;
        const float (*pos)[3] = jb->pos_p;
        const float (*uv)[2] = jb->uv_p;
        const uint32_t *uv16 = (const uint32_t *)jb->uv_p;
        const uint32_t *colp = jb->col_p;
        const int8_t (*nrmp)[3] = jb->nrm_p;
        const uint32_t (*skinp)[4] = jb->skin_p;
        uint32_t nbones = jb->b_cnt >> 2;
        if (nbones == 0u) nbones = 1u;
        if (nbones > GXV3D_MAX_PALETTE) nbones = GXV3D_MAX_PALETTE;
        int has_nrm = jb->has_nrm, uv_is_s16 = (jb->uv_fmt == 2), use_col = jb->use_col, has_uv_mat = jb->has_uv_mat;
        float su = jb->uv_su, sv = jb->uv_sv;
        float su16 = su * (1.0f / 4096.0f), sv16 = sv * (1.0f / 4096.0f);
        if (use_col) {
            uint32_t c0 = colp[0];
            if (jb->st.tex && (c0 & 0x00FFFFFFu) == 0u && (c0 & 0xFF000000u) >= 0x7F000000u) c0 |= 0x00FFFFFFu;
            jb->skin_lamb = c0 | jb->am;
        } else {
            jb->skin_lamb = 0xFFFFFFFFu | jb->am;
        }
#if TOA_WAVE28_GPU_SKIN_FAST
        if (__builtin_expect(!has_uv_mat && !uv_is_s16 && has_nrm, 1)) {
            for (uint32_t k = 0; k < n; k++) {
                if (k + 4u < n) {
                    __builtin_prefetch(&pos[k + 4u][0], 0, 0);
                    __builtin_prefetch(&skinp[k + 4u][0], 0, 0);
                }
                ToaV3dSkin4 *d = &dst[k];
                d->x = pos[k][0]; d->y = pos[k][1]; d->z = pos[k][2];
                d->u = uv[k][0] * su; d->v = uv[k][1] * sv;
                uint32_t nrm32 = (uint32_t)(uint8_t)nrmp[k][0] | ((uint32_t)(uint8_t)nrmp[k][1] << 8) | ((uint32_t)(uint8_t)nrmp[k][2] << 16);
                memcpy(&d->nx, &nrm32, 4u);
                uint32_t sw0 = skinp[k][0], sw1 = skinp[k][1], sw2 = skinp[k][2], sw3 = skinp[k][3];
                uint32_t idx32, w32;
                if (__builtin_expect(sw0 && !(sw1 | sw2 | sw3), 1)) {
                    uint32_t boff0 = sw0 & 0x3FCu;
                    uint32_t bi0 = (boff0 >= 4u) ? ((boff0 - 4u) >> 2) : 0u;
                    if (bi0 >= nbones) bi0 = 0u;
                    idx32 = bi0;
                    w32 = 255u;
                } else if (__builtin_expect(sw0 && sw1 && !(sw2 | sw3), 1)) {
                    uint32_t wf0 = sw0 & 0xFFFFFC00u, boff0 = sw0 & 0x3FCu;
                    uint32_t wf1 = sw1 & 0xFFFFFC00u, boff1 = sw1 & 0x3FCu;
                    uint32_t bi0 = (boff0 >= 4u) ? ((boff0 - 4u) >> 2) : 0u;
                    uint32_t bi1 = (boff1 >= 4u) ? ((boff1 - 4u) >> 2) : 0u;
                    if (bi0 >= nbones) bi0 = 0u;
                    if (bi1 >= nbones) bi1 = 0u;
                    float wt0, wt1; memcpy(&wt0, &wf0, 4u); memcpy(&wt1, &wf1, 4u);
                    int iw0 = (int)(wt0 * 255.0f + 0.5f);
                    int iw1 = (int)(wt1 * 255.0f + 0.5f);
                    if (iw0 < 0) iw0 = 0; else if (iw0 > 255) iw0 = 255;
                    if (iw1 < 0) iw1 = 0; else if (iw1 > 255) iw1 = 255;
                    if (iw0 + iw1 >= 253 && iw0 + iw1 <= 257) iw1 = 255 - iw0;
                    idx32 = bi0 | (bi1 << 8);
                    w32 = (uint32_t)iw0 | ((uint32_t)iw1 << 8);
                } else {
                    int wsum = 0;
                    idx32 = 0u; w32 = 0u;
                    for (int b = 0; b < 4; b++) {
                        uint32_t sw = skinp[k][b];
                        if (!sw) continue;
                        uint32_t wf = sw & 0xFFFFFC00u, boff = sw & 0x3FCu;
                        uint32_t bi = (boff >= 4u) ? ((boff - 4u) >> 2) : 0u;
                        if (bi >= nbones) bi = 0u;
                        float wt; memcpy(&wt, &wf, 4u);
                        int iw = (int)(wt * 255.0f + 0.5f);
                        if (iw < 0) iw = 0; else if (iw > 255) iw = 255;
                        idx32 |= (bi << (b * 8));
                        w32 |= ((uint32_t)iw << (b * 8));
                        wsum += iw;
                    }
                    if (wsum == 0) { idx32 = 0u; w32 = 255u; }
                }
                memcpy(d->idx, &idx32, 4u);
                memcpy(d->w, &w32, 4u);
            }
        } else
#endif
        for (uint32_t k = 0; k < n; k++) {
            dst[k].x = pos[k][0]; dst[k].y = pos[k][1]; dst[k].z = pos[k][2];
            if (__builtin_expect(has_uv_mat, 0)) {
                float ru, rv;
                if (__builtin_expect(uv_is_s16, 0)) {
                    uint32_t pk = uv16[k];
                    ru = (float)(int16_t)(pk & 0xFFFFu) * (1.0f / 4096.0f);
                    rv = (float)(int16_t)(pk >> 16) * (1.0f / 4096.0f);
                } else {
                    ru = uv[k][0]; rv = uv[k][1];
                }
                dst[k].u = ru * jb->uv_m00 + rv * jb->uv_m01 + jb->uv_tx;
                dst[k].v = ru * jb->uv_m10 + rv * jb->uv_m11 + jb->uv_ty;
            } else if (__builtin_expect(uv_is_s16, 0)) {
                uint32_t pk = uv16[k];
                dst[k].u = (float)(int16_t)(pk & 0xFFFFu) * su16;
                dst[k].v = (float)(int16_t)(pk >> 16) * sv16;
            } else {
                dst[k].u = uv[k][0] * su;
                dst[k].v = uv[k][1] * sv;
            }
            if (has_nrm) {
                dst[k].nx = nrmp[k][0]; dst[k].ny = nrmp[k][1]; dst[k].nz = nrmp[k][2]; dst[k].pad = 0;
            } else {
                dst[k].nx = 0; dst[k].ny = 127; dst[k].nz = 0; dst[k].pad = 0;
            }
            uint32_t sw0 = skinp[k][0];
            uint32_t s123 = skinp[k][1] | skinp[k][2] | skinp[k][3];
            if (__builtin_expect(sw0 && !s123, 1)) {
                uint32_t boff0 = sw0 & 0x3FCu;
                uint32_t bi0 = (boff0 >= 4u) ? ((boff0 - 4u) >> 2) : 0u;
                if (bi0 >= nbones) bi0 = 0u;
                dst[k].idx[0] = (uint8_t)bi0; dst[k].idx[1] = 0u; dst[k].idx[2] = 0u; dst[k].idx[3] = 0u;
                dst[k].w[0] = 255u; dst[k].w[1] = 0u; dst[k].w[2] = 0u; dst[k].w[3] = 0u;
            } else if (__builtin_expect(sw0 && skinp[k][1] && !(skinp[k][2] | skinp[k][3]), 1)) {
                uint32_t sw1 = skinp[k][1];
                uint32_t wf0 = sw0 & 0xFFFFFC00u, boff0 = sw0 & 0x3FCu;
                uint32_t wf1 = sw1 & 0xFFFFFC00u, boff1 = sw1 & 0x3FCu;
                uint32_t bi0 = (boff0 >= 4u) ? ((boff0 - 4u) >> 2) : 0u;
                uint32_t bi1 = (boff1 >= 4u) ? ((boff1 - 4u) >> 2) : 0u;
                if (bi0 >= nbones) bi0 = 0u;
                if (bi1 >= nbones) bi1 = 0u;
                float wt0, wt1; memcpy(&wt0, &wf0, 4); memcpy(&wt1, &wf1, 4);
                int iw0 = (int)(wt0 * 255.0f + 0.5f);
                int iw1 = (int)(wt1 * 255.0f + 0.5f);
                if (iw0 < 0) iw0 = 0; else if (iw0 > 255) iw0 = 255;
                if (iw1 < 0) iw1 = 0; else if (iw1 > 255) iw1 = 255;
                if (iw0 + iw1 >= 253 && iw0 + iw1 <= 257) iw1 = 255 - iw0;
                dst[k].idx[0] = (uint8_t)bi0; dst[k].idx[1] = (uint8_t)bi1; dst[k].idx[2] = 0u; dst[k].idx[3] = 0u;
                dst[k].w[0] = (uint8_t)iw0; dst[k].w[1] = (uint8_t)iw1; dst[k].w[2] = 0u; dst[k].w[3] = 0u;
            } else {
                int wsum = 0;
                for (int b = 0; b < 4; b++) {
                    uint32_t sw = skinp[k][b];
                    if (!sw) { dst[k].idx[b] = 0u; dst[k].w[b] = 0u; continue; }
                    uint32_t wf = sw & 0xFFFFFC00u, boff = sw & 0x3FCu;
                    uint32_t bi = (boff >= 4u) ? ((boff - 4u) >> 2) : 0u;
                    if (bi >= nbones) bi = 0u;
                    float wt; memcpy(&wt, &wf, 4);
                    int iw = (int)(wt * 255.0f + 0.5f);
                    if (iw < 0) iw = 0; else if (iw > 255) iw = 255;
                    dst[k].idx[b] = (uint8_t)bi;
                    dst[k].w[b] = (uint8_t)iw;
                    wsum += iw;
                }
                if (wsum == 0) { dst[k].idx[0] = 0u; dst[k].w[0] = 255u; }
            }
        }
        uint32_t ni = 0;
        if (jb->prim_type == 4u) {
#if TOA_GPU_STATIC_TURBO
            if (__builtin_expect(n <= 256u, 1)) {
                ni = (n - 2u) * 3u;
                jb->use_strip_lut = 1;
            } else
#endif
            {
                for (uint32_t j = 0; j + 2u < n; j++) {
                    idst[ni++] = (uint16_t)j;
                    if (j & 1u) { idst[ni++] = (uint16_t)(j + 2u); idst[ni++] = (uint16_t)(j + 1u); }
                    else        { idst[ni++] = (uint16_t)(j + 1u); idst[ni++] = (uint16_t)(j + 2u); }
                }
            }
        } else {
            for (uint32_t j = 0; j + 2u < n; j += 3u) {
                idst[ni++] = (uint16_t)j;
                idst[ni++] = (uint16_t)(j + 1u);
                idst[ni++] = (uint16_t)(j + 2u);
            }
        }
        jb->o_nv = ni ? n : 0;
        jb->oi_ni = ni;
        jb->oo_nv = 0;
        jb->ooi_ni = 0;
        return;
    }
#endif
    int is_skin = jb->is_skin, use_col = jb->use_col, has_nrm = jb->has_nrm, use_tint = jb->use_tint;
    uint32_t tr = jb->tint_r, tg = jb->tint_g, tb = jb->tint_b, ta = jb->tint_a;
    uint32_t mpg_end = jb->mpg_end, am = jb->am;
    float vp0 = jb->vp0, vp1 = jb->vp1;
    float w_near = (jb->vp2 > 65535.0f) ? (jb->vp2 * (1.0f / 65535.0f)) : 1.0f;
    float lx = jb->lx, ly = jb->ly, lz = jb->lz;
    float su = jb->uv_su, sv = jb->uv_sv;
    int uv_is_s16 = (jb->uv_fmt == 2);
    float su16 = su * (1.0f / 4096.0f), sv16 = sv * (1.0f / 4096.0f);
    const uint32_t *uv16 = (const uint32_t *)jb->uv_p;
    uint32_t oo_base = jb->oo_off;
    float llx = 0.0f, lly = 0.0f, llz = 0.0f;
    if (has_nrm && !is_skin) {
        llx = jb->nm[0][0]*lx + jb->nm[0][1]*ly + jb->nm[0][2]*lz;
        lly = jb->nm[1][0]*lx + jb->nm[1][1]*ly + jb->nm[1][2]*lz;
        llz = jb->nm[2][0]*lx + jb->nm[2][1]*ly + jb->nm[2][2]*lz;
        float ll2 = llx*llx + lly*lly + llz*llz;
        if (ll2 > 1e-8f) { float ill = fast_rsqrtf(ll2) * (1.0f / 127.0f); llx *= ill; lly *= ill; llz *= ill; }
        else { llx = lly = llz = 0.0f; }
    }
    float sx[256], sy[256], iz[256], snx[256], sny[256];
#ifdef __ARM_NEON
    float32x4_t m0 = vld1q_f32(jb->m[0]), m1 = vld1q_f32(jb->m[1]), m2 = vld1q_f32(jb->m[2]), m3 = vld1q_f32(jb->m[3]);
#endif
    const float (*pos)[3] = jb->pos_p;
    const float (*uv)[2]  = jb->uv_p;
    const uint32_t *colp  = jb->col_p;
    const int8_t (*nrmp)[3] = jb->nrm_p;
    const uint32_t (*skinp)[4] = jb->skin_p;
    const float (*bones)[4] = &B->bones[jb->b_off];
    uint32_t bcnt = jb->b_cnt;

#ifdef __ARM_NEON
    /* Fast 4-wide NEON direct-to-B->out path for static non-outline environment meshes */
    if (!is_skin && !jb->has_outline && (!has_nrm || !IS_SKIN_MPG(mpg_end))) {
        GxvVert *dst = B->out + jb->o_off;
        uint16_t *idst = B->oidx + jb->oi_off;
        uint8_t oc[256];
        float32x4_t m00 = vdupq_n_f32(jb->m[0][0]), m10 = vdupq_n_f32(jb->m[1][0]), m20 = vdupq_n_f32(jb->m[2][0]), m30 = vdupq_n_f32(jb->m[3][0]);
        float32x4_t m01 = vdupq_n_f32(jb->m[0][1]), m11 = vdupq_n_f32(jb->m[1][1]), m21 = vdupq_n_f32(jb->m[2][1]), m31 = vdupq_n_f32(jb->m[3][1]);
        float32x4_t m03 = vdupq_n_f32(jb->m[0][3]), m13 = vdupq_n_f32(jb->m[1][3]), m23 = vdupq_n_f32(jb->m[2][3]), m33 = vdupq_n_f32(jb->m[3][3]);
        float32x4_t vvp0 = vdupq_n_f32(vp0), vvp1 = vdupq_n_f32(vp1), vwn = vdupq_n_f32(w_near);
        float32x4_t vsu = vdupq_n_f32(su), vsv = vdupq_n_f32(sv);
        uint32_t k = 0;
        int fast_plain = (!use_tint && !has_nrm && !uv_is_s16 && !jb->has_uv_mat);
        int _allow_b2w = (use_col && jb->st.tex && (!TOA_NO_FX_BLACK_TO_WHITE || !(jb->st.blend && !jb->st.zwrite) || (TOA_WAVE34_ADD_FX_B2W && jb->st.blend && jb->st.dst == GXV_BLEND_ONE && toa_all_black_rgb(colp, n))));
        for (; k + 4u <= n; k += 4u) {
            float32x4x3_t vp = vld3q_f32(&pos[k][0]);
            float32x4_t vcx = vmlaq_f32(vmlaq_f32(vmlaq_f32(m30, m00, vp.val[0]), m10, vp.val[1]), m20, vp.val[2]);
            float32x4_t vcy = vmlaq_f32(vmlaq_f32(vmlaq_f32(m31, m01, vp.val[0]), m11, vp.val[1]), m21, vp.val[2]);
            float32x4_t vcw = vmlaq_f32(vmlaq_f32(vmlaq_f32(m33, m03, vp.val[0]), m13, vp.val[1]), m23, vp.val[2]);
            float32x4_t vr  = vrecpeq_f32(vcw);
            vr = vmulq_f32(vr, vrecpsq_f32(vcw, vr));
            float32x4_t vsx = vmulq_f32(vmulq_f32(vcx, vr), vvp0);
            float32x4_t vsy = vmulq_f32(vmulq_f32(vcy, vr), vvp1);
            float asx[4], asy[4], aiz[4], acw[4], au[4], av[4];
            vst1q_f32(asx, vsx); vst1q_f32(asy, vsy); vst1q_f32(aiz, vmulq_f32(vr, vwn)); vst1q_f32(acw, vcw);
            if (__builtin_expect(fast_plain, 1)) {
                float32x4x2_t vuv = vld2q_f32(&uv[k][0]);
                vst1q_f32(au, vmulq_f32(vuv.val[0], vsu));
                vst1q_f32(av, vmulq_f32(vuv.val[1], vsv));
                for (uint32_t j = 0; j < 4u; j++) {
                    uint32_t idx = k + j;
                    float x = asx[j], y = asy[j];
                    if (__builtin_expect(acw[j] <= w_near || x < -512.0f || x > 1024.0f || y < -448.0f || y > 896.0f, 0)) {
                        dst[idx] = (GxvVert){0, 0, 0, 1.f, 0, 0, 0, 1.f};
                        sx[idx] = 0.0f; sy[idx] = 0.0f;
                        oc[idx] = 0xFFu;
                        continue;
                    }
                    uint32_t c = use_col ? colp[idx] : 0xFFFFFFFFu;
                    if (use_col && jb->st.tex && (c & 0x00FFFFFFu) == 0u && (c & 0xFF000000u) >= 0x7F000000u) c |= 0x00FFFFFFu;
                    dst[idx] = (GxvVert){x, y, aiz[j], acw[j], c | am, au[j], av[j], 1.f};
                    sx[idx] = x; sy[idx] = y;
                    oc[idx] = (uint8_t)((x < 0.0f) | ((x > 512.0f) << 1) | ((y < 0.0f) << 2) | ((y > 448.0f) << 3));
                }
                continue;
            }
            if (!uv_is_s16) {
                float32x4x2_t vuv = vld2q_f32(&uv[k][0]);
                vst1q_f32(au, vmulq_f32(vuv.val[0], vsu));
                vst1q_f32(av, vmulq_f32(vuv.val[1], vsv));
            }
            for (uint32_t j = 0; j < 4u; j++) {
                uint32_t idx = k + j;
                float x = asx[j], y = asy[j];
                if (acw[j] <= w_near || x < -512.0f || x > 1024.0f || y < -448.0f || y > 896.0f) {
                    dst[idx] = (GxvVert){0, 0, 0, 1.f, 0, 0, 0, 1.f};
                    sx[idx] = 0.0f; sy[idx] = 0.0f;
                    oc[idx] = 0xFFu;
                    continue;
                }
                uint32_t c = use_col ? colp[idx] : 0xFFFFFFFFu;
                if (_allow_b2w && (c & 0x00FFFFFFu) == 0u && (c & 0xFF000000u) >= 0x7F000000u) c |= 0x00FFFFFFu;
                uint32_t vc;
                if (use_tint) {
                    uint32_t ir = ((c & 0xFFu) * tr) >> 8;
                    uint32_t ig = (((c >> 8) & 0xFFu) * tg) >> 8;
                    uint32_t ib = (((c >> 16) & 0xFFu) * tb) >> 8;
                    uint32_t ia = (((c >> 24) & 0xFFu) * ta) >> 8;
                    if (ir > 255u) ir = 255u; if (ig > 255u) ig = 255u;
                    if (ib > 255u) ib = 255u; if (ia > 255u) ia = 255u;
                    vc = ir | (ig << 8) | (ib << 16) | (ia << 24) | am;
                } else if (!has_nrm) {
                    vc = c | am;
                } else {
                    float ndotl = (float)nrmp[idx][0] * llx + (float)nrmp[idx][1] * lly + (float)nrmp[idx][2] * llz;
                    uint32_t lum256 = (ndotl > 0.0f) ? (uint32_t)(153.6f + 115.2f * ndotl) : 154u;
                    if (c == 0xFFFFFFFFu) {
                        uint32_t lum = (lum256 > 255u) ? 255u : lum256;
                        vc = (lum * 0x00010101u) | 0xFF000000u | am;
                    } else {
                        uint32_t ir = ((c & 0xFFu) * lum256) >> 8;
                        uint32_t ig = (((c >> 8) & 0xFFu) * lum256) >> 8;
                        uint32_t ib = (((c >> 16) & 0xFFu) * lum256) >> 8;
                        if (ir > 255u) ir = 255u; if (ig > 255u) ig = 255u; if (ib > 255u) ib = 255u;
                        vc = ir | (ig << 8) | (ib << 16) | (c & 0xFF000000u) | am;
                    }
                }
                float u_, v_;
                if (__builtin_expect(jb->has_uv_mat, 0)) {
                    float ru, rv;
                    if (__builtin_expect(uv_is_s16, 0)) { uint32_t pk = uv16[idx]; ru = (float)(int16_t)(pk & 0xFFFFu) * (1.0f / 4096.0f); rv = (float)(int16_t)(pk >> 16) * (1.0f / 4096.0f); }
                    else { ru = uv[idx][0]; rv = uv[idx][1]; }
                    u_ = ru * jb->uv_m00 + rv * jb->uv_m01 + jb->uv_tx;
                    v_ = ru * jb->uv_m10 + rv * jb->uv_m11 + jb->uv_ty;
                } else if (__builtin_expect(uv_is_s16, 0)) { uint32_t pk = uv16[idx]; u_ = (float)(int16_t)(pk & 0xFFFFu) * su16; v_ = (float)(int16_t)(pk >> 16) * sv16; }
                else { u_ = au[j]; v_ = av[j]; }
                dst[idx] = (GxvVert){x, y, aiz[j], acw[j], vc, u_, v_, 1.f};
                sx[idx] = x; sy[idx] = y;
                oc[idx] = (uint8_t)((x < 0.0f) | ((x > 512.0f) << 1) | ((y < 0.0f) << 2) | ((y > 448.0f) << 3));
            }
        }
        for (; k < n; k++) {
            float px = pos[k][0], py = pos[k][1], pz = pos[k][2];
            float32x4_t r = vmlaq_n_f32(vmlaq_n_f32(vmlaq_n_f32(m3, m0, px), m1, py), m2, pz);
            float cx = vgetq_lane_f32(r, 0), cy = vgetq_lane_f32(r, 1), cw = vgetq_lane_f32(r, 3);
            if (cw <= w_near) {
                dst[k] = (GxvVert){0, 0, 0, 1.f, 0, 0, 0, 1.f};
                sx[k] = 0.0f; sy[k] = 0.0f;
                oc[k] = 0xFFu;
                continue;
            }
            float invw = 1.0f / cw;
            float x = cx * invw * vp0, y = cy * invw * vp1;
            if (x < -512.0f || x > 1024.0f || y < -448.0f || y > 896.0f) {
                dst[k] = (GxvVert){0, 0, 0, 1.f, 0, 0, 0, 1.f};
                sx[k] = 0.0f; sy[k] = 0.0f;
                oc[k] = 0xFFu;
                continue;
            }
            uint32_t c = use_col ? colp[k] : 0xFFFFFFFFu;
            if (_allow_b2w && (c & 0x00FFFFFFu) == 0u && (c & 0xFF000000u) >= 0x7F000000u) c |= 0x00FFFFFFu;
            uint32_t vc;
            if (use_tint) {
                uint32_t ir = ((c & 0xFFu) * tr) >> 8;
                uint32_t ig = (((c >> 8) & 0xFFu) * tg) >> 8;
                uint32_t ib = (((c >> 16) & 0xFFu) * tb) >> 8;
                uint32_t ia = (((c >> 24) & 0xFFu) * ta) >> 8;
                if (ir > 255u) ir = 255u; if (ig > 255u) ig = 255u;
                if (ib > 255u) ib = 255u; if (ia > 255u) ia = 255u;
                vc = ir | (ig << 8) | (ib << 16) | (ia << 24) | am;
            } else if (!has_nrm) {
                vc = c | am;
            } else {
                float ndotl = (float)nrmp[k][0] * llx + (float)nrmp[k][1] * lly + (float)nrmp[k][2] * llz;
                uint32_t lum256 = (ndotl > 0.0f) ? (uint32_t)(153.6f + 115.2f * ndotl) : 154u;
                if (c == 0xFFFFFFFFu) {
                    uint32_t lum = (lum256 > 255u) ? 255u : lum256;
                    vc = (lum * 0x00010101u) | 0xFF000000u | am;
                } else {
                    uint32_t ir = ((c & 0xFFu) * lum256) >> 8;
                    uint32_t ig = (((c >> 8) & 0xFFu) * lum256) >> 8;
                    uint32_t ib = (((c >> 16) & 0xFFu) * lum256) >> 8;
                    if (ir > 255u) ir = 255u; if (ig > 255u) ig = 255u; if (ib > 255u) ib = 255u;
                    vc = ir | (ig << 8) | (ib << 16) | (c & 0xFF000000u) | am;
                }
            }
            float u_, v_;
            if (__builtin_expect(uv_is_s16, 0)) { uint32_t pk = uv16[k]; u_ = (float)(int16_t)(pk & 0xFFFFu) * su16; v_ = (float)(int16_t)(pk >> 16) * sv16; }
            else { u_ = uv[k][0] * su; v_ = uv[k][1] * sv; }
            dst[k] = (GxvVert){x, y, invw * w_near, cw, vc, u_, v_, 1.f};
            sx[k] = x; sy[k] = y;
            oc[k] = (uint8_t)((x < 0.0f) | ((x > 512.0f) << 1) | ((y < 0.0f) << 2) | ((y > 448.0f) << 3));
        }
        uint32_t ni = 0;
        int cull_a0 = (jb->st.blend && !jb->st.zwrite && am == 0u);
        if (__builtin_expect(jb->prim_type == 1u || jb->prim_type == 2u, 0)) {
            uint32_t lstep = (jb->prim_type == 1u) ? 2u : 1u;
            for (uint32_t j = 0; j + 1u < n; j += lstep) {
                uint8_t o0 = oc[j], o1 = oc[j + 1u];
                if (((o0 | o1) & 0x80u) || (o0 & o1)) continue;
                if (cull_a0 && (((dst[j].rgba | dst[j + 1u].rgba) & 0xFF000000u) == 0u)) continue;
                idst[ni++] = (uint16_t)j;
                idst[ni++] = (uint16_t)(j + 1u);
            }
        } else if (__builtin_expect(jb->prim_type == 4u, 1)) {
            if (n >= 3u) {
                uint8_t o0 = oc[0], o1 = oc[1];
                float x0 = sx[0], y0 = sy[0], x1 = sx[1], y1 = sy[1];
                for (uint32_t j = 0; j + 2u < n; j++) {
                    uint8_t o2 = oc[j + 2u];
                    float x2 = sx[j + 2u], y2 = sy[j + 2u];
                    if (!(((o0 | o1 | o2) & 0x80u) || (o0 & o1 & o2))) {
                        if (!cull_a0 || (((dst[j].rgba | dst[j + 1u].rgba | dst[j + 2u].rgba) & 0xFF000000u) != 0u)) {
                            if (!((pos[j][0] == pos[j + 1u][0] && pos[j][1] == pos[j + 1u][1] && pos[j][2] == pos[j + 1u][2]) ||
                                  (pos[j + 1u][0] == pos[j + 2u][0] && pos[j + 1u][1] == pos[j + 2u][1] && pos[j + 1u][2] == pos[j + 2u][2]) ||
                                  (pos[j][0] == pos[j + 2u][0] && pos[j][1] == pos[j + 2u][1] && pos[j][2] == pos[j + 2u][2]) ||
                                  (fabsf(x0 - x1) < 0.01f && fabsf(y0 - y1) < 0.01f) ||
                                  (fabsf(x1 - x2) < 0.01f && fabsf(y1 - y2) < 0.01f) ||
                                  (fabsf(x0 - x2) < 0.01f && fabsf(y0 - y2) < 0.01f))) {
                                idst[ni++] = (uint16_t)j;
                                if (j & 1u) { idst[ni++] = (uint16_t)(j + 2u); idst[ni++] = (uint16_t)(j + 1u); }
                                else        { idst[ni++] = (uint16_t)(j + 1u); idst[ni++] = (uint16_t)(j + 2u); }
                            }
                        }
                    }
                    o0 = o1; o1 = o2; x0 = x1; y0 = y1; x1 = x2; y1 = y2;
                }
            }
        } else if (jb->prim_type == 5u) {
            for (uint32_t j = 0; j + 2u < n; j++) {
                uint8_t o0 = oc[0], o1 = oc[j + 1u], o2 = oc[j + 2u];
                if (((o0 | o1 | o2) & 0x80u) || (o0 & o1 & o2)) continue;
                if (cull_a0 && (((dst[0].rgba | dst[j + 1u].rgba | dst[j + 2u].rgba) & 0xFF000000u) == 0u)) continue;
                idst[ni++] = 0u;
                idst[ni++] = (uint16_t)(j + 1u);
                idst[ni++] = (uint16_t)(j + 2u);
            }
        } else {
            for (uint32_t j = 0; j + 2u < n; j += 3u) {
                uint8_t o0 = oc[j], o1 = oc[j + 1u], o2 = oc[j + 2u];
                if (((o0 | o1 | o2) & 0x80u) || (o0 & o1 & o2)) continue;
                if (cull_a0 && (((dst[j].rgba | dst[j + 1u].rgba | dst[j + 2u].rgba) & 0xFF000000u) == 0u)) continue;
                float x0 = sx[j], y0 = sy[j], x1 = sx[j + 1u], y1 = sy[j + 1u], x2 = sx[j + 2u], y2 = sy[j + 2u];
                if ((x0 == x1 && y0 == y1) || (x1 == x2 && y1 == y2) || (x0 == x2 && y0 == y2)) continue;
                idst[ni++] = (uint16_t)j;
                idst[ni++] = (uint16_t)(j + 1u);
                idst[ni++] = (uint16_t)(j + 2u);
            }
        }
        jb->o_nv = ni ? n : 0;
        jb->oi_ni = ni;
        jb->oo_nv = 0;
        jb->ooi_ni = 0;
        return;
    }
#endif

    /* Pass 30: Skinned Turbo III - pre-scale MVP by {vp0,vp1,1,1}, defer rnx/rny/rnz & cbm0..2 out of rigid 1-bone path */
#ifdef __ARM_NEON
    {
        float vps[4] = { vp0, vp1, 1.0f, 1.0f };
        float32x4_t vv = vld1q_f32(vps);
        m0 = vmulq_f32(m0, vv); m1 = vmulq_f32(m1, vv); m2 = vmulq_f32(m2, vv); m3 = vmulq_f32(m3, vv);
    }
    uint32_t last_srel = 0xFFFFFFFFu, last_t_srel = 0xFFFFFFFFu;
    float32x4_t cm0 = m0, cm1 = m1, cm2 = m2, cm3 = m3;
    float32x4_t t_cm00 = vdupq_n_f32(0.0f), t_cm10 = t_cm00, t_cm20 = t_cm00, t_cm30 = t_cm00;
    float32x4_t t_cm01 = t_cm00, t_cm11 = t_cm00, t_cm21 = t_cm00, t_cm31 = t_cm00;
    float32x4_t t_cm03 = t_cm00, t_cm13 = t_cm00, t_cm23 = t_cm00, t_cm33 = t_cm00;
    float32x4_t vsu_s = vdupq_n_f32(su), vsv_s = vdupq_n_f32(sv);
    float blx = 0.0f, bly = 0.0f, blz = 0.0f;
    float onx0 = 0.0f, onx1 = 0.0f, onx2 = 0.0f;
    float ony0 = 0.0f, ony1 = 0.0f, ony2 = 0.0f;
#if TOA_SKIN_BONE_CACHE
    ToaBoneCacheEntry bcache[TOA_BONE_CACHE_MAX];
    uint64_t bcache_mask = 0ull;
#endif
#endif
    int has_outline = jb->has_outline;
    GxvVert *dst = B->out + jb->o_off;
    uint16_t *idst = B->oidx + jb->oi_off;
    uint8_t oc[256];
    int _allow_b2w_gen = (use_col && jb->st.tex && (!TOA_NO_FX_BLACK_TO_WHITE || !(jb->st.blend && !jb->st.zwrite) || (TOA_WAVE34_ADD_FX_B2W && jb->st.blend && jb->st.dst == GXV_BLEND_ONE && toa_all_black_rgb(colp, n))));
    for (uint32_t k = 0; k < n; k++) {
        float px = pos[k][0], py = pos[k][1], pz = pos[k][2];
        float cx, cy, cw;
        float wnx = 0.0f, wny = 1.0f, wnz = 0.0f;
        float ndotl_pre = 0.0f, pxn_pre = 0.0f, pyn_pre = 0.0f;
        int rigid_nrm = 0;
        if (is_skin) {
#ifdef __ARM_NEON
            uint32_t sw0 = skinp[k][0];
            uint32_t s123 = skinp[k][1] | skinp[k][2] | skinp[k][3];
            if (sw0 && !s123) {
                uint32_t wf0 = sw0 & 0xFFFFFC00u, boff0 = sw0 & 0x3FCu, rel0 = (boff0 >= 4u) ? (boff0 - 4u) : 0u;
                float wt0; memcpy(&wt0, &wf0, 4);
                if (wt0 > 0.01f && rel0 + 4u <= bcnt) {
                    if (rel0 != last_srel) {
#if TOA_SKIN_BONE_CACHE
                        uint32_t bi0 = rel0 >> 2;
                        if (__builtin_expect(bi0 < TOA_BONE_CACHE_MAX, 1)) {
                            if (!(bcache_mask & (1ull << bi0))) {
                                toa_bone_cache_fill(&bcache[bi0], bones[rel0], m0, m1, m2, m3,
                                                    has_nrm, has_outline, lx, ly, lz, jb->m);
                                bcache_mask |= (1ull << bi0);
                            }
                            const ToaBoneCacheEntry *ce = &bcache[bi0];
                            cm0 = ce->cm0; cm1 = ce->cm1; cm2 = ce->cm2; cm3 = ce->cm3;
                            if (has_nrm) {
                                blx = ce->blx; bly = ce->bly; blz = ce->blz;
                                if (has_outline) {
                                    onx0 = ce->onx0; onx1 = ce->onx1; onx2 = ce->onx2;
                                    ony0 = ce->ony0; ony1 = ce->ony1; ony2 = ce->ony2;
                                }
                            }
                        } else
#endif
                        {
                            const float *bm = bones[rel0];
                            cm0 = vmlaq_n_f32(vmlaq_n_f32(vmulq_n_f32(m0, bm[0]), m1, bm[1]), m2, bm[2]);
                            cm1 = vmlaq_n_f32(vmlaq_n_f32(vmulq_n_f32(m0, bm[4]), m1, bm[5]), m2, bm[6]);
                            cm2 = vmlaq_n_f32(vmlaq_n_f32(vmulq_n_f32(m0, bm[8]), m1, bm[9]), m2, bm[10]);
                            cm3 = vmlaq_n_f32(vmlaq_n_f32(vmlaq_n_f32(m3, m0, bm[12]), m1, bm[13]), m2, bm[14]);
                            if (has_nrm) {
                                /* Pass 25: bone-local light vector & 2-row outline normal matrix (no per-vert NEON normal xform!) */
                                blx = (bm[0]*lx + bm[1]*ly + bm[2]*lz) * (1.0f / 127.0f);
                                bly = (bm[4]*lx + bm[5]*ly + bm[6]*lz) * (1.0f / 127.0f);
                                blz = (bm[8]*lx + bm[9]*ly + bm[10]*lz) * (1.0f / 127.0f);
                                if (has_outline) {
                                    onx0 = bm[0]*jb->m[0][0] + bm[1]*jb->m[1][0] + bm[2]*jb->m[2][0];
                                    onx1 = bm[4]*jb->m[0][0] + bm[5]*jb->m[1][0] + bm[6]*jb->m[2][0];
                                    onx2 = bm[8]*jb->m[0][0] + bm[9]*jb->m[1][0] + bm[10]*jb->m[2][0];
                                    ony0 = bm[0]*jb->m[0][1] + bm[1]*jb->m[1][1] + bm[2]*jb->m[2][1];
                                    ony1 = bm[4]*jb->m[0][1] + bm[5]*jb->m[1][1] + bm[6]*jb->m[2][1];
                                    ony2 = bm[8]*jb->m[0][1] + bm[9]*jb->m[1][1] + bm[10]*jb->m[2][1];
                                }
                            }
                        }
                        last_srel = rel0;
                    }
                    /* 4-wide NEON batch for 4 consecutive rigid 1-bone vertices sharing sw0 */
                    if (__builtin_expect(wt0 >= 0.99f && k + 4u <= n && !use_tint && (TOA_SKIN_4WIDE_USECOL || !use_col) && IS_SKIN_MPG(mpg_end) &&
                        skinp[k+1][0] == sw0 && skinp[k+2][0] == sw0 && skinp[k+3][0] == sw0 &&
                        (skinp[k+1][1] | skinp[k+1][2] | skinp[k+1][3] | skinp[k+2][1] | skinp[k+2][2] | skinp[k+2][3] | skinp[k+3][1] | skinp[k+3][2] | skinp[k+3][3]) == 0u, 1)) {
                        if (rel0 != last_t_srel) {
                            float acm[16];
                            vst1q_f32(acm, cm0); vst1q_f32(acm + 4, cm1); vst1q_f32(acm + 8, cm2); vst1q_f32(acm + 12, cm3);
                            t_cm00 = vdupq_n_f32(acm[0]);  t_cm10 = vdupq_n_f32(acm[4]);  t_cm20 = vdupq_n_f32(acm[8]);  t_cm30 = vdupq_n_f32(acm[12]);
                            t_cm01 = vdupq_n_f32(acm[1]);  t_cm11 = vdupq_n_f32(acm[5]);  t_cm21 = vdupq_n_f32(acm[9]);  t_cm31 = vdupq_n_f32(acm[13]);
                            t_cm03 = vdupq_n_f32(acm[3]);  t_cm13 = vdupq_n_f32(acm[7]);  t_cm23 = vdupq_n_f32(acm[11]); t_cm33 = vdupq_n_f32(acm[15]);
                            last_t_srel = rel0;
                        }
                        float32x4x3_t vp = vld3q_f32(&pos[k][0]);
                        float32x4_t vcx = vmlaq_f32(vmlaq_f32(vmlaq_f32(t_cm30, t_cm00, vp.val[0]), t_cm10, vp.val[1]), t_cm20, vp.val[2]);
                        float32x4_t vcy = vmlaq_f32(vmlaq_f32(vmlaq_f32(t_cm31, t_cm01, vp.val[0]), t_cm11, vp.val[1]), t_cm21, vp.val[2]);
                        float32x4_t vcw = vmlaq_f32(vmlaq_f32(vmlaq_f32(t_cm33, t_cm03, vp.val[0]), t_cm13, vp.val[1]), t_cm23, vp.val[2]);
                        float32x4_t vr  = vrecpeq_f32(vcw);
                        vr = vmulq_f32(vr, vrecpsq_f32(vcw, vr));
                        float32x4_t vsx = vmulq_f32(vcx, vr);
                        float32x4_t vsy = vmulq_f32(vcy, vr);
                        float asx[4], asy[4], aiz[4], acw[4], au[4], av[4], andotl[4], asnx[4], asny[4];
                        vst1q_f32(asx, vsx); vst1q_f32(asy, vsy); vst1q_f32(aiz, vmulq_n_f32(vr, w_near)); vst1q_f32(acw, vcw);
                        if (__builtin_expect(!uv_is_s16, 1)) {
                            float32x4x2_t vuv = vld2q_f32(&uv[k][0]);
                            vst1q_f32(au, vmulq_f32(vuv.val[0], vsu_s));
                            vst1q_f32(av, vmulq_f32(vuv.val[1], vsv_s));
                        }
                        if (has_nrm) {
                            int32_t inx[4] = { nrmp[k][0], nrmp[k+1][0], nrmp[k+2][0], nrmp[k+3][0] };
                            int32_t iny[4] = { nrmp[k][1], nrmp[k+1][1], nrmp[k+2][1], nrmp[k+3][1] };
                            int32_t inz[4] = { nrmp[k][2], nrmp[k+1][2], nrmp[k+2][2], nrmp[k+3][2] };
                            float32x4_t vnx = vcvtq_f32_s32(vld1q_s32(inx));
                            float32x4_t vny = vcvtq_f32_s32(vld1q_s32(iny));
                            float32x4_t vnz = vcvtq_f32_s32(vld1q_s32(inz));
                            vst1q_f32(andotl, vmlaq_n_f32(vmlaq_n_f32(vmulq_n_f32(vnx, blx), vny, bly), vnz, blz));
                            if (has_outline) {
                                float32x4_t vpx = vmlaq_n_f32(vmlaq_n_f32(vmulq_n_f32(vnx, onx0), vny, onx1), vnz, onx2);
                                float32x4_t vpy = vmlaq_n_f32(vmlaq_n_f32(vmulq_n_f32(vnx, ony0), vny, ony1), vnz, ony2);
                                float32x4_t vp2 = vmlaq_f32(vmulq_f32(vpx, vpx), vpy, vpy);
                                uint32x4_t vmsk = vcgtq_f32(vp2, vdupq_n_f32(1e-8f));
                                float32x4_t vsafe = vbslq_f32(vmsk, vp2, vdupq_n_f32(1.0f));
                                float32x4_t vipl = vrsqrteq_f32(vsafe);
                                vipl = vmulq_f32(vipl, vrsqrtsq_f32(vmulq_f32(vsafe, vipl), vipl));
                                vipl = vbslq_f32(vmsk, vipl, vdupq_n_f32(0.0f));
                                vst1q_f32(asnx, vmulq_n_f32(vmulq_f32(vpx, vipl), 0.65f));
                                vst1q_f32(asny, vmulq_n_f32(vmulq_f32(vpy, vipl), 0.82f));
                            }
                        }
                        for (uint32_t j = 0; j < 4u; j++) {
                            uint32_t idx = k + j;
                            float x = asx[j], y = asy[j];
                            if (acw[j] <= w_near || x < -1792.0f || x > 2304.0f || y < -1824.0f || y > 2272.0f) {
                                iz[idx] = -1.0f;
                                dst[idx] = (GxvVert){0, 0, 0, 1.f, 0, 0, 0, 1.f};
                                oc[idx] = 0xFFu;
                                continue;
                            }
                            iz[idx] = aiz[j]; sx[idx] = x; sy[idx] = y;
                            uint32_t c = use_col ? colp[idx] : 0xFFFFFFFFu;
                            if (use_col && jb->st.tex && (c & 0x00FFFFFFu) == 0u && (c & 0xFF000000u) >= 0x7F000000u) c |= 0x00FFFFFFu;
                            uint32_t vc;
                            if (!has_nrm) {
                                vc = c | am;
                            } else {
                                float ndotl = andotl[j];
                                if (has_outline) { snx[idx] = asnx[j]; sny[idx] = asny[j]; }
                                if (c == 0xFFFFFFFFu) {
                                    if (ndotl <= 0.05f) vc = 0xFFAB999Eu;
                                    else if (ndotl >= 0.21f) vc = 0xFFFFFFFFu;
                                    else {
                                        float t = (ndotl - 0.05f) * 6.25f;
                                        uint32_t ir = (uint32_t)((0.62f + 0.42f * t) * 256.0f); if (ir > 255u) ir = 255u;
                                        uint32_t ig = (uint32_t)((0.60f + 0.42f * t) * 256.0f); if (ig > 255u) ig = 255u;
                                        uint32_t ib = (uint32_t)((0.67f + 0.35f * t) * 256.0f); if (ib > 255u) ib = 255u;
                                        vc = ir | (ig << 8) | (ib << 16) | 0xFF000000u;
                                    }
                                } else {
                                    float t = (ndotl - 0.05f) * 6.25f;
                                    if (t < 0.0f) t = 0.0f; else if (t > 1.0f) t = 1.0f;
                                    uint32_t lr256 = (uint32_t)((0.62f + 0.42f * t) * 256.0f);
                                    uint32_t lg256 = (uint32_t)((0.60f + 0.42f * t) * 256.0f);
                                    uint32_t lb256 = (uint32_t)((0.67f + 0.35f * t) * 256.0f);
                                    uint32_t ir = ((c & 0xFFu) * lr256) >> 8; if (ir > 255u) ir = 255u;
                                    uint32_t ig = (((c >> 8) & 0xFFu) * lg256) >> 8; if (ig > 255u) ig = 255u;
                                    uint32_t ib = (((c >> 16) & 0xFFu) * lb256) >> 8; if (ib > 255u) ib = 255u;
                                    vc = ir | (ig << 8) | (ib << 16) | (c & 0xFF000000u) | am;
                                }
                            }
                            float u_, v_;
                            if (__builtin_expect(uv_is_s16, 0)) { uint32_t pk = uv16[idx]; u_ = (float)(int16_t)(pk & 0xFFFFu) * su16; v_ = (float)(int16_t)(pk >> 16) * sv16; }
                            else { u_ = au[j]; v_ = av[j]; }
                            dst[idx] = (GxvVert){x, y, aiz[j], acw[j], vc, u_, v_, 1.f};
                            oc[idx] = (uint8_t)((x < 0.0f) | ((x > 512.0f) << 1) | ((y < 0.0f) << 2) | ((y > 448.0f) << 3));
                        }
                        k += 3u;
                        continue;
                    }
                    float32x4_t r;
                    if (__builtin_expect(wt0 >= 0.99f, 1)) {
                        r = vmlaq_n_f32(vmlaq_n_f32(vmlaq_n_f32(cm3, cm0, px), cm1, py), cm2, pz);
                        rigid_nrm = 2; /* use bone-local blx/bly/blz and onx/ony directly */
                    } else {
                        const float *bm = bones[rel0];
                        float32x4_t cbm0 = vld1q_f32(bm), cbm1 = vld1q_f32(bm + 4), cbm2 = vld1q_f32(bm + 8), bm3 = vld1q_f32(bm + 12);
                        float32x4_t bp = vmulq_n_f32(vmlaq_n_f32(vmlaq_n_f32(vmlaq_n_f32(bm3, cbm0, px), cbm1, py), cbm2, pz), wt0);
                        r = vmlaq_n_f32(vmlaq_n_f32(vmlaq_n_f32(m3, m0, vgetq_lane_f32(bp, 0)), m1, vgetq_lane_f32(bp, 1)), m2, vgetq_lane_f32(bp, 2));
                        if (has_nrm) {
                            float rnx = (float)nrmp[k][0] * (1.0f / 127.0f), rny = (float)nrmp[k][1] * (1.0f / 127.0f), rnz = (float)nrmp[k][2] * (1.0f / 127.0f);
                            float32x4_t bn = vmlaq_n_f32(vmlaq_n_f32(vmulq_n_f32(cbm0, rnx), cbm1, rny), cbm2, rnz);
                            wnx = vgetq_lane_f32(bn, 0); wny = vgetq_lane_f32(bn, 1); wnz = vgetq_lane_f32(bn, 2);
                        }
                    }
                    cx = vgetq_lane_f32(r, 0); cy = vgetq_lane_f32(r, 1); cw = vgetq_lane_f32(r, 3);
                } else {
                    float32x4_t r = vmlaq_n_f32(vmlaq_n_f32(vmlaq_n_f32(m3, m0, px), m1, py), m2, pz);
                    cx = vgetq_lane_f32(r, 0); cy = vgetq_lane_f32(r, 1); cw = vgetq_lane_f32(r, 3);
                    if (has_nrm) { wnx = (float)nrmp[k][0] * (1.0f / 127.0f); wny = (float)nrmp[k][1] * (1.0f / 127.0f); wnz = (float)nrmp[k][2] * (1.0f / 127.0f); }
                }
            } else {
#ifndef TOA_SKIN_2BONE_FAST
#define TOA_SKIN_2BONE_FAST 1
#endif
#if TOA_SKIN_2BONE_FAST
                uint32_t sw1 = skinp[k][1];
                if (__builtin_expect(sw0 && sw1 && !(skinp[k][2] | skinp[k][3]), 1)) {
                    uint32_t wf0 = sw0 & 0xFFFFFC00u, boff0 = sw0 & 0x3FCu, rel0 = (boff0 >= 4u) ? (boff0 - 4u) : 0u;
                    uint32_t wf1 = sw1 & 0xFFFFFC00u, boff1 = sw1 & 0x3FCu, rel1 = (boff1 >= 4u) ? (boff1 - 4u) : 0u;
                    float wt0, wt1; memcpy(&wt0, &wf0, 4); memcpy(&wt1, &wf1, 4);
                    if (wt0 > 0.0f && wt1 > 0.0f && rel0 + 4u <= bcnt && rel1 + 4u <= bcnt) {
#if TOA_SKIN_BONE_CACHE
                        uint32_t bi0 = rel0 >> 2, bi1 = rel1 >> 2;
                        if (__builtin_expect(bi0 < TOA_BONE_CACHE_MAX && bi1 < TOA_BONE_CACHE_MAX && fabsf((wt0 + wt1) - 1.0f) < 0.01f, 1)) {
                            if (!(bcache_mask & (1ull << bi0))) {
                                toa_bone_cache_fill(&bcache[bi0], bones[rel0], m0, m1, m2, m3,
                                                    has_nrm, has_outline, lx, ly, lz, jb->m);
                                bcache_mask |= (1ull << bi0);
                            }
                            if (!(bcache_mask & (1ull << bi1))) {
                                toa_bone_cache_fill(&bcache[bi1], bones[rel1], m0, m1, m2, m3,
                                                    has_nrm, has_outline, lx, ly, lz, jb->m);
                                bcache_mask |= (1ull << bi1);
                            }
                            const ToaBoneCacheEntry *eA = &bcache[bi0];
                            const ToaBoneCacheEntry *eB = &bcache[bi1];
                            float32x4_t rA = vmlaq_n_f32(vmlaq_n_f32(vmlaq_n_f32(eA->cm3, eA->cm0, px), eA->cm1, py), eA->cm2, pz);
                            float32x4_t rB = vmlaq_n_f32(vmlaq_n_f32(vmlaq_n_f32(eB->cm3, eB->cm0, px), eB->cm1, py), eB->cm2, pz);
                            float32x4_t r  = vmlaq_n_f32(vmulq_n_f32(rA, wt0), rB, wt1);
                            cx = vgetq_lane_f32(r, 0); cy = vgetq_lane_f32(r, 1); cw = vgetq_lane_f32(r, 3);
                            if (has_nrm) {
                                float nx0 = (float)nrmp[k][0], ny0 = (float)nrmp[k][1], nz0 = (float)nrmp[k][2];
                                ndotl_pre = wt0 * (nx0 * eA->blx + ny0 * eA->bly + nz0 * eA->blz)
                                          + wt1 * (nx0 * eB->blx + ny0 * eB->bly + nz0 * eB->blz);
                                if (has_outline) {
                                    pxn_pre = wt0 * (nx0 * eA->onx0 + ny0 * eA->onx1 + nz0 * eA->onx2)
                                            + wt1 * (nx0 * eB->onx0 + ny0 * eB->onx1 + nz0 * eB->onx2);
                                    pyn_pre = wt0 * (nx0 * eA->ony0 + ny0 * eA->ony1 + nz0 * eA->ony2)
                                            + wt1 * (nx0 * eB->ony0 + ny0 * eB->ony1 + nz0 * eB->ony2);
                                }
                                rigid_nrm = 3;
                            }
                            goto skin_2bone_done;
                        }
#endif
                        const float *bmA = bones[rel0];
                        float32x4_t a0 = vld1q_f32(bmA), a1 = vld1q_f32(bmA + 4), a2 = vld1q_f32(bmA + 8), a3 = vld1q_f32(bmA + 12);
                        float32x4_t bp = vmulq_n_f32(vmlaq_n_f32(vmlaq_n_f32(vmlaq_n_f32(a3, a0, px), a1, py), a2, pz), wt0);
                        const float *bmB = bones[rel1];
                        float32x4_t b0 = vld1q_f32(bmB), b1 = vld1q_f32(bmB + 4), b2 = vld1q_f32(bmB + 8), b3 = vld1q_f32(bmB + 12);
                        bp = vmlaq_n_f32(bp, vmlaq_n_f32(vmlaq_n_f32(vmlaq_n_f32(b3, b0, px), b1, py), b2, pz), wt1);
                        if (has_nrm) {
                            float rnx = (float)nrmp[k][0] * (1.0f / 127.0f), rny = (float)nrmp[k][1] * (1.0f / 127.0f), rnz = (float)nrmp[k][2] * (1.0f / 127.0f);
                            float32x4_t bn = vmulq_n_f32(vmlaq_n_f32(vmlaq_n_f32(vmulq_n_f32(a0, rnx), a1, rny), a2, rnz), wt0);
                            bn = vmlaq_n_f32(bn, vmlaq_n_f32(vmlaq_n_f32(vmulq_n_f32(b0, rnx), b1, rny), b2, rnz), wt1);
                            wnx = vgetq_lane_f32(bn, 0); wny = vgetq_lane_f32(bn, 1); wnz = vgetq_lane_f32(bn, 2);
                        }
                        float32x4_t r = vmlaq_n_f32(vmlaq_n_f32(vmlaq_n_f32(m3, m0, vgetq_lane_f32(bp, 0)), m1, vgetq_lane_f32(bp, 1)), m2, vgetq_lane_f32(bp, 2));
                        cx = vgetq_lane_f32(r, 0); cy = vgetq_lane_f32(r, 1); cw = vgetq_lane_f32(r, 3);
                        goto skin_2bone_done;
                    }
                }
#endif
                float rnx = has_nrm ? (float)nrmp[k][0] * (1.0f / 127.0f) : 0.0f;
                float rny = has_nrm ? (float)nrmp[k][1] * (1.0f / 127.0f) : 1.0f;
                float rnz = has_nrm ? (float)nrmp[k][2] * (1.0f / 127.0f) : 0.0f;
                float wsum = 0.0f;
                float32x4_t bacc = vdupq_n_f32(0.0f);
                float32x4_t bnacc = vdupq_n_f32(0.0f);
                for (int b = 0; b < 4; b++) {
                    uint32_t sw = skinp[k][b];
                    if (!sw) continue;
                    uint32_t wf = sw & 0xFFFFFC00u, boff = sw & 0x3FCu, rel = (boff >= 4u) ? (boff - 4u) : 0u;
                    float wt; memcpy(&wt, &wf, 4);
                    if (wt <= 0.0f || rel + 4u > bcnt) continue;
                    const float *bm = bones[rel];
                    float32x4_t bm0 = vld1q_f32(bm), bm1 = vld1q_f32(bm + 4), bm2 = vld1q_f32(bm + 8), bm3 = vld1q_f32(bm + 12);
                    float32x4_t bp = vmlaq_n_f32(vmlaq_n_f32(vmlaq_n_f32(bm3, bm0, px), bm1, py), bm2, pz);
                    bacc = vmlaq_n_f32(bacc, bp, wt);
                    if (has_nrm) {
                        float32x4_t bn = vmlaq_n_f32(vmlaq_n_f32(vmulq_n_f32(bm0, rnx), bm1, rny), bm2, rnz);
                        bnacc = vmlaq_n_f32(bnacc, bn, wt);
                    }
                    wsum += wt;
                }
                float tx = (wsum > 0.01f) ? vgetq_lane_f32(bacc, 0) : px;
                float ty = (wsum > 0.01f) ? vgetq_lane_f32(bacc, 1) : py;
                float tz = (wsum > 0.01f) ? vgetq_lane_f32(bacc, 2) : pz;
                if (wsum > 0.01f && has_nrm) {
                    wnx = vgetq_lane_f32(bnacc, 0); wny = vgetq_lane_f32(bnacc, 1); wnz = vgetq_lane_f32(bnacc, 2);
                } else if (has_nrm) { wnx = rnx; wny = rny; wnz = rnz; }
                float32x4_t r = vmlaq_n_f32(vmlaq_n_f32(vmlaq_n_f32(m3, m0, tx), m1, ty), m2, tz);
                cx = vgetq_lane_f32(r, 0); cy = vgetq_lane_f32(r, 1); cw = vgetq_lane_f32(r, 3);
            }
#if TOA_SKIN_2BONE_FAST
            skin_2bone_done:;
#endif
#else
            float bx = 0, by = 0, bz = 0, bnx = 0, bny = 0, bnz = 0;
            for (int b = 0; b < 4; b++) {
                uint32_t sw = skinp[k][b];
                if (!sw) continue;
                uint32_t wf = sw & 0xFFFFFC00u, boff = sw & 0x3FCu, rel = (boff >= 4u) ? (boff - 4u) : 0u;
                float wt; memcpy(&wt, &wf, 4);
                if (wt <= 0.0f || rel + 4u > bcnt) continue;
                const float *bm = bones[rel];
                bx += wt * (px*bm[0] + py*bm[4] + pz*bm[8]  + bm[12]);
                by += wt * (px*bm[1] + py*bm[5] + pz*bm[9]  + bm[13]);
                bz += wt * (px*bm[2] + py*bm[6] + pz*bm[10] + bm[14]);
                if (has_nrm) {
                    bnx += wt * (rnx*bm[0] + rny*bm[4] + rnz*bm[8]);
                    bny += wt * (rnx*bm[1] + rny*bm[5] + rnz*bm[9]);
                    bnz += wt * (rnx*bm[2] + rny*bm[6] + rnz*bm[10]);
                }
                wsum += wt;
            }
            float tx = (wsum > 0.01f) ? bx : px;
            float ty = (wsum > 0.01f) ? by : py;
            float tz = (wsum > 0.01f) ? bz : pz;
            if (wsum > 0.01f && has_nrm) { wnx = bnx; wny = bny; wnz = bnz; }
            else if (has_nrm) { wnx = rnx; wny = rny; wnz = rnz; }
            cx = tx*jb->m[0][0] + ty*jb->m[1][0] + tz*jb->m[2][0] + jb->m[3][0];
            cy = tx*jb->m[0][1] + ty*jb->m[1][1] + tz*jb->m[2][1] + jb->m[3][1];
            cw = tx*jb->m[0][3] + ty*jb->m[1][3] + tz*jb->m[2][3] + jb->m[3][3];
#endif
        } else {
#ifdef __ARM_NEON
            float32x4_t r = vmlaq_n_f32(vmlaq_n_f32(vmlaq_n_f32(m3, m0, px), m1, py), m2, pz);
            cx = vgetq_lane_f32(r, 0); cy = vgetq_lane_f32(r, 1); cw = vgetq_lane_f32(r, 3);
#else
            cx = px*jb->m[0][0] + py*jb->m[1][0] + pz*jb->m[2][0] + jb->m[3][0];
            cy = px*jb->m[0][1] + py*jb->m[1][1] + pz*jb->m[2][1] + jb->m[3][1];
            cw = px*jb->m[0][3] + py*jb->m[1][3] + pz*jb->m[2][3] + jb->m[3][3];
#endif
        }
        if (cw <= w_near) {
            iz[k] = -1.0f;
            dst[k] = (GxvVert){0, 0, 0, 1.f, 0, 0, 0, 1.f};
            oc[k] = 0xFFu;
            continue;
        }
#if defined(__ARM_NEON) && (!defined(TOA_NEON_FAST_RECIP) || TOA_NEON_FAST_RECIP)
        float32x2_t vcw_s = vdup_n_f32(cw);
        float32x2_t vr_s  = vrecpe_f32(vcw_s);
        vr_s = vmul_f32(vr_s, vrecps_f32(vcw_s, vr_s));
        float invw = vget_lane_f32(vr_s, 0);
        float x = cx * invw;
        float y = cy * invw;
#else
        float invw = 1.0f / cw;
#ifdef __ARM_NEON
        float x = cx * invw;
        float y = cy * invw;
#else
        float x = cx * invw * vp0;
        float y = cy * invw * vp1;
#endif
#endif
        if (x < -1792.0f || x > 2304.0f || y < -1824.0f || y > 2272.0f) {
            iz[k] = -1.0f;
            dst[k] = (GxvVert){0, 0, 0, 1.f, 0, 0, 0, 1.f};
            oc[k] = 0xFFu;
            continue;
        }
        iz[k] = invw * w_near;
        sx[k] = x;
        sy[k] = y;
        uint32_t c = use_col ? colp[k] : 0xFFFFFFFFu;
        if (_allow_b2w_gen && (c & 0x00FFFFFFu) == 0u && (c & 0xFF000000u) >= 0x7F000000u) c |= 0x00FFFFFFu;
        uint32_t vc;
        if (use_tint) {
            uint32_t ir = ((c & 0xFFu) * tr) >> 8;
            uint32_t ig = (((c >> 8) & 0xFFu) * tg) >> 8;
            uint32_t ib = (((c >> 16) & 0xFFu) * tb) >> 8;
            uint32_t ia = (((c >> 24) & 0xFFu) * ta) >> 8;
            if (ir > 255u) ir = 255u; if (ig > 255u) ig = 255u;
            if (ib > 255u) ib = 255u; if (ia > 255u) ia = 255u;
            vc = ir | (ig << 8) | (ib << 16) | (ia << 24) | am;
        } else if (!has_nrm) {
            vc = c | am;
        } else {
            float ndotl;
            if (rigid_nrm == 3) {
                ndotl = ndotl_pre;
            } else if (rigid_nrm == 2) {
                ndotl = (float)nrmp[k][0] * blx + (float)nrmp[k][1] * bly + (float)nrmp[k][2] * blz;
            } else if (!is_skin && !IS_SKIN_MPG(mpg_end)) {
                ndotl = (float)nrmp[k][0] * llx + (float)nrmp[k][1] * lly + (float)nrmp[k][2] * llz;
            } else {
                if (!is_skin) {
                    float rnx = (float)nrmp[k][0] * (1.0f / 127.0f);
                    float rny = (float)nrmp[k][1] * (1.0f / 127.0f);
                    float rnz = (float)nrmp[k][2] * (1.0f / 127.0f);
                    wnx = rnx*jb->nm[0][0] + rny*jb->nm[1][0] + rnz*jb->nm[2][0];
                    wny = rnx*jb->nm[0][1] + rny*jb->nm[1][1] + rnz*jb->nm[2][1];
                    wnz = rnx*jb->nm[0][2] + rny*jb->nm[1][2] + rnz*jb->nm[2][2];
                }
                if (!rigid_nrm) {
                    float n2 = wnx*wnx + wny*wny + wnz*wnz;
                    if (n2 > 1e-8f) { float inl = fast_rsqrtf(n2); wnx *= inl; wny *= inl; wnz *= inl; }
                }
                ndotl = wnx*lx + wny*ly + wnz*lz;
            }
            if (IS_SKIN_MPG(mpg_end)) {
                if (has_outline) {
                    float pxn, pyn;
                    if (rigid_nrm == 3) {
                        pxn = pxn_pre;
                        pyn = pyn_pre;
                    } else if (rigid_nrm == 2) {
                        float nx0 = (float)nrmp[k][0], ny0 = (float)nrmp[k][1], nz0 = (float)nrmp[k][2];
                        pxn = nx0*onx0 + ny0*onx1 + nz0*onx2;
                        pyn = nx0*ony0 + ny0*ony1 + nz0*ony2;
                    } else {
                        pxn = wnx*jb->m[0][0] + wny*jb->m[1][0] + wnz*jb->m[2][0];
                        pyn = wnx*jb->m[0][1] + wny*jb->m[1][1] + wnz*jb->m[2][1];
                    }
                    float p2 = pxn*pxn + pyn*pyn;
                    if (p2 > 1e-8f) { float ipl = fast_rsqrtf(p2); snx[k] = pxn * ipl * 0.65f; sny[k] = pyn * ipl * 0.82f; }
                    else { snx[k] = 0.0f; sny[k] = 0.0f; }
                }
                if (c == 0xFFFFFFFFu) {
                    /* Pass 30: bit-exact cel-shade fast path (~90% of verts hit shadow or lit plateau) */
                    if (ndotl <= 0.05f) {
                        vc = 0xFFAB999Eu;
                    } else if (ndotl >= 0.21f) {
                        vc = 0xFFFFFFFFu;
                    } else {
                        float t = (ndotl - 0.05f) * 6.25f;
                        uint32_t ir = (uint32_t)((0.62f + 0.42f * t) * 256.0f); if (ir > 255u) ir = 255u;
                        uint32_t ig = (uint32_t)((0.60f + 0.42f * t) * 256.0f); if (ig > 255u) ig = 255u;
                        uint32_t ib = (uint32_t)((0.67f + 0.35f * t) * 256.0f); if (ib > 255u) ib = 255u;
                        vc = ir | (ig << 8) | (ib << 16) | 0xFF000000u;
                    }
                } else {
                    float t = (ndotl - 0.05f) * 6.25f;
                    if (t < 0.0f) t = 0.0f; else if (t > 1.0f) t = 1.0f;
                    uint32_t lr256 = (uint32_t)((0.62f + 0.42f * t) * 256.0f);
                    uint32_t lg256 = (uint32_t)((0.60f + 0.42f * t) * 256.0f);
                    uint32_t lb256 = (uint32_t)((0.67f + 0.35f * t) * 256.0f);
                    uint32_t ir = ((c & 0xFFu) * lr256) >> 8; if (ir > 255u) ir = 255u;
                    uint32_t ig = (((c >> 8) & 0xFFu) * lg256) >> 8; if (ig > 255u) ig = 255u;
                    uint32_t ib = (((c >> 16) & 0xFFu) * lb256) >> 8; if (ib > 255u) ib = 255u;
                    vc = ir | (ig << 8) | (ib << 16) | (c & 0xFF000000u) | am;
                }
            } else {
                float d = (ndotl > 0.0f) ? ndotl : 0.0f;
                uint32_t l256 = (uint32_t)((0.60f + 0.45f * d) * 256.0f);
                if (c == 0xFFFFFFFFu) {
                    uint32_t il = (l256 > 255u) ? 255u : l256;
                    vc = il | (il << 8) | (il << 16) | 0xFF000000u | am;
                } else {
                    uint32_t ir = ((c & 0xFFu) * l256) >> 8; if (ir > 255u) ir = 255u;
                    uint32_t ig = (((c >> 8) & 0xFFu) * l256) >> 8; if (ig > 255u) ig = 255u;
                    uint32_t ib = (((c >> 16) & 0xFFu) * l256) >> 8; if (ib > 255u) ib = 255u;
                    vc = ir | (ig << 8) | (ib << 16) | (c & 0xFF000000u) | am;
                }
            }
        }
        float u_, v_;
        if (__builtin_expect(uv_is_s16, 0)) { uint32_t pk = uv16[k]; u_ = (float)(int16_t)(pk & 0xFFFFu) * su16; v_ = (float)(int16_t)(pk >> 16) * sv16; }
        else { u_ = uv[k][0] * su; v_ = uv[k][1] * sv; }
        dst[k] = (GxvVert){x, y, iz[k], cw, vc, u_, v_, 1.f};
        oc[k] = (uint8_t)((x < 0.0f) | ((x > 512.0f) << 1) | ((y < 0.0f) << 2) | ((y > 448.0f) << 3));
    }
    uint32_t ni = 0;
    int cull_a0 = (jb->st.blend && !jb->st.zwrite && am == 0u);
    if (__builtin_expect(jb->prim_type == 1u || jb->prim_type == 2u, 0)) {
        uint32_t lstep = (jb->prim_type == 1u) ? 2u : 1u;
        for (uint32_t k = 0; k + 1u < n; k += lstep) {
            if (iz[k] <= 0.0f || iz[k+1] <= 0.0f) continue;
            if (oc[k] & oc[k+1]) continue;
            if (cull_a0 && (((dst[k].rgba | dst[k+1].rgba) & 0xFF000000u) == 0u)) continue;
            idst[ni++] = (uint16_t)k;
            idst[ni++] = (uint16_t)(k + 1u);
        }
    } else if (jb->prim_type == 5u) {
        for (uint32_t k = 0; k + 2u < n; k++) {
            if (iz[0] <= 0.0f || iz[k+1] <= 0.0f || iz[k+2] <= 0.0f) continue;
            if (oc[0] & oc[k+1] & oc[k+2]) continue;
            if (cull_a0 && (((dst[0].rgba | dst[k+1].rgba | dst[k+2].rgba) & 0xFF000000u) == 0u)) continue;
            idst[ni++] = 0u;
            idst[ni++] = (uint16_t)(k + 1u);
            idst[ni++] = (uint16_t)(k + 2u);
        }
    } else {
        uint32_t step = (jb->prim_type == 3u) ? 3u : 1u;
        for (uint32_t k = 0; k + 2 < n; k += step) {
            if (iz[k] <= 0.0f || iz[k+1] <= 0.0f || iz[k+2] <= 0.0f) continue;
            if (oc[k] & oc[k+1] & oc[k+2]) continue;
            if (cull_a0 && (((dst[k].rgba | dst[k+1].rgba | dst[k+2].rgba) & 0xFF000000u) == 0u)) continue;
            if ((sx[k] == sx[k+1] && sy[k] == sy[k+1]) ||
                (sx[k+1] == sx[k+2] && sy[k+1] == sy[k+2]) ||
                (sx[k] == sx[k+2] && sy[k] == sy[k+2])) continue;
            idst[ni++] = (uint16_t)k;
            if (step == 1u && (k & 1u)) { idst[ni++] = (uint16_t)(k + 2u); idst[ni++] = (uint16_t)(k + 1u); }
            else                        { idst[ni++] = (uint16_t)(k + 1u); idst[ni++] = (uint16_t)(k + 2u); }
        }
    }
    jb->o_nv = ni ? n : 0;
    jb->oi_ni = ni;
    uint32_t oni = 0;
    if (jb->has_outline && ni) {
        GxvVert *odst = B->oout + jb->oo_off;
        uint16_t *oidst = B->ooidx + jb->ooi_off;
        const uint32_t ink = 0xFF161218u;
        for (uint32_t k = 0; k < n; k++) {
            if (iz[k] > 0.0f) odst[k] = (GxvVert){sx[k]+snx[k], sy[k]+sny[k], iz[k]*0.988f, dst[k].w, ink, 0, 0, 1.f};
            else odst[k] = (GxvVert){0, 0, 0, 1.f, ink, 0, 0, 1.f};
        }
        for (uint32_t k = 0; k + 2 < n; k++) {
            if (iz[k] <= 0.0f || iz[k+1] <= 0.0f || iz[k+2] <= 0.0f) continue;
            if (oc[k] & oc[k+1] & oc[k+2]) continue;
            float oarea = (sx[k+1]-sx[k])*(sy[k+2]-sy[k]) - (sy[k+1]-sy[k])*(sx[k+2]-sx[k]);
            float warea = (k & 1) ? -oarea : oarea;
            if (warea < 0.0f) {
                oidst[oni++] = (uint16_t)(oo_base + k);
                oidst[oni++] = (uint16_t)(oo_base + k + 1u);
                oidst[oni++] = (uint16_t)(oo_base + k + 2u);
            }
        }
    }
    jb->oo_nv = oni ? n : 0;
    jb->ooi_ni = oni;
}

static int gfx_core2_thread(SceSize args, void *argp) {
    (void)args; (void)argp;
    for (;;) {
        sceKernelWaitSema(s_c2_go, 1, NULL);
        __sync_synchronize();
        uint32_t idx = s_c2_cons & (J3D_NBUF - 1u);
        J3dBuf *B = &s_jbuf[idx];
        uint32_t a = s_c2_q_start[idx], b = s_c2_q_end[idx];
        int _p2on = P1_ON();
#if TOA_C1_C2_WORK_ASSIST
        (void)a;
        for (;;) {
            uint32_t i = __sync_fetch_and_add(&s_c2_q_next[idx], 1u);
            if (i >= b) break;
            if (_p2on) {
                uint64_t _t2 = sceKernelGetProcessTimeWide();
                int _sk = B->jobs[i].is_skin;
                exec_3d_run_job(B, &B->jobs[i]);
                uint64_t _d2 = sceKernelGetProcessTimeWide() - _t2;
                if (_sk) s_p2_skin += _d2; else s_p2_stat += _d2;
            } else {
                exec_3d_run_job(B, &B->jobs[i]);
            }
        }
#else
        for (uint32_t i = a; i < b; i++) {
            if (_p2on) {
                uint64_t _t2 = sceKernelGetProcessTimeWide();
                int _sk = B->jobs[i].is_skin;
                exec_3d_run_job(B, &B->jobs[i]);
                uint64_t _d2 = sceKernelGetProcessTimeWide() - _t2;
                if (_sk) s_p2_skin += _d2; else s_p2_stat += _d2;
            } else {
                exec_3d_run_job(B, &B->jobs[i]);
            }
        }
#endif
        __sync_synchronize();
        s_c2_cons++;
        sceKernelSignalSema(s_c2_done, 1);
    }
    return 0;
}

static void j3d_emit_buf(J3dBuf *B) {
    PROF_T0(te0);
    P1_T0(_p1e);
    uint32_t nj = B->nj;
    uint32_t o_ni = 0;
    int has_ost = 0;
    GxvState ost_batched;
#if TOA_GPU_SKIN4
    uint32_t last_bs_off = 0xFFFFFFFFu, last_bs_cnt = 0u;
    int last_bs_h = 0;
#endif
    /* Pass 20: emit each non-empty job directly; gxv_draw_indexed() already batches same-state draws! */
    for (uint32_t i = 0; i < nj; i++) {
        Exec3dJob *jb = &B->jobs[i];
        if (jb->oo_nv && jb->ooi_ni) {
            if (!has_ost) {
                ost_batched = jb->st;
                ost_batched.tex = 0; ost_batched.blend = 0;
                ost_batched.atest = GXV_AT_ALWAYS; ost_batched.zwrite = 1;
                has_ost = 1;
            }
            if (o_ni + jb->ooi_ni <= J3D_MAX_OOUT) {
                memcpy(s_o_idx + o_ni, B->ooidx + jb->ooi_off, jb->ooi_ni * sizeof(uint16_t));
                o_ni += jb->ooi_ni;
            }
        }
        if (jb->gpu_static) {
            if (!jb->o_nv || !jb->oi_ni) { s_3d_empty++; continue; }
            uint32_t end = i + 1u, tot_v = jb->o_nv, tot_i = jb->oi_ni;
            while (end < nj) {
                Exec3dJob *jn = &B->jobs[end];
                if (!jn->gpu_static) break;
                if (!jn->o_nv || !jn->oi_ni) { end++; continue; }
                if (jn->vp0 == jb->vp0 && jn->vp1 == jb->vp1 && jn->vp2 == jb->vp2 &&
                    memcmp(&jn->st, &jb->st, sizeof(GxvState)) == 0 &&
                    memcmp(jn->m, jb->m, 64) == 0 &&
                    tot_v + jn->o_nv <= 65535u && tot_i + jn->oi_ni <= 65535u) {
                    tot_v += jn->o_nv;
                    tot_i += jn->oi_ni;
                    end++;
                } else {
                    break;
                }
            }
            if (!s_v3d_cam_valid || jb->vp0 != s_v3d_last_vp0 || jb->vp1 != s_v3d_last_vp1 ||
                jb->vp2 != s_v3d_last_vp2 || memcmp(jb->m, s_v3d_last_m, 64) != 0) {
                float sxs = (2.0f * jb->vp0) / 512.0f;
                float sys = (-2.0f * jb->vp1) / 448.0f;
                float w_near = (jb->vp2 > 65535.0f) ? (jb->vp2 * (1.0f / 65535.0f)) : 1.0f;
                float proj[16];
                for (int r = 0; r < 4; r++) {
                    float m3 = jb->m[r][3];
                    proj[4 * r + 0] = sxs * jb->m[r][0] - m3;
                    proj[4 * r + 1] = sys * jb->m[r][1] + m3;
                    proj[4 * r + 2] = -m3 + (r == 3 ? (2.0f * w_near) : 0.0f);
                    proj[4 * r + 3] = m3;
                }
                gxv3d_set_camera(proj, 0.0f, 0.0f);
                memcpy(s_v3d_last_m, jb->m, 64);
                s_v3d_last_vp0 = jb->vp0;
                s_v3d_last_vp1 = jb->vp1;
                s_v3d_last_vp2 = jb->vp2;
                s_v3d_cam_valid = 1;
            }
            int rm = 0, im = 0; unsigned voff = 0, ioff = 0;
            ToaV3d *v_dst = (ToaV3d *)gxv3d_frame_alloc(tot_v * (unsigned)sizeof(ToaV3d), &rm, &voff);
            uint16_t *i_dst = v_dst ? (uint16_t *)gxv3d_frame_alloc(tot_i * 2u, &im, &ioff) : NULL;
            if (v_dst && i_dst) {
                uint32_t v_cur = 0, i_cur = 0;
                for (uint32_t k = i; k < end; k++) {
                    Exec3dJob *jk = &B->jobs[k];
                    if (!jk->o_nv || !jk->oi_ni) { s_3d_empty++; continue; }
                    s_draws_3d++;
                    s_draws_v3d++;
                    memcpy(v_dst + v_cur, (const ToaV3d *)(B->out + jk->o_off), jk->o_nv * sizeof(ToaV3d));
#if TOA_GPU_STATIC_TURBO
                    const uint16_t *src_i = jk->use_strip_lut ? s_strip_lut : (B->oidx + jk->oi_off);
#else
                    const uint16_t *src_i = B->oidx + jk->oi_off;
#endif
                    uint16_t *dst_i = i_dst + i_cur;
                    uint32_t ni = jk->oi_ni;
                    if (v_cur == 0u) {
                        memcpy(dst_i, src_i, ni * 2u);
                    } else {
                        uint16_t vb = (uint16_t)v_cur;
                        uint32_t j = 0;
#ifdef __ARM_NEON
                        uint16x8_t vbase = vdupq_n_u16(vb);
                        for (; j + 8u <= ni; j += 8u)
                            vst1q_u16(dst_i + j, vaddq_u16(vld1q_u16(src_i + j), vbase));
#endif
                        for (; j < ni; j++) dst_i[j] = (uint16_t)(src_i[j] + vb);
                    }
                    v_cur += jk->o_nv;
                    i_cur += ni;
                }
                static const float k_id12[12] = { 1,0,0, 0,1,0, 0,0,1, 0,0,0 };
                Gxv3dDraw dd;
                memset(&dd, 0, sizeof(dd));
                memcpy(dd.world, k_id12, sizeof(k_id12));
                dd.uscale = 1.0f;
                dd.light = 0;
                dd.st = jb->st;
                dd.variant = GXV3D_UNLIT;
                dd.layout = s_v3d_layout;
                Gxv3dItem it;
                it.mesh = rm; it.byte_off = voff; it.first_vertex = 0;
                it.idx_mesh = im; it.idx_byte_off = ioff;
                it.count = i_cur; it.prim = GXV3D_TRIS; it.d = &dd;
                gxv3d_draw_list(&it, 1u);
            }
            i = end - 1u;
            continue;
        }
#if TOA_GPU_SKIN4
        if (jb->gpu_skin) {
            if (!jb->o_nv || !jb->oi_ni) { s_3d_empty++; continue; }
            uint32_t end = i + 1u, tot_v = jb->o_nv, tot_i = jb->oi_ni;
            while (end < nj) {
                Exec3dJob *jn = &B->jobs[end];
                if (!jn->gpu_skin) break;
                if (!jn->o_nv || !jn->oi_ni) { end++; continue; }
                if (jn->vp0 == jb->vp0 && jn->vp1 == jb->vp1 && jn->vp2 == jb->vp2 &&
                    jn->b_off == jb->b_off && jn->b_cnt == jb->b_cnt &&
                    jn->has_nrm == jb->has_nrm && jn->skin_lamb == jb->skin_lamb &&
                    jn->lx == jb->lx && jn->ly == jb->ly && jn->lz == jb->lz &&
                    memcmp(&jn->st, &jb->st, sizeof(GxvState)) == 0 &&
                    memcmp(jn->m, jb->m, 64) == 0 &&
                    tot_v + jn->o_nv <= 65535u && tot_i + jn->oi_ni <= 65535u) {
                    tot_v += jn->o_nv;
                    tot_i += jn->oi_ni;
                    end++;
                } else {
                    break;
                }
            }
            if (!s_v3d_cam_valid || jb->vp0 != s_v3d_last_vp0 || jb->vp1 != s_v3d_last_vp1 ||
                jb->vp2 != s_v3d_last_vp2 || memcmp(jb->m, s_v3d_last_m, 64) != 0) {
                float sxs = (2.0f * jb->vp0) / 512.0f;
                float sys = (-2.0f * jb->vp1) / 448.0f;
                float w_near = (jb->vp2 > 65535.0f) ? (jb->vp2 * (1.0f / 65535.0f)) : 1.0f;
                float proj[16];
                for (int r = 0; r < 4; r++) {
                    float m3 = jb->m[r][3];
                    proj[4 * r + 0] = sxs * jb->m[r][0] - m3;
                    proj[4 * r + 1] = sys * jb->m[r][1] + m3;
                    proj[4 * r + 2] = -m3 + (r == 3 ? (2.0f * w_near) : 0.0f);
                    proj[4 * r + 3] = m3;
                }
                gxv3d_set_camera(proj, 0.0f, 0.0f);
                memcpy(s_v3d_last_m, jb->m, 64);
                s_v3d_last_vp0 = jb->vp0;
                s_v3d_last_vp1 = jb->vp1;
                s_v3d_last_vp2 = jb->vp2;
                s_v3d_cam_valid = 1;
            }
            if (jb->b_off != last_bs_off || jb->b_cnt != last_bs_cnt || last_bs_h <= 0) {
                uint32_t nb = jb->b_cnt >> 2;
                if (nb == 0u) nb = 1u;
                if (nb > GXV3D_MAX_PALETTE) nb = GXV3D_MAX_PALETTE;
                float b12[GXV3D_MAX_PALETTE][12];
                const float (*sb)[4] = &B->bones[jb->b_off];
                for (uint32_t b = 0; b < nb; b++) {
                    const float *bm = sb[b * 4u];
                    b12[b][0] = bm[0];  b12[b][1] = bm[1];  b12[b][2]  = bm[2];
                    b12[b][3] = bm[4];  b12[b][4] = bm[5];  b12[b][5]  = bm[6];
                    b12[b][6] = bm[8];  b12[b][7] = bm[9];  b12[b][8]  = bm[10];
                    b12[b][9] = bm[12]; b12[b][10]= bm[13]; b12[b][11] = bm[14];
                }
                last_bs_h = gxv3d_bones(b12, nb);
                last_bs_off = jb->b_off;
                last_bs_cnt = jb->b_cnt;
            }
            int rm = 0, im = 0; unsigned voff = 0, ioff = 0;
            ToaV3dSkin4 *v_dst = (last_bs_h > 0) ? (ToaV3dSkin4 *)gxv3d_frame_alloc(tot_v * (unsigned)sizeof(ToaV3dSkin4), &rm, &voff) : NULL;
            uint16_t *i_dst = v_dst ? (uint16_t *)gxv3d_frame_alloc(tot_i * 2u, &im, &ioff) : NULL;
            if (v_dst && i_dst) {
                uint32_t v_cur = 0, i_cur = 0;
                for (uint32_t k = i; k < end; k++) {
                    Exec3dJob *jk = &B->jobs[k];
                    if (!jk->o_nv || !jk->oi_ni) { s_3d_empty++; continue; }
                    s_draws_3d++;
                    s_draws_v3d++;
                    memcpy(v_dst + v_cur, (const ToaV3dSkin4 *)(B->out + jk->o_off), jk->o_nv * sizeof(ToaV3dSkin4));
#if TOA_GPU_STATIC_TURBO
                    const uint16_t *src_i = jk->use_strip_lut ? s_strip_lut : (B->oidx + jk->oi_off);
#else
                    const uint16_t *src_i = B->oidx + jk->oi_off;
#endif
                    uint16_t *dst_i = i_dst + i_cur;
                    uint32_t ni = jk->oi_ni;
                    if (v_cur == 0u) {
                        memcpy(dst_i, src_i, ni * 2u);
                    } else {
                        uint16_t vb = (uint16_t)v_cur;
                        uint32_t j = 0;
#ifdef __ARM_NEON
                        uint16x8_t vbase = vdupq_n_u16(vb);
                        for (; j + 8u <= ni; j += 8u)
                            vst1q_u16(dst_i + j, vaddq_u16(vld1q_u16(src_i + j), vbase));
#endif
                        for (; j < ni; j++) dst_i[j] = (uint16_t)(src_i[j] + vb);
                    }
                    v_cur += jk->o_nv;
                    i_cur += ni;
                }
                static const float k_id12[12] = { 1,0,0, 0,1,0, 0,0,1, 0,0,0 };
                Gxv3dLights L;
                memset(&L, 0, sizeof(L));
                if (jb->has_nrm) {
                    L.amb[0] = 0.62f; L.amb[1] = 0.60f; L.amb[2] = 0.67f;
                    L.n = 1;
                    L.dir[0][0] = jb->lx; L.dir[0][1] = jb->ly; L.dir[0][2] = jb->lz;
                    L.col[0][0] = 0.95f;  L.col[0][1] = 0.95f;  L.col[0][2] = 0.82f;
                } else {
                    L.amb[0] = 1.0f; L.amb[1] = 1.0f; L.amb[2] = 1.0f;
                    L.n = 0;
                }
                Gxv3dDraw dd;
                memset(&dd, 0, sizeof(dd));
                memcpy(dd.world, k_id12, sizeof(k_id12));
                dd.uscale = 1.0f;
                dd.light = 2;
                dd.lamb = jb->skin_lamb;
                dd.lemis = 0x0000FFFFu;
                dd.lemit = 0u;
                dd.lights = &L;
                dd.st = jb->st;
                dd.variant = GXV3D_SKIN4;
                dd.layout = s_v3d_skin4_layout;
                dd.bone_set = last_bs_h;
                Gxv3dItem it;
                it.mesh = rm; it.byte_off = voff; it.first_vertex = 0;
                it.idx_mesh = im; it.idx_byte_off = ioff;
                it.count = i_cur; it.prim = GXV3D_TRIS; it.d = &dd;
                gxv3d_draw_list(&it, 1u);
            }
            i = end - 1u;
            continue;
        }
#endif
        if (!jb->o_nv || !jb->oi_ni) {
            s_3d_empty++;
            continue;
        }
        s_draws_3d++;
        int gprim = (jb->prim_type == 1u || jb->prim_type == 2u) ? GXV_LINES : GXV_TRIANGLES;
        if (__builtin_expect(s_shot_wire_pend, 0) && gprim == GXV_TRIANGLES) {
            static int s_sg_f = -1, s_sg_n = 0;
            if (s_sg_f != g_frame_no) { s_sg_f = g_frame_no; s_sg_n = 0; }
            if (s_sg_n < 48) {
                const GxvVert *vv = B->out + jb->o_off;
                const uint16_t *ii = B->oidx + jb->oi_off;
                int job_hits = 0;
                for (uint32_t t = 0; t + 2u < jb->oi_ni && s_sg_n < 48; t += 3u) {
                    uint16_t i0 = ii[t], i1 = ii[t + 1u], i2 = ii[t + 2u];
                    if (i0 >= jb->o_nv || i1 >= jb->o_nv || i2 >= jb->o_nv) {
                        s_sg_n++;
                        LOG("SHOT_OOB f=%d mpg=0x%x o_nv=%u i=(%u,%u,%u)\n", g_frame_no, jb->mpg_end, jb->o_nv, i0, i1, i2);
                        break;
                    }
                    float dx01 = vv[i1].x - vv[i0].x, dy01 = vv[i1].y - vv[i0].y;
                    float dx12 = vv[i2].x - vv[i1].x, dy12 = vv[i2].y - vv[i1].y;
                    float dx20 = vv[i0].x - vv[i2].x, dy20 = vv[i0].y - vv[i2].y;
                    float d01 = dx01*dx01 + dy01*dy01, d12 = dx12*dx12 + dy12*dy12, d20 = dx20*dx20 + dy20*dy20;
                    float md = d01 > d12 ? d01 : d12; if (d20 > md) md = d20;
                    if (md > 14400.0f) {
                        float a2 = dx01*(vv[i2].y - vv[i0].y) - dy01*(vv[i2].x - vv[i0].x);
                        s_sg_n++;
                        LOG("SHOT_GIANT f=%d mpg=0x%x sk=%u nrm=%u pt=%u bl=%d zw=%d n=%u i=(%u,%u,%u) maxe=%.0f a2=%.1f p=(%.1f,%.1f %.1f,%.1f %.1f,%.1f) w=(%.1f,%.1f,%.1f) c=(%08x,%08x,%08x)\n",
                            g_frame_no, jb->mpg_end, jb->is_skin, jb->has_nrm, jb->prim_type, jb->st.blend, jb->st.zwrite, jb->n,
                            i0, i1, i2, sqrtf(md), a2,
                            vv[i0].x, vv[i0].y, vv[i1].x, vv[i1].y, vv[i2].x, vv[i2].y,
                            vv[i0].w, vv[i1].w, vv[i2].w,
                            vv[i0].rgba, vv[i1].rgba, vv[i2].rgba);
                        if (++job_hits >= 2) break;
                    }
                }
            }
        }
        if (gprim == GXV_TRIANGLES && !__builtin_expect(s_shot_wire_pend, 0)) {
            uint32_t end = i + 1u;
            uint32_t tot_ni = jb->oi_ni;
            uint32_t span_nv = jb->o_nv;
            while (end < B->nj) {
                const Exec3dJob *jn = &B->jobs[end];
                if (jn->gpu_static || jn->gpu_skin || !jn->o_nv || !jn->oi_ni) break;
                if (jn->prim_type == 1u || jn->prim_type == 2u) break;
                if (memcmp(&jn->st, &jb->st, sizeof(GxvState)) != 0) break;
                if (jn->o_off < jb->o_off) break;
                uint32_t next_span = (jn->o_off + jn->o_nv) - jb->o_off;
                if (next_span > 65535u || tot_ni + jn->oi_ni > 32768u) break;
                span_nv = next_span;
                tot_ni += jn->oi_ni;
                end++;
            }
            if (end > i + 1u) {
                static uint16_t s_skin_idx[32768];
                uint32_t cur_ni = 0u;
                for (uint32_t k = i; k < end; k++) {
                    const Exec3dJob *jk = &B->jobs[k];
                    uint16_t vbase = (uint16_t)(jk->o_off - jb->o_off);
                    const uint16_t *src_i = B->oidx + jk->oi_off;
                    uint16_t *dst_i = s_skin_idx + cur_ni;
                    uint32_t ni = jk->oi_ni;
                    if (vbase == 0u) {
                        memcpy(dst_i, src_i, ni * sizeof(uint16_t));
                    } else {
                        uint32_t j = 0u;
#ifdef __ARM_NEON
                        uint16x8_t vbo = vdupq_n_u16(vbase);
                        for (; j + 8u <= ni; j += 8u)
                            vst1q_u16(dst_i + j, vaddq_u16(vld1q_u16(src_i + j), vbo));
#endif
                        for (; j < ni; j++) dst_i[j] = (uint16_t)(src_i[j] + vbase);
                    }
                    cur_ni += ni;
                }
                gxv_draw_indexed(GXV_TRIANGLES, B->out + jb->o_off, span_nv, s_skin_idx, cur_ni, &jb->st);
                i = end - 1u;
                continue;
            }
        }
        gxv_draw_indexed(gprim, B->out + jb->o_off, jb->o_nv, B->oidx + jb->oi_off, jb->oi_ni, &jb->st);
    }
    if (o_ni > 0u) {
        s_draws_3d++;
        gxv_draw_indexed(GXV_TRIANGLES, B->oout, B->ootop, s_o_idx, o_ni, &ost_batched);
    }
    B->nj = B->vtop = B->otop = B->oitop = B->ootop = B->ooitop = B->btop = 0;
    B->last_bone_gen = 0;
    PROF_ADD(s_us_emit, te0);
    P1_ADD(s_p1_emit, _p1e);
}

static void j3d_finish_c2(void) {
    while (s_j_emit < s_j_prod) {
        uint32_t idx = s_j_emit & (J3D_NBUF - 1u);
#if TOA_C1_C2_WORK_ASSIST
        uint32_t end = s_c2_q_end[idx];
        if (s_c2_q_next[idx] < end) {
            P1_T0(_p1st);
            for (;;) {
                uint32_t i = __sync_fetch_and_add(&s_c2_q_next[idx], 1u);
                if (i >= end) break;
                exec_3d_run_job(&s_jbuf[idx], &s_jbuf[idx].jobs[i]);
            }
            P1_ADD(s_p1_steal, _p1st);
        }
#endif
        P1_T0(_p1w);
        sceKernelWaitSema(s_c2_done, 1, NULL);
        P1_ADD(s_p1_c2w, _p1w);
        __sync_synchronize();
        j3d_emit_buf(&s_jbuf[idx]);
        s_j_emit++;
    }
}

/* Async handoff with 8-slot ring + Core 1 work-stealing:
   Keep Core 2 saturated with a 2-batch cushion; if Core 2 already has >= 2 pending batches,
   Core 1 executes B itself and pushes a 0-job FIFO marker so draw order stays 100% exact! */
static void j3d_submit_async(void) {
    J3dBuf *B = &s_jbuf[s_jcur];
    if (!B->nj) return;
    if (s_c2_thr >= 0) {
        /* Drain any batches Core 2 has already finished before deciding whether to steal */
        while (s_j_emit < s_c2_cons) {
            P1_T0(_p1cs); sceKernelWaitSema(s_c2_done, 1, NULL); P1_ADD(s_p1_c2s, _p1cs);
            __sync_synchronize();
            j3d_emit_buf(&s_jbuf[s_j_emit & (J3D_NBUF - 1u)]);
            s_j_emit++;
        }
        uint32_t idx = s_j_prod & (J3D_NBUF - 1u);
        if ((s_j_prod - s_c2_cons) >= 2u) {
            P1_T0(_p1st);
            for (uint32_t i = 0; i < B->nj; i++) exec_3d_run_job(B, &B->jobs[i]);
            P1_ADD(s_p1_steal, _p1st);
            if (_p1st) s_p1_steal_n++;
            s_c2_q_start[idx] = 0;
            s_c2_q_end[idx] = 0;
#if TOA_C1_C2_WORK_ASSIST
            s_c2_q_next[idx] = 0;
#endif
        } else {
            s_c2_q_start[idx] = 0;
            s_c2_q_end[idx] = B->nj;
#if TOA_C1_C2_WORK_ASSIST
            s_c2_q_next[idx] = 0;
#endif
        }
        __sync_synchronize();
        s_j_prod++;
        sceKernelSignalSema(s_c2_go, 1);
        /* Drain any batches Core 2 finished while we worked */
        while (s_j_emit < s_c2_cons) {
            P1_T0(_p1cs); sceKernelWaitSema(s_c2_done, 1, NULL); P1_ADD(s_p1_c2s, _p1cs);
            __sync_synchronize();
            j3d_emit_buf(&s_jbuf[s_j_emit & (J3D_NBUF - 1u)]);
            s_j_emit++;
        }
        /* Only wait if ring is completely full */
        if (s_j_prod - s_j_emit >= J3D_NBUF) {
            P1_T0(_p1cs); sceKernelWaitSema(s_c2_done, 1, NULL); P1_ADD(s_p1_c2s, _p1cs);
            __sync_synchronize();
            j3d_emit_buf(&s_jbuf[s_j_emit & (J3D_NBUF - 1u)]);
            s_j_emit++;
        }
        s_jcur = (int)(s_j_prod & (J3D_NBUF - 1u));
        J3dBuf *N = &s_jbuf[s_jcur];
        N->nj = N->vtop = N->otop = N->oitop = N->ootop = N->ooitop = N->btop = 0;
        N->last_bone_gen = 0;
    } else {
        for (uint32_t i = 0; i < B->nj; i++) exec_3d_run_job(B, &B->jobs[i]);
        j3d_emit_buf(B);
    }
}

/* Sync barrier before 2D draws or frame present: drain Core 2, then finish current batch */
static void j3d_flush(void) {
    j3d_finish_c2();
    J3dBuf *B = &s_jbuf[s_jcur];
    uint32_t nj = B->nj;
    if (!nj) return;
    if (nj >= 2u && s_c2_thr >= 0) {
        uint32_t idx = s_j_prod & (J3D_NBUF - 1u);
#if TOA_C1_C2_WORK_ASSIST
        s_c2_q_start[idx] = 0;
        s_c2_q_end[idx] = nj;
        s_c2_q_next[idx] = 0;
        __sync_synchronize();
        s_j_prod++;
        sceKernelSignalSema(s_c2_go, 1);
        for (;;) {
            uint32_t i = __sync_fetch_and_add(&s_c2_q_next[idx], 1u);
            if (i >= nj) break;
            exec_3d_run_job(B, &B->jobs[i]);
        }
#else
        uint32_t mid = nj >> 1;
        s_c2_q_start[idx] = mid;
        s_c2_q_end[idx] = nj;
        __sync_synchronize();
        s_j_prod++;
        sceKernelSignalSema(s_c2_go, 1);
        for (uint32_t i = 0; i < mid; i++) exec_3d_run_job(B, &B->jobs[i]);
#endif
        sceKernelWaitSema(s_c2_done, 1, NULL);
        __sync_synchronize();
        s_j_emit++;
        s_jcur = (int)(s_j_prod & (J3D_NBUF - 1u));
    } else {
        for (uint32_t i = 0; i < nj; i++) exec_3d_run_job(B, &B->jobs[i]);
    }
    j3d_emit_buf(B);
}
#endif

static void exec_3d(void) {
#ifndef HLE_HOST
    if (__builtin_expect(g_vita_turbo, 0) && (g_frame_no & 3u) != 0u) return;
    if (s_gxv_ready) {
        if (g_fbp == 0 || g_fbp == 0xe00u) g_draw_fbp = g_fbp;
        uint32_t prim = (g_vu_mem[0x3fa][1] >> 15) & 0x7FFu;
        uint32_t ptype3 = prim & 7u;
        if (g_last_n < ((ptype3 == 1u || ptype3 == 2u) ? 2u : 3u)) return;
        if (g_fbp != 0 && g_fbp != 0xe00u) { s_skip_fbp++; return; }
        uint32_t n = g_last_n;
        if (n > 256u) n = 256u;
        int textured = (prim >> 4) & 1, blend = (prim >> 6) & 1;
        int use_voronoi_3d = 0;
        if (textured && (g_tbp0 == 0 || g_tbp0 == 0xe00u || g_tbp0 == g_fbp || is_offscreen_tbp(g_tbp0) || (g_tpsm == 0x00u && !is_host_ct32_page(g_tbp0)))) {
            if (__builtin_expect(s_shot_wire_pend, 0) && s_shot_dbg_cnt < 48) {
                s_shot_dbg_cnt++;
                LOG("SHOT_3D_SKIP_OFFTEX f=%d mpg=0x%x tbp=0x%x fbp=0x%x zbp=0x%x bl=%d a1=0x%llx n=%u\n",
                    g_frame_no, g_mpg_end, g_tbp0, g_fbp, g_zbp, blend, (unsigned long long)g_alpha1, n);
            }
            s_skip_offtex++; return;
        }
#if TOA_WAVE20_ZERO_ALPHA_CULL
        if (blend && ((g_alpha1 >> 4) & 3u) == 0u &&
            (IS_SKIN_MPG(g_mpg_end) || g_mpg_end == 0x557u || g_mpg_end == 0x56cu)) {
            const float *_fb0 = (const float *)g_vu_mem[0x3fb];
            if (_fb0[3] <= 0.001f && (_fb0[0] + _fb0[1] + _fb0[2]) > 0.01f) {
                s_3d_culled++; return;
            }
        }
#endif
        if (g_has_skin && !IS_SKIN_MPG(g_mpg_end)) {
            static int s_sk_other_log = 0;
            if (s_sk_other_log < 10) {
                s_sk_other_log++;
                LOG("SKIN_OTHER_MPG f=%d mpg=0x%x n=%u bbase=0x%x bcnt=%u tbp=0x%x\n",
                    g_frame_no, g_mpg_end, n, g_bone_base, g_bone_cnt, g_tbp0);
            }
        }
        int is_skin = (g_has_skin && IS_SKIN_MPG(g_mpg_end));
        int use_col = (g_has_col && !IS_SKIN_MPG(g_mpg_end) && !(textured && g_tfx == 1u));
        int has_nrm = g_has_nrm;
        /* Wireframe stability test: guard attribute length mismatches & log non-strip 3D primitives */
        if ((is_skin && g_skin_n < n) || (use_col && g_col_n < n) || (has_nrm && g_nrm_n < n) || (textured && g_has_uv && g_uv_n < n)) {
            static int s_attr_mis_log = 0;
            if (s_attr_mis_log < 24) {
                s_attr_mis_log++;
                LOG("ATTR_MISMATCH f=%d mpg=0x%x pt=%u n=%u sk=%d/%u col=%d/%u nrm=%d/%u uv=%d/%u\n",
                    g_frame_no, g_mpg_end, ptype3, n, is_skin, g_skin_n, use_col, g_col_n, has_nrm, g_nrm_n, g_has_uv, g_uv_n);
            }
            if (is_skin && g_skin_n < n) n = g_skin_n;
            if (use_col && g_col_n < n) use_col = 0;
            if (has_nrm && g_nrm_n < n) has_nrm = 0;
            if (textured && g_has_uv && g_uv_n < n) n = g_uv_n;
            if (n < ((ptype3 == 1u || ptype3 == 2u) ? 2u : 3u)) return;
        }
        if (ptype3 != 3u && ptype3 != 4u) {
            static int s_pt_other_log = 0;
            if (s_pt_other_log < 24) {
                s_pt_other_log++;
                LOG("PRIM3D_OTHER f=%d mpg=0x%x pt=%u n=%u sk=%d tex=%d bl=%d\n",
                    g_frame_no, g_mpg_end, ptype3, n, is_skin, textured, blend);
            }
        }
        P1_T0(_p1c);
        /* Pass5: conservative frustum pre-cull (direct for n<=5, AABB for n>=6) */
        if (!is_skin) {
            const float (*m)[4] = (const float (*)[4])g_vu_mem[0x3f0];
            const float *vp = (const float *)g_vu_mem[0x3f7];
            float vp0 = (vp[0] < 1.0f) ? 512.0f : vp[0];
            float vp1 = (vp[1] < 1.0f) ? 448.0f : vp[1];
            float w_near = (vp[2] > 65535.0f) ? (vp[2] * (1.0f / 65535.0f)) : 1.0f;
            const float cull_xpad = 24.0f;
            const float cull_xmax = 536.0f;
#if TOA_WAVE21_CULL_YPAD
            const float cull_ypad = 24.0f;
            const float cull_ymax = 472.0f;
#else
            const float cull_ypad = 0.0f;
            const float cull_ymax = 448.0f;
#endif
            const float (*fpos)[3] = g_pos_ptr;
            uint8_t all_out = 0x1Fu;
            if (n <= 5u) {
                for (uint32_t k = 0; k < n; k++) {
                    float px = fpos[k][0], py = fpos[k][1], pz = fpos[k][2];
                    float cx = px*m[0][0] + py*m[1][0] + pz*m[2][0] + m[3][0];
                    float cy = px*m[0][1] + py*m[1][1] + pz*m[2][1] + m[3][1];
                    float cw = px*m[0][3] + py*m[1][3] + pz*m[2][3] + m[3][3];
                    uint8_t co;
                    if (cw <= w_near) co = 0x01u;
                    else co = (uint8_t)(((cx * vp0 < -cull_xpad * cw) << 1) | ((cx * vp0 > cull_xmax * cw) << 2) |
                                        ((cy * vp1 < -cull_ypad * cw) << 3) | ((cy * vp1 > cull_ymax * cw) << 4));
                    all_out &= co;
                    if (!all_out) goto aabb_visible;
                }
            } else {
                float minx = 0.0f, maxx = 0.0f, miny = 0.0f, maxy = 0.0f, minz = 0.0f, maxz = 0.0f;
                int aabb_hit = 0;
#if TOA_WAVE23_AABB_CACHE && TOA_WAVE22_AUTO_VOL_ZC
                typedef struct { uint32_t off, n, sig; float minx, maxx, miny, maxy, minz, maxz; } AabbEnt;
                static AabbEnt s_aabb_cache[1024];
                uint32_t a_off = 0xFFFFFFFFu, a_sig = 0u, a_slot = 0u;
                const uint8_t *fp_b = (const uint8_t *)fpos;
                uint32_t fp_nb = n * 12u;
                if (fp_b >= hle_ram && fp_b + fp_nb <= hle_ram + 0x02000000u) {
                    uint32_t off0 = (uint32_t)(fp_b - hle_ram);
                    if (zc_pages_clean(off0, fp_nb)) {
                        a_off = off0;
                        a_sig = zc_sig3(fp_b, fp_nb);
                        a_slot = ((off0 >> 4) ^ (n * 2654435761u)) & 1023u;
                        if (s_aabb_cache[a_slot].off == a_off && s_aabb_cache[a_slot].n == n && s_aabb_cache[a_slot].sig == a_sig) {
                            minx = s_aabb_cache[a_slot].minx; maxx = s_aabb_cache[a_slot].maxx;
                            miny = s_aabb_cache[a_slot].miny; maxy = s_aabb_cache[a_slot].maxy;
                            minz = s_aabb_cache[a_slot].minz; maxz = s_aabb_cache[a_slot].maxz;
                            aabb_hit = 1;
                        }
                    }
                }
#endif
                if (!aabb_hit) {
                    /* Pass 26: 3-vertex fast-accept (0, n>>1, n-1) without stack memcpy */
                    {
                        uint32_t pr[3] = { 0u, n >> 1, n - 1u };
                        uint8_t co_acc = 0x1Fu;
                        for (int pi = 0; pi < 3; pi++) {
                            uint32_t pk = pr[pi];
                            float px = fpos[pk][0], py = fpos[pk][1], pz = fpos[pk][2];
                            float cx = px*m[0][0] + py*m[1][0] + pz*m[2][0] + m[3][0];
                            float cy = px*m[0][1] + py*m[1][1] + pz*m[2][1] + m[3][1];
                            float cw = px*m[0][3] + py*m[1][3] + pz*m[2][3] + m[3][3];
                            uint8_t co = (cw <= w_near) ? 0x01u
                                : (uint8_t)(((cx * vp0 < -cull_xpad * cw) << 1) | ((cx * vp0 > cull_xmax * cw) << 2) |
                                            ((cy * vp1 < -cull_ypad * cw) << 3) | ((cy * vp1 > cull_ymax * cw) << 4));
                            co_acc &= co;
                            if (!co_acc) goto aabb_visible;
                        }
                    }
                    minx = maxx = fpos[0][0];
                    miny = maxy = fpos[0][1];
                    minz = maxz = fpos[0][2];
#ifdef __ARM_NEON
                    uint32_t k = 0;
                    if (n >= 4u) {
                        float32x4x3_t v0 = vld3q_f32(&fpos[0][0]);
                        float32x4_t vmnx = v0.val[0], vmxx = v0.val[0];
                        float32x4_t vmny = v0.val[1], vmxy = v0.val[1];
                        float32x4_t vmnz = v0.val[2], vmxz = v0.val[2];
                        for (k = 4u; k + 4u <= n; k += 4u) {
                            float32x4x3_t v = vld3q_f32(&fpos[k][0]);
                            vmnx = vminq_f32(vmnx, v.val[0]); vmxx = vmaxq_f32(vmxx, v.val[0]);
                            vmny = vminq_f32(vmny, v.val[1]); vmxy = vmaxq_f32(vmxy, v.val[1]);
                            vmnz = vminq_f32(vmnz, v.val[2]); vmxz = vmaxq_f32(vmxz, v.val[2]);
                        }
                        float32x2_t pmnx = vpmin_f32(vget_low_f32(vmnx), vget_high_f32(vmnx)); pmnx = vpmin_f32(pmnx, pmnx);
                        float32x2_t pmxx = vpmax_f32(vget_low_f32(vmxx), vget_high_f32(vmxx)); pmxx = vpmax_f32(pmxx, pmxx);
                        float32x2_t pmny = vpmin_f32(vget_low_f32(vmny), vget_high_f32(vmny)); pmny = vpmin_f32(pmny, pmny);
                        float32x2_t pmxy = vpmax_f32(vget_low_f32(vmxy), vget_high_f32(vmxy)); pmxy = vpmax_f32(pmxy, pmxy);
                        float32x2_t pmnz = vpmin_f32(vget_low_f32(vmnz), vget_high_f32(vmnz)); pmnz = vpmin_f32(pmnz, pmnz);
                        float32x2_t pmxz = vpmax_f32(vget_low_f32(vmxz), vget_high_f32(vmxz)); pmxz = vpmax_f32(pmxz, pmxz);
                        minx = vget_lane_f32(pmnx, 0); maxx = vget_lane_f32(pmxx, 0);
                        miny = vget_lane_f32(pmny, 0); maxy = vget_lane_f32(pmxy, 0);
                        minz = vget_lane_f32(pmnz, 0); maxz = vget_lane_f32(pmxz, 0);
                    } else { k = 1u; }
                    for (; k < n; k++) {
                        float px = fpos[k][0], py = fpos[k][1], pz = fpos[k][2];
                        if (px < minx) minx = px; if (px > maxx) maxx = px;
                        if (py < miny) miny = py; if (py > maxy) maxy = py;
                        if (pz < minz) minz = pz; if (pz > maxz) maxz = pz;
                    }
#else
                    for (uint32_t k = 1; k < n; k++) {
                        float px = fpos[k][0], py = fpos[k][1], pz = fpos[k][2];
                        if (px < minx) minx = px; else if (px > maxx) maxx = px;
                        if (py < miny) miny = py; else if (py > maxy) maxy = py;
                        if (pz < minz) minz = pz; else if (pz > maxz) maxz = pz;
                    }
#endif
#if TOA_WAVE23_AABB_CACHE && TOA_WAVE22_AUTO_VOL_ZC
                    if (a_off != 0xFFFFFFFFu) {
                        s_aabb_cache[a_slot].off = a_off; s_aabb_cache[a_slot].n = n; s_aabb_cache[a_slot].sig = a_sig;
                        s_aabb_cache[a_slot].minx = minx; s_aabb_cache[a_slot].maxx = maxx;
                        s_aabb_cache[a_slot].miny = miny; s_aabb_cache[a_slot].maxy = maxy;
                        s_aabb_cache[a_slot].minz = minz; s_aabb_cache[a_slot].maxz = maxz;
                    }
#endif
                }
                /* Pass 27: exact 5-plane p-vertex AABB test (zero nested loops) */
                {
                    float m03 = m[0][3], m13 = m[1][3], m23 = m[2][3], m33 = m[3][3];
                    float max_w = (m03 > 0.0f ? maxx : minx) * m03 + (m13 > 0.0f ? maxy : miny) * m13 + (m23 > 0.0f ? maxz : minz) * m23 + m33;
                    if (max_w <= w_near) { all_out = 0x01u; }
                    else {
                        float min_w = (m03 < 0.0f ? maxx : minx) * m03 + (m13 < 0.0f ? maxy : miny) * m13 + (m23 < 0.0f ? maxz : minz) * m23 + m33;
                        if (min_w <= w_near) { goto aabb_visible; }
                        all_out = 0u;
                        float m00 = m[0][0], m10 = m[1][0], m20 = m[2][0], m30 = m[3][0];
                        float lx0 = m00 * vp0 + cull_xpad * m03, lx1 = m10 * vp0 + cull_xpad * m13, lx2 = m20 * vp0 + cull_xpad * m23, lx3 = m30 * vp0 + cull_xpad * m33;
                        float max_x = (lx0 > 0.0f ? maxx : minx) * lx0 + (lx1 > 0.0f ? maxy : miny) * lx1 + (lx2 > 0.0f ? maxz : minz) * lx2 + lx3;
                        if (max_x < 0.0f) { all_out = 0x02u; }
                        else {
                            float rx0 = m00 * vp0 - cull_xmax * m03, rx1 = m10 * vp0 - cull_xmax * m13, rx2 = m20 * vp0 - cull_xmax * m23, rx3 = m30 * vp0 - cull_xmax * m33;
                            float min_r = (rx0 < 0.0f ? maxx : minx) * rx0 + (rx1 < 0.0f ? maxy : miny) * rx1 + (rx2 < 0.0f ? maxz : minz) * rx2 + rx3;
                            if (min_r > 0.0f) { all_out = 0x04u; }
                            else {
                                float m01 = m[0][1], m11 = m[1][1], m21 = m[2][1], m31 = m[3][1];
                                float ty0 = m01 * vp1 + cull_ypad * m03, ty1 = m11 * vp1 + cull_ypad * m13, ty2 = m21 * vp1 + cull_ypad * m23, ty3 = m31 * vp1 + cull_ypad * m33;
                                float max_y = (ty0 > 0.0f ? maxx : minx) * ty0 + (ty1 > 0.0f ? maxy : miny) * ty1 + (ty2 > 0.0f ? maxz : minz) * ty2 + ty3;
                                if (max_y < 0.0f) { all_out = 0x08u; }
                                else {
                                    float by0 = m01 * vp1 - cull_ymax * m03, by1 = m11 * vp1 - cull_ymax * m13, by2 = m21 * vp1 - cull_ymax * m23, by3 = m31 * vp1 - cull_ymax * m33;
                                    float min_b = (by0 < 0.0f ? maxx : minx) * by0 + (by1 < 0.0f ? maxy : miny) * by1 + (by2 < 0.0f ? maxz : minz) * by2 + by3;
                                    if (min_b > 0.0f) all_out = 0x10u;
                                }
                            }
                        }
                    }
                }
            }
            if (all_out) { s_3d_culled++; P1_ADD(s_p1_cull, _p1c); return; }
        aabb_visible:;
        }
        uint32_t bcnt = 0;
        if (is_skin && g_bone_base < 1024u) {
            /* Pass 19: skinned 2-vertex fast-accept (vertex 0 & midpoint) when g_bone_cnt is known */
            if (g_bone_cnt > 0u) {
                uint32_t full_bc = g_bone_cnt;
                if (g_bone_base + full_bc > 1024u) full_bc = 1024u - g_bone_base;
                if (full_bc <= J3D_BONE_POOL) {
                    const float *mm = (const float *)g_vu_mem[0x3f0];
                    const float *vp = (const float *)g_vu_mem[0x3f7];
                    float vp0 = (vp[0] < 1.0f) ? 512.0f : vp[0];
                    float vp1 = (vp[1] < 1.0f) ? 448.0f : vp[1];
                    float w_near = (vp[2] > 65535.0f) ? (vp[2] * (1.0f / 65535.0f)) : 1.0f;
                    uint32_t probes[3] = { 0u, n >> 1, n - 1u };
                    for (int pi = 0; pi < 3; pi++) {
                        uint32_t vk = probes[pi];
                        const uint32_t *sk0 = g_skin_ptr[vk];
                        if (!sk0[0]) continue;
                        float px = g_pos_ptr[vk][0], py = g_pos_ptr[vk][1], pz = g_pos_ptr[vk][2];
                        float tx = 0.0f, ty = 0.0f, tz = 0.0f, wsum = 0.0f;
                        int ok = 1;
                        if (!(sk0[1] | sk0[2] | sk0[3])) {
                            uint32_t boff = sk0[0] & 0x3FCu;
                            uint32_t rel = (boff >= 4u) ? (boff - 4u) : 0u;
                            if (rel + 4u <= full_bc) {
                                const float *bm = (const float *)g_vu_mem[g_bone_base + rel];
                                tx = px*bm[0] + py*bm[4] + pz*bm[8]  + bm[12];
                                ty = px*bm[1] + py*bm[5] + pz*bm[9]  + bm[13];
                                tz = px*bm[2] + py*bm[6] + pz*bm[10] + bm[14];
                                wsum = 1.0f;
                            } else ok = 0;
                        } else {
                            for (int b = 0; b < 4; b++) {
                                uint32_t sw = sk0[b];
                                if (!sw) continue;
                                uint32_t wf = sw & 0xFFFFFC00u, boff = sw & 0x3FCu;
                                uint32_t rel = (boff >= 4u) ? (boff - 4u) : 0u;
                                float wt; memcpy(&wt, &wf, 4);
                                if (wt > 0.01f && rel + 4u <= full_bc) {
                                    const float *bm = (const float *)g_vu_mem[g_bone_base + rel];
                                    tx += (px*bm[0] + py*bm[4] + pz*bm[8]  + bm[12]) * wt;
                                    ty += (px*bm[1] + py*bm[5] + pz*bm[9]  + bm[13]) * wt;
                                    tz += (px*bm[2] + py*bm[6] + pz*bm[10] + bm[14]) * wt;
                                    wsum += wt;
                                } else if (wt > 0.01f) { ok = 0; break; }
                            }
                        }
                        if (ok && wsum > 0.01f) {
                            float cx = tx*mm[0] + ty*mm[4] + tz*mm[8]  + mm[12];
                            float cy = tx*mm[1] + ty*mm[5] + tz*mm[9]  + mm[13];
                            float cw = tx*mm[3] + ty*mm[7] + tz*mm[11] + mm[15];
                            if (cw > w_near &&
                                cx * vp0 >= -24.0f * cw && cx * vp0 <= 536.0f * cw &&
                                cy * vp1 >= -8.0f * cw && cy * vp1 <= 456.0f * cw) {
                                bcnt = full_bc;
                                goto skin_aabb_visible;
                            }
                        }
                    }
                }
            }
            uint32_t max_rel = 0;
            uint16_t ubones[8];
            int nub = 0, can_cull = 1;
            uint64_t bmask = 0ULL;
            for (uint32_t k = 0; k < n; k++) {
                int v_has_w = 0;
                const uint32_t *sk = g_skin_ptr[k];
                uint32_t s123 = sk[1] | sk[2] | sk[3];
                int nb_v = s123 ? 4 : 1;
                for (int b = 0; b < nb_v; b++) {
                    uint32_t sw = sk[b];
                    if (!sw) continue;
                    uint32_t boff = sw & 0x3FCu;
                    uint32_t rel = (boff >= 4u) ? (boff - 4u) : 0u;
                    if (rel + 4u > max_rel) max_rel = rel + 4u;
                    if (can_cull) {
                        int32_t wf = (int32_t)(sw & 0xFFFFFC00u);
                        if (wf > 0 && g_bone_base + rel + 4u <= 1024u) {
                            v_has_w = 1;
                            uint32_t bi = rel >> 2;
                            if (bi < 64u) bmask |= (1ULL << bi);
                            else can_cull = 0;
                        }
                    }
                }
                if (!v_has_w) can_cull = 0;
            }
            if (can_cull) {
                if (__builtin_popcountll(bmask) > 8) can_cull = 0;
                else {
                    uint64_t bm_it = bmask;
                    while (bm_it) {
                        uint32_t bi = (uint32_t)__builtin_ctzll(bm_it);
                        ubones[nub++] = (uint16_t)(bi << 2);
                        bm_it &= (bm_it - 1ULL);
                    }
                }
            }
            if (g_bone_base + max_rel > 1024u) max_rel = 1024u - g_bone_base;
            bcnt = max_rel;
            if (can_cull && nub > 0) {
                const float (*m)[4] = (const float (*)[4])g_vu_mem[0x3f0];
                const float *vp = (const float *)g_vu_mem[0x3f7];
                float vp0 = (vp[0] < 1.0f) ? 512.0f : vp[0];
                float vp1 = (vp[1] < 1.0f) ? 448.0f : vp[1];
                float w_near = (vp[2] > 65535.0f) ? (vp[2] * (1.0f / 65535.0f)) : 1.0f;
                const float (*fpos)[3] = g_pos_ptr;
                float minx = fpos[0][0], maxx = minx;
                float miny = fpos[0][1], maxy = miny;
                float minz = fpos[0][2], maxz = minz;
#ifdef __ARM_NEON
                uint32_t k = 0;
                if (n >= 4u) {
                    float32x4x3_t v0 = vld3q_f32(&fpos[0][0]);
                    float32x4_t vmnx = v0.val[0], vmxx = v0.val[0];
                    float32x4_t vmny = v0.val[1], vmxy = v0.val[1];
                    float32x4_t vmnz = v0.val[2], vmxz = v0.val[2];
                    for (k = 4u; k + 4u <= n; k += 4u) {
                        float32x4x3_t v = vld3q_f32(&fpos[k][0]);
                        vmnx = vminq_f32(vmnx, v.val[0]); vmxx = vmaxq_f32(vmxx, v.val[0]);
                        vmny = vminq_f32(vmny, v.val[1]); vmxy = vmaxq_f32(vmxy, v.val[1]);
                        vmnz = vminq_f32(vmnz, v.val[2]); vmxz = vmaxq_f32(vmxz, v.val[2]);
                    }
                    float32x2_t pmnx = vpmin_f32(vget_low_f32(vmnx), vget_high_f32(vmnx)); pmnx = vpmin_f32(pmnx, pmnx);
                    float32x2_t pmxx = vpmax_f32(vget_low_f32(vmxx), vget_high_f32(vmxx)); pmxx = vpmax_f32(pmxx, pmxx);
                    float32x2_t pmny = vpmin_f32(vget_low_f32(vmny), vget_high_f32(vmny)); pmny = vpmin_f32(pmny, pmny);
                    float32x2_t pmxy = vpmax_f32(vget_low_f32(vmxy), vget_high_f32(vmxy)); pmxy = vpmax_f32(pmxy, pmxy);
                    float32x2_t pmnz = vpmin_f32(vget_low_f32(vmnz), vget_high_f32(vmnz)); pmnz = vpmin_f32(pmnz, pmnz);
                    float32x2_t pmxz = vpmax_f32(vget_low_f32(vmxz), vget_high_f32(vmxz)); pmxz = vpmax_f32(pmxz, pmxz);
                    minx = vget_lane_f32(pmnx, 0); maxx = vget_lane_f32(pmxx, 0);
                    miny = vget_lane_f32(pmny, 0); maxy = vget_lane_f32(pmxy, 0);
                    minz = vget_lane_f32(pmnz, 0); maxz = vget_lane_f32(pmxz, 0);
                } else { k = 1u; }
                for (; k < n; k++) {
                    float px = fpos[k][0], py = fpos[k][1], pz = fpos[k][2];
                    if (px < minx) minx = px; if (px > maxx) maxx = px;
                    if (py < miny) miny = py; if (py > maxy) maxy = py;
                    if (pz < minz) minz = pz; if (pz > maxz) maxz = pz;
                }
#else
                for (uint32_t k = 1; k < n; k++) {
                    float px = fpos[k][0], py = fpos[k][1], pz = fpos[k][2];
                    if (px < minx) minx = px; else if (px > maxx) maxx = px;
                    if (py < miny) miny = py; else if (py > maxy) maxy = py;
                    if (pz < minz) minz = pz; else if (pz > maxz) maxz = pz;
                }
#endif
                uint8_t all_out = 0x1Fu;
                for (int bi = 0; bi < nub; bi++) {
                    const float *bm = (const float *)g_vu_mem[g_bone_base + ubones[bi]];
                    float t0[4], t1[4], t3[4];
                    for (int r = 0; r < 3; r++) {
                        float b0 = bm[r*4+0], b1 = bm[r*4+1], b2 = bm[r*4+2];
                        t0[r] = b0*m[0][0] + b1*m[1][0] + b2*m[2][0];
                        t1[r] = b0*m[0][1] + b1*m[1][1] + b2*m[2][1];
                        t3[r] = b0*m[0][3] + b1*m[1][3] + b2*m[2][3];
                    }
                    t0[3] = bm[12]*m[0][0] + bm[13]*m[1][0] + bm[14]*m[2][0] + m[3][0];
                    t1[3] = bm[12]*m[0][1] + bm[13]*m[1][1] + bm[14]*m[2][1] + m[3][1];
                    t3[3] = bm[12]*m[0][3] + bm[13]*m[1][3] + bm[14]*m[2][3] + m[3][3];
                    uint8_t bo = 0u;
                    float max_w = (t3[0] > 0.0f ? maxx : minx) * t3[0] + (t3[1] > 0.0f ? maxy : miny) * t3[1] + (t3[2] > 0.0f ? maxz : minz) * t3[2] + t3[3];
                    if (max_w <= w_near) { bo = 0x01u; }
                    else {
                        float min_w = (t3[0] < 0.0f ? maxx : minx) * t3[0] + (t3[1] < 0.0f ? maxy : miny) * t3[1] + (t3[2] < 0.0f ? maxz : minz) * t3[2] + t3[3];
                        if (min_w > w_near) {
                            const float sk_xpad = 24.0f;
                            const float sk_xmax = 536.0f;
                            if (all_out & 0x02u) {
                                float p0 = t0[0]*vp0 + sk_xpad*t3[0], p1 = t0[1]*vp0 + sk_xpad*t3[1], p2 = t0[2]*vp0 + sk_xpad*t3[2], p3 = t0[3]*vp0 + sk_xpad*t3[3];
                                if ((p0 > 0.0f ? maxx : minx)*p0 + (p1 > 0.0f ? maxy : miny)*p1 + (p2 > 0.0f ? maxz : minz)*p2 + p3 < 0.0f) bo |= 0x02u;
                            }
                            if (all_out & 0x04u) {
                                float p0 = t0[0]*vp0 - sk_xmax*t3[0], p1 = t0[1]*vp0 - sk_xmax*t3[1], p2 = t0[2]*vp0 - sk_xmax*t3[2], p3 = t0[3]*vp0 - sk_xmax*t3[3];
                                if ((p0 < 0.0f ? maxx : minx)*p0 + (p1 < 0.0f ? maxy : miny)*p1 + (p2 < 0.0f ? maxz : minz)*p2 + p3 > 0.0f) bo |= 0x04u;
                            }
                            if (all_out & 0x08u) {
                                float p0 = t1[0]*vp1 + 8.0f*t3[0], p1 = t1[1]*vp1 + 8.0f*t3[1], p2 = t1[2]*vp1 + 8.0f*t3[2], p3 = t1[3]*vp1 + 8.0f*t3[3];
                                if ((p0 > 0.0f ? maxx : minx)*p0 + (p1 > 0.0f ? maxy : miny)*p1 + (p2 > 0.0f ? maxz : minz)*p2 + p3 < 0.0f) bo |= 0x08u;
                            }
                            if (all_out & 0x10u) {
                                float p0 = t1[0]*vp1 - 456.0f*t3[0], p1 = t1[1]*vp1 - 456.0f*t3[1], p2 = t1[2]*vp1 - 456.0f*t3[2], p3 = t1[3]*vp1 - 456.0f*t3[3];
                                if ((p0 < 0.0f ? maxx : minx)*p0 + (p1 < 0.0f ? maxy : miny)*p1 + (p2 < 0.0f ? maxz : minz)*p2 + p3 > 0.0f) bo |= 0x10u;
                            }
                        }
                    }
                    all_out &= bo;
                    if (!all_out) goto skin_aabb_visible;
                }
                if (all_out) { s_3d_culled++; P1_ADD(s_p1_cull, _p1c); return; }
            skin_aabb_visible:;
            }
        }
        P1_ADD(s_p1_cull, _p1c);
        GxvState st_pre; memset(&st_pre, 0, sizeof(GxvState));
        s_last_tex_trans = 0;
        int use_tex = (textured && s_dbg_render_mode == 0);
        P1_T0(_p1t);
        if (use_voronoi_3d) {
            st_pre.tex = s_voronoi_tex;
            s_last_uv_su = 1.0f; s_last_uv_sv = 1.0f;
            if (s_voronoi_log < 6) {
                s_voronoi_log++;
                LOG("VORONOI_3D f=%d mpg=0x%x pt=%u tbp=0x%x tpsm=0x%x tw=%u th=%u n=%u a1=0x%llx t1=0x%llx\n",
                    g_frame_no, g_mpg_end, (unsigned)(prim & 7u), g_tbp0, g_tpsm, g_tw, g_th, n,
                    (unsigned long long)g_alpha1, (unsigned long long)g_test1);
            }
        } else {
            st_pre.tex = use_tex ? vita_get_tex() : 0;
        }
        P1_ADD(s_p1_tex, _p1t);
        st_pre.linear = 1;
        st_pre.addr_u = use_voronoi_3d ? GXV_ADDR_CLAMP : (((g_clamp1 & 3u) == 0u || (g_clamp1 & 3u) == 3u) ? GXV_ADDR_WRAP : GXV_ADDR_CLAMP);
        st_pre.addr_v = use_voronoi_3d ? GXV_ADDR_CLAMP : ((((g_clamp1 >> 2) & 3u) == 0u || ((g_clamp1 >> 2) & 3u) == 3u) ? GXV_ADDR_WRAP : GXV_ADDR_CLAMP);
#ifndef TOA_3D_ALPHA1_FIX
#define TOA_3D_ALPHA1_FIX 1
#endif
        st_pre.blend = blend ? 1 : 0;
        st_pre.src = GXV_BLEND_SRCALPHA;
        st_pre.dst = (((g_alpha1 >> 2) & 3u) == 2u && ((g_alpha1 >> 6) & 3u) == 1u) ? GXV_BLEND_ONE : GXV_BLEND_INVSRCALPHA;
#if TOA_3D_ALPHA1_FIX
        uint32_t _a1_fix = 0xFFFFFFFFu;
        if (blend && ((g_alpha1 >> 4) & 3u) == 2u) {
            uint32_t _fa = (uint32_t)((g_alpha1 >> 32) & 0xFFu);
            _a1_fix = (_fa >= 0x80u) ? 255u : (_fa << 1);
            if (_a1_fix == 255u) st_pre.src = GXV_BLEND_ONE;
        }
#endif
        apply_ps2_atest(&st_pre, use_tex, blend, s_last_tex_trans);
        st_pre.zfunc = GXV_Z_GEQUAL;
        st_pre.zwrite = g_zmsk ? 0 : 1;
        if (textured && st_pre.atest != GXV_AT_ALWAYS && st_pre.zwrite && (g_alpha1 & 0xFFu) == 0x44u &&
            !is_skin && !IS_SKIN_MPG(g_mpg_end)
#if TOA_WAVE20_SKY_BLEND
            && g_mpg_end != 0x744u && g_mpg_end != 0x56cu
#endif
#if TOA_WAVE18_CUTOUT_TRANS_ONLY
            && s_last_tex_trans
#endif
           ) {
            st_pre.blend = 0;
            st_pre.aref = 96;
            st_pre.linear = 0;
        }
        st_pre.space = GXV_SPACE_GUEST;
        /* VU1 mpg=0x72f is the single-sided backface-culled static environment microprogram (front = CCW on Y-down screen). */
        st_pre.cull = (g_mpg_end == 0x72fu) ? GXV_CULL_CW : GXV_CULL_NONE;
        st_pre.color_write = 1;
        int gpu_skin = 0;
#if TOA_GPU_SKIN4
        if (s_v3d_skin4_ready && is_skin && !s_shot_wire_pend &&
            (ptype3 == 3u || ptype3 == 4u) && bcnt >= 4u && bcnt <= (GXV3D_MAX_PALETTE * 4u)) {
            gpu_skin = 1;
        }
#endif
        int has_outline = (is_skin && !gpu_skin && has_nrm && !s_last_tex_trans);
        int gpu_static = (s_v3d_ready && !is_skin && !has_outline &&
                          (!has_nrm || !IS_SKIN_MPG(g_mpg_end)) &&
                          (ptype3 == 3u || ptype3 == 4u));
        uint32_t max_nv = (ptype3 == 1u || ptype3 == 2u) ? (n * 2u) : ((n - 2u) * 3u);
        /* bcnt already computed during skinned frustum pre-cull */
        J3dBuf *B = &s_jbuf[s_jcur];
        int reuse_bones = (is_skin && bcnt && B->last_bone_gen == s_bone_gen &&
                           B->last_bone_base == g_bone_base && bcnt <= B->last_bone_cnt);
        if (B->nj >= J3D_MAX_JOBS ||
            B->vtop + n > J3D_MAX_VERTS ||
            B->otop + n > J3D_MAX_VERTS || B->oitop + max_nv > J3D_MAX_OUT ||
            (has_outline && (B->ootop + n > J3D_MAX_VERTS || B->ooitop + max_nv > J3D_MAX_OOUT)) ||
            (bcnt && !reuse_bones && B->btop + bcnt > J3D_BONE_POOL)) {
            j3d_submit_async();
            B = &s_jbuf[s_jcur];
            reuse_bones = 0;
        }
        P1_T0(_p1q);
        s_3d_jobs++; if (is_skin) s_3d_skin++;
        Exec3dJob *jb = &B->jobs[B->nj++];
        jb->v_off = B->vtop; jb->n = n; B->vtop += n;
        jb->o_off = B->otop; jb->o_nv = 0; B->otop += n;
        jb->oi_off = B->oitop; jb->oi_ni = 0; B->oitop += max_nv;
        jb->oo_off = B->ootop; jb->oo_nv = 0; if (has_outline) B->ootop += n;
        jb->ooi_off = B->ooitop; jb->ooi_ni = 0; if (has_outline) B->ooitop += max_nv;
        if (reuse_bones) {
            jb->b_off = B->last_bone_off; jb->b_cnt = bcnt;
        } else {
            jb->b_off = B->btop; jb->b_cnt = bcnt; B->btop += bcnt;
        }
        jb->mpg_end = g_mpg_end;
        jb->am = blend ? 0u : 0xFF000000u;
        jb->is_skin = (uint8_t)is_skin;
        jb->use_col = (uint8_t)use_col;
        jb->has_nrm = (uint8_t)has_nrm;
        jb->has_outline = (uint8_t)has_outline;
        jb->prim_type = (uint8_t)(prim & 7u);
        jb->gpu_static = (uint8_t)gpu_static;
        jb->gpu_skin = (uint8_t)gpu_skin;
        jb->skin_lamb = 0xFFFFFFFFu;
        jb->use_strip_lut = 0;
        memcpy(jb->m, g_vu_mem[0x3f0], 64);
        float vp[4]; memcpy(vp, g_vu_mem[0x3f7], 16);
        jb->vp0 = (vp[0] < 1.0f) ? 512.0f : vp[0];
        jb->vp1 = (vp[1] < 1.0f) ? 448.0f : vp[1];
        jb->vp2 = (vp[2] > 65535.0f) ? vp[2] : 65535.0f;
        jb->lx = 0.70f; jb->ly = 0.65f; jb->lz = -0.30f;
        jb->uv_su = textured ? s_last_uv_su : 1.0f;
        jb->uv_sv = textured ? s_last_uv_sv : 1.0f;
        jb->has_uv_mat = 0;
#if TOA_WAVE21_VU1_UV_MAT
        if (textured && g_mpg_uv_base != 0u) {
            const float *uax = (const float *)g_vu_mem[g_mpg_uv_base];
            const float *vax = (const float *)g_vu_mem[g_mpg_uv_base + 1u];
            const float *uof = (const float *)g_vu_mem[g_mpg_uv_base + 2u];
            float a0 = uax[0], a1 = uax[1], b0 = vax[0], b1 = vax[1], t0 = uof[0], t1 = uof[1];
            if (a0 > -1024.0f && a0 < 1024.0f && a1 > -1024.0f && a1 < 1024.0f &&
                b0 > -1024.0f && b0 < 1024.0f && b1 > -1024.0f && b1 < 1024.0f &&
                t0 > -1024.0f && t0 < 1024.0f && t1 > -1024.0f && t1 < 1024.0f) {
                float mag = fabsf(a0) + fabsf(a1) + fabsf(b0) + fabsf(b1);
                int is_id = (fabsf(a0 - 1.0f) < 1e-5f && fabsf(a1) < 1e-5f &&
                             fabsf(b0) < 1e-5f && fabsf(b1 - 1.0f) < 1e-5f &&
                             fabsf(t0) < 1e-5f && fabsf(t1) < 1e-5f);
                if (mag > 1e-4f && !is_id) {
                    jb->has_uv_mat = 1;
                    jb->uv_m00 = a0 * jb->uv_su; jb->uv_m01 = b0 * jb->uv_su; jb->uv_tx = t0 * jb->uv_su;
                    jb->uv_m10 = a1 * jb->uv_sv; jb->uv_m11 = b1 * jb->uv_sv; jb->uv_ty = t1 * jb->uv_sv;
                }
            }
        }
#endif
        if (has_nrm) {
            memcpy(jb->nm, g_vu_mem[0x3d0], 48);
            float lvec[4]; memcpy(lvec, g_vu_mem[0x3f6], 16);
            float l2 = lvec[0]*lvec[0] + lvec[1]*lvec[1] + lvec[2]*lvec[2];
            if (l2 > 1e-8f) { float il = fast_rsqrtf(l2); jb->lx = lvec[0]*il; jb->ly = lvec[1]*il; jb->lz = lvec[2]*il; }
        }
        jb->st = st_pre;
        /* VU1 mpg=0x557 (PC 0x087/0x17f) modulates translucent/additive effect vertex RGBA by g_vu_mem[0x3fb] (0.5 = 1.0x).
         * On PS2 GS TFX=0 (MODULATE), vertex RGB 0x80 = 1.0x brightness; Vita GXM modulates by 0..255, so
         * neutral-fb (0.50) textured modulated draws (e.g. battle target triangle, Overworld leaves, battle effects)
         * need 2x RGB scaling while keeping terrain (fb < 0.49 baked 0..255 lighting) untouched. */
#ifndef TOA_PS2_MODULATE_2X
#define TOA_PS2_MODULATE_2X 1
#endif
        jb->use_tint = 0;
        if (!is_skin && !IS_SKIN_MPG(g_mpg_end)) {
            const float *fb = (const float *)g_vu_mem[0x3fb];
#ifndef TOA_MODULATE_2X_ALL_FX
#define TOA_MODULATE_2X_ALL_FX 1
#endif
            if (!st_pre.zwrite && st_pre.blend) {
                if ((fb[0] + fb[1] + fb[2]) > 0.01f && fb[3] > 0.01f) {
#if TOA_PS2_MODULATE_2X
                    int _fx2x = (g_mpg_end == 0x557u || (TOA_MODULATE_2X_ALL_FX && (g_mpg_end == 0x56cu || g_mpg_end == 0x744u)));
                    float rgb_mul = (textured && g_tfx == 0u && use_col && _fx2x) ? 1024.0f : 512.0f;
#else
                    float rgb_mul = 512.0f;
#endif
                    int _tr = (int)(fb[0] * rgb_mul + 0.5f);
                    int _tg = (int)(fb[1] * rgb_mul + 0.5f);
                    int _tb = (int)(fb[2] * rgb_mul + 0.5f);
                    int _ta = (int)(fb[3] * 512.0f + 0.5f);
                    if (_tr < 0) _tr = 0; else if (_tr > 4096) _tr = 4096;
                    if (_tg < 0) _tg = 0; else if (_tg > 4096) _tg = 4096;
                    if (_tb < 0) _tb = 0; else if (_tb > 4096) _tb = 4096;
                    if (_ta < 0) _ta = 0; else if (_ta > 4096) _ta = 4096;
                    jb->use_tint = 1;
                    jb->tint_r = (uint16_t)_tr; jb->tint_g = (uint16_t)_tg;
                    jb->tint_b = (uint16_t)_tb; jb->tint_a = (uint16_t)_ta;
                }
            }
#if TOA_PS2_MODULATE_2X
            /* Run regardless of st_pre.blend (line 4853 converts zw=1 a1=0x44 cutout draws to st_pre.blend=0).
             * Neutral fb >= 0.49 strictly separates PS2 0x80=1.0x billboards/markers/leaves from terrain (fb < 0.49). */
            else if (textured && g_tfx == 0u && use_col && g_mpg_end == 0x557u &&
                     fb[0] >= 0.49f && fb[1] >= 0.49f && fb[2] >= 0.49f && fb[3] >= 0.49f) {
                int _tr = (int)(fb[0] * 1024.0f + 0.5f);
                int _tg = (int)(fb[1] * 1024.0f + 0.5f);
                int _tb = (int)(fb[2] * 1024.0f + 0.5f);
                int _ta = (int)(fb[3] * 512.0f + 0.5f);
                if (_tr < 0) _tr = 0; else if (_tr > 4096) _tr = 4096;
                if (_tg < 0) _tg = 0; else if (_tg > 4096) _tg = 4096;
                if (_tb < 0) _tb = 0; else if (_tb > 4096) _tb = 4096;
                if (_ta < 0) _ta = 0; else if (_ta > 4096) _ta = 4096;
                jb->use_tint = 1;
                jb->tint_r = (uint16_t)_tr; jb->tint_g = (uint16_t)_tg;
                jb->tint_b = (uint16_t)_tb; jb->tint_a = (uint16_t)_ta;
            }
#endif
        }
#if TOA_3D_ALPHA1_FIX
        if (_a1_fix != 0xFFFFFFFFu && !is_skin) {
            jb->am = 0xFF000000u;
            if (_a1_fix < 255u) {
                if (jb->use_tint) {
                    jb->tint_a = (uint16_t)((jb->tint_a * _a1_fix + 127u) / 255u);
                } else {
                    jb->use_tint = 1;
                    jb->tint_r = 256u; jb->tint_g = 256u; jb->tint_b = 256u;
                    jb->tint_a = (uint16_t)_a1_fix;
                }
            }
        }
#endif
        if (__builtin_expect(s_shot_wire_pend, 0) && s_shot_dbg_cnt < 64) {
            static uint64_t s_shot_sigs[128];
            static int s_shot_sig_n = 0, s_shot_sig_f = -1;
            if (s_shot_sig_f != g_frame_no) {
                s_shot_sig_f = g_frame_no; s_shot_sig_n = 0;
                float _px = g_pos_ptr[0][0], _py = g_pos_ptr[0][1], _pz = g_pos_ptr[0][2];
                float _cz = _px*jb->m[0][2] + _py*jb->m[1][2] + _pz*jb->m[2][2] + jb->m[3][2];
                float _cw = _px*jb->m[0][3] + _py*jb->m[1][3] + _pz*jb->m[2][3] + jb->m[3][3];
                const float *_3fd = (const float *)g_vu_mem[0x3fd];
                const float *_3fe = (const float *)g_vu_mem[0x3fe];
                LOG("SHOT_CAM f=%d vp=(%.2f,%.2f,%.2f,%.2f) m2=(%.4f,%.4f,%.4f,%.4f) m3=(%.4f,%.4f,%.4f,%.4f) v0(cz=%.2f cw=%.2f cz/cw=%.5f) c3fd=(%.4f,%.4f,%.4f,%.4f) c3fe=(%.4f,%.4f,%.4f,%.4f)\n",
                    g_frame_no, vp[0], vp[1], vp[2], vp[3],
                    jb->m[0][2], jb->m[1][2], jb->m[2][2], jb->m[3][2],
                    jb->m[0][3], jb->m[1][3], jb->m[2][3], jb->m[3][3],
                    _cz, _cw, (_cw != 0.0f) ? (_cz / _cw) : 0.0f,
                    _3fd[0], _3fd[1], _3fd[2], _3fd[3],
                    _3fe[0], _3fe[1], _3fe[2], _3fe[3]);
            }
            static int s_shot_sky_n = 0, s_shot_sky_f = -1;
            if (s_shot_sky_f != g_frame_no) { s_shot_sky_f = g_frame_no; s_shot_sky_n = 0; }
            float _bx0 = 1e9f, _by0 = 1e9f, _bx1 = -1e9f, _by1 = -1e9f;
            for (uint32_t _k = 0; _k < n; _k++) {
                float _x = g_pos_ptr[_k][0], _y = g_pos_ptr[_k][1], _z = g_pos_ptr[_k][2];
                float _cw = _x*jb->m[0][3] + _y*jb->m[1][3] + _z*jb->m[2][3] + jb->m[3][3];
                if (_cw > 1e-3f) {
                    float _iw = 1.0f / _cw;
                    float _sx = (_x*jb->m[0][0] + _y*jb->m[1][0] + _z*jb->m[2][0] + jb->m[3][0]) * _iw * jb->vp0;
                    float _sy = (_x*jb->m[0][1] + _y*jb->m[1][1] + _z*jb->m[2][1] + jb->m[3][1]) * _iw * jb->vp1;
                    if (_sx < _bx0) _bx0 = _sx; if (_sx > _bx1) _bx1 = _sx;
                    if (_sy < _by0) _by0 = _sy; if (_sy > _by1) _by1 = _sy;
                }
            }
            int _in_sky = (_by0 < 180.0f && _by1 > 0.0f && _bx1 > 0.0f && _bx0 < 512.0f);
            uint64_t _sig = (((uint64_t)(g_mpg_end & 0xFFFu) << 48) | ((uint64_t)(prim & 7u) << 45) |
                             ((uint64_t)textured << 44) | ((uint64_t)blend << 43) | ((uint64_t)st_pre.zwrite << 42) |
                             ((uint64_t)is_skin << 41) | ((uint64_t)jb->use_tint << 40) |
                             ((uint64_t)(g_uv_fmt & 7u) << 37) | ((uint64_t)(g_tpsm & 0x3Fu) << 31) |
                             ((uint64_t)(g_alpha1 & 0xFFu) << 23) | (uint64_t)(g_tbp0 & 0xFFFFu))
                            ^ ((uint64_t)(g_cbp & 0xFFFFu) * 0x9E3779B97F4A7C15ULL)
                            ^ ((uint64_t)(uint32_t)st_pre.tex * 0xBF58476D1CE4E5B9ULL);
            int _dup = 0;
            for (int _si = 0; _si < s_shot_sig_n; _si++) { if (s_shot_sigs[_si] == _sig) { _dup = 1; break; } }
            if (_dup && _in_sky && s_shot_sky_n < 32) {
                s_shot_sky_n++;
                LOG("SHOT_SKY f=%d mpg=0x%x tbp=0x%x n=%u a1=0x%llx zw=%d c0=0x%08x bb=(%.0f,%.0f)-(%.0f,%.0f)\n",
                    g_frame_no, g_mpg_end, g_tbp0, n, (unsigned long long)g_alpha1, st_pre.zwrite,
                    use_col ? g_col_ptr[0] : 0xFFFFFFFFu, _bx0, _by0, _bx1, _by1);
            }
            if (!_dup) {
                if (s_shot_sig_n < 128) s_shot_sigs[s_shot_sig_n++] = _sig;
                uint32_t uv_or = 0; uint32_t c0 = use_col ? g_col_ptr[0] : 0xFFFFFFFFu;
                if (g_uv_fmt == 1 && g_uv_raw) { for (uint32_t _k = 0; _k < n; _k++) uv_or |= g_uv_raw[_k*4u+2u] | g_uv_raw[_k*4u+3u]; }
                else if (g_uv_fmt == 3 && g_uv_raw) { for (uint32_t _k = 0; _k < n; _k++) uv_or |= g_uv_raw[_k*2u+1u]; }
                uint32_t _p0 = 0u, _p1 = 0u, _vgpx = 0u;
                uint64_t _vh = 0ULL;
                if (textured && (g_tpsm == 0x13u || g_tpsm == 0x14u || g_tpsm == 0x1Bu)) {
                    int _fw = 1 << (g_tw ? g_tw : 8), _fh = 1 << (g_th ? g_th : 8);
                    if (_fw > 512) _fw = 512; if (_fh > 512) _fh = 512;
                    uint32_t _vnb = 0;
                    flush_pending_uploads_range(g_tbp0, g_tbp0 + tex_blk_span(g_tbw, g_tpsm, _fw, _fh));
                    _vh = vram_hash_tex(g_tbp0, g_tbw, g_tpsm, _fw, _fh, &_vnb);
                    if (g_tpsm == 0x13u) {
                        if (!s_p8_lut_ready) init_p8_page_lut();
                        uint32_t _bwp = (g_tbw < 2u) ? 1u : (g_tbw >> 1);
                        uint32_t _acc = 2166136261u;
                        for (uint32_t _ty = 0; _ty < (uint32_t)_fh; _ty++) {
                            const uint16_t *_lr = s_p8_page_lut[_ty & 63u];
                            uint32_t _pyb = (_ty >> 6) * _bwp;
                            for (uint32_t _tx0 = 0; _tx0 < (uint32_t)_fw; _tx0 += 128u) {
                                uint32_t _ch = ((uint32_t)_fw - _tx0 < 128u) ? ((uint32_t)_fw - _tx0) : 128u;
                                uint32_t _pb = ((g_tbp0 + ((_pyb + (_tx0 >> 7)) << 5)) << 8) & 0x3FFFFFu;
                                for (uint32_t _x = 0; _x < _ch; _x++) {
                                    uint8_t _b = g_vram[(_pb + _lr[_x]) & 0x3FFFFFu];
                                    _acc ^= _b; _acc *= 16777619u;
                                }
                            }
                        }
                        _vgpx = _acc;
                    }
                    flush_pending_uploads_range(g_cbp, g_cbp + clut_blk_span(g_tpsm, g_cpsm, g_csa));
                    uint32_t _pn = (g_tpsm == 0x14u) ? 16u : 256u;
                    int _is4 = (g_tpsm == 0x14u && g_csa == 0u);
                    for (uint32_t _pi = 0; _pi < _pn; _pi++) {
                        uint32_t _idx = (_pi + g_csa * 16u) & 0xFFu;
                        uint32_t _pc = read_clut(g_cbp, g_cpsm, _idx, _is4);
                        if ((_pc >> 24) > 8u) {
                            if (!_p0) _p0 = _pc;
                            else if (_pc != _p0) { _p1 = _pc; break; }
                        }
                    }
                }
                const float *_fb = (const float *)g_vu_mem[0x3fb];
                uint32_t _gpx = 0u, _gpl = 0u;
                if (st_pre.tex > 0) gxv_tex_debug_hash(st_pre.tex, &_gpx, &_gpl);
                s_shot_dbg_cnt++;
                LOG("SHOT_3D f=%d mpg=0x%x pt=%u tex=%d bl=%d zw=%d tbp=0x%x tbw=%u tpsm=0x%x tfx=%u tcc=%u a1=0x%llx t1=0x%llx cl=0x%llx st=(%d,%d,%u,%u) bb=(%.0f,%.0f)-(%.0f,%.0f) n=%u uvf=%u uvor=0x%x col=%d sk=%d tint=%d c0=0x%08x fb=(%.2f,%.2f,%.2f,%.2f) cbp=0x%x cpsm=0x%x csa=%u tw=%u th=%u p0=0x%08x p1=0x%08x tid=%d tsrc=%u th=%08x ch=%08x vh=%08x gpx=%08x vgpx=%08x gpl=%08x born=f%u/m%u/cs%u ma=%u/%u tr=%u uvm=%d(%.2f,%.2f,%.2f,%.2f,%.2f,%.2f)\n",
                    g_frame_no, g_mpg_end, (unsigned)(prim & 7u), textured, blend, st_pre.zwrite,
                    g_tbp0, g_tbw, g_tpsm, g_tfx, g_tcc, (unsigned long long)g_alpha1,
                    (unsigned long long)g_test1, (unsigned long long)g_clamp1,
                    (int)st_pre.blend, (int)st_pre.linear, (unsigned)st_pre.atest, (unsigned)st_pre.aref,
                    _bx0, _by0, _bx1, _by1,
                    n, (unsigned)g_uv_fmt, uv_or,
                    use_col, is_skin, jb->use_tint, c0, _fb[0], _fb[1], _fb[2], _fb[3],
                    g_cbp, g_cpsm, g_csa, g_tw, g_th, _p0, _p1,
                    st_pre.tex, (unsigned)s_last_tex_src, (unsigned)s_last_thash, (unsigned)s_last_chash, (unsigned)_vh,
                    (unsigned)_gpx, (unsigned)_vgpx, (unsigned)_gpl,
                    (unsigned)s_last_born_f, (unsigned)s_last_born_m, (unsigned)s_last_born_cs,
                    (unsigned)s_last_min_a, (unsigned)s_last_max_a, (unsigned)s_last_tex_trans,
                    (int)jb->has_uv_mat,
                    jb->has_uv_mat ? jb->uv_m00 : 0.0f, jb->has_uv_mat ? jb->uv_m01 : 0.0f, jb->has_uv_mat ? jb->uv_tx : 0.0f,
                    jb->has_uv_mat ? jb->uv_m10 : 0.0f, jb->has_uv_mat ? jb->uv_m11 : 0.0f, jb->has_uv_mat ? jb->uv_ty : 0.0f);
            }
        }
        uint32_t vo = jb->v_off;
        /* Pass 25: keep Core 2 vertex streams L2-hot in contiguous B->... (except static hle_ram) */
        if (in_hle_ram(g_pos_ptr, n * 12u)) {
            jb->pos_p = g_pos_ptr;
        } else {
            if (P1_ON()) {
                s_p1_zcm++;
                if (in_ring_buf(g_pos_ptr, n * 12u)) s_p1_zcr++;
                else if (g_pos_ptr == (const float (*)[3])g_last_pos) s_p1_zcl++;
                else s_p1_zcc++;
            }
            dma_memcpy_fast(&B->pos[vo][0], g_pos_ptr, n * 12u);
            jb->pos_p = &B->pos[vo];
        }
        if (g_uv_fmt == 0) {
            jb->uv_fmt = 0;
            if (in_hle_ram(g_uv_ptr, n * 8u)) {
                jb->uv_p = g_uv_ptr;
            } else {
                dma_memcpy_fast(&B->uv[vo][0], g_uv_ptr, n * 8u);
                jb->uv_p = &B->uv[vo];
            }
        } else if (g_uv_fmt == 2) {
            jb->uv_fmt = 2;
            if (in_hle_ram(g_uv_raw, n * 4u)) {
                jb->uv_p = (const float (*)[2])g_uv_raw;
            } else {
                dma_memcpy_fast(&B->uv[vo][0], g_uv_raw, n * 4u);
                jb->uv_p = &B->uv[vo];
            }
        } else if (g_uv_fmt == 3) {
            jb->uv_fmt = 2;
            uint32_t *u32 = (uint32_t *)&B->uv[vo][0];
            for (uint32_t k = 0; k < n; k++) u32[k] = g_uv_raw[k * 2u];
            jb->uv_p = &B->uv[vo];
        } else {
            jb->uv_fmt = 0;
            for (uint32_t k = 0; k < n; k++) memcpy(&B->uv[vo][0] + k * 2u, g_uv_raw + k * 4u, 8);
            jb->uv_p = &B->uv[vo];
        }
        if (use_col) {
            if (in_hle_ram(g_col_ptr, n * 4u)) jb->col_p = g_col_ptr;
            else { dma_memcpy_fast(&B->col[vo], g_col_ptr, n * 4u); jb->col_p = &B->col[vo]; }
        } else {
            jb->col_p = &B->col[vo];
        }
        if (has_nrm) {
            if (in_hle_ram(g_nrm_ptr, n * 3u)) jb->nrm_p = g_nrm_ptr;
            else { dma_memcpy_fast(&B->nrm[vo][0], g_nrm_ptr, n * 3u); jb->nrm_p = &B->nrm[vo]; }
        } else {
            jb->nrm_p = &B->nrm[vo];
        }
        if (is_skin) {
            if (in_hle_ram(g_skin_ptr, n * 16u)) jb->skin_p = g_skin_ptr;
            else { dma_memcpy_fast(&B->skin[vo][0], g_skin_ptr, n * 16u); jb->skin_p = &B->skin[vo]; }
            if (bcnt && !reuse_bones) {
                dma_memcpy_fast(&B->bones[jb->b_off][0], g_vu_mem[g_bone_base], bcnt * 16u);
                B->last_bone_gen = s_bone_gen;
                B->last_bone_base = g_bone_base;
                B->last_bone_off = jb->b_off;
                B->last_bone_cnt = bcnt;
            }
        } else {
            jb->skin_p = &B->skin[vo];
        }
        P1_ADD(s_p1_enq, _p1q);
        return;
    }
#endif
    if (g_has_col) for (uint32_t k = 0; k < g_last_n; k++) if (g_last_col[k] == 0xFF000000u) g_last_col[k] = 0xFFFFFFFFu;
    if (g_fbp == 0 || g_fbp == 0xe00u) g_draw_fbp = g_fbp;
#ifdef HLE_HOST
    int fn = g_frame_no; int want = (fn>=719&&fn<=720)||(fn>=779&&fn<=780)||(fn>=839&&fn<=840)||(fn>=899&&fn<=900)||(fn>=999&&fn<=1000)||(fn>=1199&&fn<=1200)||(fn>=1299&&fn<=1300)||(fn>=1499&&fn<=1500)||(fn>=1799&&fn<=1800)||(fn>=2099&&fn<=2100)||(fn>=2399&&fn<=2400);
    if (g_last_n < 3 || !want) return;
#else
    if (g_last_n < 3) return;
    if (s_gxv_ready && g_fbp != 0 && g_fbp != 0xe00u) { mark_offscreen_fbp(g_fbp); s_skip_fbp++; return; }
#endif
    float m[4][4], vp[4];
    memcpy(m, g_vu_mem[0x3f0], 64);
    memcpy(vp, g_vu_mem[0x3f7], 16);
    if (vp[0] < 1.0f) vp[0] = 512.0f;
    if (vp[1] < 1.0f) vp[1] = 448.0f;
    uint32_t prim = (g_vu_mem[0x3fa][1] >> 15) & 0x7FFu;
    int textured = (prim >> 4) & 1, blend = (prim >> 6) & 1;
    float nm[3][4] = {{0}}, lvec[4] = {0};
    float lx = 0.70f, ly = 0.65f, lz = -0.30f;
    if (g_has_nrm) {
        memcpy(nm, g_vu_mem[0x3d0], 48);
        memcpy(lvec, g_vu_mem[0x3f6], 16);
        float llen = sqrtf(lvec[0]*lvec[0] + lvec[1]*lvec[1] + lvec[2]*lvec[2]);
        if (llen > 1e-4f) { float il = 1.0f / llen; lx = lvec[0]*il; ly = lvec[1]*il; lz = lvec[2]*il; }
    }
    float sx[256], sy[256], iz[256], cw_a[256], u[256], v[256], snx[256], sny[256];
#ifdef HLE_HOST
    float col[256][4];
#else
    uint32_t vcol[256];
    uint32_t am = blend ? 0u : 0xFF000000u;
#endif
#ifdef __ARM_NEON
    float32x4_t m0 = vld1q_f32(m[0]), m1 = vld1q_f32(m[1]), m2 = vld1q_f32(m[2]), m3 = vld1q_f32(m[3]);
#endif
    int is_skin = (g_has_skin && IS_SKIN_MPG(g_mpg_end));
    int use_col = (g_has_col && !IS_SKIN_MPG(g_mpg_end));
    int has_nrm = g_has_nrm;
    float vp0 = vp[0], vp1 = vp[1];
    for (uint32_t k = 0; k < g_last_n; k++) {
        float px, py, pz;
        memcpy(&px, &g_last_pos[k][0], 4);
        memcpy(&py, &g_last_pos[k][1], 4);
        memcpy(&pz, &g_last_pos[k][2], 4);
        float cx, cy, cz, cw;
        float wnx = 0.0f, wny = 1.0f, wnz = 0.0f;
        if (is_skin) {
            float rnx = has_nrm ? (float)g_last_nrm[k][0] * (1.0f / 127.0f) : 0.0f;
            float rny = has_nrm ? (float)g_last_nrm[k][1] * (1.0f / 127.0f) : 1.0f;
            float rnz = has_nrm ? (float)g_last_nrm[k][2] * (1.0f / 127.0f) : 0.0f;
            float bx=0, by=0, bz=0, bnx=0, bny=0, bnz=0, wsum=0;
            for (int b = 0; b < 4; b++) {
                uint32_t sw = g_last_skin[k][b];
                if (!sw) continue;
                uint32_t wf = sw & 0xFFFFFC00u, boff = sw & 0x3FCu, ma = g_bone_base + (boff >= 4 ? boff - 4 : 0);
                float wt; memcpy(&wt, &wf, 4);
                if (wt <= 0.0f || ma + 4 > 1024) continue;
                const float *bm = (const float *)g_vu_mem[ma];
                bx += wt * (px*bm[0] + py*bm[4] + pz*bm[8]  + bm[12]);
                by += wt * (px*bm[1] + py*bm[5] + pz*bm[9]  + bm[13]);
                bz += wt * (px*bm[2] + py*bm[6] + pz*bm[10] + bm[14]);
                if (has_nrm) {
                    bnx += wt * (rnx*bm[0] + rny*bm[4] + rnz*bm[8]);
                    bny += wt * (rnx*bm[1] + rny*bm[5] + rnz*bm[9]);
                    bnz += wt * (rnx*bm[2] + rny*bm[6] + rnz*bm[10]);
                }
                wsum += wt;
            }
            float tx = (wsum > 0.01f) ? bx : px;
            float ty = (wsum > 0.01f) ? by : py;
            float tz = (wsum > 0.01f) ? bz : pz;
            if (wsum > 0.01f && has_nrm) { wnx = bnx; wny = bny; wnz = bnz; }
            else if (has_nrm) { wnx = rnx; wny = rny; wnz = rnz; }
#ifdef __ARM_NEON
            float32x4_t r = vmlaq_n_f32(vmlaq_n_f32(vmlaq_n_f32(m3, m0, tx), m1, ty), m2, tz);
            float cl[4]; vst1q_f32(cl, r); cx = cl[0]; cy = cl[1]; cz = cl[2]; cw = cl[3];
#else
            cx = tx*m[0][0] + ty*m[1][0] + tz*m[2][0] + m[3][0];
            cy = tx*m[0][1] + ty*m[1][1] + tz*m[2][1] + m[3][1];
            cz = tx*m[0][2] + ty*m[1][2] + tz*m[2][2] + m[3][2];
            cw = tx*m[0][3] + ty*m[1][3] + tz*m[2][3] + m[3][3];
#endif
        } else {
#ifdef __ARM_NEON
            float32x4_t r = vmlaq_n_f32(vmlaq_n_f32(vmlaq_n_f32(m3, m0, px), m1, py), m2, pz);
            float cl[4]; vst1q_f32(cl, r); cx = cl[0]; cy = cl[1]; cz = cl[2]; cw = cl[3];
#else
            cx = px*m[0][0] + py*m[1][0] + pz*m[2][0] + m[3][0];
            cy = px*m[0][1] + py*m[1][1] + pz*m[2][1] + m[3][1];
            cz = px*m[0][2] + py*m[1][2] + pz*m[2][2] + m[3][2];
            cw = px*m[0][3] + py*m[1][3] + pz*m[2][3] + m[3][3];
#endif
        }
        if (cw <= 1.0f) { iz[k] = -1.0f; continue; }
        float invw = 1.0f / cw;
        iz[k] = invw; cw_a[k] = cw;
        sx[k] = cx * invw * vp0;
        sy[k] = cy * invw * vp1;
        memcpy(&u[k], &g_last_uv[k][0], 4);
        memcpy(&v[k], &g_last_uv[k][1], 4);
        uint32_t c = use_col ? g_last_col[k] : 0xFFFFFFFFu;
        if (!has_nrm) {
#ifdef HLE_HOST
            col[k][0] = (float)(c & 0xFF) * 0.5f;
            col[k][1] = (float)((c >> 8) & 0xFF) * 0.5f;
            col[k][2] = (float)((c >> 16) & 0xFF) * 0.5f;
            col[k][3] = (float)((c >> 24) & 0xFF) * 0.5f;
#else
            vcol[k] = c | am;
#endif
            continue;
        }
        if (!is_skin) {
            float rnx = (float)g_last_nrm[k][0] * (1.0f / 127.0f);
            float rny = (float)g_last_nrm[k][1] * (1.0f / 127.0f);
            float rnz = (float)g_last_nrm[k][2] * (1.0f / 127.0f);
            wnx = rnx*nm[0][0] + rny*nm[1][0] + rnz*nm[2][0];
            wny = rnx*nm[0][1] + rny*nm[1][1] + rnz*nm[2][1];
            wnz = rnx*nm[0][2] + rny*nm[1][2] + rnz*nm[2][2];
        }
        float n2 = wnx*wnx + wny*wny + wnz*wnz;
        if (n2 > 1e-8f) { float inl = 1.0f / sqrtf(n2); wnx *= inl; wny *= inl; wnz *= inl; }
        float ndotl = wnx*lx + wny*ly + wnz*lz;
        float lr, lg, lb;
        if (IS_SKIN_MPG(g_mpg_end)) {
            float t = (ndotl - 0.05f) * 6.25f;
            if (t < 0.0f) t = 0.0f; else if (t > 1.0f) t = 1.0f;
            lr = 0.62f + 0.42f * t; lg = 0.60f + 0.42f * t; lb = 0.67f + 0.35f * t;
            float pxn = wnx*m[0][0] + wny*m[1][0] + wnz*m[2][0];
            float pyn = wnx*m[0][1] + wny*m[1][1] + wnz*m[2][1];
            float p2 = pxn*pxn + pyn*pyn;
            if (p2 > 1e-8f) { float ipl = 1.0f / sqrtf(p2); snx[k] = pxn * ipl * 0.65f; sny[k] = pyn * ipl * 0.82f; }
            else { snx[k] = 0.0f; sny[k] = 0.0f; }
        } else {
            float d = (ndotl > 0.0f) ? ndotl : 0.0f;
            lr = lg = lb = 0.60f + 0.45f * d;
        }
#ifdef HLE_HOST
        float cr = (float)(c & 0xFF) * 0.5f * lr;
        float cg = (float)((c >> 8) & 0xFF) * 0.5f * lg;
        float cb = (float)((c >> 16) & 0xFF) * 0.5f * lb;
        if (cr > 128.0f) cr = 128.0f; if (cg > 128.0f) cg = 128.0f; if (cb > 128.0f) cb = 128.0f;
        col[k][0] = cr; col[k][1] = cg; col[k][2] = cb; col[k][3] = (float)((c >> 24) & 0xFF) * 0.5f;
#else
        int ir = (int)((float)(c & 0xFFu) * lr);
        int ig = (int)((float)((c >> 8) & 0xFFu) * lg);
        int ib = (int)((float)((c >> 16) & 0xFFu) * lb);
        if (ir > 255) ir = 255;
        if (ig > 255) ig = 255;
        if (ib > 255) ib = 255;
        vcol[k] = (uint32_t)ir | ((uint32_t)ig << 8) | ((uint32_t)ib << 16) | (c & 0xFF000000u) | am;
#endif
    }
#ifndef HLE_HOST
    if (s_gxv_ready) {
        GxvState st; memset(&st, 0, sizeof(st));
        s_last_tex_trans = 0;
        st.tex = textured ? vita_get_tex() : 0;
        st.linear = 1;
        st.addr_u = ((g_clamp1 & 3u) == 0u || (g_clamp1 & 3u) == 3u) ? GXV_ADDR_WRAP : GXV_ADDR_CLAMP;
        st.addr_v = (((g_clamp1 >> 2) & 3u) == 0u || ((g_clamp1 >> 2) & 3u) == 3u) ? GXV_ADDR_WRAP : GXV_ADDR_CLAMP;
        st.blend = blend ? 1 : 0;
        uint32_t _b3d_fix = ps2_apply_alpha1(&st, blend); (void)_b3d_fix;
        apply_ps2_atest(&st, textured, blend, s_last_tex_trans);
        st.zfunc = GXV_Z_GEQUAL; st.zwrite = g_zmsk ? 0 : 1;
        st.space = GXV_SPACE_GUEST; st.cull = GXV_CULL_NONE; st.color_write = 1;
        unsigned max_nv = (g_last_n - 2u) * 3u;
        if (s_b3d_n && (s_b3d_n + max_nv > 4096u || memcmp(&st, &s_b3d_st, sizeof(st)) != 0)) b3d_flush();
        if (!s_b3d_n) s_b3d_st = st;
        GxvVert *dst = s_b3d + s_b3d_n;
        unsigned nv = 0;
        for (uint32_t k = 0; k + 2 < g_last_n && s_b3d_n + nv + 3 <= 4096u; k++) {
            if (iz[k] <= 0.0f || iz[k+1] <= 0.0f || iz[k+2] <= 0.0f) continue;
            dst[nv++] = (GxvVert){sx[k],   sy[k],   iz[k],   cw_a[k],   vcol[k],   u[k],   v[k],   1.f};
            dst[nv++] = (GxvVert){sx[k+1], sy[k+1], iz[k+1], cw_a[k+1], vcol[k+1], u[k+1], v[k+1], 1.f};
            dst[nv++] = (GxvVert){sx[k+2], sy[k+2], iz[k+2], cw_a[k+2], vcol[k+2], u[k+2], v[k+2], 1.f};
        }
        s_b3d_n += nv;
        if (is_skin && has_nrm && nv) {
            GxvState ost = st; ost.tex = 0; ost.blend = 0; ost.atest = GXV_AT_ALWAYS; ost.zwrite = 1;
            if (s_ink_n && (s_ink_n + max_nv > 4096u || memcmp(&ost, &s_ink_st, sizeof(ost)) != 0)) ink_flush();
            if (!s_ink_n) s_ink_st = ost;
            GxvVert *odst = s_ink + s_ink_n;
            unsigned onv = 0;
            const uint32_t ink = 0xFF161218u;
            for (uint32_t k = 0; k + 2 < g_last_n && s_ink_n + onv + 3 <= 4096u; k++) {
                if (iz[k] <= 0.0f || iz[k+1] <= 0.0f || iz[k+2] <= 0.0f) continue;
                float oarea = (sx[k+1]-sx[k])*(sy[k+2]-sy[k]) - (sy[k+1]-sy[k])*(sx[k+2]-sx[k]);
                float warea = (k & 1) ? -oarea : oarea;
                if (warea < 0.0f) {
                    odst[onv++] = (GxvVert){sx[k]+snx[k],     sy[k]+sny[k],     iz[k]*0.988f,   cw_a[k],   ink, 0, 0, 1.f};
                    odst[onv++] = (GxvVert){sx[k+1]+snx[k+1], sy[k+1]+sny[k+1], iz[k+1]*0.988f, cw_a[k+1], ink, 0, 0, 1.f};
                    odst[onv++] = (GxvVert){sx[k+2]+snx[k+2], sy[k+2]+sny[k+2], iz[k+2]*0.988f, cw_a[k+2], ink, 0, 0, 1.f};
                }
            }
            s_ink_n += onv;
        }
        return;
    }
#else
    for (uint32_t k = 0; k + 2 < g_last_n; k++) {
        if (iz[k] <= 0.0f || iz[k+1] <= 0.0f || iz[k+2] <= 0.0f) continue;
        draw_tri_3d(sx[k], sy[k], iz[k], u[k], v[k], col[k],
                    sx[k+1], sy[k+1], iz[k+1], u[k+1], v[k+1], col[k+1],
                    sx[k+2], sy[k+2], iz[k+2], u[k+2], v[k+2], col[k+2],
                    textured, blend);
    }
    if (is_skin && has_nrm) {
        const float ink[4] = {24.0f, 18.0f, 22.0f, 128.0f};
        for (uint32_t k = 0; k + 2 < g_last_n; k++) {
            if (iz[k] <= 0.0f || iz[k+1] <= 0.0f || iz[k+2] <= 0.0f) continue;
            float oarea = (sx[k+1]-sx[k])*(sy[k+2]-sy[k]) - (sy[k+1]-sy[k])*(sx[k+2]-sx[k]);
            float warea = (k & 1) ? -oarea : oarea;
            if (warea < 0.0f) {
                draw_tri_3d(sx[k]+snx[k],     sy[k]+sny[k],     iz[k]*0.988f,   0, 0, ink,
                            sx[k+1]+snx[k+1], sy[k+1]+sny[k+1], iz[k+1]*0.988f, 0, 0, ink,
                            sx[k+2]+snx[k+2], sy[k+2]+sny[k+2], iz[k+2]*0.988f, 0, 0, ink,
                            0, 0);
            }
        }
    }
#endif
}
#ifndef HLE_HOST
static struct { uint8_t cmd, cl, wl; uint16_t imm, cnt; uint32_t w0; } s_vupk[12];
static int s_vupk_n = 0;
static uint64_t s_vprobe_seen[16];
static int s_vprobe_cnt = 0;
#endif
static void parse_vif1(const uint32_t *w, uint32_t nw) {
#ifndef HLE_HOST
    if (P1_ON()) s_p1_nseg++;
#endif
    uint32_t i = 0;
#ifndef HLE_HOST
    uint32_t wl = s_vif_wl, cl = s_vif_cl;
    if (s_vif_direct_rem > 0u) {
        uint32_t q = nw >> 2;
        if (q > s_vif_direct_rem) q = s_vif_direct_rem;
        if (q > 0u) { P1_T0(_p1gc); parse_gif((const uint8_t *)w, q); P1_ADD(s_p1_gif, _p1gc); }
        s_vif_direct_rem -= q;
        i += q * 4u;
    }
#else
    uint32_t wl = 1, cl = 1;
#endif
    while (i < nw) {
        uint32_t c = w[i++], cmd = (c >> 24) & 0x7Fu, imm = c & 0xFFFFu, num = (c >> 16) & 0xFFu;
        if (cmd == 0x06) {
            uint32_t _m = (imm >> 15) & 1u;
#ifndef HLE_HOST
            s_p3_masked = (int)_m;
            if (_m == 0u && s_p3_active) { P1_T0(_p1p3); p3_step_packet(); P1_ADD(s_p1_p3, _p1p3); }
#endif
        } else if (cmd == 0x01) { cl = imm & 0xFFu; wl = (imm >> 8) & 0xFFu; if (!wl) wl = 1;
        } else if (cmd == 0x50 || cmd == 0x51) {
            uint32_t q = imm ? imm : 65536u;
            uint32_t rem = (nw - i) >> 2;
            uint32_t take = (q <= rem) ? q : rem;
            if (take > 0u) { P1_T0(_p1g); parse_gif((const uint8_t *)(w + i), take); P1_ADD(s_p1_gif, _p1g); }
#ifndef HLE_HOST
            s_vif_direct_rem = q - take;
#endif
            i += take * 4u;
        } else if (cmd == 0x4A) {
            uint32_t q = num ? num : 256u;
#ifndef HLE_HOST
            if (i + q * 2u > nw) {
                uint32_t left = nw - (i - 1u);
                if (left <= 4096u) { memcpy(s_vif_tail, w + (i - 1u), left * 4u); s_vif_tail_n = left; }
                break;
            }
#endif
#if TOA_WAVE21_VU1_UV_MAT
            mpg_scan_uv_base(imm, w + i, q);
#endif
            if (q < 256) { g_mpg_end = imm + q; }
            i += q * 2u;
        } else if (cmd == 0x14 || cmd == 0x15 || cmd == 0x17) {
            if (g_mpg_end == 0x2f && imm == 0) { P1_T0(_p1m47); exec_mpg47(); P1_ADD(s_p1_mpg47, _p1m47); }
            else if (g_mpg_end != 0x2f && g_last_n >= 3) {
#ifndef HLE_HOST
                PROF_T0(_t3); exec_3d(); PROF_ADD(s_us_3d, _t3);
#else
                exec_3d();
#endif
            } else if (__builtin_expect(s_shot_wire_pend, 0)) {
                static int s_svu_f = -1, s_svu_n = 0;
                if (s_svu_f != g_frame_no) { s_svu_f = g_frame_no; s_svu_n = 0; }
                if (s_svu_n < 48) {
                    s_svu_n++;
                    LOG("SHOT_VU_UNHANDLED f=%d mpg=0x%x imm=0x%x vcnt=%u lastn=%u tbp=0x%x fbp=0x%x\n",
                        g_frame_no, g_mpg_end, imm, g_vu_vcount, g_last_n, g_tbp0, g_fbp);
                }
            }
#ifndef HLE_HOST
            s_vupk_n = 0;
#endif
            g_vu_vcount = 0; g_last_n = 0; g_has_col = 0; g_has_skin = 0; g_has_nrm = 0; g_has_uv = 0; g_uv_fmt = 0;
            g_pos_ptr = (const float (*)[3])g_last_pos; g_uv_ptr = (const float (*)[2])g_last_uv;
            g_col_ptr = g_last_col; g_nrm_ptr = g_last_nrm; g_skin_ptr = g_last_skin;
        } else if (cmd == 0x20) {
#ifndef HLE_HOST
            if (i + 1u > nw) { uint32_t left = nw - (i - 1u); if (left <= 4096u) { memcpy(s_vif_tail, w + (i - 1u), left * 4u); s_vif_tail_n = left; } break; }
#endif
            i += 1u;
        } else if (cmd == 0x30 || cmd == 0x31) {
#ifndef HLE_HOST
            if (i + 4u > nw) { uint32_t left = nw - (i - 1u); if (left <= 4096u) { memcpy(s_vif_tail, w + (i - 1u), left * 4u); s_vif_tail_n = left; } break; }
#endif
            i += 4u;
        } else if (cmd >= 0x60) {
            uint32_t vn = (cmd >> 2) & 3u, vl = cmd & 3u;
            uint32_t cnt = num ? num : 256u;
            uint32_t in_q = (cl >= wl) ? cnt : ((cnt / wl) * cl + ((cnt % wl) < cl ? (cnt % wl) : cl));
            uint32_t bits = (vl == 3) ? 16u : ((vn + 1u) * (32u >> vl));
            uint32_t words = (in_q * bits + 31u) / 32u;
#ifndef HLE_HOST
            if (i + words > nw) {
                uint32_t left = nw - (i - 1u);
                if (left <= 4096u) { memcpy(s_vif_tail, w + (i - 1u), left * 4u); s_vif_tail_n = left; }
                break;
            }
            if (__builtin_expect(s_shot_wire_pend, 0) && !g_zmsk && (imm & 0x8000u) && (g_mpg_end == 0x557u || g_mpg_end == 0x53cu || g_mpg_end == 0x56cu)) {
                static int s_vupk_f = -1, s_vupk_cnt = 0;
                if (s_vupk_f != g_frame_no) { s_vupk_f = g_frame_no; s_vupk_cnt = 0; }
                if (s_vupk_cnt < 48) {
                    s_vupk_cnt++;
                    uint32_t w0 = (i < nw) ? w[i] : 0u;
                    uint32_t w1 = (i + 1u < nw) ? w[i + 1u] : 0u;
                    uint32_t w2 = (i + 2u < nw) ? w[i + 2u] : 0u;
                    uint32_t w3 = (i + 3u < nw) ? w[i + 3u] : 0u;
                    LOG("VIF_UPK f=%d mpg=0x%x cmd=0x%02x imm=0x%04x cnt=%u cl=%u wl=%u wrd=%u w=[%08x %08x %08x %08x]\n",
                        g_frame_no, g_mpg_end, cmd, imm, cnt, cl, wl, words, w0, w1, w2, w3);
                }
            }
#endif
            if (cmd == 0x6c && !(imm & 0x8000u) && (imm & 0x3ffu) + cnt <= 1024 && i + cnt*4 <= nw) {
                P1_T0(_p1m); memcpy(g_vu_mem[imm & 0x3ffu], w + i, cnt * 16); P1_ADD(s_p1_vum, _p1m);
#ifndef HLE_HOST
                if ((imm & 0x3ffu) < 0x380) { s_bone_gen++; if (!s_bone_gen) s_bone_gen = 1u; }
#endif
                if (cnt >= 4 && (imm & 0x3ffu) < 0x380) { g_bone_base = imm & 0x3ffu; g_bone_cnt = cnt; }
            } else if (cmd == 0x6c && (imm & 0x8000u) && (imm & 0x3ffu) == 4 && i + cnt*4 <= nw) {
                uint32_t tk = cnt < 256 ? cnt : 256;
                g_skin_ptr = (const uint32_t (*)[4])(w + i); g_skin_n = tk; g_has_skin = 1;
            } else if (cmd == 0x6c && (imm & 0x8000u) && (imm & 0x3ffu) == 1 && i + cnt*4 <= nw) {
                if (!g_has_uv) {
                    uint32_t tk = cnt < 256 ? cnt : 256;
                    g_uv_raw = w + i; g_uv_fmt = 1; g_uv_n = tk; g_has_uv = 1;
                } else {
                    s_uv2_skip++;
                }
            } else if (cmd == 0x6d && (imm & 0x8000u) && (imm & 0x3ffu) == 1 && i + cnt*2 <= nw) {
                if (!g_has_uv) {
                    uint32_t tk = cnt < 256 ? cnt : 256;
                    g_uv_raw = w + i; g_uv_fmt = 3; g_uv_n = tk; g_has_uv = 1;
                    s_uv16_cnt++;
                }
            } else if (cmd == 0x6a && (imm & 0x8000u) && i + words <= nw) {
                uint32_t tk = cnt < 256 ? cnt : 256;
                g_nrm_ptr = (const int8_t (*)[3])(w + i); g_nrm_n = tk; g_has_nrm = 1;
            } else if (cmd == 0x68 && (imm & 0x8000u) && i + cnt*3 <= nw) {
                g_last_n = cnt < 256 ? cnt : 256;
                g_pos_ptr = (const float (*)[3])(w + i);
            } else if (cmd == 0x64 && (imm & 0x8000u) && i + cnt*2 <= nw) {
                if (!g_has_uv) {
                    uint32_t tk = cnt < 256 ? cnt : 256;
                    g_uv_ptr = (const float (*)[2])(w + i); g_uv_fmt = 0; g_uv_n = tk; g_has_uv = 1;
                } else {
                    s_uv2_skip++;
                }
            } else if (cmd == 0x65 && (imm & 0x8000u) && i + cnt <= nw) {
                if (!g_has_uv) {
                    uint32_t tk = cnt < 256 ? cnt : 256;
                    g_uv_raw = w + i; g_uv_fmt = 2; g_uv_n = tk; g_has_uv = 1;
                    s_uv16_cnt++;
                }
            } else if (cmd == 0x6e && (imm & 0x8000u) && i + cnt <= nw) {
                uint32_t tk = cnt < 256 ? cnt : 256;
                g_col_ptr = (const uint32_t *)(w + i); g_col_n = tk; g_has_col = 1;
            }

            if (g_mpg_end == 0x2f) {
                if (cmd == 0x6C && (imm & 0x3FFu) == 0x3F9u && cnt == 3 && i + 12 <= nw) {
                    memcpy(g_vu_const, w + i, 48);
                    memcpy(&g_vu_giftag_lo, w + i + 4, 8);
                } else if ((cmd == 0x7C || cmd == 0x6C) && (imm & 0x8000u) && i + cnt * 4 <= nw) {
                    uint32_t take = cnt < 1024 ? cnt : 1024;
                    memcpy(g_vu_verts, w + i, take * 16);
                    g_vu_vcount = take;
                }
            }
            i += words;
        }
    }
#ifndef HLE_HOST
    s_vif_wl = wl; s_vif_cl = cl;
    if (g_last_n || g_has_uv || g_has_col || g_has_nrm || g_has_skin) {
        P1_T0(_p1tl);
        /* Pass 23: keep zero-copy pointers intact in static hle_ram OR immutable s_ring_buf! */
        if (g_last_n && g_pos_ptr != (const float (*)[3])g_last_pos && !in_stable_buf(g_pos_ptr, g_last_n * 12u)) {
            memcpy(g_last_pos, g_pos_ptr, g_last_n * 12u);
            g_pos_ptr = (const float (*)[3])g_last_pos;
        }
        if (g_has_uv) {
            if (g_uv_fmt == 0) {
                if (g_uv_ptr != (const float (*)[2])g_last_uv && !in_stable_buf(g_uv_ptr, g_uv_n * 8u)) {
                    memcpy(g_last_uv, g_uv_ptr, g_uv_n * 8u);
                    g_uv_ptr = (const float (*)[2])g_last_uv;
                }
            } else if (g_uv_fmt == 2) {
                if (!in_stable_buf(g_uv_raw, g_uv_n * 4u)) materialize_uv_to_last();
            } else if (g_uv_fmt == 3) {
                if (!in_stable_buf(g_uv_raw, g_uv_n * 8u)) materialize_uv_to_last();
            } else {
                if (!in_stable_buf(g_uv_raw, g_uv_n * 16u)) materialize_uv_to_last();
            }
        }
        if (g_has_col && g_col_ptr != g_last_col && !in_stable_buf(g_col_ptr, g_col_n * 4u)) {
            memcpy(g_last_col, g_col_ptr, g_col_n * 4u);
            g_col_ptr = g_last_col;
        }
        if (g_has_nrm && g_nrm_ptr != g_last_nrm && !in_stable_buf(g_nrm_ptr, g_nrm_n * 3u)) {
            memcpy(g_last_nrm, g_nrm_ptr, g_nrm_n * 3u);
            g_nrm_ptr = g_last_nrm;
        }
        if (g_has_skin && g_skin_ptr != g_last_skin && !in_stable_buf(g_skin_ptr, g_skin_n * 16u)) {
            memcpy(g_last_skin, g_skin_ptr, g_skin_n * 16u);
            g_skin_ptr = g_last_skin;
        }
        P1_ADD(s_p1_tail, _p1tl);
    }
#endif
}
#ifndef HLE_HOST
static void vif1_flush_ring_ptrs(void) {
    if (!(g_last_n || g_has_uv || g_has_col || g_has_nrm || g_has_skin)) return;
    if (g_last_n && g_pos_ptr != (const float (*)[3])g_last_pos && !in_hle_ram(g_pos_ptr, g_last_n * 12u)) {
        memcpy(g_last_pos, g_pos_ptr, g_last_n * 12u);
        g_pos_ptr = (const float (*)[3])g_last_pos;
    }
    if (g_has_uv) {
        if (g_uv_fmt == 0) {
            if (g_uv_ptr != (const float (*)[2])g_last_uv && !in_hle_ram(g_uv_ptr, g_uv_n * 8u)) {
                memcpy(g_last_uv, g_uv_ptr, g_uv_n * 8u);
                g_uv_ptr = (const float (*)[2])g_last_uv;
            }
        } else if (g_uv_fmt == 2) {
            if (!in_hle_ram(g_uv_raw, g_uv_n * 4u)) materialize_uv_to_last();
        } else {
            materialize_uv_to_last();
        }
    }
    if (g_has_col && g_col_ptr != g_last_col && !in_hle_ram(g_col_ptr, g_col_n * 4u)) {
        memcpy(g_last_col, g_col_ptr, g_col_n * 4u);
        g_col_ptr = g_last_col;
    }
    if (g_has_nrm && g_nrm_ptr != g_last_nrm && !in_hle_ram(g_nrm_ptr, g_nrm_n * 3u)) {
        memcpy(g_last_nrm, g_nrm_ptr, g_nrm_n * 3u);
        g_nrm_ptr = g_last_nrm;
    }
    if (g_has_skin && g_skin_ptr != g_last_skin && !in_hle_ram(g_skin_ptr, g_skin_n * 16u)) {
        memcpy(g_last_skin, g_skin_ptr, g_skin_n * 16u);
        g_skin_ptr = g_last_skin;
    }
}
#endif
#ifndef HLE_HOST
static int parse_vif1_tail_zc(const uint32_t *w, uint32_t nw) {
    uint32_t c = s_vif_tail[0];
    uint32_t cmd = (c >> 24) & 0x7Fu, imm = c & 0xFFFFu, num = (c >> 16) & 0xFFu;
    if (cmd >= 0x60u) {
        uint32_t vn = (cmd >> 2) & 3u, vl = cmd & 3u;
        uint32_t cnt = num ? num : 256u;
        uint32_t cl = s_vif_cl, wl = s_vif_wl; if (!wl) wl = 1u;
        uint32_t in_q = (cl >= wl) ? cnt : ((cnt / wl) * cl + ((cnt % wl) < cl ? (cnt % wl) : cl));
        uint32_t bits = (vl == 3u) ? 16u : ((vn + 1u) * (32u >> vl));
        uint32_t words = (in_q * bits + 31u) / 32u;
        if (words > nw) return 0;
        s_vif_tail_n = 0;
        if (__builtin_expect(s_shot_wire_pend, 0) && !g_zmsk && (imm & 0x8000u) && (g_mpg_end == 0x557u || g_mpg_end == 0x53cu || g_mpg_end == 0x56cu)) {
            static int s_vupkt_f = -1, s_vupkt_cnt = 0;
            if (s_vupkt_f != g_frame_no) { s_vupkt_f = g_frame_no; s_vupkt_cnt = 0; }
            if (s_vupkt_cnt < 32) {
                s_vupkt_cnt++;
                uint32_t w0 = (0u < nw) ? w[0] : 0u;
                uint32_t w1 = (1u < nw) ? w[1] : 0u;
                uint32_t w2 = (2u < nw) ? w[2] : 0u;
                uint32_t w3 = (3u < nw) ? w[3] : 0u;
                LOG("VIF_UPK_T f=%d mpg=0x%x cmd=0x%02x imm=0x%04x cnt=%u cl=%u wl=%u wrd=%u w=[%08x %08x %08x %08x]\n",
                    g_frame_no, g_mpg_end, cmd, imm, cnt, cl, wl, words, w0, w1, w2, w3);
            }
        }
        if (cmd == 0x6cu && !(imm & 0x8000u) && (imm & 0x3ffu) + cnt <= 1024u && cnt * 4u <= nw) {
            P1_T0(_p1m); memcpy(g_vu_mem[imm & 0x3ffu], w, cnt * 16u); P1_ADD(s_p1_vum, _p1m);
            if ((imm & 0x3ffu) < 0x380u) { s_bone_gen++; if (!s_bone_gen) s_bone_gen = 1u; }
            if (cnt >= 4u && (imm & 0x3ffu) < 0x380u) { g_bone_base = imm & 0x3ffu; g_bone_cnt = cnt; }
        } else if (cmd == 0x6cu && (imm & 0x8000u) && (imm & 0x3ffu) == 4u && cnt * 4u <= nw) {
            uint32_t tk = cnt < 256u ? cnt : 256u;
            g_skin_ptr = (const uint32_t (*)[4])w; g_skin_n = tk; g_has_skin = 1;
        } else if (cmd == 0x6cu && (imm & 0x8000u) && (imm & 0x3ffu) == 1u && cnt * 4u <= nw) {
            if (!g_has_uv) { uint32_t tk = cnt < 256u ? cnt : 256u; g_uv_raw = w; g_uv_fmt = 1; g_uv_n = tk; g_has_uv = 1; }
            else { s_uv2_skip++; }
        } else if (cmd == 0x6du && (imm & 0x8000u) && (imm & 0x3ffu) == 1u && cnt * 2u <= nw) {
            if (!g_has_uv) { uint32_t tk = cnt < 256u ? cnt : 256u; g_uv_raw = w; g_uv_fmt = 3; g_uv_n = tk; g_has_uv = 1; s_uv16_cnt++; }
        } else if (cmd == 0x6au && (imm & 0x8000u)) {
            uint32_t tk = cnt < 256u ? cnt : 256u;
            g_nrm_ptr = (const int8_t (*)[3])w; g_nrm_n = tk; g_has_nrm = 1;
        } else if (cmd == 0x68u && (imm & 0x8000u) && cnt * 3u <= nw) {
            g_last_n = cnt < 256u ? cnt : 256u;
            g_pos_ptr = (const float (*)[3])w;
        } else if (cmd == 0x64u && (imm & 0x8000u) && cnt * 2u <= nw) {
            if (!g_has_uv) { uint32_t tk = cnt < 256u ? cnt : 256u; g_uv_ptr = (const float (*)[2])w; g_uv_fmt = 0; g_uv_n = tk; g_has_uv = 1; }
            else { s_uv2_skip++; }
        } else if (cmd == 0x65u && (imm & 0x8000u) && cnt <= nw) {
            if (!g_has_uv) { uint32_t tk = cnt < 256u ? cnt : 256u; g_uv_raw = w; g_uv_fmt = 2; g_uv_n = tk; g_has_uv = 1; s_uv16_cnt++; }
        } else if (cmd == 0x6eu && (imm & 0x8000u) && cnt <= nw) {
            uint32_t tk = cnt < 256u ? cnt : 256u;
            g_col_ptr = w; g_col_n = tk; g_has_col = 1;
        }
        if (g_mpg_end == 0x2fu) {
            if (cmd == 0x6Cu && (imm & 0x3FFu) == 0x3F9u && cnt == 3u && 12u <= nw) {
                memcpy(g_vu_const, w, 48u);
                memcpy(&g_vu_giftag_lo, w + 4, 8u);
            } else if ((cmd == 0x7Cu || cmd == 0x6Cu) && (imm & 0x8000u) && cnt * 4u <= nw) {
                uint32_t take = cnt < 1024u ? cnt : 1024u;
                memcpy(g_vu_verts, w, take * 16u);
                g_vu_vcount = take;
            }
        }
        if (words < nw) parse_vif1(w + words, nw - words);
        return 1;
    } else if (cmd == 0x4Au) {
        uint32_t q = num ? num : 256u;
        uint32_t words = q * 2u;
        if (words > nw) return 0;
        s_vif_tail_n = 0;
#if TOA_WAVE21_VU1_UV_MAT
        mpg_scan_uv_base(imm, w, q);
#endif
        if (q < 256u) g_mpg_end = imm + q;
        if (words < nw) parse_vif1(w + words, nw - words);
        return 1;
    }
    return 0;
}
#endif

void toa_gfx_set_path3_mask(int masked) {
#ifndef HLE_HOST
    if (s_ring_buf) {
        uint32_t v = masked ? 1u : 0u;
        gfx_ring_push(5u, &v, 4u);
    }
#else
    (void)masked;
#endif
}

void toa_gfx_dma(int ch, uint32_t chcr, uint32_t madr, uint32_t qwc, uint32_t tadr) {
#ifndef HLE_HOST
    uint64_t _tdma0 = sceKernelGetProcessTimeWide();
#endif
    int mode = (chcr >> 2) & 3;
    size_t nw = 0;
    if (mode == 0) {
        const uint8_t *p = gfx_ptr(madr);
        if (!p || !qwc) return;
#ifndef HLE_HOST
        if (s_ring_buf) {
            if (ch == 1 || ch == 2) {
                uint32_t nb = qwc * 16u;
#if !TOA_WAVE9_DMA_FAST
                uint64_t _tc0 = sceKernelGetProcessTimeWide();
#endif
                gfx_ring_push((uint32_t)ch, p, nb);
#if !TOA_WAVE9_DMA_FAST
                s_dma_us_copy += sceKernelGetProcessTimeWide() - _tc0;
#endif
                s_dma_calls++; s_dma_bytes += nb; s_dma_m0_bytes += nb;
            }
            s_us_dma += sceKernelGetProcessTimeWide() - _tdma0;
            return;
        }
#endif
        if (ch == 2) parse_gif(p, qwc);
        else if (ch == 1) parse_vif1((const uint32_t *)p, qwc * 4);
        return;
    }
    if (mode != 1) return;
#ifndef HLE_HOST
    if (s_ring_buf && (ch == 1 || ch == 2)) {
        uint32_t _wk_dma = hle_where; hle_where = 0xF0000020u;
        static struct { const uint8_t *p; uint32_t nb; uint32_t off; } s_dseg[32768];
        uint32_t seg_n = 0, tot_b = 0, inl_b = 0, zc_b = 0, probe_b = 0, tcur = tadr;
        uint32_t retstk[2]; int asp = 0, end = 0, guard = 0, overflow = 0;
        const int tte = ((chcr & 0x40u) && ch == 1);
        const int tie = (chcr & 0x80u) != 0u;
#if TOA_WAVE14_DMA_FAST
        const uint8_t * const ram = hle_ram;
        const uint8_t * const spr = hle_spr;
        const uint32_t t_off_base = tadr & 0x01FFFFFFu;
        const uint8_t *cur_p = NULL;
        uint32_t cur_nb = 0u, cur_off = 0xFFFFFFFFu;
        int has_cur = 0;
        while (!end && guard++ < 100000) {
            const uint8_t *tp;
            if (tcur & 0x80000000u) tp = spr + (tcur & 0x3FF0u);
            else { uint32_t p = tcur & 0x1FFFFFF0u; if (p >= 0x02000000u) break; tp = ram + p; }
            uint64_t tag; memcpy(&tag, tp, 8);
            uint32_t n = (uint32_t)(tag & 0xFFFFu), id = (uint32_t)((tag >> 28) & 7u);
            uint32_t addr = (uint32_t)(tag >> 32), data;
            int was_in_call = (asp > 0);
            switch (id) {
            case 0: data = addr; end = 1; break;
            case 1: data = tcur + 16u; tcur = data + (n << 4); break;
            case 2: data = tcur + 16u; tcur = addr; break;
            case 3: case 4: data = addr; tcur += 16u; break;
            case 5: data = tcur + 16u; if (asp < 2) retstk[asp++] = data + (n << 4); tcur = addr; break;
            case 6: data = tcur + 16u; if (asp) tcur = retstk[--asp]; else end = 1; break;
            default: data = tcur + 16u; end = 1; break;
            }
            if (tte) {
                const uint8_t *sp = tp + 8;
                if (has_cur && cur_off == 0xFFFFFFFFu && cur_p + cur_nb == sp) {
                    cur_nb += 8u;
                } else {
                    if (has_cur) {
                        if (seg_n >= 32768u) { overflow = 1; break; }
                        s_dseg[seg_n].p = cur_p; s_dseg[seg_n].nb = cur_nb; s_dseg[seg_n].off = cur_off; seg_n++;
                    }
                    cur_p = sp; cur_nb = 8u; cur_off = 0xFFFFFFFFu; has_cur = 1;
                }
                tot_b += 8u; inl_b += 8u;
            }
            if (n) {
                uint32_t nb = n << 4;
                const uint8_t *dp;
                uint32_t zoff = 0xFFFFFFFFu;
                if (data & 0x80000000u) {
                    dp = spr + (data & 0x3FF0u);
                } else {
                    uint32_t d_off = data & 0x1FFFFFF0u;
                    if (d_off >= 0x02000000u) { if (tie && ((tag >> 31) & 1u)) end = 1; continue; }
                    dp = ram + d_off;
#if !TOA_WAVE22_NO_ZC_RACE
#if TOA_WAVE22_AUTO_VOL_ZC
#if TOA_WAVE23_ZC_INLINE_PKT
                    if (nb >= 256u && d_off + nb <= 0x02000000u && zc_pages_clean(d_off, nb)) {
                        if (id == 1u || id == 2u || id == 5u) {
#if TOA_WAVE23_ZC_SHADOW_PROBE
                            zoff = zc_pages_verified(d_off, nb) ? d_off : (0x80000000u | d_off);
#else
                            zoff = d_off;
#endif
                        } else if (nb >= 512u && (id == 0u || id == 3u || id == 4u || (id == 6u && was_in_call))) {
                            uint32_t dist = (d_off > t_off_base) ? (d_off - t_off_base) : (t_off_base - d_off);
                            if (dist >= 0x00080000u) zoff = d_off;
                        }
                    }
#else
                    if (nb >= (TOA_WAVE23_ZC_MIN128 ? 128u : 512u) && d_off + nb <= 0x02000000u) {
                        if (id == 0u || id == 3u || id == 4u || (id == 6u && was_in_call)) {
                            uint32_t dist = (d_off > t_off_base) ? (d_off - t_off_base) : (t_off_base - d_off);
                            if (dist >= 0x00080000u && zc_pages_clean(d_off, nb)) zoff = d_off;
                        }
                    }
#endif
#else
                    if (nb >= 48u && d_off + nb <= 0x02000000u) {
#if TOA_WAVE21_SAFE_REF_ZC
                        if (id == 0u || id == 3u || id == 4u || (id == 6u && was_in_call)) {
                            uint32_t dist = (d_off > t_off_base) ? (d_off - t_off_base) : (t_off_base - d_off);
                            if (dist >= 0x00080000u) zoff = d_off;
                        }
#else
                        if (id == 0u || id == 3u || id == 4u) {
                            zoff = d_off;
                        } else if (id == 6u && was_in_call) {
                            uint32_t dist = (d_off > t_off_base) ? (d_off - t_off_base) : (t_off_base - d_off);
                            if (dist >= 0x00080000u) zoff = d_off;
                        }
#endif
                    }
#endif
#endif
                }
                if (zoff != 0xFFFFFFFFu && (zoff & 0x80000000u) == 0u) {
                    if (has_cur && cur_off != 0xFFFFFFFFu && (cur_off & 0x80000000u) == 0u && cur_off + cur_nb == zoff) {
                        cur_nb += nb;
                    } else {
                        if (has_cur) {
                            if (seg_n >= 32768u) { overflow = 1; break; }
                            s_dseg[seg_n].p = cur_p; s_dseg[seg_n].nb = cur_nb; s_dseg[seg_n].off = cur_off; seg_n++;
                        }
                        cur_p = dp; cur_nb = nb; cur_off = zoff; has_cur = 1;
                    }
                    zc_b += nb;
                } else if (zoff != 0xFFFFFFFFu) {
                    if (has_cur) {
                        if (seg_n >= 32768u) { overflow = 1; break; }
                        s_dseg[seg_n].p = cur_p; s_dseg[seg_n].nb = cur_nb; s_dseg[seg_n].off = cur_off; seg_n++;
                    }
                    cur_p = dp; cur_nb = nb; cur_off = zoff; has_cur = 1;
                    inl_b += nb; probe_b += nb;
                } else {
                    if (has_cur && cur_off == 0xFFFFFFFFu && cur_p + cur_nb == dp) {
                        cur_nb += nb;
                    } else {
                        if (has_cur) {
                            if (seg_n >= 32768u) { overflow = 1; break; }
                            s_dseg[seg_n].p = cur_p; s_dseg[seg_n].nb = cur_nb; s_dseg[seg_n].off = cur_off; seg_n++;
                        }
                        cur_p = dp; cur_nb = nb; cur_off = 0xFFFFFFFFu; has_cur = 1;
                    }
                    inl_b += nb;
                }
                tot_b += nb;
            }
            if (tie && ((tag >> 31) & 1u)) end = 1;
        }
        if (!overflow && has_cur) {
            if (seg_n >= 32768u) overflow = 1;
            else { s_dseg[seg_n].p = cur_p; s_dseg[seg_n].nb = cur_nb; s_dseg[seg_n].off = cur_off; seg_n++; }
        }
#else
        while (!end && guard++ < 100000) {
            const uint8_t *tp = gfx_ptr(tcur);
            if (!tp) break;
            uint64_t tag; memcpy(&tag, tp, 8);
            uint32_t n = (uint32_t)(tag & 0xFFFFu), id = (uint32_t)((tag >> 28) & 7u);
            uint32_t addr = (uint32_t)(tag >> 32), data;
            int was_in_call = (asp > 0);
            switch (id) {
            case 0: data = addr; end = 1; break;
            case 1: data = tcur + 16; tcur = data + 16 * n; break;
            case 2: data = tcur + 16; tcur = addr; break;
            case 3: case 4: data = addr; tcur += 16; break;
            case 5: data = tcur + 16; if (asp < 2) retstk[asp++] = data + 16 * n; tcur = addr; break;
            case 6: data = tcur + 16; if (asp) tcur = retstk[--asp]; else end = 1; break;
            default: data = tcur + 16; end = 1; break;
            }
            if (tte) {
                const uint8_t *sp = tp + 8;
                if (seg_n > 0u && s_dseg[seg_n - 1u].off == 0xFFFFFFFFu && s_dseg[seg_n - 1u].p + s_dseg[seg_n - 1u].nb == sp) {
                    s_dseg[seg_n - 1u].nb += 8u;
                } else if (seg_n < 32768u) {
                    s_dseg[seg_n].p = sp; s_dseg[seg_n].nb = 8u; s_dseg[seg_n].off = 0xFFFFFFFFu; seg_n++;
                } else {
                    overflow = 1; break;
                }
                tot_b += 8u; inl_b += 8u;
            }
            if (n) {
                const uint8_t *dp = gfx_ptr(data);
                if (dp) {
                    uint32_t nb = n * 16u;
                    uint32_t zoff = 0xFFFFFFFFu;
                    if (nb >= 48u && dp >= hle_ram && dp + nb <= hle_ram + 0x02000000u) {
                        uint32_t d_off = (uint32_t)(dp - hle_ram);
                        if (id == 0u || id == 3u || id == 4u) {
                            zoff = d_off;
                        } else if (id == 6u && was_in_call) {
                            uint32_t t_off = tadr & 0x01FFFFFFu;
                            uint32_t dist = (d_off > t_off) ? (d_off - t_off) : (t_off - d_off);
                            s_last_tadr = t_off;
                            if (d_off < s_ret_min) s_ret_min = d_off;
                            if (d_off > s_ret_max) s_ret_max = d_off;
                            if (dist >= 0x00080000u) {
                                zoff = d_off;
                                s_ret_zc_b += nb;
                            } else {
                                s_ret_cp_b += nb;
                            }
                        }
                    }
                    if (zoff != 0xFFFFFFFFu) {
                        if (seg_n > 0u && s_dseg[seg_n - 1u].off != 0xFFFFFFFFu && s_dseg[seg_n - 1u].off + s_dseg[seg_n - 1u].nb == zoff) {
                            s_dseg[seg_n - 1u].nb += nb;
                        } else if (seg_n < 32768u) {
                            s_dseg[seg_n].p = dp; s_dseg[seg_n].nb = nb; s_dseg[seg_n].off = zoff; seg_n++;
                        } else {
                            overflow = 1; break;
                        }
                        zc_b += nb;
                    } else {
                        if (seg_n > 0u && s_dseg[seg_n - 1u].off == 0xFFFFFFFFu && s_dseg[seg_n - 1u].p + s_dseg[seg_n - 1u].nb == dp) {
                            s_dseg[seg_n - 1u].nb += nb;
                        } else if (seg_n < 32768u) {
                            s_dseg[seg_n].p = dp; s_dseg[seg_n].nb = nb; s_dseg[seg_n].off = 0xFFFFFFFFu; seg_n++;
                        } else {
                            overflow = 1; break;
                        }
                        inl_b += nb; s_dma_id_b[id & 7u] += nb;
                    }
                    tot_b += nb;
                }
            }
            if (tie && ((tag >> 31) & 1u)) end = 1;
        }
#endif
        if (!overflow) {
            hle_where = 0xF0000021u;
#if TOA_WAVE14_C0_PROF || !TOA_WAVE9_DMA_FAST
            uint64_t _tc0 = sceKernelGetProcessTimeWide();
            s_dma_us_walk += _tc0 - _tdma0;
#endif
            if (tot_b > 0u) {
                uint32_t next_wr;
                if (zc_b >= 256u || probe_b > 0u) { /* True zero-copy or shadow-probe: Core 1 parses hle_ram + off in-place */
#if TOA_WAVE22_AUTO_VOL_ZC && TOA_WAVE24_ZC_SAMPLE
                    uint32_t zc_ep = ++s_zc_dma_epoch;
#endif
                    uint32_t pkt_b = 8u + seg_n * (uint32_t)sizeof(GfxSegDesc) + inl_b;
                    uint8_t *pkt = gfx_ring_reserve((uint32_t)(ch + 2), pkt_b, &next_wr);
                    memcpy(pkt, &seg_n, 4); memcpy(pkt + 4, &tot_b, 4);
                    GfxSegDesc *descs = (GfxSegDesc *)(pkt + 8u);
                    uint8_t *dst = pkt + 8u + seg_n * (uint32_t)sizeof(GfxSegDesc);
                    for (uint32_t si = 0; si < seg_n; si++) {
                        uint32_t nb = s_dseg[si].nb, off = s_dseg[si].off;
                        descs[si].nb = nb; descs[si].off = off;
#if TOA_WAVE22_AUTO_VOL_ZC
#if TOA_WAVE24_ZC_SAMPLE
                        uint32_t sig_v = 0u;
                        if (off != 0xFFFFFFFFu) {
                            uint32_t pg = (off & 0x01FFFFFFu) >> 16;
                            uint8_t cc = s_zc_clean_cnt[pg];
                            if (cc < 8u || ((zc_ep + pg) & 7u) == 0u) {
                                sig_v = zc_sig3(s_dseg[si].p, nb) | 1u;
                                if (cc < 8u) s_zc_clean_cnt[pg] = (uint8_t)(cc + 1u);
                            }
                        }
                        descs[si].sig = sig_v;
#else
                        descs[si].sig = (off != 0xFFFFFFFFu) ? zc_sig3(s_dseg[si].p, nb) : 0u;
#endif
#endif
                        if (off == 0xFFFFFFFFu || (off & 0x80000000u) != 0u) {
#if TOA_WAVE24_DMA_PREFETCH
                            if (si + 2u < seg_n && (s_dseg[si + 2u].off == 0xFFFFFFFFu || (s_dseg[si + 2u].off & 0x80000000u) != 0u))
                                __builtin_prefetch(s_dseg[si + 2u].p, 0, 0);
#endif
                            dma_memcpy_fast(dst, s_dseg[si].p, nb);
                            dst += nb;
                        }
                    }
                    gfx_ring_commit(next_wr);
                    s_dma_calls++; s_dma_bytes += pkt_b; s_dma_zc_bytes += zc_b;
                } else {
                    uint8_t *dst = gfx_ring_reserve((uint32_t)ch, tot_b, &next_wr);
                    for (uint32_t si = 0; si < seg_n; si++) {
                        uint32_t nb = s_dseg[si].nb;
                        dma_memcpy_fast(dst, s_dseg[si].p, nb);
                        dst += nb;
                    }
                    gfx_ring_commit(next_wr);
                    s_dma_calls++; s_dma_bytes += tot_b;
                }
            }
#if TOA_WAVE14_C0_PROF || !TOA_WAVE9_DMA_FAST
            uint64_t _tc1 = sceKernelGetProcessTimeWide();
            s_dma_us_copy += _tc1 - _tc0;
            s_us_dma += _tc1 - _tdma0;
#else
            s_us_dma += sceKernelGetProcessTimeWide() - _tdma0;
#endif
            hle_where = _wk_dma;
            return;
        }
        hle_where = _wk_dma;
        s_dma_ovf++;
    }
#endif
    uint32_t retstk[2]; int asp = 0, end = 0, guard = 0;
    while (!end && guard++ < 100000) {
        const uint8_t *tp = gfx_ptr(tadr);
        if (!tp) break;
        uint64_t tag; memcpy(&tag, tp, 8);
        uint32_t n = (uint32_t)(tag & 0xFFFFu), id = (uint32_t)((tag >> 28) & 7u);
        uint32_t addr = (uint32_t)(tag >> 32), data, cur = tadr;
        switch (id) {
        case 0: data = addr; end = 1; break;
        case 1: data = tadr + 16; tadr = data + 16 * n; break;
        case 2: data = tadr + 16; tadr = addr; break;
        case 3: case 4: data = addr; tadr += 16; break;
        case 5: data = tadr + 16; if (asp < 2) retstk[asp++] = data + 16 * n; tadr = addr; break;
        case 6: data = tadr + 16; if (asp) tadr = retstk[--asp]; else end = 1; break;
        default: data = tadr + 16; end = 1; break;
        }
        if ((chcr & 0x40u) && ch == 1) {
            const uint8_t *t2 = gfx_ptr(cur);
            if (t2) { buf_ensure(nw + 2); memcpy(g_buf + nw, t2 + 8, 8); nw += 2; }
        }
        if (n) {
            const uint8_t *dp = gfx_ptr(data);
            if (dp) { buf_ensure(nw + n * 4); memcpy(g_buf + nw, dp, n * 16); nw += n * 4; }
        }
        if (((tag >> 31) & 1u) && (chcr & 0x80u)) end = 1;
    }
    if (!nw) return;
#ifndef HLE_HOST
    if (s_ring_buf) { if (ch == 1 || ch == 2) gfx_ring_push((uint32_t)ch, g_buf, (uint32_t)(nw * 4u)); s_us_dma += sceKernelGetProcessTimeWide() - _tdma0; return; }
#endif
    if (ch == 2) parse_gif((const uint8_t *)g_buf, (uint32_t)(nw / 4));
    else if (ch == 1) parse_vif1(g_buf, (uint32_t)nw);
}

void toa_gfx_summary(void) {
    printf("TOA_GFX: frames=%d dpsm_mask=0x%x tpsm_mask=0x%x cpsm_mask=0x%x\n",
        g_frame_no, g_seen_dpsm, g_seen_tpsm, g_seen_cpsm);
    fflush(stdout);
}
