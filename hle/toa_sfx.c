/*
 * toa_sfx.c — Tales of the Abyss (SLUS-21386) SdmLib + PS2 SPU2 ADPCM SFX HLE
 *
 * Hooks via -Wl,--wrap=... in deploy.sh:
 *   - fn_0032bde0 : soundexec.on presence check (forces 2048 if real returns 0 so g_se_enabled=1)
 *   - fn_002c4560 : CeiInit (no-op HLE)
 *   - fn_002c6120/6130/6140/6170/6180/6190/61a0/61b0/61c0/61d0 : CeiLib IOP trampolines (no-op HLE)
 *   - fn_002d08b0 : SdmLoadBank(slot_1based, ise2_ptr) — parses iSE2 + IECS (.HD/.BD), registers seq IDs
 *   - fn_002d0830 : SdmUnloadSlot(slot_1based) — unregisters seq IDs & frees host bank copy
 *   - fn_002cee10 : SdmSendCmd(cmd, payload_ptr, extra) — PlaySE/StopSE/Fade/Vol/Pan/MasterVol
 *
 * Decodes PS2 SPU2 4-bit ADPCM (.BD) into 48 kHz stereo accumulators inside hle_iop.c's rna_mix_pump().
 */

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <math.h>
#ifdef __vita__
#include <psp2/kernel/threadmgr.h>
#endif
#include "r5900_rt.h"
#include "hle.h"
#include "toa_sfx.h"

#define SFX_MAX_SLOTS  7
#define SFX_MAX_VOICES 24

#define SDM_SLOTS_GADDR     0x00608320u /* 7 * 36 bytes */
#define SDM_VOICE_MASK0     0x00600280u /* bitmask checked by 0x002cf440 */
#define SDM_VOICE_MASK1     0x00600284u /* 2-bit-per-voice status checked by 0x002cf3e0 */
#define SDM_Q_BASE_GADDR    0x006001c4u /* pointer to 64x16-byte SdmSendCmd queue */
#define SDM_Q_CNT_GADDR     0x006001c8u /* queued command count (0..64) */

/* Externs for real guest functions we wrap or call */
extern void __real_fn_0032bde0(R5900Ctx *c);
extern void __real_fn_0032bd80(R5900Ctx *c);
extern void fn_002cfe20(R5900Ctx *c);
extern void fn_002d1b50(R5900Ctx *c);

typedef struct {
    int      loaded;
    uint8_t *data;
    uint32_t size;
    uint32_t bank_id;
    uint8_t  bank_type;
    uint32_t n_se;
    uint32_t n_seq;
    uint32_t se_off;
    uint32_t seq_off;
    uint32_t itsp_off;
    uint32_t hd_off;
    uint32_t bd_off;
    uint32_t bd_sz;
    uint32_t vagi_abs;
    uint32_t vagi_max;
    uint32_t setb_abs;
    uint32_t setb_timbre_abs;
    uint32_t setb_max_timbre;
    uint32_t *seq_ids_copy; /* host copy of seq_tbl for clean unload */
} SfxBank;

typedef struct {
    int      active;
    uint8_t  voice_id;   /* EE logical voice/channel id */
    uint8_t  slot_idx;
    uint16_t seq_idx;
    uint8_t  vol;        /* 0..127 */
    uint8_t  pan;        /* 0..127 (64=center) */
    uint8_t  t_vol;      /* timbre vol 0..127 */
    uint8_t  looping;
    uint8_t  fading;
    int32_t  fade_gain;  /* 16.0 fixed (0..32768) */
    int32_t  fade_step;
    /* ADPCM decoder state */
    const uint8_t *bd_base;
    uint32_t bd_sz;
    uint32_t cur_off;
    uint32_t loop_off;
    int32_t  s1, s2;
    int16_t  blk[28];
    uint32_t blk_pos;    /* 0..28 */
    int      eof;
    /* Resampler (sample_rate -> 48000 Hz, 16.16 fixed point) */
    uint32_t step;
    uint32_t frac;
    int16_t  prev_s;
    int16_t  curr_s;
    int      has_curr;
} SfxVoice;

static SfxBank  s_banks[SFX_MAX_SLOTS];
static SfxVoice s_voices[SFX_MAX_VOICES];
static uint8_t  s_master_vol = 127;
static uint32_t s_play_log_cnt = 0;
static uint32_t s_unk_cmd_log_cnt = 0;
static int      s_soundexec_logged = 0;
static int      s_soundexec_pending = 0;
static int      s_sdm_ready = 0;
static uint32_t s_sdm_gp = 0;
static int      s_in_tick = 0;

#ifdef __vita__
static SceKernelLwMutexWork s_sfx_mtx;
static volatile int s_sfx_mtx_ready = 0;
static inline void sfx_mtx_init(void) {
    if (__builtin_expect(!__atomic_load_n(&s_sfx_mtx_ready, __ATOMIC_ACQUIRE), 0)) {
        if (__sync_bool_compare_and_swap(&s_sfx_mtx_ready, 0, 1)) {
            sceKernelCreateLwMutex(&s_sfx_mtx, "toa_sfx_mtx", SCE_KERNEL_MUTEX_ATTR_RECURSIVE, 0, NULL);
            __atomic_store_n(&s_sfx_mtx_ready, 2, __ATOMIC_RELEASE);
        } else {
            while (__atomic_load_n(&s_sfx_mtx_ready, __ATOMIC_ACQUIRE) != 2) {}
        }
    }
}
static inline void sfx_lock(void) { sfx_mtx_init(); sceKernelLockLwMutex(&s_sfx_mtx, 1, NULL); }
static inline void sfx_unlock(void) { sceKernelUnlockLwMutex(&s_sfx_mtx, 1); }
#else
static inline void sfx_lock(void) {}
static inline void sfx_unlock(void) {}
#endif

/* Standard PSX/PS2 SPU2 ADPCM filter coefficients (fixed point / 64) */
static const int32_t k_adpcm_f0[5] = { 0,  60, 115,  98, 122 };
static const int32_t k_adpcm_f1[5] = { 0,   0, -52, -55, -60 };

static inline uint16_t rd16(const uint8_t *p, uint32_t off) {
    return (uint16_t)p[off] | ((uint16_t)p[off + 1u] << 8);
}
static inline uint32_t rd32(const uint8_t *p, uint32_t off) {
    return (uint32_t)p[off] | ((uint32_t)p[off + 1u] << 8) |
           ((uint32_t)p[off + 2u] << 16) | ((uint32_t)p[off + 3u] << 24);
}

static void sfx_sync_guest_masks(void)
{
    if (!hle_ram) return;
    uint32_t m0 = 0u, m1 = 0u;
    for (int i = 0; i < SFX_MAX_VOICES; i++) {
        if (!s_voices[i].active) continue;
        uint32_t vid = s_voices[i].voice_id;
        if (vid < 29u) m0 |= (1u << (vid + 3u));
        if (vid < 16u) m1 |= (1u << (vid * 2u));
    }
    memcpy(hle_ram + SDM_VOICE_MASK0, &m0, 4);
    memcpy(hle_ram + SDM_VOICE_MASK1, &m1, 4);
}

static void sfx_decode_block(SfxVoice *v)
{
    if (!v->bd_base || v->cur_off + 16u > v->bd_sz) {
        v->eof = 1;
        memset(v->blk, 0, sizeof(v->blk));
        v->blk_pos = 0u;
        return;
    }
    const uint8_t *b = v->bd_base + v->cur_off;
    uint8_t shift  = b[0] & 0x0Fu;
    uint8_t filter = (b[0] >> 4) & 0x07u;
    uint8_t flags  = b[1];
    if (shift > 12u) shift = 9u;
    if (filter > 4u) filter = 0u;
    int32_t f0 = k_adpcm_f0[filter];
    int32_t f1 = k_adpcm_f1[filter];

    if (flags & 4u) {
        v->loop_off = v->cur_off;
    }

    int32_t s1 = v->s1, s2 = v->s2;
    for (int i = 0; i < 14; i++) {
        uint8_t byte = b[2 + i];
        int32_t n0 = (int16_t)((uint16_t)(byte & 0x0Fu) << 12) >> shift;
        int32_t p0 = n0 + ((s1 * f0 + s2 * f1 + 32) >> 6);
        if (p0 > 32767) p0 = 32767; else if (p0 < -32768) p0 = -32768;
        s2 = s1; s1 = p0;
        v->blk[2 * i] = (int16_t)p0;

        int32_t n1 = (int16_t)((uint16_t)(byte & 0xF0u) << 8) >> shift;
        int32_t p1 = n1 + ((s1 * f0 + s2 * f1 + 32) >> 6);
        if (p1 > 32767) p1 = 32767; else if (p1 < -32768) p1 = -32768;
        s2 = s1; s1 = p1;
        v->blk[2 * i + 1] = (int16_t)p1;
    }
    v->s1 = s1;
    v->s2 = s2;
    v->blk_pos = 0u;
    v->cur_off += 16u;

    if (flags & 1u) {
        if ((flags & 2u) && v->looping && v->loop_off + 16u <= v->bd_sz) {
            v->cur_off = v->loop_off;
        } else {
            v->eof = 1;
        }
    }
}

static inline int16_t sfx_next_sample(SfxVoice *v)
{
    if (v->blk_pos >= 28u) {
        if (v->eof) {
            v->active = 0;
            return 0;
        }
        sfx_decode_block(v);
    }
    return v->blk[v->blk_pos++];
}

/* Forward declarations for PFM/IECS Overworld MIDI BGM synth (defined below) */
static int  pfm_is_active(void);
static void pfm_mix(int32_t *acc_l, int32_t *acc_r, uint32_t n);
static void pfm_poll_guest(void);

int toa_sfx_has_active(void)
{
    if (pfm_is_active()) return 1;
    for (int i = 0; i < SFX_MAX_VOICES; i++) {
        if (s_voices[i].active) return 1;
    }
    return 0;
}

