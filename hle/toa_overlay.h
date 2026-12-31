#ifndef TOA_OVERLAY_H
#define TOA_OVERLAY_H

#include <stdint.h>

extern volatile int g_toa_overlay_open;
extern volatile int g_toa_auto_advance;
extern volatile int g_toa_60fps_field;
extern volatile int g_voice_ahx_active;
extern volatile uint64_t g_voice_adv_arm_frame;
extern volatile uint64_t g_pad_last_user_btn_frame;

void toa_apply_60fps_field_live(void);
void toa_overlay_toggle(void);
void toa_overlay_input(uint32_t vita_buttons);
void toa_overlay_tick(void);
void toa_overlay_draw(void);

#endif
