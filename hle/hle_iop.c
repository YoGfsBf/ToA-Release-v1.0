/* hle_iop.c - IOP-side services reached through SIF RPC (the sceSifCallRpc hook in hle_sce.c): a registry of RPC
 * servers by server id. The servers are the game pack's (its IOP modules: streaming, sound driver ...), registered
 * by hle_pack_iop_init at boot; a call to an id nobody registered is logged and answered with an error.
 */
#include <stdlib.h>
#include <string.h>
#include "hle.h"
#include "svc_audio_out.h"
#include "hle_prof.h"                          /* PZ_SCOPE zones */
#include "toa_sfx.h"

#ifdef HLE_HAVE_AUDIO_MODEL
int hle_opt_audio_model = 1;                   /* the pack's sound-driver model (host --audio model|silent) */
#else
int hle_opt_audio_model = 0;
#endif

#define HLE_RPC_MAX 16
static struct { uint32_t id; HleRpcFn fn; } rpc_srv[HLE_RPC_MAX];
static int rpc_n;

void hle_rpc_register(uint32_t rpc_id, HleRpcFn fn)
{
    if (rpc_n < HLE_RPC_MAX) {
        rpc_srv[rpc_n].id = rpc_id;
        rpc_srv[rpc_n].fn = fn;
        rpc_n++;
    } else
        LOG("SIF RPC: too many servers, %08x not registered\n", rpc_id);
}

int hle_rpc_registered(uint32_t rpc_id)
{
    for (int i = 0; i < rpc_n; i++)
        if (rpc_srv[i].id == rpc_id) return 1;
    return 0;
}

static int rpc_libmtap(R5900Ctx *c, uint32_t fno, uint32_t mode, uint32_t send, uint32_t ssize,
                       uint32_t recv, uint32_t rsize)
{
    (void)mode; (void)send; (void)ssize;
    int ret = 0;
    if (fno == 1 || fno == 2 || fno == 4) ret = 1;
    else if (fno == 3) ret = 0;       /* sceMtapGetConnection: no multitap */
    else if (fno == 5) ret = 0x0310;  /* sceMtapGetModVersion: 3.16 ((0x310 >> 4) == 49) */
    if (recv && rsize >= 4) {
        if (rsize >= 12) { rt_sw(c, recv + 4, 0); rt_sw(c, recv + 8, ret); }
        rt_sw(c, recv, (uint32_t)ret);
    }
    return 0;
}

static uint32_t dtx_next_handle = 1;
#define DTX_MAX_SLOTS 8
#define SJX_MAX_CH    32
#define SJRMT_MAX_CH  32
#define SJRMT_BUF_SZ  0x4100u
#define RNA_MAX_PLY   16
#define SJX_Q_CAP     256u
#define SJX_DONE_CAP  512u
#ifndef TOA_WAVE16_AUDIO_GRAIN_512
#define TOA_WAVE16_AUDIO_GRAIN_512 1
#endif
#if TOA_WAVE16_AUDIO_GRAIN_512
#define RNA_MIX_GRAIN 512u
#else
#define RNA_MIX_GRAIN 256u
#endif
#if TOA_AUDIO_TRANSITION_SMOOTH
#define RNA_TARGET_LVL 32768u /* ~682ms @ 48kHz (absorbs scene/battle load stalls) */
#else
#define RNA_TARGET_LVL 10240u /* ~213ms @ 48kHz (cushion for 40-60 FPS jitter) */
#endif

static struct { uint32_t dir, ee_buf, iop_buf, size; int used; } s_dtx[DTX_MAX_SLOTS];
static struct { uint32_t handle, iop_buf, size; int used; } s_sjrmt[SJRMT_MAX_CH];
static uint8_t s_sjrmt_ram[SJRMT_MAX_CH][SJRMT_BUF_SZ];
static struct { uint32_t handle, local_sj, sjrmt_h, mode, ee_entry; int rm_idx, used; } s_sjx[SJX_MAX_CH];
static struct {
    uint32_t handle, nch;
    int rm_idx[2];
    int used;
    uint32_t sfreq;
    uint32_t frac_pos;
    int16_t  prev_l, prev_r;
    int      has_prev;
    uint32_t vol;    /* 0..256 linear gain (op=5 SetOutVol) */
    int      paused; /* 1=paused (op=8 Pause) */
    int      was_playing;
    uint32_t played_samples;
} s_rna[RNA_MAX_PLY];
volatile int g_voice_ahx_active = 0;
volatile uint64_t g_voice_adv_arm_frame = 0ull;
extern uint64_t hle_frame;
extern volatile uint64_t g_pad_last_user_btn_frame;
static uint32_t s_rna_op_seen[48];
static uint32_t s_rna_op_cnt = 0;
static uint32_t s_rna_life_log = 0;

static int is_std_sfreq(uint32_t v) {
    return (v == 8000u || v == 11025u || v == 12000u || v == 16000u ||
            v == 22050u || v == 24000u || v == 32000u || v == 44100u || v == 48000u);
}

typedef struct {
    uint32_t ee_ent;
    uint8_t  mode;
    uint32_t addr;
    uint32_t len;
    uint32_t pos; /* bytes already mixed */
} SjxChunk;

static struct {
    SjxChunk q[SJX_Q_CAP];
    uint32_t rd, wr;
} s_ch_q[SJRMT_MAX_CH];

static SjxChunk s_done_q[SJX_DONE_CAP];
static uint32_t s_done_rd = 0, s_done_wr = 0;
static uint32_t s_sjx_drop_cnt = 0, s_done_drop_cnt = 0;
extern volatile int g_vita_turbo;

static int s_aud_inited = 0;
static uint32_t s_dtx_r1_log = 0, s_mix_frames_total = 0, s_mix_log_cnt = 0;

static void dtx_audio_ensure_init(void)
{
#ifdef __vita__
    if (!s_aud_inited) {
        svc_audio_out_set_post_mix(toa_sfx_mix_post);
        int rc = svc_audio_out_init(0);
        s_aud_inited = 1;
        LOG("AUDIO: svc_audio_out_init() -> %d (48kHz stereo, cap=%u, c2_postmix=1)\n", rc, SVC_AUD_CAP);
    }
#endif
}

static void sjx_done_push(const SjxChunk *ck)
{
    if ((s_done_wr - s_done_rd) < SJX_DONE_CAP) {
        s_done_q[s_done_wr & (SJX_DONE_CAP - 1u)] = *ck;
        s_done_wr++;
    } else {
        s_done_drop_cnt++;
    }
}