void toa_sfx_mix(int32_t *acc_l, int32_t *acc_r, uint32_t n)
{
    pfm_mix(acc_l, acc_r, n);
    if (s_master_vol == 0u) return;
    for (int vi = 0; vi < SFX_MAX_VOICES; vi++) {
        SfxVoice *v = &s_voices[vi];
        if (!v->active) continue;

        /* Ensure we have prev_s and curr_s ready for linear interpolation */
        if (!v->has_curr) {
            v->prev_s = sfx_next_sample(v);
            v->curr_s = v->active ? sfx_next_sample(v) : 0;
            v->has_curr = 1;
        }

        /* Compute base left/right gains (0..256 scale) */
        int32_t base_g = ((int32_t)v->vol * (int32_t)v->t_vol * (int32_t)s_master_vol) / (127 * 127);
        if (base_g > 127) base_g = 127;
        /* Boost slightly so SFX sits nicely against 48kHz BGM (127 -> 256) */
        base_g <<= 1;
        int32_t pan = (int32_t)v->pan; /* 0=left, 64=center, 127=right */
        int32_t gl = (pan <= 64) ? base_g : (base_g * (127 - pan)) / 63;
        int32_t gr = (pan >= 64) ? base_g : (base_g * pan) / 64;

        for (uint32_t i = 0; i < n && v->active; i++) {
            uint32_t f = v->frac & 0xFFFFu;
            int32_t s = ((int32_t)v->prev_s * (int32_t)(65536u - f) +
                         (int32_t)v->curr_s * (int32_t)f) >> 16;

            int32_t fl = gl, fr = gr;
            if (v->fading) {
                v->fade_gain -= v->fade_step;
                if (v->fade_gain <= 0) {
                    v->active = 0;
                    break;
                }
                fl = (fl * v->fade_gain) >> 15;
                fr = (fr * v->fade_gain) >> 15;
            }

            acc_l[i] += (s * fl) >> 8;
            acc_r[i] += (s * fr) >> 8;

            v->frac += v->step;
            while (v->frac >= 0x10000u && v->active) {
                v->frac -= 0x10000u;
                v->prev_s = v->curr_s;
                v->curr_s = sfx_next_sample(v);
            }
        }
    }
}

/* Core 2 post-mix entry point called by svc_audio_out feeder thread (n <= 256) */
void toa_sfx_mix_post(int16_t *stereo48, uint32_t n)
{
    if (!n || !toa_sfx_has_active()) return;
    int32_t acc_l[256], acc_r[256];
    uint32_t pos = 0u;
    sfx_lock();
    while (pos < n) {
        uint32_t k = n - pos;
        if (k > 256u) k = 256u;
        for (uint32_t i = 0; i < k; i++) {
            acc_l[i] = stereo48[2u * (pos + i)];
            acc_r[i] = stereo48[2u * (pos + i) + 1u];
        }
        toa_sfx_mix(acc_l, acc_r, k);
        for (uint32_t i = 0; i < k; i++) {
            int32_t l = acc_l[i], r = acc_r[i];
            if (l > 32767) l = 32767; else if (l < -32768) l = -32768;
            if (r > 32767) r = 32767; else if (r < -32768) r = -32768;
            stereo48[2u * (pos + i)] = (int16_t)l;
            stereo48[2u * (pos + i) + 1u] = (int16_t)r;
        }
        pos += k;
    }
    sfx_unlock();
}

static void sfx_stop_bank_voices(uint8_t slot_idx)
{
    for (int i = 0; i < SFX_MAX_VOICES; i++) {
        if (s_voices[i].active && s_voices[i].slot_idx == slot_idx) {
            s_voices[i].active = 0;
        }
    }
}

static void sfx_free_bank(int slot_idx)
{
    if (slot_idx < 0 || slot_idx >= SFX_MAX_SLOTS) return;
    sfx_lock();
    sfx_stop_bank_voices((uint8_t)slot_idx);
    uint8_t *old_data = s_banks[slot_idx].data;
    uint32_t *old_seq = s_banks[slot_idx].seq_ids_copy;
    memset(&s_banks[slot_idx], 0, sizeof(SfxBank));
    sfx_unlock();
    free(old_data);
    free(old_seq);
}

static void sfx_call_register_bank(R5900Ctx *c, int mode, uint32_t slot_idx, uint32_t id_arr_va, uint32_t count)
{
    uint64_t s_a0 = c->r[4].d[0], s_a1 = c->r[5].d[0], s_a2 = c->r[6].d[0], s_a3 = c->r[7].d[0];
    uint64_t s_v0 = c->r[2].d[0], s_ra = c->r[31].d[0];
    c->r[4].d[0] = (uint64_t)(int64_t)mode;
    c->r[5].d[0] = (uint64_t)slot_idx;
    c->r[6].d[0] = (uint64_t)id_arr_va;
    c->r[7].d[0] = (uint64_t)count;
    fn_002cfe20(c);
    c->r[4].d[0] = s_a0; c->r[5].d[0] = s_a1; c->r[6].d[0] = s_a2; c->r[7].d[0] = s_a3;
    c->r[2].d[0] = s_v0; c->r[31].d[0] = s_ra;
}

static void sfx_play_se(uint8_t voice_id, uint8_t mode, uint8_t vol, uint8_t pan,
                        uint8_t slot_idx, uint16_t seq_idx)
{
    if (slot_idx >= SFX_MAX_SLOTS || !s_banks[slot_idx].loaded) return;
    SfxBank *bk = &s_banks[slot_idx];
    const uint8_t *d = bk->data;
    if (!d || bk->vagi_abs == 0u || bk->bd_off == 0u) return;

    /* 1. Map seq_idx -> timbre_idx via iTSP */
    uint32_t timbre_idx = seq_idx;
    if (bk->itsp_off != 0u && bk->itsp_off + 16u + (seq_idx + 1u) * 4u <= bk->size) {
        uint32_t itsp_n = rd32(d, bk->itsp_off + 4u);
        if (seq_idx < itsp_n) {
            uint32_t eo = rd32(d, bk->itsp_off + 16u + seq_idx * 4u);
            if (eo != 0xFFFFFFFFu && bk->itsp_off + eo + 20u <= bk->size) {
                timbre_idx = rd16(d, bk->itsp_off + eo + 18u);
            }
        }
    }

    /* 2. Map timbre_idx -> vagi_idx + timbre vol/pan via IECSbteS (Setb) */
    uint32_t vagi_idx = timbre_idx;
    uint8_t  t_vol = 127u;
    if (bk->setb_timbre_abs != 0u && timbre_idx <= bk->setb_max_timbre) {
        uint32_t toff = bk->setb_timbre_abs + timbre_idx * 50u;
        if (toff + 50u <= bk->size) {
            vagi_idx = rd16(d, toff + 0u);
            uint8_t tv = d[toff + 3u];
            if (tv > 0u && tv <= 127u) t_vol = tv;
        }
    }

    /* 3. Map vagi_idx -> bd_offset + sample_rate via IECSigaV (Vagi) */
    if (vagi_idx > bk->vagi_max) return;
    if (bk->vagi_abs + 16u + (vagi_idx + 1u) * 4u > bk->size) return;
    uint32_t veo = rd32(d, bk->vagi_abs + 16u + vagi_idx * 4u);
    if (veo == 0xFFFFFFFFu || bk->vagi_abs + veo + 8u > bk->size) return;

    uint32_t vag_off = rd32(d, bk->vagi_abs + veo + 0u);
    uint16_t sr      = rd16(d, bk->vagi_abs + veo + 4u);
    if (sr < 4000u || sr > 96000u) sr = 22050u;
    if (vag_off + 16u > bk->bd_sz) return;

    /* 4. Allocate voice (reuse matching voice_id, or free slot, or steal slot 0) */
    sfx_lock();
    int pick = -1;
    for (int i = 0; i < SFX_MAX_VOICES; i++) {
        if (s_voices[i].active && s_voices[i].voice_id == voice_id) { pick = i; break; }
    }
    if (pick < 0) {
        for (int i = 0; i < SFX_MAX_VOICES; i++) {
            if (!s_voices[i].active) { pick = i; break; }
        }
    }
    if (pick < 0) pick = 0;

    SfxVoice *v = &s_voices[pick];
    memset(v, 0, sizeof(*v));
    v->active   = 1;
    v->voice_id = voice_id;
    v->slot_idx = slot_idx;
    v->seq_idx  = seq_idx;
    v->vol      = (vol <= 127u) ? vol : 127u;
    v->pan      = (pan <= 127u) ? pan : 64u;
    v->t_vol    = t_vol;
    v->looping  = (mode == 1u) ? 1u : 0u;
    v->bd_base  = d + bk->bd_off;
    v->bd_sz    = bk->bd_sz;
    v->cur_off  = vag_off;
    v->loop_off = vag_off;
    v->blk_pos  = 28u; /* force decode on first sample */
    v->step     = (uint32_t)(((uint64_t)sr << 16) / 48000ULL);
    if (v->step == 0u) v->step = 0x8000u;
    sfx_unlock();

    sfx_sync_guest_masks();

    if (s_play_log_cnt < 30u) {
        s_play_log_cnt++;
        LOG("SFX: PLAY #%u vid=%u mode=%u slot=%u seq=%u timb=%u vagi=%u sr=%u vol=%u pan=%u bd=0x%x\n",
            s_play_log_cnt, voice_id, mode, slot_idx, seq_idx, timbre_idx, vagi_idx, sr, v->vol, v->pan, vag_off);
    }

    /* Pump audio immediately if silent (no BGM driving rna_mix_pump) */
    hle_iop_audio_pump();
}

/* ============================================================================
 * Linker --wrap hooks
 * ============================================================================ */

/* 1. soundexec.on check at 0x00118a70 */
void __wrap_fn_0032bde0(R5900Ctx *c)
{
    uint32_t path_va = (uint32_t)c->r[5].d[0];
    int is_soundexec = 0;
    if (path_va >= 0x00100000u && path_va < 0x02000000u) {
        const char *p = (const char *)(hle_ram + path_va);
        if (strcmp(p, "soundexec.on") == 0) is_soundexec = 1;
    }
    __real_fn_0032bde0(c);
    if (is_soundexec && !s_soundexec_logged) {
        s_soundexec_logged = 1;
        s_soundexec_pending = 1;
        uint32_t ret = (uint32_t)c->r[2].d[0];
        LOG("SFX: soundexec.on check real_ret=%u -> forcing 2048\n", ret);
        if (ret == 0u) c->r[2].d[0] = 2048ull;
    }
}

