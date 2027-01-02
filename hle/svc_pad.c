/* svc_pad.c (Vita) - copy of the services svc_pad.c (base sha in
 * svc_pad.c.base_sha256): the touch layout of a public Vita port (MIT; studied in
 * a controls study - the scheme only, no code copied).
 *
 * The PS2 game keeps its own action table (controller configuration 1): only the physical layer changes - where
 * L2 / R2 / L3 / R3, which the Vita does not have, come from. pad_core and its MAP are untouched: the
 * touch zones still produce PAD_H_REAR_TL / TR / BL / BR, which MAP turns into L2 / R2 / L3 / R3 (the names no longer say
 * which panel).
 *   L2 / R2: rear panel, top half, left / right (front_touch_triggers=1: front panel, top half instead)
 *   L3 / R3: front panel, bottom half, left / right (pad_touch_l3r3=rear: the old rear quadrants)
 *   rear panel, bottom half: nothing (the fingers rest there)
 *   touch_x_margin (panel units, default 100): touches closer to the left / right edge are ignored (palms)
 *   pad_deadzone (0..127 axial, default 32 = 0.25): pad_init's dz
 * ps2rc.cfg keys, read once at init; pad_layout=0 = the original behaviour (four rear quadrants, dead zone 0). */
#include <string.h>
#include <stdlib.h>
#include "svc_pad.h"

#ifndef SVC_MUTANT
#define SVC_MUTANT 0
#endif

uint32_t svc_pad_rear_bits(const SvcTouchSample *t, const SvcPanel *p)
{
    uint32_t b = 0;
    int mx = (p->min_x + p->max_x) / 2, my = (p->min_y + p->max_y) / 2;
    for (int i = 0; i < t->n && i < 8; i++) {
        int left = t->x[i] < mx, top = t->y[i] < my;
        b |= top ? (left ? PAD_H_REAR_TL : PAD_H_REAR_TR) : (left ? PAD_H_REAR_BL : PAD_H_REAR_BR);
    }
    return b;
}

/* the touch zones (pure; host-tested by tests/t_pad065.c) */
typedef struct { int margin, front_triggers, l3r3_front; } SvcTouchCfg;
static uint32_t zone_bits(const SvcTouchSample *t, const SvcPanel *p, int margin, int want_top, uint32_t lbit,
                          uint32_t rbit)
{
    uint32_t b = 0;
    int mx = (p->min_x + p->max_x) / 2, my = (p->min_y + p->max_y) / 2;
    for (int i = 0; i < t->n && i < 8; i++) {
        int top = t->y[i] < my;
        if (top != want_top) continue;
        if (t->x[i] < mx) { if (t->x[i] >= p->min_x + margin) b |= lbit; }
        else if (t->x[i] < p->max_x - margin) b |= rbit;
    }
    return b;
}
uint32_t svc_pad_touch_bits(const SvcTouchSample *front, const SvcTouchSample *back, const SvcPanel *pf,
                            const SvcPanel *pb, const SvcTouchCfg *c)
{
    uint32_t b = 0;
    if (c->front_triggers == 2) {
        b |= zone_bits(front, pf, c->margin, 1, PAD_H_REAR_TL, PAD_H_REAR_TR);
        b |= zone_bits(back, pb, c->margin, 1, PAD_H_REAR_TL, PAD_H_REAR_TR);
    } else if (c->front_triggers) b |= zone_bits(front, pf, c->margin, 1, PAD_H_REAR_TL, PAD_H_REAR_TR);
    else b |= zone_bits(back, pb, c->margin, 1, PAD_H_REAR_TL, PAD_H_REAR_TR);
    if (c->l3r3_front) b |= zone_bits(front, pf, c->margin, 0, PAD_H_REAR_BL, PAD_H_REAR_BR);
    else b |= zone_bits(back, pb, 0, 0, PAD_H_REAR_BL, PAD_H_REAR_BR);   /* the old rear quadrants (no margin) */
    return b;
}

uint16_t svc_pad_compose(PadCore *core, const SvcCtrlSample *s, uint32_t rear_bits, int focus, uint8_t sticks[4])
{
    uint32_t b = s->buttons | rear_bits;
#if SVC_MUTANT == 3
    int f = focus;
#else
    int f = focus && !(b & SVC_CTRL_INTERCEPTED);
#endif
    uint8_t st[4] = {s->lx, s->ly, s->rx, s->ry};
    pad_frame(core, b, st, s->valid, f);
    memcpy(sticks, core->sticks, 4);
    return core->mask;
}