static int sjrmt_find_by_handle(uint32_t h)
{
    for (int i = 0; i < SJRMT_MAX_CH; i++)
        if (s_sjrmt[i].used && s_sjrmt[i].handle == h) return i;
    return -1;
}

static int sjrmt_find_by_addr(uint32_t iop_addr, uint32_t sz)
{
    for (int i = 0; i < SJRMT_MAX_CH; i++) {
        if (!s_sjrmt[i].used) continue;
        uint32_t base = s_sjrmt[i].iop_buf;
        if (iop_addr >= base && iop_addr + sz <= base + SJRMT_BUF_SZ) return i;
    }
    return -1;
}

static uint32_t ch_q_avail_samples(int ch)
{
    if (ch < 0 || ch >= SJRMT_MAX_CH) return 0u;
    uint32_t rd = s_ch_q[ch].rd, wr = s_ch_q[ch].wr;
    uint32_t bytes = 0u;
    for (uint32_t p = rd; p != wr; p++) {
        const SjxChunk *ck = &s_ch_q[ch].q[p & (SJX_Q_CAP - 1u)];
        if (ck->len > ck->pos) bytes += (ck->len - ck->pos);
    }
    return bytes >> 1;
}

static uint32_t ch_q_read_samples(int ch, int16_t *dst, uint32_t want)
{
    uint32_t got = 0u;
    uint32_t base = s_sjrmt[ch].iop_buf;
    while (got < want && s_ch_q[ch].rd != s_ch_q[ch].wr) {
        SjxChunk *ck = &s_ch_q[ch].q[s_ch_q[ch].rd & (SJX_Q_CAP - 1u)];
        uint32_t rem_b = (ck->len > ck->pos) ? (ck->len - ck->pos) : 0u;
        uint32_t rem_s = rem_b >> 1;
        uint32_t take = (want - got < rem_s) ? (want - got) : rem_s;
        if (take > 0u) {
            uint32_t off = (ck->addr - base) + ck->pos;
            if (ck->addr >= base && off + take * 2u <= SJRMT_BUF_SZ) {
                memcpy(dst + got, s_sjrmt_ram[ch] + off, take * 2u);
            } else {
                memset(dst + got, 0, take * 2u);
            }
            ck->pos += take * 2u;
            got += take;
        }
        if (ck->pos + 1u >= ck->len) {
            sjx_done_push(ck);
            s_ch_q[ch].rd++;
        }
    }
    return got;
}