/* 1b. Work around recompiler bug in fn_00118a00 (0x81085d18) storing 0 instead of 1 to -23764(gp) */
void __wrap_fn_0032bd80(R5900Ctx *c)
{
    __real_fn_0032bd80(c);
    if (s_soundexec_pending) {
        s_soundexec_pending = 0;
        uint32_t g_se_va = (uint32_t)c->r[28].d[0] - 23764u;
        if (g_se_va < 0x02000000u) {
            uint8_t prev = hle_ram[g_se_va];
            hle_ram[g_se_va] = 1u;
            LOG("SFX: forced g_se_enabled=1 at 0x%08x (was %u)\n", g_se_va, prev);
        }
    }
}

/* 2. CeiInit (0x002c4560) & CeiLib IOP trampolines (0x002c6120..0x002c61d0) */
void __wrap_fn_002c4560(R5900Ctx *c)
{
    LOG("SFX: CeiInit (HLE)\n");
    c->r[2].d[0] = 0;
}
void __wrap_fn_002c6120(R5900Ctx *c)
{
    /* SdmInit (0x002cedcc) registers its VBlank callback 0x002ced30 here. */
    s_sdm_gp = (uint32_t)c->r[28].d[0];
    s_sdm_ready = 1;
    LOG("SFX: SdmInit callback registered (gp=0x%08x)\n", s_sdm_gp);
    c->r[2].d[0] = 1;
}
void __wrap_fn_002c6130(R5900Ctx *c) { c->r[2].d[0] = 1; }
void __wrap_fn_002c6140(R5900Ctx *c) { c->r[2].d[0] = 0; }
void __wrap_fn_002c6170(R5900Ctx *c) { c->r[2].d[0] = 1; }
void __wrap_fn_002c6180(R5900Ctx *c)
{
    /* SdmInit init1 (0x002cf1b8) sends handshake ch=2, buf=0x00600200 and spins
     * waiting for the IOP reply at 0x00600240/0x00600250 to echo word 0 (= 1). */
    uint32_t ch     = (uint32_t)c->r[4].d[0];
    uint32_t src_va = (uint32_t)c->r[6].d[0] & 0x1FFFFFFFu;
    if (ch == 2u && src_va == 0x00600200u && hle_ram) {
        memcpy(hle_ram + 0x00600240u, hle_ram + 0x00600200u, 16);
        memcpy(hle_ram + 0x00600250u, hle_ram + 0x00600200u, 16);
    }
    c->r[2].d[0] = 1;
}
void __wrap_fn_002c6190(R5900Ctx *c) { c->r[2].d[0] = 1; }
void __wrap_fn_002c61a0(R5900Ctx *c) { c->r[2].d[0] = 1; }
void __wrap_fn_002c61b0(R5900Ctx *c) { c->r[2].d[0] = 1; }
void __wrap_fn_002c61c0(R5900Ctx *c) { c->r[2].d[0] = 1; }
void __wrap_fn_002c61d0(R5900Ctx *c) { c->r[2].d[0] = 1; }

/* 3. SdmLoadBank(uint8_t slot_1based, const void *ise2_ptr) at 0x002d08b0 */
void __wrap_fn_002d08b0(R5900Ctx *c)
{
    uint8_t  req_slot = (uint8_t)(c->r[4].d[0] & 0xFFu);
    uint32_t buf_va   = (uint32_t)c->r[5].d[0] & 0x1FFFFFFFu;
    if (buf_va == 0u || buf_va + 64u > 0x02000000u) {
        c->r[2].d[0] = 0;
        return;
    }
    const uint8_t *src = hle_ram + buf_va;
    if (memcmp(src, "iSE2", 4) != 0) {
        LOG("SFX: SdmLoadBank bad magic at 0x%08x\n", buf_va);
        c->r[2].d[0] = 0;
        return;
    }

    uint32_t total_sz = rd32(src, 4u);
    uint32_t bank_id  = rd32(src, 8u);
    uint32_t n_se     = rd32(src, 12u);
    uint32_t n_seq    = rd32(src, 16u);
    uint32_t se_off   = rd32(src, 20u);
    uint32_t seq_off  = rd32(src, 24u);
    uint32_t itsp_off = rd32(src, 28u);
    uint32_t hd_off   = rd32(src, 32u);
    uint32_t bd_off   = rd32(src, 36u);
    uint32_t bd_sz    = rd32(src, 48u);
    uint8_t  btype    = src[52u];

    if (total_sz < 64u || buf_va + total_sz > 0x02000000u || total_sz > 8u * 1024u * 1024u) {
        LOG("SFX: SdmLoadBank invalid size 0x%x\n", total_sz);
        c->r[2].d[0] = 0;
        return;
    }

    /* Choose slot_idx (0..6) matching original 0x002d08b0 logic */
    int slot_idx = -1;
    if (req_slot != 0u && req_slot <= SFX_MAX_SLOTS) {
        slot_idx = (int)req_slot - 1;
    } else {
        for (int i = 0; i < SFX_MAX_SLOTS; i++) {
            if (s_banks[i].loaded && s_banks[i].bank_type == btype) { slot_idx = i; break; }
        }
        if (slot_idx < 0) {
            for (int i = 0; i < SFX_MAX_SLOTS; i++) {
                if (!s_banks[i].loaded) { slot_idx = i; break; }
            }
        }
    }
    if (slot_idx < 0) {
        c->r[2].d[0] = 0;
        return;
    }

    /* Free previous bank in this slot */
    if (s_banks[slot_idx].loaded) {
        sfx_free_bank(slot_idx);
    }

    uint8_t *copy = (uint8_t *)malloc(total_sz);
    if (!copy) {
        c->r[2].d[0] = 0;
        return;
    }
    memcpy(copy, src, total_sz);

    SfxBank *bk = &s_banks[slot_idx];
    bk->loaded    = 1;
    bk->data      = copy;
    bk->size      = total_sz;
    bk->bank_id   = bank_id;
    bk->bank_type = btype;
    bk->n_se      = n_se;
    bk->n_seq     = n_seq;
    bk->se_off    = se_off;
    bk->seq_off   = seq_off;
    bk->itsp_off  = itsp_off;
    bk->hd_off    = hd_off;
    bk->bd_off    = bd_off;
    bk->bd_sz     = (bd_off + bd_sz <= total_sz) ? bd_sz : (bd_off < total_sz ? total_sz - bd_off : 0u);

    /* Parse IECS .HD (Vagi + Setb) */
    if (hd_off + 0x40u <= total_sz && memcmp(copy + hd_off, "IECS", 4) == 0) {
        uint32_t vagi_rel = rd32(copy, hd_off + 0x30u);
        uint32_t setb_rel = rd32(copy, hd_off + 0x34u);
        if (vagi_rel != 0xFFFFFFFFu && hd_off + vagi_rel + 16u <= total_sz) {
            bk->vagi_abs = hd_off + vagi_rel;
            bk->vagi_max = rd32(copy, bk->vagi_abs + 12u);
        }
        if (setb_rel != 0xFFFFFFFFu && hd_off + setb_rel + 0x24u <= total_sz) {
            bk->setb_abs = hd_off + setb_rel;
            uint32_t set0 = rd32(copy, bk->setb_abs + 0x10u);
            if (set0 != 0xFFFFFFFFu && bk->setb_abs + set0 + 0x10u <= total_sz) {
                bk->setb_max_timbre = rd16(copy, bk->setb_abs + set0 + 0x0Cu);
                bk->setb_timbre_abs = bk->setb_abs + set0 + 0x10u;
            }
        }
    }

    /* Update guest slot struct at 0x00608320 + slot_idx*36 so 0x002d0720/0x002d07a0 work natively */
    uint32_t gslot = SDM_SLOTS_GADDR + (uint32_t)slot_idx * 36u;
    rt_sb(c, gslot + 0u, (int8_t)((btype << 5) | 12u)); /* state 12 = READY */
    rt_sb(c, gslot + 1u, (int8_t)slot_idx);
    rt_sh(c, gslot + 4u, (int16_t)bank_id);
    rt_sh(c, gslot + 8u, (int16_t)n_se);
    rt_sh(c, gslot + 10u, (int16_t)n_seq);
    rt_sw(c, gslot + 12u, buf_va);
    rt_sw(c, gslot + 32u, buf_va + seq_off);

    /* Register all seq_ids in guest g_se_tbl (-22196(gp)) via game's own 0x002cfe20(1, slot_idx, seq_arr, n_seq) */
    if (n_seq > 0u && seq_off + n_seq * 4u <= total_sz) {
        sfx_call_register_bank(c, 1, (uint32_t)slot_idx, buf_va + seq_off, n_seq);
    }

    LOG("SFX: LOAD slot=%d id=%u type=%u sz=0x%x n_se=%u n_seq=%u vagi=%u timb=%u\n",
        slot_idx + 1, bank_id, btype, total_sz, n_se, n_seq, bk->vagi_max + 1u, bk->setb_max_timbre + 1u);

    c->r[2].d[0] = (uint64_t)(slot_idx + 1);
}

/* 4. SdmUnloadSlot(uint8_t slot_1based) at 0x002d0830 */
void __wrap_fn_002d0830(R5900Ctx *c)
{
    uint8_t req_slot = (uint8_t)(c->r[4].d[0] & 0xFFu);
    if (req_slot >= 1u && req_slot <= SFX_MAX_SLOTS) {
        int slot_idx = (int)req_slot - 1;
        sfx_free_bank(slot_idx);
        uint32_t gslot = SDM_SLOTS_GADDR + (uint32_t)slot_idx * 36u;
        rt_sb(c, gslot + 0u, 0);
        rt_sh(c, gslot + 4u, -1);
        LOG("SFX: UNLOAD slot=%u\n", req_slot);
    }
    c->r[2].d[0] = 0;
}

