#ifndef TOA_SFX_H
#define TOA_SFX_H

#include <stdint.h>

/* Returns 1 if at least one SFX voice is currently active. */
int toa_sfx_has_active(void);

/* Mix active SPU2 ADPCM SFX voices into 48 kHz stereo int32 accumulators. */
void toa_sfx_mix(int32_t *acc_l, int32_t *acc_r, uint32_t n);

/* Core 2 post-mix callback for svc_audio_out feeder thread (48 kHz stereo s16). */
void toa_sfx_mix_post(int16_t *stereo48, uint32_t n);

/* Drain SdmLib's EE command queue (0x006001c4/0x006001c8) and sync voice status masks. */
void toa_sfx_tick(void);

/* Called from hle_iop.c to ensure audio output is initialized. */
void hle_iop_audio_pump(void);

#endif /* TOA_SFX_H */