static void rna_mix_pump(void)
{
#ifdef __vita__
    dtx_audio_ensure_init();
    static int16_t tmp_l[RNA_MIX_GRAIN + 4], tmp_r[RNA_MIX_GRAIN + 4], mix_st[RNA_MIX_GRAIN * 2];
    static int32_t acc_l[RNA_MIX_GRAIN], acc_r[RNA_MIX_GRAIN];

    while (svc_audio_out_level() < RNA_TARGET_LVL) {
        uint32_t max_n = 0u;
        for (int r = 0; r < RNA_MAX_PLY; r++) {
            if (!s_rna[r].used || s_rna[r].paused) continue;
            uint32_t av = 0u;
            if (s_rna[r].nch == 2u) {
                uint32_t a0 = ch_q_avail_samples(s_rna[r].rm_idx[0]);
                uint32_t a1 = ch_q_avail_samples(s_rna[r].rm_idx[1]);
                av = (a0 < a1) ? a0 : a1;
            } else if (s_rna[r].nch == 1u) {
                av = ch_q_avail_samples(s_rna[r].rm_idx[0]);
            }
            if (av > 0u) {
                uint32_t sf = s_rna[r].sfreq ? s_rna[r].sfreq : 48000u;
                uint32_t av_out = (sf == 48000u) ? av : (uint32_t)(((uint64_t)av * 48000ULL) / (uint64_t)sf);
                if (av_out == 0u) av_out = 1u;
                if (av_out > max_n) max_n = av_out;
            }
        }
        if (max_n == 0u) break;
        uint32_t n = (max_n > RNA_MIX_GRAIN) ? RNA_MIX_GRAIN : max_n;
        memset(acc_l, 0, n * sizeof(int32_t));
        memset(acc_r, 0, n * sizeof(int32_t));

        /* If a newer 48kHz stereo BGM player (e.g. Battle BGM) is actively playing,
         * mute older 48kHz stereo BGM players (e.g. Field BGM whose fade was interrupted)
         * while still draining their queues so the guest ADX thread never stalls. */
        uint32_t top_bgm_h = 0u;
        for (int r = 0; r < RNA_MAX_PLY; r++) {
            if (!s_rna[r].used || s_rna[r].paused || s_rna[r].nch != 2u || s_rna[r].vol == 0u) continue;
            uint32_t sf = s_rna[r].sfreq ? s_rna[r].sfreq : 48000u;
            if (sf != 48000u) continue;
            uint32_t a0 = ch_q_avail_samples(s_rna[r].rm_idx[0]);
            uint32_t a1 = ch_q_avail_samples(s_rna[r].rm_idx[1]);
            if (a0 > 0u && a1 > 0u && s_rna[r].handle > top_bgm_h) top_bgm_h = s_rna[r].handle;
        }

        for (int r = 0; r < RNA_MAX_PLY; r++) {
            if (!s_rna[r].used || s_rna[r].paused) continue;
            uint32_t sf = s_rna[r].sfreq ? s_rna[r].sfreq : 48000u;
            int32_t gv = (int32_t)s_rna[r].vol;
            if (sf == 48000u && s_rna[r].nch == 2u && top_bgm_h != 0u && s_rna[r].handle < top_bgm_h) gv = 0;
            if (sf == 48000u) {
                if (s_rna[r].nch == 2u) {
                    uint32_t a0 = ch_q_avail_samples(s_rna[r].rm_idx[0]);
                    uint32_t a1 = ch_q_avail_samples(s_rna[r].rm_idx[1]);
                    uint32_t k = (a0 < a1) ? a0 : a1;
                    if (k > n) k = n;
                    if (k > 0u) {
                        ch_q_read_samples(s_rna[r].rm_idx[0], tmp_l, k);
                        ch_q_read_samples(s_rna[r].rm_idx[1], tmp_r, k);
                        if (gv >= 256) {
                            for (uint32_t i = 0; i < k; i++) {
                                acc_l[i] += tmp_l[i];
                                acc_r[i] += tmp_r[i];
                            }
                        } else if (gv > 0) {
                            for (uint32_t i = 0; i < k; i++) {
                                acc_l[i] += ((int32_t)tmp_l[i] * gv) >> 8;
                                acc_r[i] += ((int32_t)tmp_r[i] * gv) >> 8;
                            }
                        }
                    }
                } else if (s_rna[r].nch == 1u) {
                    uint32_t k = ch_q_avail_samples(s_rna[r].rm_idx[0]);
                    if (k > n) k = n;
                    if (k > 0u) {
                        ch_q_read_samples(s_rna[r].rm_idx[0], tmp_l, k);
                        s_rna[r].played_samples += k;
                        if (gv >= 256) {
                            for (uint32_t i = 0; i < k; i++) {
                                acc_l[i] += tmp_l[i];
                                acc_r[i] += tmp_l[i];
                            }
                        } else if (gv > 0) {
                            for (uint32_t i = 0; i < k; i++) {
                                int32_t v = ((int32_t)tmp_l[i] * gv) >> 8;
                                acc_l[i] += v;
                                acc_r[i] += v;
                            }
                        }
                    }
                }
            } else {
                /* Linear resampling from sf Hz -> 48000 Hz (16.16 fixed-point phase) */
                uint32_t av = (s_rna[r].nch == 2u)
                    ? ({ uint32_t a0 = ch_q_avail_samples(s_rna[r].rm_idx[0]);
                         uint32_t a1 = ch_q_avail_samples(s_rna[r].rm_idx[1]);
                         (a0 < a1) ? a0 : a1; })
                    : ch_q_avail_samples(s_rna[r].rm_idx[0]);
                if (av == 0u) continue;
                uint32_t step = (uint32_t)(((uint64_t)sf << 16) / 48000ULL);
                if (step == 0u) step = 0x8000u;
                uint32_t pos = s_rna[r].frac_pos;
                uint32_t need_in = ((pos + n * step) >> 16);
                if (need_in > av) need_in = av;
                if (need_in > RNA_MIX_GRAIN) need_in = RNA_MIX_GRAIN;
                /* tmp_l[0] = prev sample, tmp_l[1..need_in] = newly read samples */
                if (need_in > 0u) {
                    ch_q_read_samples(s_rna[r].rm_idx[0], tmp_l + 1, need_in);
                    if (s_rna[r].nch == 2u) ch_q_read_samples(s_rna[r].rm_idx[1], tmp_r + 1, need_in);
                }
                if (!s_rna[r].has_prev && need_in > 0u) {
                    s_rna[r].prev_l = tmp_l[1];
                    s_rna[r].prev_r = (s_rna[r].nch == 2u) ? tmp_r[1] : tmp_l[1];
                    s_rna[r].has_prev = 1;
                }
                tmp_l[0] = s_rna[r].prev_l;
                tmp_r[0] = s_rna[r].prev_r;
                uint32_t i = 0;
                for (; i < n; i++) {
                    uint32_t idx = pos >> 16;
                    if (idx >= need_in) break;
                    uint32_t f = pos & 0xFFFFu;
                    int32_t sl = ((int32_t)tmp_l[idx] * (int32_t)(65536u - f) + (int32_t)tmp_l[idx + 1u] * (int32_t)f) >> 16;
                    if (s_rna[r].nch == 2u) {
                        int32_t sr = ((int32_t)tmp_r[idx] * (int32_t)(65536u - f) + (int32_t)tmp_r[idx + 1u] * (int32_t)f) >> 16;
                        acc_l[i] += (gv >= 256) ? sl : ((sl * gv) >> 8);
                        acc_r[i] += (gv >= 256) ? sr : ((sr * gv) >> 8);
                    } else {
                        int32_t vm = (gv >= 256) ? sl : ((sl * gv) >> 8);
                        acc_l[i] += vm;
                        acc_r[i] += vm;
                    }
                    pos += step;
                }
                uint32_t adv = pos >> 16;
                if (adv > need_in) adv = need_in;
                if (s_rna[r].nch == 1u) s_rna[r].played_samples += adv;
                s_rna[r].prev_l = tmp_l[adv];
                s_rna[r].prev_r = (s_rna[r].nch == 2u) ? tmp_r[adv] : tmp_l[adv];
                s_rna[r].frac_pos = pos - (adv << 16);
            }
        }
        /* SFX & PFM_BGM are mixed on Core 2 inside svc_audio_out feeder */
        for (uint32_t i = 0; i < n; i++) {
            int32_t l = acc_l[i], r = acc_r[i];
            if (l > 32767) l = 32767; else if (l < -32768) l = -32768;
            if (r > 32767) r = 32767; else if (r < -32768) r = -32768;
            mix_st[2u * i] = (int16_t)l;
            mix_st[2u * i + 1u] = (int16_t)r;
        }
        svc_audio_out_push(mix_st, n);
        s_mix_frames_total += n;
        s_mix_log_cnt++;
        static uint32_t s_prev_ur_ev = 0u;
        uint32_t cur_ur_ev = svc_audio_out_ur_events();
        int ur_bumped = (cur_ur_ev != s_prev_ur_ev && s_mix_log_cnt > 3u);
        if (ur_bumped) s_prev_ur_ev = cur_ur_ev;
        if (s_mix_log_cnt <= 3u || (s_mix_log_cnt % 500u) == 0u || ur_bumped) {
            int32_t pk = 0;
            uint64_t aud_ur = 0, aud_ov = 0;
            svc_audio_out_stats(&aud_ur, &aud_ov);
            for (uint32_t i = 0; i < n * 2u; i++) { int32_t a = mix_st[i] < 0 ? -mix_st[i] : mix_st[i]; if (a > pk) pk = a; }
            LOG("%s #%u pushed=%u total_f=%u ring_lvl=%u ur=%llu(ev=%u) ov=%llu drp=%u/%u pk=%d top=%u",
                ur_bumped ? "AUDIO_UR" : "AUDIO_MIX",
                s_mix_log_cnt, n, s_mix_frames_total, svc_audio_out_level(),
                (unsigned long long)aud_ur, cur_ur_ev, (unsigned long long)aud_ov,
                s_sjx_drop_cnt, s_done_drop_cnt, pk, top_bgm_h);
            for (int r = 0; r < RNA_MAX_PLY; r++) {
                if (s_rna[r].used && (s_rna[r].nch == 2u || s_rna[r].handle == 28u || !s_rna[r].paused || ch_q_avail_samples(s_rna[r].rm_idx[0]) > 0u))
                    LOG(" [h=%u v=%u p=%d av=%u]", s_rna[r].handle, s_rna[r].vol, s_rna[r].paused, ch_q_avail_samples(s_rna[r].rm_idx[0]));
            }
            LOG("\n");
        }
    }
#endif
}