static void sfx_dispatch_cmd(uint16_t cmd, const uint8_t *p)
{
    switch (cmd) {
    case 3: { /* Play SE */
        uint8_t  vid  = p[0];
        uint8_t  mode = p[1];
        uint8_t  vol  = p[2];
        uint8_t  pan  = p[3];
        uint8_t  slot = p[5];
        uint16_t seq  = rd16(p, 6u);
        sfx_play_se(vid, mode, vol, pan, slot, seq);
        break;
    }
    case 5: { /* Stop SE */
        uint8_t vid = p[0];
        sfx_lock();
        for (int i = 0; i < SFX_MAX_VOICES; i++) {
            if (s_voices[i].active && s_voices[i].voice_id == vid) {
                s_voices[i].active = 0;
            }
        }
        sfx_unlock();
        sfx_sync_guest_masks();
        break;
    }
    case 6: { /* Fade/Stop SE */
        uint8_t vid = p[0];
        sfx_lock();
        for (int i = 0; i < SFX_MAX_VOICES; i++) {
            if (s_voices[i].active && s_voices[i].voice_id == vid) {
                s_voices[i].fading = 1;
                s_voices[i].fade_gain = 32768;
                s_voices[i].fade_step = 4; /* ~170ms smooth fade at 48kHz */
            }
        }
        sfx_unlock();
        break;
    }
    case 7: { /* Set Vol */
        uint8_t vid = p[0];
        uint8_t vol = p[2];
        sfx_lock();
        for (int i = 0; i < SFX_MAX_VOICES; i++) {
            if (s_voices[i].active && s_voices[i].voice_id == vid) {
                s_voices[i].vol = (vol <= 127u) ? vol : 127u;
            }
        }
        sfx_unlock();
        break;
    }
    case 8: { /* Set Pan */
        uint8_t vid = p[0];
        uint8_t pan = p[3];
        sfx_lock();
        for (int i = 0; i < SFX_MAX_VOICES; i++) {
            if (s_voices[i].active && s_voices[i].voice_id == vid) {
                s_voices[i].pan = (pan <= 127u) ? pan : 64u;
            }
        }
        sfx_unlock();
        break;
    }
    case 9: { /* Set Master Vol */
        uint8_t mv = p[2];
        sfx_lock();
        s_master_vol = (mv <= 127u) ? mv : 127u;
        sfx_unlock();
        LOG("SFX: MASTER_VOL=%u\n", s_master_vol);
        break;
    }
    default:
        if (s_unk_cmd_log_cnt < 15u) {
            s_unk_cmd_log_cnt++;
            LOG("SFX: CMD %u p=[%02x %02x %02x %02x %02x %02x %02x %02x]\n",
                cmd, p[0], p[1], p[2], p[3], p[4], p[5], p[6], p[7]);
        }
        break;
    }
}

static int sfx_semas_free(void)
{
    static const uint32_t k_offs[4] = { 22232u, 22216u, 22128u, 22124u };
    for (int i = 0; i < 4; i++) {
        uint32_t va = s_sdm_gp - k_offs[i];
        if (va < 0x00100000u || va + 4u > 0x02000000u) continue;
        int32_t sid = (int32_t)rd32(hle_ram, va);
        if (sid > 0 && sid < HLE_MAX_SEMAS && hle_semas[sid].used && hle_semas[sid].count <= 0) {
            return 0;
        }
    }
    return 1;
}

/* Drain SdmLib's pending request list (fn_002d1b50) and 64-entry SdmSendCmd queue */
void toa_sfx_tick(void)
{
    if (!hle_ram) return;
    if (s_sdm_ready && s_sdm_gp >= 0x00100000u) {
        /* Advance CeiGetTick (0x002c6100 -> 0x002c4360) 64-bit counter by 4 per VBlank */
        uint32_t tva = s_sdm_gp - 22556u;
        if (tva + 8u <= 0x02000000u) {
            uint32_t lo = rd32(hle_ram, tva);
            uint32_t hi = rd32(hle_ram, tva + 4u);
            lo += 4u;
            if (lo < 4u) hi++;
            memcpy(hle_ram + tva, &lo, 4);
            memcpy(hle_ram + tva + 4u, &hi, 4);
        }
        /* Handle PFM overworld MIDI BGM requests & keep 0x0060ce40 >= 9 (READY/PLAYING) */
        pfm_poll_guest();
        /* Run SdmLib's EE request-list processor (0x002d1b50) when safe */
        if (!s_in_tick && !hle_in_intr && sfx_semas_free()) {
            s_in_tick = 1;
            R5900Ctx sc;
            memset(&sc, 0, sizeof(sc));
            sc.ram = hle_ram;
            sc.ram_mask = HLE_RAM_SIZE - 1u;
            sc.r[28].d[0] = (uint64_t)(int64_t)(int32_t)s_sdm_gp;
            sc.r[29].d[0] = (uint64_t)(HLE_INTR_STACK_TOP - 0x4000u);
            fn_002d1b50(&sc);
            s_in_tick = 0;
        }
    }
    uint32_t q_cnt = rd32(hle_ram, SDM_Q_CNT_GADDR);
    if (q_cnt > 0u) {
        uint32_t q_base = rd32(hle_ram, SDM_Q_BASE_GADDR) & 0x1FFFFFFFu;
        if (q_cnt > 64u) q_cnt = 64u;
        if (q_base >= 0x00100000u && q_base + q_cnt * 16u <= 0x02000000u) {
            for (uint32_t i = 0; i < q_cnt; i++) {
                uint32_t e = q_base + i * 16u;
                uint16_t cmd = rd16(hle_ram, e);
                sfx_dispatch_cmd(cmd, hle_ram + e + 4u);
            }
        }
        uint32_t zero = 0u;
        memcpy(hle_ram + SDM_Q_CNT_GADDR, &zero, 4);
    }
    sfx_sync_guest_masks();
    hle_iop_audio_pump();
}

/* 5. SdmSendCmd(uint16_t cmd, const void *payload, uint16_t extra) at 0x002cee10 */
void __wrap_fn_002cee10(R5900Ctx *c)
{
    uint16_t cmd    = (uint16_t)(c->r[4].d[0] & 0xFFFFu);
    uint32_t pay_va = (uint32_t)c->r[5].d[0] & 0x1FFFFFFFu;
    if (pay_va == 0u || pay_va + 16u > 0x02000000u) {
        c->r[2].d[0] = 1;
        return;
    }
    sfx_dispatch_cmd(cmd, hle_ram + pay_va);
    c->r[2].d[0] = 1; /* SdmSendCmd returns 1 on success */
}

/* ============================================================================
 * Sony PS2 IECS (.HD / .BD + .SQ) Overworld MIDI BGM Synthesizer (PFM HLE)
 *
 * Reads authentic overworld banks (MD00..MD02) and sequences (MD00..MD06)
 * directly from TO7BGM.CVM via hle_disc_open / hle_disc_read_fd.
 * Monitors PFM EE state struct at 0x0060ce40 (PfmLoad / PfmSetVol / PfmStop).
 * ============================================================================ */

#define PFM_MAX_VOICES    32
#define PFM_CTRL_GADDR    0x0060CE40u
#define PFM_CVM_HDR_OFF   0x1800ULL

typedef struct {
    uint32_t hd_lba, hd_sz;
    uint32_t bd_lba, bd_sz;
} PfmBankAsset;

typedef struct {
    uint32_t sq_lba, sq_sz;
} PfmSongAsset;

static const PfmBankAsset k_pfm_banks[3] = {
    { 246530u, 3424u, 246118u, 842272u }, /* MD00: Outer Lands / Qliphoth / Act 3 / Endgame */
    { 246698u, 1808u, 246537u, 328720u }, /* MD01: Ship / Tartarus */
    { 247108u, 3392u, 246708u, 817264u }, /* MD02: Airship / Albiore */
};

static const PfmSongAsset k_pfm_songs[7] = {
    { 246532u,  9008u }, /* MD00.SQ: Outer Lands on foot */
    { 246699u, 16704u }, /* MD01.SQ: Ship / Tartarus */
    { 247110u, 11424u }, /* MD02.SQ: Qliphoth on foot */
    { 247116u, 16560u }, /* MD03.SQ: Airship / Albiore */
    {      0u,     0u }, /* (unused) */
    { 247125u,  3440u }, /* MD05.SQ: Overworld Act 3 */
    { 247127u, 20448u }, /* MD06.SQ: Overworld Endgame */
};

typedef struct {
    uint8_t  prog;
    uint8_t  vol;        /* CC 7 (0..127) */
    uint8_t  expr;       /* CC 11 (0..127) */
    uint8_t  pan;        /* CC 10 (0..127, 64=center) */
    uint8_t  sustain;    /* CC 64 (>=64 = held) */
    uint8_t  rpn_msb;
    uint8_t  rpn_lsb;
    uint8_t  bend_range; /* semitones, default 2 */
    int16_t  bend;       /* -8192..+8191 */
} PfmChan;

typedef struct {
    int      active;
    uint8_t  ch;
    uint8_t  note;
    uint8_t  vel;
    uint8_t  releasing;
    uint8_t  sustain_held;
    uint8_t  looping;
    uint32_t age;
    /* Instrument parameters */
    uint16_t vag_sr;
    int16_t  base_note_semi;  /* base_note - prog_transpose */
    int16_t  detune_cents;    /* prog_detune + smpl_detune */
    float    base_gain;       /* vel * prog_vol * split_vol * smpl_vol */
    uint8_t  inst_pan;        /* combined prog/split/smpl pan (0..127) */
    /* Envelope (0..1), stepped once per 64-sample chunk (1.33ms) */
    uint8_t  env_stage;       /* 0=atk, 1=dec, 2=sus, 3=rel */
    float    env;
    float    atk_inc;
    float    dec_mul;
    float    sus_lvl;
    float    rel_mul;
    /* ADPCM decoder state */
    const uint8_t *bd_base;
    uint32_t bd_sz;
    uint32_t cur_off;
    uint32_t loop_off;
    int32_t  s1, s2;
    int16_t  blk[28];
    uint32_t blk_pos;
    int      eof;
    /* Resampler (16.16 fixed point) */
    uint32_t step;
    uint32_t frac;
    int16_t  prev_s;
    int16_t  curr_s;
    int      has_curr;
} PfmVoice;