#ifdef __vita__
#include <psp2/ctrl.h>
#include <psp2/touch.h>
#include "hle.h"
#include "hle_cfg.h"

extern uint64_t hle_frame;
static PadCore g_core;
static SvcPanel g_panel = {0, 108, 1919, 889}, g_front = {0, 0, 1919, 1087};
static int g_focus = 1, g_init, g_layout = 1;
static SvcTouchCfg g_tc = {100, 0, 1};
static uint64_t g_last_frame = ~0ull;
static uint16_t g_mask;
static uint8_t g_sticks[4] = {128, 128, 128, 128};
static uint32_t g_raw;
volatile int g_vita_turbo = 0;

static int cfg_int(const char *key, int def, int lo, int hi)
{
    const char *v = hle_cfg_get(key);
    if (!v || !*v) return def;
    int n = atoi(v);
    return n < lo ? lo : n > hi ? hi : n;
}

void svc_pad_vita_init(void)
{
#ifndef TOA_BOTH_TOUCH_TRIGGERS
#define TOA_BOTH_TOUCH_TRIGGERS 1
#endif
    g_layout = cfg_int("pad_layout", 1, 0, 1);
    int dz = g_layout ? cfg_int("pad_deadzone", 12, 0, 127) : 0;
    g_tc.margin = cfg_int("touch_x_margin", 100, 0, 600);
    g_tc.front_triggers = cfg_int("front_touch_triggers", TOA_BOTH_TOUCH_TRIGGERS ? 2 : 1, 0, 2);
    const char *l3 = hle_cfg_get("pad_touch_l3r3");
    g_tc.l3r3_front = !(l3 && !strcmp(l3, "rear"));
    pad_init(&g_core, PAD_PROFILE_LEGACY, dz);
    sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG_WIDE);
    sceTouchSetSamplingState(SCE_TOUCH_PORT_BACK, SCE_TOUCH_SAMPLING_STATE_START);
    SceTouchPanelInfo pi;
    if (sceTouchGetPanelInfo(SCE_TOUCH_PORT_BACK, &pi) >= 0 && pi.maxAaX > pi.minAaX && pi.maxAaY > pi.minAaY)
        g_panel = (SvcPanel){pi.minAaX, pi.minAaY, pi.maxAaX, pi.maxAaY};
    if (g_layout) {
        sceTouchSetSamplingState(SCE_TOUCH_PORT_FRONT, SCE_TOUCH_SAMPLING_STATE_START);
        if (sceTouchGetPanelInfo(SCE_TOUCH_PORT_FRONT, &pi) >= 0 && pi.maxAaX > pi.minAaX && pi.maxAaY > pi.minAaY)
            g_front = (SvcPanel){pi.minAaX, pi.minAaY, pi.maxAaX, pi.maxAaY};
    }
    LOG("vita pad (065): pad_layout=%d (%s); L2/R2 %s top half, L3/R3 %s bottom half, touch_x_margin=%d, "
        "pad_deadzone=%d; rear panel %d..%d x %d..%d, front %d..%d x %d..%d\n", g_layout,
        g_layout ? "touch zones" : "rear quadrants",
        (g_tc.front_triggers == 2) ? "front+rear" : (g_tc.front_triggers ? "front" : "rear"),
        g_tc.l3r3_front ? "front" : "rear", g_tc.margin, dz, g_panel.min_x, g_panel.max_x, g_panel.min_y,
        g_panel.max_y, g_front.min_x, g_front.max_x, g_front.min_y, g_front.max_y);
    g_init = 1;
}

void svc_pad_set_focus(int focus) { g_focus = focus; }
uint32_t svc_pad_last_buttons(void) { return g_raw; }

static void touch_read(int port, SvcTouchSample *t)
{
    SceTouchData td;
    t->n = 0;
    if (sceTouchPeek(port, &td, 1) > 0) {
        t->n = td.reportNum > 8 ? 8 : (int)td.reportNum;
        for (int i = 0; i < t->n; i++) { t->x[i] = td.report[i].x; t->y[i] = td.report[i].y; }
    }
}

#include "toa_overlay.h"

static uint32_t g_touch_zb;
static int g_ovl_combo_prev = 0;
static uint64_t g_ovl_last_frame = ~0ull;
volatile uint64_t g_pad_last_user_btn_frame = 0ull;
extern volatile int g_toa_auto_advance;
extern volatile uint64_t g_voice_adv_arm_frame;
extern int rc_overlay_current;