void hle_iop_audio_pump(void)
{
    if (!g_vita_turbo) rna_mix_pump();
}

int hle_dtx_on_sifdma(R5900Ctx *c, uint32_t src, uint32_t dst, uint32_t sz)
{
    uint32_t s_pa = src & 0x1FFFFFFFu;
    for (int k = 0; k < DTX_MAX_SLOTS; k++) {
        if (!s_dtx[k].used) continue;
        if (dst == s_dtx[k].iop_buf && sz == s_dtx[k].size && sz >= 64u && s_pa + sz <= 0x02000000u) {
            uint32_t pay = sz - 64u;
            uint32_t seq = rt_lw(c, s_pa + sz - 4u);
            if (s_dtx[k].dir == 0u) {
                /* 1. Ingest any new SJX chunks EE sent */
                uint32_t cnt = rt_lw(c, s_pa + 0u);
                if (cnt > 128u) cnt = 0u;
                for (uint32_t i = 0; i < cnt && (16u + (i + 1u) * 16u) <= pay; i++) {
                    uint32_t d_off = 16u + i * 16u;
                    uint8_t mode = (uint8_t)rt_lb(c, s_pa + d_off + 1u);
                    uint32_t rmt_h = rt_lw(c, s_pa + d_off + 4u);
                    uint32_t c_addr = rt_lw(c, s_pa + d_off + 8u);
                    uint32_t c_len = rt_lw(c, s_pa + d_off + 12u);
                    int sjx_i = -1;
                    for (int j = 0; j < SJX_MAX_CH; j++) {
                        if (s_sjx[j].used && s_sjx[j].handle == rmt_h) { sjx_i = j; break; }
                    }
                    if (sjx_i >= 0) {
                        SjxChunk ck;
                        ck.ee_ent = s_sjx[sjx_i].ee_entry;
                        ck.mode = mode;
                        ck.addr = c_addr;
                        ck.len = c_len;
                        ck.pos = 0u;
                        int ch = s_sjx[sjx_i].rm_idx;
                        int owned = 0;
                        for (int r = 0; r < RNA_MAX_PLY; r++) {
                            if (!s_rna[r].used) continue;
                            if (s_rna[r].rm_idx[0] == ch || (s_rna[r].nch == 2u && s_rna[r].rm_idx[1] == ch)) {
                                owned = 1; break;
                            }
                        }
                        if (g_vita_turbo) {
                            /* Fast-forward: flush any queued chunks cleanly and return receipts in sync */
                            if (ch >= 0 && ch < SJRMT_MAX_CH) {
                                while (s_ch_q[ch].rd != s_ch_q[ch].wr) {
                                    sjx_done_push(&s_ch_q[ch].q[s_ch_q[ch].rd & (SJX_Q_CAP - 1u)]);
                                    s_ch_q[ch].rd++;
                                }
                            }
                            sjx_done_push(&ck);
                        } else if (owned && ch >= 0 && ch < SJRMT_MAX_CH && (s_ch_q[ch].wr - s_ch_q[ch].rd) < SJX_Q_CAP) {
                            s_ch_q[ch].q[s_ch_q[ch].wr & (SJX_Q_CAP - 1u)] = ck;
                            s_ch_q[ch].wr++;
                        } else {
                            if (owned) s_sjx_drop_cnt++;
                            sjx_done_push(&ck);
                        }
                    }
                }
                /* 2. Mix queued PCM into svc_audio_out up to target buffer level */
                if (!g_vita_turbo) rna_mix_pump();
                /* 3. Write completed chunks back into ee_buf for EE rx_cb */
                uint32_t out_n = 0u;
                while (s_done_rd != s_done_wr && (16u + (out_n + 1u) * 16u) <= pay) {
                    const SjxChunk *ck = &s_done_q[s_done_rd & (SJX_DONE_CAP - 1u)];
                    uint32_t d_off = 16u + out_n * 16u;
                    rt_sb(c, s_pa + d_off + 0u, 0u);
                    rt_sb(c, s_pa + d_off + 1u, (uint8_t)(ck->mode ^ 1u));
                    rt_sh(c, s_pa + d_off + 2u, 0u);
                    rt_sw(c, s_pa + d_off + 4u, ck->ee_ent);
                    rt_sw(c, s_pa + d_off + 8u, ck->addr);
                    rt_sw(c, s_pa + d_off + 12u, ck->len);
                    s_done_rd++;
                    out_n++;
                }
                rt_sw(c, s_pa + 0u, out_n);
            } else if (s_dtx[k].dir == 1u) {
                uint32_t ncmd = rt_lw(c, s_pa + 0u);
                if (ncmd > 32u) ncmd = 32u;
                for (uint32_t ci = 0; ci < ncmd && (16u + (ci + 1u) * 16u) <= pay; ci++) {
                    uint32_t co = s_pa + 16u + ci * 16u;
                    uint32_t op = rt_lw(c, co + 0u);
                    uint32_t rh = rt_lw(c, co + 4u);
                    uint32_t a0 = rt_lw(c, co + 8u);
                    uint32_t a1 = rt_lw(c, co + 12u);
                    for (int r = 0; r < RNA_MAX_PLY; r++) {
                        if (!s_rna[r].used || s_rna[r].handle != rh) continue;
                        if (op == 4u && is_std_sfreq(a0)) {
                            if (s_rna[r].sfreq != a0) {
                                s_rna[r].sfreq = a0;
                                LOG("RNA_SFREQ h=%u sfreq=%u\n", rh, a0);
                            }
                        } else if (op == 5u) {
                            uint32_t prev = s_rna[r].vol;
                            uint32_t v = (a1 > 256u) ? 256u : a1;
                            s_rna[r].vol = v;
                            if ((prev == 0u) != (v == 0u) || (v > prev + 32u) || (prev > v + 32u)) {
                                if (s_rna[r].nch == 2u) {
                                    LOG("RNA_BGM_VOL h=%u %u->%u (a0=%u a1=%08x)\n", rh, prev, v, a0, a1);
                                } else {
                                    static uint32_t s_vvol_log = 0;
                                    if (s_vvol_log < 256u) { s_vvol_log++; LOG("RNA_VOX_VOL h=%u %u->%u (a0=%u a1=%08x)\n", rh, prev, v, a0, a1); }
                                }
                            }
#ifndef TOA_RNA_BGM_PAUSE_DRAIN
#define TOA_RNA_BGM_PAUSE_DRAIN 1
#endif
#if TOA_RNA_BGM_PAUSE_DRAIN
                            /* If BGM volume is raised from 0 -> >0 while paused (e.g. Title -> Engeve
                             * load where op=8 a0=0 was not re-issued), unpause and stop PFM MIDI. */
                            if (s_rna[r].nch == 2u && prev == 0u && v > 0u && s_rna[r].paused) {
                                s_rna[r].paused = 0;
                                LOG("RNA_BGM_UNPAUSE_ON_VOL h=%u vol=%u av=%u\n", rh, v, ch_q_avail_samples(s_rna[r].rm_idx[0]));
                                extern void toa_pfm_stop_from_rna(void);
                                toa_pfm_stop_from_rna();
                            }
#endif
                        } else if (op == 2u) {
                            if (a0 != 0u) {
                                s_rna[r].paused = 0;
                                if (s_rna[r].nch == 1u) {
                                    s_rna[r].was_playing = 1;
                                    s_rna[r].played_samples = 0u;
                                    g_voice_adv_arm_frame = 0ull;
                                }
                            } else {
                                s_rna[r].paused = 1;
                                if (s_rna[r].nch == 1u && s_rna[r].was_playing) {
                                    uint32_t _ps = s_rna[r].played_samples;
                                    s_rna[r].was_playing = 0;
                                    s_rna[r].played_samples = 0u;
                                    g_voice_ahx_active = 0;
                                    uint64_t _f = hle_frame;
                                    if (_ps >= 2400u && _f > g_pad_last_user_btn_frame + 20ull) {
                                        g_voice_adv_arm_frame = _f ? _f : 1ull;
                                        static uint32_t s_aa_log = 0;
                                        if (s_aa_log < 256u) { s_aa_log++; LOG("AUTO_ADV: arm h=%u ps=%u f=%llu\n", rh, _ps, (unsigned long long)_f); }
                                    }
                                }
                                for (uint32_t _k = 0; _k < s_rna[r].nch && _k < 2u; _k++) {
                                    int _ch = s_rna[r].rm_idx[_k];
                                    if (_ch >= 0 && _ch < SJRMT_MAX_CH) {
                                        while (s_ch_q[_ch].rd != s_ch_q[_ch].wr) {
                                            sjx_done_push(&s_ch_q[_ch].q[s_ch_q[_ch].rd & (SJX_Q_CAP - 1u)]);
                                            s_ch_q[_ch].rd++;
                                        }
                                    }
                                }
                            }
                            if (s_rna[r].nch == 2u) {
                                LOG("RNA_BGM_CTL op=2 h=%u a0=%u vol=%u paused=%d av=%u\n", rh, a0, s_rna[r].vol, s_rna[r].paused, ch_q_avail_samples(s_rna[r].rm_idx[0]));
#if TOA_AUDIO_TRANSITION_SMOOTH
                                if (a0 == 0u && s_rna[r].vol > 0u) {
                                    int any_act = 0;
                                    for (int j = 0; j < RNA_MAX_PLY; j++)
                                        if (j != r && s_rna[j].used && !s_rna[j].paused && s_rna[j].vol > 0u) { any_act = 1; break; }
                                    if (!any_act) {
                                        svc_audio_out_flush();
                                        LOG("AUDIO_FLUSH (rna stop h=%u)\n", rh);
                                    }
                                } else if (s_rna[r].vol > 0u) {
                                    extern void toa_pfm_stop_from_rna(void);
                                    toa_pfm_stop_from_rna();
                                }
#endif
                            }
                            else { static uint32_t s_ctl_log = 0; if (s_ctl_log < 256u) { s_ctl_log++; LOG("RNA_CTL op=2 h=%u a0=%u vol=%u paused=%d av=%u\n", rh, a0, s_rna[r].vol, s_rna[r].paused, ch_q_avail_samples(s_rna[r].rm_idx[0])); } }
                        } else if (op == 8u) {
                            s_rna[r].paused = (a0 != 0u) ? 1 : 0;
                            if (a0 == 0u && s_rna[r].nch == 1u) {
                                s_rna[r].was_playing = 1;
                                g_voice_adv_arm_frame = 0ull;
                            }
                            if (s_rna[r].nch == 2u) {
                                uint32_t _av_pre = ch_q_avail_samples(s_rna[r].rm_idx[0]);
                                LOG("RNA_BGM_CTL op=8 h=%u a0=%u vol=%u paused=%d av=%u\n", rh, a0, s_rna[r].vol, s_rna[r].paused, _av_pre);
#if TOA_RNA_BGM_PAUSE_DRAIN
                                /* Drain in-flight SJX chunks on BGM pause so CRIware ADXT never deadlocks
                                 * waiting for sjx_done_push before switching tracks (e.g. Title -> Engeve). */
                                if (a0 != 0u && _av_pre > 0u) {
                                    for (uint32_t _k = 0; _k < s_rna[r].nch && _k < 2u; _k++) {
                                        int _ch = s_rna[r].rm_idx[_k];
                                        if (_ch >= 0 && _ch < SJRMT_MAX_CH) {
                                            while (s_ch_q[_ch].rd != s_ch_q[_ch].wr) {
                                                sjx_done_push(&s_ch_q[_ch].q[s_ch_q[_ch].rd & (SJX_Q_CAP - 1u)]);
                                                s_ch_q[_ch].rd++;
                                            }
                                        }
                                    }
                                    LOG("RNA_BGM_PAUSE_DRAIN h=%u av=%u\n", rh, _av_pre);
                                }
#endif
#if TOA_AUDIO_TRANSITION_SMOOTH
                                if (a0 != 0u && s_rna[r].vol > 0u) {
                                    int any_act = 0;
                                    for (int j = 0; j < RNA_MAX_PLY; j++)
                                        if (j != r && s_rna[j].used && !s_rna[j].paused && s_rna[j].vol > 0u) { any_act = 1; break; }
                                    if (!any_act) {
                                        svc_audio_out_flush();
                                        LOG("AUDIO_FLUSH (rna pause h=%u)\n", rh);
                                    }
                                } else if (s_rna[r].vol > 0u) {
                                    extern void toa_pfm_stop_from_rna(void);
                                    toa_pfm_stop_from_rna();
                                }
#endif
                            }
                            else { static uint32_t s_ctl_log8 = 0; if (s_ctl_log8 < 256u) { s_ctl_log8++; LOG("RNA_CTL op=8 h=%u a0=%u vol=%u paused=%d av=%u\n", rh, a0, s_rna[r].vol, s_rna[r].paused, ch_q_avail_samples(s_rna[r].rm_idx[0])); } }
                        }
                        break;
                    }
                    /* Log up to 48 distinct (op, a0, a1) patterns across entire session */
                    uint32_t sig = (op << 24) ^ (a0 * 2654435761u) ^ (a1 * 40503u);
                    int seen = 0;
                    for (uint32_t si = 0; si < s_rna_op_cnt; si++) {
                        if (s_rna_op_seen[si] == sig) { seen = 1; break; }
                    }
                    if (!seen && s_rna_op_cnt < 48u) {
                        s_rna_op_seen[s_rna_op_cnt++] = sig;
                        LOG("RNA_OP #%u op=%u h=%u a0=%08x a1=%08x\n", s_rna_op_cnt, op, rh, a0, a1);
                    }
                }
                memset((uint8_t *)c->ram + s_pa, 0, pay);
            }
            rt_sw(c, s_pa + sz - 4u, seq + 1u);
            return 1;
        }
    }
    /* Copy DTR PCM DMA into SJRMT shadow buffer */
    int ch = sjrmt_find_by_addr(dst, sz);
    if (ch >= 0 && sz > 0u && s_pa + sz <= 0x02000000u) {
        memcpy(s_sjrmt_ram[ch] + (dst - s_sjrmt[ch].iop_buf), (const uint8_t *)c->ram + s_pa, sz);
        return 1;
    }
    return 0;
}