static struct {
    volatile int loading;
    int      playing;
    int      paused;
    int      pause_when_silent;
    int      cvm_fd;
    int      bank_idx;
    int      song_idx;
    uint32_t track_id;
    /* Bank data (.HD + .BD) */
    uint8_t *hd;
    uint32_t hd_sz;
    uint8_t *bd;
    uint32_t bd_sz;
    uint32_t prog_abs, prog_max;
    uint32_t sset_abs, sset_max;
    uint32_t smpl_abs, smpl_max;
    uint32_t vagi_abs, vagi_max;
    /* Sequence data (.SQ) */
    uint8_t *sq;
    uint32_t sq_sz;
    uint32_t seq_start;
    uint32_t seq_pos;
    uint32_t loop_pos;
    uint8_t  loop_status;
    uint8_t  loop_need_delta;
    uint8_t  status;
    uint8_t  need_delta;
    uint16_t division;
    uint32_t tempo_us;
    double   samples_per_tick;
    double   sample_acc;
    uint32_t wait_ticks;
    /* Volume & fade */
    uint8_t  track_vol;  /* from BBSS6VVV (0..127) */
    float    cur_vol;    /* 0..1 */
    float    tgt_vol;    /* 0..1 */
    float    vol_step;   /* per sample */
    /* Channels & Voices */
    uint32_t voice_age;
    PfmChan  ch[16];
    PfmVoice voices[PFM_MAX_VOICES];
} s_pfm = { .cvm_fd = -1, .bank_idx = -1, .song_idx = -1 };

static int pfm_is_active(void)
{
    return s_pfm.playing && !s_pfm.loading && !s_pfm.paused;
}

static void pfm_update_tempo(uint32_t tempo_us)
{
    if (tempo_us < 10000u) tempo_us = 500000u;
    s_pfm.tempo_us = tempo_us;
    uint32_t div = s_pfm.division ? s_pfm.division : 480u;
    s_pfm.samples_per_tick = ((double)tempo_us * 48000.0) / (1000000.0 * (double)div);
    if (s_pfm.samples_per_tick < 0.1) s_pfm.samples_per_tick = 50.0;
}

static void pfm_reset_channels(void)
{
    for (int i = 0; i < 16; i++) {
        s_pfm.ch[i].prog = 0;
        s_pfm.ch[i].vol = 100;
        s_pfm.ch[i].expr = 127;
        s_pfm.ch[i].pan = 64;
        s_pfm.ch[i].sustain = 0;
        s_pfm.ch[i].rpn_msb = 127;
        s_pfm.ch[i].rpn_lsb = 127;
        s_pfm.ch[i].bend_range = 2;
        s_pfm.ch[i].bend = 0;
    }
    memset(s_pfm.voices, 0, sizeof(s_pfm.voices));
    s_pfm.voice_age = 0;
}

static uint32_t pfm_calc_step(const PfmVoice *v)
{
    const PfmChan *ch = &s_pfm.ch[v->ch & 15u];
    float bend_semi = ((float)ch->bend / 8192.0f) * (float)ch->bend_range;
    float semi = (float)((int)v->note - (int)v->base_note_semi)
               + ((float)v->detune_cents * 0.01f)
               + bend_semi;
    if (semi < -60.0f) semi = -60.0f;
    if (semi >  60.0f) semi =  60.0f;
    float rate = (float)v->vag_sr * powf(2.0f, semi / 12.0f);
    uint32_t st = (uint32_t)(rate * (65536.0f / 48000.0f));
    return st ? st : 1u;
}

static void pfm_decode_block(PfmVoice *v)
{
    if (!v->bd_base || v->cur_off + 16u > v->bd_sz) {
        v->eof = 1;
        memset(v->blk, 0, sizeof(v->blk));
        v->blk_pos = 0u;
        return;
    }
    const uint8_t *b = v->bd_base + v->cur_off;
    uint8_t shift  = b[0] & 0x0Fu;
    uint8_t filter = (b[0] >> 4) & 0x07u;
    uint8_t flags  = b[1];
    if (shift > 12u) shift = 9u;
    if (filter > 4u) filter = 0u;
    int32_t f0 = k_adpcm_f0[filter];
    int32_t f1 = k_adpcm_f1[filter];

    if (flags & 4u) {
        v->loop_off = v->cur_off;
    }

    int32_t s1 = v->s1, s2 = v->s2;
    for (int i = 0; i < 14; i++) {
        uint8_t byte = b[2 + i];
        int32_t n0 = (int16_t)((uint16_t)(byte & 0x0Fu) << 12) >> shift;
        int32_t p0 = n0 + ((s1 * f0 + s2 * f1 + 32) >> 6);
        if (p0 > 32767) p0 = 32767; else if (p0 < -32768) p0 = -32768;
        s2 = s1; s1 = p0;
        v->blk[2 * i] = (int16_t)p0;

        int32_t n1 = (int16_t)((uint16_t)(byte & 0xF0u) << 8) >> shift;
        int32_t p1 = n1 + ((s1 * f0 + s2 * f1 + 32) >> 6);
        if (p1 > 32767) p1 = 32767; else if (p1 < -32768) p1 = -32768;
        s2 = s1; s1 = p1;
        v->blk[2 * i + 1] = (int16_t)p1;
    }
    v->s1 = s1;
    v->s2 = s2;
    v->blk_pos = 0u;
    v->cur_off += 16u;

    if (flags & 1u) {
        if (((flags & 2u) || v->looping) && v->loop_off + 16u <= v->bd_sz) {
            v->cur_off = v->loop_off;
        } else {
            v->eof = 1;
        }
    }
}

static inline int16_t pfm_next_sample(PfmVoice *v)
{
    if (v->blk_pos >= 28u) {
        if (v->eof) {
            v->active = 0;
            return 0;
        }
        pfm_decode_block(v);
    }
    return v->blk[v->blk_pos++];
}

static int pfm_alloc_voice(void)
{
    for (int i = 0; i < PFM_MAX_VOICES; i++) {
        if (!s_pfm.voices[i].active) return i;
    }
    /* Steal quietest releasing voice first, else oldest active voice */
    int pick = 0;
    int found_rel = 0;
    float min_env = 1e9f;
    uint32_t min_age = 0xFFFFFFFFu;
    for (int i = 0; i < PFM_MAX_VOICES; i++) {
        if (s_pfm.voices[i].releasing) {
            if (!found_rel || s_pfm.voices[i].env < min_env) {
                found_rel = 1;
                min_env = s_pfm.voices[i].env;
                pick = i;
            }
        } else if (!found_rel && s_pfm.voices[i].age < min_age) {
            min_age = s_pfm.voices[i].age;
            pick = i;
        }
    }
    return pick;
}

static void pfm_note_off(uint8_t ch, uint8_t note)
{
    int held = (s_pfm.ch[ch & 15u].sustain >= 64u);
    for (int i = 0; i < PFM_MAX_VOICES; i++) {
        PfmVoice *v = &s_pfm.voices[i];
        if (v->active && v->ch == ch && v->note == note && !v->releasing) {
            if (held) {
                v->sustain_held = 1;
            } else {
                v->releasing = 1;
                v->env_stage = 3;
            }
        }
    }
}

