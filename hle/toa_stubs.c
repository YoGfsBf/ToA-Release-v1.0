#include <stdint.h>
#include <string.h>
#include <stdio.h>
#include <math.h>
#ifdef __ARM_NEON
#include <arm_neon.h>
#endif
#include "r5900_rt.h"
#include "toa_lang.h"
#include "toa_es_remap.h"
#include "toa_it_remap.h"
extern void hle_logf(const char *fmt, ...);

struct { uint32_t a; rc_fn f; } hle_extra_fns[1] = {{0, 0}};
int hle_n_extra_fns = 0;

const int hle_pz_nguest = 0;
const uint32_t hle_pz_gaddr[1] = {0};
const uint32_t hle_pz_gflags[1] = {0};
const char *const hle_pz_gname[1] = {""};
const int32_t hle_pz_gov[1] = {-1};

int vita_gx_arena_mb = 4;
int vita_gxdbg = 0;
int vita_msaa = 0;
int vita_screen_gxv = 0;
int vita_shot_every = 0;
int vita_shot_max = 0;
int vita_show_fps = 1;
int vita_w3d_audit = 0;
int vita_w3d_mirror = 0;

#ifdef HLE_HOST
extern uint64_t hle_frame;
uint16_t hle_dev_pad(uint8_t st[4]) {
    (void)st;
    /* Press Cross (0x4000) after Title Screen settles (frame 1210, 1270, 1340) */
    if ((hle_frame >= 1210 && hle_frame <= 1222) ||
        (hle_frame >= 1270 && hle_frame <= 1282) ||
        (hle_frame >= 1340 && hle_frame <= 1352) || (hle_frame >= 1450 && (hle_frame % 90) < 10)) return 0x4000u;
    return 0;
}
#endif

/* Auto-registered MWo3 overlays (btl=1, skit=2, field=3, sfd=4) at 0x0064b880..0x006e0000 */
extern rc_fn ov1_rc_lookup(uint32_t);
extern rc_fn ov2_rc_lookup(uint32_t);
extern rc_fn ov3_rc_lookup(uint32_t);
extern rc_fn ov4_rc_lookup(uint32_t);
void toa_overlay_init_if_needed(void)
{
    if (!rc_overlay_lo) {
        rc_overlay_lookup[1] = ov1_rc_lookup;
        rc_overlay_lookup[2] = ov2_rc_lookup;
        rc_overlay_lookup[3] = ov3_rc_lookup;
        rc_overlay_lookup[4] = ov4_rc_lookup;
        rc_overlay_lo = 0x0064b880u;
        rc_overlay_hi = 0x006e0000u;
    }
}

/* Missing mid-function entry 0x00100230 (__gedf2: double >= compare) called by ov1 (Fang Blade) */
extern void fn_00117530(R5900Ctx *c);
void toa_fn_00100230(R5900Ctx *c)
{
    c->r[29].d[0] = SX32((uint32_t)c->r[29].d[0] + (uint32_t)-16);
    rt_sd(c, (uint32_t)(c->r[29].d[0] + 0), c->r[31].d[0]);
    c->r[31].d[0] = 0x00100240ull; fn_00117530(c);
    c->r[31].d[0] = rt_ld(c, (uint32_t)(c->r[29].d[0] + 0));
    c->r[2].d[0] = ((int64_t)c->r[2].d[0] < (int64_t)0ull);
    c->r[2].d[0] = (c->r[2].d[0] ^ 0x1ull);
    c->r[29].d[0] = SX32((uint32_t)c->r[29].d[0] + (uint32_t)16);
}

/* Pass 4D/4E/4F: Native ARM C hooks for Namco LZSS decompressor (fn_00335100 dispatcher +
 * Mode 1 fn_00335560 & Mode 3 fn_003351e0). Wrapping fn_00335100 catches all cross-.o callers
 * (fn_00335560/fn_003351e0 are called intra-.o from 0x00335170/0x0033518C). */
extern void __real_fn_00335100(R5900Ctx *c);
extern void __real_fn_00335560(R5900Ctx *c);
extern void __real_fn_003351e0(R5900Ctx *c);
static uint8_t s_lzss_init[4079];
static uint8_t s_lzss_ring[4096];
static int s_lzss_init_ready = 0;

static void lzss_init_table(void)
{
    if (s_lzss_init_ready) return;
    memset(s_lzss_init, 0, sizeof(s_lzss_init));
    for (uint32_t i = 0; i < 256u; i++) {
        uint8_t *p = s_lzss_init + i * 8u;
        p[0] = (uint8_t)i; p[1] = 0;
        p[2] = (uint8_t)i; p[3] = 0;
        p[4] = (uint8_t)i; p[5] = 0;
        p[6] = (uint8_t)i; p[7] = 0;
    }
    for (uint32_t i = 0; i < 256u; i++) {
        uint8_t *p = s_lzss_init + 2048u + i * 7u;
        p[0] = (uint8_t)i; p[1] = 0xFFu;
        p[2] = (uint8_t)i; p[3] = 0xFFu;
        p[4] = (uint8_t)i; p[5] = 0xFFu;
        p[6] = (uint8_t)i;
    }
    s_lzss_init_ready = 1;
}

static inline uint8_t *lzss_guest_ptr(R5900Ctx *c, uint32_t va, uint32_t min_len)
{
    if (!c->ram) return NULL;
    if ((va & 0xFFFFC000u) == 0x70000000u) {
        uint32_t off = va & 0x3FFFu;
        return (off + min_len <= 0x4000u) ? (c->ram + off) : NULL;
    }
    uint32_t off = va & 0x1FFFFFFFu;
    return (off <= c->ram_mask && (uint64_t)off + min_len <= (uint64_t)c->ram_mask + 1ull) ? (c->ram + off) : NULL;
}

static void lzss_mode1_run(uint8_t *dst, const uint8_t *src, const uint8_t *src_end, uint8_t *ring)
{
    lzss_init_table();
    memcpy(ring, s_lzss_init, 4078u);
    uint32_t r = 0x0FEEu;
    uint32_t flags = 0u;
    while (src < src_end) {
        flags >>= 1;
        if (!(flags & 0x100u)) {
            flags = (uint32_t)(*src++) | 0xFF00u;
            if (src >= src_end) break;
        }
        if (flags & 1u) {
            uint8_t b = *src++;
            ring[r] = b;
            r = (r + 1u) & 0xFFFu;
            *dst++ = b;
        } else {
            uint32_t b0 = src[0];
            uint32_t b1 = src[1];
            src += 2;
            uint32_t pos = b0 | ((b1 & 0xF0u) << 4);
            uint32_t len = (b1 & 0x0Fu) + 3u;
            for (uint32_t k = 0; k < len; k++) {
                uint8_t b = ring[(pos + k) & 0xFFFu];
                ring[r] = b;
                r = (r + 1u) & 0xFFFu;
                *dst++ = b;
            }
        }
    }
}

static void lzss_mode3_run(uint8_t *dst, const uint8_t *src, const uint8_t *src_end, uint8_t *ring)
{
    lzss_init_table();
    memcpy(ring, s_lzss_init, 4079u);
    uint32_t r = 0x0FEFu;
    uint32_t flags = 0u;
    while (src < src_end) {
        flags >>= 1;
        if (!(flags & 0x100u)) {
            flags = (uint32_t)(*src++) | 0xFF00u;
            if (src >= src_end) break;
        }
        if (flags & 1u) {
            uint8_t b = *src++;
            ring[r] = b;
            r = (r + 1u) & 0xFFFu;
            *dst++ = b;
        } else {
            uint32_t b0 = src[0];
            uint32_t b1 = src[1];
            src += 2;
            uint32_t pos = b0 | ((b1 & 0xF0u) << 4);
            uint32_t t3  = (b1 & 0x0Fu) + 2u;
            if (t3 < 17u) {
                uint32_t len = t3 + 1u;
                for (uint32_t k = 0; k < len; k++) {
                    uint8_t b = ring[(pos + k) & 0xFFFu];
                    ring[r] = b;
                    r = (r + 1u) & 0xFFFu;
                    *dst++ = b;
                }
            } else {
                uint8_t b;
                uint32_t count;
                if (pos < 0x100u) {
                    b = *src++;
                    count = pos + 19u;
                } else {
                    b = (uint8_t)(pos & 0xFFu);
                    count = (pos >> 8) + 3u;
                }
                for (uint32_t k = 0; k < count; k++) {
                    ring[r] = b;
                    r = (r + 1u) & 0xFFFu;
                    *dst++ = b;
                }
            }
        }
    }
}

void __wrap_fn_00335100(R5900Ctx *c)
{
    uint32_t dst_va = (uint32_t)c->r[4].d[0];
    uint32_t src_va = (uint32_t)c->r[5].d[0];
    const uint8_t *hdr = lzss_guest_ptr(c, src_va, 9u);
    if (!hdr) {
        __real_fn_00335100(c);
        return;
    }
    uint32_t mode = hdr[0];
    if (mode != 0u && mode != 1u && mode != 3u) {
        c->r[2].d[0] = (uint64_t)(int64_t)-1;
        return;
    }
    uint32_t comp_size = (uint32_t)hdr[1] | ((uint32_t)hdr[2] << 8) |
                         ((uint32_t)hdr[3] << 16) | ((uint32_t)hdr[4] << 24);
    uint32_t uncomp_size = (uint32_t)hdr[5] | ((uint32_t)hdr[6] << 8) |
                           ((uint32_t)hdr[7] << 16) | ((uint32_t)hdr[8] << 24);
    if (comp_size > 0x02000000u || uncomp_size > 0x02000000u) {
        __real_fn_00335100(c);
        return;
    }
    const uint8_t *src = lzss_guest_ptr(c, src_va, 9u + comp_size);
    uint32_t dst_need = uncomp_size ? uncomp_size : (mode == 0u ? comp_size : 1u);
    uint8_t *dst = lzss_guest_ptr(c, dst_va, dst_need);
    if (!src || !dst) {
        __real_fn_00335100(c);
        return;
    }
    const uint8_t *data = src + 9u;
    if (mode == 0u) {
        memmove(dst, data, comp_size);
    } else if (mode == 1u) {
        lzss_mode1_run(dst, data, data + comp_size, s_lzss_ring);
    } else {
        lzss_mode3_run(dst, data, data + comp_size, s_lzss_ring);
    }
    c->r[2].d[0] = 0ull;
}

void __wrap_fn_00335560(R5900Ctx *c)
{
    uint32_t dst_va  = (uint32_t)c->r[4].d[0];
    uint32_t src_va  = (uint32_t)c->r[5].d[0];
    uint32_t end_va  = (uint32_t)c->r[6].d[0];
    uint32_t ring_va = (uint32_t)c->r[7].d[0];
    uint32_t src_len = (end_va >= src_va) ? (end_va - src_va) : 0u;
    uint8_t *dst  = lzss_guest_ptr(c, dst_va, 1u);
    uint8_t *src  = lzss_guest_ptr(c, src_va, src_len);
    uint8_t *ring = lzss_guest_ptr(c, ring_va, 4096u);
    if (!dst || !src || !ring || end_va < src_va) {
        __real_fn_00335560(c);
        return;
    }
    lzss_mode1_run(dst, src, src + src_len, ring);
}

void __wrap_fn_003351e0(R5900Ctx *c)
{
    uint32_t dst_va  = (uint32_t)c->r[4].d[0];
    uint32_t src_va  = (uint32_t)c->r[5].d[0];
    uint32_t end_va  = (uint32_t)c->r[6].d[0];
    uint32_t ring_va = (uint32_t)c->r[7].d[0];
    uint32_t src_len = (end_va >= src_va) ? (end_va - src_va) : 0u;
    uint8_t *dst  = lzss_guest_ptr(c, dst_va, 1u);
    uint8_t *src  = lzss_guest_ptr(c, src_va, src_len);
    uint8_t *ring = lzss_guest_ptr(c, ring_va, 4096u);
    if (!dst || !src || !ring || end_va < src_va) {
        __real_fn_003351e0(c);
        return;
    }
    lzss_mode3_run(dst, src, src + src_len, ring);
}

/* Pass 4D: Native ARM C hook for SkCheckHeap (fn_0032afe0, ~10-13% of Overworld CPU).
 * Retail-left-in heap validator that walks hd->allocated purely for debug asserts,
 * then walks hd->free to sum (cell->size - 16) into $v0. Skip the O(N) allocated-list
 * assert walk and compute the exact $v0 free-byte total directly in ARM C. */
extern void __real_fn_0032afe0(R5900Ctx *c);
void __wrap_fn_0032afe0(R5900Ctx *c)
{
    uint32_t gp = (uint32_t)c->r[28].d[0];
    int32_t heap = (int32_t)c->r[4].d[0];
    uint32_t rmask = c->ram_mask;
    if (!c->ram || gp < 21728u || gp > rmask) {
        __real_fn_0032afe0(c);
        return;
    }
    uint32_t heap_arr  = rt_lw(c, gp - 21728u);
    int32_t  num_heaps = (int32_t)rt_lw(c, gp - 21724u);
    if (!heap_arr || heap < 0 || heap >= num_heaps) {
        c->r[2].d[0] = (uint64_t)(int64_t)-1;
        return;
    }
    uint32_t hd = heap_arr + (uint32_t)heap * 12u;
    int32_t hd_size = (int32_t)rt_lw(c, hd);
    if (hd_size < 0) {
        c->r[2].d[0] = (uint64_t)(int64_t)-1;
        return;
    }
    uint32_t cell = rt_lw(c, hd + 4u); /* hd->free */
    uint32_t free_sum = 0u;
    uint32_t guard = 0u;
    while (cell) {
        if (++guard > 65536u || cell > rmask - 16u || (cell & 15u)) {
            __real_fn_0032afe0(c);
            return;
        }
        uint32_t sz = rt_lw(c, cell + 8u);
        free_sum += sz - 16u;
        cell = rt_lw(c, cell + 4u);
    }
    c->r[2].d[0] = (uint64_t)(int64_t)(int32_t)free_sum;
}

/* Battle FPS Phase 2: PS2 EE D-cache flush/invalidate loops (SyncDCache/InvalidDCache).
 * Each call iterated 64x executing 128 rt_fatal("mfc0") calls (~3.5% Core 0 in battle).
 * Guest EE RAM on Vita is coherent normal ARM memory, so both are exact no-ops. */
void __wrap_fn_00103830(R5900Ctx *c) { (void)c; }
void __wrap_fn_001036f0(R5900Ctx *c) { (void)c; }

/* Battle FPS Phase 2: Native ARM VFPv3 wrappers for PS2 EE libgcc fp-bit.c soft-double
 * routines in main_004.c (~10%+ of Core 0 in spell-heavy battles). Calling convention
 * verified from fn_00117090 (__muldf3): double args in r[4].d[0]/r[5].d[0], float in
 * fpr[12].f, return in r[2].d[0]. */
void __wrap_fn_00116fd0(R5900Ctx *c) /* __adddf3 */
{
    double a, b, r;
    memcpy(&a, &c->r[4].d[0], 8);
    memcpy(&b, &c->r[5].d[0], 8);
    r = a + b;
    memcpy(&c->r[2].d[0], &r, 8);
}

void __wrap_fn_00117028(R5900Ctx *c) /* __subdf3 */
{
    double a, b, r;
    memcpy(&a, &c->r[4].d[0], 8);
    memcpy(&b, &c->r[5].d[0], 8);
    r = a - b;
    memcpy(&c->r[2].d[0], &r, 8);
}

void __wrap_fn_001172e0(R5900Ctx *c) /* __divdf3 */
{
    double a, b, r;
    memcpy(&a, &c->r[4].d[0], 8);
    memcpy(&b, &c->r[5].d[0], 8);
    r = a / b;
    memcpy(&c->r[2].d[0], &r, 8);
}

void __wrap_fn_00117530(R5900Ctx *c) /* __cmpdf2 */
{
    double a, b;
    memcpy(&a, &c->r[4].d[0], 8);
    memcpy(&b, &c->r[5].d[0], 8);
    int32_t r = (a < b) ? -1 : (a == b) ? 0 : 1; /* NaN -> +1, matches fn_00117430 */
    c->r[2].d[0] = (uint64_t)(int64_t)r;
}

void __wrap_fn_00117580(R5900Ctx *c) /* __floatsidf */
{
    double r = (double)(int32_t)c->r[4].d[0];
    memcpy(&c->r[2].d[0], &r, 8);
}

void __wrap_fn_00117630(R5900Ctx *c) /* __fixdfsi */
{
    double a;
    memcpy(&a, &c->r[4].d[0], 8);
    int32_t r = isnan(a) ? 0 : (a >= 2147483647.0) ? INT32_MAX : (a <= -2147483648.0) ? INT32_MIN : (int32_t)a;
    c->r[2].d[0] = (uint64_t)(int64_t)r;
}

void __wrap_fn_00117758(R5900Ctx *c) /* __fixunsdfsi */
{
    double a;
    memcpy(&a, &c->r[4].d[0], 8);
    uint32_t r = (!(a > 0.0)) ? 0u : (a >= 4294967295.0) ? 0xFFFFFFFFu : (uint32_t)a;
    c->r[2].d[0] = (uint64_t)(int64_t)(int32_t)r;
}

void __wrap_fn_00116b78(R5900Ctx *c) /* __extendsfdf2 */
{
    double r = (double)c->fpr[12].f;
    memcpy(&c->r[2].d[0], &r, 8);
}

void __wrap_fn_00116bb8(R5900Ctx *c) /* __fixunssfsi */
{
    float a = c->fpr[12].f;
    uint32_t r = (!(a > 0.0f)) ? 0u : (a >= 4294967295.0f) ? 0xFFFFFFFFu : (uint32_t)a;
    c->r[2].d[0] = (uint64_t)(int64_t)(int32_t)r;
}

/* Batch 3C: Core 0 EE native ARM wrappers for top profiled hotspots in rc_log_latest.txt.
 * 1) Inner/unrolled EE D-cache flush/invalidate loops (coherent ARM RAM -> exact no-ops):
 *    - fn_00103840 (SyncDCache inner loop, ~3.8% Core 0)
 *    - fn_00103700 (InvalidDCache inner loop, ~0.9% Core 0)
 *    - fn_001063b0 / fn_00106404 (FlushCache / 512B DHWBIN loop, ~3.5-7.6% Core 0, 38 sites)
 * 2) Standard C memory/string routines (1286 total call sites, ~15-20% Core 0):
 *    - fn_00281d28 (memcpy, 206 sites), fn_00281dd8 (memmove, 7 sites),
 *    - fn_00281ee0 (memset, 415 sites), fn_00281c90 (memcmp, 26 sites),
 *    - fn_00284cc8 (strcmp, 534 sites), fn_00284e10 (strcpy, 98 sites). */
void __wrap_fn_00103840(R5900Ctx *c) { (void)c; }
void __wrap_fn_00103700(R5900Ctx *c) { (void)c; }
void __wrap_fn_001063b0(R5900Ctx *c) { (void)c; }
void __wrap_fn_00106404(R5900Ctx *c) { (void)c; }

static inline uint8_t *ee_ram_ptr(R5900Ctx *c, uint32_t va, uint32_t len)
{
    if (!c->ram || (va & 0xDE000000u) != 0u) return NULL;
    uint32_t off = va & 0x01FFFFFFu;
    uint64_t lim = (uint64_t)c->ram_mask + 1ull;
    if ((uint64_t)off + (uint64_t)len > lim) return NULL;
    return c->ram + off;
}

extern void __real_fn_00281d28(R5900Ctx *c);
void __wrap_fn_00281d28(R5900Ctx *c) /* memcpy(a0=dst, a1=src, a2=len) -> v0=dst */
{
    uint32_t dst_va = (uint32_t)c->r[4].d[0];
    uint32_t src_va = (uint32_t)c->r[5].d[0];
    uint32_t len    = (uint32_t)c->r[6].d[0];
    if (len == 0u) { c->r[2].d[0] = (uint64_t)(int64_t)(int32_t)dst_va; return; }
    uint8_t *dst = ee_ram_ptr(c, dst_va, len);
    const uint8_t *src = ee_ram_ptr(c, src_va, len);
    if (!dst || !src) { __real_fn_00281d28(c); return; }
    if (dst + len <= src || src + len <= dst) memcpy(dst, src, len);
    else memmove(dst, src, len);
    c->r[2].d[0] = (uint64_t)(int64_t)(int32_t)dst_va;
}

extern void __real_fn_00281dd8(R5900Ctx *c);
void __wrap_fn_00281dd8(R5900Ctx *c) /* memmove(a0=dst, a1=src, a2=len) -> v0=dst */
{
    uint32_t dst_va = (uint32_t)c->r[4].d[0];
    uint32_t src_va = (uint32_t)c->r[5].d[0];
    uint32_t len    = (uint32_t)c->r[6].d[0];
    if (len == 0u) { c->r[2].d[0] = (uint64_t)(int64_t)(int32_t)dst_va; return; }
    uint8_t *dst = ee_ram_ptr(c, dst_va, len);
    const uint8_t *src = ee_ram_ptr(c, src_va, len);
    if (!dst || !src) { __real_fn_00281dd8(c); return; }
    memmove(dst, src, len);
    c->r[2].d[0] = (uint64_t)(int64_t)(int32_t)dst_va;
}

extern void __real_fn_00281ee0(R5900Ctx *c);
void __wrap_fn_00281ee0(R5900Ctx *c) /* memset(a0=dst, a1=val, a2=len) -> v0=dst */
{
    uint32_t dst_va = (uint32_t)c->r[4].d[0];
    int      val    = (int)(c->r[5].d[0] & 0xFFu);
    uint32_t len    = (uint32_t)c->r[6].d[0];
    if (len == 0u) { c->r[2].d[0] = (uint64_t)(int64_t)(int32_t)dst_va; return; }
    uint8_t *dst = ee_ram_ptr(c, dst_va, len);
    if (!dst) { __real_fn_00281ee0(c); return; }
    memset(dst, val, len);
    c->r[2].d[0] = (uint64_t)(int64_t)(int32_t)dst_va;
}

extern void __real_fn_00281c90(R5900Ctx *c);
void __wrap_fn_00281c90(R5900Ctx *c) /* memcmp(a0=s1, a1=s2, a2=len) -> v0=diff */
{
    uint32_t s1_va = (uint32_t)c->r[4].d[0];
    uint32_t s2_va = (uint32_t)c->r[5].d[0];
    uint32_t len   = (uint32_t)c->r[6].d[0];
    if (len == 0u) { c->r[2].d[0] = 0ull; return; }
    const uint8_t *s1 = ee_ram_ptr(c, s1_va, len);
    const uint8_t *s2 = ee_ram_ptr(c, s2_va, len);
    if (!s1 || !s2) { __real_fn_00281c90(c); return; }
    int r = memcmp(s1, s2, len);
    c->r[2].d[0] = (uint64_t)(int64_t)(int32_t)r;
}

#ifndef TOA_SPANISH_FULL_REMAP
#define TOA_SPANISH_FULL_REMAP 1 /* Remap 152 ELF + 68 BTL-overlay relocated US->ES string pointers when Spanish ELF/OVL is loaded */
#endif
#ifndef TOA_ITALIAN_FULL_REMAP
#define TOA_ITALIAN_FULL_REMAP 1 /* Remap 172 ELF + 49 BTL-overlay relocated US->IT string pointers when Italian ELF/OVL is loaded */
#endif

#if TOA_SPANISH_FULL_REMAP || TOA_ITALIAN_FULL_REMAP
static int s_es_remap_depth = 0;

static inline uint32_t toa_es_bsearch(const ToaEsStrPair *tbl, int n, uint32_t va)
{
    int lo = 0, hi = n - 1;
    while (lo <= hi) {
        int mid = (lo + hi) >> 1;
        uint32_t k = tbl[mid].us_va;
        if (k == va) return tbl[mid].es_va;
        if (k < va) lo = mid + 1;
        else hi = mid - 1;
    }
    return va;
}

static inline uint32_t toa_it_bsearch(const ToaItPtrPair *tbl, int n, uint32_t va)
{
    int lo = 0, hi = n - 1;
    while (lo <= hi) {
        int mid = (lo + hi) >> 1;
        uint32_t k = tbl[mid].us_va;
        if (k == va) return tbl[mid].it_va;
        if (k < va) lo = mid + 1;
        else hi = mid - 1;
    }
    return va;
}

static inline uint32_t toa_es_remap_ptr(const R5900Ctx *c, uint32_t va)
{
    if (s_es_remap_depth > 0) return va;
#if TOA_SPANISH_FULL_REMAP
    if (toa_lang_is_es_font()) {
        if (va >= 0x00530000u && va < 0x005D7800u && toa_lang_es_elf_loaded()) {
            return toa_es_bsearch(s_es_elf_str_map, TOA_ES_ELF_STR_COUNT, va);
        }
        if (va >= 0x006C0000u && va < 0x006D0000u) {
            /* Verify Spanish OV_PDVD_BTL_US.OVL is resident (VA 0x0064D9A8 opcode == ori/13 vs US addiu/9) */
            uint32_t sig;
            memcpy(&sig, c->ram + (0x0064D9A8u & c->ram_mask), 4u);
            if ((sig >> 26) == 13u) {
                return toa_es_bsearch(s_es_btl_str_map, TOA_ES_BTL_STR_COUNT, va);
            }
        }
        return va;
    }
#endif
#if TOA_ITALIAN_FULL_REMAP
    if (toa_lang_is_it_font()) {
        if (va >= 0x00530000u && va < 0x005D7800u && toa_lang_it_elf_loaded()) {
            return toa_it_bsearch(s_it_elf_str_map, (int)(sizeof(s_it_elf_str_map) / sizeof(s_it_elf_str_map[0])), va);
        }
        if (va >= 0x006C0000u && va < 0x006D0000u) {
            /* Verify Italian OV_PDVD_BTL_US.OVL is resident (VA 0x0064D9A8 == 0x248464F0) */
            uint32_t sig;
            memcpy(&sig, c->ram + (TOA_IT_BTL_SIG_VA & c->ram_mask), 4u);
            if (sig == TOA_IT_BTL_SIG_VAL) {
                return toa_it_bsearch(s_it_btl_str_map, (int)(sizeof(s_it_btl_str_map) / sizeof(s_it_btl_str_map[0])), va);
            }
        }
    }
#endif
    return va;
}
#else
static inline uint32_t toa_es_remap_ptr(const R5900Ctx *c, uint32_t va) { (void)c; return va; }
#endif

extern void __real_fn_00284cc8(R5900Ctx *c);
void __wrap_fn_00284cc8(R5900Ctx *c) /* strcmp(a0=s1, a1=s2) -> v0=diff */
{
    uint32_t s1_va = toa_es_remap_ptr(c, (uint32_t)c->r[4].d[0]);
    uint32_t s2_va = toa_es_remap_ptr(c, (uint32_t)c->r[5].d[0]);
    const uint8_t *s1 = ee_ram_ptr(c, s1_va, 1u);
    const uint8_t *s2 = ee_ram_ptr(c, s2_va, 1u);
    if (!s1 || !s2) { __real_fn_00284cc8(c); return; }
    const uint8_t *ram_end = c->ram + ((size_t)c->ram_mask + 1u);
    while (s1 < ram_end && s2 < ram_end) {
        uint8_t c1 = *s1++, c2 = *s2++;
        if (c1 != c2 || c1 == 0u) {
            c->r[2].d[0] = (uint64_t)(int64_t)((int32_t)c1 - (int32_t)c2);
            return;
        }
    }
    __real_fn_00284cc8(c);
}

extern void __real_fn_00284e10(R5900Ctx *c);
void __wrap_fn_00284e10(R5900Ctx *c) /* strcpy(a0=dst, a1=src) -> v0=dst */
{
    uint32_t dst_va = (uint32_t)c->r[4].d[0];
    uint32_t src_va = toa_es_remap_ptr(c, (uint32_t)c->r[5].d[0]);
    uint8_t *dst = ee_ram_ptr(c, dst_va, 1u);
    const uint8_t *src = ee_ram_ptr(c, src_va, 1u);
    if (!dst || !src) { __real_fn_00284e10(c); return; }
    const uint8_t *ram_end = c->ram + ((size_t)c->ram_mask + 1u);
    size_t max_src = (size_t)(ram_end - src);
    size_t max_dst = (size_t)(ram_end - dst);
    const uint8_t *nul = (const uint8_t *)memchr(src, 0, max_src);
    if (!nul) { __real_fn_00284e10(c); return; }
    size_t n = (size_t)(nul - src) + 1u;
    if (n > max_dst) { __real_fn_00284e10(c); return; }
    memmove(dst, src, n);
    c->r[2].d[0] = (uint64_t)(int64_t)(int32_t)dst_va;
}

#ifndef TOA_WAVE23_WRAP_STRLEN
#define TOA_WAVE23_WRAP_STRLEN 1 /* Native C strlen for fn_00284f28 (156 sites; eliminates 3.5-7.1% Core 0 fn_0028503c tail) */
#endif
extern void __real_fn_00284f28(R5900Ctx *c);
void __wrap_fn_00284f28(R5900Ctx *c) /* strlen(a0=s) -> v0=len */
{
#if TOA_WAVE23_WRAP_STRLEN
    uint32_t src_va = toa_es_remap_ptr(c, (uint32_t)c->r[4].d[0]);
    const uint8_t *src = ee_ram_ptr(c, src_va, 1u);
    if (!src) { __real_fn_00284f28(c); return; }
    const uint8_t *ram_end = c->ram + ((size_t)c->ram_mask + 1u);
    size_t max_src = (size_t)(ram_end - src);
    const uint8_t *nul = (const uint8_t *)memchr(src, 0, max_src);
    if (!nul) { __real_fn_00284f28(c); return; }
    c->r[2].d[0] = (uint64_t)(uint32_t)(nul - src);
#else
    __real_fn_00284f28(c);
#endif
}

/* Batch 4A: Field dt 60 FPS (SLUS-21386 fn_0032e140)
 * fn_0032e140 computes g_sys->dt (+0x6C) from g_sys->base_fps (+0x64) and
 * g_sys->frame_skip (+0x68), then calls SetFrameInterval(frame_skip + 1)
 * (0x001A60A8 -> *(uint8_t*)0x005D650C).
 * When g_toa_60fps_field is enabled and the game requests frame_skip == 1
 * (30 FPS field/town), override frame_skip to 0 so dt=1/60 and VBlank
 * divider=1 stay in sync. Remember the original request so live overlay
 * toggling takes effect immediately without leaving the current room. */
#ifndef TOA_60FPS_ADAPTIVE
#define TOA_60FPS_ADAPTIVE 1
#endif
#ifndef TOA_ADAPT60_FIX_ORIG_SKIP
#define TOA_ADAPT60_FIX_ORIG_SKIP 1
#endif

volatile int g_toa_60fps_field = 0;
static uint32_t s_gsys_va = 0u;
static uint8_t  s_orig_frame_skip = 0u;
static int      s_gsys_seen = 0;
static int      s_we_wrote_zero = 0;

static uint8_t  s_adapt_cur_skip = 0u;
static uint32_t s_adapt_frames = 0u;
static uint64_t s_adapt_t0_us = 0ull;
static uint64_t s_adapt_slp0_us = 0ull;
static int      s_adapt_bad = 0;
static int      s_adapt_good = 0;
static uint32_t s_adapt_hb = 0u;

static void toa_set_field_skip_raw(uint8_t target_skip)
{
    extern uint8_t *hle_ram;
    if (!hle_ram || !s_gsys_seen || s_orig_frame_skip != 1u) return;
    uint32_t off = s_gsys_va & 0x01FFFFFFu;
    if (off + 0x70u > 0x02000000u) return;

    float base_fps = 60.0f;
    memcpy(&base_fps, hle_ram + off + 0x64u, sizeof(float));
    if (!(base_fps > 1.0f && base_fps <= 120.0f)) base_fps = 60.0f;

    float new_dt = 1.0f / (base_fps / (float)(target_skip + 1u));
    float new_scale = (60.0f / base_fps) * (float)(target_skip + 1u);
    hle_ram[off + 0x68u] = target_skip;
    memcpy(hle_ram + off + 0x6Cu, &new_dt, sizeof(float));
    memcpy(hle_ram + off + 0x70u, &new_scale, sizeof(float));
    hle_ram[0x005D650Cu] = (uint8_t)(target_skip + 1u);
    s_adapt_cur_skip = target_skip;
#if TOA_ADAPT60_FIX_ORIG_SKIP
    s_we_wrote_zero = (target_skip == 0u) ? 1 : 0;
#endif
}

static void toa_adapt_reset(uint8_t cur_skip)
{
    s_adapt_cur_skip = cur_skip;
    s_adapt_frames = 0u;
    s_adapt_t0_us = 0ull;
    s_adapt_slp0_us = 0ull;
    s_adapt_bad = 0;
    s_adapt_good = 0;
}

extern void __real_fn_0032e140(R5900Ctx *c);
void __wrap_fn_0032e140(R5900Ctx *c)
{
    uint32_t gp = (uint32_t)c->r[28].d[0];
    uint32_t *gsys_ptr = (uint32_t *)ee_ram_ptr(c, gp - 0x54C4u, 4u);
    if (gsys_ptr) {
        uint32_t gsys = *gsys_ptr;
        uint8_t *fs = ee_ram_ptr(c, gsys + 0x68u, 1u);
        if (fs) {
#if TOA_ADAPT60_FIX_ORIG_SKIP
            uint8_t in_fs = *fs;
            uint8_t prev_orig = s_orig_frame_skip;
            uint8_t prev_cur = s_adapt_cur_skip;
            if (in_fs == 1u) {
                int new_area = (!s_gsys_seen || s_gsys_va != gsys || s_orig_frame_skip != 1u);
                s_gsys_va = gsys;
                s_orig_frame_skip = 1u;
                s_gsys_seen = 1;
                if (new_area) {
                    /* Start 30 FPS fields/towns/overworld at skip=1 (100% speed from frame 1)
                       and let ADAPT60 promote 30->60 only if the room sustains <15.5 ms/frame. */
                    toa_adapt_reset(1u);
                }
                if (g_toa_60fps_field) {
                    *fs = s_adapt_cur_skip;
                    s_we_wrote_zero = (s_adapt_cur_skip == 0u) ? 1 : 0;
                } else {
                    s_we_wrote_zero = 0;
                }
            } else if (in_fs == 0u && s_we_wrote_zero && s_gsys_seen && gsys == s_gsys_va && s_orig_frame_skip == 1u) {
                /* Do not clobber s_orig_frame_skip with our own *fs=0 override or reset ADAPT60 counters */
                *fs = g_toa_60fps_field ? s_adapt_cur_skip : 1u;
                s_we_wrote_zero = (*fs == 0u) ? 1 : 0;
            } else {
                s_gsys_va = gsys;
                s_orig_frame_skip = in_fs;
                s_gsys_seen = 1;
                s_we_wrote_zero = 0;
                toa_adapt_reset(in_fs);
            }
            static uint32_t s_cfg_log = 0u;
            if (s_cfg_log < 12u || prev_orig != s_orig_frame_skip || prev_cur != s_adapt_cur_skip || in_fs != *fs) {
                if (s_cfg_log < 40u) {
                    s_cfg_log++;
                    hle_logf("ADAPT60_CFG #%u: gsys=%08x in_fs=%u out_fs=%u orig=%u cur=%u we0=%d en=%d\n",
                        s_cfg_log, gsys, (unsigned)in_fs, (unsigned)*fs,
                        (unsigned)s_orig_frame_skip, (unsigned)s_adapt_cur_skip,
                        s_we_wrote_zero, (int)g_toa_60fps_field);
                }
            }
#else
            s_gsys_va = gsys;
            s_orig_frame_skip = *fs;
            s_gsys_seen = 1;
            if (g_toa_60fps_field && *fs == 1u) {
                *fs = 0u;
                toa_adapt_reset(0u);
            } else {
                toa_adapt_reset(*fs);
            }
#endif
        }
    }
    __real_fn_0032e140(c);
}

void toa_apply_60fps_field_live(void)
{
    uint8_t target_skip = g_toa_60fps_field ? 0u : 1u;
    toa_set_field_skip_raw(target_skip);
    toa_adapt_reset(target_skip);
}

void toa_60fps_adaptive_tick(void)
{
#if TOA_60FPS_ADAPTIVE
    extern double hle_host_seconds(void);
    extern volatile uint64_t vita_pace_slept_us;
    extern volatile int g_vita_turbo;
    if (!g_toa_60fps_field || !s_gsys_seen || s_orig_frame_skip != 1u || g_vita_turbo) {
        s_adapt_frames = 0u;
        s_adapt_t0_us = 0ull;
        return;
    }
    uint64_t now_us = (uint64_t)(hle_host_seconds() * 1e6);
    uint64_t slp_now = vita_pace_slept_us;
    if (s_adapt_t0_us == 0ull) {
        s_adapt_t0_us = now_us;
        s_adapt_slp0_us = slp_now;
        s_adapt_frames = 0u;
        return;
    }
    s_adapt_frames++;
    if (s_adapt_frames < 15u) return;

    uint64_t wall_us = (now_us > s_adapt_t0_us) ? (now_us - s_adapt_t0_us) : 0ull;
    uint64_t slp_us  = (slp_now >= s_adapt_slp0_us) ? (slp_now - s_adapt_slp0_us) : 0ull;
    uint64_t work_us = (wall_us > slp_us) ? ((wall_us - slp_us) / 15ull) : 0ull;
    s_adapt_t0_us = now_us;
    s_adapt_slp0_us = slp_now;
    s_adapt_frames = 0u;

    if (s_adapt_cur_skip == 0u) {
        if (work_us > 18500ull) {
            if (++s_adapt_bad >= 2) {
                toa_set_field_skip_raw(1u);
                s_adapt_bad = 0;
                s_adapt_good = 0;
                hle_logf("ADAPT60: 60->30 (work=%llu us wall=%llu us slp=%llu us)\n",
                    (unsigned long long)work_us, (unsigned long long)(wall_us / 15ull), (unsigned long long)(slp_us / 15ull));
            }
        } else {
            s_adapt_bad = 0;
        }
    } else {
        if (work_us > 0ull && work_us < 15500ull) {
            if (++s_adapt_good >= 2) {
                toa_set_field_skip_raw(0u);
                s_adapt_good = 0;
                s_adapt_bad = 0;
                hle_logf("ADAPT60: 30->60 (work=%llu us wall=%llu us slp=%llu us)\n",
                    (unsigned long long)work_us, (unsigned long long)(wall_us / 15ull), (unsigned long long)(slp_us / 15ull));
            }
        } else {
            s_adapt_good = 0;
        }
    }
    if ((++s_adapt_hb % 8u) == 0u) {
        hle_logf("ADAPT60_HB: skip=%u work=%llu us bad=%d good=%d\n",
            (unsigned)s_adapt_cur_skip, (unsigned long long)work_us, s_adapt_bad, s_adapt_good);
    }
#endif
}

/* Batch 4A fix: Field walk/run animation threshold (SLUS-21386 fn_0021c320).
 * Stock fn_0021c320 compares per-frame velocity magnitude against hardcoded 14.0f
 * (30 FPS). At 60 FPS (dt=1/60, frame_scale=1.0f), per-frame displacement halves,
 * so full stick tilt stays below 14.0f and triggers state 769 (Walk) instead of
 * 770 (Run). Scale the 14.0f threshold by (0.5f * g_sys->frame_scale) -> 7.0f at 60 FPS. */
extern void __real_fn_0021c320(R5900Ctx *c);
extern void fn_002165e0(R5900Ctx *c);
extern void fn_0018f830(R5900Ctx *c);
extern void fn_00116b78(R5900Ctx *c);
extern void fn_0027d530(R5900Ctx *c);
extern void fn_00117700(R5900Ctx *c);
void __wrap_fn_0021c320(R5900Ctx *c)
{
    if (!g_toa_60fps_field) {
        __real_fn_0021c320(c);
        return;
    }
    uint32_t obj_va = (uint32_t)c->r[4].d[0];
    const uint8_t *op = ee_ram_ptr(c, obj_va, 64u);
    if (!op) { __real_fn_0021c320(c); return; }

    uint64_t saved_ra = c->r[31].d[0];
    uint32_t f0;
    memcpy(&f0, op + 0, 4u);
    c->r[4].d[0]  = (uint64_t)(int64_t)(int32_t)f0;
    c->r[31].d[0] = 0x0021c338ull;
    fn_002165e0(c);
    if (c->r[2].d[0] == 0ull) {
        c->r[31].d[0] = saved_ra;
        return;
    }

    op = ee_ram_ptr(c, obj_va, 64u);
    if (!op) { c->r[31].d[0] = saved_ra; return; }
    float v[3];
    memcpy(v, op + 48, 12u);
    float spd = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);

    float fscale = 2.0f;
    uint32_t gsys_va = s_gsys_va;
    if (!gsys_va) {
        uint32_t gp = (uint32_t)c->r[28].d[0];
        const uint8_t *gsys_p = ee_ram_ptr(c, gp - 0x54C4u, 4u);
        if (gsys_p) memcpy(&gsys_va, gsys_p, 4u);
    }
    if (gsys_va) {
        const uint8_t *sc_p = ee_ram_ptr(c, gsys_va + 0x70u, 4u);
        if (sc_p) memcpy(&fscale, sc_p, sizeof(float));
    }
    extern uint8_t *hle_ram;
    uint8_t vdiv = hle_ram ? hle_ram[0x005D650Cu] : 2u;
    float run_thresh = 14.0f;
    if (fscale > 0.25f && fscale <= 2.5f) {
        run_thresh = 14.0f * (0.5f * fscale);
    } else if (vdiv == 1u) {
        run_thresh = 7.0f;
    }

    uint32_t state;
    if (spd < 0.01f)            state = 768u; /* Idle */
    else if (spd < run_thresh)  state = 769u; /* Walk */
    else                        state = 770u; /* Run */

    static uint32_t s_walk_dbg = 0;
    if (spd > 0.1f && s_walk_dbg < 10u) {
        s_walk_dbg++;
        hle_logf("WALK_DBG #%u: spd=%.2f fscale=%.2f thresh=%.2f state=%u vdiv=%u\n",
                 s_walk_dbg, spd, fscale, run_thresh, state, (unsigned)vdiv);
    }

    uint32_t vtbl_va;
    memcpy(&vtbl_va, op + 4, 4u);
    const uint8_t *vp = ee_ram_ptr(c, vtbl_va + 104u, 4u);
    if (vp) {
        uint32_t fn_va;
        memcpy(&fn_va, vp, 4u);
        c->r[4].d[0]  = (uint64_t)(int64_t)(int32_t)obj_va;
        c->r[5].d[0]  = (uint64_t)(int64_t)(int32_t)state;
        c->r[25].d[0] = (uint64_t)(int64_t)(int32_t)fn_va;
        c->r[31].d[0] = 0x0021c3c0ull;
        rc_dispatch(c, fn_va);
    }
    c->r[31].d[0] = saved_ra;
}

/* Core 0 FPS Pass: Native ARM VFP/NEON wrappers for hottest field/battle leaf math
 * (profiled in Tataroo Valley & Fabre Manor via vita_sampler):
 *  - fn_0018baf0 (56 sites): 4x3 VU0 affine matrix multiply (replaces 13 vu0_fmac calls)
 *  - fn_0018bb70 (4 sites):  in-place 4x3 matrix copy / mul (mode 0/1/2)
 *  - fn_0018f830 (60 sites): 3D vector length sqrtf(x^2 + y^2 + z^2)
 *  - fn_0018f860 (2 sites):  2D vector length sqrtf(x^2 + y^2)
 *  - fn_00291e90 (octree):   sphere-sphere overlap test
 *  - fn_00291f10 (octree):   ray-triangle backface dot-product gate
 *  - fn_001c00d0 (19 sites): per-draw texture table lookup (called 2x by fn_00332720) */
static inline void toa_mat43_mul(R5900Ctx *c, uint8_t *dst_b, const uint8_t *a_b, const uint8_t *b_b)
{
    uint32_t w0_a, w0_b;
    memcpy(&w0_a, a_b + 12, 4);
    memcpy(&w0_b, b_b + 12, 4);
    uint32_t flags = w0_a & w0_b;
    float out[16];
#ifdef __ARM_NEON
    float32x4_t b0 = vld1q_f32((const float *)(b_b + 0));
    float32x4_t b1 = vld1q_f32((const float *)(b_b + 16));
    float32x4_t b2 = vld1q_f32((const float *)(b_b + 32));
    float32x4_t b3 = vld1q_f32((const float *)(b_b + 48));
    const float *af = (const float *)a_b;
    float32x4_t r0 = vmlaq_n_f32(vmlaq_n_f32(vmulq_n_f32(b0, af[0]),  b1, af[1]),  b2, af[2]);
    float32x4_t r1 = vmlaq_n_f32(vmlaq_n_f32(vmulq_n_f32(b0, af[4]),  b1, af[5]),  b2, af[6]);
    float32x4_t r2 = vmlaq_n_f32(vmlaq_n_f32(vmulq_n_f32(b0, af[8]),  b1, af[9]),  b2, af[10]);
    float32x4_t r3 = vaddq_f32(vmlaq_n_f32(vmlaq_n_f32(vmulq_n_f32(b0, af[12]), b1, af[13]), b2, af[14]), b3);
    vst1q_f32(out + 0,  r0);
    vst1q_f32(out + 4,  r1);
    vst1q_f32(out + 8,  r2);
    vst1q_f32(out + 12, r3);
#else
    float a[16], b[16];
    memcpy(a, a_b, 64);
    memcpy(b, b_b, 64);
    for (int row = 0; row < 3; row++) {
        float ax = a[row * 4 + 0], ay = a[row * 4 + 1], az = a[row * 4 + 2];
        out[row * 4 + 0] = b[0] * ax + b[4] * ay + b[8]  * az;
        out[row * 4 + 1] = b[1] * ax + b[5] * ay + b[9]  * az;
        out[row * 4 + 2] = b[2] * ax + b[6] * ay + b[10] * az;
    }
    {
        float ax = a[12], ay = a[13], az = a[14];
        out[12] = b[0] * ax + b[4] * ay + b[8]  * az + b[12];
        out[13] = b[1] * ax + b[5] * ay + b[9]  * az + b[13];
        out[14] = b[2] * ax + b[6] * ay + b[10] * az + b[14];
    }
#endif
    memcpy(&out[3],  &flags, 4);
    memcpy(&out[7],  &c->vu0.vf[10].w[3], 4);
    memcpy(&out[11], &c->vu0.vf[11].w[3], 4);
    memcpy(&out[15], &c->vu0.vf[12].w[3], 4);
    memcpy(dst_b, out, 64);
}

extern void __real_fn_0018baf0(R5900Ctx *c);
void __wrap_fn_0018baf0(R5900Ctx *c)
{
    uint32_t dst_va = (uint32_t)c->r[4].d[0];
    uint32_t a_va   = (uint32_t)c->r[5].d[0];
    uint32_t b_va   = (uint32_t)c->r[6].d[0];
    uint8_t *dst = ee_ram_ptr(c, dst_va & ~15u, 64u);
    const uint8_t *a = ee_ram_ptr(c, a_va & ~15u, 64u);
    const uint8_t *b = ee_ram_ptr(c, b_va & ~15u, 64u);
    if (!dst || !a || !b || ((dst_va | a_va | b_va) & 15u) != 0u) {
        __real_fn_0018baf0(c);
        return;
    }
    toa_mat43_mul(c, dst, a, b);
    c->r[2].d[0] = (uint64_t)(int64_t)(int32_t)dst_va;
}

extern void __real_fn_0018bb70(R5900Ctx *c);
void __wrap_fn_0018bb70(R5900Ctx *c)
{
    uint32_t dst_va = (uint32_t)c->r[4].d[0];
    uint32_t src_va = (uint32_t)c->r[5].d[0];
    uint32_t mode   = (uint32_t)c->r[6].d[0];
    if (mode > 2u || ((dst_va | src_va) & 15u) != 0u) {
        __real_fn_0018bb70(c);
        return;
    }
    uint8_t *dst = ee_ram_ptr(c, dst_va, 64u);
    const uint8_t *src = ee_ram_ptr(c, src_va, 64u);
    if (!dst || !src) {
        __real_fn_0018bb70(c);
        return;
    }
    if (mode == 0u) memmove(dst, src, 64u);
    else if (mode == 1u) toa_mat43_mul(c, dst, src, dst);
    else toa_mat43_mul(c, dst, dst, src);
    c->r[2].d[0] = (uint64_t)(int64_t)(int32_t)dst_va;
}

extern void __real_fn_0018f830(R5900Ctx *c);
void __wrap_fn_0018f830(R5900Ctx *c)
{
    uint32_t va = (uint32_t)c->r[4].d[0];
    const uint8_t *p = ee_ram_ptr(c, va, 12u);
    if (!p) { __real_fn_0018f830(c); return; }
    float v[3];
    memcpy(v, p, 12u);
    c->fpr[0].f = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
}

extern void __real_fn_0018f860(R5900Ctx *c);
void __wrap_fn_0018f860(R5900Ctx *c)
{
    uint32_t va = (uint32_t)c->r[4].d[0];
    const uint8_t *p = ee_ram_ptr(c, va, 8u);
    if (!p) { __real_fn_0018f860(c); return; }
    float v[2];
    memcpy(v, p, 8u);
    c->fpr[0].f = sqrtf(v[0] * v[0] + v[1] * v[1]);
}

extern void __real_fn_00291e90(R5900Ctx *c);
void __wrap_fn_00291e90(R5900Ctx *c)
{
    const uint8_t *p1 = ee_ram_ptr(c, (uint32_t)c->r[4].d[0], 12u);
    const uint8_t *p2 = ee_ram_ptr(c, (uint32_t)c->r[5].d[0], 12u);
    if (!p1 || !p2) { __real_fn_00291e90(c); return; }
    float a[3], b[3];
    memcpy(a, p1, 12u);
    memcpy(b, p2, 12u);
    float dx = b[0] - a[0], dy = b[1] - a[1], dz = b[2] - a[2];
    float d = sqrtf(dx * dx + dy * dy + dz * dz);
    float r = c->fpr[12].f + c->fpr[13].f;
    c->fpr[0].f = d;
    c->r[2].d[0] = (d <= r) ? 1ull : 0ull;
}

/* Core 0 FPS Pass 2: Native ARM ray-plane, ray-triangle, octree leaf raycast, & pool bitset
 *  - fn_00292150: segment-plane intersection
 *  - fn_00291f80: segment-triangle intersection (L_002920a4 ~2.9% Core 0)
 *  - fn_0022cc40: octree leaf triangle raycast loop (L_0022cce0 ~16-18% Core 0!)
 *  - fn_0018ceb0: pool allocator free + bitset byte-sum scan (L_0018cfc8 ~3.5% Core 0) */
static inline int toa_seg_plane_hit(float out[3], const float p1[3], const float p2[3],
                                    const float v0[3], const float n[3])
{
    float dx = p2[0] - p1[0], dy = p2[1] - p1[1], dz = p2[2] - p1[2];
    float denom = dx * n[0] + dy * n[1] + dz * n[2];
    if (denom == 0.0f) return 0;
    float num = (p1[1] - v0[1]) * n[1] + (p1[0] - v0[0]) * n[0] + (p1[2] - v0[2]) * n[2];
    float t = num / (-denom) + 1e-7f;
    out[0] = p1[0] + dx * t;
    out[1] = p1[1] + dy * t;
    out[2] = p1[2] + dz * t;
    if (t < 0.0f || t > 1.0f) return 2;
    return 1;
}

static inline int toa_seg_tri_hit(float out[3], const float p1[3], const float p2[3],
                                  const float v0[3], const float v1[3], const float v2[3],
                                  const float n[3])
{
    if (toa_seg_plane_hit(out, p1, p2, v0, n) != 1) return 0;
    const float *ea[3] = { v0, v1, v2 };
    const float *eb[3] = { v1, v2, v0 };
    for (int i = 0; i < 3; i++) {
        float ex = eb[i][0] - ea[i][0], ey = eb[i][1] - ea[i][1], ez = eb[i][2] - ea[i][2];
        float qx = out[0]   - ea[i][0], qy = out[1]   - ea[i][1], qz = out[2]   - ea[i][2];
        float cx = ey * qz - ez * qy;
        float cy = ez * qx - ex * qz;
        float cz = ex * qy - ey * qx;
        if (cx * n[0] + cy * n[1] + cz * n[2] < 0.0f) return 0;
    }
    return 1;
}

extern void __real_fn_00292150(R5900Ctx *c);
void __wrap_fn_00292150(R5900Ctx *c)
{
    uint8_t *po = ee_ram_ptr(c, (uint32_t)c->r[4].d[0], 12u);
    const uint8_t *p1 = ee_ram_ptr(c, (uint32_t)c->r[5].d[0], 12u);
    const uint8_t *p2 = ee_ram_ptr(c, (uint32_t)c->r[6].d[0], 12u);
    const uint8_t *pv = ee_ram_ptr(c, (uint32_t)c->r[7].d[0], 12u);
    const uint8_t *pn = ee_ram_ptr(c, (uint32_t)c->r[8].d[0], 12u);
    if (!po || !p1 || !p2 || !pv || !pn) { __real_fn_00292150(c); return; }
    float out[3], a[3], b[3], v0[3], n[3];
    memcpy(a, p1, 12u); memcpy(b, p2, 12u); memcpy(v0, pv, 12u); memcpy(n, pn, 12u);
    int res = toa_seg_plane_hit(out, a, b, v0, n);
    if (res != 0) memcpy(po, out, 12u);
    c->r[2].d[0] = (uint64_t)(uint32_t)res;
}

extern void __real_fn_00291f80(R5900Ctx *c);
void __wrap_fn_00291f80(R5900Ctx *c)
{
    uint8_t *po = ee_ram_ptr(c, (uint32_t)c->r[4].d[0], 12u);
    const uint8_t *p1 = ee_ram_ptr(c, (uint32_t)c->r[5].d[0], 12u);
    const uint8_t *p2 = ee_ram_ptr(c, (uint32_t)c->r[6].d[0], 12u);
    const uint8_t *q0 = ee_ram_ptr(c, (uint32_t)c->r[7].d[0], 12u);
    const uint8_t *q1 = ee_ram_ptr(c, (uint32_t)c->r[8].d[0], 12u);
    const uint8_t *q2 = ee_ram_ptr(c, (uint32_t)c->r[9].d[0], 12u);
    const uint8_t *pn = ee_ram_ptr(c, (uint32_t)c->r[10].d[0], 12u);
    if (!po || !p1 || !p2 || !q0 || !q1 || !q2 || !pn) { __real_fn_00291f80(c); return; }
    float out[3], a[3], b[3], v0[3], v1[3], v2[3], n[3];
    memcpy(a, p1, 12u); memcpy(b, p2, 12u);
    memcpy(v0, q0, 12u); memcpy(v1, q1, 12u); memcpy(v2, q2, 12u); memcpy(n, pn, 12u);
    int hit = toa_seg_tri_hit(out, a, b, v0, v1, v2, n);
    if (hit) memcpy(po, out, 12u);
    c->r[2].d[0] = (uint64_t)(uint32_t)hit;
}

extern void __real_fn_00291f10(R5900Ctx *c);
void __wrap_fn_00291f10(R5900Ctx *c)
{
    uint8_t *po = ee_ram_ptr(c, (uint32_t)c->r[4].d[0], 12u);
    const uint8_t *p1 = ee_ram_ptr(c, (uint32_t)c->r[5].d[0], 12u);
    const uint8_t *p2 = ee_ram_ptr(c, (uint32_t)c->r[6].d[0], 12u);
    const uint8_t *q0 = ee_ram_ptr(c, (uint32_t)c->r[7].d[0], 12u);
    const uint8_t *q1 = ee_ram_ptr(c, (uint32_t)c->r[8].d[0], 12u);
    const uint8_t *q2 = ee_ram_ptr(c, (uint32_t)c->r[9].d[0], 12u);
    const uint8_t *pn = ee_ram_ptr(c, (uint32_t)c->r[10].d[0], 12u);
    if (!po || !p1 || !p2 || !q0 || !q1 || !q2 || !pn) { __real_fn_00291f10(c); return; }
    float a[3], b[3], n[3];
    memcpy(a, p1, 12u); memcpy(b, p2, 12u); memcpy(n, pn, 12u);
    float dot = (b[0] - a[0]) * n[0] + (b[1] - a[1]) * n[1] + (b[2] - a[2]) * n[2];
    if (!(dot <= 0.0f)) {
        c->r[2].d[0] = 0ull;
        return;
    }
    float out[3], v0[3], v1[3], v2[3];
    memcpy(v0, q0, 12u); memcpy(v1, q1, 12u); memcpy(v2, q2, 12u);
    int hit = toa_seg_tri_hit(out, a, b, v0, v1, v2, n);
    if (hit) memcpy(po, out, 12u);
    c->r[2].d[0] = (uint64_t)(uint32_t)hit;
}

extern void __real_fn_0022cc40(R5900Ctx *c);
void __wrap_fn_0022cc40(R5900Ctx *c)
{
    uint32_t oct_va = (uint32_t)c->r[4].d[0];
    uint32_t out_va = (uint32_t)c->r[5].d[0];
    uint32_t p1_va  = (uint32_t)c->r[6].d[0];
    uint32_t p2_va  = (uint32_t)c->r[7].d[0];
    uint32_t org_va = (uint32_t)c->r[8].d[0];
    uint32_t mask   = (uint32_t)c->r[9].d[0] & 0xFFFFu;
    uint32_t allow1 = (uint32_t)c->r[10].d[0];

    const uint8_t *oct = ee_ram_ptr(c, oct_va, 28u);
    uint8_t *outp      = ee_ram_ptr(c, out_va, 12u);
    const uint8_t *p1p = ee_ram_ptr(c, p1_va, 12u);
    const uint8_t *p2p = ee_ram_ptr(c, p2_va, 12u);
    const uint8_t *ogp = ee_ram_ptr(c, org_va, 12u);
    if (!oct || !outp || !p1p || !p2p || !ogp) { __real_fn_0022cc40(c); return; }

    int8_t nleaves = (int8_t)oct[20];
    if (nleaves == 0) { c->r[2].d[0] = 0ull; return; }
    if (nleaves < 0) { __real_fn_0022cc40(c); return; }

    uint32_t base_va, mesh_tbl_va;
    memcpy(&base_va,     oct + 0, 4u);
    memcpy(&mesh_tbl_va, oct + 4, 4u);
    const uint8_t *leaf_arr = ee_ram_ptr(c, oct_va + 24u, (uint32_t)nleaves * 4u);
    if (!leaf_arr) { __real_fn_0022cc40(c); return; }

    float p1[3], p2[3], org[3];
    memcpy(p1,  p1p, 12u);
    memcpy(p2,  p2p, 12u);
    memcpy(org, ogp, 12u);
    float rdx = p2[0] - p1[0], rdy = p2[1] - p1[1], rdz = p2[2] - p1[2];

    float best_d2 = -1.0f;
    uint32_t best_ent_va = 0u;
    float best_hit[3] = {0.0f, 0.0f, 0.0f};

    for (int li = 0; li < (int)nleaves; li++) {
        uint32_t lva;
        memcpy(&lva, leaf_arr + li * 4, 4u);
        const uint8_t *lhdr = ee_ram_ptr(c, lva, 64u);
        if (!lhdr) { __real_fn_0022cc40(c); return; }
        int16_t ntri;
        memcpy(&ntri, lhdr, 2u);
        if (ntri <= 0) continue;
        uint32_t ent_base = lva + 64u;
        const uint8_t *ents = ee_ram_ptr(c, ent_base, (uint32_t)ntri * 4u);
        if (!ents) { __real_fn_0022cc40(c); return; }

        for (int ti = 0; ti < (int)ntri; ti++) {
            int16_t midx, tidx;
            memcpy(&midx, ents + ti * 4 + 0, 2u);
            memcpy(&tidx, ents + ti * 4 + 2, 2u);
            const uint8_t *mesh = ee_ram_ptr(c, mesh_tbl_va + (uint32_t)((int32_t)midx * 24), 20u);
            if (!mesh) { __real_fn_0022cc40(c); return; }
            int8_t mtype = (int8_t)mesh[0];
            if (mtype == 2) continue;
            if (mtype == 1 && allow1 == 0u) continue;

            uint32_t voff, noff, toff;
            memcpy(&voff, mesh + 8,  4u);
            memcpy(&noff, mesh + 12, 4u);
            memcpy(&toff, mesh + 16, 4u);
            const uint8_t *tri = ee_ram_ptr(c, base_va + toff + (uint32_t)((int32_t)tidx * 12), 12u);
            if (!tri) { __real_fn_0022cc40(c); return; }
            int16_t tflags;
            memcpy(&tflags, tri + 8, 2u);
            if (((uint32_t)(int32_t)tflags & mask) != 0u) continue;

            int16_t i0, i1, i2, inrm;
            memcpy(&i0,   tri + 0, 2u);
            memcpy(&i1,   tri + 2, 2u);
            memcpy(&i2,   tri + 4, 2u);
            memcpy(&inrm, tri + 6, 2u);
            const uint8_t *pn = ee_ram_ptr(c, base_va + noff + (uint32_t)((int32_t)inrm * 12), 12u);
            if (!pn) { __real_fn_0022cc40(c); return; }
            float n[3];
            memcpy(n, pn, 12u);
            if (!(rdx * n[0] + rdy * n[1] + rdz * n[2] <= 0.0f)) continue;

            const uint8_t *q0 = ee_ram_ptr(c, base_va + voff + (uint32_t)((int32_t)i0 * 12), 12u);
            const uint8_t *q1 = ee_ram_ptr(c, base_va + voff + (uint32_t)((int32_t)i1 * 12), 12u);
            const uint8_t *q2 = ee_ram_ptr(c, base_va + voff + (uint32_t)((int32_t)i2 * 12), 12u);
            if (!q0 || !q1 || !q2) { __real_fn_0022cc40(c); return; }
            float v0[3], v1[3], v2[3], hit[3];
            memcpy(v0, q0, 12u); memcpy(v1, q1, 12u); memcpy(v2, q2, 12u);
            if (!toa_seg_tri_hit(hit, p1, p2, v0, v1, v2, n)) continue;

            float hx = hit[0] - org[0], hy = hit[1] - org[1], hz = hit[2] - org[2];
            float d2 = hx * hx + hy * hy + hz * hz;
            if (best_d2 < 0.0f || d2 < best_d2) {
                best_d2 = d2;
                best_ent_va = ent_base + (uint32_t)(ti * 4);
                best_hit[0] = hit[0]; best_hit[1] = hit[1]; best_hit[2] = hit[2];
            }
        }
    }

    if (best_ent_va != 0u) memcpy(outp, best_hit, 12u);
    c->r[2].d[0] = (uint64_t)(int64_t)(int32_t)best_ent_va;
}

extern void __real_fn_0018ceb0(R5900Ctx *c);
void __wrap_fn_0018ceb0(R5900Ctx *c)
{
    uint32_t pool_va = (uint32_t)c->r[4].d[0];
    uint32_t ptr_va  = (uint32_t)c->r[5].d[0];
    const uint8_t *pool = ee_ram_ptr(c, pool_va, 28u);
    if (!pool) { __real_fn_0018ceb0(c); return; }

    uint32_t elem_sz, elem_cnt, bm_sz, head_va, flags;
    memcpy(&elem_sz,  pool + 0,  4u);
    memcpy(&elem_cnt, pool + 4,  4u);
    memcpy(&bm_sz,    pool + 8,  4u);
    memcpy(&head_va,  pool + 16, 4u);
    memcpy(&flags,    pool + 24, 4u);

    uint32_t sent_va = pool_va + 16u;
    if (head_va == sent_va || elem_sz == 0u) {
        c->r[2].d[0] = 0ull;
        return;
    }

    uint32_t span = elem_sz * elem_cnt;
    uint32_t hdr_sz = bm_sz + 8u;
    uint32_t node_va = head_va;
    for (int guard = 0; guard < 1024 && node_va != sent_va; guard++) {
        uint32_t data_va = node_va + hdr_sz;
        if (ptr_va >= data_va && ptr_va <= data_va + span) {
            uint32_t idx = (ptr_va - data_va) / elem_sz;
            uint32_t byte_off = idx >> 3;
            uint8_t bit_mask = (uint8_t)(128u >> (idx & 7u));
            uint8_t *bm = ee_ram_ptr(c, node_va + 8u, bm_sz > byte_off ? bm_sz : byte_off + 1u);
            if (!bm) { __real_fn_0018ceb0(c); return; }
            if ((flags & 2u) != 0u) {
                /* Check if clearing this bit makes the signed byte sum 0 (slab empty -> let real fn unlink & free) */
                uint8_t saved = bm[byte_off];
                bm[byte_off] = (uint8_t)(saved & ~bit_mask);
                int32_t sum = 0;
                for (uint32_t i = 0; i < bm_sz; i++) sum += (int8_t)bm[i];
                if (sum == 0) {
                    bm[byte_off] = saved;
                    __real_fn_0018ceb0(c);
                    return;
                }
            } else {
                bm[byte_off] = (uint8_t)(bm[byte_off] & ~bit_mask);
            }
            c->r[2].d[0] = (uint64_t)(int64_t)(int32_t)pool_va;
            return;
        }
        const uint8_t *np = ee_ram_ptr(c, node_va, 4u);
        if (!np) { __real_fn_0018ceb0(c); return; }
        memcpy(&node_va, np, 4u);
    }
    if (node_va == sent_va) { c->r[2].d[0] = 0ull; return; }
    __real_fn_0018ceb0(c);
}

extern void __real_fn_001c00d0(R5900Ctx *c);
void __wrap_fn_001c00d0(R5900Ctx *c)
{
    uint32_t gp = (uint32_t)c->r[28].d[0];
    uint32_t a0 = (uint32_t)c->r[4].d[0];
    uint32_t a1 = (uint32_t)c->r[5].d[0];
    uint32_t a2 = (uint32_t)c->r[6].d[0];
    const uint8_t *tp = ee_ram_ptr(c, gp - 23240u, 4u);
    if (!tp) { __real_fn_001c00d0(c); return; }
    uint32_t tbl;
    memcpy(&tbl, tp, 4u);
    const uint8_t *ent = ee_ram_ptr(c, a0 + tbl + 8u, 8u);
    uint8_t *o1 = ee_ram_ptr(c, a1, 4u);
    uint8_t *o2 = ee_ram_ptr(c, a2, 4u);
    if (!ent || !o1 || !o2) { __real_fn_001c00d0(c); return; }
    memcpy(o2, ent + 0, 4u);
    memcpy(o1, ent + 4, 4u);
    c->r[2].d[0] = (uint64_t)(int64_t)(int32_t)a0;
}

/* --------------------------------------------------------------------------
 * Max Performance Stack (Core 0): Native ARM C Wraps for Top Hotspots
 *   Flip TOA_MAX_CORE0_WRAPS to 0 to dial back cleanly.
 *   - fn_002138b0 (~10.6% Core 0): scene-graph linked-list vtable tick loop
 *   - fn_001d5910 (~7.9% Core 0):  16-slot child-node tick loop
 * -------------------------------------------------------------------------- */
#ifndef TOA_MAX_CORE0_WRAPS
#define TOA_MAX_CORE0_WRAPS 1
#endif

extern void __real_fn_002138b0(R5900Ctx *c);
void __wrap_fn_002138b0(R5900Ctx *c)
{
#if TOA_MAX_CORE0_WRAPS
    uint32_t list_va = (uint32_t)c->r[4].d[0];
    const uint8_t *lp = ee_ram_ptr(c, list_va, 8u);
    if (!lp) { __real_fn_002138b0(c); return; }

    uint32_t node_va;
    memcpy(&node_va, lp + 4, 4u);
    uint64_t saved_ra = c->r[31].d[0];
    while (node_va != 0u) {
        const uint8_t *np = ee_ram_ptr(c, node_va, 16u);
        if (!np) break;
        uint32_t obj_va, next_va;
        memcpy(&obj_va,  np + 0,  4u);
        memcpy(&next_va, np + 12, 4u);
        if (obj_va != 1u) {
            const uint8_t *op = ee_ram_ptr(c, obj_va, 8u);
            if (op) {
                uint32_t vtbl_va;
                memcpy(&vtbl_va, op + 4, 4u);
                const uint8_t *vp = ee_ram_ptr(c, vtbl_va, 16u);
                if (vp) {
                    uint32_t fn_va;
                    memcpy(&fn_va, vp + 12, 4u);
                    c->r[4].d[0]  = (uint64_t)(int64_t)(int32_t)obj_va;
                    c->r[25].d[0] = (uint64_t)(int64_t)(int32_t)fn_va;
                    c->r[31].d[0] = 0x002138e8ull;
                    rc_dispatch(c, fn_va);
                }
            }
        }
        node_va = next_va;
    }
    c->r[31].d[0] = saved_ra;
    c->r[2].d[0]  = 0ull;
#else
    __real_fn_002138b0(c);
#endif
}

extern void __real_fn_001d5910(R5900Ctx *c);
extern void fn_001d5a70(R5900Ctx *c);
extern void fn_001d5c08(R5900Ctx *c);
extern void fn_001d5c68(R5900Ctx *c);
extern void fn_001d5990(R5900Ctx *c);
void __wrap_fn_001d5910(R5900Ctx *c)
{
#if TOA_MAX_CORE0_WRAPS
    uint32_t obj_va = (uint32_t)c->r[4].d[0];
    uint64_t saved_ra = c->r[31].d[0];

    c->r[31].d[0] = 0x001d592cull;
    fn_001d5a70(c);
    if (c->r[2].d[0] == 0ull) {
        c->r[31].d[0] = saved_ra;
        return;
    }

    const uint8_t *op = ee_ram_ptr(c, obj_va, 68u);
    if (!op) {
        c->r[31].d[0] = saved_ra;
        c->r[4].d[0]  = (uint64_t)(int64_t)(int32_t)obj_va;
        __real_fn_001d5910(c);
        return;
    }
    uint32_t f64;
    memcpy(&f64, op + 64, 4u);
    c->r[4].d[0]  = (uint64_t)(int64_t)(int32_t)f64;
    c->r[31].d[0] = 0x001d593cull;
    fn_001d5c08(c);
    if (c->r[2].d[0] != 0ull) {
        op = ee_ram_ptr(c, obj_va, 68u);
        if (op) {
            memcpy(&f64, op + 64, 4u);
            c->r[4].d[0]  = (uint64_t)(int64_t)(int32_t)f64;
            c->r[31].d[0] = 0x001d594cull;
            fn_001d5c68(c);
        }
    }

    for (uint32_t i = 0; i < 16u; i++) {
        const uint8_t *ep = ee_ram_ptr(c, obj_va + i * 4u, 4u);
        if (!ep) break;
        uint32_t child_va;
        memcpy(&child_va, ep, 4u);
        if (child_va != 0u) {
            c->r[4].d[0]  = (uint64_t)(int64_t)(int32_t)obj_va;
            c->r[5].d[0]  = (uint64_t)(int64_t)(int32_t)child_va;
            c->r[31].d[0] = 0x001d596cull;
            fn_001d5990(c);
        }
    }
    c->r[31].d[0] = saved_ra;
#else
    __real_fn_001d5910(c);
#endif
}

/* fn_001fedc8 (~6.7-7.2% sampler in 60 FPS scenes): 40-slot loop over 0x0052CB58
 * calling fn_001fedc0, which is an empty retail-left-in return stub. Exact no-op. */
extern void __real_fn_001fedc8(R5900Ctx *c);
void __wrap_fn_001fedc8(R5900Ctx *c)
{
#if TOA_MAX_CORE0_WRAPS
    (void)c;
#else
    __real_fn_001fedc8(c);
#endif
}

/* --------------------------------------------------------------------------
 * Wave 4 Core 0 Turbo Wraps (TOA_MAX_CORE0_WRAPS):
 *   - fn_0022caa0 (3.1-6.8% Core 0 in 3D): convex-hull point-vs-planes test
 *   - fn_00332720 (60.6% sampler in 2D menus / up to 7.2% in 3D): TEX0_1 bind
 * -------------------------------------------------------------------------- */
extern void __real_fn_0022caa0(R5900Ctx *c);
void __wrap_fn_0022caa0(R5900Ctx *c)
{
#if TOA_MAX_CORE0_WRAPS
    uint32_t obj_va = (uint32_t)c->r[4].d[0];
    uint32_t out_va = (uint32_t)c->r[5].d[0];
    uint32_t pt_va  = (uint32_t)c->r[6].d[0];

    const uint8_t *obj = ee_ram_ptr(c, obj_va, 16u);
    const uint8_t *ptp = ee_ram_ptr(c, pt_va, 12u);
    if (!obj || !ptp) { __real_fn_0022caa0(c); return; }

    uint32_t base_va, arr_va;
    int32_t cnt_s;
    memcpy(&base_va, obj + 0,  4u);
    memcpy(&arr_va,  obj + 4,  4u);
    memcpy(&cnt_s,   obj + 12, 4u);
    if (cnt_s < 0) { __real_fn_0022caa0(c); return; }
    uint32_t cnt = (uint32_t)cnt_s;
    if (cnt == 0u) { c->r[2].d[0] = 0ull; return; }

    float px, py, pz;
    memcpy(&px, ptp + 0, 4u);
    memcpy(&py, ptp + 4, 4u);
    memcpy(&pz, ptp + 8, 4u);

    for (uint32_t i = 0u; i < cnt; i++) {
        const uint8_t *ent = ee_ram_ptr(c, arr_va + i * 24u, 24u);
        if (!ent) { __real_fn_0022caa0(c); return; }
        if ((int8_t)ent[0] != 2) continue;

        int16_t nfaces_s;
        uint32_t v_off, n_off, f_off;
        memcpy(&nfaces_s, ent + 6,  2u);
        memcpy(&v_off,    ent + 8,  4u);
        memcpy(&n_off,    ent + 12, 4u);
        memcpy(&f_off,    ent + 16, 4u);
        if (nfaces_s < 0) { __real_fn_0022caa0(c); return; }

        uint32_t nfaces = (uint32_t)nfaces_s;
        uint32_t verts_va = base_va + v_off;
        uint32_t norms_va = base_va + n_off;
        uint32_t faces_va = base_va + f_off;
        /* fn_002929c0(faces_va) is a verified empty return stub */

        uint32_t j = 0u;
        for (; j < nfaces; j++) {
            const uint8_t *fp = ee_ram_ptr(c, faces_va + j * 12u, 8u);
            if (!fp) { __real_fn_0022caa0(c); return; }
            int16_t v_idx, n_idx;
            memcpy(&v_idx, fp + 0, 2u);
            memcpy(&n_idx, fp + 6, 2u);
            const uint8_t *vp = ee_ram_ptr(c, verts_va + (uint32_t)((int32_t)v_idx * 12), 12u);
            const uint8_t *np = ee_ram_ptr(c, norms_va + (uint32_t)((int32_t)n_idx * 12), 12u);
            if (!vp || !np) { __real_fn_0022caa0(c); return; }

            float vx, vy, vz, nx, ny, nz;
            memcpy(&vx, vp + 0, 4u); memcpy(&vy, vp + 4, 4u); memcpy(&vz, vp + 8, 4u);
            memcpy(&nx, np + 0, 4u); memcpy(&ny, np + 4, 4u); memcpy(&nz, np + 8, 4u);
            float dot = (vy - py) * ny + (vx - px) * nx + (vz - pz) * nz;
            if (dot <= 0.0f) break;
        }
        if (j == nfaces) {
            if (out_va != 0u) {
                uint8_t *outp = ee_ram_ptr(c, out_va, 4u);
                if (!outp) { __real_fn_0022caa0(c); return; }
                memcpy(outp, ent + 20, 4u);
            }
            c->r[2].d[0] = 1ull;
            return;
        }
    }
    c->r[2].d[0] = 0ull;
#else
    __real_fn_0022caa0(c);
#endif
}

extern void __real_fn_00332720(R5900Ctx *c);
extern void fn_001a5028(R5900Ctx *c);
void __wrap_fn_00332720(R5900Ctx *c)
{
#if TOA_MAX_CORE0_WRAPS
    uint32_t tex_va  = (uint32_t)c->r[4].d[0];
    uint32_t clut_va = (uint32_t)c->r[5].d[0];
    uint32_t csa_raw = (uint32_t)c->r[6].d[0];
    uint32_t gp      = (uint32_t)c->r[28].d[0];

    const uint8_t *tbl_p  = ee_ram_ptr(c, gp - 23240u, 4u);
    const uint8_t *clut_p = ee_ram_ptr(c, clut_va, 4u);
    const uint8_t *tex_p  = ee_ram_ptr(c, tex_va, 4u);
    uint8_t       *gif_pp = ee_ram_ptr(c, gp - 23392u, 4u);
    if (!tbl_p || !clut_p || !tex_p || !gif_pp) { __real_fn_00332720(c); return; }

    uint32_t tbl, clut_idx, tex_idx;
    memcpy(&tbl,      tbl_p,  4u);
    memcpy(&clut_idx, clut_p, 4u);
    memcpy(&tex_idx,  tex_p,  4u);

    const uint8_t *clut_ent = ee_ram_ptr(c, clut_idx + tbl + 8u, 8u);
    const uint8_t *tex_ent  = ee_ram_ptr(c, tex_idx  + tbl + 8u, 8u);
    if (!clut_ent || !tex_ent) { __real_fn_00332720(c); return; }

    uint32_t clut_lo, tex_lo, tex_hi;
    memcpy(&clut_lo, clut_ent + 0, 4u);
    memcpy(&tex_lo,  tex_ent  + 0, 4u);
    memcpy(&tex_hi,  tex_ent  + 4, 4u);

    uint32_t clut_tbp = clut_lo & 0x3fffu;
    uint32_t hi = (tex_hi & 0xe0ffffffu) | ((csa_raw >> 4) << 24);
    hi = (hi & 0xfff8001fu) | (clut_tbp << 5);
    uint64_t tex0 = ((uint64_t)hi << 32) | (uint64_t)tex_lo;

    uint64_t saved_ra = c->r[31].d[0];
    c->r[4].d[0]  = (uint64_t)(int64_t)(int32_t)0x80000000u;
    c->r[5].d[0]  = 2ull;
    c->r[31].d[0] = 0x003327b4ull;
    fn_001a5028(c);
    c->r[31].d[0] = saved_ra;

    if (c->r[2].d[0] != 0ull) {
        uint32_t gif_va;
        memcpy(&gif_va, gif_pp, 4u);
        uint64_t qw0_lo = 0x1000000000008001ull;
        uint64_t qw0_hi = 0x000000000000000eull;
        uint64_t qw1_lo = tex0;
        uint64_t qw1_hi = 0x0000000000000006ull;
        uint8_t *dst = ((gif_va & 0xCE000000u) == 0u)
                           ? ee_ram_ptr(c, gif_va & 0x01FFFFFFu, 32u)
                           : NULL;
        if (dst) {
            memcpy(dst + 0,  &qw0_lo, 8u);
            memcpy(dst + 8,  &qw0_hi, 8u);
            memcpy(dst + 16, &qw1_lo, 8u);
            memcpy(dst + 24, &qw1_hi, 8u);
        } else {
            R5900Reg128 q0, q1;
            q0.d[0] = qw0_lo; q0.d[1] = qw0_hi;
            q1.d[0] = qw1_lo; q1.d[1] = qw1_hi;
            rt_sq(c, gif_va,      &q0);
            rt_sq(c, gif_va + 16u, &q1);
        }
        gif_va += 32u;
        memcpy(gif_pp, &gif_va, 4u);
    }
#else
    __real_fn_00332720(c);
#endif
}

/* Wave 5: Native ARM recursive octree sphere-vs-AABB traversal (fn_0022e090,
 * 0x0022e1cc + 0x0022e1d8 ~7-8% Core 0). Hoists query radius once at root. */
static void toa_octree_walk(R5900Ctx *c, uint8_t *oct, uint32_t base_va,
                            uint32_t node_va, float p1x, float p1y, float p1z,
                            float r_query)
{
    const uint8_t *node = ee_ram_ptr(c, node_va, 64u);
    if (!node) return;

    float minx, miny, minz, maxx, maxy, maxz;
    memcpy(&minx, node + 40, 4u); memcpy(&miny, node + 44, 4u); memcpy(&minz, node + 48, 4u);
    memcpy(&maxx, node + 52, 4u); memcpy(&maxy, node + 56, 4u); memcpy(&maxz, node + 60, 4u);

    float hx = (maxx - minx) * 0.5f;
    float hy = (maxy - miny) * 0.5f;
    float hz = (maxz - minz) * 0.5f;
    float r_node = sqrtf(hx * hx + hy * hy + hz * hz);

    float cx = minx + hx;
    float cy = miny + hy;
    float cz = minz + hz;
    float dx = p1x - cx;
    float dy = p1y - cy;
    float dz = p1z - cz;
    float r_sum = r_node + r_query;
    if (dx * dx + dy * dy + dz * dz > r_sum * r_sum) return;

    int16_t ntri;
    memcpy(&ntri, node + 0, 2u);
    if (ntri != 0) {
        int8_t idx = (int8_t)oct[20];
        if (idx >= 0) {
            memcpy(oct + 24 + (uint32_t)idx * 4u, &node_va, 4u);
            oct[20] = (uint8_t)(idx + 1);
            uint32_t tot;
            memcpy(&tot, oct + 16, 4u);
            tot += (uint32_t)(int32_t)ntri;
            memcpy(oct + 16, &tot, 4u);
        }
        return;
    }

    uint32_t ch[8];
    memcpy(ch, node + 8, 32u);
    for (int k = 0; k < 8; k++) {
        if (ch[k] != 0u) {
            toa_octree_walk(c, oct, base_va, base_va + ch[k], p1x, p1y, p1z, r_query);
        }
    }
}

extern void __real_fn_0022e090(R5900Ctx *c);
void __wrap_fn_0022e090(R5900Ctx *c)
{
#if TOA_MAX_CORE0_WRAPS
    uint32_t oct_va  = (uint32_t)c->r[4].d[0];
    uint32_t node_va = (uint32_t)c->r[5].d[0];
    uint32_t p1_va   = (uint32_t)c->r[6].d[0];
    uint32_t p2_va   = (uint32_t)c->r[7].d[0];

    uint8_t *oct = ee_ram_ptr(c, oct_va, 1100u);
    const uint8_t *p1p = ee_ram_ptr(c, p1_va, 12u);
    const uint8_t *p2p = ee_ram_ptr(c, p2_va, 12u);
    if (!oct || !p1p || !p2p) { __real_fn_0022e090(c); return; }

    uint32_t enabled, base_va;
    memcpy(&base_va, oct + 0,  4u);
    memcpy(&enabled, oct + 12, 4u);
    if (enabled == 0u) return;

    float p1[3], p2[3], r0, r1;
    memcpy(p1,  p1p,        12u);
    memcpy(p2,  p2p,        12u);
    memcpy(&r0, oct + 1092, 4u);
    memcpy(&r1, oct + 1096, 4u);

    float qx = p2[0] - p1[0];
    float qy = p2[1] - p1[1];
    float qz = p2[2] - p1[2];
    float r_pad = (r1 > r0) ? r1 : r0;
    float r_query = sqrtf(qx * qx + qy * qy + qz * qz) + r_pad;

    toa_octree_walk(c, oct, base_va, node_va, p1[0], p1[1], p1[2], r_query);
#else
    __real_fn_0022e090(c);
#endif
}

/* =========================================================================
 * Wave 6: Native ARM wraps for top Core 0 hotspots from Wave 5 sampler:
 *   - fn_001a5028: RenderWare DMA/GIF packet allocator fast path
 *   - fn_001a4648: RenderWare DMA chain tag appender fast path (001a43a0 4.2%)
 *   - fn_0018f768: vec3_normalize (called by fn_002930c0 & fn_0013b908)
 *   - fn_002930c0: tri_normal (called by fn_0022d2e0 10.6%)
 *   - fn_0032c760: GS FBA_1/2 state setter (called per-mesh in fn_00209a70)
 *   - fn_0032c6c0: GS FRAME_1/2 state setter (called per-mesh in fn_00209a70)
 *   - fn_00231c80: bitset test (called in fn_00209a70)
 *   - fn_001334c8: linear table lookup (called in fn_00209a70)
 * ========================================================================= */

extern uint8_t *hle_spr;
extern void rc_dispatch(R5900Ctx *c, uint32_t a);
extern void fn_001ba8f0(R5900Ctx *c);

static inline uint8_t *toa_fast_ptr(R5900Ctx *c, uint32_t va, uint32_t sz)
{
    if ((va & 0xFFFFC000u) == 0x70000000u) {
        uint32_t off = va & 0x3FFFu;
        return (off + sz <= 0x4000u) ? (hle_spr + off) : NULL;
    }
    if ((va & 0xCE000000u) == 0u) {
        return ee_ram_ptr(c, va & 0x01FFFFFFu, sz);
    }
    return NULL;
}

static inline void toa_emit_qw(R5900Ctx *c, uint32_t va, uint64_t lo, uint64_t hi)
{
    uint8_t *dst = toa_fast_ptr(c, va, 16u);
    if (dst) {
        memcpy(dst + 0, &lo, 8u);
        memcpy(dst + 8, &hi, 8u);
    } else {
        R5900Reg128 q;
        q.d[0] = lo;
        q.d[1] = hi;
        rt_sq(c, va, &q);
    }
}

extern void __real_fn_001a5028(R5900Ctx *c);
void __wrap_fn_001a5028(R5900Ctx *c)
{
#if TOA_MAX_CORE0_WRAPS
    uint32_t a0 = (uint32_t)c->r[4].d[0];
    uint32_t a1 = (uint32_t)c->r[5].d[0];
    uint32_t gp = (uint32_t)c->r[28].d[0];
    uint32_t base_va = gp - 23392u;
    uint8_t *b = ((base_va & 0xCE000000u) == 0u)
                     ? ee_ram_ptr(c, base_va & 0x01FFFFFFu, 112u)
                     : NULL;
    if (b) {
        uint32_t cur_mode, gif_ptr, spr_base, ram_cur, ram_end;
        memcpy(&cur_mode, b + 108, 4u); /* gp - 23284 */
        if (cur_mode != 0u &&
            (cur_mode & 0x7FFFFFFFu) == 4353u &&
            (cur_mode & 0x80000000u) == a0) {
            memcpy(&gif_ptr,  b + 0,  4u); /* gp - 23392 */
            memcpy(&spr_base, b + 28, 4u); /* gp - 23364 */
            memcpy(&ram_cur,  b + 32, 4u); /* gp - 23360 */
            memcpy(&ram_end,  b + 80, 4u); /* gp - 23312 */
            uint32_t req_bytes = (a1 + 4u) << 4;
            uint32_t spr_used  = gif_ptr - spr_base;
            uint32_t new_ram   = ram_cur + spr_used + req_bytes;
            if (new_ram < ram_end && (spr_used + req_bytes) < 8193u) {
                memcpy(b + 84, &new_ram, 4u); /* gp - 23308 */
                c->r[2].d[0] = 1ull;
                return;
            }
        }
    }
    __real_fn_001a5028(c);
#else
    __real_fn_001a5028(c);
#endif
}

extern void __real_fn_001a4648(R5900Ctx *c);
void __wrap_fn_001a4648(R5900Ctx *c)
{
#if TOA_MAX_CORE0_WRAPS
    uint32_t a0 = (uint32_t)c->r[4].d[0];
    uint32_t a1 = (uint32_t)c->r[5].d[0];
    uint32_t gp = (uint32_t)c->r[28].d[0];
    uint32_t base_va = gp - 23392u;
    uint8_t *b = ((base_va & 0xCE000000u) == 0u)
                     ? ee_ram_ptr(c, base_va & 0x01FFFFFFu, 96u)
                     : NULL;
    if (b) {
        uint32_t g0, g1, pend, p, end;
        memcpy(&g0,   b + 0,  4u); /* gp - 23392 */
        memcpy(&g1,   b + 4,  4u); /* gp - 23388 */
        memcpy(&pend, b + 44, 4u); /* gp - 23348 */
        if ((g0 | g1) == 0u && pend == 0u) {
            memcpy(&end, b + 88, 4u); /* gp - 23304 */
            memcpy(&p,   b + 92, 4u); /* gp - 23300 */
            if (p < end && (p & 0xCE000000u) == 0u) {
                uint8_t *dst = ee_ram_ptr(c, p & 0x01FFFFFFu, 8u);
                if (dst) {
                    memcpy(dst + 0, &a1, 4u);
                    memcpy(dst + 4, &a0, 4u);
                    p += 8u;
                    memcpy(b + 92, &p, 4u);
                    return;
                }
            }
        }
    }
    __real_fn_001a4648(c);
#else
    __real_fn_001a4648(c);
#endif
}

extern void __real_fn_0018f768(R5900Ctx *c);
void __wrap_fn_0018f768(R5900Ctx *c)
{
#if TOA_MAX_CORE0_WRAPS
    uint32_t dst_va = (uint32_t)c->r[4].d[0];
    uint32_t src_va = (uint32_t)c->r[5].d[0];
    if (((dst_va | src_va) & 0xCE000000u) == 0u) {
        uint8_t *dp = ee_ram_ptr(c, dst_va & 0x01FFFFFFu, 12u);
        uint8_t *sp = ee_ram_ptr(c, src_va & 0x01FFFFFFu, 12u);
        if (dp && sp) {
            float v[3];
            memcpy(v, sp, 12u);
            float len = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
            if (len > 0.0f) {
                float inv = 1.0f / len;
                float out[3] = { v[0] * inv, v[1] * inv, v[2] * inv };
                memcpy(dp, out, 12u);
                memcpy(&c->fpr[0].u, &len, 4u);
                return;
            }
        }
    }
    __real_fn_0018f768(c);
#else
    __real_fn_0018f768(c);
#endif
}

extern void __real_fn_002930c0(R5900Ctx *c);
void __wrap_fn_002930c0(R5900Ctx *c)
{
#if TOA_MAX_CORE0_WRAPS
    uint32_t va0 = (uint32_t)c->r[4].d[0];
    uint32_t va1 = (uint32_t)c->r[5].d[0];
    uint32_t va2 = (uint32_t)c->r[6].d[0];
    uint32_t va3 = (uint32_t)c->r[7].d[0];
    if (((va0 | va1 | va2 | va3) & 0xCE000000u) == 0u) {
        uint8_t *p_out = ee_ram_ptr(c, va0 & 0x01FFFFFFu, 12u);
        uint8_t *p_v0  = ee_ram_ptr(c, va1 & 0x01FFFFFFu, 12u);
        uint8_t *p_v1  = ee_ram_ptr(c, va2 & 0x01FFFFFFu, 12u);
        uint8_t *p_v2  = ee_ram_ptr(c, va3 & 0x01FFFFFFu, 12u);
        if (p_out && p_v0 && p_v1 && p_v2) {
            float v0[3], v1[3], v2[3];
            memcpy(v0, p_v0, 12u);
            memcpy(v1, p_v1, 12u);
            memcpy(v2, p_v2, 12u);
            float d1x = v1[0] - v0[0], d1y = v1[1] - v0[1], d1z = v1[2] - v0[2];
            float d2x = v2[0] - v1[0], d2y = v2[1] - v1[1], d2z = v2[2] - v1[2];
            float nx = d1y * d2z - d1z * d2y;
            float ny = d1z * d2x - d1x * d2z;
            float nz = d1x * d2y - d1y * d2x;
            float len = sqrtf(nx * nx + ny * ny + nz * nz);
            if (len > 0.0f) {
                float inv = 1.0f / len;
                float out[3] = { nx * inv, ny * inv, nz * inv };
                memcpy(p_out, out, 12u);
                memcpy(&c->fpr[0].u, &len, 4u);
                return;
            }
        }
    }
    __real_fn_002930c0(c);
#else
    __real_fn_002930c0(c);
#endif
}

extern void __real_fn_0032c760(R5900Ctx *c);
void __wrap_fn_0032c760(R5900Ctx *c)
{
#if TOA_MAX_CORE0_WRAPS
    uint32_t val = (uint32_t)c->r[4].d[0];
    uint32_t gp  = (uint32_t)c->r[28].d[0];
    uint32_t c_va = gp - 21668u;
    uint32_t g_va = gp - 23392u;
    uint8_t *cp = ((c_va & 0xCE000000u) == 0u) ? ee_ram_ptr(c, c_va & 0x01FFFFFFu, 4u) : NULL;
    uint8_t *gp_p = ((g_va & 0xCE000000u) == 0u) ? ee_ram_ptr(c, g_va & 0x01FFFFFFu, 4u) : NULL;
    if (!cp || !gp_p) { __real_fn_0032c760(c); return; }
    uint32_t cached;
    memcpy(&cached, cp, 4u);
    if (val == cached) return;
    memcpy(cp, &val, 4u);
    c->r[4].d[0] = (uint64_t)(int64_t)(int32_t)0x80000000u;
    c->r[5].d[0] = 3ull;
    __wrap_fn_001a5028(c);
    uint32_t gif_va;
    memcpy(&gif_va, gp_p, 4u);
    toa_emit_qw(c, gif_va +  0u, 0x1000000000008002ull, 14ull);
    toa_emit_qw(c, gif_va + 16u, (uint64_t)val,         74ull);
    toa_emit_qw(c, gif_va + 32u, (uint64_t)val,         75ull);
    gif_va += 48u;
    memcpy(gp_p, &gif_va, 4u);
#else
    __real_fn_0032c760(c);
#endif
}

extern void __real_fn_0032c6c0(R5900Ctx *c);
void __wrap_fn_0032c6c0(R5900Ctx *c)
{
#if TOA_MAX_CORE0_WRAPS
    uint32_t val = (uint32_t)c->r[4].d[0];
    uint32_t gp  = (uint32_t)c->r[28].d[0];
    uint32_t c_va = gp - 21664u;
    uint32_t g_va = gp - 23392u;
    uint32_t b_va = gp - 28552u;
    uint8_t *cp   = ((c_va & 0xCE000000u) == 0u) ? ee_ram_ptr(c, c_va & 0x01FFFFFFu, 4u) : NULL;
    uint8_t *gp_p = ((g_va & 0xCE000000u) == 0u) ? ee_ram_ptr(c, g_va & 0x01FFFFFFu, 4u) : NULL;
    uint8_t *bp   = ((b_va & 0xCE000000u) == 0u) ? ee_ram_ptr(c, b_va & 0x01FFFFFFu, 8u) : NULL;
    if (!cp || !gp_p || !bp) { __real_fn_0032c6c0(c); return; }
    uint32_t cached;
    memcpy(&cached, cp, 4u);
    if (val == cached) return;
    memcpy(cp, &val, 4u);
    c->r[4].d[0] = (uint64_t)(int64_t)(int32_t)0x80000000u;
    c->r[5].d[0] = 3ull;
    __wrap_fn_001a5028(c);
    uint64_t base64;
    memcpy(&base64, bp, 8u);
    uint64_t regval = ((uint64_t)val << 32) | base64;
    uint32_t gif_va;
    memcpy(&gif_va, gp_p, 4u);
    toa_emit_qw(c, gif_va +  0u, 0x1000000000008002ull, 14ull);
    toa_emit_qw(c, gif_va + 16u, regval,                76ull);
    toa_emit_qw(c, gif_va + 32u, regval,                77ull);
    gif_va += 48u;
    memcpy(gp_p, &gif_va, 4u);
#else
    __real_fn_0032c6c0(c);
#endif
}

extern void __real_fn_00231c80(R5900Ctx *c);
void __wrap_fn_00231c80(R5900Ctx *c)
{
#if TOA_MAX_CORE0_WRAPS
    uint32_t va  = (uint32_t)c->r[4].d[0];
    int32_t  idx = (int32_t)c->r[5].d[0];
    if (idx >= 0 && (va & 0xCE000000u) == 0u) {
        uint32_t bva = va + (uint32_t)(idx >> 3);
        uint8_t *p = ee_ram_ptr(c, bva & 0x01FFFFFFu, 1u);
        if (p) {
            c->r[2].d[0] = ((*p & (uint8_t)(1u << (idx & 7))) != 0u) ? 1ull : 0ull;
            return;
        }
    }
    __real_fn_00231c80(c);
#else
    __real_fn_00231c80(c);
#endif
}

extern void __real_fn_001334c8(R5900Ctx *c);
void __wrap_fn_001334c8(R5900Ctx *c)
{
#if TOA_MAX_CORE0_WRAPS
    uint32_t tbl_va = (uint32_t)c->r[4].d[0];
    int32_t  key    = (int32_t)c->r[5].d[0];
    uint8_t *tbl = ((tbl_va & 0xCE000000u) == 0u)
                       ? ee_ram_ptr(c, tbl_va & 0x01FFFFFFu, 32u)
                       : NULL;
    if (tbl) {
        int32_t cnt;
        memcpy(&cnt, tbl + 16, 4u);
        if (cnt <= 0) {
            c->r[2].d[0] = (uint64_t)(int64_t)-1;
            return;
        }
        uint32_t keys_va, vals_va;
        memcpy(&keys_va, tbl + 24, 4u);
        memcpy(&vals_va, tbl + 28, 4u);
        if (((keys_va | vals_va) & 0xCE000000u) == 0u) {
            uint32_t bytes = (uint32_t)cnt * 4u;
            uint8_t *kp = ee_ram_ptr(c, keys_va & 0x01FFFFFFu, bytes);
            uint8_t *vp = ee_ram_ptr(c, vals_va & 0x01FFFFFFu, bytes);
            if (kp && vp) {
                for (int32_t i = 0; i < cnt; i++) {
                    int32_t k;
                    memcpy(&k, kp + (uint32_t)i * 4u, 4u);
                    if (k == key) {
                        int32_t v;
                        memcpy(&v, vp + (uint32_t)i * 4u, 4u);
                        c->r[2].d[0] = (uint64_t)(int64_t)v;
                        return;
                    }
                }
                c->r[2].d[0] = (uint64_t)(int64_t)-1;
                return;
            }
        }
    }
    __real_fn_001334c8(c);
#else
    __real_fn_001334c8(c);
#endif
}

/* =========================================================================
 * Wave 7: Battle 60 FPS Lock — Native ARM wraps for top Core 0 battle
 * hotspots (35-50% of Core 0 battle CPU from rc_log_latest.txt):
 *   - fn_0027dfa0: cosf    (2.3-6.1% + rem_pio2f 2.2-3.5%)
 *   - fn_0027e1f0: sinf
 *   - fn_0027e2a8: tanf
 *   - fn_0027e050: fabsf
 *   - fn_0027e068: floorf
 *   - fn_0032c920: GS ALPHA_1 blend mode setter (8.6-13.5%)
 *   - fn_001bb9b8: RenderWare Im3D TriStrip VIF/GIF builder (5.7-11.1%)
 *   - fn_001bc650: RenderWare Im3D IndexedTri VIF/GIF builder (1.6-6.6%)
 *   - fn_001a3fb8: RenderWare DMA buffer flush (12.2-14.4%)
 * ========================================================================= */
#ifndef TOA_WAVE7_BATTLE_WRAPS
#define TOA_WAVE7_BATTLE_WRAPS 1
#endif

extern void __real_fn_0027dfa0(R5900Ctx *c);
void __wrap_fn_0027dfa0(R5900Ctx *c)
{
#if TOA_WAVE7_BATTLE_WRAPS
    float x;
    memcpy(&x, &c->fpr[12].u, 4u);
    float r = cosf(x);
    memcpy(&c->fpr[0].u, &r, 4u);
#else
    __real_fn_0027dfa0(c);
#endif
}

extern void __real_fn_0027e1f0(R5900Ctx *c);
void __wrap_fn_0027e1f0(R5900Ctx *c)
{
#if TOA_WAVE7_BATTLE_WRAPS
    float x;
    memcpy(&x, &c->fpr[12].u, 4u);
    float r = sinf(x);
    memcpy(&c->fpr[0].u, &r, 4u);
#else
    __real_fn_0027e1f0(c);
#endif
}

extern void __real_fn_0027e2a8(R5900Ctx *c);
void __wrap_fn_0027e2a8(R5900Ctx *c)
{
#if TOA_WAVE7_BATTLE_WRAPS
    float x;
    memcpy(&x, &c->fpr[12].u, 4u);
    float r = tanf(x);
    memcpy(&c->fpr[0].u, &r, 4u);
#else
    __real_fn_0027e2a8(c);
#endif
}

extern void __real_fn_0027e050(R5900Ctx *c);
void __wrap_fn_0027e050(R5900Ctx *c)
{
#if TOA_WAVE7_BATTLE_WRAPS
    c->fpr[0].u = c->fpr[12].u & 0x7FFFFFFFu;
#else
    __real_fn_0027e050(c);
#endif
}

extern void __real_fn_0027e068(R5900Ctx *c);
void __wrap_fn_0027e068(R5900Ctx *c)
{
#if TOA_WAVE7_BATTLE_WRAPS
    float x;
    memcpy(&x, &c->fpr[12].u, 4u);
    float r = floorf(x);
    memcpy(&c->fpr[0].u, &r, 4u);
#else
    __real_fn_0027e068(c);
#endif
}

extern void __real_fn_0032c920(R5900Ctx *c);
void __wrap_fn_0032c920(R5900Ctx *c)
{
#if TOA_WAVE7_BATTLE_WRAPS
    uint8_t mode = (uint8_t)(c->r[4].d[0] & 0xFFu);
    uint32_t gp  = (uint32_t)c->r[28].d[0];
    uint8_t *sp  = toa_fast_ptr(c, gp - 21700u, 4u);
    uint8_t *gp_p = toa_fast_ptr(c, gp - 23392u, 4u);
    if (!sp || !gp_p) { __real_fn_0032c920(c); return; }
    uint32_t state_va;
    memcpy(&state_va, sp, 4u);
    uint8_t *cache_p = toa_fast_ptr(c, state_va + 248u, 1u);
    if (!cache_p) { __real_fn_0032c920(c); return; }
    if (*cache_p == mode) return;
    if (mode > 3u) {
        *cache_p = 0xFFu;
        return;
    }
    *cache_p = mode;
    c->r[4].d[0] = (uint64_t)(int64_t)(int32_t)0x80000000u;
    c->r[5].d[0] = 2ull;
    __wrap_fn_001a5028(c);
    if ((uint32_t)c->r[2].d[0] == 0u) return;
    static const uint64_t k_alpha_vals[4] = {
        0x0000000000000044ull,
        0x0000000000000048ull,
        0x0000000000000042ull,
        0x00000080000000A4ull
    };
    uint32_t gif_va;
    memcpy(&gif_va, gp_p, 4u);
    toa_emit_qw(c, gif_va +  0u, 0x1000000000008001ull, 14ull);
    toa_emit_qw(c, gif_va + 16u, k_alpha_vals[mode],    66ull);
    gif_va += 32u;
    memcpy(gp_p, &gif_va, 4u);
#else
    __real_fn_0032c920(c);
#endif
}

static inline void toa_copy_vtx64(R5900Ctx *c, uint32_t dst_va, uint32_t src_va)
{
    uint8_t *dp = toa_fast_ptr(c, dst_va, 64u);
    uint8_t *sp = toa_fast_ptr(c, src_va, 64u);
    if (dp && sp) {
        memcpy(dp, sp, 64u);
        return;
    }
    for (uint32_t o = 0u; o < 64u; o += 16u) {
        R5900Reg128 q;
        rt_lq(c, src_va + o, &q);
        rt_sq(c, dst_va + o, &q);
    }
}

extern void __real_fn_001bb9b8(R5900Ctx *c);
void __wrap_fn_001bb9b8(R5900Ctx *c)
{
#if TOA_WAVE7_BATTLE_WRAPS
    uint32_t s4 = (uint32_t)c->r[4].d[0];
    uint32_t s7 = (uint32_t)c->r[5].d[0];
    uint32_t s1 = (uint32_t)c->r[6].d[0];
    uint32_t a3 = (uint32_t)c->r[7].d[0];
    uint32_t s3 = (a3 < 3u) ? 0u : (a3 - 2u);
    if (s3 == 0u) return;

    uint32_t gp = (uint32_t)c->r[28].d[0];
    uint8_t *gp_gif_p = toa_fast_ptr(c, gp - 23392u, 4u);
    uint8_t *gp_max_p = toa_fast_ptr(c, gp - 28380u, 4u);
    uint8_t *s4_p     = toa_fast_ptr(c, s4, 12u);
    uint8_t *t3_init  = toa_fast_ptr(c, 0x005080e0u, 16u);
    uint8_t *t3_next  = toa_fast_ptr(c, 0x00508040u, 16u);
    if (!gp_gif_p || !gp_max_p || !s4_p || !t3_init || !t3_next) {
        __real_fn_001bb9b8(c);
        return;
    }

    uint32_t s2 = 1u;
    while (s3 != 0u) {
        uint32_t max_tris;
        memcpy(&max_tris, gp_max_p, 4u);
        uint32_t s0 = (max_tris < s3) ? max_tris : s3;
        uint32_t fn_va, s4_8;
        memcpy(&fn_va, s4_p + 0, 4u);
        memcpy(&s4_8,  s4_p + 8, 4u);
        c->r[4].d[0] = 3ull;
        c->r[5].d[0] = 12ull;
        c->r[6].d[0] = (uint64_t)s0;
        c->r[7].d[0] = 5ull;
        c->r[8].d[0] = (uint64_t)s4_8;
        c->r[9].d[0] = (uint64_t)s7;
        rc_dispatch(c, fn_va);
        if ((uint32_t)c->r[2].d[0] == 0u || s0 == 0u) break;

        s3 -= s0;
        const uint8_t *trailer = t3_init;
        while (s0 != 0u) {
            uint32_t n = (s0 < 17u) ? s0 : 16u;
            s0 -= n;
            uint32_t qwc = n * 12u;
            uint32_t gif_va;
            memcpy(&gif_va, gp_gif_p, 4u);
            uint32_t total_bytes = (qwc + 3u) * 16u;
            uint64_t qw0_lo = 0x10000000ull | (uint64_t)(qwc + 2u);
            uint64_t qw0_hi = 0x0100040404000000ull | (uint64_t)n;
            uint64_t qw1_lo = 0xc000c00020000000ull;
            uint64_t qw1_hi = ((uint64_t)((qwc << 16) | 0x7c008000u)) << 32;

            uint8_t *dst  = toa_fast_ptr(c, gif_va, total_bytes);
            uint8_t *vsrc = toa_fast_ptr(c, s1, (n + 2u) * 64u);
            if (dst && vsrc) {
                memcpy(dst +  0, &qw0_lo, 8u);
                memcpy(dst +  8, &qw0_hi, 8u);
                memcpy(dst + 16, &qw1_lo, 8u);
                memcpy(dst + 24, &qw1_hi, 8u);
                dst += 32u;
                for (uint32_t i = 0u; i < n; i++) {
                    uint32_t a3_w = s2 ^ 3u;
                    memcpy(dst +   0u, vsrc,                64u);
                    memcpy(dst +  64u, vsrc + (s2   << 6),  64u);
                    memcpy(dst + 128u, vsrc + (a3_w << 6),  64u);
                    dst  += 192u;
                    vsrc += 64u;
                    s1   += 64u;
                    s2    = a3_w;
                }
                memcpy(dst, trailer, 16u);
                gif_va += total_bytes;
                memcpy(gp_gif_p, &gif_va, 4u);
            } else {
                toa_emit_qw(c, gif_va +  0u, qw0_lo, qw0_hi);
                toa_emit_qw(c, gif_va + 16u, qw1_lo, qw1_hi);
                gif_va += 32u;
                for (uint32_t i = 0u; i < n; i++) {
                    uint32_t a3_w = s2 ^ 3u;
                    toa_copy_vtx64(c, gif_va +   0u, s1);
                    toa_copy_vtx64(c, gif_va +  64u, s1 + (s2   << 6));
                    toa_copy_vtx64(c, gif_va + 128u, s1 + (a3_w << 6));
                    gif_va += 192u;
                    s1     += 64u;
                    s2      = a3_w;
                }
                uint64_t t_lo, t_hi;
                memcpy(&t_lo, trailer + 0, 8u);
                memcpy(&t_hi, trailer + 8, 8u);
                toa_emit_qw(c, gif_va, t_lo, t_hi);
                gif_va += 16u;
                memcpy(gp_gif_p, &gif_va, 4u);
            }
            trailer = t3_next;
        }
        fn_001ba8f0(c);
    }
#else
    __real_fn_001bb9b8(c);
#endif
}

extern void __real_fn_001bc650(R5900Ctx *c);
void __wrap_fn_001bc650(R5900Ctx *c)
{
#if TOA_WAVE7_BATTLE_WRAPS
    uint32_t s4 = (uint32_t)c->r[4].d[0];
    uint32_t s7 = (uint32_t)c->r[5].d[0];
    uint32_t s1 = (uint32_t)c->r[6].d[0];
    uint32_t s2 = (uint32_t)c->r[7].d[0];
    uint32_t t0 = (uint32_t)c->r[8].d[0];
    uint32_t s3 = t0 / 3u;
    if (s3 == 0u) return;

    uint32_t gp = (uint32_t)c->r[28].d[0];
    uint8_t *gp_gif_p = toa_fast_ptr(c, gp - 23392u, 4u);
    uint8_t *gp_max_p = toa_fast_ptr(c, gp - 28380u, 4u);
    uint8_t *s4_p     = toa_fast_ptr(c, s4, 12u);
    uint8_t *t3_init  = toa_fast_ptr(c, 0x005080e0u, 16u);
    uint8_t *t3_next  = toa_fast_ptr(c, 0x00508040u, 16u);
    if (!gp_gif_p || !gp_max_p || !s4_p || !t3_init || !t3_next) {
        __real_fn_001bc650(c);
        return;
    }

    while (s3 != 0u) {
        uint32_t max_tris;
        memcpy(&max_tris, gp_max_p, 4u);
        uint32_t s0 = (max_tris < s3) ? max_tris : s3;
        uint32_t fn_va, s4_8;
        memcpy(&fn_va, s4_p + 0, 4u);
        memcpy(&s4_8,  s4_p + 8, 4u);
        c->r[4].d[0] = 3ull;
        c->r[5].d[0] = 12ull;
        c->r[6].d[0] = (uint64_t)s0;
        c->r[7].d[0] = 5ull;
        c->r[8].d[0] = (uint64_t)s4_8;
        c->r[9].d[0] = (uint64_t)s7;
        rc_dispatch(c, fn_va);
        if ((uint32_t)c->r[2].d[0] == 0u || s0 == 0u) break;

        s3 -= s0;
        const uint8_t *trailer = t3_init;
        while (s0 != 0u) {
            uint32_t n = (s0 < 17u) ? s0 : 16u;
            s0 -= n;
            uint32_t qwc = n * 12u;
            uint32_t gif_va;
            memcpy(&gif_va, gp_gif_p, 4u);
            uint32_t total_bytes = (qwc + 3u) * 16u;
            uint64_t qw0_lo = 0x10000000ull | (uint64_t)(qwc + 2u);
            uint64_t qw0_hi = 0x0100040404000000ull | (uint64_t)n;
            uint64_t qw1_lo = 0xc000c00020000000ull;
            uint64_t qw1_hi = ((uint64_t)((qwc << 16) | 0x7c008000u)) << 32;

            uint8_t *dst  = toa_fast_ptr(c, gif_va, total_bytes);
            uint8_t *idxp = toa_fast_ptr(c, s2, n * 6u);
            if (dst && idxp && (s1 & 0xCE000000u) == 0u) {
                memcpy(dst +  0, &qw0_lo, 8u);
                memcpy(dst +  8, &qw0_hi, 8u);
                memcpy(dst + 16, &qw1_lo, 8u);
                memcpy(dst + 24, &qw1_hi, 8u);
                dst += 32u;
                for (uint32_t i = 0u; i < n; i++) {
                    uint16_t i0, i1, i2;
                    memcpy(&i0, idxp + 0, 2u);
                    memcpy(&i1, idxp + 2, 2u);
                    memcpy(&i2, idxp + 4, 2u);
                    idxp += 6u;
                    s2   += 6u;
                    uint8_t *v0 = ee_ram_ptr(c, (s1 + ((uint32_t)i0 << 6)) & 0x01FFFFFFu, 64u);
                    uint8_t *v1 = ee_ram_ptr(c, (s1 + ((uint32_t)i1 << 6)) & 0x01FFFFFFu, 64u);
                    uint8_t *v2 = ee_ram_ptr(c, (s1 + ((uint32_t)i2 << 6)) & 0x01FFFFFFu, 64u);
                    if (v0 && v1 && v2) {
                        memcpy(dst +   0u, v0, 64u);
                        memcpy(dst +  64u, v1, 64u);
                        memcpy(dst + 128u, v2, 64u);
                    } else {
                        toa_copy_vtx64(c, gif_va + 32u + i * 192u +   0u, s1 + ((uint32_t)i0 << 6));
                        toa_copy_vtx64(c, gif_va + 32u + i * 192u +  64u, s1 + ((uint32_t)i1 << 6));
                        toa_copy_vtx64(c, gif_va + 32u + i * 192u + 128u, s1 + ((uint32_t)i2 << 6));
                    }
                    dst += 192u;
                }
                memcpy(dst, trailer, 16u);
                gif_va += total_bytes;
                memcpy(gp_gif_p, &gif_va, 4u);
            } else {
                toa_emit_qw(c, gif_va +  0u, qw0_lo, qw0_hi);
                toa_emit_qw(c, gif_va + 16u, qw1_lo, qw1_hi);
                gif_va += 32u;
                for (uint32_t i = 0u; i < n; i++) {
                    uint16_t i0 = (uint16_t)rt_lh(c, s2 + 0u);
                    uint16_t i1 = (uint16_t)rt_lh(c, s2 + 2u);
                    uint16_t i2 = (uint16_t)rt_lh(c, s2 + 4u);
                    s2 += 6u;
                    toa_copy_vtx64(c, gif_va +   0u, s1 + ((uint32_t)i0 << 6));
                    toa_copy_vtx64(c, gif_va +  64u, s1 + ((uint32_t)i1 << 6));
                    toa_copy_vtx64(c, gif_va + 128u, s1 + ((uint32_t)i2 << 6));
                    gif_va += 192u;
                }
                uint64_t t_lo, t_hi;
                memcpy(&t_lo, trailer + 0, 8u);
                memcpy(&t_hi, trailer + 8, 8u);
                toa_emit_qw(c, gif_va, t_lo, t_hi);
                gif_va += 16u;
                memcpy(gp_gif_p, &gif_va, 4u);
            }
            trailer = t3_next;
        }
        fn_001ba8f0(c);
    }
#else
    __real_fn_001bc650(c);
#endif
}

static inline void toa_flush_ring_1a3fb8(R5900Ctx *c, uint8_t *b, uint16_t ring_cap)
{
    uint16_t head, tail;
    memcpy(&head, b + 136, 2u); /* gp - 23256 */
    memcpy(&tail, b + 138, 2u); /* gp - 23254 */
    if (head == tail) return;
    uint16_t z = 0u;
    memcpy(b + 136, &z, 2u);
    memcpy(b + 138, &z, 2u);
    uint32_t a0 = head;
    while (a0 != tail) {
        uint32_t ring_arr;
        memcpy(&ring_arr, b + 132, 4u); /* gp - 23260 */
        uint8_t *ent_p = toa_fast_ptr(c, ring_arr + (a0 << 2), 4u);
        uint32_t obj_va = 0u;
        if (ent_p) memcpy(&obj_va, ent_p, 4u);
        else obj_va = rt_lw(c, ring_arr + (a0 << 2));
        uint8_t *cnt_p = toa_fast_ptr(c, obj_va + 4u, 4u);
        int32_t s0 = 0;
        if (cnt_p) {
            memcpy(&s0, cnt_p, 4u);
            uint32_t zero32 = 0u;
            memcpy(cnt_p, &zero32, 4u);
        } else {
            s0 = (int32_t)rt_lw(c, obj_va + 4u);
            rt_sw(c, obj_va + 4u, 0u);
        }
        while (s0 > 0) {
            int32_t chunk = (s0 > 0xFFFF) ? 0xFFFF : s0;
            s0 -= 0xFFFF;
            memcpy(&ring_arr, b + 132, 4u);
            ent_p = toa_fast_ptr(c, ring_arr + (a0 << 2), 4u);
            if (ent_p) memcpy(&obj_va, ent_p, 4u);
            else obj_va = rt_lw(c, ring_arr + (a0 << 2));
            c->r[4].d[0] = (uint64_t)(int64_t)(int32_t)obj_va;
            c->r[5].d[0] = (uint64_t)(int64_t)(int32_t)(((uint32_t)chunk << 12) | 0x42u);
            __wrap_fn_001a4648(c);
        }
        a0 = (a0 + 1u) & 0xFFFFu;
        if (a0 == ring_cap) a0 = 0u;
    }
}

extern void __real_fn_001a3fb8(R5900Ctx *c);
void __wrap_fn_001a3fb8(R5900Ctx *c)
{
#if TOA_WAVE7_BATTLE_WRAPS
    uint32_t gp = (uint32_t)c->r[28].d[0];
    uint8_t *b = toa_fast_ptr(c, gp - 23392u, 140u);
    uint8_t *cap_p = toa_fast_ptr(c, gp - 28642u, 2u);
    if (!b || !cap_p) { __real_fn_001a3fb8(c); return; }
    uint16_t ring_cap;
    memcpy(&ring_cap, cap_p, 2u);

    uint32_t cur_mode;
    memcpy(&cur_mode, b + 108, 4u); /* gp - 23284 */
    if (cur_mode == 0u) {
        toa_flush_ring_1a3fb8(c, b, ring_cap);
        return;
    }

    uint32_t gif_ptr, g1, spr_base, ram_cur;
    memcpy(&gif_ptr,  b +  0, 4u); /* gp - 23392 */
    memcpy(&g1,       b +  4, 4u); /* gp - 23388 */
    memcpy(&spr_base, b + 28, 4u); /* gp - 23364 */
    memcpy(&ram_cur,  b + 32, 4u); /* gp - 23360 */

    if ((int32_t)cur_mode < 0) {
        uint32_t cur_a508;
        memcpy(&cur_a508, b + 104, 4u); /* gp - 23288 */
        uint32_t qwc = ((ram_cur - cur_a508) + (gif_ptr - spr_base)) >> 4;
        uint32_t a0 = qwc - 1u;
        if (a0 == 0u) {
            ram_cur -= 16u;
            memcpy(b + 32, &ram_cur, 4u);
        } else {
            uint64_t lo = (uint64_t)(a0 | 0x10000000u);
            uint64_t hi = ((uint64_t)(a0 | 0x50000000u)) << 32;
            toa_emit_qw(c, cur_a508 | 0x20000000u, lo, hi);
        }
        uint32_t z = 0u;
        memcpy(b + 104, &z, 4u);
        cur_mode &= 0x7FFFFFFFu;
        memcpy(b + 108, &cur_mode, 4u);
        memcpy(&g1, b + 4, 4u);
    }

    if (g1 != 0u) {
        if (cur_mode == 258u) {
            toa_emit_qw(c, gif_ptr, 0x70000000ull, 0ull);
            gif_ptr += 16u;
            memcpy(b + 0, &gif_ptr, 4u);
        } else {
            toa_emit_qw(c, g1, 0x70000000ull, 0ull);
            toa_emit_qw(c, gif_ptr +  0u, 0x70000003ull, 0x5000000211000000ull);
            toa_emit_qw(c, gif_ptr + 16u, 0x1000000000008001ull, 14ull);
            toa_emit_qw(c, gif_ptr + 32u, 0ull, 127ull);
            toa_emit_qw(c, gif_ptr + 48u, 0x13000000ull, 0x06000000ull);
            gif_ptr += 64u;
            memcpy(b + 0, &gif_ptr, 4u);
        }
    } else {
        toa_emit_qw(c, gif_ptr, 0x70000000ull, 0x06000000ull);
        gif_ptr += 16u;
        memcpy(b + 0, &gif_ptr, 4u);
    }

    uint32_t zero32 = 0u;
    memcpy(b + 8, &zero32, 4u); /* gp - 23384 */

    uint32_t a3 = (gif_ptr != 0u) ? (gif_ptr - spr_base) : 0u;
    if (a3 != 0u) {
        uint8_t *spr_src = toa_fast_ptr(c, spr_base, a3);
        uint8_t *ram_dst = toa_fast_ptr(c, ram_cur,  a3);
        if (spr_src && ram_dst) {
            memcpy(ram_dst, spr_src, a3);
        } else {
            for (uint32_t o = 0u; o < a3; o += 16u) {
                R5900Reg128 q;
                rt_lq(c, spr_base + o, &q);
                rt_sq(c, ram_cur  + o, &q);
            }
        }
        ram_cur += a3;
        spr_base ^= 0x2000u;
        gif_ptr = spr_base;
        memcpy(b + 32, &ram_cur,  4u);
        memcpy(b +  0, &gif_ptr,  4u);
        memcpy(b + 28, &spr_base, 4u);
    }

    uint32_t pend_cc;
    memcpy(&pend_cc, b + 44, 4u); /* gp - 23348 */
    if (pend_cc != 0u) {
        uint32_t pend_c8, pend_d0, pend_c4;
        memcpy(&pend_c8, b + 40, 4u); /* gp - 23352 */
        memcpy(&pend_d0, b + 48, 4u); /* gp - 23344 */
        memcpy(&pend_c4, b + 36, 4u); /* gp - 23356 */
        if (pend_c8 != 0u) {
            uint8_t *dp = toa_fast_ptr(c, pend_d0, 16u);
            uint32_t w0 = 4385u, w2 = 290u;
            if (dp) {
                memcpy(dp +  0, &w0,      4u);
                memcpy(dp +  4, &pend_c4, 4u);
                memcpy(dp +  8, &w2,      4u);
                memcpy(dp + 12, &pend_c8, 4u);
            } else {
                rt_sw(c, pend_d0 +  0u, w0);
                rt_sw(c, pend_d0 +  4u, pend_c4);
                rt_sw(c, pend_d0 +  8u, w2);
                rt_sw(c, pend_d0 + 12u, pend_c8);
            }
            pend_d0 += 8u;
            memcpy(b + 48, &pend_d0, 4u);
        } else {
            uint8_t *dp = toa_fast_ptr(c, pend_d0, 8u);
            if (dp) {
                memcpy(dp + 0, &pend_cc, 4u);
                memcpy(dp + 4, &pend_c4, 4u);
            } else {
                rt_sw(c, pend_d0 + 0u, pend_cc);
                rt_sw(c, pend_d0 + 4u, pend_c4);
            }
        }
    }

    uint32_t tag_ptr, cur_500, cur_504, cur_50c;
    memcpy(&tag_ptr, b +  92, 4u); /* gp - 23300 */
    memcpy(&cur_500, b +  96, 4u); /* gp - 23296 */
    memcpy(&cur_504, b + 100, 4u); /* gp - 23292 */
    memcpy(&cur_50c, b + 108, 4u); /* gp - 23284 */
    memcpy(b + 48, &tag_ptr, 4u);  /* gp - 23344 */
    memcpy(b + 36, &cur_500, 4u);  /* gp - 23356 */
    memcpy(b + 44, &cur_50c, 4u);  /* gp - 23348 */
    memcpy(b + 40, &cur_504, 4u);  /* gp - 23352 */
    tag_ptr += (cur_504 != 0u) ? 16u : 8u;
    memcpy(b + 92, &tag_ptr, 4u);

    memcpy(b +   4, &zero32, 4u); /* gp - 23388 */
    memcpy(b +   0, &zero32, 4u); /* gp - 23392 */
    memcpy(b +  96, &zero32, 4u); /* gp - 23296 */
    memcpy(b + 100, &zero32, 4u); /* gp - 23292 */
    memcpy(b + 108, &zero32, 4u); /* gp - 23284 */

    toa_flush_ring_1a3fb8(c, b, ring_cap);
#else
    __real_fn_001a3fb8(c);
#endif
}

/* =========================================================================
 * Wave 9: Core 0 Battle 60 FPS Lock (TOA_WAVE9_CORE0_WRAPS)
 * Native ARM wraps for the top Core 0 hotspots identified post-Wave 8:
 *   - fn_001a37d8 (RenderWare _rwDMAInterruptHandler DMA ring dispatcher)
 *   - fn_001a4990 (RenderWare DMA packet kick + 320-byte SPR zero-fill)
 *   - fn_001db278 (CRI ADX 2ch stereo encrypted ADPCM software decoder)
 *   - fn_0032cb70 (Fog render state setter)
 *   - fn_00363ef0 (Linked-list vtable updater loop)
 *   - fn_00205d08 (6-slot subsystem callback dispatcher)
 * ========================================================================= */
#ifndef TOA_WAVE9_CORE0_WRAPS
#define TOA_WAVE9_CORE0_WRAPS 1
#endif

extern void fn_001a4430(R5900Ctx *c);
extern void fn_001a73c0(R5900Ctx *c);

extern void __real_fn_001a37d8(R5900Ctx *c);
void __wrap_fn_001a37d8(R5900Ctx *c)
{
#if TOA_WAVE9_CORE0_WRAPS
    int32_t t9 = (int32_t)c->r[4].d[0];
    uint32_t saved_gp = 0u;
    uint32_t gp = (uint32_t)c->r[28].d[0];
    if (t9 != -1) {
        saved_gp = gp;
        gp = rt_lw(c, gp - 23252u);
        c->r[28].d[0] = (uint64_t)(int64_t)(int32_t)gp;
    }

    uint8_t *b = toa_fast_ptr(c, gp - 23392u, 140u);
    if (!b) {
        if (t9 != -1) c->r[28].d[0] = (uint64_t)(int64_t)(int32_t)saved_gp;
        __real_fn_001a37d8(c);
        return;
    }

    /* b offsets relative to (gp - 23392):
     * +14  = gp - 23378 (u8 kick_cnt)
     * +15  = gp - 23377 (u8 paused)
     * +16  = gp - 23376 (u8 fence_flag)
     * +112 = gp - 23280 (u8 dma_busy)
     * +116 = gp - 23276 (u32 fence_arg)
     * +120 = gp - 23272 (u32 read_ptr)
     * +124 = gp - 23268 (u32 write_ptr)
     */
    if ((uint32_t)(t9 - 1) < 2u && b[112] != 0u) {
        b[112]--;
    }

    while (b[112] == 0u && b[15] == 0u) {
        uint32_t rd_ptr, wr_ptr;
        memcpy(&rd_ptr, b + 120, 4u);
        memcpy(&wr_ptr, b + 124, 4u);
        if (rd_ptr == wr_ptr) break;

        uint32_t cmd, arg;
        uint8_t *ep = toa_fast_ptr(c, rd_ptr, 8u);
        if (ep) {
            memcpy(&cmd, ep + 0, 4u);
            memcpy(&arg, ep + 4, 4u);
        } else {
            cmd = rt_lw(c, rd_ptr + 0u);
            arg = rt_lw(c, rd_ptr + 4u);
        }
        uint32_t op = cmd & 0xFFu;

        if (op == 1u) {
            /* VIF1 DMA kick */
            if (cmd & 0x300u) {
                rt_sw(c, 0x10009030u, arg);
                rt_sw(c, 0x10009020u, 0u);
                rt_sw(c, 0x10009000u, ((cmd & 0x1300u) >> 6) | 0x101u);
            } else {
                rt_sw(c, 0x10009010u, arg);
                rt_sw(c, 0x10009020u, (cmd & 0x0FFFF000u) >> 12);
                rt_sw(c, 0x10009000u, 0x101u);
            }
            b[112]++;
            memcpy(&rd_ptr, b + 120, 4u);
            rd_ptr += 8u;
            memcpy(b + 120, &rd_ptr, 4u);
        } else if (op == 2u) {
            /* GIF DMA kick (MMIO always ready in HLE, no spin-poll needed) */
            rt_sw(c, 0x10003010u, 0u);
            if (cmd & 0x300u) {
                rt_sw(c, 0x1000A030u, arg);
                rt_sw(c, 0x1000A020u, 0u);
                rt_sw(c, 0x1000A000u, ((cmd & 0x1300u) >> 6) | 0x100u);
            } else {
                rt_sw(c, 0x1000A010u, arg);
                rt_sw(c, 0x1000A020u, (cmd & 0x0FFFF000u) >> 12);
                rt_sw(c, 0x1000A000u, 0x100u);
            }
            b[112]++;
            memcpy(&rd_ptr, b + 120, 4u);
            rd_ptr += 8u;
            memcpy(b + 120, &rd_ptr, 4u);
        } else if (op == 33u) {
            /* Sync VIF1 + GIF pair */
            R5900Reg128 q;
            q.d[0] = 0x0000000006008000ull;
            q.d[1] = 0ull;
            rt_sq(c, 0x10005000u, &q);
            rt_sw(c, 0x10003010u, 4u);
            uint32_t gif_tadr = rt_lw(c, rd_ptr + 12u);
            rt_sw(c, 0x1000A030u, gif_tadr);
            rt_sw(c, 0x1000A020u, 0u);
            rt_sw(c, 0x1000A000u, 0x104u);
            rt_sw(c, 0x10009030u, arg);
            rt_sw(c, 0x10009020u, 0u);
            rt_sw(c, 0x10009000u, 0x145u);
            memcpy(&rd_ptr, b + 120, 4u);
            rd_ptr += 16u;
            memcpy(b + 120, &rd_ptr, 4u);
            b[112] = (uint8_t)(b[112] + 2u);
        } else if (op == 64u || op == 65u) {
            b[15] = 1u;
            memcpy(b + 116, &arg, 4u);
            b[16] = (op == 65u) ? 1u : 0u;
            b[14]--;
            rd_ptr += 8u;
            memcpy(b + 120, &rd_ptr, 4u);
        } else if (op == 66u) {
            uint32_t cnt = (cmd & 0x0FFFF000u) >> 12;
            uint32_t dec = (cnt != 0u) ? cnt : 1u;
            uint8_t *cp = toa_fast_ptr(c, arg, 4u);
            if (cp) {
                uint32_t cur;
                memcpy(&cur, cp, 4u);
                cur -= dec;
                memcpy(cp, &cur, 4u);
            } else {
                rt_sw(c, arg, rt_lw(c, arg) - dec);
            }
            rd_ptr += 8u;
            memcpy(b + 120, &rd_ptr, 4u);
        } else if (op == 79u) {
            c->r[4].d[0] = (t9 != -1) ? 1ull : 0ull;
            rc_dispatch(c, arg);
            b[112] = ((uint32_t)c->r[2].d[0] == 0u) ? 1u : 0u;
            memcpy(&rd_ptr, b + 120, 4u);
            rd_ptr += 8u;
            memcpy(b + 120, &rd_ptr, 4u);
        } else if (op == 127u) {
            memcpy(b + 120, &arg, 4u);
        } else {
            /* op == 67 or unknown: advance 8 bytes */
            rd_ptr += 8u;
            memcpy(b + 120, &rd_ptr, 4u);
        }
    }

    if (t9 != -1) {
        c->r[28].d[0] = (uint64_t)(int64_t)(int32_t)saved_gp;
    }
    c->r[2].d[0] = (uint64_t)(int64_t)(-1);
#else
    __real_fn_001a37d8(c);
#endif
}

extern void __real_fn_001a4990(R5900Ctx *c);
void __wrap_fn_001a4990(R5900Ctx *c)
{
#if TOA_WAVE9_CORE0_WRAPS
    uint32_t s0 = (uint32_t)c->r[4].d[0];
    uint32_t s1 = (uint32_t)c->r[5].d[0] & 0xFFu;
    uint32_t gp = (uint32_t)c->r[28].d[0];

    c->r[4].d[0] = 0ull;
    c->r[5].d[0] = 24ull;
    __wrap_fn_001a5028(c);

    uint8_t *b = toa_fast_ptr(c, gp - 23392u, 140u);
    if (!b) { __real_fn_001a4990(c); return; }

    uint32_t gif_va;
    memcpy(&gif_va, b + 0, 4u); /* gp - 23392 */

    static const uint64_t k_hdr[8] = {
        0x0000000010000017ull, 0x5000000211000000ull,
        0x1000000000008001ull, 0x000000000000000Eull,
        0x0000000000000000ull, 0x000000000000007Full,
        0x0000000000000000ull, 0x0000000013000000ull
    };
    uint8_t *dst = toa_fast_ptr(c, gif_va, 384u);
    if (dst) {
        memcpy(dst, k_hdr, 64u);
        memset(dst + 64u, 0, 320u);
    } else {
        for (uint32_t i = 0u; i < 4u; i++) {
            toa_emit_qw(c, gif_va + i * 16u, k_hdr[i * 2u], k_hdr[i * 2u + 1u]);
        }
        for (uint32_t i = 4u; i < 24u; i++) {
            toa_emit_qw(c, gif_va + i * 16u, 0ull, 0ull);
        }
    }
    gif_va += 384u;
    memcpy(b + 0, &gif_va, 4u);

    if (b[128] != 0u) { /* gp - 23264 */
        fn_001a4430(c);
    }
    b[128] = 1u;

    c->r[4].d[0] = (uint64_t)(int64_t)(int32_t)s0;
    c->r[5].d[0] = (s1 & 1u) ? 65ull : 64ull;
    __wrap_fn_001a4648(c);

    b[14]++; /* gp - 23378 */
    if (b[112] == 0u && b[15] == 0u) { /* gp - 23280, gp - 23377 */
        c->r[4].d[0] = (uint64_t)(int64_t)(-1);
        __wrap_fn_001a37d8(c);
    }
#else
    __real_fn_001a4990(c);
#endif
}

extern void __real_fn_001db278(R5900Ctx *c);
void __wrap_fn_001db278(R5900Ctx *c)
{
#if TOA_WAVE9_CORE0_WRAPS
    uint32_t src_va   = (uint32_t)c->r[4].d[0];
    int32_t  nframes  = (int32_t)c->r[5].d[0];
    uint32_t dst_l_va = (uint32_t)c->r[6].d[0];
    uint32_t hist_l_va= (uint32_t)c->r[7].d[0];
    uint32_t dst_r_va = (uint32_t)c->r[8].d[0];
    uint32_t hist_r_va= (uint32_t)c->r[9].d[0];
    int32_t  coeff1   = (int32_t)(int16_t)(uint16_t)c->r[10].d[0];
    int32_t  coeff2   = (int32_t)(int16_t)(uint16_t)c->r[11].d[0];
    uint32_t sp       = (uint32_t)c->r[29].d[0];

    int32_t npairs = nframes / 2;
    uint32_t key_va   = rt_lw(c, sp + 0u);
    int32_t  key_mult = (int32_t)(int16_t)rt_lh(c, sp + 8u);
    int32_t  key_add  = (int32_t)(int16_t)rt_lh(c, sp + 16u);

    uint8_t *hl_p  = toa_fast_ptr(c, hist_l_va, 4u);
    uint8_t *hr_p  = toa_fast_ptr(c, hist_r_va, 4u);
    uint8_t *key_p = toa_fast_ptr(c, key_va, 2u);
    uint8_t *tbl_p = toa_fast_ptr(c, 0x0056cdf0u, 64u);
    if (!hl_p || !hr_p || !key_p || !tbl_p) {
        __real_fn_001db278(c);
        return;
    }

    int16_t hl[2], hr[2];
    memcpy(hl, hl_p, 4u);
    memcpy(hr, hr_p, 4u);
    int32_t s1_l = hl[0], s2_l = hl[1];
    int32_t s1_r = hr[0], s2_r = hr[1];

    if (npairs > 0) {
        uint8_t *src_p  = toa_fast_ptr(c, src_va,   (uint32_t)npairs * 36u);
        uint8_t *dstl_p = toa_fast_ptr(c, dst_l_va, (uint32_t)npairs * 64u);
        uint8_t *dstr_p = toa_fast_ptr(c, dst_r_va, (uint32_t)npairs * 64u);
        if (!src_p || !dstl_p || !dstr_p) {
            __real_fn_001db278(c);
            return;
        }
        const int32_t *nib_tbl = (const int32_t *)tbl_p;
        uint16_t key;
        memcpy(&key, key_p, 2u);
        int16_t *out_l = (int16_t *)dstl_p;
        int16_t *out_r = (int16_t *)dstr_p;

        for (int32_t blk = 0; blk < npairs; blk++) {
            int16_t hdr_l = (int16_t)(((uint32_t)src_p[0] << 8) | src_p[1]);
            if (hdr_l < 0) {
                c->r[2].d[0] = (uint64_t)(int64_t)(blk * 2);
                return;
            }
            int32_t scale_l = (((int32_t)hdr_l ^ (int32_t)key) & 0x1FFF) + 1;
            key = (uint16_t)(((int32_t)key * key_mult + key_add) & 0x7FFF);
            memcpy(key_p, &key, 2u);

            int16_t hdr_r = (int16_t)(((uint32_t)src_p[18] << 8) | src_p[19]);
            if (hdr_r < 0) {
                c->r[2].d[0] = (uint64_t)(int64_t)(blk * 2);
                return;
            }
            int32_t scale_r = (((int32_t)hdr_r ^ (int32_t)key) & 0x1FFF) + 1;
            key = (uint16_t)(((int32_t)key * key_mult + key_add) & 0x7FFF);
            memcpy(key_p, &key, 2u);

            const uint8_t *pl = src_p + 2;
            const uint8_t *pr = src_p + 20;
            for (int j = 0; j < 16; j++) {
                uint8_t bl = pl[j];
                uint8_t br = pr[j];

                int32_t nl0 = ((int32_t)(int8_t)bl) >> 4;
                int32_t pred_l0 = (coeff1 * s1_l + coeff2 * s2_l) >> 12;
                int32_t smp_l0 = pred_l0 + nl0 * scale_l;
                if (smp_l0 > 32767) smp_l0 = 32767;
                else if (smp_l0 < -32768) smp_l0 = -32768;
                s2_l = s1_l; s1_l = smp_l0;
                *out_l++ = (int16_t)smp_l0;

                int32_t nr0 = ((int32_t)(int8_t)br) >> 4;
                int32_t pred_r0 = (coeff1 * s1_r + coeff2 * s2_r) >> 12;
                int32_t smp_r0 = pred_r0 + nr0 * scale_r;
                if (smp_r0 > 32767) smp_r0 = 32767;
                else if (smp_r0 < -32768) smp_r0 = -32768;
                s2_r = s1_r; s1_r = smp_r0;
                *out_r++ = (int16_t)smp_r0;

                int32_t nl1 = nib_tbl[bl & 0x0Fu];
                int32_t pred_l1 = (coeff1 * s1_l + coeff2 * s2_l) >> 12;
                int32_t smp_l1 = pred_l1 + nl1 * scale_l;
                if (smp_l1 > 32767) smp_l1 = 32767;
                else if (smp_l1 < -32768) smp_l1 = -32768;
                s2_l = s1_l; s1_l = smp_l1;
                *out_l++ = (int16_t)smp_l1;

                int32_t nr1 = nib_tbl[br & 0x0Fu];
                int32_t pred_r1 = (coeff1 * s1_r + coeff2 * s2_r) >> 12;
                int32_t smp_r1 = pred_r1 + nr1 * scale_r;
                if (smp_r1 > 32767) smp_r1 = 32767;
                else if (smp_r1 < -32768) smp_r1 = -32768;
                s2_r = s1_r; s1_r = smp_r1;
                *out_r++ = (int16_t)smp_r1;
            }
            src_p += 36;
        }
    }

    hl[0] = (int16_t)s1_l; hl[1] = (int16_t)s2_l;
    hr[0] = (int16_t)s1_r; hr[1] = (int16_t)s2_r;
    memcpy(hl_p, hl, 4u);
    memcpy(hr_p, hr, 4u);
    c->r[2].d[0] = (uint64_t)(int64_t)nframes;
#else
    __real_fn_001db278(c);
#endif
}

#ifndef TOA_WAVE23_WRAP_32CB50
#define TOA_WAVE23_WRAP_32CB50 1 /* Native C RenderWare state-20 setter called per-mesh in fn_00209bcc */
#endif
extern void __real_fn_0032cb50(R5900Ctx *c);
void __wrap_fn_0032cb50(R5900Ctx *c)
{
#if TOA_WAVE23_WRAP_32CB50
    uint8_t *fn_p = toa_fast_ptr(c, 0x005e8c48u, 4u);
    if (!fn_p) { __real_fn_0032cb50(c); return; }
    uint32_t rs_fn;
    memcpy(&rs_fn, fn_p, 4u);
    uint32_t a0 = (uint32_t)c->r[4].d[0];
    c->r[4].d[0] = 20ull;
    c->r[5].d[0] = (a0 == 0u) ? 1ull : 2ull;
    rc_dispatch(c, rs_fn);
#else
    __real_fn_0032cb50(c);
#endif
}

extern void __real_fn_0032cb70(R5900Ctx *c);
void __wrap_fn_0032cb70(R5900Ctx *c)
{
#if TOA_WAVE9_CORE0_WRAPS
    uint32_t s0 = (uint32_t)c->r[4].d[0];
    uint8_t *p = toa_fast_ptr(c, s0, 12u);
    uint8_t *fn_p = toa_fast_ptr(c, 0x005e8c48u, 4u);
    if (!p || !fn_p) { __real_fn_0032cb70(c); return; }

    uint32_t rs_fn;
    memcpy(&rs_fn, fn_p, 4u);
    if (p[4] == 0u) {
        c->r[4].d[0] = 14ull;
        c->r[5].d[0] = 0ull;
        rc_dispatch(c, rs_fn);
        return;
    }

    c->r[4].d[0] = 14ull;
    c->r[5].d[0] = 1ull;
    rc_dispatch(c, rs_fn);

    memcpy(&rs_fn, fn_p, 4u);
    uint32_t col = ((uint32_t)p[0] << 16) | ((uint32_t)p[1] << 8) | (uint32_t)p[2];
    c->r[4].d[0] = 15ull;
    c->r[5].d[0] = (uint64_t)col;
    rc_dispatch(c, rs_fn);

    uint32_t gp = (uint32_t)c->r[28].d[0];
    uint32_t g0 = rt_lw(c, gp - 21700u);
    uint32_t g1 = rt_lw(c, g0 + 116u);
    uint32_t fbits;
    memcpy(&fbits, p + 8, 4u);
    rt_sw(c, g1 + 136u, fbits);

    c->r[4].d[0] = 4ull;
    c->r[5].d[0] = (uint64_t)(int64_t)(int32_t)(s0 + 12u);
    fn_001a73c0(c);
#else
    __real_fn_0032cb70(c);
#endif
}

extern void __real_fn_00363ef0(R5900Ctx *c);
void __wrap_fn_00363ef0(R5900Ctx *c)
{
#if TOA_WAVE9_CORE0_WRAPS
    uint32_t a0 = (uint32_t)c->r[4].d[0];
    uint32_t s0 = rt_lw(c, a0 + 8u);
    while (s0 != 0u) {
        uint8_t *np = toa_fast_ptr(c, s0, 44u);
        uint32_t vt, fn_va;
        if (np) {
            memcpy(&vt, np, 4u);
            uint8_t *vp = toa_fast_ptr(c, vt + 20u, 4u);
            if (vp) memcpy(&fn_va, vp, 4u);
            else fn_va = rt_lw(c, vt + 20u);
        } else {
            vt = rt_lw(c, s0);
            fn_va = rt_lw(c, vt + 20u);
        }
        c->r[4].d[0] = (uint64_t)(int64_t)(int32_t)s0;
        rc_dispatch(c, fn_va);
        s0 = rt_lw(c, s0 + 40u);
    }
#else
    __real_fn_00363ef0(c);
#endif
}

extern void __real_fn_00205d08(R5900Ctx *c);
void __wrap_fn_00205d08(R5900Ctx *c)
{
#if TOA_WAVE9_CORE0_WRAPS
    uint32_t a0 = (uint32_t)c->r[4].d[0];
    uint32_t s0 = 0x005f2420u + a0 * 72u;
    uint32_t s1 = 0x00537798u + (a0 << 2);
    uint8_t *slots = toa_fast_ptr(c, s0, 72u);
    uint8_t *busy  = toa_fast_ptr(c, s1, 4u);
    uint8_t *cnt   = toa_fast_ptr(c, 0x00537778u + (a0 << 2), 4u);
    if (!slots || !busy || !cnt) { __real_fn_00205d08(c); return; }

    uint32_t s3 = 0u;
    uint32_t one = 1u, zero = 0u;
    for (uint32_t i = 0u; i < 6u; i++) {
        uint32_t fn_va, arg;
        memcpy(&fn_va, slots + i * 12u + 0u, 4u);
        memcpy(&arg,   slots + i * 12u + 4u, 4u);
        if (fn_va != 0u) {
            memcpy(busy, &one, 4u);
            c->r[4].d[0] = (uint64_t)(int64_t)(int32_t)arg;
            rc_dispatch(c, fn_va);
            memcpy(busy, &zero, 4u);
            s3 |= (uint32_t)c->r[2].d[0];
        }
    }
    uint32_t cv;
    memcpy(&cv, cnt, 4u);
    cv += 1u;
    memcpy(cnt, &cv, 4u);
    c->r[2].d[0] = (uint64_t)(int64_t)(int32_t)s3;
#else
    __real_fn_00205d08(c);
#endif
}

/* =========================================================================
 * Wave 10: Core 0 Battle 60 FPS Lock Part 2 (TOA_WAVE10_CORE0_WRAPS)
 * Native ARM wraps for the remaining top Core 0 hotspots (~42% of Core 0):
 *   - fn_001a4430 (21.4%): RenderWare DMA buffer flip & flush
 *   - fn_00330350 (11.6%): 4-slot pad actuator updater
 *   - fn_0019aac0 ( 5.3%): RwFrameUpdateObjects recursive bone hierarchy
 *   - fn_00367c50 ( 3.7%): Material/blend/texture render-state setter
 * ========================================================================= */
#ifndef TOA_WAVE10_CORE0_WRAPS
#define TOA_WAVE10_CORE0_WRAPS 1
#endif

#ifndef TOA_WAVE10_WRAP_1A4430
#define TOA_WAVE10_WRAP_1A4430 0 /* Disabled: spin-wait at 0x1a4508 needs recompiler IRQ/VBlank poll */
#endif

extern void fn_001038d8(R5900Ctx *c);
extern void fn_001100c8(R5900Ctx *c);
extern void fn_00334040(R5900Ctx *c);

#if TOA_WAVE10_WRAP_1A4430
extern void __real_fn_001a4430(R5900Ctx *c);
void __wrap_fn_001a4430(R5900Ctx *c)
{
    __wrap_fn_001a3fb8(c);

    uint32_t gp = (uint32_t)c->r[28].d[0];
    uint8_t *b = toa_fast_ptr(c, gp - 23392u, 140u);
    if (!b) { __real_fn_001a4430(c); return; }

    /* b offsets relative to (gp - 23392):
     * +0   = gp - 23392 (gif_ptr)
     * +4   = gp - 23388 (g1)
     * +36  = gp - 23356 (pend_c4)
     * +40  = gp - 23352 (pend_c8)
     * +44  = gp - 23348 (pend_cc)
     * +48  = gp - 23344 (pend_d0)
     * +56  = gp - 23336 (u32 buf[2])
     * +64  = gp - 23328 (u32 buf_sz)
     * +68  = gp - 23324 (u8 cur_idx)
     * +72  = gp - 23320 (u32 end_va)
     * +80  = gp - 23312 (u32 cur_end)
     * +84  = gp - 23308 (u32 cur_start)
     * +88  = gp - 23304 (u32 cur_start_m8)
     * +92  = gp - 23300 (u32 tag_ptr)
     * +112 = gp - 23280 (u8 dma_busy)
     * +120 = gp - 23272 (u32 read_ptr)
     * +124 = gp - 23268 (u32 write_ptr)
     */
    uint32_t pend_cc;
    memcpy(&pend_cc, b + 44, 4u);
    if (pend_cc != 0u) {
        uint32_t pend_c8, pend_d0, pend_c4;
        memcpy(&pend_c8, b + 40, 4u);
        memcpy(&pend_d0, b + 48, 4u);
        memcpy(&pend_c4, b + 36, 4u);
        if (pend_c8 != 0u) {
            uint8_t *dp = toa_fast_ptr(c, pend_d0, 16u);
            uint32_t w0 = 4385u, w2 = 290u;
            if (dp) {
                memcpy(dp +  0, &w0,      4u);
                memcpy(dp +  4, &pend_c4, 4u);
                memcpy(dp +  8, &w2,      4u);
                memcpy(dp + 12, &pend_c8, 4u);
            } else {
                rt_sw(c, pend_d0 +  0u, w0);
                rt_sw(c, pend_d0 +  4u, pend_c4);
                rt_sw(c, pend_d0 +  8u, w2);
                rt_sw(c, pend_d0 + 12u, pend_c8);
            }
        } else {
            uint8_t *dp = toa_fast_ptr(c, pend_d0, 8u);
            if (dp) {
                memcpy(dp + 0, &pend_cc, 4u);
                memcpy(dp + 4, &pend_c4, 4u);
            } else {
                rt_sw(c, pend_d0 + 0u, pend_cc);
                rt_sw(c, pend_d0 + 4u, pend_c4);
            }
        }
        memset(b + 36, 0, 16u);
    }

    uint32_t cur_end, cur_start;
    memcpy(&cur_end,   b + 80, 4u);
    memcpy(&cur_start, b + 84, 4u);
    uint32_t s2 = cur_end - cur_start;

    for (;;) {
        uint32_t rd_p, wr_p;
        memcpy(&rd_p, b + 120, 4u);
        memcpy(&wr_p, b + 124, 4u);
        uint32_t busy = (rd_p != wr_p || b[112] != 0u) ? 1u : 0u;
        uint32_t cb = rt_lw(c, gp - 28648u);
        if (cb != 0u) {
            c->r[4].d[0] = (uint64_t)busy;
            c->r[5].d[0] = (uint64_t)(int64_t)(int32_t)s2;
            rc_dispatch(c, cb);
        }
        if (busy == 0u) break;
    }

    uint8_t idx = b[68];
    uint32_t tag_ptr, cur_buf;
    memcpy(&tag_ptr, b + 92, 4u);
    memcpy(&cur_buf, b + 56 + ((uint32_t)idx << 2), 4u);
    memcpy(b + 124, &tag_ptr, 4u);
    memcpy(b + 120, &cur_buf, 4u);

    idx ^= 1u;
    b[68] = idx;
    uint32_t next_buf, buf_sz;
    memcpy(&next_buf, b + 56 + ((uint32_t)idx << 2), 4u);
    memcpy(&buf_sz,   b + 64, 4u);
    uint32_t end_va = next_buf + buf_sz;
    uint32_t p128 = next_buf + 128u;
    uint32_t p120 = next_buf + 120u;
    uint32_t zero32 = 0u;
    memcpy(b + 84, &p128,     4u);
    memcpy(b + 88, &p120,     4u);
    memcpy(b + 72, &end_va,   4u);
    memcpy(b + 92, &next_buf, 4u);
    memcpy(b + 80, &end_va,   4u);
    memcpy(b +  0, &zero32,   4u);
    memcpy(b +  4, &zero32,   4u);

    c->r[4].d[0] = (uint64_t)(int64_t)(int32_t)next_buf;
    c->r[5].d[0] = (uint64_t)(int64_t)(int32_t)(end_va - 1u);
    fn_001038d8(c);

    c->r[4].d[0] = (uint64_t)(int64_t)(-1);
    __wrap_fn_001a37d8(c);
}
#endif

extern void __real_fn_0019aac0(R5900Ctx *c);
static void toa_frame_update_19aac0(R5900Ctx *c, uint32_t s0, uint32_t s2)
{
    while (s0 != 0u) {
        uint8_t *fp = toa_fast_ptr(c, s0, 160u);
        if (!fp) {
            c->r[4].d[0] = (uint64_t)(int64_t)(int32_t)s0;
            c->r[5].d[0] = (uint64_t)(int64_t)(int32_t)s2;
            __real_fn_0019aac0(c);
            return;
        }
        uint32_t s1 = s2 | (uint32_t)fp[3];
        if (s1 & 4u) {
            uint32_t parent;
            memcpy(&parent, fp + 4, 4u);
            c->r[4].d[0] = (uint64_t)(int64_t)(int32_t)(s0 + 80u);
            c->r[5].d[0] = (uint64_t)(int64_t)(int32_t)(s0 + 16u);
            c->r[6].d[0] = (uint64_t)(int64_t)(int32_t)(parent + 80u);
            __wrap_fn_0018baf0(c);
            fp[3] &= 0xFBu;
        }
        uint32_t child, next;
        memcpy(&child, fp + 152, 4u);
        memcpy(&next,  fp + 156, 4u);
        if (child != 0u) {
            toa_frame_update_19aac0(c, child, s1);
        }
        s0 = next;
    }
}

void __wrap_fn_0019aac0(R5900Ctx *c)
{
#if TOA_WAVE10_CORE0_WRAPS
    uint32_t s0 = (uint32_t)c->r[4].d[0];
    uint32_t s2 = (uint32_t)c->r[5].d[0];
    if (s0 != 0u) {
        toa_frame_update_19aac0(c, s0, s2);
    }
#else
    __real_fn_0019aac0(c);
#endif
}

extern void __real_fn_00330350(R5900Ctx *c);
void __wrap_fn_00330350(R5900Ctx *c)
{
#if TOA_WAVE10_CORE0_WRAPS
    uint32_t gp = (uint32_t)c->r[28].d[0];
    uint32_t base = rt_lw(c, gp - 21624u);
    uint8_t *arr = toa_fast_ptr(c, base, 4u * 124u);
    if (!arr) { __real_fn_00330350(c); return; }

    for (uint32_t i = 0u; i < 4u; i++) {
        uint8_t *slot = arr + i * 124u;
        uint32_t f120, f112;
        memcpy(&f120, slot + 120, 4u);
        memcpy(&f112, slot + 112, 4u);
        if (f120 == 1u && f112 != 0u) {
            uint32_t a0, a1;
            memcpy(&a0, slot + 0, 4u);
            memcpy(&a1, slot + 4, 4u);
            c->r[4].d[0] = (uint64_t)(int64_t)(int32_t)a0;
            c->r[5].d[0] = (uint64_t)(int64_t)(int32_t)a1;
            c->r[6].d[0] = (uint64_t)(int64_t)(int32_t)(base + i * 124u + 100u);
            fn_001100c8(c);
            if ((uint32_t)c->r[2].d[0] == 1u) {
                uint32_t base2 = rt_lw(c, gp - 21624u);
                rt_sw(c, base2 + i * 124u + 112u, 0u);
                base = base2;
                arr = toa_fast_ptr(c, base, 4u * 124u);
                if (!arr) return;
            }
        }
    }
#else
    __real_fn_00330350(c);
#endif
}

extern void __real_fn_00367c50(R5900Ctx *c);
void __wrap_fn_00367c50(R5900Ctx *c)
{
#if TOA_WAVE10_CORE0_WRAPS
    uint32_t s1 = (uint32_t)c->r[4].d[0];
    uint8_t *p = toa_fast_ptr(c, s1, 36u);
    uint8_t *cur_p = toa_fast_ptr(c, 0x006389adu, 1u);
    uint8_t *fn_p  = toa_fast_ptr(c, 0x005e8c48u, 4u);
    if (!p || !cur_p || !fn_p) { __real_fn_00367c50(c); return; }

    int8_t b28 = (int8_t)p[28];
    if (b28 != (int8_t)cur_p[0]) {
        uint32_t arg = (b28 == 2) ? 2u : (b28 == 1) ? 1u : 0u;
        c->r[4].d[0] = (uint64_t)arg;
        __wrap_fn_0032c920(c);
        cur_p[0] = p[28];
    }

    uint32_t rs_fn;
    memcpy(&rs_fn, fn_p, 4u);
    int8_t b29 = (int8_t)p[29];
    uint32_t a1_29 = (b29 == 2) ? 3u : (b29 == 1) ? 2u : 1u;
    c->r[4].d[0] = 3ull;
    c->r[5].d[0] = (uint64_t)a1_29;
    rc_dispatch(c, rs_fn);

    memcpy(&rs_fn, fn_p, 4u);
    int8_t b30 = (int8_t)p[30];
    uint32_t a1_30 = (b30 == 2) ? 3u : (b30 == 1) ? 2u : 1u;
    c->r[4].d[0] = 4ull;
    c->r[5].d[0] = (uint64_t)a1_30;
    rc_dispatch(c, rs_fn);

    uint32_t tex;
    int16_t h24, h26;
    memcpy(&tex, p + 20, 4u);
    memcpy(&h24, p + 24, 2u);
    memcpy(&h26, p + 26, 2u);
    if (tex != 0u && h24 >= 0 && h26 >= 0) {
        c->r[4].d[0] = (uint64_t)(int64_t)(int32_t)tex;
        c->r[5].d[0] = (uint64_t)(int64_t)(int32_t)h24;
        c->r[6].d[0] = (uint64_t)(int64_t)(int32_t)h26;
    } else {
        c->r[4].d[0] = 0ull;
        c->r[5].d[0] = 0ull;
        c->r[6].d[0] = 0ull;
    }
    fn_00334040(c);

    uint32_t f32;
    memcpy(&f32, p + 32, 4u);
    if (f32 == 1u) {
        uint32_t gp = (uint32_t)c->r[28].d[0];
        uint8_t *fp = toa_fast_ptr(c, gp - 28488u, 8u);
        if (fp) {
            uint64_t v;
            memcpy(&v, fp, 8u);
            v |= 0x80ull;
            memcpy(fp, &v, 8u);
        } else {
            uint64_t v = rt_ld(c, gp - 28488u) | 0x80ull;
            rt_sd(c, gp - 28488u, v);
        }
    }
#else
    __real_fn_00367c50(c);
#endif
}

/* =========================================================================
 * Wave 15: Core 0 Battle Hotspots (TOA_WAVE15_CORE0_WRAPS)
 * Native ARM wraps for the top non-DMA Core 0 hotspots from Wave 14 sampler:
 *   - fn_002092c0 (3.5-6.1%): 52-byte effect array 4-byte copy loop
 *   - fn_0020bf30 (3.0-3.8%): std::map<int32_t>::find BST lookup
 *   - fn_00208ad0 (2.6-3.5%): 52-byte effect array dispatch loop (inlines fn_00163198)
 *   - fn_00163198           : 8-word non-zero active-flag check
 *   - fn_0033f630 (2.4-3.7%): 2D/UI linked-list render pass (calls __wrap_fn_00363ef0)
 * ========================================================================= */
#ifndef TOA_WAVE15_CORE0_WRAPS
#define TOA_WAVE15_CORE0_WRAPS 1
#endif

extern void fn_00105b88(R5900Ctx *c);

extern void __real_fn_0020bf30(R5900Ctx *c);
void __wrap_fn_0020bf30(R5900Ctx *c)
{
#if TOA_WAVE15_CORE0_WRAPS
    uint32_t out_va = (uint32_t)c->r[4].d[0];
    uint32_t map_va = (uint32_t)c->r[5].d[0];
    uint32_t key_va = (uint32_t)c->r[6].d[0];
    uint32_t end_va = map_va + 4u;
    uint32_t cur = rt_lw(c, end_va);
    uint32_t best = end_va;
    if (cur != 0u) {
        int32_t key = (int32_t)rt_lw(c, key_va);
        while (cur != 0u) {
            uint8_t *np = toa_fast_ptr(c, cur, 16u);
            int32_t nk;
            uint32_t left, right;
            if (np) {
                memcpy(&left,  np + 0,  4u);
                memcpy(&right, np + 4,  4u);
                memcpy(&nk,    np + 12, 4u);
            } else {
                left  = rt_lw(c, cur + 0u);
                right = rt_lw(c, cur + 4u);
                nk    = (int32_t)rt_lw(c, cur + 12u);
            }
            if (nk < key) {
                cur = right;
            } else {
                best = cur;
                cur = left;
            }
        }
        if (best != end_va) {
            int32_t bk = (int32_t)rt_lw(c, best + 12u);
            if (key < bk) best = end_va;
        }
    }
    rt_sw(c, out_va, best);
#else
    __real_fn_0020bf30(c);
#endif
}

extern void __real_fn_002092c0(R5900Ctx *c);
void __wrap_fn_002092c0(R5900Ctx *c)
{
#if TOA_WAVE15_CORE0_WRAPS
    uint32_t obj_va = (uint32_t)c->r[4].d[0];
    uint32_t hdr_va = rt_lw(c, obj_va + 48u);
    uint8_t *hp = toa_fast_ptr(c, hdr_va, 12u);
    if (!hp) { __real_fn_002092c0(c); return; }
    uint32_t cnt, base;
    memcpy(&cnt,  hp + 4, 4u);
    memcpy(&base, hp + 8, 4u);
    if (cnt == 0u) return;

    uint32_t total = cnt * 52u;
    uint8_t *arr = toa_fast_ptr(c, base, total);
    if (!arr) { __real_fn_002092c0(c); return; }

    for (uint32_t i = 0u; i < cnt; i++) {
        uint8_t *elem = arr + i * 52u;
        uint32_t p4;
        memcpy(&p4, elem + 4, 4u);
        uint32_t dst_va = p4 + 4u;
        if (dst_va == 0u) {
            c->r[4].d[0] = 0x00572580ull;
            fn_00105b88(c);
        } else {
            uint8_t *dp = toa_fast_ptr(c, dst_va, 4u);
            if (dp) {
                memcpy(dp, elem, 4u);
            } else {
                rt_sb(c, dst_va + 0u, elem[0]);
                rt_sb(c, dst_va + 1u, elem[1]);
                rt_sb(c, dst_va + 2u, elem[2]);
                rt_sb(c, dst_va + 3u, elem[3]);
            }
        }
    }
#else
    __real_fn_002092c0(c);
#endif
}

static inline uint32_t toa_check_active_163198(R5900Ctx *c, uint32_t a0, uint32_t off_gp)
{
    uint32_t base = a0 + off_gp + 8u;
    uint8_t *p = toa_fast_ptr(c, base, 32u);
    if (p) {
        uint32_t w[8];
        memcpy(w, p, 32u);
        return ((w[0] | w[1] | w[2] | w[3] | w[4] | w[5] | w[6] | w[7]) != 0u) ? 1u : 0u;
    }
    for (uint32_t o = 0u; o < 32u; o += 4u) {
        if (rt_lw(c, base + o) != 0u) return 1u;
    }
    return 0u;
}

extern void __real_fn_00163198(R5900Ctx *c);
void __wrap_fn_00163198(R5900Ctx *c)
{
#if TOA_WAVE15_CORE0_WRAPS
    uint32_t gp = (uint32_t)c->r[28].d[0];
    uint32_t off_gp = rt_lw(c, gp - 23640u);
    c->r[2].d[0] = (uint64_t)toa_check_active_163198(c, (uint32_t)c->r[4].d[0], off_gp);
#else
    __real_fn_00163198(c);
#endif
}

#ifndef TOA_WAVE33_208AD0_GUARD
#define TOA_WAVE33_208AD0_GUARD 1 /* Guard against freed/corrupted effect-array pointers in fn_00208ad0 (e.g. Dragon Tempest crash) */
#endif
extern void __real_fn_00208ad0(R5900Ctx *c);
void __wrap_fn_00208ad0(R5900Ctx *c)
{
#if TOA_WAVE15_CORE0_WRAPS
    uint32_t obj_va = (uint32_t)c->r[4].d[0];
    uint32_t cb_fn  = (uint32_t)c->r[5].d[0];
    uint32_t cb_arg = (uint32_t)c->r[6].d[0];
    uint32_t hdr_va = rt_lw(c, obj_va + 48u);
    uint8_t *hp = toa_fast_ptr(c, hdr_va, 12u);
    if (!hp) { __real_fn_00208ad0(c); return; }
    uint32_t cnt, base;
    memcpy(&cnt,  hp + 4, 4u);
    memcpy(&base, hp + 8, 4u);
    if (cnt == 0u) return;
#if TOA_WAVE33_208AD0_GUARD
    static uint32_t s_bad_208ad0 = 0;
    if (cnt > 4096u || base >= 0x02000000u || (base & 3u) != 0u) {
        if (s_bad_208ad0 < 8u) {
            s_bad_208ad0++;
            hle_logf("BAD_208AD0 hdr obj=%08x hdr=%08x cnt=%u base=%08x cb=%08x ra=%08x\n",
                obj_va, hdr_va, cnt, base, cb_fn, (uint32_t)c->r[31].d[0]);
        }
        return;
    }
#endif

    uint32_t gp = (uint32_t)c->r[28].d[0];
    uint32_t off_gp = rt_lw(c, gp - 23640u);
    uint32_t cur = base;
    uint32_t end = base + cnt * 52u;
    while (cur != end) {
        uint32_t sub = rt_lw(c, cur + 4u);
#if TOA_WAVE33_208AD0_GUARD
        if (sub >= 0x02000000u || (sub & 3u) != 0u) {
            if (s_bad_208ad0 < 8u) {
                s_bad_208ad0++;
                hle_logf("BAD_208AD0 sub obj=%08x hdr=%08x cnt=%u base=%08x cur=%08x sub=%08x cb=%08x ra=%08x\n",
                    obj_va, hdr_va, cnt, base, cur, sub, cb_fn, (uint32_t)c->r[31].d[0]);
            }
            cur += 52u;
            continue;
        }
#endif
        if (toa_check_active_163198(c, sub, off_gp)) {
            c->r[4].d[0] = (uint64_t)(int64_t)(int32_t)cur;
            c->r[5].d[0] = (uint64_t)(int64_t)(int32_t)cb_arg;
            rc_dispatch(c, cb_fn);
        }
        cur += 52u;
    }
#else
    __real_fn_00208ad0(c);
#endif
}

extern void __real_fn_0033f630(R5900Ctx *c);
void __wrap_fn_0033f630(R5900Ctx *c)
{
#if TOA_WAVE15_CORE0_WRAPS
    uint32_t mgr_va = (uint32_t)c->r[4].d[0];
    uint8_t *fn_p = toa_fast_ptr(c, 0x005e8c48u, 4u);
    if (!fn_p) { __real_fn_0033f630(c); return; }

    static const uint32_t k_rs[8][2] = {
        {7u, 2u}, {6u, 0u}, {8u, 0u}, {14u, 0u},
        {10u, 5u}, {11u, 6u}, {9u, 2u}, {12u, 1u}
    };
    uint32_t rs_fn;
    for (int i = 0; i < 8; i++) {
        memcpy(&rs_fn, fn_p, 4u);
        c->r[4].d[0] = (uint64_t)k_rs[i][0];
        c->r[5].d[0] = (uint64_t)k_rs[i][1];
        rc_dispatch(c, rs_fn);
    }

    uint32_t base2 = mgr_va + 0x20000u;
    rt_sb(c, base2 + 4109u, 0xFFu);
    uint32_t node = rt_lw(c, base2 + 4100u);
    while (node != 0u) {
        c->r[4].d[0] = (uint64_t)(int64_t)(int32_t)node;
        __wrap_fn_00363ef0(c);
        node = rt_lw(c, node + 1048u);
    }

    memcpy(&rs_fn, fn_p, 4u);
    c->r[4].d[0] = 7ull;
    c->r[5].d[0] = 2ull;
    rc_dispatch(c, rs_fn);

    uint32_t gp = (uint32_t)c->r[28].d[0];
    uint8_t *fp = toa_fast_ptr(c, gp - 28488u, 8u);
    if (fp) {
        uint64_t v;
        memcpy(&v, fp, 8u);
        v &= ~0x80ull;
        memcpy(fp, &v, 8u);
    } else {
        rt_sd(c, gp - 28488u, rt_ld(c, gp - 28488u) & ~0x80ull);
    }
#else
    __real_fn_0033f630(c);
#endif
}

/* ============================================================================
 * Wave 16: Core 0 RenderWare VU1 Batch Layout Hotspot (TOA_WAVE16_CORE0_WRAPS)
 *  - fn_0017c8c8 (17.4-20.5% Core 0 in Nebilim battle): pure leaf RW VU1
 *    cluster/batch size & stride calculator containing a hot 24-byte unaligned
 *    rt_ldl/rt_ldr/rt_sdl/rt_sdr copy loop (L_0017c978).
 * ============================================================================ */
#ifndef TOA_WAVE16_CORE0_WRAPS
#define TOA_WAVE16_CORE0_WRAPS 1
#endif

static inline uint32_t w16_rd32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4u); return v; }
static inline int16_t  w16_rd16s(const uint8_t *p) { int16_t v; memcpy(&v, p, 2u); return v; }
static inline void     w16_wr32(uint8_t *p, uint32_t v) { memcpy(p, &v, 4u); }
static inline void     w16_wr16(uint8_t *p, uint16_t v) { memcpy(p, &v, 2u); }

extern void __real_fn_0017c8c8(R5900Ctx *c);
void __wrap_fn_0017c8c8(R5900Ctx *c)
{
#if TOA_WAVE16_CORE0_WRAPS
    uint32_t obj       = (uint32_t)c->r[4].d[0];
    uint32_t num_verts = (uint32_t)c->r[5].d[0];
    uint32_t out_arr   = (uint32_t)c->r[6].d[0];
    uint32_t out_p0    = (uint32_t)c->r[7].d[0];
    uint32_t out_p1    = (uint32_t)c->r[8].d[0];
    uint32_t out_p2    = (uint32_t)c->r[9].d[0];

    uint32_t p_hdr = rt_lw(c, obj + 12u);
    uint32_t p_ctx = rt_lw(c, obj + 4u);
    uint32_t hdr_flags = rt_lw(c, p_hdr);
    uint32_t mode = rt_lw(c, obj + 36u);
    uint32_t tbl = (hdr_flags & 9u) ? (p_ctx + 184u) : (p_ctx + 496u);

    uint32_t r14, r9;
    if (mode == 0u) {
        r14 = rt_lw(c, tbl + 8u);
        r9  = rt_lw(c, tbl + 12u);
    } else {
        r14 = rt_lw(c, tbl + 16u);
        r9  = rt_lw(c, tbl + 20u);
    }

    uint32_t r4 = (uint32_t)(int32_t)(int8_t)rt_lb(c, tbl + 1u);
    uint32_t cnt = mode + 10u;
    uint32_t r3 = r14 - r4;
    if (r3 == 0u || cnt > 64u) { __real_fn_0017c8c8(c); return; }

    uint32_t out_need = (cnt > 12u) ? (cnt * 24u) : 288u;
    uint8_t *out_p = toa_fast_ptr(c, out_arr, out_need);
    uint8_t *src_p = (cnt > 0u) ? toa_fast_ptr(c, tbl + 24u, cnt * 24u) : NULL;
    uint8_t *b32_p = toa_fast_ptr(c, p_ctx + 32u, ((cnt > 10u) ? cnt : 10u) * 8u);
    if (!out_p || (cnt > 0u && !src_p) || !b32_p) { __real_fn_0017c8c8(c); return; }

    uint32_t r8 = ((num_verts - r4 - 1u) + r3) / r3;
    uint32_t r24 = r4 * (r8 - 1u) + num_verts;

    if (cnt > 0u) {
        memcpy(out_p, src_p, cnt * 24u);
    }

    uint32_t r7 = 0u;
    int8_t flag180 = (int8_t)rt_lb(c, p_ctx + 180u);
    if (flag180 != 0) {
        if (r9 == 0u) { __real_fn_0017c8c8(c); return; }
        uint32_t r12 = r14 * r8 - r24;
        uint32_t r13 = 1u;
        uint32_t r11 = 0u;

        int16_t h16 = w16_rd16s(out_p + 16u);
        if (h16 != 0) {
            r13 = 2u;
            r7 = ((r24 << 1) + r24 + 3u) >> 2;
        }
        w16_wr16(out_p + 20u, 0u);
        if (h16 != 0) {
            r11 = (uint32_t)((int32_t)((r12 << 1) + r12) >> 2);
        }

        int16_t h40 = w16_rd16s(out_p + 40u);
        w16_wr16(out_p + 44u, (uint16_t)r11);
        if (h40 != 0) {
            r13++;
            r7 += r24;
            r11 += r12;
        }

        int16_t h64 = w16_rd16s(out_p + 64u);
        if (h64 != 0) {
            r13++;
            r7 += ((r24 << 1) + 3u) >> 2;
        }
        w16_wr16(out_p + 68u, (uint16_t)r11);
        if (h64 != 0) {
            r11 += (uint32_t)((int32_t)r12 >> 1);
        }

        int16_t h88 = w16_rd16s(out_p + 88u);
        w16_wr16(out_p + 92u, (uint16_t)r11);
        if (h88 != 0) {
            r13++;
            r7 += r24;
            r11 += r12;
        }

        int16_t h112 = w16_rd16s(out_p + 112u);
        if (h112 != 0) {
            r13++;
            r7 += (r24 + 3u) >> 2;
        }
        w16_wr16(out_p + 116u, (uint16_t)r11);
        if (h112 != 0) {
            r11 += (uint32_t)((int32_t)r12 >> 2);
        }

        int16_t h136 = w16_rd16s(out_p + 136u);
        uint32_t r8m1 = r8 - 1u;
        if (h136 != 0) {
            uint32_t rem = r24 - r14 * r8m1;
            uint32_t q1 = (((r14 << 1) + r14 + 15u) >> 4) * r8m1;
            uint32_t q2 = ((rem << 1) + rem + 15u) >> 4;
            r13++;
            r7 += q1 + q2;
        }
        w16_wr16(out_p + 140u, (uint16_t)r11);

        if (mode != 0u) {
            uint32_t rem = r24 - r14 * r8m1;
            uint32_t q_blk = ((r14 << 1) + r14 + 15u) >> 4;
            uint32_t q_rem = ((rem << 1) + rem + 15u) >> 4;
            if (h136 != 0) {
                r11 += q_blk - q_rem;
            }
            uint32_t t4 = ((r24 << 1) + r24 + 3u) >> 2;
            uint32_t t5 = (uint32_t)((int32_t)((r12 << 1) + r12) >> 2);
            w16_wr16(out_p + 260u, (uint16_t)r11);
            r11 += t5;
            r7 += t4 + (q_blk * r8m1 + q_rem);
            w16_wr16(out_p + 284u, (uint16_t)r11);
            r13 += 2u;
        }

        uint32_t q = (r8 + r9 - 1u) / r9;
        r7 = r7 + r13 * r8 + q + (q << 3);
    } else {
        uint32_t r15 = r8 - 1u;
        uint32_t b181 = (uint32_t)(int32_t)(int8_t)rt_lb(c, p_ctx + 181u);
        uint32_t r6 = (b181 + 1u) * (r8 << 1);
        uint32_t r12 = 0u;
        uint32_t r11 = r24 - r14 * r15;

        for (uint32_t i = 0u; i < 10u; i++) {
            uint32_t fl = w16_rd32(b32_p + (i << 3));
            if ((fl & 1u) == 0u) continue;
            if ((fl & 0x2000u) == 0u) {
                uint32_t stride = w16_rd32(b32_p + (i << 3) + 4u);
                uint8_t *ep = out_p + i * 24u;
                w16_wr16(ep + 20u, 0u);
                w16_wr32(ep + 0u, num_verts);
                w16_wr32(ep + 4u, num_verts);
                r7 += (num_verts * stride + 3u) >> 2;
                continue;
            }
            if (i >= 6u) continue;
            switch (i) {
            case 0u: {
                uint32_t r5 = ((r14 << 1) + r14 + 3u) >> 2;
                int16_t  h  = w16_rd16s(out_p + (mode ? 18u : 16u));
                uint32_t w  = w16_rd32(out_p + (mode ? 12u : 8u));
                w16_wr16(out_p + 20u, (uint16_t)r12);
                uint32_t t2 = (uint32_t)((int32_t)((r11 << 1) + r11 + 3u) >> 2);
                uint32_t t3 = (uint32_t)(int32_t)h * r15 + w + r5;
                r12 += r5 - t2;
                r6 = t3 + 1u;
                break;
            }
            case 1u: {
                int16_t  h = w16_rd16s(out_p + (mode ? 42u : 40u));
                uint32_t w = w16_rd32(out_p + (mode ? 36u : 32u));
                w16_wr16(out_p + 44u, (uint16_t)r12);
                uint32_t t3 = (uint32_t)(int32_t)h * r15 + w + r14;
                r12 += r14 - r11;
                r6 = t3 + 1u;
                break;
            }
            case 2u: {
                uint32_t r5 = (r14 + 1u) >> 1;
                int16_t  h  = w16_rd16s(out_p + (mode ? 66u : 64u));
                uint32_t w  = w16_rd32(out_p + (mode ? 60u : 56u));
                w16_wr16(out_p + 68u, (uint16_t)r12);
                uint32_t t3 = (uint32_t)(int32_t)h * r15 + w + r5;
                uint32_t t2 = (uint32_t)((int32_t)(r11 + 1u) >> 1);
                r6 = t3 + 1u;
                r12 += r5 - t2;
                break;
            }
            case 3u: {
                int16_t  h = w16_rd16s(out_p + (mode ? 90u : 88u));
                uint32_t w = w16_rd32(out_p + (mode ? 84u : 80u));
                w16_wr16(out_p + 92u, (uint16_t)r12);
                uint32_t t3 = (uint32_t)(int32_t)h * r15 + w + r14;
                r12 += r14 - r11;
                r6 = t3 + 1u;
                break;
            }
            case 4u: {
                uint32_t r5 = (r14 + 3u) >> 2;
                int16_t  h  = w16_rd16s(out_p + (mode ? 114u : 112u));
                uint32_t w  = w16_rd32(out_p + (mode ? 108u : 104u));
                w16_wr16(out_p + 116u, (uint16_t)r12);
                uint32_t t3 = (uint32_t)(int32_t)h * r15 + w + r5;
                uint32_t t2 = (uint32_t)((int32_t)(r11 + 3u) >> 2);
                r6 = t3 + 1u;
                r12 += r5 - t2;
                break;
            }
            case 5u: {
                uint32_t r5 = ((r14 << 1) + r14 + 15u) >> 4;
                int16_t  h  = w16_rd16s(out_p + (mode ? 138u : 136u));
                uint32_t w  = w16_rd32(out_p + (mode ? 132u : 128u));
                w16_wr16(out_p + 140u, (uint16_t)r12);
                uint32_t t2 = (uint32_t)((int32_t)((r11 << 1) + r11 + 15u) >> 4);
                uint32_t t3 = (uint32_t)(int32_t)h * r15 + w + r5;
                r12 += r5 - t2;
                r6 = t3 + 1u;
                break;
            }
            }
        }

        if (mode != 0u) {
            int16_t  h282 = w16_rd16s(out_p + 282u);
            uint32_t w276 = w16_rd32(out_p + 276u);
            uint32_t s5   = (r14 << 1) + r14;
            uint32_t s2   = (r11 << 1) + r11;
            uint32_t q4   = (s5 + 3u) >> 2;
            uint32_t q3   = (uint32_t)((int32_t)(s2 + 3u) >> 2);
            w16_wr16(out_p + 260u, (uint16_t)r12);
            r12 += q4 - q3;
            uint32_t p11 = (s5 + 15u) >> 4;
            uint32_t p2  = (uint32_t)((int32_t)(s2 + 15u) >> 4);
            w16_wr16(out_p + 284u, (uint16_t)r12);
            r6 = w276 + (uint32_t)(int32_t)h282 * r15 + p11 + 1u;
            r12 += p11 - p2;
        }

        r6 -= r12;
        r7 += r6;
        uint32_t dst_off = (mode == 0u) ? 8u : 12u;
        for (uint32_t i = 0u; i < cnt; i++) {
            uint32_t fl = w16_rd32(b32_p + (i << 3));
            if ((fl & 1u) == 0u || (fl & 0x2000u) != 0u) continue;
            w16_wr32(out_p + i * 24u + dst_off, r6);
            uint32_t stride = w16_rd32(b32_p + (i << 3) + 4u);
            r6 += (num_verts * stride + 3u) >> 2;
        }
    }

    rt_sw(c, out_p0, r14);
    rt_sw(c, out_p1, r9);
    rt_sw(c, out_p2, r8);
    c->r[2].d[0] = (uint64_t)(int64_t)(int32_t)((r7 << 4) + 559u);
#else
    __real_fn_0017c8c8(c);
#endif
}

/* Wave 17: Native ARM wrap for fn_0017cf08 (VIF1 DMA packet builder, 15.1-19.9%
 * Core 0 in Nebilim battle, 100% pure leaf). Flip TOA_WAVE17_WRAP_17CF08 to 0 to dial back. */
#ifndef TOA_WAVE17_WRAP_17CF08
#define TOA_WAVE17_WRAP_17CF08 1
#endif

static inline void w17_wr64(R5900Ctx *c, uint32_t addr, uint64_t v)
{
    uint8_t *p = toa_fast_ptr(c, addr, 8u);
    if (__builtin_expect(p != NULL, 1)) {
        memcpy(p, &v, 8u);
    } else {
        rt_sd(c, addr, v);
    }
}

static inline uint64_t w17_rd64(R5900Ctx *c, uint32_t addr)
{
    uint8_t *p = toa_fast_ptr(c, addr, 8u);
    if (__builtin_expect(p != NULL, 1)) {
        uint64_t v;
        memcpy(&v, p, 8u);
        return v;
    }
    return rt_ld(c, addr);
}

static inline void w17_wr128(R5900Ctx *c, uint32_t addr, uint64_t lo, uint64_t hi)
{
    uint8_t *p = toa_fast_ptr(c, addr, 16u);
    if (__builtin_expect(p != NULL, 1)) {
        memcpy(p, &lo, 8u);
        memcpy(p + 8u, &hi, 8u);
    } else {
        R5900Reg128 q;
        q.d[0] = lo;
        q.d[1] = hi;
        rt_sq(c, addr, &q);
    }
}

extern void __real_fn_0017cf08(R5900Ctx *c);
void __wrap_fn_0017cf08(R5900Ctx *c)
{
#if TOA_WAVE17_WRAP_17CF08
    uint32_t obj = (uint32_t)c->r[4].d[0];
    uint32_t p_ctx = rt_lw(c, obj + 4u);
    uint32_t p_res_ptr = rt_lw(c, obj + 48u);
    int64_t  r18 = (int64_t)(int8_t)rt_lb(c, p_ctx + 182u);
    uint32_t blk = rt_lw(c, p_res_ptr);
    uint32_t p12 = rt_lw(c, obj + 12u);
    uint32_t r14 = blk + 24u;
    uint32_t f0  = rt_lw(c, p12);
    uint32_t stride_chunks = rt_lw(c, r14 + 32u);
    uint32_t total_verts   = rt_lw(c, r14 + 12u);
    int32_t  nchunks       = (int32_t)rt_lw(c, r14 + 28u);
    uint32_t r9            = rt_lw(c, r14 + 8u);

    uint32_t sp8, sp12;
    if ((f0 & 0x9u) != 0u) {
        int32_t b185 = (int32_t)(int8_t)rt_lb(c, p_ctx + 185u);
        sp12 = (uint32_t)b185;
        sp8  = (uint32_t)((int32_t)total_verts + b185 * (nchunks - 1));
    } else {
        sp12 = (uint32_t)(int32_t)(int8_t)rt_lb(c, p_ctx + 497u);
        sp8  = total_verts;
    }

    uint32_t r19 = r9;
    uint32_t r16 = 0u;
    int8_t   flag180 = (int8_t)rt_lb(c, p_ctx + 180u);
    uint32_t r14_24  = rt_lw(c, r14 + 24u);
    uint32_t r14_8   = rt_lw(c, r14 + 8u);
    uint64_t sp32    = ((uint64_t)r18) | 0x01000100ull;

    for (int32_t r20 = 0; r20 < nchunks; r20++) {
        int32_t r11;
        if (r20 < nchunks - 1) {
            r11 = (int32_t)r14_24;
        } else {
            r11 = (int32_t)(sp8 - (uint32_t)(nchunks - 1) * r14_24);
        }

        if (stride_chunks == 0u) {
            rt_fatal(c, "break", 0x0017cff0u, 0x000001cdu);
            return;
        }
        if (((uint32_t)r20 % stride_chunks) == 0u) {
            int32_t diff_qw = ((int32_t)(r9 - r19) >> 4) - 1;
            uint64_t tag_lo = (uint64_t)(int64_t)(int32_t)((uint32_t)diff_qw | 0x10000000u);
            uint64_t tag_hi = (r20 != 0) ? 0ull : 0x1100000011000000ull;
            if (flag180 == 0 || r20 == 0) {
                w17_wr128(c, r19, tag_lo, tag_hi);
                r19 = r9;
                r9 += 16u;
            } else {
                w17_wr64(c, r19, tag_lo);
                r16 = 1u;
                r19 = r9;
            }
        }

        int32_t mode = (int32_t)rt_lw(c, obj + 36u);
        int32_t cnt  = mode + 10;

        if (cnt > 0) {
            uint8_t *p15_base = toa_fast_ptr(c, p_ctx + 32u, (uint32_t)cnt * 8u);
            uint8_t *r14_base = toa_fast_ptr(c, r14 + 152u,  (uint32_t)cnt * 24u);
            int32_t step_v = (int32_t)r14_24 - (int32_t)sp12;

            for (int32_t r13 = 0; r13 < cnt; r13++) {
                uint32_t fl = p15_base ? w16_rd32(p15_base + (uint32_t)r13 * 8u)
                                       : rt_lw(c, p_ctx + 32u + (uint32_t)r13 * 8u);
                if ((fl & 1u) == 0u || (fl & 0x2000u) != 0u) continue;

                int32_t r10;
                switch (fl & 0xFF000000u) {
                    case 0x60000000u:
                    case 0x65000000u:
                    case 0x6e000000u: r10 = 1; break;
                    case 0x64000000u:
                    case 0x6d000000u: r10 = 2; break;
                    case 0x68000000u: r10 = 3; break;
                    default:          r10 = 4; break;
                }

                uint32_t r12;
                if (r14_base) {
                    r12 = w16_rd32(r14_base + (uint32_t)r13 * 24u + (mode ? 4u : 0u));
                } else {
                    r12 = rt_lw(c, r14 + (mode ? 156u : 152u) + (uint32_t)r13 * 24u);
                }

                int32_t r6      = r11 * r10;
                int32_t r7_qw   = (r6 + 3) >> 2;
                int32_t pad_w   = ((r6 + 3) & ~3) - r6;
                int32_t extra_v = (pad_w - 1 + r10) / r10;
                int64_t r8      = r14_base ? (int64_t)(int8_t)r14_base[(uint32_t)r13 * 24u + 14u]
                                           : (int64_t)(int8_t)rt_lb(c, r14 + (uint32_t)r13 * 24u + 166u);

                uint32_t addr_off = (uint32_t)(r20 * (r10 << 2) * step_v);
                uint32_t base_a   = r14_8 + (r12 << 4);
                uint64_t q0_lo    = (uint64_t)(int64_t)(int32_t)((uint32_t)r7_qw | 0x30000000u)
                                  | ((uint64_t)(uint32_t)(addr_off + base_a) << 32);

                uint64_t r4_64 = (uint64_t)((fl & 0xFF004000u) | 0x8000u) | (uint64_t)r8;
                uint64_t upk   = (uint64_t)(int64_t)(int32_t)((uint32_t)(r11 + extra_v) << 16) | r4_64;
                uint64_t q0_hi = (upk << 32) | sp32;

                w17_wr128(c, r19, q0_lo, q0_hi);
                w17_wr128(c, r9, 0x0000000010000000ull, 0ull);
                r19 = r9 + 16u;
                r9  = r19 + 16u;
            }

            for (int32_t r13 = 0; r13 < cnt; r13++) {
                uint32_t fl = p15_base ? w16_rd32(p15_base + (uint32_t)r13 * 8u)
                                       : rt_lw(c, p_ctx + 32u + (uint32_t)r13 * 8u);
                if ((fl & 1u) == 0u || (fl & 0x2000u) == 0u || (uint32_t)r13 >= 12u) continue;
                if (r13 >= 6 && r13 <= 9) continue;

                uint64_t r7_lo;
                if (r16 != 0u) {
                    r7_lo = w17_rd64(c, r9);
                    r16 = 0u;
                } else {
                    r7_lo = (0xa000ull << 43);
                }

                uint64_t r4_hi;
                uint32_t adv;
                if (r13 <= 5) {
                    int64_t r5 = r14_base ? (int64_t)(int8_t)r14_base[(uint32_t)r13 * 24u + 14u]
                                          : (int64_t)(int8_t)rt_lb(c, r14 + (uint32_t)r13 * 24u + 166u);
                    uint32_t cmd_w;
                    switch (r13) {
                        case 0:  cmd_w = 0x68008000u; adv = (uint32_t)(((r11 * 3 + 3) >> 2) << 4); break;
                        case 1:
                        case 3:  cmd_w = 0x6c008000u; adv = (uint32_t)(r11 << 4); break;
                        case 2:  cmd_w = 0x64008000u; adv = (uint32_t)(((r11 * 2 + 3) >> 2) << 4); break;
                        case 4:  cmd_w = 0x6e00c000u; adv = (uint32_t)(((r11 + 3) >> 2) << 4); break;
                        default: cmd_w = 0x6a008000u; adv = (uint32_t)(((r11 * 3 + 15) >> 4) << 4); break;
                    }
                    uint64_t upk = (uint64_t)(int64_t)(int32_t)(cmd_w | ((uint32_t)r11 << 16)) | (uint64_t)r5;
                    r4_hi = sp32 | (upk << 32);
                } else if (r13 == 10) {
                    uint32_t off10 = (uint32_t)(r11 * (int32_t)r18);
                    uint64_t upk   = (uint64_t)(int64_t)(int32_t)(0x68008000u | ((uint32_t)r11 << 16) | off10);
                    r4_hi = 0x01000404ull | (upk << 32);
                    adv   = (uint32_t)(((r11 * 3 + 3) >> 2) << 4);
                } else {
                    uint32_t off11 = (uint32_t)((int32_t)r18 * r11 + r11);
                    uint64_t upk   = (uint64_t)(int64_t)(int32_t)(0x6a008000u | ((uint32_t)r11 << 16) | off11);
                    r4_hi = 0x01000404ull | (upk << 32);
                    adv   = (uint32_t)(((r11 * 3 + 15) >> 4) << 4);
                }

                w17_wr128(c, r9, r7_lo, r4_hi);
                r9 += adv;
                w17_wr128(c, r9, 0ull, 0ull);
                r9 += 16u;
            }
        }

        uint64_t tail_lo = ((r20 == 0) ? (0xa800ull << 45) : (0xb800ull << 45))
                         | (uint64_t)(int64_t)(int32_t)((uint32_t)r11 | 0x04000000u);
        w17_wr128(c, r9, tail_lo, 0ull);
        r9 += 16u;
    }

    int32_t end_qw = ((int32_t)(r9 - r19) >> 4) - 1;
    w17_wr64(c, r9 - 8u, 0x1100000011000000ull);
    w17_wr64(c, r19, (uint64_t)(int64_t)(int32_t)((uint32_t)end_qw | 0x60000000u));
    if (flag180 == 0) {
        w17_wr64(c, r19 + 8u, 0ull);
    }
    c->r[2].d[0] = 1ull;
#else
    __real_fn_0017cf08(c);
#endif
}

/* Wave 16b: Native ARM wrap for fn_0017edf8 (caller of fn_0017c8c8, 19.7-29.3%
 * Core 0 in Nebilim battle due to L_0017ef18's 24-byte unaligned rt_ldl/rt_ldr/
 * rt_sdl/rt_sdr copy loop). Flip TOA_WAVE16_WRAP_17EDF8 to 0 to dial back. */
#ifndef TOA_WAVE16_WRAP_17EDF8
#define TOA_WAVE16_WRAP_17EDF8 1
#endif

extern void fn_0017cf08(R5900Ctx *c);
extern void fn_00103798(R5900Ctx *c);
extern void __real_fn_0017edf8(R5900Ctx *c);
void __wrap_fn_0017edf8(R5900Ctx *c)
{
#if TOA_WAVE16_WRAP_17EDF8
    uint32_t obj    = (uint32_t)c->r[4].d[0];
    uint32_t old_sp = (uint32_t)c->r[29].d[0];
    uint64_t saved_ra = c->r[31].d[0];
    uint32_t sp     = old_sp - 448u;
    c->r[29].d[0]   = (uint64_t)(int64_t)(int32_t)sp;

    uint32_t p_res_ptr = rt_lw(c, obj + 48u);
    uint32_t flags     = rt_lw(c, obj + 52u);
    uint32_t cur_blk   = rt_lw(c, p_res_ptr);
    uint32_t p_ctx     = rt_lw(c, obj + 4u);
    rt_sw(c, sp + 336u, 0u);
    rt_sw(c, sp + 340u, 0u);
    rt_sw(c, sp + 344u, 0u);
    uint32_t r17 = cur_blk + 24u;

    if ((flags & 0xCu) != 0u) {
        rt_sw(c, obj + 52u, flags | 0x0007fff0u);
        uint32_t p44 = rt_lw(c, obj + 44u);
        uint32_t p12 = rt_lw(c, obj + 12u);
        uint32_t nverts = rt_lw(c, p44 + 4u);
        if ((rt_lw(c, p12) & 2u) != 0u) {
            uint32_t t = nverts - 2u;
            nverts = (t << 1) + t;
        }

        c->r[4].d[0]  = (uint64_t)(int64_t)(int32_t)obj;
        c->r[5].d[0]  = (uint64_t)(int64_t)(int32_t)nverts;
        c->r[6].d[0]  = (uint64_t)(int64_t)(int32_t)sp;
        c->r[7].d[0]  = (uint64_t)(int64_t)(int32_t)(sp + 336u);
        c->r[8].d[0]  = (uint64_t)(int64_t)(int32_t)(sp + 340u);
        c->r[9].d[0]  = (uint64_t)(int64_t)(int32_t)(sp + 344u);
        c->r[31].d[0] = 0x0017ee94ull;
        __wrap_fn_0017c8c8(c);
        uint32_t alloc_sz = (uint32_t)c->r[2].d[0];

        uint32_t old_blk = rt_lw(c, p_res_ptr);
        if (old_blk != 0u) {
            rt_sw(c, old_blk + 16u, 0u);
            rt_sw(c, p_res_ptr, 0u);
        }

        uint32_t alloc_fn = rt_lw(c, p_ctx + 4u);
        c->r[4].d[0]  = (uint64_t)(int64_t)(int32_t)obj;
        c->r[5].d[0]  = (uint64_t)(int64_t)(int32_t)p_res_ptr;
        c->r[6].d[0]  = (uint64_t)(int64_t)(int32_t)alloc_sz;
        c->r[7].d[0]  = (uint64_t)(int64_t)(int32_t)0x0017d758u;
        c->r[31].d[0] = 0x0017eec0ull;
        rc_dispatch(c, alloc_fn);
        uint32_t blk = (uint32_t)c->r[2].d[0];
        rt_sw(c, p_res_ptr, blk);
        if (blk == 0u) {
            c->r[2].d[0]  = 0ull;
            c->r[31].d[0] = saved_ra;
            c->r[29].d[0] = (uint64_t)(int64_t)(int32_t)old_sp;
            return;
        }

        r17 = blk + 24u;
        rt_sw(c, r17 + 0u, 0u);
        rt_sw(c, r17 + 4u, 0u);
        uint32_t p12b = rt_lw(c, obj + 12u);
        uint32_t v24  = rt_lw(c, obj + 24u);
        uint32_t f0   = rt_lw(c, p12b);
        rt_sw(c, r17 + 16u, v24);
        rt_sw(c, obj + 56u, f0);
        rt_sw(c, r17 + 20u, f0);
        rt_sw(c, r17 + 12u, nverts);

        /* L_0017ef18: native memcpy replaces 12 unaligned rt_ldl/rt_ldr/rt_sdl/rt_sdr calls per 24B */
        uint32_t mode = rt_lw(c, obj + 36u);
        uint32_t cnt  = mode + 10u;
        if (cnt != 0u) {
            uint32_t nbytes = cnt * 24u;
            uint8_t *src_p = toa_fast_ptr(c, sp, nbytes);
            uint8_t *dst_p = toa_fast_ptr(c, blk + 168u, nbytes);
            if (src_p && dst_p) {
                memcpy(dst_p, src_p, nbytes);
            } else {
                for (uint32_t i = 0u; i < nbytes; i++) {
                    rt_sb(c, blk + 168u + i, (uint8_t)rt_lb(c, sp + i));
                }
            }
        }

        /* L_0017ef64 */
        rt_sw(c, r17 + 24u, rt_lw(c, sp + 336u));
        rt_sw(c, r17 + 28u, rt_lw(c, sp + 344u));
        rt_sw(c, r17 + 32u, rt_lw(c, sp + 340u));
        rt_sw(c, r17 + 36u, 0u);
        rt_sw(c, r17 + 40u, 0u);
        rt_sw(c, r17 + 44u, 1u);
        uint32_t ptr = (r17 + 495u) & 0xffffffc0u;
        if ((int8_t)rt_lb(c, p_ctx + 180u) != 0) {
            ptr = (ptr + 127u) & 0xffffff80u;
        }
        rt_sw(c, r17 + 8u, ptr);

        /* L_0017efd8 */
        uint32_t mode2 = rt_lw(c, obj + 36u);
        uint32_t cnt2  = mode2 + 10u;
        if (cnt2 != 0u) {
            uint8_t *p7_b = toa_fast_ptr(c, p_ctx + 32u, cnt2 * 8u);
            uint8_t *p6_b = toa_fast_ptr(c, r17 + 152u,  cnt2 * 24u);
            uint8_t *p5_b = toa_fast_ptr(c, r17 + 48u,   cnt2 * 8u);
            if (p7_b && p6_b && p5_b) {
                uint32_t out_idx = 0u;
                for (uint32_t i = 0u; i < cnt2; i++) {
                    uint32_t fl = w16_rd32(p7_b + i * 8u);
                    if ((fl & 0x2001u) == 1u) {
                        uint32_t off = w16_rd32(p6_b + i * 24u + (mode2 ? 4u : 0u));
                        uint32_t sz  = w16_rd32(p7_b + i * 8u + 4u) << 2;
                        w16_wr32(p5_b + out_idx * 8u + 0u, ptr + (off << 4));
                        w16_wr32(p5_b + out_idx * 8u + 4u, sz);
                        out_idx++;
                    }
                }
            } else {
                uint32_t p7 = p_ctx + 32u;
                uint32_t p6 = r17 + 156u;
                uint32_t p5 = r17 + 52u;
                for (uint32_t i = 0u; i < cnt2; i++) {
                    uint32_t fl = rt_lw(c, p7);
                    if ((fl & 0x2001u) == 1u) {
                        uint32_t off = (mode2 == 0u) ? rt_lw(c, p6 - 4u) : rt_lw(c, p6);
                        uint32_t base_ptr = rt_lw(c, r17 + 8u);
                        uint32_t sz = rt_lw(c, p7 + 4u) << 2;
                        rt_sw(c, p5 - 4u, base_ptr + (off << 4));
                        rt_sw(c, p5, sz);
                        p5 += 8u;
                    }
                    p6 += 24u;
                    p7 += 8u;
                }
            }
        }

        /* L_0017f030 */
        c->r[4].d[0]  = (uint64_t)(int64_t)(int32_t)obj;
        c->r[31].d[0] = 0x0017f038ull;
        fn_0017cf08(c);
    }

    /* L_0017f038 */
    int8_t n6 = (int8_t)rt_lb(c, p_ctx + 181u);
    uint32_t dst_arr = sp + 288u;
    if (n6 > 0) {
        uint8_t *s_p = toa_fast_ptr(c, r17 + 48u, (uint32_t)n6 * 8u);
        uint8_t *d_p = toa_fast_ptr(c, dst_arr,   (uint32_t)n6 * 4u);
        if (s_p && d_p) {
            for (int32_t i = 0; i < (int32_t)n6; i++) {
                memcpy(d_p + (uint32_t)i * 4u, s_p + (uint32_t)i * 8u, 4u);
            }
        } else {
            for (int32_t i = 0; i < (int32_t)n6; i++) {
                rt_sw(c, dst_arr + (uint32_t)i * 4u, rt_lw(c, r17 + 48u + (uint32_t)i * 8u));
            }
        }
    }

    /* L_0017f0f4 */
    uint32_t cb_fn = rt_lw(c, p_ctx + 8u);
    c->r[4].d[0]  = (uint64_t)(int64_t)(int32_t)obj;
    c->r[5].d[0]  = (uint64_t)(int64_t)(int32_t)dst_arr;
    c->r[31].d[0] = 0x0017f104ull;
    rc_dispatch(c, cb_fn);
    uint32_t ret  = (uint32_t)c->r[2].d[0];

    uint32_t p48  = rt_lw(c, obj + 48u);
    uint32_t blk2 = rt_lw(c, p48);
    uint32_t a0   = rt_lw(c, r17 + 8u);
    uint32_t a1   = rt_lw(c, blk2 + 8u) + blk2 + 219u;
    c->r[4].d[0]  = (uint64_t)(int64_t)(int32_t)a0;
    c->r[5].d[0]  = (uint64_t)(int64_t)(int32_t)a1;
    c->r[31].d[0] = 0x0017f124ull;
    fn_00103798(c);

    c->r[2].d[0]  = (uint64_t)(int64_t)(int32_t)ret;
    c->r[31].d[0] = saved_ra;
    c->r[29].d[0] = (uint64_t)(int64_t)(int32_t)old_sp;
#else
    __real_fn_0017edf8(c);
#endif
}

/* ============================================================================
 * Wave 23A: Native ARM wraps for top Core 0 4-party battle hotspots
 *   1. fn_001821b0 (contains fn_00182328, 15-25.5% Core 0 in 4-party battles)
 *   2. fn_00286db0 (vfprintf / printf / sprintf, 8-12.2% Core 0 in 4-party battles)
 * ============================================================================ */
#ifndef TOA_WAVE23_WRAP_1821B0
#define TOA_WAVE23_WRAP_1821B0 1
#endif
#ifndef TOA_WAVE23_WRAP_VFPRINTF
#define TOA_WAVE23_WRAP_VFPRINTF 1
#endif

static void toa_1821b0_copy_attr(
    uint8_t *ram, uint32_t dst_base_va, uint32_t off_q,
    int32_t n_total, int32_t batch_lim, uint32_t batch_n,
    int16_t tail_sub, int16_t stride_add,
    uint32_t vbase_va, uint32_t attr_off, uint32_t elem_sz,
    uint32_t s0, uint32_t s4, uint32_t s3,
    const uint8_t *s2_p, const uint8_t *s1_p, const uint8_t *s5_p,
    const uint8_t *t8_p, int is_seq_fast)
{
    uint32_t t4_va = dst_base_va + (off_q << 4);
    int32_t t2 = n_total;
    uint32_t t1 = s4;
    uint32_t t5 = 0u;
    const uint8_t *vbase = ram + (vbase_va & 0x01FFFFFFu);

    while (t2 > 0) {
        uint32_t cnt;
        if (batch_lim < t2) {
            cnt = batch_n;
            t2 -= (int32_t)(cnt - s3);
        } else {
            cnt = (uint32_t)t2;
            t2 = 0;
            t4_va -= (uint32_t)((int32_t)tail_sub << 4);
        }
        if (cnt > 0u) {
            uint8_t *dst = ram + (t4_va & 0x01FFFFFFu);
            if (s0 == 0u && s5_p[0] == 1u) {
                if (is_seq_fast) {
                    const uint8_t *src = vbase + (t1 & 0xFFFFu) * 36u + attr_off;
                    if (elem_sz == 12u) {
                        for (uint32_t k = 0; k < cnt; k++) {
                            memcpy(dst, src, 12u);
                            dst += 12u; src += 36u;
                        }
                    } else if (elem_sz == 8u) {
                        for (uint32_t k = 0; k < cnt; k++) {
                            memcpy(dst, src, 8u);
                            dst += 8u; src += 36u;
                        }
                    } else {
                        for (uint32_t k = 0; k < cnt; k++) {
                            memcpy(dst, src, 4u);
                            dst += 4u; src += 36u;
                        }
                    }
                } else {
                    const uint16_t *idx_p = (const uint16_t *)t8_p + t1;
                    if (elem_sz == 12u) {
                        for (uint32_t k = 0; k < cnt; k++) {
                            uint32_t idx = idx_p[k];
                            memcpy(dst, vbase + idx * 36u + attr_off, 12u);
                            dst += 12u;
                        }
                    } else if (elem_sz == 8u) {
                        for (uint32_t k = 0; k < cnt; k++) {
                            uint32_t idx = idx_p[k];
                            memcpy(dst, vbase + idx * 36u + attr_off, 8u);
                            dst += 8u;
                        }
                    } else {
                        for (uint32_t k = 0; k < cnt; k++) {
                            uint32_t idx = idx_p[k];
                            memcpy(dst, vbase + idx * 36u + attr_off, 4u);
                            dst += 4u;
                        }
                    }
                }
                t1 += cnt;
            } else {
                for (uint32_t k = 0; k < cnt; k++) {
                    uint32_t sh2 = s2_p[t5] & 31u;
                    uint32_t sh1 = s1_p[t5] & 31u;
                    uint32_t v1 = (t1 << sh2) << 1;
                    uint16_t iv;
                    memcpy(&iv, t8_p + v1, 2u);
                    uint32_t idx = ((uint32_t)iv + (t1 << sh1)) & 0xFFFFu;
                    memcpy(dst, vbase + idx * 36u + attr_off, elem_sz);
                    dst += elem_sz;
                    t1 += s5_p[t5];
                    t5 = (s0 >> (t5 << 1)) & 3u;
                }
            }
        }
        t1 -= s3;
        t4_va += (uint32_t)((int32_t)stride_add << 4);
    }
}

extern void __real_fn_001821b0(R5900Ctx *c);
void __wrap_fn_001821b0(R5900Ctx *c)
{
#if TOA_WAVE23_WRAP_1821B0
    uint32_t t6 = (uint32_t)c->r[4].d[0];
    uint8_t *t6_p = toa_fast_ptr(c, t6, 56u);
    if (!t6_p) { __real_fn_001821b0(c); return; }

    uint32_t s6, p48, a0_p, flags52;
    memcpy(&s6,      t6_p + 8u,  4u);
    memcpy(&a0_p,    t6_p + 12u, 4u);
    memcpy(&p48,     t6_p + 48u, 4u);
    memcpy(&flags52, t6_p + 52u, 4u);

    uint8_t *s6_p  = toa_fast_ptr(c, s6, 16u);
    uint8_t *a0_pp = toa_fast_ptr(c, a0_p, 4u);
    uint8_t *p48_p = toa_fast_ptr(c, p48, 4u);
    if (!s6_p || !a0_pp || !p48_p) { __real_fn_001821b0(c); return; }

    uint32_t t7_base;
    memcpy(&t7_base, p48_p, 4u);
    uint32_t t7 = t7_base + 24u;
    uint8_t *t7_p = toa_fast_ptr(c, t7, 264u);
    if (!t7_p) { __real_fn_001821b0(c); return; }

    uint32_t flags0, s6_flags, vbase_va, dst_base_va;
    int32_t fp, batch_lim;
    memcpy(&flags0,      a0_pp,       4u);
    memcpy(&s6_flags,    s6_p + 0u,   4u);
    memcpy(&vbase_va,    s6_p + 12u,  4u);
    memcpy(&dst_base_va, t7_p + 8u,   4u);
    memcpy(&fp,          t7_p + 12u,  4u);
    memcpy(&batch_lim,   t7_p + 24u,  4u);

    if ((vbase_va & 0xFE000000u) != 0u || (dst_base_va & 0xFE000000u) != 0u) {
        __real_fn_001821b0(c);
        return;
    }

    const uint32_t tbl_va = 0x005699D8u;
    uint8_t *tbl_p = toa_fast_ptr(c, tbl_va, 24u);
    if (!tbl_p) { __real_fn_001821b0(c); return; }

    uint32_t s0, s4, s3;
    const uint8_t *s2_p, *s1_p, *s5_p;
    if (flags0 & 2u) {
        s0   = tbl_p[7];
        s4   = tbl_p[8];
        s2_p = tbl_p + 9;
        s1_p = tbl_p + 12;
        s5_p = tbl_p + 15;
    } else {
        s0   = tbl_p[2];
        s4   = tbl_p[3];
        s2_p = tbl_p + 4;
        s1_p = tbl_p + 5;
        s5_p = tbl_p + 6;
    }
    s3 = (flags0 & 1u) ? 2u : ((flags0 & 8u) ? 1u : 0u);

    const uint8_t *t8_p;
    int is_seq_fast = 0;
    if (flags0 & 0x100u) {
        t8_p = tbl_p;
        is_seq_fast = (s0 == 0u && s2_p[0] == 0xFFu && s1_p[0] == 0u);
    } else {
        const uint8_t *tmp = s2_p; s2_p = s1_p; s1_p = tmp;
        uint32_t p44;
        memcpy(&p44, t6_p + 44u, 4u);
        uint8_t *p44_p = toa_fast_ptr(c, p44, 4u);
        if (!p44_p) { __real_fn_001821b0(c); return; }
        uint32_t t8_va;
        memcpy(&t8_va, p44_p, 4u);
        if ((t8_va & 0xFE000000u) != 0u) { __real_fn_001821b0(c); return; }
        t8_p = c->ram + (t8_va & 0x01FFFFFFu);
    }

    if (fp > 0) {
        if ((flags52 & 0x10u) && (s6_flags & 0x08u)) {
            uint32_t off_q, batch_n; int16_t tail_sub, stride_add;
            memcpy(&batch_n,    t7_p + 144u, 4u);
            memcpy(&off_q,      t7_p + 152u, 4u);
            memcpy(&stride_add, t7_p + 160u, 2u);
            memcpy(&tail_sub,   t7_p + 164u, 2u);
            toa_1821b0_copy_attr(c->ram, dst_base_va, off_q, fp, batch_lim, batch_n,
                                 tail_sub, stride_add, vbase_va, 0u, 12u,
                                 s0, s4, s3, s2_p, s1_p, s5_p, t8_p, is_seq_fast);
        }
        if ((flags52 & 0x80u) && (s6_flags & 0x01u)) {
            uint32_t off_q, batch_n; int16_t tail_sub, stride_add;
            memcpy(&batch_n,    t7_p + 192u, 4u);
            memcpy(&off_q,      t7_p + 200u, 4u);
            memcpy(&stride_add, t7_p + 208u, 2u);
            memcpy(&tail_sub,   t7_p + 212u, 2u);
            toa_1821b0_copy_attr(c->ram, dst_base_va, off_q, fp, batch_lim, batch_n,
                                 tail_sub, stride_add, vbase_va, 28u, 8u,
                                 s0, s4, s3, s2_p, s1_p, s5_p, t8_p, is_seq_fast);
        }
        if ((flags52 & 0x40u) && (s6_flags & 0x10u)) {
            uint32_t off_q, batch_n; int16_t tail_sub, stride_add;
            memcpy(&batch_n,    t7_p + 240u, 4u);
            memcpy(&off_q,      t7_p + 248u, 4u);
            memcpy(&stride_add, t7_p + 256u, 2u);
            memcpy(&tail_sub,   t7_p + 260u, 2u);
            toa_1821b0_copy_attr(c->ram, dst_base_va, off_q, fp, batch_lim, batch_n,
                                 tail_sub, stride_add, vbase_va, 12u, 4u,
                                 s0, s4, s3, s2_p, s1_p, s5_p, t8_p, is_seq_fast);
        }
    }
    c->r[2].d[0] = 1ull;
#else
    __real_fn_001821b0(c);
#endif
}

extern void __real_fn_00286db0(R5900Ctx *c);
void __wrap_fn_00286db0(R5900Ctx *c)
{
#if TOA_WAVE23_WRAP_VFPRINTF
    uint32_t f_va   = (uint32_t)c->r[4].d[0];
    uint32_t fmt_va = (uint32_t)c->r[5].d[0];
    uint32_t ap_va  = (uint32_t)c->r[6].d[0];

    uint8_t *fp = toa_fast_ptr(c, f_va, 24u);
    if (!fp) { __real_fn_00286db0(c); return; }

    uint16_t flags;
    memcpy(&flags, fp + 12u, 2u);
    if (!(flags & 0x0200u)) {
        /* Not __SSTR (stdout/stderr debug printf/fprintf): dead PS2 console, skip! */
        c->r[2].d[0] = 0ull;
        return;
    }

    uint32_t p_va;
    int32_t w_rem;
    memcpy(&p_va,  fp + 0u, 4u);
    memcpy(&w_rem, fp + 8u, 4u);
    if (w_rem <= 0 || (p_va & 0xFE000000u) != 0u || (fmt_va & 0xFE000000u) != 0u) {
        __real_fn_00286db0(c);
        return;
    }

    const char *fmt = (const char *)(c->ram + (fmt_va & 0x01FFFFFFu));
    char *dst = (char *)(c->ram + (p_va & 0x01FFFFFFu));
    uint32_t cap = (uint32_t)w_rem;
    if (cap > 4096u) cap = 4096u;
    uint32_t out = 0u;
    uint32_t cur_ap = ap_va;

    for (const char *s = fmt; *s; ) {
        if (*s != '%') {
            if (out < cap) dst[out] = *s;
            out++; s++;
            continue;
        }
        const char *spec_start = s++;
        if (*s == '%') {
            if (out < cap) dst[out] = '%';
            out++; s++;
            continue;
        }
        /* Parse flags, width, precision, length; bail to real on '*' or unknown */
        while (*s == '-' || *s == '+' || *s == ' ' || *s == '#' || *s == '0') s++;
        if (*s == '*') { __real_fn_00286db0(c); return; }
        while (*s >= '0' && *s <= '9') s++;
        if (*s == '.') {
            s++;
            if (*s == '*') { __real_fn_00286db0(c); return; }
            while (*s >= '0' && *s <= '9') s++;
        }
        int is_ll = 0;
        if (*s == 'l') { s++; if (*s == 'l') { is_ll = 1; s++; } }
        else if (*s == 'h') { s++; if (*s == 'h') s++; }
        char conv = *s++;
        size_t slen = (size_t)(s - spec_start);
        if (slen >= 30u || !conv) { __real_fn_00286db0(c); return; }

        char subfmt[32];
        memcpy(subfmt, spec_start, slen);
        subfmt[slen] = '\0';

        uint8_t *slot = toa_fast_ptr(c, cur_ap, 8u);
        if (!slot) { __real_fn_00286db0(c); return; }
        uint64_t val64;
        memcpy(&val64, slot, 8u);
        cur_ap += 8u;

        char tmp[128];
        int n = -1;
        switch (conv) {
        case 'd': case 'i':
            n = is_ll ? snprintf(tmp, sizeof(tmp), subfmt, (long long)val64)
                      : snprintf(tmp, sizeof(tmp), subfmt, (int)(int32_t)val64);
            break;
        case 'u': case 'x': case 'X': case 'o': case 'p':
            n = is_ll ? snprintf(tmp, sizeof(tmp), subfmt, (unsigned long long)val64)
                      : snprintf(tmp, sizeof(tmp), subfmt, (unsigned int)(uint32_t)val64);
            break;
        case 'c':
            n = snprintf(tmp, sizeof(tmp), subfmt, (int)(uint32_t)val64);
            break;
        case 's': {
            uint32_t sva = (uint32_t)val64;
            const char *ss = (sva == 0u) ? "(null)"
                : ((sva & 0xFE000000u) == 0u ? (const char *)(c->ram + (sva & 0x01FFFFFFu)) : NULL);
            if (!ss) { __real_fn_00286db0(c); return; }
            n = snprintf(tmp, sizeof(tmp), subfmt, ss);
            break;
        }
        case 'f': case 'F': case 'e': case 'E': case 'g': case 'G': {
            double dv;
            memcpy(&dv, &val64, 8u);
            n = snprintf(tmp, sizeof(tmp), subfmt, dv);
            break;
        }
        default:
            __real_fn_00286db0(c);
            return;
        }
        if (n < 0 || n >= (int)sizeof(tmp)) { __real_fn_00286db0(c); return; }
        for (int k = 0; k < n; k++) {
            if (out < cap) dst[out] = tmp[k];
            out++;
        }
    }

    uint32_t written = (out < cap) ? out : cap;
    p_va += written;
    w_rem -= (int32_t)written;
    memcpy(fp + 0u, &p_va,  4u);
    memcpy(fp + 8u, &w_rem, 4u);
    c->r[2].d[0] = (uint64_t)(int64_t)(int32_t)out;
#else
    __real_fn_00286db0(c);
#endif
}

/* Wave 23D: Native C bitmap slab allocator for fn_0018c940 (encloses fn_0018c998, 3.1-4.4% Core 0).
 * Scans slab bitmaps for first clear MSB bit using ARM CLZ; falls back to __real_fn_0018c940 on slab expansion. */
#ifndef TOA_WAVE23_WRAP_18C940
#define TOA_WAVE23_WRAP_18C940 1
#endif
extern void __real_fn_0018c940(R5900Ctx *c);
void __wrap_fn_0018c940(R5900Ctx *c)
{
#if TOA_WAVE23_WRAP_18C940
    uint32_t pool_va = (uint32_t)c->r[4].d[0];
    uint8_t *pool = toa_fast_ptr(c, pool_va, 20u);
    if (!pool) { __real_fn_0018c940(c); return; }

    uint32_t elem_sz, cap, bmap_len, align, node_va;
    memcpy(&elem_sz,  pool + 0u,  4u);
    memcpy(&cap,      pool + 4u,  4u);
    memcpy(&bmap_len, pool + 8u,  4u);
    memcpy(&align,    pool + 12u, 4u);
    memcpy(&node_va,  pool + 16u, 4u);
    uint32_t head_va = pool_va + 16u;

    uint32_t guard = 0u;
    while (node_va != head_va) {
        if (++guard > 4096u) { __real_fn_0018c940(c); return; }
        uint8_t *node = toa_fast_ptr(c, node_va, 8u + bmap_len);
        if (!node) { __real_fn_0018c940(c); return; }

        if (bmap_len != 0u) {
            uint8_t *bmap = node + 8u;
            uint32_t rem = cap;
            uint32_t bit_base = 0u;
            for (uint32_t i = 0u; i < bmap_len; i++) {
                uint8_t b = bmap[i];
                if (b == 0xFFu) {
                    rem -= 8u;
                    bit_base += 8u;
                    continue;
                }
                if (rem == 0u) break;
                uint32_t inv = (uint32_t)(uint8_t)(~b);
                uint32_t bit = (uint32_t)__builtin_clz(inv) - 24u;
                if (bit < rem) {
                    bmap[i] = (uint8_t)(b | (0x80u >> bit));
                    uint32_t slot_idx = bit_base + bit;
                    uint32_t raw_base = node_va + bmap_len + 8u;
                    uint32_t data_base = (raw_base + align - 1u) & (uint32_t)(-(int32_t)align);
                    uint32_t res = data_base + slot_idx * elem_sz;
                    c->r[2].d[0] = (uint64_t)(int64_t)(int32_t)res;
                    return;
                }
                break;
            }
        }
        memcpy(&node_va, node + 0u, 4u);
    }
    __real_fn_0018c940(c);
#else
    __real_fn_0018c940(c);
#endif
}

/* Wave 23E: Native C RenderWare PS2 GS VRAM texture cache manager for fn_001be698
 * (encloses fn_001be908 3.1-5.0% and fn_001beac8 3.7-11.2% = up to 16.2% Core 0 in Nebilim). */
#ifndef TOA_WAVE23_WRAP_1BE698
#define TOA_WAVE23_WRAP_1BE698 1 /* Restored: cleared of rock blinking; saves ~9-12% Core 0 (fn_001be908 + fn_001beac8) */
#endif
extern void __real_fn_001be698(R5900Ctx *c);
extern void fn_001bdd88(R5900Ctx *c);
void __wrap_fn_001be698(R5900Ctx *c)
{
#if TOA_WAVE23_WRAP_1BE698
    uint32_t tex_va = (uint32_t)c->r[4].d[0];
    uint32_t check_only = (uint32_t)c->r[5].d[0];
    uint32_t gp = (uint32_t)c->r[28].d[0];
    uint8_t *gp_p = toa_fast_ptr(c, gp - 23240u, 4u);
    uint8_t *cache_p = toa_fast_ptr(c, 0x00508280u, 52u);
    if (!gp_p || !cache_p) { __real_fn_001be698(c); return; }

    uint32_t gp_off;
    memcpy(&gp_off, gp_p, 4u);
    uint32_t ext_va = tex_va + gp_off;
    uint8_t *ext = toa_fast_ptr(c, ext_va, 92u);
    if (!ext) { __real_fn_001be698(c); return; }

    if ((ext[54] & 1u) == 0u && check_only != 0u) return;

    uint32_t head, tail, num_fixed, cap, entries_va, vram_base, vram_sz, pin0, pin1;
    memcpy(&head,       cache_p + 4u,  4u);
    memcpy(&tail,       cache_p + 8u,  4u);
    memcpy(&num_fixed,  cache_p + 12u, 4u);
    memcpy(&cap,        cache_p + 16u, 4u);
    memcpy(&entries_va, cache_p + 20u, 4u);
    memcpy(&vram_base,  cache_p + 24u, 4u);
    memcpy(&vram_sz,    cache_p + 28u, 4u);
    memcpy(&pin0,       cache_p + 44u, 4u);
    memcpy(&pin1,       cache_p + 48u, 4u);
    if (cap == 0u || cap > 4096u) { __real_fn_001be698(c); return; }

    uint8_t *entries = toa_fast_ptr(c, entries_va, (cap + 1u) * 12u);
    if (!entries) { __real_fn_001be698(c); return; }

    uint32_t slot88;
    memcpy(&slot88, ext + 88u, 4u);
    if (slot88 != 0u) {
        uint32_t diff = slot88 - entries_va;
        uint32_t idx = (uint32_t)(((uint64_t)diff * 0xaaaaaaabULL) >> 35);
        if (head == idx) {
            if (check_only != 0u) return;
            __real_fn_001be698(c);
            return;
        }
    }
    if (ext[23] != 0u) return;

    uint32_t vram_end;
    if (cap == num_fixed) {
        vram_end = vram_base + vram_sz;
    } else {
        memcpy(&vram_end, entries + cap * 12u + 4u, 4u);
    }

    uint32_t tex_sz;
    memcpy(&tex_sz, ext + 48u, 4u);
    uint32_t vram_addr;
    if (head != 0xFFFFFFFFu) {
        uint32_t h_addr, h_sz;
        memcpy(&h_addr, entries + head * 12u + 4u, 4u);
        memcpy(&h_sz,   entries + head * 12u + 8u, 4u);
        uint32_t cand = h_addr + h_sz;
        if ((uint32_t)(vram_end - cand) >= tex_sz) {
            vram_addr = cand;
        } else {
            vram_addr = vram_base;
            if ((uint32_t)(vram_end - vram_addr) < tex_sz) return;
        }
    } else {
        vram_addr = vram_base;
        if ((uint32_t)(vram_end - vram_addr) < tex_sz) return;
    }

    uint32_t aligned_sz = (tex_sz + 2047u) & 0xFFFFF800u;

    /* Loop 1 (fn_001be908): pin-overlap check when check_only != 0 */
    if (check_only != 0u && head != 0xFFFFFFFFu) {
        if (pin0 != 0xFFFFFFFFu) {
            uint32_t pt; memcpy(&pt, entries + pin0 * 12u, 4u);
            if (pt == 0u) { pin0 = 0xFFFFFFFFu; memcpy(cache_p + 44u, &pin0, 4u); }
        }
        if (pin1 != 0xFFFFFFFFu) {
            uint32_t pt; memcpy(&pt, entries + pin1 * 12u, 4u);
            if (pt == 0u) { pin1 = 0xFFFFFFFFu; memcpy(cache_p + 48u, &pin1, 4u); }
        }
        uint32_t r8 = head + 1u;
        if (r8 == cap) r8 = 0u;
        uint32_t r7 = tail;
        if (r8 == r7) {
            if (r8 == pin0 || r8 == pin1) return;
            r7 = r8 + 1u;
            if (r7 == cap) r7 = 0u;
        }
        uint32_t h_addr, h_sz;
        memcpy(&h_addr, entries + head * 12u + 4u, 4u);
        memcpy(&h_sz,   entries + head * 12u + 8u, 4u);
        uint32_t r9 = vram_addr + aligned_sz;
        int r12 = (h_addr < vram_addr);
        int r11 = (vram_addr < (uint32_t)(h_addr + h_sz));

        while (r8 != r7) {
            uint32_t e_tex; memcpy(&e_tex, entries + r7 * 12u, 4u);
            if (e_tex == 0u) {
                r7++; if (r7 == cap) r7 = 0u;
                continue;
            }
            uint32_t e_addr; memcpy(&e_addr, entries + r7 * 12u + 4u, 4u);
            int overlaps = 0;
            if (h_addr < e_addr) {
                if (!r11 || !r12) overlaps = 1;
                else break;
            } else {
                if (e_addr >= r9) break;
                if (e_addr >= vram_addr) overlaps = 1;
                else break;
            }
            if (overlaps) {
                if (r7 == pin0 || r7 == pin1) return;
                r7++; if (r7 == cap) r7 = 0u;
            }
        }
    }

    /* Detach old slot & invoke fn_001bdd88(tex, vram_addr, check_only) */
    memcpy(&slot88, ext + 88u, 4u);
    if (slot88 != 0u) {
        uint8_t *old_s = toa_fast_ptr(c, slot88, 4u);
        uint32_t zero = 0u;
        if (old_s) memcpy(old_s, &zero, 4u);
        memcpy(ext + 88u, &zero, 4u);
    }

    uint64_t saved_ra = c->r[31].d[0];
    c->r[4].d[0] = (uint64_t)(int64_t)(int32_t)tex_va;
    c->r[5].d[0] = (uint64_t)(int64_t)(int32_t)vram_addr;
    c->r[6].d[0] = (uint64_t)(int64_t)(int32_t)check_only;
    fn_001bdd88(c);
    c->r[31].d[0] = saved_ra;

    /* Re-read head/tail/entries_va in case fn_001bdd88 touched cache */
    memcpy(&head,       cache_p + 4u,  4u);
    memcpy(&tail,       cache_p + 8u,  4u);
    memcpy(&cap,        cache_p + 16u, 4u);
    memcpy(&entries_va, cache_p + 20u, 4u);
    entries = toa_fast_ptr(c, entries_va, (cap + 1u) * 12u);
    if (!entries) return;

    if (head == 0xFFFFFFFFu) {
        uint32_t zero = 0u;
        memcpy(cache_p + 4u, &zero, 4u);
        memcpy(cache_p + 8u, &zero, 4u);
        memcpy(ext + 88u, &entries_va, 4u);
        memcpy(entries + 0u, &tex_va, 4u);
        memcpy(entries + 4u, &vram_addr, 4u);
        memcpy(entries + 8u, &aligned_sz, 4u);
        return;
    }

    uint32_t r8 = head + 1u;
    if (r8 == cap) r8 = 0u;
    if (r8 == tail) {
        uint32_t old_tex; memcpy(&old_tex, entries + r8 * 12u, 4u);
        if (old_tex != 0u) {
            uint8_t *oext = toa_fast_ptr(c, old_tex + gp_off, 92u);
            if (oext) {
                uint32_t oslot; memcpy(&oslot, oext + 88u, 4u);
                uint32_t zero = 0u;
                memcpy(oext + 88u, &zero, 4u);
                uint8_t *osp = toa_fast_ptr(c, oslot, 4u);
                if (osp) memcpy(osp, &zero, 4u);
            }
        }
        tail++;
        if (tail == cap) tail = 0u;
        memcpy(cache_p + 8u, &tail, 4u);
    }

    uint32_t new_slot_va = entries_va + r8 * 12u;
    memcpy(ext + 88u, &new_slot_va, 4u);
    memcpy(entries + r8 * 12u + 0u, &tex_va, 4u);
    memcpy(entries + r8 * 12u + 4u, &vram_addr, 4u);
    memcpy(entries + r8 * 12u + 8u, &aligned_sz, 4u);

    /* Loop 2 (fn_001beac8): evict tail entries overlapping [vram_addr, vram_addr + aligned_sz) */
    uint32_t old_h_addr, old_h_sz;
    memcpy(&old_h_addr, entries + head * 12u + 4u, 4u);
    memcpy(&old_h_sz,   entries + head * 12u + 8u, 4u);
    uint32_t r10 = vram_addr + aligned_sz;
    int r12 = (old_h_addr < vram_addr);
    int r11 = (vram_addr < (uint32_t)(old_h_addr + old_h_sz));

    for (;;) {
        uint32_t e_tex; memcpy(&e_tex, entries + tail * 12u, 4u);
        if (e_tex != 0u) {
            if (r8 == tail) break;
            uint32_t e_addr; memcpy(&e_addr, entries + tail * 12u + 4u, 4u);
            int evict = 0;
            if (old_h_addr < e_addr) {
                if (!r11 || !r12) evict = 1;
                else break;
            } else {
                if (e_addr >= r10) break;
                if (e_addr >= vram_addr) evict = 1;
                else break;
            }
            if (evict) {
                uint8_t *oext = toa_fast_ptr(c, e_tex + gp_off, 92u);
                if (oext) {
                    uint32_t oslot; memcpy(&oslot, oext + 88u, 4u);
                    uint32_t zero = 0u;
                    memcpy(oext + 88u, &zero, 4u);
                    uint8_t *osp = toa_fast_ptr(c, oslot, 4u);
                    if (osp) memcpy(osp, &zero, 4u);
                }
            }
        }
        for (;;) {
            tail++;
            if (tail == cap) tail = 0u;
            uint32_t nt; memcpy(&nt, entries + tail * 12u, 4u);
            if (nt != 0u) break;
        }
    }
    memcpy(cache_p + 8u, &tail, 4u);
    memcpy(cache_p + 4u, &r8, 4u);
#else
    __real_fn_001be698(c);
#endif
}

/* =========================================================================
 * Wave 24: Core 0 Battle FPS Native ARM/VFP Wraps
 *   - fn_002799e0: asinf (3.1% Core 0 in Nebilim battle)
 *   - fn_0018b7f8: RwMatrixTranslate (72 FPU ops, hot callee of fn_0020b350 16.3%)
 *   - fn_00187f68: RtQuatConvertFromMatrix (36 FPU ops, hot callee of fn_0020b350)
 *   - fn_0033f180 / fn_0033f2b0: leaf float setters in fn_0033d3b8 (5.8%)
 * ========================================================================= */
#ifndef TOA_WAVE24_WRAP_ASINF
#define TOA_WAVE24_WRAP_ASINF 1
#endif
#ifndef TOA_WAVE24_WRAP_RW_MATH
#define TOA_WAVE24_WRAP_RW_MATH 1
#endif

extern void __real_fn_002799e0(R5900Ctx *c);
void __wrap_fn_002799e0(R5900Ctx *c)
{
#if TOA_WAVE24_WRAP_ASINF
    float x;
    memcpy(&x, &c->fpr[12].u, 4u);
    float r = asinf(x);
    memcpy(&c->fpr[0].u, &r, 4u);
#else
    __real_fn_002799e0(c);
#endif
}

extern void __real_fn_0018b7f8(R5900Ctx *c);
void __wrap_fn_0018b7f8(R5900Ctx *c)
{
#if TOA_WAVE24_WRAP_RW_MATH
    uint32_t m_va = (uint32_t)c->r[4].d[0];
    uint32_t v_va = (uint32_t)c->r[5].d[0];
    uint32_t mode = (uint32_t)c->r[6].d[0];
    if (mode > 2u) { __real_fn_0018b7f8(c); return; }
    uint8_t *mp = toa_fast_ptr(c, m_va, 64u);
    uint8_t *vp = toa_fast_ptr(c, v_va, 12u);
    if (!mp || !vp) { __real_fn_0018b7f8(c); return; }
    float vx, vy, vz;
    memcpy(&vx, vp + 0u, 4u);
    memcpy(&vy, vp + 4u, 4u);
    memcpy(&vz, vp + 8u, 4u);
    float *m = (float *)mp;
    uint32_t fl;
    memcpy(&fl, mp + 12u, 4u);
    if (mode == 0u) {
        m[0] = 1.0f; m[1] = 0.0f; m[2] = 0.0f;
        m[4] = 0.0f; m[5] = 1.0f; m[6] = 0.0f;
        m[8] = 0.0f; m[9] = 0.0f; m[10] = 1.0f;
        m[12] = vx;  m[13] = vy;  m[14] = vz;
        fl = (fl | 0x00020003u) & ~0x00020000u;
    } else if (mode == 1u) {
        m[12] += vx * m[0] + vy * m[4] + vz * m[8];
        m[13] += vx * m[1] + vy * m[5] + vz * m[9];
        m[14] += vx * m[2] + vy * m[6] + vz * m[10];
        fl &= ~0x00020000u;
    } else {
        m[12] += vx;
        m[13] += vy;
        m[14] += vz;
        fl &= ~0x00020000u;
    }
    memcpy(mp + 12u, &fl, 4u);
    c->r[2].d[0] = (uint64_t)(int64_t)(int32_t)m_va;
#else
    __real_fn_0018b7f8(c);
#endif
}

extern void __real_fn_00187f68(R5900Ctx *c);
void __wrap_fn_00187f68(R5900Ctx *c)
{
#if TOA_WAVE24_WRAP_RW_MATH
    uint32_t q_va = (uint32_t)c->r[4].d[0];
    uint32_t m_va = (uint32_t)c->r[5].d[0];
    if (!q_va || !m_va) { c->r[2].d[0] = 0ull; return; }
    uint8_t *qp = toa_fast_ptr(c, q_va, 16u);
    uint8_t *mp = toa_fast_ptr(c, m_va, 48u);
    if (!qp || !mp) { __real_fn_00187f68(c); return; }
    const float *m = (const float *)mp;
    float tr = m[0] + m[5] + m[10];
    if (tr > 0.0f) {
        float s = sqrtf(tr + 1.0f);
        float inv = 0.5f / s;
        float qx = (m[6] - m[9]) * inv;
        float qy = (m[8] - m[2]) * inv;
        float qz = (m[1] - m[4]) * inv;
        float qw = s * 0.5f;
        memcpy(qp + 0u,  &qx, 4u);
        memcpy(qp + 4u,  &qy, 4u);
        memcpy(qp + 8u,  &qz, 4u);
        memcpy(qp + 12u, &qw, 4u);
        c->r[2].d[0] = 1ull;
        return;
    }
    __real_fn_00187f68(c);
#else
    __real_fn_00187f68(c);
#endif
}

extern void __real_fn_0033f180(R5900Ctx *c);
void __wrap_fn_0033f180(R5900Ctx *c)
{
#if TOA_WAVE24_WRAP_RW_MATH
    uint32_t a0 = (uint32_t)c->r[4].d[0];
    uint8_t *p = toa_fast_ptr(c, a0, 384u);
    if (!p) { __real_fn_0033f180(c); return; }
    float f12, f13, f14, cur0, cur1;
    memcpy(&f12, &c->fpr[12].u, 4u);
    memcpy(&f13, &c->fpr[13].u, 4u);
    memcpy(&f14, &c->fpr[14].u, 4u);
    memcpy(p + 380u, &f12, 4u);
    memcpy(&cur0, p + 352u, 4u);
    memcpy(&cur1, p + 356u, 4u);
    if (cur0 != f13 || cur1 != f14) {
        memcpy(p + 352u, &f13, 4u);
        memcpy(p + 356u, &f14, 4u);
        p[4] = 1u;
    }
#else
    __real_fn_0033f180(c);
#endif
}

extern void __real_fn_0033f2b0(R5900Ctx *c);
void __wrap_fn_0033f2b0(R5900Ctx *c)
{
#if TOA_WAVE24_WRAP_RW_MATH
    uint32_t a0 = (uint32_t)c->r[4].d[0];
    uint32_t a1 = (uint32_t)c->r[5].d[0];
    uint8_t *p0 = toa_fast_ptr(c, a0, 368u);
    uint8_t *p1 = toa_fast_ptr(c, a1, 8u);
    if (!p0 || !p1) { __real_fn_0033f2b0(c); return; }
    memcpy(p0 + 360u, p1 + 0u, 8u);
    p0[4] = 1u;
#else
    __real_fn_0033f2b0(c);
#endif
}

/* =========================================================================
 * Wave 28: Native ARM/VFP Wraps for RenderWare Matrix & Frame Transforms
 *   Hot callees of fn_0020b350 (14.1-18.3% Core 0 in steady 4-party battle):
 *   - fn_0018b1b8: RwMatrixRotateOneMinusCosineSine (eliminates 2 SW VU0 COP2 matmuls)
 *   - fn_0018bd50: RwMatrixRotate (axis norm + sinf/cosf + inline omcs)
 *   - fn_0018b5b8: RwMatrixScale (leaf matrix scale op 0/1/2)
 *   - fn_00195a00: RwFrameTranslate (+ inline dirty-frame list update)
 *   - fn_00195a80: RwFrameRotate    (+ inline dirty-frame list update)
 *   - fn_00195b00: RwFrameScale     (+ inline dirty-frame list update)
 * ========================================================================= */
#ifndef TOA_WAVE28_WRAP_RW_FRAME_ROT
#define TOA_WAVE28_WRAP_RW_FRAME_ROT 1
#endif

#if TOA_WAVE28_WRAP_RW_FRAME_ROT
static inline int toa_rw_matrix_translate_impl(R5900Ctx *c, uint32_t m_va, uint32_t v_va, uint32_t mode)
{
    if (mode > 2u) return 0;
    uint8_t *mp = toa_fast_ptr(c, m_va, 64u);
    uint8_t *vp = toa_fast_ptr(c, v_va, 12u);
    if (!mp || !vp) return 0;
    float vx, vy, vz;
    memcpy(&vx, vp + 0u, 4u);
    memcpy(&vy, vp + 4u, 4u);
    memcpy(&vz, vp + 8u, 4u);
    float *m = (float *)mp;
    uint32_t fl;
    memcpy(&fl, mp + 12u, 4u);
    if (mode == 0u) {
        m[0] = 1.0f; m[1] = 0.0f; m[2] = 0.0f;
        m[4] = 0.0f; m[5] = 1.0f; m[6] = 0.0f;
        m[8] = 0.0f; m[9] = 0.0f; m[10] = 1.0f;
        m[12] = vx;  m[13] = vy;  m[14] = vz;
        fl = (fl | 0x00020003u) & ~0x00020000u;
    } else if (mode == 1u) {
        m[12] += vx * m[0] + vy * m[4] + vz * m[8];
        m[13] += vx * m[1] + vy * m[5] + vz * m[9];
        m[14] += vx * m[2] + vy * m[6] + vz * m[10];
        fl &= ~0x00020000u;
    } else {
        m[12] += vx;
        m[13] += vy;
        m[14] += vz;
        fl &= ~0x00020000u;
    }
    memcpy(mp + 12u, &fl, 4u);
    return 1;
}

static inline int toa_rw_matrix_scale_impl(R5900Ctx *c, uint32_t m_va, uint32_t v_va, uint32_t mode)
{
    if (mode > 2u) return 0;
    uint8_t *mp = toa_fast_ptr(c, m_va, 64u);
    uint8_t *vp = toa_fast_ptr(c, v_va, 12u);
    if (!mp || !vp) return 0;
    float sx, sy, sz;
    memcpy(&sx, vp + 0u, 4u);
    memcpy(&sy, vp + 4u, 4u);
    memcpy(&sz, vp + 8u, 4u);
    float *m = (float *)mp;
    uint32_t fl;
    memcpy(&fl, mp + 12u, 4u);
    if (mode == 0u) {
        m[0] = sx;   m[1] = 0.0f; m[2] = 0.0f;
        m[4] = 0.0f; m[5] = sy;   m[6] = 0.0f;
        m[8] = 0.0f; m[9] = 0.0f; m[10] = sz;
        m[12] = 0.0f; m[13] = 0.0f; m[14] = 0.0f;
    } else if (mode == 1u) {
        m[0] *= sx; m[1] *= sx; m[2] *= sx;
        m[4] *= sy; m[5] *= sy; m[6] *= sy;
        m[8] *= sz; m[9] *= sz; m[10] *= sz;
    } else {
        m[0]  *= sx; m[1]  *= sy; m[2]  *= sz;
        m[4]  *= sx; m[5]  *= sy; m[6]  *= sz;
        m[8]  *= sx; m[9]  *= sy; m[10] *= sz;
        m[12] *= sx; m[13] *= sy; m[14] *= sz;
    }
    fl &= 0xFFFDFFFCu;
    memcpy(mp + 12u, &fl, 4u);
    return 1;
}

static inline int toa_rw_matrix_rotate_omcs_impl(R5900Ctx *c, uint32_t m_va, float ux, float uy, float uz, float omc, float s, uint32_t mode)
{
    if (mode > 2u) return 0;
    uint8_t *mp = toa_fast_ptr(c, m_va, 64u);
    if (!mp) return 0;
    float xx = (1.0f - ux * ux) * omc;
    float yy = (1.0f - uy * uy) * omc;
    float zz = (1.0f - uz * uz) * omc;
    float xy = (ux * uy) * omc;
    float yz = (uy * uz) * omc;
    float zx = (uz * ux) * omc;
    float xs = ux * s;
    float ys = uy * s;
    float zs = uz * s;

    float r00 = 1.0f - xx, r01 = xy + zs,   r02 = zx - ys;
    float r10 = xy - zs,   r11 = 1.0f - yy, r12 = yz + xs;
    float r20 = zx + ys,   r21 = yz - xs,   r22 = 1.0f - zz;

    float *m = (float *)mp;
    if (mode == 0u) {
        m[0] = r00; m[1] = r01; m[2] = r02;
        m[4] = r10; m[5] = r11; m[6] = r12;
        m[8] = r20; m[9] = r21; m[10] = r22;
        m[12] = 0.0f; m[13] = 0.0f; m[14] = 0.0f;
        uint32_t fl = 3u;
        memcpy(mp + 12u, &fl, 4u);
    } else if (mode == 1u) {
        float m00 = m[0], m01 = m[1], m02 = m[2];
        float m10 = m[4], m11 = m[5], m12 = m[6];
        float m20 = m[8], m21 = m[9], m22 = m[10];
        m[0]  = r00 * m00 + r01 * m10 + r02 * m20;
        m[1]  = r00 * m01 + r01 * m11 + r02 * m21;
        m[2]  = r00 * m02 + r01 * m12 + r02 * m22;
        m[4]  = r10 * m00 + r11 * m10 + r12 * m20;
        m[5]  = r10 * m01 + r11 * m11 + r12 * m21;
        m[6]  = r10 * m02 + r11 * m12 + r12 * m22;
        m[8]  = r20 * m00 + r21 * m10 + r22 * m20;
        m[9]  = r20 * m01 + r21 * m11 + r22 * m21;
        m[10] = r20 * m02 + r21 * m12 + r22 * m22;
        uint32_t fl;
        memcpy(&fl, mp + 12u, 4u);
        fl &= 3u;
        memcpy(mp + 12u, &fl, 4u);
    } else {
        float m00 = m[0],  m01 = m[1],  m02 = m[2];
        float m10 = m[4],  m11 = m[5],  m12 = m[6];
        float m20 = m[8],  m21 = m[9],  m22 = m[10];
        float m30 = m[12], m31 = m[13], m32 = m[14];
        m[0]  = m00 * r00 + m01 * r10 + m02 * r20;
        m[1]  = m00 * r01 + m01 * r11 + m02 * r21;
        m[2]  = m00 * r02 + m01 * r12 + m02 * r22;
        m[4]  = m10 * r00 + m11 * r10 + m12 * r20;
        m[5]  = m10 * r01 + m11 * r11 + m12 * r21;
        m[6]  = m10 * r02 + m11 * r12 + m12 * r22;
        m[8]  = m20 * r00 + m21 * r10 + m22 * r20;
        m[9]  = m20 * r01 + m21 * r11 + m22 * r21;
        m[10] = m20 * r02 + m21 * r12 + m22 * r22;
        m[12] = m30 * r00 + m31 * r10 + m32 * r20;
        m[13] = m30 * r01 + m31 * r11 + m32 * r21;
        m[14] = m30 * r02 + m31 * r12 + m32 * r22;
        uint32_t fl;
        memcpy(&fl, mp + 12u, 4u);
        fl &= 3u;
        memcpy(mp + 12u, &fl, 4u);
    }
    return 1;
}

static inline int toa_rw_matrix_rotate_impl(R5900Ctx *c, uint32_t m_va, uint32_t axis_va, float angle_deg, uint32_t mode)
{
    if (mode > 2u) return 0;
    uint8_t *ap = toa_fast_ptr(c, axis_va, 12u);
    if (!ap) return 0;
    float ax, ay, az;
    memcpy(&ax, ap + 0u, 4u);
    memcpy(&ay, ap + 4u, 4u);
    memcpy(&az, ap + 8u, 4u);
    float len = sqrtf(ax * ax + ay * ay + az * az);
    float scale = (len > 0.0f) ? (1.0f / len) : len;
    float ux = ax * scale, uy = ay * scale, uz = az * scale;
    float rad = angle_deg * 0.0174532924f; /* exact 0x3C8EFA35 at gp-32744 */
    float s = sinf(rad);
    float omc = 1.0f - cosf(rad);
    return toa_rw_matrix_rotate_omcs_impl(c, m_va, ux, uy, uz, omc, s, mode);
}

static inline int toa_rw_frame_can_dirty(R5900Ctx *c, const uint8_t *fp)
{
    uint32_t root_va;
    memcpy(&root_va, fp + 160u, 4u);
    uint8_t *rp = toa_fast_ptr(c, root_va, 16u);
    if (!rp) return 0;
    if ((rp[3] & 3u) == 0u) {
        const uint32_t head_va = 0x005e8ce4u;
        uint8_t *hp = toa_fast_ptr(c, head_va, 4u);
        if (!hp) return 0;
        uint32_t old_next_va;
        memcpy(&old_next_va, hp, 4u);
        if (!toa_fast_ptr(c, old_next_va, 8u)) return 0;
    }
    return 1;
}

static inline void toa_rw_frame_mark_dirty(R5900Ctx *c, uint8_t *fp)
{
    uint32_t root_va;
    memcpy(&root_va, fp + 160u, 4u);
    uint8_t *rp = toa_fast_ptr(c, root_va, 16u);
    uint8_t rflags = rp[3];
    if ((rflags & 3u) == 0u) {
        const uint32_t head_va = 0x005e8ce4u;
        uint8_t *hp = toa_fast_ptr(c, head_va, 4u);
        uint32_t old_next_va;
        memcpy(&old_next_va, hp, 4u);
        uint8_t *onp = toa_fast_ptr(c, old_next_va, 8u);
        uint32_t node_va = root_va + 8u;
        memcpy(rp + 12u, &head_va, 4u);
        memcpy(rp + 8u, &old_next_va, 4u);
        memcpy(onp + 4u, &node_va, 4u);
        memcpy(hp, &node_va, 4u);
    }
    rp[3] = (uint8_t)(rflags | 3u);
    fp[3] = (uint8_t)(fp[3] | 0x0Cu);
}
#endif

extern void __real_fn_0018b1b8(R5900Ctx *c);
void __wrap_fn_0018b1b8(R5900Ctx *c)
{
#if TOA_WAVE28_WRAP_RW_FRAME_ROT
    uint32_t m_va = (uint32_t)c->r[4].d[0];
    uint32_t a_va = (uint32_t)c->r[5].d[0];
    uint32_t mode = (uint32_t)c->r[6].d[0];
    uint8_t *ap = toa_fast_ptr(c, a_va, 12u);
    if (!ap) { __real_fn_0018b1b8(c); return; }
    float ux, uy, uz, omc, s;
    memcpy(&ux, ap + 0u, 4u);
    memcpy(&uy, ap + 4u, 4u);
    memcpy(&uz, ap + 8u, 4u);
    memcpy(&omc, &c->fpr[12].u, 4u);
    memcpy(&s,   &c->fpr[13].u, 4u);
    if (!toa_rw_matrix_rotate_omcs_impl(c, m_va, ux, uy, uz, omc, s, mode)) {
        __real_fn_0018b1b8(c);
        return;
    }
    c->r[2].d[0] = (uint64_t)(int64_t)(int32_t)m_va;
#else
    __real_fn_0018b1b8(c);
#endif
}

extern void __real_fn_0018bd50(R5900Ctx *c);
void __wrap_fn_0018bd50(R5900Ctx *c)
{
#if TOA_WAVE28_WRAP_RW_FRAME_ROT
    uint32_t m_va = (uint32_t)c->r[4].d[0];
    uint32_t a_va = (uint32_t)c->r[5].d[0];
    uint32_t mode = (uint32_t)c->r[6].d[0];
    float angle;
    memcpy(&angle, &c->fpr[12].u, 4u);
    if (!toa_rw_matrix_rotate_impl(c, m_va, a_va, angle, mode)) {
        __real_fn_0018bd50(c);
        return;
    }
    c->r[2].d[0] = (uint64_t)(int64_t)(int32_t)m_va;
#else
    __real_fn_0018bd50(c);
#endif
}

extern void __real_fn_0018b5b8(R5900Ctx *c);
void __wrap_fn_0018b5b8(R5900Ctx *c)
{
#if TOA_WAVE28_WRAP_RW_FRAME_ROT
    uint32_t m_va = (uint32_t)c->r[4].d[0];
    uint32_t v_va = (uint32_t)c->r[5].d[0];
    uint32_t mode = (uint32_t)c->r[6].d[0];
    if (!toa_rw_matrix_scale_impl(c, m_va, v_va, mode)) {
        __real_fn_0018b5b8(c);
        return;
    }
    c->r[2].d[0] = (uint64_t)(int64_t)(int32_t)m_va;
#else
    __real_fn_0018b5b8(c);
#endif
}

extern void __real_fn_00195a00(R5900Ctx *c);
void __wrap_fn_00195a00(R5900Ctx *c)
{
#if TOA_WAVE28_WRAP_RW_FRAME_ROT
    uint32_t f_va = (uint32_t)c->r[4].d[0];
    uint32_t v_va = (uint32_t)c->r[5].d[0];
    uint32_t mode = (uint32_t)c->r[6].d[0];
    uint8_t *fp = toa_fast_ptr(c, f_va, 164u);
    if (!fp || mode > 2u || !toa_rw_frame_can_dirty(c, fp) ||
        !toa_rw_matrix_translate_impl(c, f_va + 16u, v_va, mode)) {
        __real_fn_00195a00(c);
        return;
    }
    toa_rw_frame_mark_dirty(c, fp);
    c->r[2].d[0] = (uint64_t)(int64_t)(int32_t)f_va;
#else
    __real_fn_00195a00(c);
#endif
}

extern void __real_fn_00195a80(R5900Ctx *c);
void __wrap_fn_00195a80(R5900Ctx *c)
{
#if TOA_WAVE28_WRAP_RW_FRAME_ROT
    uint32_t f_va = (uint32_t)c->r[4].d[0];
    uint32_t a_va = (uint32_t)c->r[5].d[0];
    uint32_t mode = (uint32_t)c->r[6].d[0];
    float angle;
    memcpy(&angle, &c->fpr[12].u, 4u);
    uint8_t *fp = toa_fast_ptr(c, f_va, 164u);
    if (!fp || mode > 2u || !toa_rw_frame_can_dirty(c, fp) ||
        !toa_rw_matrix_rotate_impl(c, f_va + 16u, a_va, angle, mode)) {
        __real_fn_00195a80(c);
        return;
    }
    toa_rw_frame_mark_dirty(c, fp);
    c->r[2].d[0] = (uint64_t)(int64_t)(int32_t)f_va;
#else
    __real_fn_00195a80(c);
#endif
}

extern void __real_fn_00195b00(R5900Ctx *c);
void __wrap_fn_00195b00(R5900Ctx *c)
{
#if TOA_WAVE28_WRAP_RW_FRAME_ROT
    uint32_t f_va = (uint32_t)c->r[4].d[0];
    uint32_t v_va = (uint32_t)c->r[5].d[0];
    uint32_t mode = (uint32_t)c->r[6].d[0];
    uint8_t *fp = toa_fast_ptr(c, f_va, 164u);
    if (!fp || mode > 2u || !toa_rw_frame_can_dirty(c, fp) ||
        !toa_rw_matrix_scale_impl(c, f_va + 16u, v_va, mode)) {
        __real_fn_00195b00(c);
        return;
    }
    toa_rw_frame_mark_dirty(c, fp);
    c->r[2].d[0] = (uint64_t)(int64_t)(int32_t)f_va;
#else
    __real_fn_00195b00(c);
#endif
}

/* Wave 29: Native ARM/VFP wraps for hot World Map / Town RenderWare frame & bounding-sphere helpers
 * (fn_00196378 RwFrameDirty, fn_001961b0 RwFrameGetLTM, fn_00165cf8 RpAtomicGetWorldBoundingSphere) */
#ifndef TOA_WAVE29_WRAP_RW_FRAME_LTM
#define TOA_WAVE29_WRAP_RW_FRAME_LTM 1
#endif

extern void fn_0019a8a8(R5900Ctx *c);

extern void __real_fn_00196378(R5900Ctx *c);
void __wrap_fn_00196378(R5900Ctx *c)
{
#if TOA_WAVE29_WRAP_RW_FRAME_LTM
    uint32_t f_va = (uint32_t)c->r[4].d[0];
    uint8_t *fp = toa_fast_ptr(c, f_va, 164u);
    if (!fp) { __real_fn_00196378(c); return; }
    uint32_t root_va;
    memcpy(&root_va, fp + 160u, 4u);
    uint8_t *rp = toa_fast_ptr(c, root_va, 4u);
    if (!rp) { __real_fn_00196378(c); return; }
    c->r[2].d[0] = (uint64_t)(rp[3] & 3u);
#else
    __real_fn_00196378(c);
#endif
}

extern void __real_fn_001961b0(R5900Ctx *c);
void __wrap_fn_001961b0(R5900Ctx *c)
{
#if TOA_WAVE29_WRAP_RW_FRAME_LTM
    uint32_t f_va = (uint32_t)c->r[4].d[0];
    uint8_t *fp = toa_fast_ptr(c, f_va, 164u);
    if (!fp) { __real_fn_001961b0(c); return; }
    uint32_t root_va;
    memcpy(&root_va, fp + 160u, 4u);
    uint8_t *rp = toa_fast_ptr(c, root_va, 4u);
    if (!rp) { __real_fn_001961b0(c); return; }
    if (rp[3] & 1u) {
        c->r[4].d[0] = (uint64_t)(int64_t)(int32_t)root_va;
        fn_0019a8a8(c);
    }
    c->r[2].d[0] = (uint64_t)(int64_t)(int32_t)(f_va + 80u);
#else
    __real_fn_001961b0(c);
#endif
}

extern void __real_fn_00165cf8(R5900Ctx *c);
void __wrap_fn_00165cf8(R5900Ctx *c)
{
#if TOA_WAVE29_WRAP_RW_FRAME_LTM
    uint32_t a_va = (uint32_t)c->r[4].d[0];
    uint8_t *ap = toa_fast_ptr(c, a_va, 80u);
    if (!ap) { __real_fn_00165cf8(c); return; }
    uint32_t aflags;
    memcpy(&aflags, ap + 76u, 4u);
    if (aflags & 2u) {
        __real_fn_00165cf8(c);
        return;
    }
    uint32_t f_va;
    memcpy(&f_va, ap + 4u, 4u);
    uint8_t *fp = toa_fast_ptr(c, f_va, 164u);
    if (!fp) { __real_fn_00165cf8(c); return; }
    uint32_t root_va;
    memcpy(&root_va, fp + 160u, 4u);
    uint8_t *rp = toa_fast_ptr(c, root_va, 4u);
    if (!rp) { __real_fn_00165cf8(c); return; }
    uint8_t rflags = rp[3];
    if ((rflags & 3u) == 0u && (ap[3] & 1u) == 0u) {
        c->r[2].d[0] = (uint64_t)(int64_t)(int32_t)(a_va + 44u);
        return;
    }
    if (rflags & 1u) {
        c->r[4].d[0] = (uint64_t)(int64_t)(int32_t)root_va;
        fn_0019a8a8(c);
    }
    float m[16];
    memcpy(m, fp + 80u, 64u);
    float sc[4];
    memcpy(sc, ap + 28u, 16u); /* local bounding sphere: cx, cy, cz, r */
    float ox = sc[0]*m[0] + sc[1]*m[4] + sc[2]*m[8]  + m[12];
    float oy = sc[0]*m[1] + sc[1]*m[5] + sc[2]*m[9]  + m[13];
    float oz = sc[0]*m[2] + sc[1]*m[6] + sc[2]*m[10] + m[14];
    uint32_t mflags;
    memcpy(&mflags, fp + 92u, 4u);
    float rad = sc[3];
    if ((mflags & 3u) != 3u) {
        float d0 = m[0]*m[0] + m[1]*m[1] + m[2]*m[2];
        float d1 = m[4]*m[4] + m[5]*m[5] + m[6]*m[6];
        float d2 = m[8]*m[8] + m[9]*m[9] + m[10]*m[10];
        float dm = (d1 > d2) ? d1 : d2;
        if (d0 > dm) dm = d0;
        rad *= sqrtf(dm);
    }
    float out[4] = { ox, oy, oz, rad };
    memcpy(ap + 44u, out, 16u);
    ap[3] &= 0xFEu;
    c->r[2].d[0] = (uint64_t)(int64_t)(int32_t)(a_va + 44u);
#else
    __real_fn_00165cf8(c);
#endif
}

/* ============================================================================
 * Wave 35: Core 0 RenderWare Hotpath Wraps (TOA_WAVE35_RW_WRAPS)
 *   1. fn_0018a918: Pure leaf 4x3 affine RwMatrixInvert (VFP hardware float)
 *   2. fn_001ba600: RenderWare VU1 DMA packet builder (bulk memcpy vs rt_lq/rt_sq)
 *   3. fn_0017fba8: RenderWare atomic frustum-cull & render-flag setup
 * ============================================================================ */
#ifndef TOA_WAVE35_RW_WRAPS
#define TOA_WAVE35_RW_WRAPS 1
#endif

extern void fn_001a5028(R5900Ctx *c);
extern void fn_0017d788(R5900Ctx *c);
extern void fn_0017f720(R5900Ctx *c);
extern void fn_0017f838(R5900Ctx *c);
extern void fn_001961b0(R5900Ctx *c);
extern void fn_0018baf0(R5900Ctx *c);
extern void fn_00165cf8(R5900Ctx *c);

extern void __real_fn_0018a918(R5900Ctx *c);
void __wrap_fn_0018a918(R5900Ctx *c)
{
#if TOA_WAVE35_RW_WRAPS
    uint32_t dst_va = (uint32_t)c->r[4].d[0];
    uint32_t src_va = (uint32_t)c->r[5].d[0];
    uint8_t *dp = toa_fast_ptr(c, dst_va, 64u);
    uint8_t *sp = toa_fast_ptr(c, src_va, 64u);
    if (!dp || !sp) { __real_fn_0018a918(c); return; }

    float s[16];
    memcpy(s, sp, 64u);

    float c00 = s[5] * s[10] - s[6] * s[9];
    float c01 = s[2] * s[9]  - s[1] * s[10];
    float c02 = s[1] * s[6]  - s[2] * s[5];
    float det = c00 * s[0] + c01 * s[4] + c02 * s[8];
    uint32_t det_u;
    memcpy(&det_u, &det, 4u);
    float inv_det = (det_u != 0u) ? (1.0f / det) : 1.0f;

    float d0  = c00 * inv_det;
    float d1  = c01 * inv_det;
    float d2  = c02 * inv_det;
    float d4  = (s[6] * s[8]  - s[4] * s[10]) * inv_det;
    float d5  = (s[0] * s[10] - s[2] * s[8])  * inv_det;
    float d6  = (s[2] * s[4]  - s[0] * s[6])  * inv_det;
    float d8  = (s[4] * s[9]  - s[5] * s[8])  * inv_det;
    float d9  = (s[1] * s[8]  - s[0] * s[9])  * inv_det;
    float d10 = (s[0] * s[5]  - s[1] * s[4])  * inv_det;
    float d12 = -(s[12] * d0 + s[13] * d4 + s[14] * d8);
    float d13 = -(s[12] * d1 + s[13] * d5 + s[14] * d9);
    float d14 = -(s[12] * d2 + s[13] * d6 + s[14] * d10);

    uint32_t zero = 0u;
    memcpy(dp + 0u,  &d0,   4u);
    memcpy(dp + 4u,  &d1,   4u);
    memcpy(dp + 8u,  &d2,   4u);
    memcpy(dp + 12u, &zero, 4u);
    memcpy(dp + 16u, &d4,   4u);
    memcpy(dp + 20u, &d5,   4u);
    memcpy(dp + 24u, &d6,   4u);
    memcpy(dp + 32u, &d8,   4u);
    memcpy(dp + 36u, &d9,   4u);
    memcpy(dp + 40u, &d10,  4u);
    memcpy(dp + 48u, &d12,  4u);
    memcpy(dp + 52u, &d13,  4u);
    memcpy(dp + 56u, &d14,  4u);
    c->r[2].d[0] = (uint64_t)(int64_t)(int32_t)dst_va;
#else
    __real_fn_0018a918(c);
#endif
}

extern void __real_fn_001ba600(R5900Ctx *c);
void __wrap_fn_001ba600(R5900Ctx *c)
{
#if TOA_WAVE35_RW_WRAPS
    uint32_t mat_va   = (uint32_t)c->r[4].d[0];
    uint32_t extra_va = (uint32_t)c->r[5].d[0];
    uint32_t extra_qw = (uint32_t)c->r[6].d[0];
    if (extra_qw > 4096u) { __real_fn_001ba600(c); return; }

    uint32_t r17 = mat_va ? 10u : 4u;
    uint32_t r21 = mat_va ? 1008u : 1014u;
    uint32_t qwc = r17 + extra_qw + 2u;

    c->r[4].d[0] = 0ull;
    c->r[5].d[0] = (uint64_t)(int64_t)(int32_t)(qwc + 3u);
    fn_001a5028(c);

    uint32_t r16 = qwc + 1u;
    uint32_t gp = (uint32_t)c->r[28].d[0];
    uint32_t p_va = rt_lw(c, gp - 23392u);
    uint32_t total_bytes = (r16 + 1u) << 4;
    uint8_t *dst = toa_fast_ptr(c, p_va, total_bytes);
    uint8_t *c_hdr = toa_fast_ptr(c, 0x00508170u, 96u);
    uint8_t *mp = mat_va ? toa_fast_ptr(c, mat_va, 64u) : NULL;
    uint8_t *ep = extra_qw ? toa_fast_ptr(c, extra_va, extra_qw << 4) : NULL;
    if (!dst || !c_hdr || (mat_va && !mp) || (extra_qw && !ep)) {
        uint32_t cur = p_va;
        uint32_t tag0[4] = { 0x10000000u | r16, 0u, 0u, 0u };
        for (int i = 0; i < 4; i++) rt_sw(c, cur + (uint32_t)i * 4u, tag0[i]);
        cur += 16u;
        for (int i = 0; i < 4; i++) rt_sw(c, cur + (uint32_t)i * 4u, rt_lw(c, 0x005081c0u + (uint32_t)i * 4u));
        cur += 16u;
        uint32_t tag2[4] = { 0u, 0u, 0x01000404u, 0x6c000000u | r21 | (r17 << 16) };
        for (int i = 0; i < 4; i++) rt_sw(c, cur + (uint32_t)i * 4u, tag2[i]);
        cur += 16u;
        if (mat_va) {
            for (uint32_t r = 0; r < 4u; r++) {
                uint32_t m0 = rt_lw(c, mat_va + r * 16u + 0u);
                uint32_t m1 = rt_lw(c, mat_va + r * 16u + 4u);
                uint32_t m2 = rt_lw(c, mat_va + r * 16u + 8u);
                rt_sw(c, cur + 0u, m0); rt_sw(c, cur + 4u, m1);
                rt_sw(c, cur + 8u, m2); rt_sw(c, cur + 12u, m2);
                cur += 16u;
            }
            for (uint32_t i = 0; i < 8u; i++) rt_sw(c, cur + i * 4u, 0u);
            cur += 32u;
        }
        for (uint32_t i = 0; i < 20u; i++) rt_sw(c, cur + i * 4u, rt_lw(c, 0x00508170u + i * 4u));
        cur += 80u;
        for (uint32_t q = 0; q < extra_qw; q++) {
            for (uint32_t i = 0; i < 4u; i++) rt_sw(c, cur + i * 4u, rt_lw(c, extra_va + q * 16u + i * 4u));
            cur += 16u;
        }
        rt_sw(c, gp - 23392u, cur);
        c->r[2].d[0] = 1ull;
        return;
    }

    uint32_t tag0[4] = { 0x10000000u | r16, 0u, 0u, 0u };
    memcpy(dst, tag0, 16u); dst += 16u;
    memcpy(dst, c_hdr + 80u, 16u); dst += 16u; /* 0x005081c0 */
    uint32_t tag2[4] = { 0u, 0u, 0x01000404u, 0x6c000000u | r21 | (r17 << 16) };
    memcpy(dst, tag2, 16u); dst += 16u;

    if (mp) {
        for (uint32_t r = 0; r < 4u; r++) {
            memcpy(dst, mp + r * 16u, 12u);
            memcpy(dst + 12u, mp + r * 16u + 8u, 4u);
            dst += 16u;
        }
        memset(dst, 0, 32u);
        dst += 32u;
    }
    memcpy(dst, c_hdr, 80u); dst += 80u; /* 0x00508170..0x005081bf */
    if (extra_qw) {
        memcpy(dst, ep, extra_qw << 4);
    }
    rt_sw(c, gp - 23392u, p_va + total_bytes);
    c->r[2].d[0] = 1ull;
#else
    __real_fn_001ba600(c);
#endif
}

extern void __real_fn_0017fba8(R5900Ctx *c);
void __wrap_fn_0017fba8(R5900Ctx *c)
{
#if TOA_WAVE35_RW_WRAPS
    uint32_t r18 = (uint32_t)c->r[4].d[0];
    uint32_t r20 = (uint32_t)c->r[5].d[0];
    uint32_t gp  = (uint32_t)c->r[28].d[0];

    uint32_t r19 = rt_lw(c, r18 + 8u);
    uint32_t geom = rt_lw(c, r19 + 24u);
    uint32_t mesh = rt_lw(c, geom + 84u);
    uint32_t n_morph = rt_lw(c, geom + 24u);
    rt_sw(c, r18 + 12u, mesh);

    uint32_t slot_va;
    if (n_morph == 1u) {
        uint32_t off = rt_lw(c, gp - 23520u);
        slot_va = geom + off;
    } else {
        uint32_t off = rt_lw(c, gp - 23516u);
        slot_va = r19 + off;
    }
    uint32_t m_va = rt_lw(c, geom + 84u);
    int32_t n_meshes = (int32_t)(int16_t)rt_lh(c, m_va + 4u);
    uint32_t cur_res = rt_lw(c, slot_va);
    uint32_t res_ptr_va = slot_va;
    if (!cur_res || (int32_t)rt_lw(c, cur_res) != n_meshes) {
        c->r[4].d[0] = (uint64_t)(int64_t)(int32_t)slot_va;
        c->r[5].d[0] = (uint64_t)(int64_t)n_meshes;
        fn_0017d788(c);
        res_ptr_va = (uint32_t)c->r[2].d[0];
    }
    rt_sw(c, r18 + 16u, rt_lw(c, res_ptr_va));

    geom = rt_lw(c, r19 + 24u);
    n_morph = rt_lw(c, geom + 24u);
    rt_sw(c, r18 + 32u, n_morph);
    if ((int32_t)n_morph >= 2) {
        uint32_t f0u = rt_lw(c, r19 + 88u);
        uint32_t f1u = rt_lw(c, r19 + 92u);
        float f0, f1, prod;
        memcpy(&f0, &f0u, 4u); memcpy(&f1, &f1u, 4u);
        prod = f0 * f1;
        uint32_t pu; memcpy(&pu, &prod, 4u);
        rt_sw(c, r18 + 28u, pu);
    }

    c->r[4].d[0] = (uint64_t)(int64_t)(int32_t)r19;
    c->r[5].d[0] = (uint64_t)(int64_t)(int32_t)r18;
    fn_0017f720(c);

    geom = rt_lw(c, r19 + 24u);
    rt_sh(c, geom + 12u, 0u);
    rt_sw(c, r19 + 76u, rt_lw(c, r19 + 76u) & ~1u);

    uint32_t r16 = rt_lw(c, 0x005e8c28u) + 32u;
    c->r[4].d[0] = (uint64_t)(int64_t)(int32_t)rt_lw(c, r19 + 4u);
    fn_001961b0(c);
    uint32_t ltm = (uint32_t)c->r[2].d[0];

    c->r[4].d[0] = (uint64_t)(int64_t)(int32_t)rt_lw(c, r20);
    c->r[5].d[0] = (uint64_t)(int64_t)(int32_t)ltm;
    c->r[6].d[0] = (uint64_t)(int64_t)(int32_t)r16;
    fn_0018baf0(c);

    c->r[4].d[0] = (uint64_t)(int64_t)(int32_t)r19;
    fn_00165cf8(c);
    uint32_t sph_va = (uint32_t)c->r[2].d[0];

    uint32_t cam_va = rt_lw(c, 0x005e8c28u) + rt_lw(c, gp - 23236u);
    uint32_t cull = 2u;
    uint8_t *sp_p = toa_fast_ptr(c, sph_va, 16u);
    uint8_t *pl_p = toa_fast_ptr(c, cam_va + 96u, 120u);
    if (sp_p && pl_p) {
        float sc[4];
        memcpy(sc, sp_p, 16u);
        float neg_r = -sc[3];
        for (int i = 0; i < 6; i++) {
            float pl[4];
            memcpy(pl, pl_p + i * 20, 16u);
            float d = sc[0] * pl[0] + sc[1] * pl[1] + sc[2] * pl[2] - pl[3];
            if (neg_r < d) { cull = 1u; break; }
        }
    } else {
        uint32_t su[4] = { rt_lw(c, sph_va), rt_lw(c, sph_va + 4u), rt_lw(c, sph_va + 8u), rt_lw(c, sph_va + 12u) };
        float sc[4]; memcpy(sc, su, 16u);
        float neg_r = -sc[3];
        for (int i = 0; i < 6; i++) {
            uint32_t pva = cam_va + 96u + (uint32_t)i * 20u;
            uint32_t pu[4] = { rt_lw(c, pva), rt_lw(c, pva + 4u), rt_lw(c, pva + 8u), rt_lw(c, pva + 12u) };
            float pl[4]; memcpy(pl, pu, 16u);
            float d = sc[0] * pl[0] + sc[1] * pl[1] + sc[2] * pl[2] - pl[3];
            if (neg_r < d) { cull = 1u; break; }
        }
    }

    uint32_t m0 = rt_lw(c, rt_lw(c, r18 + 12u));
    uint8_t gflag = (uint8_t)rt_lb(c, gp - 28408u);
    uint8_t f40, f41;
    if ((m0 & 1u) != 0u) {
        f41 = 4u; f40 = gflag;
    } else if ((m0 & 0xFFu) == 0u || (m0 & 2u) != 0u) {
        f41 = 3u; f40 = gflag | 0x4u;
    } else if ((m0 & 0x10u) != 0u) {
        f41 = 4u; f40 = gflag;
    } else if ((m0 & 0x8u) != 0u) {
        f41 = 2u; f40 = gflag | 0x10u;
    } else {
        f41 = 1u; f40 = gflag | 0x14u;
    }
    if (cull != 2u) f40 |= 0x2u;
    rt_sb(c, r18 + 41u, f41);
    rt_sb(c, r18 + 40u, f40);

    geom = rt_lw(c, r19 + 24u);
    rt_sb(c, r18 + 42u, (rt_lw(c, geom + 8u) >> 6) & 1u);
    c->r[4].d[0] = (uint64_t)(int64_t)(int32_t)r18;
    fn_0017f838(c);
    c->r[2].d[0] = 1ull;
#else
    __real_fn_0017fba8(c);
#endif
}

/* ============================================================================
 * Wave 36: Core 0 CRI Critical-Section / Thread Wraps + RenderWare Hot Loops
 *   - TOA_WAVE36_CRI_LOCK_WRAP: fn_001e0178, fn_001e0200, fn_001e0970, fn_001e09d8
 *     (eliminates ~350-440 syscalls/frame: GetThreadId, ChangeThreadPriority,
 *      ReferThreadStatus + 48-byte stack write, SuspendThread, ResumeThread)
 *   - TOA_WAVE36_RW_WRAPS: fn_00178750 (BSP AABB traversal), fn_0017ea48 (atomic
 *     mesh-render loop, 2.7-4.3% Core 0 in battle)
 * ============================================================================ */
#ifndef TOA_WAVE36_CRI_LOCK_WRAP
#define TOA_WAVE36_CRI_LOCK_WRAP 1
#endif
#ifndef TOA_WAVE36_RW_WRAPS
#define TOA_WAVE36_RW_WRAPS 1
#endif

extern int32_t hle_w36_resume_if_suspended(uint32_t tid);
extern int32_t hle_w36_suspend_if_not_suspended(uint32_t tid);
extern void hle_w36_cri_enter(void);
extern void hle_w36_cri_leave(void);

extern void __real_fn_001e0970(R5900Ctx *c);
void __wrap_fn_001e0970(R5900Ctx *c)
{
#if TOA_WAVE36_CRI_LOCK_WRAP
    uint32_t tid = (uint32_t)c->r[4].d[0];
    int32_t ret = hle_w36_resume_if_suspended(tid);
    c->r[2].d[0] = (uint64_t)(int64_t)ret;
#else
    __real_fn_001e0970(c);
#endif
}

extern void __real_fn_001e09d8(R5900Ctx *c);
void __wrap_fn_001e09d8(R5900Ctx *c)
{
#if TOA_WAVE36_CRI_LOCK_WRAP
    uint32_t tid = (uint32_t)c->r[4].d[0];
    int32_t ret = hle_w36_suspend_if_not_suspended(tid);
    c->r[2].d[0] = (uint64_t)(int64_t)ret;
#else
    __real_fn_001e09d8(c);
#endif
}

extern void __real_fn_001e0178(R5900Ctx *c);
void __wrap_fn_001e0178(R5900Ctx *c)
{
#if TOA_WAVE36_CRI_LOCK_WRAP
    hle_w36_cri_enter();
#else
    __real_fn_001e0178(c);
#endif
}

extern void __real_fn_001e0200(R5900Ctx *c);
void __wrap_fn_001e0200(R5900Ctx *c)
{
#if TOA_WAVE36_CRI_LOCK_WRAP
    hle_w36_cri_leave();
#else
    __real_fn_001e0200(c);
#endif
}

extern void fn_00165cf8(R5900Ctx *c);
extern void fn_001ba600(R5900Ctx *c);
extern void fn_0017edf8(R5900Ctx *c);

extern void __real_fn_00178750(R5900Ctx *c);
void __wrap_fn_00178750(R5900Ctx *c)
{
#if TOA_WAVE36_RW_WRAPS
    uint32_t world_va  = (uint32_t)c->r[4].d[0];
    uint32_t atomic_va = (uint32_t)c->r[5].d[0];
    uint32_t gp        = (uint32_t)c->r[28].d[0];

    c->r[4].d[0] = (uint64_t)(int64_t)(int32_t)atomic_va;
    fn_00165cf8(c);
    uint32_t sph_va = (uint32_t)c->r[2].d[0];

    float sc[4];
    uint8_t *sp_p = toa_fast_ptr(c, sph_va, 16u);
    if (sp_p) {
        memcpy(sc, sp_p, 16u);
    } else {
        uint32_t u[4] = { rt_lw(c, sph_va), rt_lw(c, sph_va + 4u), rt_lw(c, sph_va + 8u), rt_lw(c, sph_va + 12u) };
        memcpy(sc, u, 16u);
    }
    float bmin[3] = { sc[0] - sc[3], sc[1] - sc[3], sc[2] - sc[3] };
    float bmax[3] = { sc[0] + sc[3], sc[1] + sc[3], sc[2] + sc[3] };

    uint32_t cur = rt_lw(c, world_va + 28u);
    uint32_t list_head = atomic_va + 100u;
    uint32_t stk[64];
    int sp_idx = 0;
    stk[0] = 0u;
    int depth = 0;

    while (depth >= 0) {
        int32_t ntype = (int32_t)rt_lw(c, cur);
        if (ntype < 0) {
            depth--;
            uint32_t fn_ptr = rt_lw(c, 0x005e8c28u + 280u);
            uint32_t fl_off = rt_lw(c, gp - 23536u);
            c->r[4].d[0] = (uint64_t)(int64_t)(int32_t)rt_lw(c, 0x005e8c28u + fl_off);
            c->r[5].d[0] = 0x00030507ull;
            rc_dispatch(c, fn_ptr);
            uint32_t tie = (uint32_t)c->r[2].d[0];

            uint32_t sec_head = cur + 56u;
            uint32_t old_s = rt_lw(c, sec_head);
            rt_sw(c, tie + 4u,  sec_head);
            rt_sw(c, tie + 0u,  old_s);
            rt_sw(c, tie + 20u, cur);
            rt_sw(c, tie + 8u,  atomic_va);
            rt_sw(c, old_s + 4u, tie);
            rt_sw(c, sec_head,  tie);

            uint32_t tie12 = tie + 12u;
            uint32_t old_a = rt_lw(c, list_head);
            rt_sw(c, tie + 16u, list_head);
            rt_sw(c, tie + 12u, old_a);
            rt_sw(c, old_a + 4u, tie12);
            rt_sw(c, list_head, tie12);

            cur = stk[sp_idx];
            if (sp_idx > 0) sp_idx--;
        } else {
            uint32_t axis = ((uint32_t)ntype >> 2) & 3u;
            if (axis > 2u) axis = 0u;
            uint32_t lv_u = rt_lw(c, cur + 16u);
            uint32_t rv_u = rt_lw(c, cur + 20u);
            float lv, rv;
            memcpy(&lv, &lv_u, 4u);
            memcpy(&rv, &rv_u, 4u);
            if (bmin[axis] < lv) {
                uint32_t left_c = rt_lw(c, cur + 8u);
                if (rv < bmax[axis] && sp_idx < 63) {
                    stk[++sp_idx] = rt_lw(c, cur + 12u);
                    depth++;
                }
                cur = left_c;
            } else if (rv < bmax[axis]) {
                cur = rt_lw(c, cur + 12u);
            } else {
                cur = stk[sp_idx];
                if (sp_idx > 0) sp_idx--;
                depth--;
            }
        }
    }
#else
    __real_fn_00178750(c);
#endif
}

extern void __real_fn_0017ea48(R5900Ctx *c);
void __wrap_fn_0017ea48(R5900Ctx *c)
{
#if TOA_WAVE36_RW_WRAPS
    uint32_t a0 = (uint32_t)c->r[4].d[0];
    uint32_t a1 = (uint32_t)c->r[5].d[0];
    uint32_t gp = (uint32_t)c->r[28].d[0];
    uint32_t sp = (uint32_t)c->r[29].d[0] - 336u;
    c->r[29].d[0] = (uint64_t)(int64_t)(int32_t)sp;

    uint32_t r19 = rt_lw(c, a0 + 20u);
    uint32_t r8  = rt_lw(c, a1);
    rt_sw(c, gp - 23524u, 0u);
    rt_sw(c, gp - 23528u, 0x005e8010u);

    uint32_t def_mat_pipe = rt_lw(c, 0x005e8c28u + rt_lw(c, gp - 23136u) + 68u);
    rt_sb(c, sp + 40u, 0u);
    rt_sb(c, sp + 41u, 255u);
    rt_sb(c, sp + 42u, 0u);
    rt_sw(c, sp + 160u, sp + 80u);
    rt_sw(c, sp + 164u, def_mat_pipe);
    rt_sw(c, sp + 0u,  r19);
    rt_sw(c, sp + 4u,  0u);
    rt_sw(c, sp + 8u,  r8);
    rt_sw(c, sp + 12u, 0u);
    rt_sw(c, sp + 16u, 0u);
    rt_sw(c, sp + 20u, 1u);
    rt_sw(c, sp + 24u, 0u);
    rt_sw(c, sp + 28u, 0u);
    rt_sw(c, sp + 32u, 1u);
    rt_sw(c, sp + 36u, 0u);

    uint32_t cb0 = rt_lw(c, r19 + 16u);
    c->r[4].d[0] = (uint64_t)(int64_t)(int32_t)sp;
    c->r[5].d[0] = (uint64_t)(int64_t)(int32_t)(sp + 160u);
    rc_dispatch(c, cb0);
    if ((uint32_t)c->r[2].d[0] == 0u) {
        c->r[29].d[0] = (uint64_t)(int64_t)(int32_t)(sp + 336u);
        c->r[2].d[0] = 1ull;
        return;
    }

    if ((int32_t)rt_lw(c, sp + 32u) >= 2) {
        rt_sw(c, sp + 36u, 2u);
    }

    int32_t g_cnt = (int32_t)rt_lw(c, gp - 23524u);
    if (g_cnt == 0) {
        rt_sw(c, gp - 23524u, 2u);
        rt_sw(c, gp - 23528u, rt_lw(c, r19 + 36u));
    } else if (g_cnt == -1) {
        rt_sw(c, gp - 23524u, 0u);
    } else {
        if (g_cnt == -5) {
            rt_sw(c, gp - 23524u, 4u);
        } else {
            uint32_t src_q = rt_lw(c, r19 + 36u) + 16u;
            uint32_t dst_q = rt_lw(c, gp - 23528u);
            rt_sw(c, gp - 23524u, (uint32_t)(g_cnt + 1));
            uint8_t *sp_q = toa_fast_ptr(c, src_q, 16u);
            uint8_t *dp_q = toa_fast_ptr(c, dst_q, 16u);
            if (sp_q && dp_q) {
                memcpy(dp_q, sp_q, 16u);
            } else {
                for (uint32_t k = 0; k < 16u; k += 4u) rt_sw(c, dst_q + k, rt_lw(c, src_q + k));
            }
        }
        uint32_t v28 = rt_lw(c, r19 + 28u);
        uint32_t cnt2 = rt_lw(c, gp - 23524u);
        uint32_t w3 = (cnt2 << 16) | v28 | 0x6c000000u;
        rt_sw(c, gp - 23524u, cnt2 + 1u);
        rt_sw(c, gp - 23528u, 0x005e8000u);
        rt_sw(c, 0x005e8000u, 0u);
        rt_sw(c, 0x005e8004u, 0u);
        rt_sw(c, 0x005e8008u, 0x01000404u);
        rt_sw(c, 0x005e800cu, w3);
    }

    c->r[4].d[0] = (uint64_t)(int64_t)(int32_t)rt_lw(c, sp + 160u);
    c->r[5].d[0] = (uint64_t)(int64_t)(int32_t)rt_lw(c, gp - 23528u);
    c->r[6].d[0] = (uint64_t)(int64_t)(int32_t)rt_lw(c, gp - 23524u);
    fn_001ba600(c);

    uint32_t r21 = rt_lw(c, sp + 12u);
    uint32_t r4_16 = rt_lw(c, sp + 16u);
    int32_t n_meshes_init = (int32_t)(int16_t)rt_lh(c, r21 + 4u);
    uint32_t r17 = r21 + rt_lw(c, r21 + 12u) + 16u;

    if (n_meshes_init != 0) {
        uint32_t r18 = r4_16 + 4u;
        uint32_t r16 = r17 + 8u;
        uint32_t r30 = 0u;
        uint32_t r23 = 0u;
        uint32_t r20 = 0u;
        for (;;) {
            uint32_t def_rgba = rt_lw(c, 0x005d63b8u);
            rt_sw(c, sp + 144u, def_rgba);

            uint32_t mpipe = rt_lw(c, r19 + 24u);
            uint32_t mat = rt_lw(c, r16);
            if (!mpipe) {
                mpipe = rt_lw(c, mat + 8u);
                if (!mpipe) mpipe = rt_lw(c, sp + 164u);
            }
            if (mpipe != r30) {
                r30 = mpipe;
                r23 = rt_lw(c, rt_lw(c, mpipe + 8u) + 20u);
                rt_sw(c, sp + 4u, r23);
            }

            uint8_t b40 = (uint8_t)rt_lb(c, sp + 40u);
            uint32_t v20 = rt_lw(c, sp + 20u);
            rt_sw(c, sp + 44u, r17);
            rt_sb(c, sp + 43u, b40 & 0x1fu);
            rt_sw(c, sp + 52u, v20);
            rt_sw(c, sp + 48u, r18);
            rt_sw(c, sp + 56u, 0u);
            rt_sw(c, sp + 60u, mat + 12u);
            rt_sw(c, sp + 64u, rt_lw(c, mat));
            rt_sw(c, sp + 68u, (uint8_t)rt_lb(c, sp + 42u) ? rt_lw(c, mat + 4u) : def_rgba);

            if (rt_lw(c, sp + 20u) != 1u) {
                uint32_t flags = rt_lw(c, sp + 52u) | 1u;
                uint32_t slot_p = rt_lw(c, sp + 48u);
                rt_sw(c, sp + 52u, flags);
                if (rt_lw(c, slot_p) == 0u) {
                    flags |= 0x0007fff8u;
                    rt_sw(c, sp + 52u, flags);
                } else {
                    uint32_t cb_inst = rt_lw(c, rt_lw(c, sp + 4u));
                    if (cb_inst) {
                        c->r[4].d[0] = (uint64_t)(int64_t)(int32_t)sp;
                        rc_dispatch(c, cb_inst);
                    }
                    flags = rt_lw(c, sp + 52u);
                }
                if ((flags & 0xeu) != 0u) {
                    c->r[4].d[0] = (uint64_t)(int64_t)(int32_t)sp;
                    fn_0017edf8(c);
                    if ((uint32_t)c->r[2].d[0] == 0u) {
                        c->r[29].d[0] = (uint64_t)(int64_t)(int32_t)(sp + 336u);
                        c->r[2].d[0] = 0ull;
                        return;
                    }
                }
                uint32_t res_entry = rt_lw(c, rt_lw(c, sp + 48u));
                uint32_t next_link = rt_lw(c, res_entry);
                if (next_link != 0u) {
                    uint32_t prev_link = rt_lw(c, res_entry + 4u);
                    rt_sw(c, prev_link, next_link);
                    rt_sw(c, next_link + 4u, prev_link);
                    uint32_t arena_head = rt_lw(c, 0x005e8c28u + rt_lw(c, gp - 23472u) + 36u);
                    uint32_t old_first = rt_lw(c, arena_head);
                    rt_sw(c, res_entry + 4u, arena_head);
                    rt_sw(c, res_entry, old_first);
                    rt_sw(c, old_first + 4u, res_entry);
                    rt_sw(c, arena_head, res_entry);
                }
            }

            r16 += 12u;
            r17 += 12u;
            uint32_t cb_bridge = rt_lw(c, rt_lw(c, sp + 4u) + 12u);
            c->r[4].d[0] = (uint64_t)(int64_t)(int32_t)sp;
            rc_dispatch(c, cb_bridge);

            uint32_t cb_post = rt_lw(c, r23 + 16u);
            if (cb_post) {
                c->r[4].d[0] = (uint64_t)(int64_t)(int32_t)sp;
                rc_dispatch(c, cb_post);
            }

            r20++;
            r18 += 4u;
            if (r20 >= (uint32_t)(uint16_t)rt_lh(c, r21 + 4u)) break;
        }
    }

    uint32_t cb_end = rt_lw(c, r19 + 20u);
    if (cb_end) {
        c->r[4].d[0] = (uint64_t)(int64_t)(int32_t)sp;
        rc_dispatch(c, cb_end);
    }

    c->r[29].d[0] = (uint64_t)(int64_t)(int32_t)(sp + 336u);
    c->r[2].d[0] = 1ull;
#else
    __real_fn_0017ea48(c);
#endif
}

/* ============================================================================
 * Wave 37: Core 0 Battle Hotspots (fn_0020b080, fn_0020b2a0, fn_0033d1b0,
 *          fn_00209760) — 20-45% of remaining Core 0 battle samples.
 * Dial-back switch: set TOA_WAVE37_CORE0_WRAPS to 0 to revert all 4 wraps.
 * ============================================================================ */
#ifndef TOA_WAVE37_CORE0_WRAPS
#define TOA_WAVE37_CORE0_WRAPS 1
#endif

static inline float w37_lf(R5900Ctx *c, uint32_t va)
{
    uint32_t u = rt_lw(c, va);
    float f;
    memcpy(&f, &u, sizeof(f));
    return f;
}

static inline void w37_sf(R5900Ctx *c, uint32_t va, float f)
{
    uint32_t u;
    memcpy(&u, &f, sizeof(u));
    rt_sw(c, va, u);
}

extern void __real_fn_0020b080(R5900Ctx *c);
extern void __real_fn_0020b2a0(R5900Ctx *c);
extern void __real_fn_0033d1b0(R5900Ctx *c);
extern void __real_fn_00209760(R5900Ctx *c);

extern void fn_0016b530(R5900Ctx *c);
extern void fn_00195a80(R5900Ctx *c);
extern void fn_00179850(R5900Ctx *c);
extern void fn_0019cee0(R5900Ctx *c);
extern void fn_00187390(R5900Ctx *c);
extern void fn_002093a0(R5900Ctx *c);
extern void fn_002138b0(R5900Ctx *c);
extern void fn_00167728(R5900Ctx *c);
extern void fn_002092c0(R5900Ctx *c);
extern void fn_001798f0(R5900Ctx *c);

extern void fn_001961f0(R5900Ctx *c);
extern void fn_00195b00(R5900Ctx *c);
extern void fn_00195a00(R5900Ctx *c);
extern void fn_001961b0(R5900Ctx *c);
extern void fn_00187f68(R5900Ctx *c);
extern void fn_0018b7f8(R5900Ctx *c);
extern void fn_0018baf0(R5900Ctx *c);
extern void fn_0020a6a0(R5900Ctx *c);
extern void fn_00207740(R5900Ctx *c);
extern void fn_0011da70(R5900Ctx *c);
extern void fn_002066a0(R5900Ctx *c);
extern void fn_00209760(R5900Ctx *c);
extern void fn_00213910(R5900Ctx *c);
extern void fn_00208730(R5900Ctx *c);

extern void fn_0033f2f0(R5900Ctx *c);
extern void fn_0033f300(R5900Ctx *c);
extern void fn_0033f2b0(R5900Ctx *c);
extern void fn_0033f180(R5900Ctx *c);
extern void fn_00368080(R5900Ctx *c);

extern void fn_0011f1a0(R5900Ctx *c);
extern void fn_0011f120(R5900Ctx *c);
extern void fn_00163198(R5900Ctx *c);
extern void fn_00162ec0(R5900Ctx *c);
extern void fn_0011f170(R5900Ctx *c);
extern void fn_00105b88(R5900Ctx *c);
extern void fn_00162ef8(R5900Ctx *c);
extern void fn_001626e0(R5900Ctx *c);

/* 1) fn_0020b080: Model/character render wrapper */
void __wrap_fn_0020b080(R5900Ctx *c)
{
#if TOA_WAVE37_CORE0_WRAPS
    uint32_t s0 = (uint32_t)c->r[4].d[0];
    if (rt_lw(c, s0 + 84u) == 0u) return;

    uint32_t gp = (uint32_t)c->r[28].d[0];
    uint32_t g = rt_lw(c, gp - 21700u);
    c->r[4].d[0] = SX32(rt_lw(c, g + 216u));
    c->r[5].d[0] = SX32(g + 220u);
    fn_0016b530(c);

    if (rt_lw(c, s0 + 268u) != 0u) {
        uint32_t g2 = rt_lw(c, gp - 21700u);
        uint32_t v = rt_lw(c, g2 + 236u);
        uint32_t f_ptr = rt_lw(c, v + 4u);
        if (f_ptr != 0u) {
            c->r[4].d[0] = SX32(f_ptr);
            c->r[5].d[0] = SX32(0x005b7060u);
            c->r[6].d[0] = 0ull;
            c->fpr[12].f = 30.0f;
            fn_00195a80(c);
        }
        g2 = rt_lw(c, gp - 21700u);
        c->r[4].d[0] = SX32(rt_lw(c, g2 + 212u));
        c->r[5].d[0] = SX32(rt_lw(c, g2 + 236u));
        fn_00179850(c);
    }

    uint32_t v1 = rt_lw(c, s0 + 84u);
    c->r[4].d[0] = rt_lw(c, v1 + 16u) ? SX32(rt_lw(c, v1 + 20u)) : 0ull;
    fn_0019cee0(c);

    v1 = rt_lw(c, s0 + 84u);
    c->r[4].d[0] = SX32(0x00506ef0u);
    c->r[5].d[0] = rt_lw(c, v1 + 32u) ? SX32(rt_lw(c, v1 + 36u)) : 0ull;
    fn_00187390(c);

    uint32_t g3 = rt_lw(c, gp - 21700u);
    float f2 = w37_lf(c, g3 + 108u) * w37_lf(c, s0 + 232u);
    float cur_t = w37_lf(c, s0 + 236u);
    if ((uint8_t)rt_lb(c, s0 + 228u) != 0u && !(cur_t + f2 <= 60.0f)) {
        rt_sw(c, s0 + 232u, 0u);
    } else {
        w37_sf(c, s0 + 236u, cur_t + f2);
    }

    if (rt_lw(c, s0 + 88u) != 0u) {
        if (((uint8_t)rt_lb(c, s0 + 140u) & 0x10u) != 0u) {
            uint32_t g4 = rt_lw(c, gp - 21700u);
            uint8_t b = (uint8_t)rt_lb(c, g4 + 251u);
            rt_sb(c, g4 + 251u, (b & 0xFEu) | 1u);
            float v68 = w37_lf(c, s0 + 68u);
            if (v68 < 0.0f || !(v68 <= 0.99f)) {
                rt_sw(c, s0 + 68u, 0x3f7d70a4u);
            }
        }
        uint32_t s1 = s0 + 88u;
        c->r[4].d[0] = SX32(s1);
        c->r[5].d[0] = SX32(s0);
        fn_002093a0(c);

        uint32_t p116 = rt_lw(c, s0 + 116u);
        if (p116 != 0u) {
            c->r[4].d[0] = SX32(p116);
            fn_002138b0(c);
        } else {
            c->r[4].d[0] = SX32(rt_lw(c, s0 + 88u));
            fn_00167728(c);
        }

        c->r[4].d[0] = SX32(s1);
        c->r[5].d[0] = SX32(s0);
        fn_002092c0(c);
    }

    if (rt_lw(c, s0 + 268u) != 0u) {
        uint32_t g5 = rt_lw(c, gp - 21700u);
        c->r[4].d[0] = SX32(rt_lw(c, g5 + 212u));
        c->r[5].d[0] = SX32(rt_lw(c, g5 + 236u));
        fn_001798f0(c);
    }
#else
    __real_fn_0020b080(c);
#endif
}

/* 2) fn_0020b2a0: Model transform & skeleton animation update */
void __wrap_fn_0020b2a0(R5900Ctx *c)
{
#if TOA_WAVE37_CORE0_WRAPS
    uint32_t s1 = (uint32_t)c->r[4].d[0];
    if (rt_lw(c, s1 + 84u) == 0u) return;

    uint32_t v1 = rt_lw(c, s1 + 72u);
    uint32_t s0 = rt_lw(c, s1 + 76u);

    if (v1 != 0u) {
        for (uint32_t off = 0u; off < 64u; off += 4u) {
            rt_sw(c, s0 + 16u + off, rt_lw(c, v1 + off));
        }
        c->r[4].d[0] = SX32(s0);
        fn_001961f0(c);
    } else {
        c->r[4].d[0] = SX32(s0);
        c->r[5].d[0] = SX32(s1 + 24u);
        c->r[6].d[0] = 0ull;
        fn_00195b00(c);

        c->r[4].d[0] = SX32(s0);
        c->r[5].d[0] = SX32(0x005b7050u);
        c->r[6].d[0] = 2ull;
        c->fpr[12].f = w37_lf(c, s1 + 12u);
        fn_00195a80(c);

        c->r[4].d[0] = SX32(s0);
        c->r[5].d[0] = SX32(0x005b7070u);
        c->r[6].d[0] = 2ull;
        c->fpr[12].f = w37_lf(c, s1 + 20u);
        fn_00195a80(c);

        c->r[4].d[0] = SX32(s0);
        c->r[5].d[0] = SX32(0x005b7060u);
        c->r[6].d[0] = 2ull;
        c->fpr[12].f = w37_lf(c, s1 + 16u);
        fn_00195a80(c);

        c->r[4].d[0] = SX32(s0);
        c->r[5].d[0] = SX32(s1);
        c->r[6].d[0] = 2ull;
        fn_00195a00(c);

        uint32_t p80 = rt_lw(c, s1 + 80u);
        if (p80 != 0u) {
            uint32_t sp = (uint32_t)c->r[29].d[0] - 192u;
            c->r[29].d[0] = SX32(sp);

            c->r[4].d[0] = SX32(p80);
            fn_001961b0(c);
            c->r[5].d[0] = c->r[2].d[0];
            c->r[4].d[0] = SX32(sp + 112u);
            fn_00187f68(c);

            float qx = w37_lf(c, sp + 112u);
            float qy = w37_lf(c, sp + 116u);
            float qz = w37_lf(c, sp + 120u);
            float qw = w37_lf(c, sp + 124u);
            float s = 2.0f / (qy * qy + qx * qx + qz * qz + qw * qw);
            float xs = qx * s, ys = qy * s, zs = qz * s;
            float wx = xs * qw, wy = ys * qw, wz = zs * qw;
            float xx = qx * xs, xz = qz * xs, zz = qz * zs;
            float yz = qy * zs, yy = qy * ys, xy = qx * ys;

            rt_sw(c, sp + 140u, 3u);
            rt_sw(c, sp + 176u, 0u);
            rt_sw(c, sp + 180u, 0u);
            rt_sw(c, sp + 184u, 0u);
            w37_sf(c, sp + 128u, 1.0f - (yy + zz));
            w37_sf(c, sp + 132u, xy + wz);
            w37_sf(c, sp + 136u, xz - wy);
            w37_sf(c, sp + 144u, xy - wz);
            w37_sf(c, sp + 148u, 1.0f - (zz + xx));
            w37_sf(c, sp + 152u, yz + wx);
            w37_sf(c, sp + 160u, xz + wy);
            w37_sf(c, sp + 164u, yz - wx);
            w37_sf(c, sp + 168u, 1.0f - (xx + yy));

            c->r[4].d[0] = SX32(rt_lw(c, s1 + 80u));
            fn_001961b0(c);
            c->r[4].d[0] = SX32(sp + 128u);
            c->r[5].d[0] = SX32((uint32_t)c->r[2].d[0] + 48u);
            c->r[6].d[0] = 2ull;
            fn_0018b7f8(c);

            c->r[4].d[0] = SX32(sp + 48u);
            c->r[5].d[0] = SX32(s0 + 16u);
            c->r[6].d[0] = SX32(sp + 128u);
            fn_0018baf0(c);

            for (uint32_t off = 0u; off < 64u; off += 4u) {
                rt_sw(c, s0 + 16u + off, rt_lw(c, sp + 48u + off));
            }
            c->r[4].d[0] = SX32(s0);
            fn_001961f0(c);

            c->r[29].d[0] = SX32(sp + 192u);
        }
    }

    if (rt_lw(c, s1 + 88u) != 0u) {
        uint32_t sk = s1 + 88u;
        uint32_t p92 = rt_lw(c, s1 + 92u);
        if (rt_lw(c, rt_lw(c, p92 + 32u)) != 0u) {
            c->r[4].d[0] = SX32(sk); fn_0020a6a0(c);
            c->r[4].d[0] = SX32(sk); fn_00207740(c);
            c->r[4].d[0] = SX32(rt_lw(c, s1 + 92u)); fn_0011da70(c);
            c->r[4].d[0] = SX32(sk); fn_002066a0(c);
        }
        c->r[4].d[0] = SX32(sk);
        c->r[5].d[0] = SX32(s1);
        fn_00209760(c);

        uint32_t p116 = rt_lw(c, s1 + 116u);
        if (p116 != 0u) {
            c->r[4].d[0] = SX32(p116);
            fn_00213910(c);
        }
        c->r[4].d[0] = SX32(sk);
        fn_00208730(c);
    }
#else
    __real_fn_0020b2a0(c);
#endif
}

/* 3) fn_0033d1b0: 2D UI widget group transform loop */
void __wrap_fn_0033d1b0(R5900Ctx *c)
{
#if TOA_WAVE37_CORE0_WRAPS
    uint32_t s4 = (uint32_t)c->r[4].d[0];
    float nx = c->fpr[12].f, ny = c->fpr[13].f;
    float ox = w37_lf(c, s4 + 20u);
    float oy = w37_lf(c, s4 + 24u);
    uint32_t s3 = rt_lw(c, s4 + 4u);
    w37_sf(c, s4 + 20u, nx);
    w37_sf(c, s4 + 24u, ny);
    if (s3 == 0u) return;

    float cx = nx + w37_lf(c, s4 + 68u) * 0.5f;
    float cy = ny + w37_lf(c, s4 + 76u) * 0.5f;
    float dx = nx - ox;
    float dy = ny - oy;

    while (s3 != 0u) {
        uint32_t s2 = rt_lw(c, s3 + 420u);
        while (s2 != 0u) {
            c->r[4].d[0] = SX32(s2);
            fn_0033f2f0(c);
            uint32_t vp = (uint32_t)c->r[2].d[0];
            c->r[4].d[0] = SX32(s2);
            c->fpr[12].f = w37_lf(c, vp) + dx;
            c->fpr[13].f = w37_lf(c, vp + 4u) + dy;
            fn_0033f300(c);

            float ang = w37_lf(c, s4 + 28u);
            c->r[4].d[0] = SX32(s2);
            fn_0033f2f0(c);
            vp = (uint32_t)c->r[2].d[0];
            float sx = w37_lf(c, s4 + 40u);
            float sy = w37_lf(c, s4 + 44u);
            float rx, ry;
            if (ang == 0.0f) {
                rx = (w37_lf(c, vp) - cx) * sx + cx;
                ry = (w37_lf(c, vp + 4u) - cy) * sy + cy;
            } else {
                float sn = w37_lf(c, s4 + 32u);
                float cs = w37_lf(c, s4 + 36u);
                float lx = w37_lf(c, vp) + dx - cx;
                float ly = w37_lf(c, vp + 4u) + dy - cy;
                rx = (cs * lx + sn * ly) * sx + cx;
                ry = (-sn * lx + cs * ly) * sy + cy;
            }

            c->r[4].d[0] = SX32(s2);
            c->r[5].d[0] = SX32(s4 + 40u);
            fn_0033f2b0(c);

            c->r[4].d[0] = SX32(s2);
            c->fpr[12].f = w37_lf(c, s4 + 28u);
            c->fpr[13].f = w37_lf(c, s4 + 32u);
            c->fpr[14].f = w37_lf(c, s4 + 36u);
            fn_0033f180(c);

            c->r[4].d[0] = SX32(s2);
            c->fpr[12].f = rx;
            c->fpr[13].f = ry;
            fn_00368080(c);

            s2 = rt_lw(c, s2 + 388u);
        }

        c->r[4].d[0] = SX32(s3);
        fn_0033f2f0(c);
        uint32_t vp = (uint32_t)c->r[2].d[0];
        c->r[4].d[0] = SX32(s3);
        c->fpr[12].f = w37_lf(c, vp) + dx;
        c->fpr[13].f = w37_lf(c, vp + 4u) + dy;
        fn_0033f300(c);

        float ang = w37_lf(c, s4 + 28u);
        c->r[4].d[0] = SX32(s3);
        fn_0033f2f0(c);
        vp = (uint32_t)c->r[2].d[0];
        float rx, ry;
        if (ang == 0.0f) {
            float sx = w37_lf(c, s4 + 40u);
            float sy = w37_lf(c, s4 + 44u);
            rx = (w37_lf(c, vp) - cx) * sx + cx;
            ry = (w37_lf(c, vp + 4u) - cy) * sy + cy;
        } else {
            float sn = w37_lf(c, s4 + 32u);
            float cs = w37_lf(c, s4 + 36u);
            float lx = w37_lf(c, vp) - cx;
            float ly = w37_lf(c, vp + 4u) - cy;
            rx = (cs * lx + sn * ly) + cx;
            ry = (-sn * lx + cs * ly) + cy;
        }

        c->r[4].d[0] = SX32(s3);
        c->r[5].d[0] = SX32(s4 + 40u);
        fn_0033f2b0(c);

        c->r[4].d[0] = SX32(s3);
        c->fpr[12].f = w37_lf(c, s4 + 28u);
        c->fpr[13].f = w37_lf(c, s4 + 32u);
        c->fpr[14].f = w37_lf(c, s4 + 36u);
        fn_0033f180(c);

        c->r[4].d[0] = SX32(s3);
        c->fpr[12].f = rx;
        c->fpr[13].f = ry;
        fn_00368080(c);

        s3 = rt_lw(c, s3 + 388u);
    }
#else
    __real_fn_0033d1b0(c);
#endif
}

/* 4) fn_00209760: Skeleton/bone animation channel advancement loop */
void __wrap_fn_00209760(R5900Ctx *c)
{
#if TOA_WAVE37_CORE0_WRAPS
    uint32_t s4 = (uint32_t)c->r[4].d[0];
    uint32_t hdr = rt_lw(c, s4 + 48u);
    uint32_t cur = rt_lw(c, hdr + 8u);
    uint32_t count = rt_lw(c, hdr + 4u);
    uint32_t end = cur + count * 52u;

    for (; cur != end; cur += 52u) {
        c->r[4].d[0] = SX32(rt_lw(c, cur + 4u));
        fn_0011f1a0(c);
        if ((int64_t)c->r[2].d[0] == 1ll) continue;

        c->r[4].d[0] = SX32(rt_lw(c, cur + 4u));
        fn_0011f120(c);

        uint32_t s3 = rt_lw(c, cur + 4u);
        c->r[4].d[0] = SX32(s3);
        fn_00163198(c);
        if (c->r[2].d[0] == 0ull) continue;

        c->r[4].d[0] = SX32(s3);
        c->r[5].d[0] = 0ull;
        fn_00162ec0(c);
        uint32_t s0 = (uint32_t)c->r[2].d[0];

        c->r[4].d[0] = SX32(rt_lw(c, rt_lw(c, cur + 12u) + 4u));
        fn_0011f170(c);
        uint32_t id = (uint32_t)c->r[2].d[0];

        uint32_t fbase;
        if (id == 4095u) {
            fbase = 0x005f2870u;
        } else if (id == 0u) {
            c->r[4].d[0] = SX32(0x00572560u);
            fn_00105b88(c);
            fbase = 0x005f2870u;
        } else {
            fbase = rt_lw(c, s4 + 40u) + (id - 256u) * 164u;
        }

        uint32_t cb1, cb2;
        if ((uint8_t)rt_lb(c, fbase + 34u) != 0u) {
            cb1 = 0x00208ce0u;
            cb2 = 0x00208ca0u;
        } else {
            cb1 = 0x00161f98u;
            cb2 = 0x00162078u;
        }
        rt_sw(c, s0 + 64u, cb1);
        rt_sw(c, s0 + 68u, cb2);
        uint32_t sub = rt_lw(c, rt_lw(c, s0));
        rt_sw(c, sub + 16u, cb1);
        rt_sw(c, sub + 20u, cb2);

        c->r[4].d[0] = SX32(s3);
        c->fpr[12].f = w37_lf(c, cur + 20u);
        fn_00162ef8(c);

        c->r[4].d[0] = SX32(s3);
        fn_001626e0(c);

        if (((uint8_t)rt_lb(c, cur + 37u) & 4u) == 0u) {
            float t = w37_lf(c, cur + 20u) + w37_lf(c, cur + 16u);
            w37_sf(c, cur + 20u, t);
            float dur = w37_lf(c, cur + 24u);
            if (!(t <= dur) || (t < 0.0f)) {
                if (((uint8_t)rt_lb(c, cur + 37u) & 2u) != 0u) {
                    w37_sf(c, cur + 20u, (t < 0.0f) ? 0.0f : dur);
                } else {
                    if (t < 0.0f) {
                        do {
                            t += w37_lf(c, cur + 24u);
                            w37_sf(c, cur + 20u, t);
                        } while (t < 0.0f);
                    } else if (!(t <= dur)) {
                        do {
                            t -= w37_lf(c, cur + 24u);
                            w37_sf(c, cur + 20u, t);
                        } while (!(t <= w37_lf(c, cur + 24u)));
                    }
                }
            }
        }
    }
#else
    __real_fn_00209760(c);
#endif
}

/* ============================================================================
 * Wave 38: Core 0 Battle Hotspots (fn_00213910, fn_002093a0, fn_0011a270,
 *          fn_00209a70) — ~45-55% of remaining Core 0 battle samples.
 * Dial-back switch: set TOA_WAVE38_CORE0_WRAPS to 0 to revert all 4 wraps.
 * ============================================================================ */
#ifndef TOA_WAVE38_CORE0_WRAPS
#define TOA_WAVE38_CORE0_WRAPS 1
#endif

extern void __real_fn_00213910(R5900Ctx *c);
extern void __real_fn_002093a0(R5900Ctx *c);
extern void __real_fn_0011a270(R5900Ctx *c);
extern void __real_fn_00209a70(R5900Ctx *c);

extern void fn_00330490(R5900Ctx *c);
extern void fn_0032e140(R5900Ctx *c);
extern void fn_00341500(R5900Ctx *c);
extern void fn_0033f750(R5900Ctx *c);
extern void fn_0032df90(R5900Ctx *c);
extern void fn_0032c760(R5900Ctx *c);
extern void fn_00194218(R5900Ctx *c);
extern void fn_002d87f0(R5900Ctx *c);
extern void fn_001941f8(R5900Ctx *c);
extern void fn_0032c660(R5900Ctx *c);
extern void fn_002bd490(R5900Ctx *c);
extern void fn_00103120(R5900Ctx *c);
extern void fn_0033f630(R5900Ctx *c);
extern void fn_0032def0(R5900Ctx *c);
extern void fn_00330350(R5900Ctx *c);
extern void fn_002e0860(R5900Ctx *c);
extern void fn_00293620(R5900Ctx *c);
extern void fn_003385e0(R5900Ctx *c);
extern void fn_00112218(R5900Ctx *c);
extern void fn_002d76d0(R5900Ctx *c);
extern void fn_002d5590(R5900Ctx *c);
extern void fn_002cd960(R5900Ctx *c);
extern void fn_00330200(R5900Ctx *c);
extern void fn_0032bce0(R5900Ctx *c);
extern void fn_00111bf0(R5900Ctx *c);

extern void fn_00293130(R5900Ctx *c);
extern void fn_0032cb50(R5900Ctx *c);
extern void fn_0032c6c0(R5900Ctx *c);
extern void fn_0013f9a8(R5900Ctx *c);
extern void fn_00138720(R5900Ctx *c);
extern void fn_0032c920(R5900Ctx *c);
extern void fn_001385e8(R5900Ctx *c);
extern void fn_001334c8(R5900Ctx *c);
extern void fn_0032c7f0(R5900Ctx *c);
extern void fn_00231c80(R5900Ctx *c);

static inline uint8_t w38_f2u8_clamp(float v)
{
    if (v < 0.0f) v = 0.0f;
    if (!(v < 256.0f)) v = 255.0f;
    return (uint8_t)((uint32_t)v & 0xFFu);
}

static inline void w38_set_render_state(R5900Ctx *c, uint32_t state, uint32_t val)
{
    uint32_t fn = rt_lw(c, 0x005e8c48u);
    c->r[4].d[0] = SX32(state);
    c->r[5].d[0] = SX32(val);
    rc_dispatch(c, fn);
}

static inline void w38_set_fog_state(R5900Ctx *c, uint32_t gp, uint32_t s1)
{
    uint8_t m = (uint8_t)rt_lb(c, s1 + 33u);
    if (m == 0u) {
        if ((uint8_t)rt_lb(c, rt_lw(c, rt_lw(c, gp - 21700u) + 244u) + 4u) != 0u) {
            w38_set_render_state(c, 14u, 1u);
        }
    } else if (m == 1u) {
        if ((uint8_t)rt_lb(c, rt_lw(c, rt_lw(c, gp - 21700u) + 244u) + 4u) != 0u) {
            w38_set_render_state(c, 14u, 0u);
        }
    } else if (m == 2u) {
        uint32_t v = rt_lw(c, rt_lw(c, 0x005f4fc0u) + 1100u);
        int on = (v == 1000u);
        if (!on) {
            c->r[4].d[0] = SX32(rt_lw(c, gp - 23784u) + 88u);
            c->r[5].d[0] = 2030ull;
            fn_00231c80(c);
            on = (c->r[2].d[0] != 0ull);
        }
        if ((uint8_t)rt_lb(c, rt_lw(c, rt_lw(c, gp - 21700u) + 244u) + 4u) != 0u) {
            w38_set_render_state(c, 14u, on ? 1u : 0u);
        }
    }
}

/* 1) fn_00213910: Linked-list virtual-method dispatch loop (23 insns) */
void __wrap_fn_00213910(R5900Ctx *c)
{
#if TOA_WAVE38_CORE0_WRAPS
    uint32_t s0 = rt_lw(c, (uint32_t)c->r[4].d[0] + 4u);
    while (s0 != 0u) {
        uint32_t obj = rt_lw(c, s0);
        if (obj != 1u) {
            uint32_t fn = rt_lw(c, rt_lw(c, obj + 4u) + 8u);
            c->r[4].d[0] = SX32(obj);
            rc_dispatch(c, fn);
        }
        s0 = rt_lw(c, s0 + 12u);
    }
    c->r[2].d[0] = 0ull;
#else
    __real_fn_00213910(c);
#endif
}

/* 2) fn_002093a0: Per-model material color/alpha override setup */
void __wrap_fn_002093a0(R5900Ctx *c)
{
#if TOA_WAVE38_CORE0_WRAPS
    uint32_t a0 = (uint32_t)c->r[4].d[0];
    uint32_t a1 = (uint32_t)c->r[5].d[0];
    float v68 = w37_lf(c, a1 + 68u);
    int s4 = 0;
    uint8_t s5 = 0u;
    if (!(v68 < 0.0f)) {
        s4 = 1;
        s5 = (uint8_t)((uint32_t)(255.0f * v68) & 0xFFu);
    }

    uint8_t s2 = w38_f2u8_clamp((w37_lf(c, a1 + 36u) + (w37_lf(c, a1 + 52u) - 0.5f)) * 256.0f);
    uint8_t s6 = w38_f2u8_clamp((w37_lf(c, a1 + 40u) + (w37_lf(c, a1 + 56u) - 0.5f)) * 256.0f);
    uint8_t s7 = w38_f2u8_clamp((w37_lf(c, a1 + 44u) + (w37_lf(c, a1 + 60u) - 0.5f)) * 256.0f);

    uint32_t hdr = rt_lw(c, a0 + 48u);
    uint32_t cur = rt_lw(c, hdr + 8u);
    uint32_t end = cur + rt_lw(c, hdr + 4u) * 52u;

    for (; cur != end; cur += 52u) {
        c->r[4].d[0] = SX32(rt_lw(c, cur + 4u));
        c->r[5].d[0] = 0ull;
        fn_0011f120(c);

        uint32_t a2 = rt_lw(c, cur + 4u) + 4u;
        if (a2 == 0u) {
            c->r[4].d[0] = SX32(0x00572580u);
            fn_00105b88(c);
            continue;
        }
        rt_sb(c, cur,      (uint8_t)rt_lb(c, a2));
        rt_sb(c, cur + 1u, (uint8_t)rt_lb(c, a2 + 1u));
        rt_sb(c, cur + 2u, (uint8_t)rt_lb(c, a2 + 2u));
        rt_sb(c, cur + 3u, (uint8_t)rt_lb(c, a2 + 3u));

        rt_sb(c, a2,      s2);
        rt_sb(c, a2 + 1u, s6);
        rt_sb(c, a2 + 2u, s7);

        uint8_t a36 = (uint8_t)rt_lb(c, cur + 36u);
        if (s4 == 0) {
            rt_sb(c, a2 + 3u, a36);
        } else {
            rt_sb(c, a2 + 3u, (a36 < s5) ? a36 : s5);
        }
    }
#else
    __real_fn_002093a0(c);
#endif
}

/* 3) fn_0011a270: Main per-frame render & timer pipeline */
void __wrap_fn_0011a270(R5900Ctx *c)
{
#if TOA_WAVE38_CORE0_WRAPS
    uint32_t gp = (uint32_t)c->r[28].d[0];
    fn_00330490(c);
    fn_0032e140(c);
    c->r[4].d[0] = SX32(0x00638a00u);
    fn_00341500(c);

    uint32_t cb = rt_lw(c, rt_lw(c, gp - 23784u) + 924u);
    if (cb) rc_dispatch(c, cb);

    c->r[4].d[0] = SX32(0x006179a0u);
    fn_0033f750(c);

    cb = rt_lw(c, rt_lw(c, gp - 23784u) + 928u);
    if (cb) rc_dispatch(c, cb);

    fn_0032df90(c);

    cb = rt_lw(c, rt_lw(c, gp - 23784u) + 932u);
    if (cb) rc_dispatch(c, cb);

    c->r[4].d[0] = 0ull;
    fn_0032c760(c);

    uint32_t g = rt_lw(c, gp - 21700u);
    uint8_t b251 = (uint8_t)rt_lb(c, g + 251u);
    if ((b251 & 1u) != 0u || (uint8_t)rt_lb(c, 0x005e5704u) != 0u || ((b251 >> 1) & 1u) != 0u) {
        c->r[4].d[0] = SX32(rt_lw(c, g + 116u));
        fn_00194218(c);
        if (((uint8_t)rt_lb(c, rt_lw(c, gp - 21700u) + 251u) & 1u) != 0u) {
            c->r[4].d[0] = SX32(0x005e5740u);
            fn_002d5590(c);
        }
        if ((uint8_t)rt_lb(c, 0x005e5704u) != 0u) {
            c->r[4].d[0] = SX32(0x005e5700u);
            fn_002cd960(c);
        }
        if ((((uint8_t)rt_lb(c, rt_lw(c, gp - 21700u) + 251u) >> 1) & 1u) != 0u) {
            c->r[4].d[0] = SX32(0x005e5880u);
            fn_002d76d0(c);
        }
        c->r[4].d[0] = SX32(rt_lw(c, rt_lw(c, gp - 21700u) + 116u));
        fn_001941f8(c);
        w38_set_render_state(c, 3u, 1u);
        w38_set_render_state(c, 4u, 1u);
    }

    if ((uint8_t)rt_lb(c, gp - 23760u) == 0u) {
        uint32_t g2 = rt_lw(c, gp - 21700u);
        uint8_t f = (uint8_t)rt_lb(c, g2 + 251u);
        if (((f >> 3) & 3u) == 1u && ((f >> 5) & 3u) == 0u) {
            c->r[4].d[0] = SX32(rt_lw(c, g2 + 116u));
            fn_00194218(c);
            c->r[4].d[0] = SX32(0x005e5960u);
            c->r[5].d[0] = 0ull;
            fn_002d87f0(c);
            c->r[4].d[0] = SX32(rt_lw(c, rt_lw(c, gp - 21700u) + 116u));
            fn_001941f8(c);
        }
    }

    fn_0032c660(c);

    if (((uint16_t)rt_lh(c, rt_lw(c, gp - 23784u) + 940u) & 0xFFFu) == 6u) {
        uint32_t p = rt_lw(c, gp - 23052u);
        if (p != 0u) {
            uint32_t p440 = rt_lw(c, p + 440u);
            if (p440 != 0u) {
                c->r[4].d[0] = SX32(p440);
                fn_002bd490(c);
            }
        }
    }

    c->r[4].d[0] = 0ull;
    fn_00103120(c);

    c->r[4].d[0] = SX32(0x006179a0u);
    fn_0033f630(c);

    if ((uint8_t)rt_lb(c, gp - 23760u) == 0u) {
        uint32_t g3 = rt_lw(c, gp - 21700u);
        uint8_t f = (uint8_t)rt_lb(c, g3 + 251u);
        if (((f >> 3) & 3u) == 2u) {
            c->r[4].d[0] = SX32(rt_lw(c, g3 + 116u));
            fn_00194218(c);
            c->r[4].d[0] = SX32(0x005e5960u);
            c->r[5].d[0] = 0ull;
            fn_002d87f0(c);
            c->r[4].d[0] = SX32(rt_lw(c, rt_lw(c, gp - 21700u) + 116u));
            fn_001941f8(c);
        }
    }

    cb = rt_lw(c, rt_lw(c, gp - 23784u) + 936u);
    if (cb) rc_dispatch(c, cb);

    fn_0032def0(c);
    fn_00330350(c);

    c->r[4].d[0] = SX32(0x00615300u);
    fn_002e0860(c);
    c->r[4].d[0] = SX32(0x005e5400u);
    fn_00293620(c);

    uint32_t tbase = rt_lw(c, gp - 23784u) + 0x4d5f8u;
    float dt = w37_lf(c, rt_lw(c, gp - 21700u) + 112u);
    const float kMaxT = 9999999.0f;
    float t0 = w37_lf(c, tbase + 0u) + dt;
    w37_sf(c, tbase + 0u, (t0 < kMaxT) ? t0 : kMaxT);
    float t1 = w37_lf(c, tbase + 4u) - dt;
    w37_sf(c, tbase + 4u, (t1 < 0.0f) ? 0.0f : t1);
    float t2 = w37_lf(c, tbase + 8u) + dt;
    w37_sf(c, tbase + 8u, (t2 < kMaxT) ? t2 : kMaxT);
    float t3 = w37_lf(c, tbase + 12u) - dt;
    w37_sf(c, tbase + 12u, (t3 < 0.0f) ? 0.0f : t3);
    float t4 = w37_lf(c, tbase + 28u) + dt;
    w37_sf(c, tbase + 28u, (t4 < kMaxT) ? t4 : kMaxT);

    if ((uint8_t)rt_lb(c, gp - 23764u) != 0u) {
        fn_003385e0(c);
    }

    fn_00112218(c);
    if ((int64_t)c->r[2].d[0] == 1ll) {
        fn_00330200(c);
        for (;;) {
            fn_00112218(c);
            if ((int64_t)c->r[2].d[0] != 1ll) break;
            fn_0032bce0(c);
            fn_0032bce0(c);
            fn_0032bce0(c);
            fn_0032bce0(c);
            fn_00330350(c);
        }
        c->r[4].d[0] = 0ull;
        fn_00111bf0(c);
        for (int i = 0; i < 60; i++) {
            fn_0032bce0(c);
            fn_0032bce0(c);
        }
    }
#else
    __real_fn_0011a270(c);
#endif
}

/* 4) fn_00209a70: Per-mesh RenderWare render state & atomic callback */
void __wrap_fn_00209a70(R5900Ctx *c)
{
#if TOA_WAVE38_CORE0_WRAPS
    uint32_t s3 = (uint32_t)c->r[4].d[0];
    uint32_t s0 = rt_lw(c, rt_lw(c, s3 + 20u) + 4u);
    if (s0 == 0u) {
        __real_fn_00209a70(c);
        return;
    }

    uint32_t gp = (uint32_t)c->r[28].d[0];
    uint32_t p28 = rt_lw(c, s3 + 28u);
    c->r[4].d[0] = SX32(s0);
    fn_0011f170(c);
    uint32_t id = (uint32_t)c->r[2].d[0];

    uint32_t s1;
    if (id == 4095u) {
        s1 = 0x005f2870u;
    } else if (id == 0u) {
        c->r[4].d[0] = SX32(0x00572560u);
        fn_00105b88(c);
        s1 = 0x005f2870u;
    } else {
        s1 = rt_lw(c, p28 + 40u) + (id - 256u) * 164u;
    }

    uint8_t s2 = (uint8_t)rt_lb(c, s1 + 36u);
    uint8_t bb_mode = (uint8_t)rt_lb(c, s1 + 29u);
    if (bb_mode >= 1u && bb_mode <= 4u) {
        static const uint32_t kModeArg[5] = { 0u, 7u, 1u, 2u, 4u };
        c->r[4].d[0] = SX32(s0 + 16u);
        c->r[5].d[0] = SX32(kModeArg[bb_mode]);
        c->fpr[12].f = 0.0f;
        fn_00293130(c);

        c->r[4].d[0] = SX32(s0);
        c->r[5].d[0] = SX32(s1);
        c->r[6].d[0] = 1ull;
        fn_00195b00(c);

        c->r[4].d[0] = SX32(s0);
        fn_001961f0(c);
    }

    uint32_t d28 = rt_lw(c, s3 + 28u);
    uint8_t f52 = (uint8_t)rt_lb(c, d28 + 52u);
    if (((f52 >> 3) & 1u) == 0u) {
        c->r[4].d[0] = ((uint8_t)rt_lb(c, s1 + 28u) != 0u) ? 1ull : 0ull;
        fn_0032cb50(c);
    }

    d28 = rt_lw(c, s3 + 28u);
    f52 = (uint8_t)rt_lb(c, d28 + 52u);
    if (((f52 >> 4) & 1u) != 0u || (uint8_t)rt_lb(c, s1 + 35u) != 0u) {
        uint32_t g = rt_lw(c, gp - 21700u);
        uint8_t b = (uint8_t)rt_lb(c, g + 251u);
        rt_sb(c, g + 251u, (b & 0xFEu) | 1u);
        c->r[4].d[0] = 0ull;
        fn_0032c760(c);
    } else {
        c->r[4].d[0] = 1ull;
        fn_0032c760(c);
    }

    d28 = rt_lw(c, s3 + 28u);
    f52 = (uint8_t)rt_lb(c, d28 + 52u);
    uint32_t c6c0_arg = 0u;
    if (((f52 >> 1) & 1u) != 0u) {
        if (((f52 >> 5) & 1u) != 0u && ((f52 >> 4) & 1u) == 0u && (uint8_t)rt_lb(c, s1 + 35u) == 0u) {
            c6c0_arg = 0xFF000000u;
        }
    } else {
        if (s2 == 1u || s2 == 2u) {
            if (((f52 >> 4) & 1u) == 0u && (uint8_t)rt_lb(c, s1 + 35u) == 0u) {
                c6c0_arg = 0xFF000000u;
            }
        } else if (s2 == 0u) {
            if (rt_lb(c, s1 + 46u) != 0) {
                c6c0_arg = 0xFF000000u;
            }
        }
    }
    c->r[4].d[0] = SX32(c6c0_arg);
    fn_0032c6c0(c);

    if ((uint8_t)rt_lb(c, s1 + 32u) != 0u) {
        c->r[4].d[0] = 0ull;
        fn_0032c760(c);
        c->r[4].d[0] = 0ull;
        fn_0032c6c0(c);
    }

    c->r[4].d[0] = SX32(rt_lw(c, s3 + 20u));
    fn_0013f9a8(c);
    int has_uv = (c->r[2].d[0] != 0ull);
    if (!has_uv) {
        c->r[4].d[0] = SX32(rt_lw(c, s3 + 20u));
        fn_00138720(c);
        has_uv = (c->r[2].d[0] != 0ull);
    }

    if (!has_uv) {
        if (((uint8_t)rt_lb(c, rt_lw(c, s3 + 28u) + 52u) & 1u) == 0u) {
            w38_set_fog_state(c, gp, s1);
        }
        if ((((uint8_t)rt_lb(c, rt_lw(c, s3 + 28u) + 52u) >> 2) & 1u) == 0u) {
            w38_set_render_state(c, 8u, ((uint8_t)rt_lb(c, s1 + 31u) != 0u) ? 0u : 1u);
        }
        if ((((uint8_t)rt_lb(c, rt_lw(c, s3 + 28u) + 52u) >> 1) & 1u) == 0u) {
            c->r[4].d[0] = SX32(s2);
            fn_0032c920(c);
        }
    } else {
        uint32_t d = rt_lw(c, s3 + 28u);
        float dt = w37_lf(c, rt_lw(c, gp - 21700u) + 108u) * w37_lf(c, rt_lw(c, d + 76u) + 232u);
        uint32_t sp = (uint32_t)c->r[29].d[0] - 16u;
        c->r[29].d[0] = SX32(sp);
        w37_sf(c, sp, dt);
        c->r[4].d[0] = SX32(rt_lw(c, s3 + 20u));
        c->r[5].d[0] = SX32(sp);
        fn_001385e8(c);
        c->r[29].d[0] = SX32(sp + 16u);

        c->r[4].d[0] = SX32(rt_lw(c, s3 + 20u));
        fn_00138720(c);
        uint32_t uobj = (uint32_t)c->r[2].d[0];
        if (uobj != 0u) {
            c->r[4].d[0] = SX32(rt_lw(c, rt_lw(c, uobj + 12u) + 16u));
            c->r[5].d[0] = 6ull;
            fn_001334c8(c);
            uint32_t a1_off = uobj + (uint32_t)c->r[2].d[0];
            if ((((uint8_t)rt_lb(c, rt_lw(c, s3 + 28u) + 52u) >> 1) & 1u) == 0u) {
                c->r[4].d[0] = SX32(s2);
                c->r[5].d[0] = SX32(a1_off);
                fn_0032c7f0(c);
            }
            if ((((uint8_t)rt_lb(c, rt_lw(c, s3 + 28u) + 52u) >> 2) & 1u) == 0u) {
                w38_set_render_state(c, 8u, ((uint8_t)rt_lb(c, s1 + 31u) != 0u) ? 0u : 1u);
            }
            if (((uint8_t)rt_lb(c, rt_lw(c, s3 + 28u) + 52u) & 1u) == 0u) {
                w38_set_fog_state(c, gp, s1);
            }
        }
    }

    uint32_t atomic = rt_lw(c, s3 + 20u);
    c->r[4].d[0] = SX32(rt_lw(c, atomic + 4u));
    fn_001961b0(c);

    atomic = rt_lw(c, s3 + 20u);
    if (((uint8_t)rt_lb(c, atomic + 2u) & 4u) != 0u) {
        c->r[4].d[0] = SX32(atomic);
        rc_dispatch(c, rt_lw(c, s3 + 24u));
    }

    c->r[4].d[0] = 1ull;
    fn_0032c760(c);
    c->r[4].d[0] = 0ull;
    fn_0032c6c0(c);
#else
    __real_fn_00209a70(c);
#endif
}

/* =========================================================================
 * Spanish Translation (Tales Translations) Font & VWF Hooks
 * Diffed from SLUS_213.86 (toa-spa.iso) vs stock US SLUS_213.86:
 *   1) fn_00339ae0 (VA 0x00339B14..0x00339B40): Linear 10x10 ISO-8859-1
 *      glyph page/row/col addressing (page=c/100, row=(c%100)/10, col=c%10)
 *      supporting accented Spanish glyphs (á é í ó ú ñ ü ¿ ¡ Á É Í Ó Ú Ñ Ü).
 *   2) fn_00380fa0 (VA 0x00380FA0..0x00380FC4): 256-byte VWF advance width
 *      table (from VA 0x005BB170) scaled by 1.25f.
 * Active ONLY when toa_lang_get() == TOA_LANG_ES; stock EN falls through
 * to __real_fn_00339ae0 / __real_fn_00380fa0 untouched.
 * ========================================================================= */
#ifndef TOA_SPANISH_FONT_HOOK
#define TOA_SPANISH_FONT_HOOK 1
#endif
#ifndef TOA_ITALIAN_FONT_HOOK
#define TOA_ITALIAN_FONT_HOOK 1
#endif

extern void __real_fn_00339ae0(R5900Ctx *c);
extern void __real_fn_00380fa0(R5900Ctx *c);
extern void fn_00367fb0(R5900Ctx *c);
extern void fn_00367ef0(R5900Ctx *c);
extern void fn_00367e70(R5900Ctx *c);
extern void fn_00367b90(R5900Ctx *c);
extern void fn_00368530(R5900Ctx *c);

#if TOA_SPANISH_FONT_HOOK
static const uint8_t s_spa_vwf_widths[256] = {
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,0x00,
    0x06,0x07,0x09,0x0E,0x14,0x0E,0x0F,0x05,0x08,0x09,0x0A,0x11,0x06,0x10,0x06,0x14,
    0x0D,0x0A,0x0D,0x0C,0x0F,0x0C,0x0D,0x0D,0x0C,0x0D,0x06,0x06,0x12,0x12,0x12,0x0A,
    0x13,0x11,0x0D,0x0F,0x10,0x0C,0x0B,0x10,0x0E,0x06,0x09,0x0D,0x0B,0x12,0x10,0x11,
    0x0C,0x10,0x0D,0x0C,0x0E,0x0F,0x10,0x15,0x0F,0x0E,0x10,0x08,0x14,0x08,0x0A,0x11,
    0x06,0x0B,0x0C,0x0A,0x0C,0x0C,0x0A,0x0D,0x0A,0x05,0x08,0x0B,0x06,0x10,0x0B,0x0C,
    0x0B,0x0E,0x09,0x0A,0x0A,0x0A,0x0B,0x0F,0x0B,0x0D,0x0C,0x14,0x0A,0x14,0x0E,0x10,
    0x0F,0x19,0x19,0x19,0x19,0x19,0x19,0x19,0x19,0x19,0x19,0x19,0x19,0x19,0x12,0x12,
    0x12,0x07,0x07,0x0B,0x0B,0x08,0x0E,0x12,0x13,0x13,0x0A,0x07,0x16,0x12,0x12,0x0E,
    0x00,0x07,0x00,0x0E,0x0E,0x0D,0x05,0x0D,0x0F,0x12,0x0A,0x0B,0x14,0x0E,0x12,0x0E,
    0x08,0x12,0x09,0x09,0x07,0x0C,0x0C,0x08,0x07,0x07,0x08,0x0B,0x14,0x14,0x14,0x09,
    0x11,0x11,0x11,0x11,0x11,0x11,0x15,0x0F,0x0C,0x0C,0x0C,0x0C,0x07,0x08,0x09,0x09,
    0x11,0x10,0x11,0x11,0x11,0x11,0x11,0x0F,0x11,0x0F,0x0F,0x0F,0x0F,0x0E,0x0B,0x0D,
    0x0B,0x0B,0x0B,0x0B,0x0B,0x0B,0x14,0x0A,0x0C,0x0C,0x0C,0x0C,0x06,0x07,0x08,0x09,
    0x0C,0x0B,0x0C,0x0C,0x0C,0x0C,0x0C,0x0E,0x0E,0x0A,0x0A,0x0A,0x0A,0x0C,0x0B,0x0C
};
#endif

#if TOA_ITALIAN_FONT_HOOK
/* BottegaPixel Italian v1.1 accented glyph table (0xB0..0xC2 -> {page, row, col} in stock _FONTA.TM2) */
static const uint8_t s_ita_glyph_map[19][3] = {
    {3,8,2}, {3,9,0}, {3,9,1}, {3,9,4}, {4,0,0}, {4,0,7},
    {3,5,0}, {3,5,8}, {3,5,9}, {3,6,2}, {3,6,8}, {3,7,5},
    {3,2,9}, {3,4,5}, {3,3,4}, {1,0,5}, {1,0,4}, {1,0,6}, {1,0,7}
};
/* Proxy ASCII width chars for 0xB0..0xC2 (from BottegaPixel VA 0x0012F4EC) */
static const uint8_t s_ita_vwf_proxy[19] = {
    'a','e','e','i','o','u','A','E','E','I','O','U','"','"','"','@','@','@','@'
};
#endif

static void toa_draw_font_glyph(R5900Ctx *c, uint32_t s4, uint32_t s3, uint32_t page, uint32_t row, uint32_t col)
{
    c->r[4].d[0] = SX32(s4);
    c->r[5].d[0] = SX32(rt_lw(c, 0x00617944u));
    fn_00367fb0(c);

    c->r[4].d[0] = SX32(s4);
    c->r[5].d[0] = SX32(page);
    fn_00367ef0(c);

    c->r[4].d[0] = SX32(s4);
    c->r[5].d[0] = 0ull;
    fn_00367e70(c);

    c->r[4].d[0] = SX32(s4);
    fn_00367b90(c);

    uint16_t u0 = (uint16_t)(col * 24u);
    uint16_t v0 = (uint16_t)(row * 24u);
    uint16_t u1 = (uint16_t)(u0 + 23u);
    uint16_t v1 = (uint16_t)(v0 + 23u);

    uint32_t sp = (uint32_t)c->r[29].d[0] - 16u;
    c->r[29].d[0] = SX32(sp);
    /* v_arr at sp+0: [v0, v1, v0, v1]; u_arr at sp+8: [u0, u0, u1, u1] */
    rt_sh(c, sp + 0u, v0);
    rt_sh(c, sp + 2u, v1);
    rt_sh(c, sp + 4u, v0);
    rt_sh(c, sp + 6u, v1);
    rt_sh(c, sp + 8u, u0);
    rt_sh(c, sp + 10u, u0);
    rt_sh(c, sp + 12u, u1);
    rt_sh(c, sp + 14u, u1);

    c->r[4].d[0] = SX32(s4);
    c->r[5].d[0] = SX32(sp + 8u);
    c->r[6].d[0] = SX32(sp + 0u);
    fn_00368530(c);
    c->r[29].d[0] = SX32(sp + 16u);

    rt_sb(c, s4 + 0x188u, (uint8_t)s3);
    rt_sb(c, s4 + 0x1Du, 2u);
    rt_sb(c, s4 + 0x1Eu, 2u);
    rt_sb(c, s4 + 0x08u, 1u);
}

void __wrap_fn_00339ae0(R5900Ctx *c)
{
#if TOA_SPANISH_FONT_HOOK
    if (toa_lang_is_es_font()) {
        uint32_t s4 = (uint32_t)c->r[4].d[0];
        uint32_t s3 = (uint32_t)c->r[5].d[0];
        uint32_t ch = s3 & 0xFFu;
        uint32_t page = ch / 100u;
        uint32_t rem  = ch % 100u;
        toa_draw_font_glyph(c, s4, s3, page, rem / 10u, rem % 10u);
        return;
    }
#endif
#if TOA_ITALIAN_FONT_HOOK
    if (toa_lang_is_it_font()) {
        uint32_t s4 = (uint32_t)c->r[4].d[0];
        uint32_t s3 = (uint32_t)c->r[5].d[0];
        uint32_t ch = s3 & 0xFFu;
        if (ch >= 0xB0u && ch < 0xC3u) {
            uint32_t idx = ch - 0xB0u;
            toa_draw_font_glyph(c, s4, s3, s_ita_glyph_map[idx][0], s_ita_glyph_map[idx][1], s_ita_glyph_map[idx][2]);
            return;
        }
    }
#endif
    __real_fn_00339ae0(c);
}

void __wrap_fn_00380fa0(R5900Ctx *c)
{
#if TOA_SPANISH_FONT_HOOK
    if (toa_lang_is_es_font()) {
        uint32_t ch = (uint32_t)c->r[5].d[0] & 0xFFu;
        int8_t w = (int8_t)s_spa_vwf_widths[ch];
        c->fpr[0].f = (float)w * 1.25f;
        return;
    }
#endif
#if TOA_ITALIAN_FONT_HOOK
    if (toa_lang_is_it_font()) {
        uint32_t ch = (uint32_t)c->r[5].d[0] & 0xFFu;
        if (ch >= 0xB0u && ch < 0xC3u) {
            uint64_t saved = c->r[5].d[0];
            c->r[5].d[0] = (uint64_t)s_ita_vwf_proxy[ch - 0xB0u];
            __real_fn_00380fa0(c);
            c->r[5].d[0] = saved;
            return;
        }
    }
#endif
    __real_fn_00380fa0(c);
}

/* Pass-through US->ES / US->IT string pointer remappers for ELF & BTL-overlay text consumers.
 * Uses s_es_remap_depth to guarantee each pointer is remapped at most once (zero
 * double-remapping on chain-collision VAs) and adds zero work when EN is active. */
#define TOA_LANG_REMAP_ACTIVE() ((TOA_SPANISH_FULL_REMAP && toa_lang_is_es_font()) || (TOA_ITALIAN_FULL_REMAP && toa_lang_is_it_font()))

#define TOA_ES_WRAP_1REG(FN, R1) \
    extern void __real_##FN(R5900Ctx *c); \
    void __wrap_##FN(R5900Ctx *c) { \
        if (s_es_remap_depth == 0 && TOA_LANG_REMAP_ACTIVE()) { \
            uint32_t _orig = (uint32_t)c->r[R1].d[0]; \
            uint32_t _rem = toa_es_remap_ptr(c, _orig); \
            if (_rem != _orig) { \
                c->r[R1].d[0] = SX32(_rem); \
                s_es_remap_depth++; \
                __real_##FN(c); \
                s_es_remap_depth--; \
                return; \
            } \
        } \
        __real_##FN(c); \
    }

#define TOA_ES_WRAP_2REG(FN, R1, R2) \
    extern void __real_##FN(R5900Ctx *c); \
    void __wrap_##FN(R5900Ctx *c) { \
        if (s_es_remap_depth == 0 && TOA_LANG_REMAP_ACTIVE()) { \
            uint32_t _o1 = (uint32_t)c->r[R1].d[0], _r1 = toa_es_remap_ptr(c, _o1); \
            uint32_t _o2 = (uint32_t)c->r[R2].d[0], _r2 = toa_es_remap_ptr(c, _o2); \
            if (_r1 != _o1 || _r2 != _o2) { \
                c->r[R1].d[0] = SX32(_r1); \
                c->r[R2].d[0] = SX32(_r2); \
                s_es_remap_depth++; \
                __real_##FN(c); \
                s_es_remap_depth--; \
                return; \
            } \
        } \
        __real_##FN(c); \
    }

/* ELF & shared text consumers */
TOA_ES_WRAP_1REG(fn_002a4db0, 9)
TOA_ES_WRAP_1REG(fn_002a4d20, 9)
TOA_ES_WRAP_1REG(fn_002a4610, 9)
TOA_ES_WRAP_1REG(fn_002a53f0, 9)
TOA_ES_WRAP_1REG(fn_002c6500, 9)
TOA_ES_WRAP_1REG(fn_002c6530, 9)
TOA_ES_WRAP_1REG(fn_00350ed0, 5)
TOA_ES_WRAP_1REG(fn_00350e00, 5)
TOA_ES_WRAP_1REG(fn_0033cf90, 5)
TOA_ES_WRAP_1REG(fn_00230710, 5)
TOA_ES_WRAP_1REG(fn_00284a08, 5)
TOA_ES_WRAP_1REG(fn_003a75e0, 5)
TOA_ES_WRAP_1REG(fn_003a7510, 5)
TOA_ES_WRAP_1REG(fn_00231520, 5)
TOA_ES_WRAP_2REG(fn_002a6fd0, 5, 9)

/* sprintf(dst=r4, fmt=r5, arg1=r6, arg2=r7, arg3=r8) */
extern void __real_fn_00284668(R5900Ctx *c);
void __wrap_fn_00284668(R5900Ctx *c)
{
#if TOA_SPANISH_FULL_REMAP || TOA_ITALIAN_FULL_REMAP
    if (s_es_remap_depth == 0 && TOA_LANG_REMAP_ACTIVE()) {
        uint32_t o5 = (uint32_t)c->r[5].d[0], r5 = toa_es_remap_ptr(c, o5);
        uint32_t o6 = (uint32_t)c->r[6].d[0], r6 = toa_es_remap_ptr(c, o6);
        uint32_t o7 = (uint32_t)c->r[7].d[0], r7 = toa_es_remap_ptr(c, o7);
        uint32_t o8 = (uint32_t)c->r[8].d[0], r8 = toa_es_remap_ptr(c, o8);
        if (r5 != o5 || r6 != o6 || r7 != o7 || r8 != o8) {
            c->r[5].d[0] = SX32(r5);
            c->r[6].d[0] = SX32(r6);
            c->r[7].d[0] = SX32(r7);
            c->r[8].d[0] = SX32(r8);
            s_es_remap_depth++;
            __real_fn_00284668(c);
            s_es_remap_depth--;
            return;
        }
    }
#endif
    __real_fn_00284668(c);
}

/* BTL overlay (OV_PDVD_BTL_US.OVL) text consumers */
TOA_ES_WRAP_2REG(ov1_fn_0066d8c0, 4, 5)
TOA_ES_WRAP_1REG(ov1_fn_0067a6d0, 4)
TOA_ES_WRAP_1REG(ov1_fn_00660420, 4)
TOA_ES_WRAP_1REG(ov1_fn_0066cde0, 5)
TOA_ES_WRAP_1REG(ov1_fn_0066a6f0, 5)
TOA_ES_WRAP_1REG(ov1_fn_00655d60, 7)
TOA_ES_WRAP_1REG(ov1_fn_006ad320, 7)
TOA_ES_WRAP_1REG(ov1_fn_006ac630, 7)