static int rpc_dtx(R5900Ctx *c, uint32_t fno, uint32_t mode, uint32_t send, uint32_t ssize,
                   uint32_t recv, uint32_t rsize)
{
    (void)mode;
    uint32_t a0 = (send && ssize >= 4) ? rt_lw(c, send) : 0;
    uint32_t a1 = (send && ssize >= 8) ? rt_lw(c, send + 4) : 0;
    uint32_t a2 = (send && ssize >= 12) ? rt_lw(c, send + 8) : 0;
    uint32_t a3 = (send && ssize >= 16) ? rt_lw(c, send + 12) : 0;
    uint32_t ret = (fno == 2 || fno == 1024 || fno == 1032 || fno == 1058) ? dtx_next_handle++ : 0;
    { static uint32_t s_dtx_log_n = 0; if (++s_dtx_log_n <= 24u) LOG("DTX RPC fno=%u ss=%u rs=%u (%08x %08x %08x %08x) -> %08x\n", fno, ssize, rsize, a0, a1, a2, a3, ret); }
    if (fno == 2u) {
        for (int k = 0; k < DTX_MAX_SLOTS; k++) {
            if (!s_dtx[k].used) {
                s_dtx[k].dir = a0; s_dtx[k].ee_buf = a1 & 0x1FFFFFFFu;
                s_dtx[k].iop_buf = a2; s_dtx[k].size = a3; s_dtx[k].used = 1;
                break;
            }
        }
    } else if (fno == 1027u) {
        dtx_audio_ensure_init();
    } else if (fno == 1058u) {
        for (int i = 0; i < SJRMT_MAX_CH; i++) {
            if (!s_sjrmt[i].used) {
                s_sjrmt[i].handle = ret; s_sjrmt[i].iop_buf = a1;
                s_sjrmt[i].size = SJRMT_BUF_SZ; s_sjrmt[i].used = 1;
                break;
            }
        }
    } else if (fno == 1024u) {
        for (int j = 0; j < SJX_MAX_CH; j++) {
            if (!s_sjx[j].used) {
                s_sjx[j].handle = ret; s_sjx[j].local_sj = a0;
                s_sjx[j].sjrmt_h = a1; s_sjx[j].mode = a2;
                s_sjx[j].ee_entry = a3; s_sjx[j].rm_idx = sjrmt_find_by_handle(a1);
                s_sjx[j].used = 1;
                break;
            }
        }
    } else if (fno == 1059u) {
        for (int i = 0; i < SJRMT_MAX_CH; i++) {
            if (s_sjrmt[i].used && s_sjrmt[i].handle == a0) {
                while (s_ch_q[i].rd != s_ch_q[i].wr) {
                    sjx_done_push(&s_ch_q[i].q[s_ch_q[i].rd & (SJX_Q_CAP - 1u)]);
                    s_ch_q[i].rd++;
                }
                s_sjrmt[i].used = 0;
                break;
            }
        }
    } else if (fno == 1025u) {
        for (int j = 0; j < SJX_MAX_CH; j++) {
            if (s_sjx[j].used && s_sjx[j].handle == a0) {
                s_sjx[j].used = 0;
                break;
            }
        }
    } else if (fno == 1032u) {
        dtx_audio_ensure_init();
        for (int r = 0; r < RNA_MAX_PLY; r++) {
            if (!s_rna[r].used) {
                s_rna[r].handle = ret; s_rna[r].nch = a0;
                s_rna[r].rm_idx[0] = sjrmt_find_by_handle(a2);
                s_rna[r].rm_idx[1] = (a0 == 2u) ? sjrmt_find_by_handle(a3) : -1;
                s_rna[r].sfreq = (a0 == 1u) ? 24000u : 48000u;
                s_rna[r].frac_pos = 0u;
                s_rna[r].prev_l = s_rna[r].prev_r = 0;
                s_rna[r].has_prev = 0;
                s_rna[r].vol = 256u;
                s_rna[r].paused = 0;
                s_rna[r].was_playing = 0;
                s_rna[r].played_samples = 0u;
                s_rna[r].used = 1;
                if (s_rna_life_log < 64u) {
                    s_rna_life_log++;
                    LOG("RNA_NEW h=%u nch=%u rm=(%d,%d) sf=%u\n",
                        ret, a0, s_rna[r].rm_idx[0], s_rna[r].rm_idx[1], s_rna[r].sfreq);
                }
                break;
            }
        }
    } else if (fno == 1033u) {
        for (int r = 0; r < RNA_MAX_PLY; r++) {
            if (s_rna[r].used && s_rna[r].handle == a0) {
                if (s_rna_life_log < 64u) {
                    s_rna_life_log++;
                    LOG("RNA_DEL h=%u nch=%u sf=%u\n", a0, s_rna[r].nch, s_rna[r].sfreq);
                }
                for (uint32_t k = 0; k < s_rna[r].nch && k < 2u; k++) {
                    int ch = s_rna[r].rm_idx[k];
                    if (ch >= 0 && ch < SJRMT_MAX_CH) {
                        while (s_ch_q[ch].rd != s_ch_q[ch].wr) {
                            sjx_done_push(&s_ch_q[ch].q[s_ch_q[ch].rd & (SJX_Q_CAP - 1u)]);
                            s_ch_q[ch].rd++;
                        }
                    }
                }
                if (s_rna[r].nch == 1u) g_voice_adv_arm_frame = 0ull;
                s_rna[r].was_playing = 0;
                s_rna[r].used = 0;
                break;
            }
        }
    }
    if (recv && rsize >= 4) rt_sw(c, recv, ret);
    return 0;
}


