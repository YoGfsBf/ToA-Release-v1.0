/* svc_audio_out.c - see svc_audio_out.h. New code. Single producer (game thread) / single consumer (feeder).
 * flush/mute are called from the game thread; the consumer tolerates rd jumping forward (flush moves rd to wr).
 * SVC_MUTANT 4 (negative control): overflow drops the oldest frames instead of the newest. */
#include <string.h>
#include "svc_audio_out.h"

#ifndef SVC_MUTANT
#define SVC_MUTANT 0
#endif

#define LOAD(x) __atomic_load_n(&(x), __ATOMIC_ACQUIRE)
#define STORE(x, v) __atomic_store_n(&(x), (v), __ATOMIC_RELEASE)

void svc_aud_ring_init(SvcAudRing *r) { memset(r, 0, sizeof *r); }

uint32_t svc_aud_ring_level(const SvcAudRing *r) { return LOAD(r->wr) - LOAD(r->rd); }

uint32_t svc_aud_ring_push(SvcAudRing *r, const int16_t *st, uint32_t n)
{
    if (LOAD(r->muted)) { r->muted_drop += n; return 0; }
    uint32_t wr = r->wr, rd = LOAD(r->rd), fr = SVC_AUD_CAP - (wr - rd);
#if SVC_MUTANT == 4
    if (n > fr) {                                   /* drop oldest (test-only; races the consumer on a device) */
        uint32_t need = n > SVC_AUD_CAP ? SVC_AUD_CAP : n;
        if (need > fr) { STORE(r->rd, rd + (need - fr)); r->overflow += need - fr; }
        if (n > SVC_AUD_CAP) { r->overflow += n - SVC_AUD_CAP; st += 2 * (n - SVC_AUD_CAP); n = SVC_AUD_CAP; }
        fr = n;
    }
#endif
    uint32_t k = n < fr ? n : fr;
    for (uint32_t i = 0; i < k; i++) {
        uint32_t s = (wr + i) % SVC_AUD_CAP;
        r->buf[2 * s] = st[2 * i];
        r->buf[2 * s + 1] = st[2 * i + 1];
    }
    STORE(r->wr, wr + k);
    r->overflow += n - k;
    return k;
}

#ifndef TOA_WAVE16_AUDIO_REBUF
#define TOA_WAVE16_AUDIO_REBUF 1
#endif

uint32_t svc_aud_ring_pop(SvcAudRing *r, int16_t *st, uint32_t n)
{
    uint32_t rd = LOAD(r->rd), wr = LOAD(r->wr), lvl = wr - rd;
    int muted = LOAD(r->muted);
#if TOA_AUDIO_TRANSITION_SMOOTH && TOA_WAVE16_AUDIO_REBUF
    /* If already in underrun, wait until at least 2 full grains (1024 frames ~21ms)
     * are buffered before resuming, preventing partial-grain sound/silence chopping. */
    uint32_t k = (muted || (r->in_underrun && lvl < (SVC_AUD_GRAIN * 2u))) ? 0u : (n < lvl ? n : lvl);
#else
    uint32_t k = muted ? 0 : (n < lvl ? n : lvl);
#endif
    for (uint32_t i = 0; i < k; i++) {
        uint32_t s = (rd + i) % SVC_AUD_CAP;
        st[2 * i] = r->buf[2 * s];
        st[2 * i + 1] = r->buf[2 * s + 1];
    }
#if TOA_AUDIO_TRANSITION_SMOOTH
    if (k > 0u) {
        if (r->in_underrun) {
            /* Smooth 64-frame (~1.3ms) fade-in after underrun to prevent pop/click */
            uint32_t fi = (k < 64u) ? k : 64u;
            for (uint32_t i = 0; i < fi; i++) {
                st[2 * i]     = (int16_t)(((int32_t)st[2 * i]     * (int32_t)(i + 1u)) / (int32_t)fi);
                st[2 * i + 1] = (int16_t)(((int32_t)st[2 * i + 1] * (int32_t)(i + 1u)) / (int32_t)fi);
            }
            r->in_underrun = 0;
        }
        r->last_l = st[2 * (k - 1u)];
        r->last_r = st[2 * (k - 1u) + 1u];
    }
    if (k < n) {
        uint32_t rem = n - k;
        uint32_t fo = 0u;
        if (!muted && !r->in_underrun) {
            r->ur_events++;
            r->in_underrun = 1;
            if (r->last_l != 0 || r->last_r != 0) {
                /* Smooth 64-frame (~1.3ms) fade-out to silence to prevent pop/click */
                fo = (rem < 64u) ? rem : 64u;
                for (uint32_t i = 0; i < fo; i++) {
                    int32_t w = (int32_t)(fo - 1u - i);
                    st[2 * (k + i)]     = (int16_t)(((int32_t)r->last_l * w) / (int32_t)fo);
                    st[2 * (k + i) + 1] = (int16_t)(((int32_t)r->last_r * w) / (int32_t)fo);
                }
                r->last_l = 0;
                r->last_r = 0;
            }
        }
        if (rem > fo) memset(st + 2 * (k + fo), 0, (size_t)(rem - fo) * 4u);
    }
#else
    memset(st + 2 * k, 0, (size_t)(n - k) * 4u);
#endif
    if (k) STORE(r->rd, rd + k);
    if (!muted) r->underrun += n - k;
    return k;
}