static void pfm_note_on(uint8_t ch, uint8_t note, uint8_t vel)
{
    if (vel == 0u) {
        pfm_note_off(ch, note);
        return;
    }
    if (!s_pfm.hd || !s_pfm.bd || s_pfm.prog_abs == 0u) return;

    const uint8_t *hd = s_pfm.hd;
    uint32_t hsz = s_pfm.hd_sz;
    uint8_t prog = s_pfm.ch[ch & 15u].prog;
    if (prog > s_pfm.prog_max) return;
    if (s_pfm.prog_abs + 16u + (prog + 1u) * 4u > hsz) return;
    uint32_t po = rd32(hd, s_pfm.prog_abs + 16u + prog * 4u);
    if (po == 0xFFFFFFFFu) return;
    uint32_t p_abs = s_pfm.prog_abs + po;
    if (p_abs + 16u > hsz) return;

    uint32_t split_rel = rd32(hd, p_abs + 0u);
    uint8_t  n_split   = hd[p_abs + 4u];
    uint8_t  split_sz  = hd[p_abs + 5u];
    uint8_t  prog_vol  = hd[p_abs + 6u];
    uint8_t  prog_pan  = hd[p_abs + 7u];
    int8_t   prog_tr   = (int8_t)hd[p_abs + 8u];
    int8_t   prog_det  = (int8_t)hd[p_abs + 9u];
    if (split_sz < 18u) split_sz = 20u;
    if (prog_vol > 127u) prog_vol = 127u;

    for (uint32_t si = 0; si < n_split; si++) {
        uint32_t sb_abs = p_abs + split_rel + si * split_sz;
        if (sb_abs + 18u > hsz) break;
        uint16_t sset_idx = rd16(hd, sb_abs + 0u);
        uint8_t  r_lo     = hd[sb_abs + 2u];
        uint8_t  r_hi     = hd[sb_abs + 4u];
        uint8_t  sp_vol   = hd[sb_abs + 16u];
        uint8_t  sp_pan   = hd[sb_abs + 17u];
        if (note < r_lo || note > r_hi) continue;
        if (sp_vol > 127u) sp_vol = 127u;

        /* Lookup SampleSet -> Sample(s) */
        if (sset_idx > s_pfm.sset_max || s_pfm.sset_abs + 16u + (sset_idx + 1u) * 4u > hsz) continue;
        uint32_t sso = rd32(hd, s_pfm.sset_abs + 16u + sset_idx * 4u);
        if (sso == 0xFFFFFFFFu) continue;
        uint32_t ss_abs = s_pfm.sset_abs + sso;
        if (ss_abs + 6u > hsz) continue;
        uint8_t n_smpl = hd[ss_abs + 3u];

        for (uint32_t ki = 0; ki < n_smpl; ki++) {
            if (ss_abs + 4u + (ki + 1u) * 2u > hsz) break;
            uint16_t smpl_idx = rd16(hd, ss_abs + 4u + ki * 2u);
            if (smpl_idx > s_pfm.smpl_max || s_pfm.smpl_abs + 16u + (smpl_idx + 1u) * 4u > hsz) continue;
            uint32_t smo = rd32(hd, s_pfm.smpl_abs + 16u + smpl_idx * 4u);
            if (smo == 0xFFFFFFFFu) continue;
            uint32_t sm_abs = s_pfm.smpl_abs + smo;
            if (sm_abs + 22u > hsz) continue;

            uint16_t vag_idx  = rd16(hd, sm_abs + 0u);
            uint8_t  v_lo     = hd[sm_abs + 2u];
            uint8_t  v_hi     = hd[sm_abs + 4u];
            if (vel < v_lo || vel > v_hi) continue;

            uint8_t  base_note = hd[sm_abs + 11u];
            int8_t   sm_det    = (int8_t)hd[sm_abs + 12u];
            uint8_t  sm_pan    = hd[sm_abs + 13u];
            uint8_t  sm_vol    = hd[sm_abs + 16u];
            uint16_t adsr1     = rd16(hd, sm_abs + 18u);
            uint16_t adsr2     = rd16(hd, sm_abs + 20u);
            if (sm_vol > 127u) sm_vol = 127u;

            /* Lookup VagiInfo -> .BD offset + sample rate + loop flag */
            if (vag_idx > s_pfm.vagi_max || s_pfm.vagi_abs + 16u + (vag_idx + 1u) * 4u > hsz) continue;
            uint32_t vo = rd32(hd, s_pfm.vagi_abs + 16u + vag_idx * 4u);
            if (vo == 0xFFFFFFFFu) continue;
            uint32_t v_abs = s_pfm.vagi_abs + vo;
            if (v_abs + 8u > hsz) continue;

            uint32_t vag_off = rd32(hd, v_abs + 0u);
            uint16_t vag_sr  = rd16(hd, v_abs + 4u);
            uint8_t  vag_att = hd[v_abs + 6u];
            if (vag_sr < 4000u || vag_sr > 96000u) vag_sr = 44100u;
            if (vag_off + 16u > s_pfm.bd_sz) continue;

            int vi = pfm_alloc_voice();
            PfmVoice *v = &s_pfm.voices[vi];
            memset(v, 0, sizeof(*v));
            v->active = 1;
            v->ch = ch & 15u;
            v->note = note;
            v->vel = vel;
            v->looping = (vag_att & 1u) ? 1u : 0u;
            v->age = ++s_pfm.voice_age;
            v->vag_sr = vag_sr;
            v->base_note_semi = (int16_t)base_note - (int16_t)prog_tr;
            v->detune_cents = (int16_t)prog_det + (int16_t)sm_det;

            /* Combine velocities & volumes (normalized 0..1) */
            float gv = ((float)vel / 127.0f);
            float gp = ((float)prog_vol / 127.0f);
            float gs = ((float)sp_vol / 127.0f);
            float gm = ((float)sm_vol / 127.0f);
            v->base_gain = gv * gp * gs * gm;

            /* Combine stereo pan (split_pan carries stereo L/R pairs 0 / 127) */
            int pan = 64 + ((int)prog_pan - 64) + ((int)sp_pan - 64) + ((int)sm_pan - 64);
            if (pan < 0) pan = 0; else if (pan > 127) pan = 127;
            v->inst_pan = (uint8_t)pan;

            /* PS2 SPU2 ADSR envelope parameters */
            uint32_t ar = (adsr1 >> 8) & 0x7Fu;
            uint32_t dr = (adsr1 >> 4) & 0x0Fu;
            uint32_t sl = (adsr1 & 0x0Fu);
            uint32_t rr = (adsr2 & 0x1Fu);
            v->sus_lvl = (float)(sl + 1u) / 16.0f;
            if (ar <= 4u) {
                v->env = 1.0f;
                v->env_stage = 1; /* straight to decay */
                v->atk_inc = 1.0f;
            } else {
                float atk_sec = 0.001f * powf(2.0f, (float)(ar - 4u) * 0.125f);
                if (atk_sec > 2.0f) atk_sec = 2.0f;
                v->env = 0.0f;
                v->env_stage = 0;
                v->atk_inc = 64.0f / (48000.0f * atk_sec);
            }
            float dec_sec = 0.02f * powf(2.0f, (float)dr * 0.35f);
            v->dec_mul = powf(0.05f, 64.0f / (48000.0f * dec_sec));
            float rel_sec = 0.015f * powf(2.0f, (float)rr * 0.25f);
            v->rel_mul = powf(0.001f, 64.0f / (48000.0f * rel_sec));

            v->bd_base  = s_pfm.bd;
            v->bd_sz    = s_pfm.bd_sz;
            v->cur_off  = vag_off;
            v->loop_off = vag_off;
            v->blk_pos  = 28u;
            v->step     = pfm_calc_step(v);
        }
    }
}

static uint32_t pfm_read_vlq(void)
{
    uint32_t val = 0u;
    for (int i = 0; i < 4 && s_pfm.seq_pos < s_pfm.sq_sz; i++) {
        uint8_t b = s_pfm.sq[s_pfm.seq_pos++];
        val = (val << 7) | (uint32_t)(b & 0x7Fu);
        if ((b & 0x80u) == 0u) break;
    }
    return val;
}

static void pfm_loop_rewind(void)
{
    if (s_pfm.loop_pos >= s_pfm.seq_start && s_pfm.loop_pos < s_pfm.sq_sz) {
        s_pfm.seq_pos = s_pfm.loop_pos;
        s_pfm.status = s_pfm.loop_status;
        s_pfm.need_delta = s_pfm.loop_need_delta;
    } else {
        s_pfm.seq_pos = s_pfm.seq_start;
        s_pfm.status = 0u;
        s_pfm.need_delta = 1u;
    }
    s_pfm.wait_ticks = 0u;
}

static void pfm_step_sequencer(uint32_t n_samples)
{
    if (!s_pfm.sq || s_pfm.sq_sz == 0u) return;
    s_pfm.sample_acc += (double)n_samples;
    uint32_t ticks = 0u;
    if (s_pfm.samples_per_tick > 0.0) {
        ticks = (uint32_t)(s_pfm.sample_acc / s_pfm.samples_per_tick);
        s_pfm.sample_acc -= (double)ticks * s_pfm.samples_per_tick;
    }

    int guard = 0;
    while (guard++ < 512) {
        if (s_pfm.wait_ticks > 0u) {
            if (ticks < s_pfm.wait_ticks) {
                s_pfm.wait_ticks -= ticks;
                break;
            }
            ticks -= s_pfm.wait_ticks;
            s_pfm.wait_ticks = 0u;
        }
        if (s_pfm.need_delta) {
            s_pfm.need_delta = 0u;
            uint32_t d = pfm_read_vlq();
            if (d > 0u) {
                s_pfm.wait_ticks = d;
                continue;
            }
        }
        if (s_pfm.seq_pos >= s_pfm.sq_sz) {
            pfm_loop_rewind();
            break;
        }
        uint8_t c = s_pfm.sq[s_pfm.seq_pos];
        if (c == 0xFFu) {
            s_pfm.seq_pos++;
            if (s_pfm.seq_pos >= s_pfm.sq_sz) { pfm_loop_rewind(); break; }
            uint8_t mtype = s_pfm.sq[s_pfm.seq_pos++];
            uint32_t mlen = pfm_read_vlq();
            if (mtype == 0x2Fu) {
                pfm_loop_rewind();
                break;
            } else if (mtype == 0x51u && mlen == 3u && s_pfm.seq_pos + 3u <= s_pfm.sq_sz) {
                uint32_t us = ((uint32_t)s_pfm.sq[s_pfm.seq_pos] << 16)
                            | ((uint32_t)s_pfm.sq[s_pfm.seq_pos + 1u] << 8)
                            | ((uint32_t)s_pfm.sq[s_pfm.seq_pos + 2u]);
                pfm_update_tempo(us);
            }
            s_pfm.seq_pos += mlen;
            s_pfm.need_delta = 1u;
            continue;
        }
        if (c >= 0x80u) {
            s_pfm.status = c;
            s_pfm.seq_pos++;
        }
        uint8_t hi = s_pfm.status & 0xF0u;
        uint8_t ch = s_pfm.status & 0x0Fu;
        if (hi == 0x80u || hi == 0xC0u || hi == 0xD0u) {
            /* Sony PS2 modmidi: 0x8n (Note Off) has ONLY 1 data byte! */
            if (s_pfm.seq_pos >= s_pfm.sq_sz) { pfm_loop_rewind(); break; }
            uint8_t raw1 = s_pfm.sq[s_pfm.seq_pos++];
            uint8_t d1 = raw1 & 0x7Fu;
            s_pfm.need_delta = ((raw1 & 0x80u) == 0u) ? 1u : 0u;
            if (hi == 0x80u) {
                pfm_note_off(ch, d1);
            } else if (hi == 0xC0u) {
                s_pfm.ch[ch].prog = d1;
            }
        } else {
            if (s_pfm.seq_pos + 2u > s_pfm.sq_sz) { pfm_loop_rewind(); break; }
            uint8_t d1   = s_pfm.sq[s_pfm.seq_pos++] & 0x7Fu;
            uint8_t raw2 = s_pfm.sq[s_pfm.seq_pos++];
            uint8_t d2   = raw2 & 0x7Fu;
            s_pfm.need_delta = ((raw2 & 0x80u) == 0u) ? 1u : 0u;

            if (hi == 0x90u) {
                pfm_note_on(ch, d1, d2);
            } else if (hi == 0xB0u) {
                switch (d1) {
                case 7:   s_pfm.ch[ch].vol = d2; break;
                case 10:  s_pfm.ch[ch].pan = d2; break;
                case 11:  s_pfm.ch[ch].expr = d2; break;
                case 64:
                    s_pfm.ch[ch].sustain = d2;
                    if (d2 < 64u) {
                        for (int i = 0; i < PFM_MAX_VOICES; i++) {
                            if (s_pfm.voices[i].active && s_pfm.voices[i].ch == ch && s_pfm.voices[i].sustain_held) {
                                s_pfm.voices[i].sustain_held = 0;
                                s_pfm.voices[i].releasing = 1;
                                s_pfm.voices[i].env_stage = 3;
                            }
                        }
                    }
                    break;
                case 99: /* Sony PS2 modmidi loop markers: 0=loop start, 1=loop end */
                    if (d2 == 0u) {
                        s_pfm.loop_pos = s_pfm.seq_pos;
                        s_pfm.loop_status = s_pfm.status;
                        s_pfm.loop_need_delta = s_pfm.need_delta;
                    } else if (d2 == 1u) {
                        pfm_loop_rewind();
                    }
                    break;
                case 100: s_pfm.ch[ch].rpn_lsb = d2; break;
                case 101: s_pfm.ch[ch].rpn_msb = d2; break;
                case 6:
                    if (s_pfm.ch[ch].rpn_msb == 0u && s_pfm.ch[ch].rpn_lsb == 0u && d2 > 0u && d2 <= 24u) {
                        s_pfm.ch[ch].bend_range = d2;
                    }
                    break;
                case 120:
                case 123:
                    for (int i = 0; i < PFM_MAX_VOICES; i++) {
                        if (s_pfm.voices[i].active && s_pfm.voices[i].ch == ch) {
                            s_pfm.voices[i].releasing = 1;
                            s_pfm.voices[i].env_stage = 3;
                        }
                    }
                    break;
                default: break;
                }
            } else if (hi == 0xE0u) {
                s_pfm.ch[ch].bend = (int16_t)(((int)d1 | ((int)d2 << 7)) - 8192);
                for (int i = 0; i < PFM_MAX_VOICES; i++) {
                    if (s_pfm.voices[i].active && s_pfm.voices[i].ch == ch) {
                        s_pfm.voices[i].step = pfm_calc_step(&s_pfm.voices[i]);
                    }
                }
            }
        }
    }
}