static int rpc_cdvd_init(R5900Ctx *c, uint32_t fno, uint32_t mode, uint32_t send, uint32_t ssize,
                         uint32_t recv, uint32_t rsize)
{
    (void)fno; (void)mode; (void)send; (void)ssize;
    if (recv && rsize >= 4) rt_sw(c, recv, 1);
    return 0;
}

static int rpc_cdvd_scmd(R5900Ctx *c, uint32_t fno, uint32_t mode, uint32_t send, uint32_t ssize,
                         uint32_t recv, uint32_t rsize)
{
    (void)mode; (void)send; (void)ssize;
    if (recv && rsize >= 4) {
        if (fno == 1 && rsize >= 12) { /* sceCdReadClock */
            uint8_t clk[8] = {0, 0x00, 0x00, 0x12, 0, 0x26, 0x10, 0x05};
            rt_sw(c, recv, 1);
            for (int i = 0; i < 8; i++) rt_sb(c, recv + 4 + i, clk[i]);
        } else if (fno == 3) {         /* sceCdGetDiskType -> PS2 DVD */
            rt_sw(c, recv, 0x14u);
        } else if (fno == 4) {         /* sceCdGetError -> SCECdErNO */
            rt_sw(c, recv, 0u);
        } else if (fno == 5) {         /* sceCdTrayReq */
            rt_sw(c, recv, 1u);
            if (rsize >= 8) rt_sw(c, recv + 4, 0u);
        } else if (fno == 12) {        /* sceCdStatus -> SCECdStatPause */
            rt_sw(c, recv, 0x0Au);
        } else if (fno == 23) {        /* sceCdDiskReady -> SCECdComplete */
            rt_sw(c, recv, 2u);
        } else if (fno == 34) {        /* sceCdReadDvdDualInfo */
            rt_sw(c, recv, 1u);
            if (rsize >= 8) rt_sw(c, recv + 4, 0u);
            if (rsize >= 12) rt_sw(c, recv + 8, 0u);
        } else {
            LOG("CDVD SCMD fno=%u send=%08x/%u recv=%08x/%u -> 1\n", fno, send, ssize, recv, rsize);
            rt_sw(c, recv, 1u);
        }
    }
    return 0;
}