#ifndef TOA_WAVE16_AUDIO_FLUSH_CUSHION
#define TOA_WAVE16_AUDIO_FLUSH_CUSHION 1
#endif
#if TOA_WAVE16_AUDIO_FLUSH_CUSHION
#define SVC_AUD_FLUSH_CUSHION 8192u /* ~170.7ms silence cushion @ 48kHz (covers ~107ms pre-battle BGM/voice switch) */
#endif

void svc_aud_ring_mute(SvcAudRing *r, int on) { STORE(r->muted, on ? 1 : 0); }
void svc_aud_ring_flush(SvcAudRing *r)
{
#if TOA_WAVE16_AUDIO_FLUSH_CUSHION
    uint32_t wr = r->wr;
    uint32_t rd = LOAD(r->rd);
    if ((wr - rd) + SVC_AUD_FLUSH_CUSHION < SVC_AUD_CAP) {
        uint32_t idx = wr & (SVC_AUD_CAP - 1u);
        uint32_t first = SVC_AUD_CAP - idx;
        if (first >= SVC_AUD_FLUSH_CUSHION) {
            memset(&r->buf[2u * idx], 0, (size_t)SVC_AUD_FLUSH_CUSHION * 4u);
        } else {
            memset(&r->buf[2u * idx], 0, (size_t)first * 4u);
            memset(&r->buf[0], 0, (size_t)(SVC_AUD_FLUSH_CUSHION - first) * 4u);
        }
        STORE(r->wr, wr + SVC_AUD_FLUSH_CUSHION);
        STORE(r->rd, wr);
        return;
    }
#endif
    STORE(r->rd, LOAD(r->wr));
}

#ifdef __vita__
#include <psp2/audioout.h>
#include <psp2/kernel/threadmgr.h>

static SvcAudRing g_ring;
static int g_port = -1;
static SceUID g_thread = -1;
static volatile int g_run;
static SvcAudioPostMixFn g_post_mix = NULL;
static int16_t g_grain[SVC_AUD_GRAIN * 2];

static int feeder(SceSize args, void *argp)
{
    (void)args;
    (void)argp;
    while (LOAD(g_run)) {
        svc_aud_ring_pop(&g_ring, g_grain, SVC_AUD_GRAIN);
        SvcAudioPostMixFn pm = LOAD(g_post_mix);
        if (pm && !LOAD(g_ring.muted)) pm(g_grain, SVC_AUD_GRAIN);
        sceAudioOutOutput(g_port, g_grain);        /* blocks until the previous grain started playing */
    }
    return 0;
}

void svc_audio_out_set_post_mix(SvcAudioPostMixFn fn) { STORE(g_post_mix, fn); }

int svc_audio_out_init(int priority)
{
    svc_aud_ring_init(&g_ring);
    g_port = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_BGM, SVC_AUD_GRAIN, 48000, SCE_AUDIO_OUT_MODE_STEREO);
    if (g_port < 0) return -1;
    g_run = 1;
    g_thread = sceKernelCreateThread("svc_audio_out", feeder, priority ? priority : 64, 0x4000, 0, 0x40000 /* core 2 */, NULL);
    if (g_thread < 0 || sceKernelStartThread(g_thread, 0, NULL) < 0) {
        g_run = 0;
        sceAudioOutReleasePort(g_port);
        g_port = -1;
        return -1;
    }
    return 0;
}

void svc_audio_out_push(const int16_t *st, uint32_t n) { if (g_port >= 0) svc_aud_ring_push(&g_ring, st, n); }
uint32_t svc_audio_out_level(void) { return (g_port >= 0) ? svc_aud_ring_level(&g_ring) : 0u; }
void svc_audio_out_set_mute(int on) { svc_aud_ring_mute(&g_ring, on); }
void svc_audio_out_flush(void) { svc_aud_ring_flush(&g_ring); }
void svc_audio_out_stats(uint64_t *underrun, uint64_t *overflow)
{
    if (underrun) *underrun = g_ring.underrun;
    if (overflow) *overflow = g_ring.overflow;
}
uint32_t svc_audio_out_ur_events(void) { return g_ring.ur_events; }

void svc_audio_out_stop(void)
{
    if (g_port < 0) return;
    STORE(g_run, 0);
    if (g_thread >= 0) {
        sceKernelWaitThreadEnd(g_thread, NULL, NULL);
        sceKernelDeleteThread(g_thread);
        g_thread = -1;
    }
    sceAudioOutReleasePort(g_port);
    g_port = -1;
}
#endif
