/* svc_audio_out.h - audio output: SPSC ring of 48 kHz stereo s16 frames -> feeder -> sceAudioOut (Vita). */
#ifndef SVC_AUDIO_OUT_H
#define SVC_AUDIO_OUT_H

#include <stdint.h>

#ifndef TOA_AUDIO_TRANSITION_SMOOTH
#define TOA_AUDIO_TRANSITION_SMOOTH 1
#endif

#if TOA_AUDIO_TRANSITION_SMOOTH
#define SVC_AUD_CAP 65536u          /* frames (~1.365s @ 48kHz; absorbs scene/battle load stalls) */
#else
#define SVC_AUD_CAP 16384u          /* frames */
#endif
#define SVC_AUD_GRAIN 512u          /* frames per sceAudioOutOutput (~10.7ms; prevents Core 2 choppiness under 60 FPS load) */

typedef struct {
    int16_t buf[SVC_AUD_CAP * 2];
    volatile uint32_t rd, wr;      /* frame counters (wr - rd = level) */
    volatile int muted;
    uint64_t overflow, muted_drop, underrun;
    uint32_t ur_events;
    int16_t  last_l, last_r;
    uint8_t  in_underrun;
} SvcAudRing;

void svc_aud_ring_init(SvcAudRing *r);
uint32_t svc_aud_ring_level(const SvcAudRing *r);
uint32_t svc_aud_ring_push(SvcAudRing *r, const int16_t *st, uint32_t n);          /* producer; returns accepted */
uint32_t svc_aud_ring_pop(SvcAudRing *r, int16_t *st, uint32_t n);                 /* consumer; fills n, returns taken */
void svc_aud_ring_mute(SvcAudRing *r, int on);
void svc_aud_ring_flush(SvcAudRing *r);

#ifdef __vita__
typedef void (*SvcAudioPostMixFn)(int16_t *stereo48, uint32_t frames);
int svc_audio_out_init(int priority);              /* 0 = ok; opens BGM 48k stereo, starts the feeder */
void svc_audio_out_set_post_mix(SvcAudioPostMixFn fn);
void svc_audio_out_push(const int16_t *stereo48, uint32_t frames);   /* the engine sink */
uint32_t svc_audio_out_level(void);
void svc_audio_out_set_mute(int on);
void svc_audio_out_flush(void);
void svc_audio_out_stop(void);
void svc_audio_out_stats(uint64_t *underrun, uint64_t *overflow);
uint32_t svc_audio_out_ur_events(void);
#endif

#endif