static void pfm_mix(int32_t *acc_l, int32_t *acc_r, uint32_t n)
{
    if (!s_pfm.playing || s_pfm.loading || s_pfm.paused) return;

    uint32_t done = 0u;
    while (done < n) {
        uint32_t chunk = n - done;
        if (chunk > 64u) chunk = 64u;

        pfm_step_sequencer(chunk);

        /* Update master PFM fade volume once per 64-sample chunk */
        if (s_pfm.vol_step != 0.0f) {
            s_pfm.cur_vol += s_pfm.vol_step * (float)chunk;
            if ((s_pfm.vol_step > 0.0f && s_pfm.cur_vol >= s_pfm.tgt_vol) ||
                (s_pfm.vol_step < 0.0f && s_pfm.cur_vol <= s_pfm.tgt_vol)) {
                s_pfm.cur_vol = s_pfm.tgt_vol;
                s_pfm.vol_step = 0.0f;
            }
            if (s_pfm.cur_vol < 0.0f) s_pfm.cur_vol = 0.0f;
            if (s_pfm.cur_vol > 1.0f) s_pfm.cur_vol = 1.0f;
        }
        if (s_pfm.pause_when_silent && s_pfm.cur_vol <= 0.001f) {
            s_pfm.paused = 1;
            s_pfm.pause_when_silent = 0;
            memset(s_pfm.voices, 0, sizeof(s_pfm.voices));
            return;
        }

        /* Master gain: balanced so track_vol=50..127 sits cleanly with ADX BGM & SFX */
        float track_g = (float)s_pfm.track_vol / 127.0f;
        if (track_g < 0.35f && s_pfm.track_vol > 0u) track_g = 0.35f;
        float master_g = track_g * s_pfm.cur_vol * 0.65f;

        if (master_g > 0.0005f) {
            for (int vi = 0; vi < PFM_MAX_VOICES; vi++) {
                PfmVoice *v = &s_pfm.voices[vi];
                if (!v->active) continue;

                if (!v->has_curr) {
                    v->prev_s = pfm_next_sample(v);
                    v->curr_s = v->active ? pfm_next_sample(v) : 0;
                    v->has_curr = 1;
                    if (!v->active) continue;
                }

                /* Advance ADSR envelope once per 64-sample chunk (1.33 ms) */
                if (v->env_stage == 0u) {
                    v->env += v->atk_inc;
                    if (v->env >= 1.0f) { v->env = 1.0f; v->env_stage = 1u; }
                } else if (v->env_stage == 1u) {
                    v->env *= v->dec_mul;
                    if (v->env <= v->sus_lvl) { v->env = v->sus_lvl; v->env_stage = 2u; }
                } else if (v->env_stage == 3u) {
                    v->env *= v->rel_mul;
                    if (v->env < 0.001f) { v->active = 0; continue; }
                }

                const PfmChan *ch = &s_pfm.ch[v->ch & 15u];
                float ch_g = ((float)ch->vol * (float)ch->expr) * (1.0f / (127.0f * 127.0f));
                float g = master_g * v->base_gain * ch_g * v->env;

                int pan = 64 + ((int)ch->pan - 64) + ((int)v->inst_pan - 64);
                if (pan < 0) pan = 0; else if (pan > 127) pan = 127;
                float gl_base = (pan <= 64) ? g : g * ((float)(127 - pan) * (1.0f / 63.0f));
                float gr_base = (pan >= 64) ? g : g * ((float)pan * (1.0f / 64.0f));
                int32_t gl_i = (int32_t)(gl_base * 4096.0f);
                int32_t gr_i = (int32_t)(gr_base * 4096.0f);
                uint32_t frac = v->frac;
                uint32_t step = v->step;
                int32_t ps = v->prev_s, cs = v->curr_s;
                int32_t *al = acc_l + done, *ar = acc_r + done;

                if ((gl_i | gr_i) == 0) {
                    for (uint32_t i = 0; i < chunk && v->active; i++) {
                        frac += step;
                        while (frac >= 0x10000u && v->active) {
                            frac -= 0x10000u;
                            ps = cs;
                            cs = pfm_next_sample(v);
                        }
                    }
                } else {
                    for (uint32_t i = 0; i < chunk && v->active; i++) {
                        uint32_t f = frac & 0xFFFFu;
                        int32_t s = (ps * (int32_t)(65536u - f) + cs * (int32_t)f) >> 16;
                        al[i] += (s * gl_i) >> 12;
                        ar[i] += (s * gr_i) >> 12;
                        frac += step;
                        while (frac >= 0x10000u && v->active) {
                            frac -= 0x10000u;
                            ps = cs;
                            cs = pfm_next_sample(v);
                        }
                    }
                }
                v->frac = frac;
                v->prev_s = (int16_t)ps;
                v->curr_s = (int16_t)cs;
            }
        }
        done += chunk;
    }
}

static uint8_t *pfm_read_cvm_file(uint32_t lba, uint32_t sz)
{
    if (lba == 0u || sz == 0u) return NULL;
    if (s_pfm.cvm_fd < 0) {
        uint32_t cvm_sz = 0u;
        s_pfm.cvm_fd = hle_disc_open("TO7BGM.CVM", &cvm_sz);
        if (s_pfm.cvm_fd < 0) {
            LOG("PFM_BGM: failed to open TO7BGM.CVM via hle_disc_open\n");
            return NULL;
        }
    }
    uint8_t *buf = (uint8_t *)malloc(sz);
    if (!buf) return NULL;
    uint64_t off = (uint64_t)lba * 2048ULL + PFM_CVM_HDR_OFF;
    int64_t got = hle_disc_read_fd(s_pfm.cvm_fd, off, buf, sz);
    if (got != (int64_t)sz) {
        LOG("PFM_BGM: short read lba=%u sz=%u got=%lld\n", lba, sz, (long long)got);
        free(buf);
        return NULL;
    }
    return buf;
}

static void pfm_stop_track(void)
{
    if (!s_pfm.playing && !s_pfm.paused) return;
    sfx_lock();
    s_pfm.loading = 1;
    s_pfm.playing = 0;
    s_pfm.paused = 0;
    s_pfm.pause_when_silent = 0;
    memset(s_pfm.voices, 0, sizeof(s_pfm.voices));
    s_pfm.loading = 0;
    sfx_unlock();
    LOG("PFM_BGM: STOP\n");
}

void toa_pfm_stop_from_rna(void)
{
    if (s_pfm.playing && !s_pfm.paused && !s_pfm.pause_when_silent) {
        pfm_stop_track();
        LOG("PFM_BGM: STOP (preempted by RNA BGM)\n");
    }
}

static void pfm_set_vol(uint8_t vol, uint32_t fade_frames)
{
    if (vol > 127u) vol = 127u;
    float tgt = (float)vol / 127.0f;
    sfx_lock();
    s_pfm.tgt_vol = tgt;
    if (fade_frames <= 1u) {
        s_pfm.cur_vol = tgt;
        s_pfm.vol_step = 0.0f;
    } else {
        /* Game passes fade in ~60Hz frames */
        float samples = (float)fade_frames * 800.0f;
        s_pfm.vol_step = (tgt - s_pfm.cur_vol) / samples;
    }
    sfx_unlock();
    LOG("PFM_BGM: VOL=%u fade=%u\n", vol, fade_frames);
}

static int pfm_parse_digits(const char *s, int n)
{
    int v = 0;
    for (int i = 0; i < n; i++) {
        if (s[i] < '0' || s[i] > '9') return -1;
        v = v * 10 + (s[i] - '0');
    }
    return v;
}