static int rpc_cdvd_ncmd(R5900Ctx *c, uint32_t fno, uint32_t mode, uint32_t send, uint32_t ssize,
                         uint32_t recv, uint32_t rsize)
{
    (void)mode;
    if ((fno == 1 || fno == 10) && send && ssize >= 12) { /* sceCdRead / sceCdReadDVD */
        uint32_t lsn = rt_lw(c, send + 0);
        uint32_t nsect = rt_lw(c, send + 4);
        uint32_t dst = rt_lw(c, send + 8) & 0x1FFFFFFFu;
        if (nsect > 0 && dst < 0x02000000u) {
            hle_disc_read_lsn(lsn, nsect, (uint8_t *)c->ram + dst);
            { static uint32_t s_cd_log_n = 0; if (++s_cd_log_n <= 32u) LOG("CDVD NCMD read fno=%u lsn=%u nsect=%u -> %08x (%s)\n",
                fno, lsn, nsect, dst, hle_disc_name_of_lsn(lsn)); }
        }
    } else if (fno == 2 && send && ssize >= 12) { /* sceCdReadChain */
        for (uint32_t off = 0; off + 12 <= ssize; off += 12) {
            uint32_t lsn = rt_lw(c, send + off);
            uint32_t nsect = rt_lw(c, send + off + 4);
            uint32_t dst = rt_lw(c, send + off + 8) & 0x1FFFFFFFu;
            if (lsn == 0xFFFFFFFFu) break;
            if (nsect > 0 && dst < 0x02000000u)
                hle_disc_read_lsn(lsn, nsect, (uint8_t *)c->ram + dst);
        }
    } else {
        static uint32_t s_ncmd_other_log = 0;
        if (++s_ncmd_other_log <= 16u)
            LOG("CDVD NCMD fno=%u send=%08x/%u recv=%08x/%u -> 1\n", fno, send, ssize, recv, rsize);
    }
    if (recv && rsize >= 4) rt_sw(c, recv, 1u);
    return 0;
}