#ifndef TOA_WAVE27_PAD_EDGE_LATCH
#define TOA_WAVE27_PAD_EDGE_LATCH 1 /* Scan full sceCtrl ring buffer by timeStamp so quick Cross/Circle taps between <60 FPS frames never drop */
#endif
#ifndef TOA_WAVE30_TITLE_RESET_COMBO
#define TOA_WAVE30_TITLE_RESET_COMBO 1 /* Hold L + R + Start + Select (~0.5s) -> native CTO7APP Return to Title Screen (State 1) */
#endif
#if TOA_WAVE30_TITLE_RESET_COMBO
static uint64_t g_sr_last_frame = ~0ull;
static uint32_t g_sr_hold_frames = 0u;
static int g_sr_latched = 0;
#endif
#if TOA_WAVE27_PAD_EDGE_LATCH
static uint64_t g_ctrl_last_ts = 0ull;
static uint32_t g_ctrl_prev_hw = 0u;
static uint32_t g_ctrl_prev_delivered = 0u;
static uint32_t g_ctrl_next_latch = 0u;
static uint64_t g_ctrl_frame_id = ~0ull;
static uint32_t g_ctrl_frame_rising = 0u;
static uint32_t g_ctrl_frame_suppress = 0u;
#endif

uint16_t svc_pad_vita_read(uint8_t sticks[4])
{
    if (!g_init) svc_pad_vita_init();
    /* Always peek hardware buttons/sticks fresh on every scePadRead (~5us); throttle touch panels to once per hle_frame */
    SceCtrlData c;
    memset(&c, 0, sizeof c);
#if TOA_WAVE27_PAD_EDGE_LATCH
    SceCtrlData cbuf[16];
    int r = sceCtrlPeekBufferPositive(0, cbuf, 16);
    if (r > 0) {
        if (r > 16) r = 16;
        int latest_i = 0;
        for (int i = 1; i < r; i++) {
            if (cbuf[i].timeStamp > cbuf[latest_i].timeStamp) latest_i = i;
        }
        c = cbuf[latest_i];
        if (g_ctrl_last_ts == 0ull) {
            g_ctrl_last_ts = c.timeStamp;
            g_ctrl_prev_hw = c.buttons;
            g_ctrl_frame_id = hle_frame;
            g_ctrl_frame_rising = 0u;
            g_ctrl_frame_suppress = 0u;
        } else if (hle_frame != g_ctrl_frame_id) {
            int idx[16], n_new = 0;
            for (int i = 0; i < r; i++) {
                if (cbuf[i].timeStamp > g_ctrl_last_ts) idx[n_new++] = i;
            }
            for (int i = 1; i < n_new; i++) {
                int key = idx[i], j = i - 1;
                while (j >= 0 && cbuf[idx[j]].timeStamp > cbuf[key].timeStamp) {
                    idx[j + 1] = idx[j];
                    j--;
                }
                idx[j + 1] = key;
            }
            uint32_t rising = g_ctrl_next_latch;
            g_ctrl_next_latch = 0u;
            uint32_t saw_zero = 0u;
            for (int k = 0; k < n_new; k++) {
                uint32_t b = cbuf[idx[k]].buttons;
                saw_zero |= ~b;
                rising |= (b & ~g_ctrl_prev_hw);
                g_ctrl_prev_hw = b;
            }
            if (n_new > 0) g_ctrl_last_ts = cbuf[idx[n_new - 1]].timeStamp;
            const uint32_t mash_mask = SCE_CTRL_CROSS | SCE_CTRL_CIRCLE | SCE_CTRL_TRIANGLE | SCE_CTRL_SQUARE;
            uint32_t remash = g_ctrl_prev_delivered & saw_zero & rising & mash_mask;
            g_ctrl_frame_suppress = remash;
            g_ctrl_next_latch = remash;
            g_ctrl_frame_rising = rising & ~remash;
            g_ctrl_frame_id = hle_frame;
        }
        c.buttons = (c.buttons | g_ctrl_frame_rising) & ~g_ctrl_frame_suppress;
    }
#else
    int r = sceCtrlPeekBufferPositive(0, &c, 1);
#endif
    SvcCtrlSample s = {c.buttons, c.lx, c.ly, c.rx, c.ry, r > 0};
    g_raw = r > 0 ? c.buttons : 0;

#if TOA_WAVE30_TITLE_RESET_COMBO
    const uint32_t sr_mask = SCE_CTRL_LTRIGGER | SCE_CTRL_RTRIGGER | SCE_CTRL_START | SCE_CTRL_SELECT;
    int soft_reset = (r > 0 && (c.buttons & sr_mask) == sr_mask);
    if (hle_frame != g_sr_last_frame) {
        g_sr_last_frame = hle_frame;
        if (soft_reset) {
            if (!g_sr_latched && ++g_sr_hold_frames >= 20u) {
                g_sr_latched = 1;
                if (hle_ram) {
                    uint32_t g_app = gw(0x005D7808u);
                    if (g_app >= 0x00100000u && g_app < 0x01F00000u) {
                        uint16_t cur_mode = gh(g_app + 0x3ACu);
                        uint16_t state = (uint16_t)(cur_mode & 0xFFFu);
                        if (state != 0u && state != 1u && state != 12u) {
                            uint32_t g_btl = gw(0x005D780Cu);
                            if (state == 8u && g_btl >= 0x00100000u && g_btl < 0x01F00000u) {
                                /* Battle: trigger native Game Over teardown (0x00119330 -> State 12 -> Title) */
                                hle_ram[(g_btl + 75u) & 0x01FFFFFFu] = 0u;
                                sw_(g_btl + 40u, 1u);
                                sw_(g_btl + 0u, 1u);
                                LOG("SOFT_RESET: battle state=8 -> Game Over (12) -> Title\n");
                            } else {
                                if (state == 9u && g_btl >= 0x00100000u && g_btl < 0x01F00000u) {
                                    /* World Map: trigger native cleanup (0x002C89F0) before State 12 */
                                    sw_(g_btl + 76u, 1u);
                                }
                                /* Route through State 12 (Game Over), which runs native 0x002B42D0 teardown before Title (1) */
                                sh_(g_app + 0x3AEu, cur_mode);
                                sh_(g_app + 0x3ACu, 12u);
                                LOG("SOFT_RESET: state=%u (mode=0x%04x) -> Game Over (12) -> Title\n", (unsigned)state, (unsigned)cur_mode);
                            }
                            hle_plat_log_flush();
                        }
                    }
                }
            }
        } else {
            g_sr_hold_frames = 0u;
            g_sr_latched = 0;
        }
    }
#else
    int soft_reset = 0;
#endif

#ifndef TOA_NO_OVERLAY
    /* SELECT + L toggles the native Cheat Menu / Sidequest Tracker overlay */
    int ovl_held = (r > 0 && (c.buttons & (SCE_CTRL_SELECT | SCE_CTRL_LTRIGGER)) == (SCE_CTRL_SELECT | SCE_CTRL_LTRIGGER));
#if TOA_WAVE30_TITLE_RESET_COMBO
    if (soft_reset) {
        if (g_toa_overlay_open) toa_overlay_toggle();
    } else if (ovl_held && !g_ovl_combo_prev && !(c.buttons & (SCE_CTRL_START | SCE_CTRL_RTRIGGER))) {
        toa_overlay_toggle();
    }
    g_ovl_combo_prev = ovl_held;
#else
    if (ovl_held && !g_ovl_combo_prev) {
        toa_overlay_toggle();
    }
    g_ovl_combo_prev = ovl_held;
#endif
#endif

    if (g_toa_overlay_open) {
        if (hle_frame != g_ovl_last_frame) {
            g_ovl_last_frame = hle_frame;
            if (r > 0) toa_overlay_input(c.buttons);
        }
#if TOA_WAVE27_PAD_EDGE_LATCH
        g_ctrl_prev_delivered = 0u;
        g_ctrl_next_latch = 0u;
        g_ctrl_frame_rising = 0u;
        g_ctrl_frame_suppress = 0u;
#endif
        g_vita_turbo = 0;
        s.buttons = 0;
        s.lx = s.ly = s.rx = s.ry = 128;
        g_touch_zb = 0;
        g_mask = svc_pad_compose(&g_core, &s, 0, g_focus, g_sticks);
        memcpy(sticks, g_sticks, 4);
        return g_mask;
    }
#if TOA_WAVE27_PAD_EDGE_LATCH
    g_ctrl_prev_delivered = (r > 0) ? c.buttons : 0u;
#endif

    /* Track physical user presses so manual skips never double-advance */
    if (r > 0 && (c.buttons & (SCE_CTRL_CROSS | SCE_CTRL_CIRCLE | SCE_CTRL_START | SCE_CTRL_TRIANGLE |
                               SCE_CTRL_SQUARE | SCE_CTRL_UP | SCE_CTRL_DOWN | SCE_CTRL_LEFT | SCE_CTRL_RIGHT))) {
        g_pad_last_user_btn_frame = hle_frame;
    }
    /* Pass 40: Hold SELECT + R = Cutscene Turbo (uncap VBlank + auto-pulse Cross) */
    int turbo = (!soft_reset && r > 0 && (c.buttons & (SCE_CTRL_SELECT | SCE_CTRL_RTRIGGER)) == (SCE_CTRL_SELECT | SCE_CTRL_RTRIGGER));
    g_vita_turbo = turbo;
    if (turbo) {
        g_voice_adv_arm_frame = 0ull;
        s.buttons &= ~(SCE_CTRL_SELECT | SCE_CTRL_RTRIGGER);
        if ((hle_frame & 2ull) == 0ull) s.buttons |= SCE_CTRL_CROSS;
    } else if (g_voice_adv_arm_frame != 0ull) {
        int stick_moved = (r > 0) && (abs((int)c.lx - 128) > 36 || abs((int)c.ly - 128) > 36);
        if (!g_toa_auto_advance || rc_overlay_current == 1 || stick_moved ||
            g_pad_last_user_btn_frame >= g_voice_adv_arm_frame) {
            static uint32_t s_aa_clog = 0;
            if (s_aa_clog < 32u) {
                s_aa_clog++;
                LOG("AUTO_ADV: cancel en=%d ov=%d stk=%d btn=%d\n",
                    g_toa_auto_advance, rc_overlay_current, stick_moved,
                    (g_pad_last_user_btn_frame >= g_voice_adv_arm_frame));
            }
            g_voice_adv_arm_frame = 0ull;
        } else {
            uint64_t dt = (hle_frame >= g_voice_adv_arm_frame) ? (hle_frame - g_voice_adv_arm_frame) : 0ull;
            /* Wait 32 VBlanks (~0.53s) so Vita audio ring (~170ms) + text typing finish cleanly;
             * if dialogue wasn't ready yet, send one gentle retry pulse at ~1.25s before disarming */
            if ((dt >= 32ull && dt < 38ull) || (dt >= 75ull && dt < 81ull)) {
                s.buttons |= SCE_CTRL_CROSS;
            } else if (dt >= 81ull) {
                static uint32_t s_aa_plog = 0;
                if (s_aa_plog < 32u) { s_aa_plog++; LOG("AUTO_ADV: pulsed Cross f=%llu\n", (unsigned long long)hle_frame); }
                g_voice_adv_arm_frame = 0ull;
            }
        }
    }
    if (hle_frame != g_last_frame) {
        g_last_frame = hle_frame;
        SvcTouchSample tb = {0, {0}, {0}}, tf = {0, {0}, {0}};
        touch_read(SCE_TOUCH_PORT_BACK, &tb);
        if (g_layout) {
            if (g_tc.front_triggers || g_tc.l3r3_front) touch_read(SCE_TOUCH_PORT_FRONT, &tf);
            g_touch_zb = svc_pad_touch_bits(&tf, &tb, &g_front, &g_panel, &g_tc);
        } else g_touch_zb = svc_pad_rear_bits(&tb, &g_panel);
    }
#ifndef TOA_RSTICK_L2R2_MAP
#define TOA_RSTICK_L2R2_MAP 0
#endif
    uint32_t zb = g_touch_zb;
#if TOA_RSTICK_L2R2_MAP
    /* Disabled by default: in ToA, PS2 L2 outside battle is Confirm/Talk (same as X),
     * so mapping right-stick left -> L2 caused right-stick left to press X. */
    if (r > 0 && rc_overlay_current != 1) {
        if (c.rx < 84)       zb |= PAD_H_REAR_TL;
        else if (c.rx > 172) zb |= PAD_H_REAR_TR;
    }
#endif
#if TOA_WAVE30_TITLE_RESET_COMBO
    /* Swallow combo buttons while held so holding L+R+Start+Select doesn't open menus/pause */
    if (soft_reset) {
        s.buttons &= ~sr_mask;
    }
#endif
    g_mask = svc_pad_compose(&g_core, &s, zb, g_focus, g_sticks);
    memcpy(sticks, g_sticks, 4);
    return g_mask;
}
#endif