static void pfm_start_track(const char *str8, uint32_t id)
{
    int bank_idx = pfm_parse_digits(str8 + 0, 2);
    int song_idx = pfm_parse_digits(str8 + 2, 2);
    int vol      = pfm_parse_digits(str8 + 5, 3);
    if (bank_idx < 0 || bank_idx >= 3 || song_idx < 0 || song_idx >= 7 || k_pfm_songs[song_idx].sq_sz == 0u) {
        LOG("PFM_BGM: invalid spec id=%u str='%.8s'\n", id, str8);
        return;
    }
    if (vol < 0 || vol > 127) vol = 70;

    sfx_lock();
    s_pfm.loading = 1;
    s_pfm.playing = 0;
    pfm_reset_channels();
    int need_bank = (s_pfm.bank_idx != bank_idx || !s_pfm.hd || !s_pfm.bd);
    uint8_t *old_hd = NULL, *old_bd = NULL, *old_sq = s_pfm.sq;
    s_pfm.sq = NULL; s_pfm.sq_sz = 0;
    if (need_bank) {
        old_hd = s_pfm.hd; s_pfm.hd = NULL; s_pfm.hd_sz = 0;
        old_bd = s_pfm.bd; s_pfm.bd = NULL; s_pfm.bd_sz = 0;
        s_pfm.bank_idx = -1;
    }
    sfx_unlock();
    free(old_hd); free(old_bd); free(old_sq);

    /* Load .HD + .BD if bank changed (outside mutex so audio thread never stalls on I/O) */
    uint8_t *new_hd = NULL, *new_bd = NULL;
    if (need_bank) {
        new_hd = pfm_read_cvm_file(k_pfm_banks[bank_idx].hd_lba, k_pfm_banks[bank_idx].hd_sz);
        new_bd = pfm_read_cvm_file(k_pfm_banks[bank_idx].bd_lba, k_pfm_banks[bank_idx].bd_sz);
        if (!new_hd || !new_bd || k_pfm_banks[bank_idx].hd_sz < 0x40u || memcmp(new_hd, "IECS", 4) != 0) {
            free(new_hd); free(new_bd);
            s_pfm.loading = 0;
            return;
        }
    }

    /* Load .SQ sequence */
    uint8_t *sq = pfm_read_cvm_file(k_pfm_songs[song_idx].sq_lba, k_pfm_songs[song_idx].sq_sz);
    if (!sq || k_pfm_songs[song_idx].sq_sz < 0x50u || memcmp(sq, "IECS", 4) != 0) {
        free(new_hd); free(new_bd); free(sq);
        s_pfm.loading = 0;
        return;
    }

    sfx_lock();
    if (need_bank) {
        s_pfm.hd = new_hd;
        s_pfm.hd_sz = k_pfm_banks[bank_idx].hd_sz;
        s_pfm.bd = new_bd;
        s_pfm.bd_sz = k_pfm_banks[bank_idx].bd_sz;
        s_pfm.bank_idx = bank_idx;
        s_pfm.prog_abs = rd32(new_hd, 0x24u);
        s_pfm.sset_abs = rd32(new_hd, 0x28u);
        s_pfm.smpl_abs = rd32(new_hd, 0x2Cu);
        s_pfm.vagi_abs = rd32(new_hd, 0x30u);
        s_pfm.prog_max = (s_pfm.prog_abs + 16u <= s_pfm.hd_sz) ? rd32(new_hd, s_pfm.prog_abs + 12u) : 0u;
        s_pfm.sset_max = (s_pfm.sset_abs + 16u <= s_pfm.hd_sz) ? rd32(new_hd, s_pfm.sset_abs + 12u) : 0u;
        s_pfm.smpl_max = (s_pfm.smpl_abs + 16u <= s_pfm.hd_sz) ? rd32(new_hd, s_pfm.smpl_abs + 12u) : 0u;
        s_pfm.vagi_max = (s_pfm.vagi_abs + 16u <= s_pfm.hd_sz) ? rd32(new_hd, s_pfm.vagi_abs + 12u) : 0u;
    }
    s_pfm.sq = sq;
    s_pfm.sq_sz = k_pfm_songs[song_idx].sq_sz;
    s_pfm.song_idx = song_idx;
    s_pfm.track_id = id;

    uint32_t midi_chunk = rd32(sq, 0x24u);
    uint32_t seq0 = (midi_chunk + 0x14u <= s_pfm.sq_sz) ? (midi_chunk + rd32(sq, midi_chunk + 0x10u)) : 0x44u;
    uint32_t seq_off = (seq0 + 6u <= s_pfm.sq_sz) ? rd32(sq, seq0) : 6u;
    s_pfm.division   = (seq0 + 6u <= s_pfm.sq_sz) ? rd16(sq, seq0 + 4u) : 480u;
    s_pfm.seq_start  = seq0 + seq_off;
    s_pfm.seq_pos    = s_pfm.seq_start;
    s_pfm.loop_pos   = s_pfm.seq_start;
    s_pfm.loop_status = 0u;
    s_pfm.loop_need_delta = 1u;
    s_pfm.status     = 0u;
    s_pfm.need_delta = 1u;
    s_pfm.wait_ticks = 0u;
    s_pfm.sample_acc = 0.0;
    pfm_update_tempo(500000u);

    s_pfm.track_vol = (uint8_t)vol;
    s_pfm.cur_vol   = 1.0f;
    s_pfm.tgt_vol   = 1.0f;
    s_pfm.vol_step  = 0.0f;
    s_pfm.paused    = 0;
    s_pfm.pause_when_silent = 0;
    s_pfm.playing   = 1;
    s_pfm.loading   = 0;
    sfx_unlock();

    LOG("PFM_BGM: START id=%u str='%.8s' bank=MD%02d song=MD%02d vol=%d div=%u (hd=%u bd=%u sq=%u)\n",
        id, str8, bank_idx, song_idx, vol, s_pfm.division, s_pfm.hd_sz, s_pfm.bd_sz, s_pfm.sq_sz);

    hle_iop_audio_pump();
}

static void pfm_poll_guest(void)
{
    if (!hle_ram) return;
    uint8_t *pfm = hle_ram + PFM_CTRL_GADDR;
    uint32_t zero = 0u;
    uint8_t st = pfm[0];

    /* Matches SLUS_213.86 PFM state machine (0x002D2690..0x002D3250):
     *   pfm[0]: 9=READY/STOPPED, 11=PLAYING, 13=PAUSED
     *   pfm[1]: <11=STOP, 11=PLAYING (fade/vol via *(pfm+8) != 0), >=12 (13)=PAUSE */
    if (st == 3u) {
        uint32_t id0 = rd32(pfm, 0x18u);
        if (id0 != 0u) {
            pfm_start_track((const char *)(pfm + 0x20u), id0);
            uint32_t fade = rd32(pfm, 8u);
            if (fade != 0u) {
                pfm_set_vol(pfm[5], fade);
                memcpy(pfm + 8u, &zero, 4);
            }
            pfm[1] = 11u;
            pfm[0] = 11u; /* PLAYING */
        } else {
            pfm[0] = 9u;
        }
        return;
    } else if (st == 2u) {
        uint32_t new_id = rd32(pfm, 0x1Cu);
        if (new_id != 0u) {
            memcpy(pfm + 0x20u, pfm + 0x28u, 8);
            memcpy(pfm + 0x18u, &new_id, 4);
            memcpy(pfm + 0x1Cu, &zero, 4);
            pfm_start_track((const char *)(pfm + 0x20u), new_id);
            uint32_t fade = rd32(pfm, 12u);
            if (fade != 0u) {
                pfm[5] = pfm[6];
                pfm_set_vol(pfm[6], fade);
                memcpy(pfm + 12u, &zero, 4);
            }
            pfm[1] = 11u;
            pfm[2] = 0u;
            pfm[0] = 11u; /* PLAYING */
        } else {
            /* PfmStop explicitly zeroes +0x1c */
            pfm_stop_track();
            memcpy(pfm + 0x18u, &zero, 4);
            memcpy(pfm + 0x1Cu, &zero, 4);
            memcpy(pfm + 8u, &zero, 4);
            pfm[1] = 0u;
            pfm[2] = 0u;
            pfm[0] = 9u; /* READY */
        }
        return;
    } else if (st == 11u) {
        /* PLAYING state (0x002D2710) */
        uint8_t req = pfm[1];
        if (req < 11u) {
            pfm_stop_track();
            memcpy(pfm + 8u, &zero, 4);
            pfm[0] = 9u;
        } else if (req >= 12u) {
            /* PfmPause (0x002D3030 sets pfm[1]=13, fade in *(pfm+8)) */
            uint32_t fade = rd32(pfm, 8u);
            memcpy(pfm + 8u, &zero, 4);
            if (fade > 1u && s_pfm.playing) {
                pfm_set_vol(0u, fade);
                sfx_lock();
                s_pfm.pause_when_silent = 1;
                sfx_unlock();
            } else {
                sfx_lock();
                s_pfm.paused = 1;
                s_pfm.pause_when_silent = 0;
                memset(s_pfm.voices, 0, sizeof(s_pfm.voices));
                sfx_unlock();
            }
            pfm[0] = 13u; /* PAUSED */
            LOG("PFM_BGM: PAUSE fade=%u\n", fade);
        } else {
            /* req == 11: check PfmSetVol (0x002D2EF0 writes pfm[5] and *(pfm+8)) */
            uint32_t fade = rd32(pfm, 8u);
            if (fade != 0u) {
                pfm_set_vol(pfm[5], fade);
                memcpy(pfm + 8u, &zero, 4);
            }
        }
        return;
    } else if (st == 13u) {
        /* PAUSED state (0x002D2690) */
        uint8_t req = pfm[1];
        if (req < 13u) {
            uint32_t fade = rd32(pfm, 8u);
            memcpy(pfm + 8u, &zero, 4);
            if (req == 0u) {
                pfm_stop_track();
                pfm[0] = 9u;
            } else {
                /* PfmResume (0x002D2FA0 sets pfm[1]=11, fade in *(pfm+8)) */
                sfx_lock();
                s_pfm.paused = 0;
                s_pfm.pause_when_silent = 0;
                sfx_unlock();
                pfm_set_vol(pfm[5], fade);
                pfm[0] = 11u; /* PLAYING */
                LOG("PFM_BGM: RESUME vol=%u fade=%u\n", pfm[5], fade);
                hle_iop_audio_pump();
            }
        }
        return;
    } else if (st < 9u) {
        pfm[0] = 9u;
    }
}