static int rpc_cdvd_searchfile(R5900Ctx *c, uint32_t fno, uint32_t mode, uint32_t send, uint32_t ssize,
                               uint32_t recv, uint32_t rsize)
{
    (void)fno; (void)mode;
    char name[256];
    memset(name, 0, sizeof name);
    uint32_t str_addr = send;
    uint32_t dst_fp = send;
    if (send && ssize >= 296) {
        /* Sony libcdvd sceCdLayerSearchFile layout:
         * +0..35: sceCdlFILE result area, +36..291: path, +292: EE result ptr, +296: layer */
        uint32_t ee_ptr = rt_lw(c, send + 292) & 0x1FFFFFFFu;
        if (ee_ptr && ee_ptr < 0x02000000u) dst_fp = ee_ptr;
        if (rt_lb(c, send + 36) != 0) str_addr = send + 36;
    }
    if (str_addr) {
        for (int i = 0; i < 255; i++) {
            uint8_t ch = rt_lb(c, str_addr + (uint32_t)i);
            name[i] = (char)ch;
            if (!ch) break;
        }
    }
    uint32_t lsn = 0, size = 0;
    int found = hle_disc_lookup(name, &lsn, &size);
    LOG("CDVD SEARCHFILE \"%s\" -> found=%d lsn=%u size=%u (dst=%08x)\n", name, found, lsn, size, dst_fp);
    if (found && dst_fp) {
        rt_sw(c, dst_fp + 0, lsn);
        rt_sw(c, dst_fp + 4, size);
        const char *base = name;
        for (const char *p = name; *p; p++)
            if (*p == '\\' || *p == '/') base = p + 1;
        for (int i = 0; i < 16; i++) {
            uint8_t ch = (uint8_t)(i < (int)strlen(base) ? base[i] : 0);
            rt_sb(c, dst_fp + 8 + (uint32_t)i, ch);
        }
        for (int i = 0; i < 8; i++) rt_sb(c, dst_fp + 24 + (uint32_t)i, 0);
    }
    if (recv && rsize >= 4) rt_sw(c, recv, found ? 1u : 0u);
    return 0;
}

static int rpc_loadfile(R5900Ctx *c, uint32_t fno, uint32_t mode,
                        uint32_t send, uint32_t ssize, uint32_t recv, uint32_t rsize)
{
    static int32_t next_mod_id = 0x10;
    (void)mode;
    uint8_t *dst = (recv && (recv & 0x01ffffffu) + 8u <= 0x02000000u)
                   ? (c->ram + (recv & 0x01ffffffu)) : NULL;
    if (fno == 0u || fno == 7u) {
        const char *path = "<buf>";
        if (fno == 0u && send && (send & 0x01ffffffu) + 8u < 0x02000000u) {
            path = (const char *)(c->ram + ((send + 8u) & 0x01ffffffu));
        }
        int32_t id = next_mod_id++;
        int32_t res = 0;
        LOG("LOADFILE fno=%u path='%.96s' -> id=%d res=%d\n", fno, path, id, res);
        if (dst && rsize >= 4u) memcpy(dst, &id, 4);
        if (dst && rsize >= 8u) memcpy(dst + 4, &res, 4);
        return 0;
    }
    if (fno == 255u) {
        static const char ver[4] = "3000";
        LOG("LOADFILE fno=255 (get_version) -> %.4s\n", ver);
        if (dst && rsize >= 4u) memcpy(dst, ver, 4);
        return 0;
    }
    if (fno == 5u || fno == 6u) {
        int32_t id = 0x10;
        LOG("LOADFILE fno=%u (search) -> id=%d\n", fno, id);
        if (dst && rsize >= 4u) memcpy(dst, &id, 4);
        return 0;
    }
    int32_t zero = 0;
    LOG("LOADFILE fno=%u send=%08x/%u recv=%08x/%u -> 0\n", fno, send, ssize, recv, rsize);
    if (dst && rsize >= 4u) memcpy(dst, &zero, 4);
    if (dst && rsize >= 8u) memcpy(dst + 4, &zero, 4);
    return 0;
}

static int rpc_iopheap(R5900Ctx *c, uint32_t fno, uint32_t mode,
                       uint32_t send, uint32_t ssize, uint32_t recv, uint32_t rsize)
{
    static uint32_t heap_cur = 0x00100000u;
    (void)mode;
    uint8_t *src = (send && ssize >= 4u && (send & 0x01ffffffu) + 4u <= 0x02000000u)
                   ? (c->ram + (send & 0x01ffffffu)) : NULL;
    uint8_t *dst = (recv && rsize >= 4u && (recv & 0x01ffffffu) + 4u <= 0x02000000u)
                   ? (c->ram + (recv & 0x01ffffffu)) : NULL;
    uint32_t ret = 0;
    if (fno == 1u || fno == 4u) {
        uint32_t sz = 0x1000u;
        if (src) memcpy(&sz, src, 4);
        ret = heap_cur;
        heap_cur += (sz + 255u) & ~255u;
        LOG("IOPHEAP alloc fno=%u size=0x%x -> 0x%08x\n", fno, sz, ret);
    } else if (fno == 5u || fno == 6u) {
        ret = 0x00100000u;
        LOG("IOPHEAP query_free fno=%u -> 0x%08x\n", fno, ret);
    } else {
        LOG("IOPHEAP fno=%u send=%08x/%u recv=%08x/%u -> 0\n", fno, send, ssize, recv, rsize);
        ret = 0;
    }
    if (dst) memcpy(dst, &ret, 4);
    return 0;
}

void hle_iop_init(void)
{
    hle_pack_iop_init();
    if (!hle_rpc_registered(0x80000900u)) hle_rpc_register(0x80000900u, rpc_libmtap);
    if (!hle_rpc_registered(0x90000200u)) hle_rpc_register(0x90000200u, rpc_dtx);
    if (!hle_rpc_registered(0x80000592u)) hle_rpc_register(0x80000592u, rpc_cdvd_init);
    if (!hle_rpc_registered(0x80000593u)) hle_rpc_register(0x80000593u, rpc_cdvd_scmd);
    if (!hle_rpc_registered(0x80000595u)) hle_rpc_register(0x80000595u, rpc_cdvd_ncmd);
    if (!hle_rpc_registered(0x80000597u)) hle_rpc_register(0x80000597u, rpc_cdvd_searchfile);
    if (!hle_rpc_registered(0x80000006u)) hle_rpc_register(0x80000006u, rpc_loadfile);
    if (!hle_rpc_registered(0x80000003u)) hle_rpc_register(0x80000003u, rpc_iopheap);
}

int hle_rpc_call(R5900Ctx *c, uint32_t rpc_id, uint32_t fno, uint32_t mode, uint32_t send, uint32_t ssize,
                 uint32_t recv, uint32_t rsize)
{
    PZ_SCOPE(rpc);
    for (int i = 0; i < rpc_n; i++)
        if (rpc_srv[i].id == rpc_id) return rpc_srv[i].fn(c, fno, mode, send, ssize, recv, rsize);
    LOG("SIF RPC to unknown server %08x fno %u send %08x/%u recv %08x/%u\n", rpc_id, fno, send, ssize, recv, rsize);
    return -1;
}

void hle_iop_report(void)
{
    hle_pack_iop_report();
}
