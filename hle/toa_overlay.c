/* toa_overlay.c — Native PS Vita In-Game Overlay for Tales of the Abyss (SLUS-21386)
 *   - Hotkey: SELECT + L to open/close (consumes game inputs while open)
 *   - Tab 0: Cheat Menu & QoL (persisted to ux0:data/toa/cheats.dat)
 *   - Tab 1: Chronological Missable Sidequest Tracker (36 quests, persisted to ux0:data/toa/sidequests.dat)
 *   - Tab 2: Catalyst Weapons (Fell Arms) Live Stat Tracker
 *   - Tab 3: Combat & Controls Upgrade (L-Hold Arte Set B + Learnable FoF Skills, ux0:data/toa/combat.dat)
 *   - Zero FPS overhead when closed (single flag check + optional cheat/combat tick).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <psp2/ctrl.h>
#include "hle.h"
#include "r5900_rt.h"
#include "hle_memcard.h"
#include "gxv.h"
#include "toa_overlay.h"
#include "toa_lang.h"

#ifndef TOA_OVERLAY_I18N
#define TOA_OVERLAY_I18N 1
#endif

extern uint32_t svc_pad_last_buttons(void);

volatile int g_toa_overlay_open = 0;
volatile int g_toa_auto_advance = 1;
extern volatile uint64_t g_voice_adv_arm_frame;

#ifdef TOA_NO_OVERLAY
/* Clean 1.0 VPK build: no added overlay menus, cheats, or combat overrides.
 * Auto-Advance Voiced Text (g_toa_auto_advance = 1) stays active. */
void toa_overlay_toggle(void) {}
void toa_overlay_input(uint32_t btn) { (void)btn; }
void toa_overlay_tick(void) {}
void toa_overlay_draw(void) {}
extern void __real_ov1_fn_00662f60(R5900Ctx *c);
extern void __real_ov1_fn_00663030(R5900Ctx *c);
extern void __real_ov1_fn_0069b310(R5900Ctx *c);
extern void __real_fn_0028cd20(R5900Ctx *c);
extern void __real_fn_002e4b80(R5900Ctx *c);
extern void __real_ov1_fn_0067e650(R5900Ctx *c);
extern void __real_ov1_fn_0064f3c0(R5900Ctx *c);
extern void __real_ov1_fn_0064cbf0(R5900Ctx *c);
extern void __real_ov1_fn_0067bc70(R5900Ctx *c);
extern void __real_fn_00371100(R5900Ctx *c);
void __wrap_ov1_fn_00662f60(R5900Ctx *c) { __real_ov1_fn_00662f60(c); }
void __wrap_ov1_fn_00663030(R5900Ctx *c) { __real_ov1_fn_00663030(c); }
void __wrap_ov1_fn_0069b310(R5900Ctx *c) { __real_ov1_fn_0069b310(c); }
void __wrap_fn_0028cd20(R5900Ctx *c)     { __real_fn_0028cd20(c); }
void __wrap_fn_002e4b80(R5900Ctx *c)     { __real_fn_002e4b80(c); }
void __wrap_ov1_fn_0067e650(R5900Ctx *c) { __real_ov1_fn_0067e650(c); }
void __wrap_ov1_fn_0064f3c0(R5900Ctx *c) { __real_ov1_fn_0064f3c0(c); }
void __wrap_ov1_fn_0064cbf0(R5900Ctx *c) { __real_ov1_fn_0064cbf0(c); }
void __wrap_ov1_fn_0067bc70(R5900Ctx *c) { __real_ov1_fn_0067bc70(c); }
void __wrap_fn_00371100(R5900Ctx *c)     { __real_fn_00371100(c); }
#else

/* --------------------------------------------------------------------------
 * Compact 5x7 uppercase/lowercase/symbol bitmap font (ASCII 32..126)
 * Each glyph is 7 rows of 5 bits (MSB = bit 4 on left), rendered into 8x8 cells.
 * -------------------------------------------------------------------------- */
static const uint8_t s_font5x7[95][7] = {
    {0x00,0x00,0x00,0x00,0x00,0x00,0x00}, /* 32 ' ' */
    {0x04,0x04,0x04,0x04,0x04,0x00,0x04}, /* 33 '!' */
    {0x0A,0x0A,0x00,0x00,0x00,0x00,0x00}, /* 34 '"' */
    {0x0A,0x1F,0x0A,0x0A,0x1F,0x0A,0x00}, /* 35 '#' */
    {0x04,0x0F,0x14,0x0E,0x05,0x1E,0x04}, /* 36 '$' */
    {0x18,0x19,0x02,0x04,0x08,0x13,0x03}, /* 37 '%' */
    {0x0C,0x12,0x14,0x08,0x15,0x12,0x0D}, /* 38 '&' */
    {0x04,0x04,0x00,0x00,0x00,0x00,0x00}, /* 39 ''' */
    {0x02,0x04,0x08,0x08,0x08,0x04,0x02}, /* 40 '(' */
    {0x08,0x04,0x02,0x02,0x02,0x04,0x08}, /* 41 ')' */
    {0x00,0x0A,0x04,0x1F,0x04,0x0A,0x00}, /* 42 '*' */
    {0x00,0x04,0x04,0x1F,0x04,0x04,0x00}, /* 43 '+' */
    {0x00,0x00,0x00,0x00,0x00,0x04,0x08}, /* 44 ',' */
    {0x00,0x00,0x00,0x1F,0x00,0x00,0x00}, /* 45 '-' */
    {0x00,0x00,0x00,0x00,0x00,0x06,0x06}, /* 46 '.' */
    {0x01,0x01,0x02,0x04,0x08,0x10,0x10}, /* 47 '/' */
    {0x0E,0x11,0x13,0x15,0x19,0x11,0x0E}, /* 48 '0' */
    {0x04,0x0C,0x04,0x04,0x04,0x04,0x0E}, /* 49 '1' */
    {0x0E,0x11,0x01,0x02,0x04,0x08,0x1F}, /* 50 '2' */
    {0x1F,0x02,0x04,0x02,0x01,0x11,0x0E}, /* 51 '3' */
    {0x02,0x06,0x0A,0x12,0x1F,0x02,0x02}, /* 52 '4' */
    {0x1F,0x10,0x1E,0x01,0x01,0x11,0x0E}, /* 53 '5' */
    {0x06,0x08,0x10,0x1E,0x11,0x11,0x0E}, /* 54 '6' */
    {0x1F,0x01,0x02,0x04,0x08,0x08,0x08}, /* 55 '7' */
    {0x0E,0x11,0x11,0x0E,0x11,0x11,0x0E}, /* 56 '8' */
    {0x0E,0x11,0x11,0x0F,0x01,0x02,0x0C}, /* 57 '9' */
    {0x00,0x06,0x06,0x00,0x06,0x06,0x00}, /* 58 ':' */
    {0x00,0x06,0x06,0x00,0x06,0x04,0x08}, /* 59 ';' */
    {0x02,0x04,0x08,0x10,0x08,0x04,0x02}, /* 60 '<' */
    {0x00,0x00,0x1F,0x00,0x1F,0x00,0x00}, /* 61 '=' */
    {0x08,0x04,0x02,0x01,0x02,0x04,0x08}, /* 62 '>' */
    {0x0E,0x11,0x01,0x02,0x04,0x00,0x04}, /* 63 '?' */
    {0x0E,0x11,0x17,0x15,0x17,0x10,0x0E}, /* 64 '@' */
    {0x0E,0x11,0x11,0x1F,0x11,0x11,0x11}, /* 65 'A' */
    {0x1E,0x11,0x11,0x1E,0x11,0x11,0x1E}, /* 66 'B' */
    {0x0E,0x11,0x10,0x10,0x10,0x11,0x0E}, /* 67 'C' */
    {0x1C,0x12,0x11,0x11,0x11,0x12,0x1C}, /* 68 'D' */
    {0x1F,0x10,0x10,0x1E,0x10,0x10,0x1F}, /* 69 'E' */
    {0x1F,0x10,0x10,0x1E,0x10,0x10,0x10}, /* 70 'F' */
    {0x0E,0x11,0x10,0x17,0x11,0x11,0x0F}, /* 71 'G' */
    {0x11,0x11,0x11,0x1F,0x11,0x11,0x11}, /* 72 'H' */
    {0x0E,0x04,0x04,0x04,0x04,0x04,0x0E}, /* 73 'I' */
    {0x07,0x02,0x02,0x02,0x02,0x12,0x0C}, /* 74 'J' */
    {0x11,0x12,0x14,0x18,0x14,0x12,0x11}, /* 75 'K' */
    {0x10,0x10,0x10,0x10,0x10,0x10,0x1F}, /* 76 'L' */
    {0x11,0x1B,0x15,0x15,0x11,0x11,0x11}, /* 77 'M' */
    {0x11,0x19,0x15,0x13,0x11,0x11,0x11}, /* 78 'N' */
    {0x0E,0x11,0x11,0x11,0x11,0x11,0x0E}, /* 79 'O' */
    {0x1E,0x11,0x11,0x1E,0x10,0x10,0x10}, /* 80 'P' */
    {0x0E,0x11,0x11,0x11,0x15,0x12,0x0D}, /* 81 'Q' */
    {0x1E,0x11,0x11,0x1E,0x14,0x12,0x11}, /* 82 'R' */
    {0x0F,0x10,0x10,0x0E,0x01,0x01,0x1E}, /* 83 'S' */
    {0x1F,0x04,0x04,0x04,0x04,0x04,0x04}, /* 84 'T' */
    {0x11,0x11,0x11,0x11,0x11,0x11,0x0E}, /* 85 'U' */
    {0x11,0x11,0x11,0x11,0x11,0x0A,0x04}, /* 86 'V' */
    {0x11,0x11,0x11,0x15,0x15,0x1B,0x11}, /* 87 'W' */
    {0x11,0x11,0x0A,0x04,0x0A,0x11,0x11}, /* 88 'X' */
    {0x11,0x11,0x0A,0x04,0x04,0x04,0x04}, /* 89 'Y' */
    {0x1F,0x01,0x02,0x04,0x08,0x10,0x1F}, /* 90 'Z' */
    {0x0E,0x08,0x08,0x08,0x08,0x08,0x0E}, /* 91 '[' */
    {0x10,0x10,0x08,0x04,0x02,0x01,0x01}, /* 92 '\' */
    {0x0E,0x02,0x02,0x02,0x02,0x02,0x0E}, /* 93 ']' */
    {0x04,0x0A,0x11,0x00,0x00,0x00,0x00}, /* 94 '^' */
    {0x00,0x00,0x00,0x00,0x00,0x00,0x1F}, /* 95 '_' */
    {0x08,0x04,0x00,0x00,0x00,0x00,0x00}, /* 96 '`' */
    {0x00,0x00,0x0E,0x01,0x0F,0x11,0x0F}, /* 97 'a' */
    {0x10,0x10,0x1E,0x11,0x11,0x11,0x1E}, /* 98 'b' */
    {0x00,0x00,0x0E,0x10,0x10,0x11,0x0E}, /* 99 'c' */
    {0x01,0x01,0x0F,0x11,0x11,0x11,0x0F}, /* 100 'd' */
    {0x00,0x00,0x0E,0x11,0x1F,0x10,0x0E}, /* 101 'e' */
    {0x06,0x08,0x1E,0x08,0x08,0x08,0x08}, /* 102 'f' */
    {0x00,0x00,0x0F,0x11,0x0F,0x01,0x0E}, /* 103 'g' */
    {0x10,0x10,0x1E,0x11,0x11,0x11,0x11}, /* 104 'h' */
    {0x04,0x00,0x0C,0x04,0x04,0x04,0x0E}, /* 105 'i' */
    {0x02,0x00,0x06,0x02,0x02,0x12,0x0C}, /* 106 'j' */
    {0x10,0x10,0x12,0x14,0x18,0x14,0x12}, /* 107 'k' */
    {0x0C,0x04,0x04,0x04,0x04,0x04,0x0E}, /* 108 'l' */
    {0x00,0x00,0x1A,0x15,0x15,0x11,0x11}, /* 109 'm' */
    {0x00,0x00,0x1E,0x11,0x11,0x11,0x11}, /* 110 'n' */
    {0x00,0x00,0x0E,0x11,0x11,0x11,0x0E}, /* 111 'o' */
    {0x00,0x00,0x1E,0x11,0x1E,0x10,0x10}, /* 112 'p' */
    {0x00,0x00,0x0F,0x11,0x0F,0x01,0x01}, /* 113 'q' */
    {0x00,0x00,0x16,0x19,0x10,0x10,0x10}, /* 114 'r' */
    {0x00,0x00,0x0F,0x10,0x0E,0x01,0x1E}, /* 115 's' */
    {0x08,0x08,0x1E,0x08,0x08,0x09,0x06}, /* 116 't' */
    {0x00,0x00,0x11,0x11,0x11,0x13,0x0D}, /* 117 'u' */
    {0x00,0x00,0x11,0x11,0x11,0x0A,0x04}, /* 118 'v' */
    {0x00,0x00,0x11,0x11,0x15,0x15,0x0A}, /* 119 'w' */
    {0x00,0x00,0x11,0x0A,0x04,0x0A,0x11}, /* 120 'x' */
    {0x00,0x00,0x11,0x11,0x0F,0x01,0x0E}, /* 121 'y' */
    {0x00,0x00,0x1F,0x02,0x04,0x08,0x1F}, /* 122 'z' */
    {0x02,0x04,0x04,0x08,0x04,0x04,0x02}, /* 123 '{' */
    {0x04,0x04,0x04,0x04,0x04,0x04,0x04}, /* 124 '|' */
    {0x08,0x04,0x04,0x02,0x04,0x04,0x08}, /* 125 '}' */
    {0x00,0x08,0x15,0x02,0x00,0x00,0x00}, /* 126 '~' */
};

/* --------------------------------------------------------------------------
 * SLUS-21386 Verified RAM Addresses
 * -------------------------------------------------------------------------- */
#define ADDR_GALD         0x006D2C10u
#define ADDR_GRADE        0x0070F91Cu
#define ADDR_LUKE_HAIR    0x006D29B2u /* 0x80=Long, 0xA0=Short */
#define ADDR_CHAR_BASE    0x006D2F00u
#define CHAR_STRIDE       0x350u
#define NUM_CHARS         7
#define OFF_LVL           0x00u
#define OFF_TITLES        0x04u
#define OFF_EXP           0x08u
#define OFF_HP            0x0Cu
#define OFF_TP            0x10u
#define OFF_HP2           0x14u
#define OFF_TP2           0x18u
#define OFF_MAX_HP        0x54u
#define OFF_MAX_TP        0x58u
#define OFF_PATK          0x5Cu
#define OFF_FATK          0x64u
#define OFF_CCORE         0x80u  /* uint32_t equipped Capacity Core ID (cobj+0x90; 0=None, 92..121, 121=Tutti) */
#define OFF_EQUIP_ARTES   0x90u  /* 4 x uint16_t directional Circle Arte slots (O, Up+O, Dn+O, L/R+O) */
#define OFF_ARTES         0x9Cu
#define OFF_ARTE_USES     0xA8u  /* 36 x uint16_t per-character Arte usage counts */
#define NUM_ARTE_USES     36
#define OFF_OVL           0x310u
#define OFF_COOK_BASE     0x315u /* 20 recipe mastery bytes (0..30; 30 = 3 stars) */
#define NUM_RECIPES       20
#define ADDR_KILLS_BASE   0x006D4A28u
#define ADDR_TUTTI_CORE   0x006D2CB8u
#define TUTTI_CORE_ID     121u   /* 0x79: gs(0x6D2860)+991+121 = 0x006D2CB8 */
#define ADDR_PARTY_SLOTS  0x006D2EC1u /* save(0x6D2860)+1633: 8 party slots (0..3 active, 4..7 bench; 1..7 char IDs, 0=empty) */
#define ADDR_ENEMY_FLAGS  0x0070F924u /* gs(0x6D2860)+0x3D0C4: 320 enemy Magic Lens flags (fn_002300d0/f0: 0x02|0x20|0x40=0x62) */
#define NUM_ENEMIES       320

/* --------------------------------------------------------------------------
 * Cheat Menu State (persisted to ux0:data/toa/cheats.dat)
 * -------------------------------------------------------------------------- */
#define CHEAT_INF_HP      (1u << 0)
#define CHEAT_INF_TP      (1u << 1)
#define CHEAT_MAX_OVL     (1u << 2)
#define CHEAT_GOD_STATS   (1u << 3)
#define CHEAT_MAX_GALD    (1u << 4)
#define CHEAT_MAX_GRADE   (1u << 5)
#define CHEAT_MAX_RECIPE  (1u << 6)
#define CHEAT_AUTO_LENS   (1u << 7)
#define CHEAT_NO_AUTO_ADV (1u << 8) /* inverted: 0 = Auto-Advance Voiced Text ON by default */
#define CHEAT_60FPS_FIELD (1u << 9) /* Batch 4A: 60 FPS Field with dt=1/60 (default OFF) */
#define CHEAT_DROP_STEAL  (1u << 10) /* 100% enemy item drop & steal success rate */
#define CHEAT_SOLO_MODE   (1u << 11) /* Solo battle mode (Slot 1 only; restores party after) */
#define CHEAT_1HP_ENEMY   (1u << 12) /* 1-Hit KO: locks all living battle enemies to 1 HP */
#define CHEAT_SMART_ITEMS       (1u << 13) /* AI executes requested battle items immediately (no 3s delay/cooldown) */
#define CHEAT_MULTI_TUTTI       (1u << 14) /* Allows any number of party members to equip Tutti in C.Core menu */
#define CHEAT_1HP_PARTY         (1u << 15) /* Party 1 HP Challenge: drops living party to 1 HP; restores on OFF */
#define CHEAT_EXPANDED_AI_ITEMS (1u << 16) /* AI uses Life/Panacea/Stone Bottles, Lemon/Pine/Miracle Gels, Specific/Treat */

typedef struct {
    uint32_t magic;
    uint32_t flags;
    int32_t  hair_mode; /* 0=Normal, 1=Long, 2=Short */
    int32_t  save_bank; /* 0..7 = Virtual MC Bank 1..8 (400 save slots) */
} CheatSave;

#define CHEAT_MAGIC  0x544F4143u
#define SQ_MAGIC     0x544F4153u
#define COMBAT_MAGIC 0x544F4142u

typedef struct {
    uint32_t magic;
    uint8_t  set_b_en;           /* 1 = Hold L in battle for Arte Set B */
    uint8_t  fof_free;           /* 0 = require 50+ Arte uses (Vesperia style), 1 = Free */
    uint8_t  ai_mode;            /* 0 = Vanilla, 1 = Active (Smart), 2 = Aggressive (Zero Idle) */
    uint8_t  pad;
    uint16_t set_b[NUM_CHARS][4];/* per-char Set B Arte IDs (0 = keep Set A) */
} CombatSave;

static CheatSave  s_cheats = { CHEAT_MAGIC, 0u, 0, 0 };
static int        s_hair_orig_saved = 0;
static uint8_t    s_hair_orig_val   = 0x80u;
static int        s_party_1hp_saved = 0;
static uint32_t   s_party_1hp_backup[NUM_CHARS];
static uint32_t   s_party_1hp_backup2[NUM_CHARS];
static CombatSave s_combat = { COMBAT_MAGIC, 0u, 0u, 0u, 0u, {{0}} };
static int        s_set_b_active = 0;
static uint16_t   s_set_a_backup[NUM_CHARS][4];
static uint64_t   s_sq_done = 0ull;       /* bitmask for up to 64 sidequests */
static uint64_t   s_sq_auto = 0ull;       /* bits auto-detected from SLUS-21386 RAM */
static uint64_t   s_sq_manual_off = 0ull; /* user manually unchecked an auto quest */
static int        s_cheated_cores = 0;    /* guard: don't auto-check Nebilim after All Cores cheat */
static int        s_sync_div = 0;
static int        s_loaded = 0;

/* Overlay UI state */
#ifdef TOA_TRACKERS_ONLY
static int s_tab = 1;         /* 1=Quests, 2=Catalysts (Trackers-Only release) */
#else
static int s_tab = 0;         /* 0=Cheats, 1=Quests, 2=Catalysts, 3=Combat */
#endif
static int s_cheat_cur = 0;
static int s_cheat_scr = 0;
static int s_sq_cur = 0;
static int s_sq_scr = 0;
static int s_sq_filter = 0;   /* 0=All, 1=Todo, 2=Act 1, 3=Act 2, 4=Act 3 */
static int s_cat_cur = 0;
static int s_cbt_char = 0;    /* 0..6 selected character on Combat tab */
static int s_cbt_cur = 0;     /* 0..7 selected row on Combat tab */
static char s_toast[80] = "";
static int  s_toast_ttl = 0;

static uint32_t s_prev_btn = 0;
static int      s_rep_timer = 0;
static int      s_font_tex = 0;

typedef struct {
    const char *name;
    const char *desc;
    uint32_t    flag;   /* non-zero = continuous toggle; 0 = action */
    int         action; /* action id when flag == 0 */
} CheatItem;

enum {
    ACT_LANGUAGE = 1,
    ACT_SAVE_BANK,
    ACT_AUTO_ADV,
    ACT_60FPS_FIELD,
    ACT_HAIR,
    ACT_HEAL,
    ACT_ADD_EXP,
    ACT_RESET_LV1_KEEP,
    ACT_RESET_LV1_FULL,
    ACT_ADD_GALD,
    ACT_REFILL_TOOLS,
    ACT_REFILL_FOOD,
    ACT_ALL_CORES,
    ACT_EQUIP_TUTTI,
    ACT_MAX_FS,
    ACT_MAX_FSC_LVLS,
    ACT_ALL_ARTES,
    ACT_ALL_TITLES,
    ACT_BOOST_KILLS,
    ACT_PARTY_0,
    ACT_PARTY_1,
    ACT_PARTY_2,
    ACT_PARTY_3,
};

#ifndef TOA_SHOW_60FPS_FIELD_TOGGLE
#define TOA_SHOW_60FPS_FIELD_TOGGLE 0
#endif
#ifndef TOA_LEVEL1_RESET_CHEATS
#define TOA_LEVEL1_RESET_CHEATS 1
#endif
#ifndef TOA_EXPANDED_AI_ITEMS_HOOK
#define TOA_EXPANDED_AI_ITEMS_HOOK 1
#endif

static const CheatItem s_cheat_items[] = {
    {"Language / Idioma / Langue",    "Switches overlay & lang/<code>/ patch language (auto-saved)", 0, ACT_LANGUAGE},
    {"Auto-Advance Voiced Text",      "Auto-advances dialogue boxes right after voice audio ends", 0, ACT_AUTO_ADV},
#if TOA_SHOW_60FPS_FIELD_TOGGLE
    {"60 FPS Field (Beta)",           "Unlocks 60 FPS in towns & fields with dt=1/60 (toggle live)", 0, ACT_60FPS_FIELD},
#endif
    {"Save Card Bank (400 Slots)",    "Cycles 8 virtual memory cards (50 slots each; B1=default)", 0, ACT_SAVE_BANK},
    {"100% Drop & Steal Rate",        "Guarantees enemy item drops & 100% steal success",         CHEAT_DROP_STEAL, 0},
    {"1-Hit KO (Enemies 1 HP)",       "Drops all living enemies in battle to 1 HP (toggle live)",  CHEAT_1HP_ENEMY,  0},
    {"Party 1 HP (Restores on OFF)",  "Drops living party members to 1 HP; restores HP when OFF",  CHEAT_1HP_PARTY,  0},
    {"Smart AI Items (No Delay)",     "Skips AI item request countdown & battle item cooldown",    CHEAT_SMART_ITEMS, 0},
#if TOA_EXPANDED_AI_ITEMS_HOOK
    {"Expanded AI Items (Life/Gels)", "AI uses Life/Panacea/Stone Bottles, Lemon/Pine/Miracle Gels", CHEAT_EXPANDED_AI_ITEMS, 0},
#endif
    {"Everyone Can Equip Tutti",      "Lets multiple party members equip Tutti in C.Core menu",    CHEAT_MULTI_TUTTI, 0},
    {"Solo Battle Mode (Leader Only)","Fight battles solo as Slot 1; full party restores after",  CHEAT_SOLO_MODE,  0},
    {"Party Swap: Slot 1 (Leader)",   "Cycles any character (incl. Asch) into Battle Slot 1",     0, ACT_PARTY_0},
    {"Party Swap: Slot 2",            "Cycles any character or Empty into Battle Slot 2",         0, ACT_PARTY_1},
    {"Party Swap: Slot 3",            "Cycles any character or Empty into Battle Slot 3",         0, ACT_PARTY_2},
    {"Party Swap: Slot 4",            "Cycles any character or Empty into Battle Slot 4",         0, ACT_PARTY_3},
    {"Instant Max Recipe Mastery",    "Cooking any recipe once jumps it to 3 stars (30 cooks)",   CHEAT_MAX_RECIPE, 0},
    {"Auto-Identify Enemies (Lens)",  "Unlocks Magic Lens data for all 320 enemies (hold R1)",   CHEAT_AUTO_LENS,  0},
    {"Infinite HP (All Party)",       "Locks party HP to each character's Max HP",                CHEAT_INF_HP,     0},
    {"Infinite TP (All Party)",       "Locks party TP to each character's Max TP",                CHEAT_INF_TP,     0},
    {"Always Max Overlimit",          "Keeps Overlimit gauge full (1000) for all 7 chars",        CHEAT_MAX_OVL,    0},
    {"God Mode (9999 HP / 999 TP)",   "Boosts current & Max HP/TP to 9999 / 999",                 CHEAT_GOD_STATS,  0},
    {"Max Gald (9,999,999)",          "Locks Gald at 9,999,999",                                  CHEAT_MAX_GALD,   0},
    {"Max Grade (99,999.99)",         "Locks Grade at maximum for Grade Shop",                    CHEAT_MAX_GRADE,  0},
    {"Luke Hair Style",               "Cycles Normal / Long Hair / Short Hair live",              0, ACT_HAIR},
    {"Full Party Heal (HP + TP)",     "One-shot: restores all 7 characters to full HP/TP",        0, ACT_HEAL},
    {"+10,000 EXP (All Party)",       "One-shot: adds 10,000 EXP to all 7 characters",            0, ACT_ADD_EXP},
#if TOA_LEVEL1_RESET_CHEATS
    {"Reset Party to Lv.1 (Keep Stats)","One-shot: Lv.1 & 0 EXP for all 7; keeps stats for Tutti", 0, ACT_RESET_LV1_KEEP},
    {"Reset Party to Lv.1 (Base Stats)","One-shot: true Lv.1 reset (EXP, base stats & C.Core bonus)",0, ACT_RESET_LV1_FULL},
#endif
    {"+100,000 Gald",                 "One-shot: adds 100,000 Gald",                              0, ACT_ADD_GALD},
    {"Refill Gels & Tools (x15)",     "One-shot: sets all Gels, Bottles & Herbs to 15",           0, ACT_REFILL_TOOLS},
    {"Refill Food Ingredients (x15)", "One-shot: sets all cooking ingredients to 15",             0, ACT_REFILL_FOOD},
    {"Unlock All Capacity Cores",     "One-shot: adds x1 of every C.Core (incl. Tutti)",          0, ACT_ALL_CORES},
    {"Equip Tutti on Everyone",       "One-shot: unlocks & equips Tutti on all 7 characters",       0, ACT_EQUIP_TUTTI},
    {"Max FS Chambers (x98 All 4)",   "One-shot: sets Carmine/Cobalt/Grass/Sunlight to 98",       0, ACT_MAX_FS},
    {"Max FSC Levels (All Artes)",    "One-shot: maxes all 4 FS Chamber levels (Lv5) on all artes", 0, ACT_MAX_FSC_LVLS},
    {"Unlock All Artes (All 7)",      "One-shot: unlocks all artes for all 7 characters",         0, ACT_ALL_ARTES},
    {"Unlock All Titles (All 7)",     "One-shot: unlocks all titles for all 7 characters",        0, ACT_ALL_TITLES},
    {"Boost Catalyst Kills (+1000)",  "One-shot: adds +1000 kills to all 7 (Catalyst power)",     0, ACT_BOOST_KILLS},
};
#define NUM_CHEAT_ITEMS ((int)(sizeof(s_cheat_items) / sizeof(s_cheat_items[0])))

/* --------------------------------------------------------------------------
 * Chronological Missable Sidequest Tracker (36 Milestones across Acts 1-3)
 * -------------------------------------------------------------------------- */
typedef struct {
    uint8_t     act;        /* 1, 2, or 3 */
    uint8_t     missable;   /* 1 = strict cutoff */
    uint32_t    auto_addr;  /* verified SLUS-21386 inventory/key-item byte (0 = manual) */
    uint32_t    auto_addr2; /* optional secondary verified byte (OR'd with auto_addr) */
    uint8_t     auto_guard; /* 1 = skip if Unlock All Cores cheat was used */
    const char *title;
    const char *window;
    const char *loc;
    const char *reward;
} Sidequest;

static const Sidequest s_quests[] = {
    /* ACT 1 */
    {1, 1, 0u,          0u,          0, "Engeve: Apple Thief & Rose",       "First Engeve visit (before Cheagle Woods)",    "Engeve Inn & Grocery",         "Scene + early Food items"},
    {1, 1, 0x006D2E74u, 0u,          0, "Collector's Book (Start)",         "Kaitzur Port / Baticul (before Akzeriuth)",    "Kaitzur Port -> Engeve",       "Collector's Book + Titles [AUTO]"},
    {1, 1, 0x006D2E4Du, 0u,          0, "Sword Dancer 1",                   "Coral Castle (after Arietta -> Akzeriuth)",    "Coral Castle 2F Red Sword",    "Dark Seal + unlocks SD 2 [AUTO]"},
    {1, 1, 0x006D2E76u, 0u,          0, "Baticul Port: Character Disc",     "First Baticul arrival (Port)",                 "Baticul Port",                 "Character Disc Key Item [AUTO]"},
    {1, 1, 0u,          0u,          0, "Baticul: Natalia's Childhood",     "First Baticul visit (before Factory)",         "Baticul Castle / Inn",         "Natalia backstory chain"},
    {1, 1, 0x006D2EAFu, 0u,          0, "Guy's Swordsmanship (Hod Reg.)",   "Desert Oasis / Fabre Manor (before Akzeriuth)","Desert Oasis Bar (Gee)",       "Hod Citizen Registry [AUTO]"},
    {1, 1, 0x006D2EB1u, 0u,          0, "Luke: Arcana Albertis / Pere",     "Baticul Fabre Manor -> Port Merchant",         "Fabre Manor / Baticul Port",   "Arcana Albertis + Demon Fist [AUTO]"},
    {1, 1, 0u,          0u,          0, "Chesedonia: Ant Lion Man (Pt 1)",  "First Chesedonia visit (before Akzeriuth)",    "Chesedonia North Plaza",       "Starts Ant Lion Man / Doll"},
    {1, 1, 0u,          0u,          0, "Cecille & Frings (Pt 1)",          "Kaitzur Naval Port (before Akzeriuth)",        "Kaitzur Port (talk Frings)",   "Unlocks Luke/Guy Titles"},
    /* ACT 2 */
    {2, 0, 0x006D2E37u, 0u,          0, "Yulia City: Tear's Pendant",       "First Yulia City arrival",                     "Yulia City (Tear's room)",     "Tear's Pendant + Hymns [AUTO]"},
    {2, 0, 0u,          0u,          0, "Belkend: First Fonon Lab",         "First Belkend visit",                          "Belkend Lab (Hencken)",        "Starts Jade Fonist chain"},
    {2, 1, 0u,          0u,          0, "Grand Chokmah: Jade's Past (1)",   "After Malkuth audience (before St. Binah)",    "Peony's Palace",               "Unlocks Necromancer Title"},
    {2, 1, 0u,          0u,          0, "St. Binah: McGovern's Request",    "Before St. Binah falls into Qliphoth",         "St. Binah Plaza / Inn",        "St. Binah rebuilding chain"},
    {2, 0, 0x006D2E8Eu, 0x006D2E8Fu, 0, "Sheridan: Albiore Upgrades",       "After getting Albiore (Act 2/3)",              "Sheridan Port (Aston)",        "Greater/Refined Flightstone [AUTO]"},
    {2, 0, 0x006D2E9Fu, 0u,          0, "Keterburg: Spa Membership",        "First Keterburg Hotel visit (Act 2+)",         "Keterburg Hotel Spa",          "Spa Membership + Swimsuits [AUTO]"},
    {2, 1, 0u,          0u,          0, "Nebilim's Crag (Start Catalysts)", "First Keterburg visit (before Absorp. Gate)",  "Keterburg Gov. Mansion",       "Starts Catalyst / Nebilim"},
    {2, 1, 0x006D2E4Eu, 0u,          0, "Sword Dancer 2",                   "After Albiore -> BEFORE Absorption Gate!",     "Theo Forest (near Keterburg)", "Demon's Seal + unlocks SD 3 [AUTO]"},
    {2, 1, 0u,          0u,          0, "Daath: Tear's Fonic Hymns",        "Act 2 after Daath Cathedral",                  "Daath Cathedral / Library",    "Extra Tear Fonic Hymns"},
    {2, 0, 0x006D2E93u, 0x006D2E94u, 0, "Baticul Coliseum (Arena)",         "Opens in Act 2 after Baticul return",          "Baticul Coliseum",             "Bronze/Gold Medal + Titles [AUTO]"},
    {2, 1, 0x006D2E9Au, 0u,          0, "Grand Chokmah: Key of Darkness",   "After Peace Treaty (Dark Wings scene)",        "Grand Chokmah (near Bar)",     "Key of Darkness [AUTO]"},
    {2, 1, 0u,          0u,          0, "Cecille & Frings (Pt 2)",          "Act 2 after Peace Treaty talks",               "Kaitzur / Chesedonia",         "Continues C&F chain"},
    {2, 0, 0u,          0u,          0, "Chesedonia: Din's Shop",           "Act 2 onwards (craft requests)",               "Chesedonia South Market",      "Rare Cores & Accessories"},
    {2, 1, 0u,          0u,          0, "Engeve: Guy's Center Arte",        "Outer Lands return (before Absorp. Gate)",     "Engeve / Hod events",          "Guy learns Center + Title"},
    /* ACT 3 */
    {3, 1, 0x006D2D1Eu, 0u,          0, "Sword Dancer 3 (Final)",           "Act 3 (requires SD 1 & SD 2 defeated)",        "Isle of Feres North Beach",    "Ultimatus (Luke's sword) [AUTO]"},
    {3, 0, 0x006D2D23u, 0u,          0, "Catalyst 1: Nebilim (Luke)",       "Act 3 (after Nebilim start)",                  "Meggiora Highlands (Blade Rex)","Luke Catalyst Sword [AUTO]"},
    {3, 0, 0x006D2D24u, 0u,          0, "Catalyst 2: Lost Celesti (Guy)",   "Act 3 (after Nebilim start)",                  "Grand Chokmah (Peony)",        "Guy Catalyst Sword [AUTO]"},
    {3, 0, 0x006D2D46u, 0u,          0, "Catalyst 3: Heart of Chaos (Ani)", "Act 3 (after Nebilim start)",                  "Daath Cathedral (Florian)",    "Anise Catalyst Staff [AUTO]"},
    {3, 0, 0x006D2D47u, 0u,          0, "Catalyst 4: Unicorn Horn (Tear)",  "Act 3 (after Nebilim start)",                  "Eldrant (post-boss chest)",    "Tear Catalyst Staff [AUTO]"},
    {3, 0, 0x006D2D67u, 0u,          0, "Catalyst 5: Blood Pain (Jade)",    "Act 3 (after Nebilim start)",                  "St. Binah (Glenn / Rappig)",   "Jade Catalyst Spear [AUTO]"},
    {3, 0, 0x006D2D83u, 0u,          0, "Catalyst 6: Holy Quelquatl (Nat)", "Act 3 (after Nebilim start)",                  "Baticul Abandoned Factory",    "Natalia Catalyst Bow [AUTO]"},
    {3, 0, 0x006D2CB8u, 0u,          1, "Nebilim Boss (Mt. Roneal)",        "Act 3 (with all 6 Catalysts -> Peony)",        "Mt. Roneal Summit",            "Awakened Catalysts + Tutti [AUTO]"},
    {3, 0, 0x006D2D8Fu, 0u,          0, "Nam Cobanda & Ant Lion Man",       "Act 3 (fly with Albiore)",                     "NW Island / Chesedonia",       "Ant Lion Man Doll + Skits [AUTO]"},
    {3, 1, 0x006D2D7Fu, 0u,          0, "Natalia: Gallant Barrage & Bow",   "Act 3 (before Eldrant finale)",                "Baticul Castle (Ingobert)",    "Elven Bow + Gallant Barrage [AUTO]"},
    {3, 1, 0u,          0u,          0, "Guy: Sigmun / Brilliant Overlord", "Act 3 (after Hod / Miyagi)",                   "Sheridan / Grand Chokmah",     "Guy 2nd Mystic Arte"},
    {3, 0, 0u,          0u,          0, "Luke & Tear: 2nd Mystic Artes",    "Act 3 / NG+ (Eldrant & Yulia City)",           "Eldrant / Yulia City",         "Lost Fon Drive / Fortune Arc"},
    {3, 0, 0x006D2EB0u, 0u,          0, "Replica Facility (NG+ Bonus)",     "New Game+ Act 3 (after Tower of Rem)",         "Ortion Cavern Strange Fac.",   "Replica God-Generals Boss [AUTO]"},
};
#define NUM_QUESTS ((int)(sizeof(s_quests) / sizeof(s_quests[0])))

/* --------------------------------------------------------------------------
 * Catalyst Weapons (Fell Arms) Live Stat Tracker (SLUS-21386)
 * -------------------------------------------------------------------------- */
typedef struct {
    int         char_idx;  /* 0=Luke, 1=Tear, 2=Jade, 3=Anise, 4=Guy, 5=Natalia */
    int         quest_idx; /* matching index in s_quests[] */
    uint32_t    item_addr; /* inventory byte address */
    const char *owner;
    const char *weapon;
    const char *loc;
} CatalystInfo;

static const CatalystInfo s_catalysts[6] = {
    {0, 24, 0x006D2D23u, "Luke",    "Nebilim",        "Meggiora Highlands (defeat Blade Rex)"},
    {4, 25, 0x006D2D24u, "Guy",     "Lost Celesti",   "Grand Chokmah (Peony after Keterburg)"},
    {1, 27, 0x006D2D47u, "Tear",    "Unicorn Horn",   "Eldrant (chest after boss path)"},
    {3, 26, 0x006D2D46u, "Anise",   "Heart of Chaos", "Daath Cathedral (Florian / 5 glyphs)"},
    {2, 28, 0x006D2D67u, "Jade",    "Blood Pain",     "St. Binah (Glenn / Rappig event)"},
    {5, 29, 0x006D2D83u, "Natalia", "Holy Quelquatl", "Baticul Abandoned Factory (Mieu Wings)"},
};

/* --------------------------------------------------------------------------
 * Combat Upgrade: Curated Arte & FoF Change Catalog (SLUS-21386 Verified IDs)
 * -------------------------------------------------------------------------- */
typedef struct {
    uint16_t    id;
    uint8_t     is_fof;
    const char *name;
} ArteDef;

static const char *s_char_names[NUM_CHARS] = {
    "Luke", "Tear", "Jade", "Anise", "Guy", "Natalia", "Asch"
};

static const ArteDef s_artes_luke[] = {
    {0,   0, "(Keep Set A)"},
    {5,   1, "Lightning Tiger Blade"}, {7,   1, "Burning Havoc"},
    {9,   1, "Rending Quake"},         {11,  1, "Frigid Blast"},
    {13,  1, "Coil"},                  {15,  1, "Shadow Fury"},
    {17,  1, "Guardian Frost"},        {19,  1, "Light Blast"},
    {21,  1, "Devil's Maw"},
    {29,  0, "Demon Fist"},            {27,  0, "Raging Havoc"},
    {28,  0, "Rending Blast"},         {14,  0, "Swallow Fury"},
    {4,   0, "Fang Blade"},            {6,   0, "Havoc Strike"},
    {8,   0, "Rending Thrust"},        {10,  0, "Fang Blade Havoc"},
    {16,  0, "Guardian Field"},        {18,  0, "Steel"},
};

static const ArteDef s_artes_tear[] = {
    {0,   0, "(Keep Set A)"},
    {37,  1, "Frozen Hammer"},         {39,  1, "Inlay Nocturne"},
    {41,  1, "Fatal Circle"},          {43,  1, "Searing Sorrow"},
    {51,  1, "Regenerate"},            {53,  1, "Witchcraft"},
    {57,  1, "Flamme Rouge"},          {59,  1, "Cluster Raid"},
    {61,  1, "Meditation"},            {63,  1, "Fairy Circle"},
    {60,  0, "First Aid"},             {48,  0, "Nightmare"},
    {50,  0, "Healing Circle"},        {56,  0, "Eclair de Larmes"},
    {58,  0, "Holy Lance"},            {62,  0, "Revitalize"},
};

static const ArteDef s_artes_jade[] = {
    {0,   0, "(Keep Set A)"},
    {71,  1, "Lightning Tempest"},     {73,  1, "Crushing Spear"},
    {75,  1, "Goring Hell"},           {77,  1, "Mighty Deluge"},
    {79,  1, "Photon"},                {83,  1, "Eruption"},
    {85,  1, "Frigid Coffin"},         {87,  1, "Icicle Rain"},
    {89,  1, "Divine Saber"},          {91,  1, "Explosion"},
    {93,  1, "Raging Mist"},           {95,  1, "Flare Tornado"},
    {97,  1, "Gravity Well"},
    {72,  0, "Sonic Spear"},           {78,  0, "Energy Blast"},
    {84,  0, "Splash"},                {88,  0, "Thunder Blade"},
};

static const ArteDef s_artes_anise[] = {
    {0,   0, "(Keep Set A)"},
    {105, 1, "Stone Dragon Ascent"},   {107, 1, "Lightning Punishment"},
    {109, 1, "Fire Dragon Blast"},     {111, 1, "Frigid Raptor"},
    {113, 1, "Brutal Torrent"},        {115, 1, "Cyclone Blaze"},
    {117, 1, "Gungnir A Go Go"},       {123, 1, "Crimson Riot"},
    {125, 1, "Maelstrom"},             {127, 1, "Spark Wave"},
    {129, 1, "Rock Mountain"},         {131, 1, "Happy Light"},
    {119, 0, "Mighty Charge"},         {120, 0, "Eagle Dive"},
    {121, 0, "Surge Breaker"},         {122, 0, "Bloody Howling"},
};

static const ArteDef s_artes_guy[] = {
    {0,   0, "(Keep Set A)"},
    {137, 1, "Infernal Torrent"},      {139, 1, "Frigid Moon"},
    {141, 1, "Dragon Tempest"},        {143, 1, "Wyrm Wrath"},
    {145, 1, "Focus"},                 {147, 1, "Thunder Beast"},
    {149, 1, "Searing Gale"},          {151, 1, "Eternal Quake"},
    {153, 1, "Final Glacier"},
    {136, 0, "Demon Fang"},            {138, 0, "Crescent Strike"},
    {140, 0, "Tiger Blade"},           {142, 0, "Void Tempest"},
    {146, 0, "Beast"},                 {148, 0, "Tempest"},
};

static const ArteDef s_artes_natalia[] = {
    {0,   0, "(Keep Set A)"},
    {167, 1, "Voltaic Line"},          {169, 1, "Blast Edge"},
    {171, 1, "Astral Laser"},          {173, 1, "Quake Stroke"},
    {175, 1, "Blue Embrace"},          {179, 1, "Healing Wind"},
    {181, 1, "Restore"},               {183, 1, "Angel's Breath"},
    {185, 1, "Aqua Protection"},       {187, 1, "Blaze Emitter"},
    {189, 1, "Anti-Magic"},            {191, 1, "Purify"},
    {195, 1, "Phalanx"},
    {166, 0, "Piercing Line"},         {178, 0, "Heal"},
    {180, 0, "Cure"},                  {182, 0, "Revive"},
};

static const ArteDef *s_char_artes[NUM_CHARS] = {
    s_artes_luke, s_artes_tear, s_artes_jade, s_artes_anise,
    s_artes_guy, s_artes_natalia, s_artes_luke
};

static const int s_char_arte_cnt[NUM_CHARS] = {
    (int)(sizeof(s_artes_luke)    / sizeof(s_artes_luke[0])),
    (int)(sizeof(s_artes_tear)    / sizeof(s_artes_tear[0])),
    (int)(sizeof(s_artes_jade)    / sizeof(s_artes_jade[0])),
    (int)(sizeof(s_artes_anise)   / sizeof(s_artes_anise[0])),
    (int)(sizeof(s_artes_guy)     / sizeof(s_artes_guy[0])),
    (int)(sizeof(s_artes_natalia) / sizeof(s_artes_natalia[0])),
    (int)(sizeof(s_artes_luke)    / sizeof(s_artes_luke[0])),
};

static uint16_t char_max_arte_uses(int c)
{
    if (!hle_ram || c < 0 || c >= NUM_CHARS) return 0u;
    uint32_t base = ADDR_CHAR_BASE + (uint32_t)c * CHAR_STRIDE + OFF_ARTE_USES;
    uint16_t mx = 0u;
    for (int i = 0; i < NUM_ARTE_USES; i++) {
        uint16_t u = gh(base + (uint32_t)i * 2u);
        if (u <= 9999u && u > mx) mx = u;
    }
    return mx;
}

static int char_fof_unlocked(int c)
{
    if (s_combat.fof_free) return 1;
    return char_max_arte_uses(c) >= 50u;
}

static const ArteDef *find_arte_def(int c, uint16_t id)
{
    if (c < 0 || c >= NUM_CHARS) return NULL;
    const ArteDef *arr = s_char_artes[c];
    int n = s_char_arte_cnt[c];
    for (int i = 0; i < n; i++) if (arr[i].id == id) return &arr[i];
    return NULL;
}

static void restore_set_a(void)
{
    if (!s_set_b_active) return;
    if (hle_ram) {
        for (int c = 0; c < NUM_CHARS; c++) {
            uint32_t base = ADDR_CHAR_BASE + (uint32_t)c * CHAR_STRIDE + OFF_EQUIP_ARTES;
            for (int s = 0; s < 4; s++)
                sh_(base + (uint32_t)s * 2u, s_set_a_backup[c][s]);
        }
    }
    s_set_b_active = 0;
}

/* --------------------------------------------------------------------------
 * Persistence (ux0:data/toa/cheats.dat, sidequests.dat & combat.dat)
 * -------------------------------------------------------------------------- */
static void load_state(void)
{
    if (s_loaded) return;
    s_loaded = 1;
    FILE *f = NULL;
#ifdef TOA_TRACKERS_ONLY
    memset(&s_cheats, 0, sizeof(s_cheats));
    memset(&s_combat, 0, sizeof(s_combat));
    g_toa_auto_advance = 1;
    g_toa_60fps_field  = 0;
#else
    f = fopen("ux0:data/toa/cheats.dat", "rb");
    if (f) {
        CheatSave tmp;
        memset(&tmp, 0, sizeof(tmp));
        size_t n = fread(&tmp, 1, sizeof(tmp), f);
        if (n >= 12 && tmp.magic == CHEAT_MAGIC) {
            if (tmp.save_bank < 0 || tmp.save_bank >= 8) tmp.save_bank = 0;
            s_cheats = tmp;
        }
        fclose(f);
    }
    g_toa_auto_advance = ((s_cheats.flags & CHEAT_NO_AUTO_ADV) == 0u);
#if TOA_SHOW_60FPS_FIELD_TOGGLE
    g_toa_60fps_field  = ((s_cheats.flags & CHEAT_60FPS_FIELD) != 0u);
#else
    g_toa_60fps_field  = 0;
#endif
    if (s_cheats.save_bank > 0) hle_mc_set_bank(s_cheats.save_bank);
#endif
    f = fopen("ux0:data/toa/sidequests.dat", "rb");
    if (f) {
        uint32_t m = 0;
        uint64_t b = 0;
        if (fread(&m, 4, 1, f) == 1 && fread(&b, 8, 1, f) == 1 && m == SQ_MAGIC) s_sq_done = b;
        fclose(f);
    }
#ifdef TOA_TRACKERS_ONLY
    return;
#endif
    f = fopen("ux0:data/toa/combat.dat", "rb");
    if (f) {
        CombatSave tmp;
        memset(&tmp, 0, sizeof(tmp));
        if (fread(&tmp, 1, sizeof(tmp), f) == sizeof(tmp) && tmp.magic == COMBAT_MAGIC) {
            if (tmp.ai_mode > 2u) tmp.ai_mode = 0u;
            s_combat = tmp;
        }
        fclose(f);
    }
}

static void save_cheats(void)
{
    FILE *f = fopen("ux0:data/toa/cheats.dat", "wb");
    if (f) {
        s_cheats.magic = CHEAT_MAGIC;
        fwrite(&s_cheats, sizeof(s_cheats), 1, f);
        fclose(f);
    }
}

static void save_sidequests(void)
{
    FILE *f = fopen("ux0:data/toa/sidequests.dat", "wb");
    if (f) {
        uint32_t m = SQ_MAGIC;
        fwrite(&m, 4, 1, f);
        fwrite(&s_sq_done, 8, 1, f);
        fclose(f);
    }
}

static void save_combat(void)
{
    FILE *f = fopen("ux0:data/toa/combat.dat", "wb");
    if (f) {
        s_combat.magic = COMBAT_MAGIC;
        fwrite(&s_combat, sizeof(s_combat), 1, f);
        fclose(f);
    }
}

static void set_toast(const char *msg)
{
    snprintf(s_toast, sizeof(s_toast), "%s", msg);
    s_toast_ttl = 120;
}

static int game_ram_ready(void)
{
    if (!hle_ram) return 0;
    uint32_t luke_mhp = gw(ADDR_CHAR_BASE + OFF_MAX_HP);
    return (luke_mhp >= 50u && luke_mhp <= 99999u);
}

/* --------------------------------------------------------------------------
 * Filtered Sidequest List Helper
 * -------------------------------------------------------------------------- */
static int build_sq_list(int *out_idx)
{
    int n = 0;
    for (int i = 0; i < NUM_QUESTS; i++) {
        int done = (int)((s_sq_done >> i) & 1ull);
        if (s_sq_filter == 1 && done) continue;
        if (s_sq_filter == 2 && s_quests[i].act != 1) continue;
        if (s_sq_filter == 3 && s_quests[i].act != 2) continue;
        if (s_sq_filter == 4 && s_quests[i].act != 3) continue;
        out_idx[n++] = i;
    }
    return n;
}

/* --------------------------------------------------------------------------
 * Cheat Actions & Per-Frame Tick
 * -------------------------------------------------------------------------- */
static void run_cheat_action(int act)
{
    if (act == ACT_AUTO_ADV) {
        s_cheats.flags ^= CHEAT_NO_AUTO_ADV;
        g_toa_auto_advance = ((s_cheats.flags & CHEAT_NO_AUTO_ADV) == 0u);
        if (!g_toa_auto_advance) g_voice_adv_arm_frame = 0ull;
        save_cheats();
        set_toast(g_toa_auto_advance ? "Auto-Advance Voiced Text: ON" : "Auto-Advance Voiced Text: OFF");
        return;
    }
    if (act == ACT_60FPS_FIELD) {
        s_cheats.flags ^= CHEAT_60FPS_FIELD;
        g_toa_60fps_field = ((s_cheats.flags & CHEAT_60FPS_FIELD) != 0u);
        toa_apply_60fps_field_live();
        save_cheats();
        set_toast(g_toa_60fps_field ? "60 FPS Field: ON (dt=1/60)" : "60 FPS Field: OFF (30 FPS stock)");
        return;
    }
    if (act == ACT_LANGUAGE) {
        int nl = toa_lang_cycle(1);
        char msg[64];
        snprintf(msg, sizeof(msg), "Lang: %s [%s]", toa_lang_name(nl), toa_lang_tag());
        set_toast(msg);
        return;
    }
    if (act == ACT_SAVE_BANK) {
        int nxt = (s_cheats.save_bank + 1) % 8;
        if (!hle_mc_set_bank(nxt)) {
            set_toast("Save card busy - wait for I/O to finish!");
            return;
        }
        s_cheats.save_bank = nxt;
        save_cheats();
        char msg[64];
        snprintf(msg, sizeof(msg), "Save Bank %d/8 active (%s)",
                 nxt + 1, nxt == 0 ? "Default MC" : "Extra MC");
        set_toast(msg);
        return;
    }
    if (act == ACT_HAIR) {
        s_cheats.hair_mode = (s_cheats.hair_mode + 1) % 3;
        save_cheats();
        if (game_ram_ready()) {
            if (s_cheats.hair_mode == 0) {
                if (s_hair_orig_saved) {
                    sb_(ADDR_LUKE_HAIR, s_hair_orig_val);
                    s_hair_orig_saved = 0;
                }
            } else {
                if (!s_hair_orig_saved) {
                    s_hair_orig_val = gb(ADDR_LUKE_HAIR);
                    s_hair_orig_saved = 1;
                }
                sb_(ADDR_LUKE_HAIR, s_cheats.hair_mode == 1 ? 0x80u : 0xA0u);
            }
        }
        set_toast(s_cheats.hair_mode == 0 ? "Luke Hair: Normal" :
                  s_cheats.hair_mode == 1 ? "Luke Hair: Long Hair" : "Luke Hair: Short Hair");
        return;
    }
    if (!game_ram_ready()) {
        set_toast("Load a save file first!");
        return;
    }
    switch (act) {
    case ACT_HEAL:
        for (int i = 0; i < NUM_CHARS; i++) {
            uint32_t b = ADDR_CHAR_BASE + (uint32_t)i * CHAR_STRIDE;
            uint32_t mhp = gw(b + OFF_MAX_HP);
            uint32_t mtp = gw(b + OFF_MAX_TP);
            if (mhp > 0u && mhp <= 99999u) { sw_(b + OFF_HP, mhp); sw_(b + OFF_HP2, mhp); }
            if (mtp > 0u && mtp <= 9999u)  { sw_(b + OFF_TP, mtp); sw_(b + OFF_TP2, mtp); }
        }
        set_toast("Full Party HP/TP Restored!");
        break;
    case ACT_ADD_EXP:
        for (int i = 0; i < NUM_CHARS; i++) {
            uint32_t b = ADDR_CHAR_BASE + (uint32_t)i * CHAR_STRIDE;
            uint32_t cur = gw(b + OFF_EXP);
            uint32_t nxt = cur + 10000u;
            if (nxt > 9999999u) nxt = 9999999u;
            sw_(b + OFF_EXP, nxt);
        }
        set_toast("+10,000 EXP added (win 1 battle to level)!");
        break;
#if TOA_LEVEL1_RESET_CHEATS
    case ACT_RESET_LV1_KEEP:
        for (int i = 0; i < NUM_CHARS; i++) {
            uint32_t cobj = (ADDR_CHAR_BASE - 0x10u) + (uint32_t)i * CHAR_STRIDE;
            sb_(cobj + 0x10u, 1u);   /* Level = 1 (fn_0028b120) */
            sw_(cobj + 0x18u, 0u);   /* EXP = 0 */
            sh_(cobj + 0x320u, 0u);  /* level-up sub-accumulator */
        }
        set_toast("All 7 reset to Lv.1 / 0 EXP (stats kept)!");
        break;
    case ACT_RESET_LV1_FULL: {
        /* Authentic Lv.1 base stats from _GRUP_.DAT (HP, TP, P.ATK*10, P.DEF*10, F.ATK*10, F.DEF*10, AGL*10) */
        static const uint32_t s_lv1_base[NUM_CHARS][7] = {
            {210u, 30u, 440u, 400u, 100u, 500u, 400u}, /* Luke */
            {190u, 50u, 340u, 500u, 200u, 600u, 450u}, /* Tear */
            {250u, 60u, 280u, 600u, 250u, 700u, 450u}, /* Jade */
            {210u, 40u, 300u, 650u, 200u, 500u, 300u}, /* Anise */
            {200u, 30u, 340u, 500u, 150u, 700u, 550u}, /* Guy */
            {195u, 25u, 400u, 500u, 150u, 600u, 500u}, /* Natalia */
            {210u, 20u, 440u, 400u, 100u, 500u, 400u}, /* Asch */
        };
        if (s_cheats.flags & CHEAT_GOD_STATS) {
            s_cheats.flags &= ~CHEAT_GOD_STATS;
            save_cheats();
        }
        s_party_1hp_saved = 0;
        for (int i = 0; i < NUM_CHARS; i++) {
            uint32_t cobj = (ADDR_CHAR_BASE - 0x10u) + (uint32_t)i * CHAR_STRIDE;
            sb_(cobj + 0x10u, 1u);   /* Level = 1 */
            sw_(cobj + 0x18u, 0u);   /* EXP = 0 */
            sh_(cobj + 0x320u, 0u);  /* level-up sub-accumulator */
            /* Restore base stat registers (cobj+0x24..0x3C) */
            for (int k = 0; k < 7; k++)
                sw_(cobj + 0x24u + (uint32_t)k * 4u, s_lv1_base[i][k]);
            /* Clear accumulated C.Core stat bonuses (cobj+0x94..0x9E) */
            for (int k = 0; k < 6; k++)
                sh_(cobj + 0x94u + (uint32_t)k * 2u, 0u);
            /* Recompute final stats immediately with cached equipment sums (fn_0028bbb0) */
            int32_t mhp = (int32_t)s_lv1_base[i][0] + (int32_t)gw(cobj + 0x44u);
            int32_t mtp = (int32_t)s_lv1_base[i][1] + (int32_t)gw(cobj + 0x48u);
            if (mhp < 1) mhp = 1; else if (mhp > 9999) mhp = 9999;
            if (mtp < 1) mtp = 1; else if (mtp > 999)  mtp = 999;
            sw_(cobj + 0x64u, (uint32_t)mhp);
            sw_(cobj + 0x68u, (uint32_t)mtp);
            sw_(cobj + 0x1Cu, (uint32_t)mhp); /* Cur HP */
            sw_(cobj + 0x20u, (uint32_t)mtp); /* Cur TP */
            for (int k = 0; k < 5; k++) {
                int32_t v = (int32_t)(s_lv1_base[i][2 + k] / 10u) + (int32_t)gw(cobj + 0x4Cu + (uint32_t)k * 4u);
                if (v < 1) v = 1; else if (v > 9999) v = 9999;
                sw_(cobj + 0x6Cu + (uint32_t)k * 4u, (uint32_t)v);
            }
        }
        set_toast("All 7 reset to true Lv.1 base stats!");
        break;
    }
#endif
    case ACT_ADD_GALD: {
        uint32_t g = gw(ADDR_GALD) + 100000u;
        if (g > 9999999u) g = 9999999u;
        sw_(ADDR_GALD, g);
        set_toast("+100,000 Gald added!");
        break;
    }
    case ACT_REFILL_TOOLS:
        for (uint32_t a = 0x006D2C40u; a <= 0x006D2C69u; a++) sb_(a, 15u);
        set_toast("All Gels & Tools refilled to x15!");
        break;
    case ACT_REFILL_FOOD:
        for (uint32_t a = 0x006D2C73u; a <= 0x006D2C9Au; a++) sb_(a, 15u);
        set_toast("All Food Ingredients refilled to x15!");
        break;
    case ACT_ALL_CORES:
        s_cheated_cores = 1;
        for (uint32_t a = 0x006D2C9Bu; a <= 0x006D2CB8u; a++) sb_(a, 1u);
        set_toast("All Capacity Cores unlocked (incl. Tutti)!");
        break;
    case ACT_EQUIP_TUTTI:
        s_cheated_cores = 1;
        if (gb(ADDR_TUTTI_CORE) == 0u) sb_(ADDR_TUTTI_CORE, 1u);
        for (int i = 0; i < NUM_CHARS; i++)
            sw_(ADDR_CHAR_BASE + (uint32_t)i * CHAR_STRIDE + OFF_CCORE, TUTTI_CORE_ID);
        set_toast("Tutti equipped on all 7 characters!");
        break;
    case ACT_MAX_FS:
        for (uint32_t a = 0x006D2CB9u; a <= 0x006D2CBCu; a++) sb_(a, 98u);
        set_toast("All 4 FS Chambers set to x98!");
        break;
    case ACT_MAX_FSC_LVLS: {
        /* fn_00231520: char_obj = 0x006D2EF0 + i*0x350 (= ADDR_CHAR_BASE - 0x10).
         * fn_00289980: fsc_pts[arte][type 1..4] = u16 at char_obj + 318 + arte*12 + type*2.
         * fn_00375e68: 100 (0x64) = Lv5 MAX. */
        for (int i = 0; i < NUM_CHARS; i++) {
            uint32_t cobj = (ADDR_CHAR_BASE - 0x10u) + (uint32_t)i * CHAR_STRIDE;
            uint32_t tbl  = gw(cobj + 0xA8u);
            uint32_t n    = (tbl >= 0x00100000u && tbl < 0x02000000u) ? gw(tbl) : 36u;
            if (n == 0u || n > 36u) n = 36u;
            for (uint32_t a = 0u; a < n; a++) {
                uint32_t base = cobj + 318u + a * 12u;
                for (uint32_t t = 1u; t <= 4u; t++) {
                    sh_(base + t * 2u, 100u);
                }
            }
        }
        set_toast("All FSC levels maxed (Lv5) for all 7 chars!");
        break;
    }
    case ACT_ALL_ARTES: {
        /* Anise (idx 3): clear Tokunaga doll-head artes (bits 13..18, 23..24 = 0x0187E000):
         * Demon Breath, Stone Head, Pow Hammer, Inspect Eye, Beast, X-BUSTER, Resurrection, Divine Saber */
        static const uint32_t masks[NUM_CHARS] = {
            0xFFFFFFFFu, 0xFFDFFFFFu, 0xFFFFFFFFu, 0xFE781FFFu,
            0xFFFFF7FFu, 0xFFFFFF7Fu, 0xFFFFFFFFu
        };
        for (int i = 0; i < NUM_CHARS; i++)
            sw_(ADDR_CHAR_BASE + (uint32_t)i * CHAR_STRIDE + OFF_ARTES, masks[i]);
        set_toast("All Artes unlocked for all 7 chars!");
        break;
    }
    case ACT_ALL_TITLES: {
        static const uint32_t tmasks[NUM_CHARS] = {
            0x003FFFFEu, 0x0003FFFEu, 0x0000FFFEu, 0x0000FFFEu,
            0x0003FFFEu, 0x00007FFEu, 0x00000006u
        };
        for (int i = 0; i < NUM_CHARS; i++)
            sw_(ADDR_CHAR_BASE + (uint32_t)i * CHAR_STRIDE + OFF_TITLES, tmasks[i]);
        set_toast("All Titles unlocked for all 7 chars!");
        break;
    }
    case ACT_BOOST_KILLS:
        for (int i = 0; i < NUM_CHARS; i++) {
            uint32_t a = ADDR_KILLS_BASE + (uint32_t)i * 4u;
            uint32_t k = gw(a) + 1000u;
            if (k > 9999u) k = 9999u;
            sw_(a, k);
        }
        set_toast("+1,000 Enemies Defeated (Catalyst boost)!");
        break;
    case ACT_PARTY_0:
    case ACT_PARTY_1:
    case ACT_PARTY_2:
    case ACT_PARTY_3: {
        int slot = act - ACT_PARTY_0;
        uint8_t cur = gb(ADDR_PARTY_SLOTS + (uint32_t)slot);
        uint8_t nxt;
        if (slot == 0) {
            nxt = (cur >= 1u && cur < 7u) ? (uint8_t)(cur + 1u) : 1u;
        } else {
            nxt = (cur < 7u) ? (uint8_t)(cur + 1u) : 0u;
        }
        /* Swap if target character is already in another party/bench slot */
        if (nxt != 0u) {
            for (int j = 0; j < 8; j++) {
                if (j != slot && gb(ADDR_PARTY_SLOTS + (uint32_t)j) == nxt) {
                    sb_(ADDR_PARTY_SLOTS + (uint32_t)j, cur);
                    break;
                }
            }
            /* Ensure character isn't KO'd if pulled from bench/story-absent */
            uint32_t cb = ADDR_CHAR_BASE + (uint32_t)(nxt - 1u) * CHAR_STRIDE;
            uint32_t mhp = gw(cb + OFF_MAX_HP);
            if (mhp > 0u && mhp <= 99999u && gw(cb + OFF_HP) == 0u) {
                sw_(cb + OFF_HP, mhp);
                sw_(cb + OFF_HP2, mhp);
            }
        }
        sb_(ADDR_PARTY_SLOTS + (uint32_t)slot, nxt);
        char msg[64];
        snprintf(msg, sizeof(msg), "Battle Slot %d -> %s",
                 slot + 1, nxt == 0u ? "Empty" : s_char_names[nxt - 1u]);
        set_toast(msg);
        break;
    }
    }
}

static void auto_sync_quests(void)
{
    if (!game_ram_ready()) return;
    uint64_t prev = s_sq_done;
    for (int i = 0; i < NUM_QUESTS; i++) {
        uint32_t addr  = s_quests[i].auto_addr;
        uint32_t addr2 = s_quests[i].auto_addr2;
        if (addr == 0u && addr2 == 0u) continue;
        if (s_quests[i].auto_guard == 1 && s_cheated_cores) continue;
        uint64_t bit = 1ull << i;
        if (s_sq_manual_off & bit) continue;
        if ((addr != 0u && gb(addr) > 0u) || (addr2 != 0u && gb(addr2) > 0u)) {
            s_sq_auto |= bit;
            s_sq_done |= bit;
        }
    }
    if (s_sq_done != prev) save_sidequests();
}

static void update_combat_shortcuts(void)
{
    if (!s_combat.set_b_en || g_toa_overlay_open || !game_ram_ready()) {
        restore_set_a();
        return;
    }
    uint32_t btn = svc_pad_last_buttons();
    int want_b = ((btn & SCE_CTRL_LTRIGGER) != 0u) && ((btn & SCE_CTRL_SELECT) == 0u);
    if (want_b && !s_set_b_active) {
        for (int c = 0; c < NUM_CHARS; c++) {
            uint32_t base = ADDR_CHAR_BASE + (uint32_t)c * CHAR_STRIDE + OFF_EQUIP_ARTES;
            for (int s = 0; s < 4; s++) {
                s_set_a_backup[c][s] = gh(base + (uint32_t)s * 2u);
                if (s_combat.set_b[c][s] != 0u)
                    sh_(base + (uint32_t)s * 2u, s_combat.set_b[c][s]);
            }
        }
        s_set_b_active = 1;
    } else if (!want_b && s_set_b_active) {
        restore_set_a();
    }
}

extern int rc_overlay_current;
#define ADDR_BTL_MGR_PTR  0x005D86E0u /* gp(0x005DD4F0) - 19984: active battle_mgr pointer */

static uint32_t s_prev_lens_btn = 0u;

static int is_valid_ram_ptr(uint32_t p)
{
    return (p >= 0x00100000u && p < 0x01F00000u && (p & 3u) == 0u);
}

static void update_battle_lens_shortcut(void)
{
    uint32_t btn = svc_pad_last_buttons();
    uint32_t newly = btn & ~s_prev_lens_btn;
    s_prev_lens_btn = btn;

    if (g_toa_overlay_open || rc_overlay_current != 1 || !game_ram_ready()) return;
    if ((btn & SCE_CTRL_SELECT) != 0u) return;
    if ((btn & SCE_CTRL_RTRIGGER) == 0u || (newly & SCE_CTRL_SQUARE) == 0u) return;

    uint32_t bmgr = gw(ADDR_BTL_MGR_PTR);
    if (!is_valid_ram_ptr(bmgr)) return;
    uint8_t bstate = gb(bmgr + 104u);
    uint32_t f8824 = gw(bmgr + 8824u);
    if ((bstate != 12u && bstate != 6u) || (f8824 & 0x10u) != 0u) {
        LOG("LENS_PAGE: skip bmgr=%08x st=%u f8824=%08x\n", bmgr, (unsigned)bstate, f8824);
        return;
    }

    /* Battle actors are an inline array at bmgr + 0x99070, stride 11536 (0x2D10):
     * slots 0..3 = party actors, slots 4+ = enemies; +587 >= 3 means active/alive. */
    uint32_t enemy_base = bmgr + 0x99070u + 4u * 11536u;
    uint32_t actor = 0u, target = 0u;
    for (uint32_t slot = 0; slot < 4u; slot++) {
        uint32_t cand = bmgr + 0x99070u + slot * 11536u;
        if (!is_valid_ram_ptr(cand) || gb(cand + 587u) < 3u) continue;
        uint32_t tgt = gw(cand + 64u);
        if (!is_valid_ram_ptr(tgt) || tgt < enemy_base || gb(tgt + 587u) < 3u) continue;
        if (!is_valid_ram_ptr(gw(tgt + 48u))) continue;
        actor = cand;
        target = tgt;
        break;
    }
    if (!actor || !target) {
        LOG("LENS_PAGE: no target bmgr=%08x s0_587=%u s0_tgt=%08x\n",
            bmgr, (unsigned)gb(bmgr + 0x99070u + 587u), gw(bmgr + 0x99070u + 64u));
        return;
    }

    sw_(bmgr + 7580u, actor);
    sw_(bmgr + 7584u, target);
    sw_(bmgr + 8824u, f8824 | 0x10u);
    LOG("LENS_PAGE: R1+Square -> bmgr=%08x actor=%08x target=%08x\n", bmgr, actor, target);
}

static volatile int s_open_chests_frames = 0;
static volatile int s_open_chests_count  = 0;
static volatile int s_open_chests_items  = 0;
static volatile int s_open_chests_gald   = 0;
static volatile int s_open_chests_chime  = 0;

static int     s_solo_saved = 0;
static uint8_t s_solo_backup[4];

static void restore_solo_party(void)
{
    if (!s_solo_saved || !hle_ram) return;
    for (int i = 1; i < 4; i++)
        sb_(ADDR_PARTY_SLOTS + (uint32_t)i, s_solo_backup[i]);
    s_solo_saved = 0;
}

void toa_overlay_tick(void)
{
    extern void toa_60fps_adaptive_tick(void);
    if (!s_loaded) load_state();
    toa_60fps_adaptive_tick();
    if (s_toast_ttl > 0) s_toast_ttl--;
#ifdef TOA_TRACKERS_ONLY
    if (++s_sync_div >= 30) {
        s_sync_div = 0;
        auto_sync_quests();
    }
    return;
#endif
    if (s_solo_saved && rc_overlay_current != 1) restore_solo_party();
    {
        static int s_chest_combo_prev = 0;
        uint32_t cbtn = svc_pad_last_buttons();
        int ccombo = ((cbtn & (SCE_CTRL_SELECT | SCE_CTRL_RIGHT)) == (SCE_CTRL_SELECT | SCE_CTRL_RIGHT));
        if (ccombo && !s_chest_combo_prev && !g_toa_overlay_open) {
            s_open_chests_frames = 6;
            s_open_chests_count  = 0;
            s_open_chests_items  = 0;
            s_open_chests_gald   = 0;
            s_open_chests_chime  = 0;
        }
        s_chest_combo_prev = ccombo;
        if (s_open_chests_frames > 0) {
            s_open_chests_frames--;
            if (s_open_chests_frames == 0) {
                LOG("CHEST_ALL: opened=%d items=%d gald=%d\n",
                    s_open_chests_count, s_open_chests_items, s_open_chests_gald);
                if (s_open_chests_count > 0) {
                    char tmsg[64];
                    snprintf(tmsg, sizeof(tmsg), "Opened %d chest%s (%d items, +%dG)",
                             s_open_chests_count, s_open_chests_count == 1 ? "" : "s",
                             s_open_chests_items, s_open_chests_gald);
                    set_toast(tmsg);
                } else {
                    set_toast("No closed chests in area");
                }
            }
        }
    }
    update_combat_shortcuts();
    update_battle_lens_shortcut();
    int slow_tick = (++s_sync_div >= 30);
    if (slow_tick) {
        s_sync_div = 0;
        auto_sync_quests();
    }
    uint32_t f = s_cheats.flags;
    if (f == 0u && s_cheats.hair_mode == 0) return;
    if (!game_ram_ready()) return;

    if (f & CHEAT_MAX_GALD)  sw_(ADDR_GALD, 9999999u);
    if (f & CHEAT_MAX_GRADE) sw_(ADDR_GRADE, 0x0098967Fu);
    if (s_cheats.hair_mode == 1 || s_cheats.hair_mode == 2) {
        if (!s_hair_orig_saved) {
            s_hair_orig_val = gb(ADDR_LUKE_HAIR);
            s_hair_orig_saved = 1;
        }
        sb_(ADDR_LUKE_HAIR, s_cheats.hair_mode == 1 ? 0x80u : 0xA0u);
    }

    if (slow_tick) {
        if (f & CHEAT_MAX_RECIPE) {
            for (int i = 0; i < NUM_CHARS; i++) {
                uint32_t cb = ADDR_CHAR_BASE + (uint32_t)i * CHAR_STRIDE + OFF_COOK_BASE;
                for (uint32_t r = 0; r < NUM_RECIPES; r++) {
                    uint8_t v = gb(cb + r);
                    if (v > 0u && v < 30u) sb_(cb + r, 30u);
                }
            }
        }
        if (f & CHEAT_AUTO_LENS) {
            for (uint32_t e = 0; e < NUM_ENEMIES; e++) {
                uint32_t a = ADDR_ENEMY_FLAGS + e;
                uint8_t v = gb(a);
                if ((v & 0x62u) != 0x62u) sb_(a, (uint8_t)(v | 0x62u));
            }
        }
    }

    if (f & (CHEAT_INF_HP | CHEAT_INF_TP | CHEAT_MAX_OVL | CHEAT_GOD_STATS)) {
        for (int i = 0; i < NUM_CHARS; i++) {
            uint32_t b = ADDR_CHAR_BASE + (uint32_t)i * CHAR_STRIDE;
            if (f & CHEAT_GOD_STATS) {
                sw_(b + OFF_MAX_HP, 9999u); sw_(b + OFF_HP, 9999u); sw_(b + OFF_HP2, 9999u);
                sw_(b + OFF_MAX_TP, 999u);  sw_(b + OFF_TP, 999u);  sw_(b + OFF_TP2, 999u);
            } else {
                if (f & CHEAT_INF_HP) {
                    uint32_t mhp = gw(b + OFF_MAX_HP);
                    if (mhp > 0u && mhp <= 99999u) { sw_(b + OFF_HP, mhp); sw_(b + OFF_HP2, mhp); }
                }
                if (f & CHEAT_INF_TP) {
                    uint32_t mtp = gw(b + OFF_MAX_TP);
                    if (mtp > 0u && mtp <= 9999u) { sw_(b + OFF_TP, mtp); sw_(b + OFF_TP2, mtp); }
                }
            }
            if (f & CHEAT_MAX_OVL) sh_(b + OFF_OVL, 0x03E8u);
        }
    }

    if (f & CHEAT_1HP_PARTY) {
        if (!s_party_1hp_saved) {
            int any_valid = 0;
            for (int i = 0; i < NUM_CHARS; i++) {
                uint32_t b = ADDR_CHAR_BASE + (uint32_t)i * CHAR_STRIDE;
                uint32_t mhp = gw(b + OFF_MAX_HP);
                uint32_t hp  = gw(b + OFF_HP);
                uint32_t hp2 = gw(b + OFF_HP2);
                s_party_1hp_backup[i]  = hp;
                s_party_1hp_backup2[i] = hp2;
                if (mhp > 0u && mhp <= 99999u) any_valid = 1;
            }
            if (rc_overlay_current == 1) {
                uint32_t bmgr = gw(ADDR_BTL_MGR_PTR);
                if (is_valid_ram_ptr(bmgr)) {
                    for (uint32_t p = 0; p < 4u; p++) {
                        uint8_t cid = gb(ADDR_PARTY_SLOTS + p);
                        if (cid < 1u || cid > (uint8_t)NUM_CHARS) continue;
                        uint32_t actor = bmgr + 0x99070u + p * 11536u;
                        if (!is_valid_ram_ptr(actor) || gb(actor + 587u) < 3u) continue;
                        uint32_t stats = gw(actor + 44u);
                        if (!is_valid_ram_ptr(stats)) continue;
                        uint32_t bhp = gw(stats + 4u);
                        if (bhp <= 99999u) {
                            s_party_1hp_backup[cid - 1u]  = bhp;
                            s_party_1hp_backup2[cid - 1u] = bhp;
                        }
                    }
                }
            }
            if (any_valid) s_party_1hp_saved = 1;
        }
        for (int i = 0; i < NUM_CHARS; i++) {
            uint32_t b = ADDR_CHAR_BASE + (uint32_t)i * CHAR_STRIDE;
            uint32_t hp = gw(b + OFF_HP);
            if (hp > 1u && hp <= 99999u) { sw_(b + OFF_HP, 1u); sw_(b + OFF_HP2, 1u); }
        }
        if (rc_overlay_current == 1) {
            uint32_t bmgr = gw(ADDR_BTL_MGR_PTR);
            if (is_valid_ram_ptr(bmgr)) {
                for (uint32_t p = 0; p < 4u; p++) {
                    uint32_t actor = bmgr + 0x99070u + p * 11536u;
                    if (!is_valid_ram_ptr(actor) || gb(actor + 587u) < 3u) continue;
                    uint32_t stats = gw(actor + 44u);
                    if (!is_valid_ram_ptr(stats)) continue;
                    int32_t hp = (int32_t)gw(stats + 4u);
                    if (hp > 1 && hp <= 99999) sw_(stats + 4u, 1u);
                }
            }
        }
    }

    if ((f & CHEAT_1HP_ENEMY) && rc_overlay_current == 1) {
        uint32_t bmgr = gw(ADDR_BTL_MGR_PTR);
        if (is_valid_ram_ptr(bmgr)) {
            uint8_t ecnt = gb(bmgr + 8849u);
            if (ecnt > 8u) ecnt = 8u;
            for (uint32_t e = 0; e < ecnt; e++) {
                uint32_t eslot = (uint32_t)gb(bmgr + 8858u + e) + 4u;
                if (eslot >= 16u) continue;
                uint32_t actor = bmgr + 0x99070u + eslot * 11536u;
                if (!is_valid_ram_ptr(actor) || gb(actor + 587u) < 3u) continue;
                uint32_t stats = gw(actor + 44u);
                if (!is_valid_ram_ptr(stats)) continue;
                int32_t hp = (int32_t)gw(stats + 4u);
                if (hp > 1 && hp <= 9999999) sw_(stats + 4u, 1u);
            }
        }
    }
}

static void restore_party_1hp(void)
{
    if (!s_party_1hp_saved || !hle_ram) return;
    for (int i = 0; i < NUM_CHARS; i++) {
        uint32_t b = ADDR_CHAR_BASE + (uint32_t)i * CHAR_STRIDE;
        uint32_t mhp = gw(b + OFF_MAX_HP);
        uint32_t rhp = s_party_1hp_backup[i];
        uint32_t rhp2 = s_party_1hp_backup2[i];
        if (mhp > 0u && mhp <= 99999u) {
            if (rhp > mhp) rhp = mhp;
            if (rhp2 > mhp) rhp2 = mhp;
            sw_(b + OFF_HP, rhp);
            sw_(b + OFF_HP2, rhp2);
        }
    }
    if (rc_overlay_current == 1) {
        uint32_t bmgr = gw(ADDR_BTL_MGR_PTR);
        if (is_valid_ram_ptr(bmgr)) {
            for (uint32_t p = 0; p < 4u; p++) {
                uint8_t cid = gb(ADDR_PARTY_SLOTS + p);
                if (cid < 1u || cid > (uint8_t)NUM_CHARS) continue;
                uint32_t actor = bmgr + 0x99070u + p * 11536u;
                if (!is_valid_ram_ptr(actor) || gb(actor + 587u) < 3u) continue;
                uint32_t stats = gw(actor + 44u);
                if (!is_valid_ram_ptr(stats)) continue;
                uint32_t rhp = s_party_1hp_backup[cid - 1u];
                if (rhp <= 99999u) sw_(stats + 4u, rhp);
            }
        }
    }
    s_party_1hp_saved = 0;
}

void toa_overlay_toggle(void)
{
    load_state();
    restore_set_a();
    auto_sync_quests();
    g_toa_overlay_open = !g_toa_overlay_open;
    s_prev_btn = 0xFFFFFFFFu; /* suppress held combo on open frame */
    s_rep_timer = 0;
}

static void cycle_set_b_slot(int c, int slot, int dir)
{
    const ArteDef *arr = s_char_artes[c];
    int n = s_char_arte_cnt[c];
    int fof_ok = char_fof_unlocked(c);
    uint16_t cur_id = s_combat.set_b[c][slot];
    int idx = 0;
    for (int i = 0; i < n; i++) if (arr[i].id == cur_id) { idx = i; break; }
    for (int step = 0; step < n; step++) {
        idx = (idx + dir + n) % n;
        if (arr[idx].is_fof && !fof_ok) continue;
        s_combat.set_b[c][slot] = arr[idx].id;
        save_combat();
        return;
    }
}

void toa_overlay_input(uint32_t btn)
{
    uint32_t pressed = btn & ~s_prev_btn;
    uint32_t nav_held = btn & (SCE_CTRL_UP | SCE_CTRL_DOWN | SCE_CTRL_LEFT | SCE_CTRL_RIGHT);
    if (nav_held) {
        if (++s_rep_timer > 14 && (s_rep_timer % 3) == 0) pressed |= nav_held;
    } else {
        s_rep_timer = 0;
    }
    s_prev_btn = btn;

    if (pressed & SCE_CTRL_CIRCLE) {
        g_toa_overlay_open = 0;
        return;
    }
#if TOA_OVERLAY_I18N
    if (pressed & SCE_CTRL_TRIANGLE) {
        int nl = toa_lang_cycle(1);
        char msg[64];
        snprintf(msg, sizeof(msg), "Lang: %s [%s]", toa_lang_name(nl), toa_lang_tag());
        set_toast(msg);
        return;
    }
#endif
#ifdef TOA_TRACKERS_ONLY
    if (s_tab != 1 && s_tab != 2) s_tab = 1;
    if (pressed & SCE_CTRL_LTRIGGER) {
        if (!(btn & SCE_CTRL_SELECT)) s_tab = (s_tab == 1) ? 2 : 1;
    } else if (pressed & SCE_CTRL_RTRIGGER) {
        s_tab = (s_tab == 1) ? 2 : 1;
    }
#else
    if (pressed & SCE_CTRL_LTRIGGER) {
        /* Ignore L if SELECT is still held from the toggle combo */
        if (!(btn & SCE_CTRL_SELECT)) s_tab = (s_tab + 3) % 4;
    } else if (pressed & SCE_CTRL_RTRIGGER) {
        s_tab = (s_tab + 1) % 4;
    }
#endif

    if (s_tab == 0) {
        if (pressed & SCE_CTRL_UP)   s_cheat_cur = (s_cheat_cur + NUM_CHEAT_ITEMS - 1) % NUM_CHEAT_ITEMS;
        if (pressed & SCE_CTRL_DOWN) s_cheat_cur = (s_cheat_cur + 1) % NUM_CHEAT_ITEMS;
        if (s_cheat_cur < s_cheat_scr) s_cheat_scr = s_cheat_cur;
        if (s_cheat_cur >= s_cheat_scr + 12) s_cheat_scr = s_cheat_cur - 11;

        if (pressed & SCE_CTRL_CROSS) {
            const CheatItem *it = &s_cheat_items[s_cheat_cur];
            if (it->flag) {
                s_cheats.flags ^= it->flag;
                if (it->flag == CHEAT_1HP_PARTY) {
                    if (s_cheats.flags & CHEAT_1HP_PARTY) {
                        s_cheats.flags &= ~(CHEAT_INF_HP | CHEAT_GOD_STATS);
                        s_party_1hp_saved = 0;
                    } else {
                        restore_party_1hp();
                    }
                } else if ((it->flag & (CHEAT_INF_HP | CHEAT_GOD_STATS)) && (s_cheats.flags & it->flag)) {
                    s_cheats.flags &= ~CHEAT_1HP_PARTY;
                    s_party_1hp_saved = 0;
                }
                save_cheats();
                if (s_cheats.flags & it->flag) s_sync_div = 29; /* apply slow-tick QoL on next frame */
                set_toast((s_cheats.flags & it->flag) ? "Enabled!" : "Disabled");
            } else {
                run_cheat_action(it->action);
            }
        }
    } else if (s_tab == 1) {
        int list[NUM_QUESTS];
        int cnt = build_sq_list(list);
        if (pressed & SCE_CTRL_SQUARE) {
            s_sq_filter = (s_sq_filter + 1) % 5;
            s_sq_cur = 0;
            s_sq_scr = 0;
            cnt = build_sq_list(list);
        }
        if (cnt > 0) {
            if (s_sq_cur >= cnt) s_sq_cur = cnt - 1;
            if (pressed & SCE_CTRL_UP)   s_sq_cur = (s_sq_cur + cnt - 1) % cnt;
            if (pressed & SCE_CTRL_DOWN) s_sq_cur = (s_sq_cur + 1) % cnt;
            if (s_sq_cur < s_sq_scr) s_sq_scr = s_sq_cur;
            if (s_sq_cur >= s_sq_scr + 11) s_sq_scr = s_sq_cur - 10;

            if (pressed & SCE_CTRL_CROSS) {
                int qi = list[s_sq_cur];
                uint64_t bit = 1ull << qi;
                s_sq_done ^= bit;
                if (s_sq_done & bit) s_sq_manual_off &= ~bit;
                else                 s_sq_manual_off |= bit;
                save_sidequests();
                if (s_sq_filter == 1) { /* Todo filter: re-clamp cursor */
                    cnt = build_sq_list(list);
                    if (s_sq_cur >= cnt && cnt > 0) s_sq_cur = cnt - 1;
                }
            }
        }
    } else if (s_tab == 2) {
        if (pressed & SCE_CTRL_UP)   s_cat_cur = (s_cat_cur + 5) % 6;
        if (pressed & SCE_CTRL_DOWN) s_cat_cur = (s_cat_cur + 1) % 6;
    } else if (s_tab == 3) {
        /* Tab 3: Combat & Controls Upgrade */
        if (pressed & SCE_CTRL_UP)   s_cbt_cur = (s_cbt_cur + 8) % 9;
        if (pressed & SCE_CTRL_DOWN) s_cbt_cur = (s_cbt_cur + 1) % 9;
        int dir = (pressed & SCE_CTRL_LEFT) ? -1 : ((pressed & (SCE_CTRL_RIGHT | SCE_CTRL_CROSS)) ? 1 : 0);
        if (s_cbt_cur == 0 && dir != 0) {
            s_combat.set_b_en ^= 1u;
            if (!s_combat.set_b_en) restore_set_a();
            save_combat();
            set_toast(s_combat.set_b_en ? "L-Hold Arte Set B Enabled!" : "L-Hold Arte Set B Disabled");
        } else if (s_cbt_cur == 1 && dir != 0) {
            s_combat.fof_free ^= 1u;
            save_combat();
            set_toast(s_combat.fof_free ? "Altered Artes: Free Equip Mode" : "Altered Artes: 50+ Arte Uses Rule");
        } else if (s_cbt_cur == 2 && dir != 0) {
            s_combat.ai_mode = (uint8_t)((s_combat.ai_mode + dir + 3) % 3);
            save_combat();
            set_toast(s_combat.ai_mode == 0 ? "Party AI: Vanilla" :
                      s_combat.ai_mode == 1 ? "Party AI: Active (Low Idle + Auto-Tech)" :
                                              "Party AI: Aggressive (Zero Idle + Auto-Tech)");
        } else if (s_cbt_cur == 3 && dir != 0) {
            s_cbt_char = (s_cbt_char + dir + NUM_CHARS) % NUM_CHARS;
        } else if (s_cbt_cur >= 4 && s_cbt_cur <= 7) {
            int slot = s_cbt_cur - 4;
            if (pressed & SCE_CTRL_SQUARE) {
                s_combat.set_b[s_cbt_char][slot] = 0u;
                save_combat();
                set_toast("Slot reset to (Keep Set A)");
            } else if (dir != 0) {
                cycle_set_b_slot(s_cbt_char, slot, dir);
            }
        } else if (s_cbt_cur == 8 && (pressed & SCE_CTRL_CROSS)) {
            if (!char_fof_unlocked(s_cbt_char)) {
                set_toast("Need 50+ Arte uses (or switch Altered Rule to FREE)");
            } else {
                const ArteDef *arr = s_char_artes[s_cbt_char];
                int n = s_char_arte_cnt[s_cbt_char], filled = 0;
                for (int i = 0; i < n && filled < 4; i++) {
                    if (arr[i].is_fof) s_combat.set_b[s_cbt_char][filled++] = arr[i].id;
                }
                s_combat.set_b_en = 1u;
                save_combat();
                char msg[64];
                snprintf(msg, sizeof(msg), "Loaded Top 4 Altered Artes for %s!", s_char_names[s_cbt_char]);
                set_toast(msg);
            }
        }
    }
}

/* --------------------------------------------------------------------------
 * GXM 2D Drawing Helpers (Virtual 640x448 mapped to full-screen Vita NDC)
 * -------------------------------------------------------------------------- */
#define OVL_RGBA(r,g,b,a) (((uint32_t)(a)<<24)|((uint32_t)(b)<<16)|((uint32_t)(g)<<8)|(uint32_t)(r))
#define OVL_NDC_X(x) (((x) / 640.0f) * 2.0f - 1.0f)
#define OVL_NDC_Y(y) (1.0f - ((y) / 448.0f) * 2.0f)

/* Extended Latin-1 glyphs (slots 96..120 in 128x128 atlas) for ES/FR/DE/IT/PT */
static const uint8_t s_font_ext[25][7] = {
    {0x02,0x04,0x0E,0x01,0x0F,0x11,0x0F}, /* 0: a acute */
    {0x02,0x04,0x0E,0x11,0x1F,0x10,0x0E}, /* 1: e acute */
    {0x02,0x04,0x00,0x0C,0x04,0x04,0x0E}, /* 2: i acute */
    {0x02,0x04,0x0E,0x11,0x11,0x11,0x0E}, /* 3: o acute */
    {0x02,0x04,0x11,0x11,0x11,0x13,0x0D}, /* 4: u acute */
    {0x0D,0x12,0x00,0x1E,0x11,0x11,0x11}, /* 5: n tilde */
    {0x0A,0x00,0x11,0x11,0x11,0x13,0x0D}, /* 6: u umlaut */
    {0x08,0x04,0x0E,0x01,0x0F,0x11,0x0F}, /* 7: a grave */
    {0x08,0x04,0x0E,0x11,0x1F,0x10,0x0E}, /* 8: e grave */
    {0x08,0x04,0x00,0x0C,0x04,0x04,0x0E}, /* 9: i grave */
    {0x08,0x04,0x0E,0x11,0x11,0x11,0x0E}, /* 10: o grave */
    {0x08,0x04,0x11,0x11,0x11,0x13,0x0D}, /* 11: u grave */
    {0x04,0x0A,0x0E,0x11,0x1F,0x10,0x0E}, /* 12: e circumflex */
    {0x04,0x0A,0x0E,0x01,0x0F,0x11,0x0F}, /* 13: a circumflex */
    {0x04,0x0A,0x0E,0x11,0x11,0x11,0x0E}, /* 14: o circumflex */
    {0x0A,0x00,0x0E,0x01,0x0F,0x11,0x0F}, /* 15: a umlaut */
    {0x0A,0x00,0x0E,0x11,0x11,0x11,0x0E}, /* 16: o umlaut */
    {0x00,0x0E,0x10,0x10,0x0E,0x04,0x08}, /* 17: c cedilla */
    {0x0D,0x12,0x0E,0x01,0x0F,0x11,0x0F}, /* 18: a tilde */
    {0x0D,0x12,0x0E,0x11,0x11,0x11,0x0E}, /* 19: o tilde */
    {0x0C,0x12,0x12,0x1C,0x12,0x12,0x1C}, /* 20: sharp s */
    {0x04,0x00,0x04,0x08,0x10,0x11,0x0E}, /* 21: inverted ? */
    {0x04,0x00,0x04,0x04,0x04,0x04,0x04}, /* 22: inverted ! */
    {0x0D,0x12,0x11,0x19,0x15,0x13,0x11}, /* 23: N tilde */
    {0x04,0x0A,0x00,0x0C,0x04,0x04,0x0E}, /* 24: i circumflex */
};

static int decode_utf8_glyph(const char **pp)
{
    const unsigned char *p = (const unsigned char *)(*pp);
    unsigned char c = *p++;
    if (c < 0x80u) {
        *pp = (const char *)p;
        if (c < 32u || c > 126u) return '?' - 32;
        return (int)(c - 32u);
    }
    if ((c == 0xC2u || c == 0xC3u) && p[0] >= 0x80u) {
        uint32_t cp = ((uint32_t)(c & 0x1Fu) << 6) | (uint32_t)(p[0] & 0x3Fu);
        *pp = (const char *)(p + 1);
        switch (cp) {
            case 0x00E1: case 0x00C1: return 96 + 0;
            case 0x00E9: case 0x00C9: return 96 + 1;
            case 0x00ED: case 0x00CD: return 96 + 2;
            case 0x00F3: case 0x00D3: return 96 + 3;
            case 0x00FA: case 0x00DA: return 96 + 4;
            case 0x00F1: return 96 + 5;
            case 0x00D1: return 96 + 23;
            case 0x00FC: case 0x00DC: return 96 + 6;
            case 0x00E0: case 0x00C0: return 96 + 7;
            case 0x00E8: case 0x00C8: return 96 + 8;
            case 0x00EC: case 0x00CC: return 96 + 9;
            case 0x00F2: case 0x00D2: return 96 + 10;
            case 0x00F9: case 0x00D9: return 96 + 11;
            case 0x00EA: case 0x00CA: return 96 + 12;
            case 0x00E2: case 0x00C2: return 96 + 13;
            case 0x00F4: case 0x00D4: return 96 + 14;
            case 0x00E4: case 0x00C4: return 96 + 15;
            case 0x00F6: case 0x00D6: return 96 + 16;
            case 0x00E7: case 0x00C7: return 96 + 17;
            case 0x00E3: case 0x00C3: return 96 + 18;
            case 0x00F5: case 0x00D5: return 96 + 19;
            case 0x00DF: return 96 + 20;
            case 0x00BF: return 96 + 21;
            case 0x00A1: return 96 + 22;
            case 0x00EE: case 0x00CE: return 96 + 24;
            default: return '?' - 32;
        }
    }
    *pp = (const char *)p;
    return '?' - 32;
}

static size_t utf8_glyph_count(const char *s)
{
    size_t n = 0;
    while (*s) { decode_utf8_glyph(&s); n++; }
    return n;
}

static void ensure_font_tex(void)
{
    if (s_font_tex > 0) return;
    s_font_tex = gxv_tex_create(128, 128);
    if (s_font_tex <= 0) return;
    static uint32_t atlas[128 * 128];
    memset(atlas, 0, sizeof(atlas));
    for (int ch = 0; ch < 95; ch++) {
        int gx = (ch & 15) * 8;
        int gy = (ch >> 4) * 8;
        for (int row = 0; row < 7; row++) {
            uint8_t bits = s_font5x7[ch][row];
            for (int col = 0; col < 5; col++) {
                if (bits & (0x10u >> col))
                    atlas[(gy + row) * 128 + (gx + col + 1)] = 0xFFFFFFFFu;
            }
        }
    }
    for (int ch = 0; ch < 25; ch++) {
        int slot = 96 + ch;
        int gx = (slot & 15) * 8;
        int gy = (slot >> 4) * 8;
        for (int row = 0; row < 7; row++) {
            uint8_t bits = s_font_ext[ch][row];
            for (int col = 0; col < 5; col++) {
                if (bits & (0x10u >> col))
                    atlas[(gy + row) * 128 + (gx + col + 1)] = 0xFFFFFFFFu;
            }
        }
    }
    gxv_tex_update(s_font_tex, atlas, 128 * 4);
}

/* Localized UI chrome table (0=EN, 1=ES, 2=FR, 3=DE, 4=IT, 5=PT; JA -> EN) */
typedef struct {
    const char *tab_cheats, *tab_quests, *tab_catalyst, *tab_combat;
    const char *tab_sq_rel, *tab_da_rel;
    const char *title_lbl;
    const char *flt_all, *flt_todo, *flt_a1, *flt_a2, *flt_a3;
    const char *flt_hdr, *done_hdr, *missable, *all_done;
    const char *when_lbl, *where_lbl, *reward_lbl;
    const char *load_save_cat, *status_lbl, *awakened, *sealed, *owned_lbl, *kills_lbl, *loc_lbl;
    const char *cat_tbl_hdr, *cat_bonus_lbl, *cat_base_patk, *cat_base_fatk;
    const char *cbt_setb, *cbt_fof, *cbt_ai, *cbt_autofill;
    const char *cbt_char_lbl, *cbt_uses_lbl, *cbt_load_save;
    const char *cbt_tip1, *cbt_tip2, *cbt_tip3;
    const char *ftr_t0, *ftr_t1, *ftr_t2, *ftr_t3;
} OvlI18n;

static const OvlI18n s_i18n[6] = {
    { /* EN */
        "CHEATS", "QUESTS", "CATALYST", "COMBAT", "SIDEQUESTS", "DEVIL ARMS", "TITLE",
        "ALL", "TODO", "ACT 1", "ACT 2", "ACT 3",
        "FILTER", "COMPLETED", "MISSABLE", "All quests in this filter completed!",
        "WHEN", "WHERE", "REWARD",
        "Load a save file to inspect live Catalyst Weapon stats.",
        "STATUS", "AWAKENED", "SEALED  ", "OWNED", "TOTAL KILLS", "LOCATION",
        "OWN  CHAR     WEAPON           KILLS    ATK BONUS   CAP (9999)",
        "CATALYST BONUS", "BASE P.ATK", "BASE F.ATK",
        "L-Hold Arte Set B (8-Arte Mode)", "Altered Arte Unlock Rule", "Party AI Enhancement (No Idle)", "Auto-Fill Top 4 Altered Artes",
        "Character", "MAX USES", "[LOAD SAVE]",
        "HOLD L + O/DIR IN BATTLE FOR SET B (AUTO-RESTORES SET A ON RELEASE)",
        "Altered Artes chain: Normal > Base > Arcane > Altered > Mystic.",
        "[L/R/X] Edit Slot   [SQ] Clear   [L-Hold + R-Stick = 12 Artes]",
        "[L/R] Tab  [X] Toggle/Run  [TRI] Lang  [O] Close",
        "[L/R] Tab  [SQ] Filter  [X] Check  [TRI] Lang  [O] Close",
        "[L/R] Tab  [UP/DN] Inspect  [TRI] Lang  [O] Close",
        "[L/R] Tab  [L/R/X] Edit  [SQ] Clear  [TRI] Lang  [O] Close"
    },
    { /* ES */
        "TRUCOS", "MISIONES", "MALDITAS", "COMBATE", "MISIONES", "ARMAS MALD.", "TÍTULO",
        "TODAS", "PEND.", "ACTO 1", "ACTO 2", "ACTO 3",
        "FILTRO", "COMPLETADAS", "PERDIBLE", "¡Todas las misiones completadas!",
        "CUÁNDO", "DÓNDE", "PREMIO",
        "Carga una partida para ver las Armas Malditas.",
        "ESTADO", "DESPIERTA", "SELLADA ", "OBTEN.", "BAJAS TOT.", "LUGAR",
        "OBT  PERS.    ARMA             BAJAS    BONO ATQ    TOPE (9999)",
        "BONO MALDITA", "ATQ.F BASE", "ATQ.A BASE",
        "Set B de Artes (Mantener L)", "Regla de Artes Alteradas", "IA Aliada Mejorada (Activa)", "Rellenar 4 Artes Alteradas",
        "Personaje", "USOS MÁX", "[CARGAR]",
        "MANTÉN L + O/DIR EN BATALLA PARA SET B (VUELVE A SET A AL SOLTAR)",
        "Cadena Artes Alteradas: Normal > Base > Arcana > Alterada > Mística.",
        "[IZQ/DER/X] Editar   [SQ] Borrar   [L + Stick Der. = 12 Artes]",
        "[L/R] Pest.  [X] Activar  [TRI] Idioma  [O] Cerrar",
        "[L/R] Pest.  [SQ] Filtro  [X] Marcar  [TRI] Idioma  [O] Cerrar",
        "[L/R] Pest.  [ARR/ABJ] Ver  [TRI] Idioma  [O] Cerrar",
        "[L/R] Pest.  [IZQ/DER/X] Editar  [SQ] Borrar  [TRI] Idioma"
    },
    { /* FR */
        "TRICHE", "QUÊTES", "MAUDITES", "COMBAT", "QUÊTES", "ARMES MAUD.", "TITRE",
        "TOUTES", "À FAIRE", "ACTE 1", "ACTE 2", "ACTE 3",
        "FILTRE", "TERMINÉES", "MANQUABLE", "Toutes les quêtes terminées !",
        "QUAND", "OÙ", "GAIN",
        "Chargez une sauvegarde pour voir les Armes Maudites.",
        "ÉTAT", "ÉVEILLÉE", "SCELLÉE ", "POSSÉDÉ", "KILLS TOT.", "LIEU",
        "POS  PERSO    ARME             KILLS    BONUS ATQ   MAX (9999)",
        "BONUS MAUDIT", "ATQ.P BASE", "ATQ.F BASE",
        "Set B d'Artes (Maintenir L)", "Règle des Artes Altérés", "IA Alliée Améliorée", "Remplir 4 Artes Altérés",
        "Personnage", "USAGES MAX", "[CHARGER]",
        "MAINTENEZ L + O/DIR EN COMBAT POUR SET B (REVIENT AU SET A)",
        "Chaîne Artes Altérés : Normal > Base > Arcane > Altéré > Mystique.",
        "[G/D/X] Éditer   [SQ] Vider   [L + Stick Droit = 12 Artes]",
        "[L/R] Ongl.  [X] Activer  [TRI] Langue  [O] Fermer",
        "[L/R] Ongl.  [SQ] Filtre  [X] Cocher  [TRI] Langue  [O] Fermer",
        "[L/R] Ongl.  [H/B] Voir  [TRI] Langue  [O] Fermer",
        "[L/R] Ongl.  [G/D/X] Éditer  [SQ] Vider  [TRI] Langue"
    },
    { /* DE */
        "CHEATS", "QUESTS", "TEUFELSW.", "KAMPF", "NEBENQUESTS", "TEUFELSWAFF.", "TITEL",
        "ALLE", "OFFEN", "AKT 1", "AKT 2", "AKT 3",
        "FILTER", "ERLEDIGT", "VERPASSB.", "Alle Quests in diesem Filter fertig!",
        "WANN", "WO", "LOHN",
        "Spielstand laden für Teufelswaffen-Werte.",
        "STATUS", "ERWECKT ", "VERSIEG.", "BESITZ", "KILLS GES.", "ORT",
        "BES  CHAR     WAFFE            KILLS    ANG-BONUS   MAX (9999)",
        "WAFFEN-BONUS", "BASIS P.ANG", "BASIS F.ANG",
        "L-Halten Arte-Set B (8 Artes)", "Geänderte Artes Freischalten", "Gruppen-KI Verbessert", "Top 4 Geänderte Artes füllen",
        "Charakter", "MAX NUTZ", "[LADEN]",
        "L + O/RICHTUNG IM KAMPF HALTEN FÜR SET B (LOSLASSEN = SET A)",
        "Kette Geänderte Artes: Normal > Basis > Arkan > Geändert > Mystisch.",
        "[L/R/X] Ändern   [SQ] Leeren   [L + Rechter Stick = 12 Artes]",
        "[L/R] Tab  [X] Wahl  [TRI] Sprache  [O] Schließen",
        "[L/R] Tab  [SQ] Filter  [X] Haken  [TRI] Sprache  [O] Zu",
        "[L/R] Tab  [HOCH/RUNT] Wahl  [TRI] Sprache  [O] Zu",
        "[L/R] Tab  [L/R/X] Ändern  [SQ] Leeren  [TRI] Sprache"
    },
    { /* IT */
        "TRUCCHI", "MISSIONI", "MALEDETTE", "LOTTA", "MISSIONI", "ARMI MALED.", "TITOLO",
        "TUTTE", "DA FARE", "ATTO 1", "ATTO 2", "ATTO 3",
        "FILTRO", "COMPLETATE", "MANCABILE", "Tutte le missioni completate!",
        "QUANDO", "DOVE", "PREMIO",
        "Carica un salvataggio per vedere le Armi Maledette.",
        "STATO", "RISVEGL.", "SIGILL. ", "POSSED.", "KILLS TOT.", "LUOGO",
        "POS  PERS.    ARMA             KILLS    BONUS ATT   MAX (9999)",
        "BONUS ARMA", "ATT.F BASE", "ATT.M BASE",
        "Set B Arti (Tieni L)", "Regola Arti Alterate", "IA Alleata Migliorata", "Riempi 4 Arti Alterate",
        "Personaggio", "USI MAX", "[CARICA]",
        "TIENI L + O/DIR IN LOTTA PER SET B (TORNA A SET A AL RILASCIO)",
        "Catena Arti Alterate: Normale > Base > Arcana > Alterata > Mistica.",
        "[SX/DX/X] Modif.   [SQ] Pulisci   [L + Stick Destro = 12 Arti]",
        "[L/R] Scheda  [X] Attiva  [TRI] Lingua  [O] Chiudi",
        "[L/R] Scheda  [SQ] Filtro  [X] Segna  [TRI] Lingua  [O] Chiudi",
        "[L/R] Scheda  [SU/GIÙ] Vedi  [TRI] Lingua  [O] Chiudi",
        "[L/R] Scheda  [SX/DX/X] Modif.  [SQ] Pulisci  [TRI] Lingua"
    },
    { /* PT */
        "TRAPAÇAS", "MISSÕES", "MALDITAS", "COMBATE", "MISSÕES", "ARMAS MALD.", "TÍTULO",
        "TODAS", "PEND.", "ATO 1", "ATO 2", "ATO 3",
        "FILTRO", "CONCLUÍDAS", "PERDÍVEL", "Todas as missões concluídas!",
        "QUANDO", "ONDE", "PRÊMIO",
        "Carregue um save para ver as Armas Malditas.",
        "ESTADO", "DESPERTA", "SELADA  ", "OBTIDAS", "ABATES TOT.", "LOCAL",
        "OBT  PERS.    ARMA             ABATES   BÔNUS ATQ   MAX (9999)",
        "BÔNUS ARMA", "ATQ.F BASE", "ATQ.M BASE",
        "Set B de Artes (Segurar L)", "Regra de Artes Alteradas", "IA Aliada Melhorada", "Preencher 4 Artes Alteradas",
        "Personagem", "USOS MÁX", "[CARREGAR]",
        "SEGURE L + O/DIR EM BATALHA PARA SET B (VOLTA AO SET A AO SOLTAR)",
        "Cadeia Artes Alteradas: Normal > Base > Arcana > Alterada > Mística.",
        "[ESQ/DIR/X] Editar   [SQ] Limpar   [L + Analógico Dir. = 12 Artes]",
        "[L/R] Aba  [X] Ativar  [TRI] Idioma  [O] Fechar",
        "[L/R] Aba  [SQ] Filtro  [X] Marcar  [TRI] Idioma  [O] Fechar",
        "[L/R] Aba  [CIMA/BAIXO] Ver  [TRI] Idioma  [O] Fechar",
        "[L/R] Aba  [ESQ/DIR/X] Editar  [SQ] Limpar  [TRI] Idioma"
    }
};

/* Localized Tab 0 (Cheats / Extras) names & descriptions for ES/FR/DE/IT/PT */
static const char *s_cheat_i18n[5][NUM_CHEAT_ITEMS][2] = {
    { /* 0: ES (Español) */
        {"Idioma / Language",             "Cambia el idioma del menú y parches lang/<code>/ (auto-guardado)"},
        {"Auto-Avanzar Diálogo con Voz",  "Avanza los cuadros de texto al terminar el audio de voz"},
#if TOA_SHOW_60FPS_FIELD_TOGGLE
        {"60 FPS en Campo (Beta)",        "Desbloquea 60 FPS en pueblos y mapas con dt=1/60"},
#endif
        {"Banco de Guardado (400 Ran.)",  "Alterna 8 tarjetas virtuales (50 ranuras c/u; B1=defecto)"},
        {"100% Botín y Robo",             "Garantiza caída de objetos y 100% de éxito al robar"},
        {"1 Golpe KO (Enemigos 1 PV)",    "Reduce todos los enemigos vivos en batalla a 1 PV"},
        {"Grupo a 1 PV (Restaura al OFF)","Reduce el grupo vivo a 1 PV; restaura PV al desactivar"},
        {"Objetos IA Rápidos",            "Elimina la espera y recarga de objetos pedidos a la IA"},
#if TOA_EXPANDED_AI_ITEMS_HOOK
        {"Objetos IA Ampliados (Vida)",   "La IA usa Bot. Vida/Panacea/Piedra y Geles avanzados"},
#endif
        {"Todos Equipan Tutti",           "Permite que varios personajes equipen Tutti a la vez"},
        {"Modo Batalla Solo (Líder)",     "Combate solo con el Puesto 1; restaura el grupo al salir"},
        {"Cambiar Grupo: Puesto 1",       "Cambia el personaje (incl. Asch) en el Puesto 1"},
        {"Cambiar Grupo: Puesto 2",       "Cambia el personaje o Vacío en el Puesto 2"},
        {"Cambiar Grupo: Puesto 3",       "Cambia el personaje o Vacío en el Puesto 3"},
        {"Cambiar Grupo: Puesto 4",       "Cambia el personaje o Vacío en el Puesto 4"},
        {"Maestría Cocina al Máximo",     "Cocinar una receta una vez la sube a 3 estrellas (30 usos)"},
        {"Auto-Analizar Enemigos (Lente)","Desbloquea datos de Lente Mágica de los 320 enemigos"},
        {"PV Infinitos (Todo el Grupo)",  "Mantiene los PV del grupo al máximo"},
        {"PT Infinitos (Todo el Grupo)",  "Mantiene los PT del grupo al máximo"},
        {"Límite Siempre al Máximo",      "Mantiene la barra de Límite llena (1000) para los 7"},
        {"Modo Dios (9999 PV / 999 PT)",  "Sube PV y PT actuales y máximos a 9999 / 999"},
        {"Gald Máximo (9.999.999)",       "Bloquea el Gald en 9.999.999"},
        {"Grado Máximo (99.999,99)",      "Bloquea el Grado al máximo para la Tienda de Grado"},
        {"Peinado de Luke",               "Alterna Normal / Pelo Largo / Pelo Corto en vivo"},
        {"Curar Grupo Completo (PV+PT)",  "Un uso: restaura PV y PT al máximo a los 7 personajes"},
        {"+10.000 EXP (Todo el Grupo)",   "Un uso: añade 10.000 EXP a los 7 personajes"},
#if TOA_LEVEL1_RESET_CHEATS
        {"Reiniciar a Nv.1 (Mant. Stats)","Un uso: Nv.1 y 0 EXP a los 7; mantiene stats para Tutti"},
        {"Reiniciar a Nv.1 (Stats Base)", "Un uso: reinicio real a Nv.1 (EXP, stats base y Núcleos)"},
#endif
        {"+100.000 Gald",                 "Un uso: añade 100.000 Gald"},
        {"Rellenar Geles y Objetos (x15)","Un uso: pone todos los Geles, Botellas y Hierbas en 15"},
        {"Rellenar Ingredientes (x15)",   "Un uso: pone todos los ingredientes de cocina en 15"},
        {"Desbloquear Todos los Núcleos", "Un uso: añade x1 de cada Núcleo de Capacidad (incl. Tutti)"},
        {"Equipar Tutti a Todos",         "Un uso: desbloquea y equipa Tutti en los 7 personajes"},
        {"Cámaras CF Máx. (x98 las 4)",   "Un uso: pone Carmín/Cobalto/Hierba/Luz Solar en 98"},
        {"Nivel Cámaras CF Máx. (Artes)", "Un uso: sube al Nv.5 las 4 Cámaras CF de todas las artes"},
        {"Desbloquear Todas las Artes",   "Un uso: desbloquea todas las artes para los 7 personajes"},
        {"Desbloquear Todos los Títulos", "Un uso: desbloquea todos los títulos para los 7 personajes"},
        {"Bajas Armas Malditas (+1000)",  "Un uso: suma +1000 bajas a los 7 (poder Arma Maldita)"}
    },
    { /* 1: FR (Français) */
        {"Langue / Language",             "Change la langue du menu et des patchs lang/<code>/"},
        {"Avance Auto Dialogues Vocaux",  "Passe automatiquement le texte après la fin de la voix"},
#if TOA_SHOW_60FPS_FIELD_TOGGLE
        {"60 FPS Exploration (Bêta)",     "Débloque 60 FPS en ville et sur carte avec dt=1/60"},
#endif
        {"Banque Sauvegarde (400 Empl.)", "Alterne 8 cartes mémoire virtuelles (50 empl. chacune)"},
        {"100% Butin & Vol",              "Garantit les objets ennemis et 100% de réussite au vol"},
        {"KO en 1 Coup (Ennemis 1 PV)",   "Réduit tous les ennemis en combat à 1 PV"},
        {"Groupe à 1 PV (Restaure OFF)",  "Met le groupe vivant à 1 PV ; restaure les PV sur OFF"},
        {"Objets IA Instantanés",        "Supprime le délai et temps de recharge des objets IA"},
#if TOA_EXPANDED_AI_ITEMS_HOOK
        {"Objets IA Étendus (Vie/Gels)",  "L'IA utilise Fioles de Vie/Panacée et Gels avancés"},
#endif
        {"Tutti Équipable par Tous",      "Permet à plusieurs alliés d'équiper Tutti en même temps"},
        {"Combat Solo (Chef Uniquement)", "Combats en solo avec Empl. 1 ; rétablit le groupe après"},
        {"Groupe : Emplacement 1 (Chef)", "Change le personnage (incl. Asch) en Emplacement 1"},
        {"Groupe : Emplacement 2",        "Change le personnage ou Vide en Emplacement 2"},
        {"Groupe : Emplacement 3",        "Change le personnage ou Vide en Emplacement 3"},
        {"Groupe : Emplacement 4",        "Change le personnage ou Vide en Emplacement 4"},
        {"Maîtrise Cuisine Max",          "Cuisiner une recette une fois la passe à 3 étoiles (30)"},
        {"Auto-Analyse Ennemis (Loupe)",  "Débloque les données Loupe Magique des 320 ennemis"},
        {"PV Infinis (Tout le Groupe)",   "Maintient les PV du groupe au maximum"},
        {"PT Infinis (Tout le Groupe)",   "Maintient les PT du groupe au maximum"},
        {"Overlimit Toujours Max",        "Maintient la jauge Overlimit pleine (1000) pour les 7"},
        {"Mode Dieu (9999 PV / 999 PT)",  "Monte les PV/PT actuels et max à 9999 / 999"},
        {"Gald Maximum (9 999 999)",      "Bloque les Galds à 9 999 999"},
        {"Grade Maximum (99 999,99)",     "Bloque le Grade au maximum pour la Boutique Grade"},
        {"Coiffure de Luke",              "Alterne Normal / Cheveux Longs / Cheveux Courts"},
        {"Soin Complet Groupe (PV+PT)",   "Action : restaure tous les PV/PT des 7 personnages"},
        {"+10 000 EXP (Tout le Groupe)",  "Action : ajoute 10 000 EXP aux 7 personnages"},
#if TOA_LEVEL1_RESET_CHEATS
        {"Reset Nv.1 (Garder Stats)",     "Action : Nv.1 & 0 EXP aux 7 ; garde les stats pour Tutti"},
        {"Reset Nv.1 (Stats de Base)",    "Action : vrai reset Nv.1 (EXP, stats de base & Noyaux C.)"},
#endif
        {"+100 000 Gald",                "Action : ajoute 100 000 Gald"},
        {"Remplir Gels & Objets (x15)",   "Action : met tous les Gels, Fioles et Herbes à 15"},
        {"Remplir Ingrédients (x15)",     "Action : met tous les ingrédients de cuisine à 15"},
        {"Débloquer Tous les Noyaux C.",  "Action : ajoute x1 de chaque Noyau (incl. Tutti)"},
        {"Équiper Tutti sur Tous",        "Action : débloque et équipe Tutti sur les 7 alliés"},
        {"Chambres CF Max (x98 les 4)",   "Action : met Carmin/Cobalt/Herbe/Soleil à 98"},
        {"Niveaux CF Max (Tous Artes)",   "Action : passe au Nv.5 les 4 Chambres CF de tous Artes"},
        {"Débloquer Tous les Artes",      "Action : débloque tous les artes pour les 7 alliés"},
        {"Débloquer Tous les Titres",     "Action : débloque tous les titres pour les 7 alliés"},
        {"Boost Kills Armes Maud. (+1000)","Action : ajoute +1000 kills aux 7 (Armes Maudites)"}
    },
    { /* 2: DE (Deutsch) */
        {"Sprache / Language",            "Wechselt Menü- und Patch-Sprache lang/<code>/ (gespeichert)"},
        {"Auto-Weiter bei Sprachausgabe", "Schaltet Dialogboxen nach Ende der Stimme automatisch weiter"},
#if TOA_SHOW_60FPS_FIELD_TOGGLE
        {"60 FPS Feld (Beta)",            "Schaltet 60 FPS in Städten & Feldern mit dt=1/60 frei"},
#endif
        {"Speicherbank (400 Plätze)",     "Wechselt 8 virtuelle Speicherkarten (je 50 Plätze)"},
        {"100% Beute & Stehlen",          "Garantiert Gegner-Drops & 100% Stehl-Erfolg"},
        {"1-Hit KO (Gegner 1 KP)",        "Setzt alle lebenden Gegner im Kampf auf 1 KP"},
        {"Gruppe 1 KP (Stellt bei AUS)",  "Setzt lebende Gruppe auf 1 KP; stellt KP bei AUS her"},
        {"Smarte KI-Items (Kein Verzug)", "Überspringt KI-Item-Wartezeit & Abklingzeit"},
#if TOA_EXPANDED_AI_ITEMS_HOOK
        {"Erweiterte KI-Items (Leben)",   "KI nutzt Lebens-/Allheiltrank & starke/Gruppen-Gele"},
#endif
        {"Alle Können Tutti Ausrüsten",   "Erlaubt mehreren Gruppenmitgliedern Tutti gleichzeitig"},
        {"Solo-Kampfmodus (Nur Anführer)","Kämpfe allein als Platz 1; Gruppe danach wiederhergestellt"},
        {"Gruppe Tauschen: Platz 1",      "Wechselt Charakter (inkl. Asch) auf Kampfplatz 1"},
        {"Gruppe Tauschen: Platz 2",      "Wechselt Charakter oder Leer auf Kampfplatz 2"},
        {"Gruppe Tauschen: Platz 3",      "Wechselt Charakter oder Leer auf Kampfplatz 3"},
        {"Gruppe Tauschen: Platz 4",      "Wechselt Charakter oder Leer auf Kampfplatz 4"},
        {"Sofort Max. Koch-Meisterschaft","Einmal kochen bringt jedes Rezept auf 3 Sterne (30x)"},
        {"Auto-Gegneranalyse (Linse)",    "Schaltet Magische Linse für alle 320 Gegner frei"},
        {"Unendlich KP (Alle)",           "Hält KP aller Gruppenmitglieder auf Maximum"},
        {"Unendlich TP (Alle)",           "Hält TP aller Gruppenmitglieder auf Maximum"},
        {"Immer Max. Overlimit",          "Hält Overlimit-Leiste voll (1000) für alle 7"},
        {"Gott-Modus (9999 KP / 999 TP)", "Setzt aktuelle & max. KP/TP auf 9999 / 999"},
        {"Max. Gald (9.999.999)",         "Hält Gald auf 9.999.999"},
        {"Max. Rang (99.999,99)",         "Hält Rang auf Maximum für den Rang-Shop"},
        {"Lukes Frisur",                  "Wechselt Normal / Langhaar / Kurzhaar live"},
        {"Volle Gruppenheilung (KP+TP)",  "Einmalig: stellt KP & TP aller 7 voll wieder her"},
        {"+10.000 EP (Alle)",             "Einmalig: fügt allen 7 Charakteren 10.000 EP hinzu"},
#if TOA_LEVEL1_RESET_CHEATS
        {"Reset auf Lv.1 (Werte Beh.)",   "Einmalig: Lv.1 & 0 EP für alle 7; behält Werte für Tutti"},
        {"Reset auf Lv.1 (Basiswerte)",   "Einmalig: echter Lv.1-Reset (EP, Basiswerte & Kern-Boni)"},
#endif
        {"+100.000 Gald",                 "Einmalig: fügt 100.000 Gald hinzu"},
        {"Gele & Werkzeuge Auffüllen x15","Einmalig: setzt alle Gele, Flaschen & Kräuter auf 15"},
        {"Kochzutaten Auffüllen (x15)",   "Einmalig: setzt alle Kochzutaten auf 15"},
        {"Alle Kapazitätskerne Frei",     "Einmalig: gibt x1 von jedem Kern (inkl. Tutti)"},
        {"Tutti für Alle Ausrüsten",      "Einmalig: schaltet Tutti für alle 7 frei & rüstet aus"},
        {"Max. FS-Kammern (x98 Alle 4)",  "Einmalig: setzt Karmin/Kobalt/Gras/Sonne auf 98"},
        {"Max. FS-Level (Alle Artes)",    "Einmalig: max. alle 4 FS-Kammer-Level (Lv5) auf Artes"},
        {"Alle Artes Freischalten",       "Einmalig: schaltet alle Artes für alle 7 frei"},
        {"Alle Titel Freischalten",       "Einmalig: schaltet alle Titel für alle 7 frei"},
        {"Teufelswaffen-Kills (+1000)",   "Einmalig: +1000 Kills für alle 7 (Teufelswaffen-Kraft)"}
    },
    { /* 3: IT (Italiano) */
        {"Lingua / Language",             "Cambia lingua menu e patch lang/<code>/ (salvata)"},
        {"Avanzamento Auto Dialoghi",     "Avanza i dialoghi subito dopo la fine della voce"},
#if TOA_SHOW_60FPS_FIELD_TOGGLE
        {"60 FPS Esplorazione (Beta)",    "Sblocca 60 FPS in città e campi con dt=1/60"},
#endif
        {"Banco Salvataggi (400 Slot)",   "Alterna 8 memory card virtuali (50 slot ciascuna)"},
        {"100% Drop & Furto",             "Garantisce oggetti dai nemici e 100% furto riuscito"},
        {"KO in 1 Colpo (Nemici 1 PV)",   "Porta tutti i nemici vivi in battaglia a 1 PV"},
        {"Gruppo a 1 PV (Ripristina OFF)","Porta il gruppo vivo a 1 PV; ripristina i PV su OFF"},
        {"Oggetti IA Istantanei",        "Salta attesa e ricarica degli oggetti chiesti all'IA"},
#if TOA_EXPANDED_AI_ITEMS_HOOK
        {"Oggetti IA Estesi (Vita/Gel)",  "L'IA usa Fiale Vita/Panacea/Pietra e Gel avanzati"},
#endif
        {"Tutti Equipaggiano Tutti",      "Permette a più membri del gruppo di equipaggiare Tutti"},
        {"Modalità Solo (Solo Leader)",   "Combatti solo con Slot 1; ripristina il gruppo dopo"},
        {"Cambia Gruppo: Slot 1 (Leader)","Cambia personaggio (incl. Asch) nello Slot 1"},
        {"Cambia Gruppo: Slot 2",         "Cambia personaggio o Vuoto nello Slot 2"},
        {"Cambia Gruppo: Slot 3",         "Cambia personaggio o Vuoto nello Slot 3"},
        {"Cambia Gruppo: Slot 4",         "Cambia personaggio o Vuoto nello Slot 4"},
        {"Maestria Cucina al Massimo",    "Cucinare una ricetta una volta la porta a 3 stelle (30)"},
        {"Auto-Analisi Nemici (Lente)",   "Sblocca dati Lente Magica per tutti i 320 nemici"},
        {"PV Infiniti (Tutto il Gruppo)", "Mantiene i PV del gruppo al massimo"},
        {"PT Infiniti (Tutto il Gruppo)", "Mantiene i PT del gruppo al massimo"},
        {"Overlimit Sempre al Massimo",   "Mantiene la barra Overlimit piena (1000) per tutti e 7"},
        {"Modalità Dio (9999 PV/999 PT)", "Porta PV e PT attuali e massimi a 9999 / 999"},
        {"Gald Massimi (9.999.999)",      "Blocca i Gald a 9.999.999"},
        {"Grado Massimo (99.999,99)",     "Blocca il Grado al massimo per il Negozio Grado"},
        {"Capelli di Luke",               "Alterna Normale / Capelli Lunghi / Capelli Corti"},
        {"Cura Completa Gruppo (PV+PT)",  "Azione: ripristina PV e PT al massimo per tutti e 7"},
        {"+10.000 ESP (Tutto il Gruppo)", "Azione: aggiunge 10.000 ESP a tutti e 7 i personaggi"},
#if TOA_LEVEL1_RESET_CHEATS
        {"Reset a Lv.1 (Mantieni Stat)",  "Azione: Lv.1 e 0 ESP ai 7; mantiene le stat per Tutti"},
        {"Reset a Lv.1 (Stat di Base)",   "Azione: vero reset Lv.1 (ESP, stat base e bonus Nuclei)"},
#endif
        {"+100.000 Gald",                 "Azione: aggiunge 100.000 Gald"},
        {"Riempi Gel e Strumenti (x15)",  "Azione: imposta tutti i Gel, Fiale ed Erbe a 15"},
        {"Riempi Ingredienti (x15)",      "Azione: imposta tutti gli ingredienti di cucina a 15"},
        {"Sblocca Tutti i Nuclei C.",     "Azione: aggiunge x1 di ogni Nucleo (incl. Tutti)"},
        {"Equipaggia Tutti a Tutti",      "Azione: sblocca ed equipaggia Tutti su tutti e 7"},
        {"Camere CF Max (x98 Tutte 4)",   "Azione: imposta Carminio/Cobalto/Erba/Sole a 98"},
        {"Livelli CF Max (Tutte Arti)",   "Azione: porta a Lv.5 tutte e 4 le Camere CF sulle arti"},
        {"Sblocca Tutte le Arti",         "Azione: sblocca tutte le arti per tutti e 7"},
        {"Sblocca Tutti i Titoli",        "Azione: sblocca tutti i titoli per tutti e 7"},
        {"Bonus Kills Maledette (+1000)", "Azione: aggiunge +1000 kills a tutti e 7 (Armi Maled.)"}
    },
    { /* 4: PT (Português) */
        {"Idioma / Language",             "Alterna o idioma do menu e patches lang/<code>/ (salvo)"},
        {"Auto-Avançar Diálogo com Voz",  "Avança as caixas de diálogo logo após a fala terminar"},
#if TOA_SHOW_60FPS_FIELD_TOGGLE
        {"60 FPS no Campo (Beta)",        "Desbloqueia 60 FPS em cidades e campos com dt=1/60"},
#endif
        {"Banco de Saves (400 Slots)",    "Alterna 8 memory cards virtuais (50 slots cada; B1=padrão)"},
        {"100% Drop e Roubo",             "Garante queda de itens inimigos e 100% de roubo"},
        {"KO em 1 Golpe (Inimigos 1 HP)", "Reduz todos os inimigos vivos em batalha para 1 HP"},
        {"Grupo 1 HP (Restaura no OFF)",  "Deixa o grupo vivo com 1 HP; restaura HP ao desligar"},
        {"Itens IA Rápidos (Sem Atraso)", "Remove espera e recarga dos itens pedidos à IA"},
#if TOA_EXPANDED_AI_ITEMS_HOOK
        {"Itens IA Expandidos (Vida/Gel)","IA usa Frasco Vida/Panaceia/Pedra e Géis avançados"},
#endif
        {"Todos Equipam Tutti",           "Permite vários personagens equiparem Tutti ao mesmo tempo"},
        {"Modo Batalha Solo (Líder)",     "Lute solo com o Slot 1; grupo restaurado ao terminar"},
        {"Trocar Grupo: Slot 1 (Líder)",  "Alterna qualquer personagem (incl. Asch) no Slot 1"},
        {"Trocar Grupo: Slot 2",          "Alterna qualquer personagem ou Vazio no Slot 2"},
        {"Trocar Grupo: Slot 3",          "Alterna qualquer personagem ou Vazio no Slot 3"},
        {"Trocar Grupo: Slot 4",          "Alterna qualquer personagem ou Vazio no Slot 4"},
        {"Maestria Culinária Máxima",     "Cozinhar uma receita uma vez sobe para 3 estrelas (30x)"},
        {"Auto-Analisar Inimigos (Lente)","Desbloqueia Lente Mágica para todos os 320 inimigos"},
        {"HP Infinito (Todo o Grupo)",    "Mantém o HP do grupo sempre no máximo"},
        {"TP Infinito (Todo o Grupo)",    "Mantém o TP do grupo sempre no máximo"},
        {"Overlimit Sempre Máximo",       "Mantém a barra de Overlimit cheia (1000) para os 7"},
        {"Modo Deus (9999 HP / 999 TP)",  "Aumenta HP e TP atuais e máximos para 9999 / 999"},
        {"Gald Máximo (9.999.999)",       "Trava o Gald em 9.999.999"},
        {"Grade Máxima (99.999,99)",      "Trava a Grade no máximo para a Loja de Grade"},
        {"Cabelo do Luke",                "Alterna Normal / Cabelo Longo / Cabelo Curto ao vivo"},
        {"Curar Grupo Completo (HP+TP)",  "Ação: restaura HP e TP completos para os 7 personagens"},
        {"+10.000 EXP (Todo o Grupo)",    "Ação: adiciona 10.000 EXP para os 7 personagens"},
#if TOA_LEVEL1_RESET_CHEATS
        {"Resetar p/ Nv.1 (Manter Stat)", "Ação: Nv.1 e 0 EXP nos 7; mantém status para Tutti"},
        {"Resetar p/ Nv.1 (Status Base)", "Ação: reset real p/ Nv.1 (EXP, status base e Núcleos)"},
#endif
        {"+100.000 Gald",                 "Ação: adiciona 100.000 Gald"},
        {"Encher Géis e Itens (x15)",     "Ação: define todos os Géis, Frascos e Ervas para 15"},
        {"Encher Ingredientes (x15)",     "Ação: define todos os ingredientes de cozinha para 15"},
        {"Desbloquear Todos Núcleos C.",  "Ação: adiciona x1 de cada Núcleo (incl. Tutti)"},
        {"Equipar Tutti em Todos",        "Ação: desbloqueia e equipa Tutti nos 7 personagens"},
        {"Câmaras CF Máx. (x98 Todas 4)", "Ação: define Carmim/Cobalto/Grama/Luz Solar para 98"},
        {"Níveis CF Máx. (Todas Artes)",  "Ação: coloca no Nv.5 as 4 Câmaras CF em todas artes"},
        {"Desbloquear Todas as Artes",    "Ação: desbloqueia todas as artes para os 7 personagens"},
        {"Desbloquear Todos os Títulos",  "Ação: desbloqueia todos os títulos para os 7 personagens"},
        {"Abates Armas Malditas (+1000)", "Ação: soma +1000 abates aos 7 (poder Arma Maldita)"}
    }
};

static const char *ovl_cheat_name(int idx)
{
#if TOA_OVERLAY_I18N
    int l = toa_lang_get();
    if (l >= 1 && l <= 5 && idx >= 0 && idx < NUM_CHEAT_ITEMS)
        return s_cheat_i18n[l - 1][idx][0];
#endif
    return s_cheat_items[idx].name;
}

static const char *ovl_cheat_desc(int idx)
{
#if TOA_OVERLAY_I18N
    int l = toa_lang_get();
    if (l >= 1 && l <= 5 && idx >= 0 && idx < NUM_CHEAT_ITEMS)
        return s_cheat_i18n[l - 1][idx][1];
#endif
    return s_cheat_items[idx].desc;
}

static const OvlI18n *ovl_tr(void)
{
#if TOA_OVERLAY_I18N
    int l = toa_lang_get();
    if (l >= 0 && l < 6) return &s_i18n[l];
#endif
    return &s_i18n[0];
}

static void draw_rect(float x, float y, float w, float h, uint32_t rgba)
{
    GxvState st;
    memset(&st, 0, sizeof(st));
    st.tex = 0;
    st.addr_u = GXV_ADDR_CLAMP;
    st.addr_v = GXV_ADDR_CLAMP;
    st.blend = 1;
    st.src = GXV_BLEND_SRCALPHA;
    st.dst = GXV_BLEND_INVSRCALPHA;
    st.atest = GXV_AT_ALWAYS;
    st.zfunc = GXV_Z_OFF;
    st.space = GXV_SPACE_NDC;
    st.cull = GXV_CULL_NONE;
    st.color_write = 1;

    float x0 = OVL_NDC_X(x),     x1 = OVL_NDC_X(x + w);
    float y0 = OVL_NDC_Y(y),     y1 = OVL_NDC_Y(y + h);
    GxvVert v[6] = {
        {x0, y0, 0.5f, 1.0f, rgba, 0.0f, 0.0f, 1.0f},
        {x1, y0, 0.5f, 1.0f, rgba, 0.0f, 0.0f, 1.0f},
        {x1, y1, 0.5f, 1.0f, rgba, 0.0f, 0.0f, 1.0f},
        {x0, y0, 0.5f, 1.0f, rgba, 0.0f, 0.0f, 1.0f},
        {x1, y1, 0.5f, 1.0f, rgba, 0.0f, 0.0f, 1.0f},
        {x0, y1, 0.5f, 1.0f, rgba, 0.0f, 0.0f, 1.0f},
    };
    gxv_draw(GXV_TRIANGLES, v, 6, &st);
}

static void draw_border(float x, float y, float w, float h, float t, uint32_t rgba)
{
    draw_rect(x, y, w, t, rgba);
    draw_rect(x, y + h - t, w, t, rgba);
    draw_rect(x, y, t, h, rgba);
    draw_rect(x + w - t, y, t, h, rgba);
}

static void draw_text(float x, float y, float sc, uint32_t rgba, const char *s)
{
    if (!s || !*s || s_font_tex <= 0) return;
    GxvState st;
    memset(&st, 0, sizeof(st));
    st.tex = s_font_tex;
    st.linear = 0;
    st.addr_u = GXV_ADDR_CLAMP;
    st.addr_v = GXV_ADDR_CLAMP;
    st.blend = 1;
    st.src = GXV_BLEND_SRCALPHA;
    st.dst = GXV_BLEND_INVSRCALPHA;
    st.atest = GXV_AT_GREATER;
    st.aref = 16;
    st.zfunc = GXV_Z_OFF;
    st.space = GXV_SPACE_NDC;
    st.cull = GXV_CULL_NONE;
    st.color_write = 1;

    GxvVert buf[6 * 64];
    unsigned nv = 0;
    float cx = x;
    float cw = 7.0f * sc;
    float ch = 8.0f * sc;
    float step = 6.5f * sc;
    float y0 = OVL_NDC_Y(y);
    float y1 = OVL_NDC_Y(y + ch);

    const char *p = s;
    while (*p) {
        int idx = decode_utf8_glyph(&p);
        float u0 = (float)((idx & 15) * 8) / 128.0f;
        float v0 = (float)((idx >> 4) * 8) / 128.0f;
        float u1 = u0 + 7.0f / 128.0f;
        float v1 = v0 + 8.0f / 128.0f;
        float x0 = OVL_NDC_X(cx), x1 = OVL_NDC_X(cx + cw);

        buf[nv++] = (GxvVert){x0, y0, 0.5f, 1.0f, rgba, u0, v0, 1.0f};
        buf[nv++] = (GxvVert){x1, y0, 0.5f, 1.0f, rgba, u1, v0, 1.0f};
        buf[nv++] = (GxvVert){x1, y1, 0.5f, 1.0f, rgba, u1, v1, 1.0f};
        buf[nv++] = (GxvVert){x0, y0, 0.5f, 1.0f, rgba, u0, v0, 1.0f};
        buf[nv++] = (GxvVert){x1, y1, 0.5f, 1.0f, rgba, u1, v1, 1.0f};
        buf[nv++] = (GxvVert){x0, y1, 0.5f, 1.0f, rgba, u0, v1, 1.0f};
        cx += step;
        if (nv >= 6 * 64) { gxv_draw(GXV_TRIANGLES, buf, nv, &st); nv = 0; }
    }
    if (nv > 0) gxv_draw(GXV_TRIANGLES, buf, nv, &st);
}

static void draw_text_fit(float x, float y, float sc, float max_x, uint32_t rgba, const char *s)
{
    if (!s || !*s) return;
    size_t len = utf8_glyph_count(s);
    float w = ((float)(len > 0 ? len - 1 : 0) * 6.5f + 7.0f) * sc;
    float avail = max_x - x;
    if (avail > 8.0f && w > avail) sc *= (avail / w);
    draw_text(x, y, sc, rgba, s);
}

void toa_overlay_draw(void)
{
    ensure_font_tex();
    if (s_font_tex <= 0) return;

    const uint32_t C_BG      = OVL_RGBA(12, 20, 36, 224);
    const uint32_t C_HDR     = OVL_RGBA(22, 42, 68, 240);
    const uint32_t C_BORDER  = OVL_RGBA(212, 182, 106, 235);
    const uint32_t C_TEAL    = OVL_RGBA(80, 210, 195, 255);
    const uint32_t C_GOLD    = OVL_RGBA(245, 212, 120, 255);
    const uint32_t C_WHITE   = OVL_RGBA(242, 246, 252, 255);
    const uint32_t C_MUTED   = OVL_RGBA(160, 175, 195, 255);
    const uint32_t C_GREEN   = OVL_RGBA(105, 235, 130, 255);
    const uint32_t C_RED     = OVL_RGBA(255, 115, 115, 255);
    const uint32_t C_SEL_BG  = OVL_RGBA(44, 88, 128, 215);

    /* Main window */
    draw_rect(36, 22, 568, 404, C_BG);
    draw_border(36, 22, 568, 404, 2.0f, C_BORDER);

    /* Header bar + Tabs */
    const OvlI18n *tr = ovl_tr();
    draw_rect(38, 24, 564, 34, C_HDR);
#ifdef TOA_TRACKERS_ONLY
    if (s_tab != 1 && s_tab != 2) s_tab = 1;
    draw_rect(44,  28, 136, 26, s_tab == 1 ? C_SEL_BG : OVL_RGBA(18, 28, 48, 180));
    draw_rect(188, 28, 152, 26, s_tab == 2 ? C_SEL_BG : OVL_RGBA(18, 28, 48, 180));
    draw_text_fit(54,  36, 1.15f, 174.0f, s_tab == 1 ? C_GOLD : C_MUTED, tr->tab_sq_rel);
    draw_text_fit(198, 36, 1.15f, 334.0f, s_tab == 2 ? C_GOLD : C_MUTED, tr->tab_da_rel);
#else
    draw_rect(44,  28,  94, 26, s_tab == 0 ? C_SEL_BG : OVL_RGBA(18, 28, 48, 180));
    draw_rect(144, 28,  94, 26, s_tab == 1 ? C_SEL_BG : OVL_RGBA(18, 28, 48, 180));
    draw_rect(244, 28, 108, 26, s_tab == 2 ? C_SEL_BG : OVL_RGBA(18, 28, 48, 180));
    draw_rect(358, 28,  94, 26, s_tab == 3 ? C_SEL_BG : OVL_RGBA(18, 28, 48, 180));
    draw_text_fit(50,  36, 1.12f, 134.0f, s_tab == 0 ? C_GOLD : C_MUTED, tr->tab_cheats);
    draw_text_fit(150, 36, 1.12f, 234.0f, s_tab == 1 ? C_GOLD : C_MUTED, tr->tab_quests);
    draw_text_fit(250, 36, 1.12f, 348.0f, s_tab == 2 ? C_GOLD : C_MUTED, tr->tab_catalyst);
    draw_text_fit(364, 36, 1.12f, 448.0f, s_tab == 3 ? C_GOLD : C_MUTED, tr->tab_combat);
#endif

    /* Active language + Live RAM Status in top-right */
    char ltag[16];
    snprintf(ltag, sizeof(ltag), "[%s]", toa_lang_tag());
    draw_text(462, 36, 1.08f, C_GOLD, ltag);
    char info[64];
    if (game_ram_ready()) {
        uint32_t lv = gb(ADDR_CHAR_BASE + OFF_LVL);
        snprintf(info, sizeof(info), "LV:%u", lv);
        draw_text(508, 36, 1.08f, C_TEAL, info);
    } else {
        draw_text_fit(506, 36, 1.02f, 594.0f, C_MUTED, tr->title_lbl);
    }

    if (s_tab == 0) {
        /* Tab 0: Cheat Menu */
        float y = 68.0f;
        int vis = 12;
        for (int row = 0; row < vis && (s_cheat_scr + row) < NUM_CHEAT_ITEMS; row++) {
            int i = s_cheat_scr + row;
            const CheatItem *it = &s_cheat_items[i];
            int sel = (i == s_cheat_cur);
            if (sel) draw_rect(44, y - 3, 552, 21, C_SEL_BG);
            draw_text_fit(52, y, 1.25f, 502.0f, sel ? C_GOLD : C_WHITE, ovl_cheat_name(i));

            if (it->flag) {
                int on = (s_cheats.flags & it->flag) != 0u;
                draw_text(516, y, 1.25f, on ? C_GREEN : C_MUTED, on ? "[ON ]" : "[OFF]");
            } else if (it->action == ACT_LANGUAGE) {
                char lb[16];
                snprintf(lb, sizeof(lb), "[ %s ]", toa_lang_tag());
                draw_text(508, y, 1.25f, C_GOLD, lb);
            } else if (it->action == ACT_AUTO_ADV) {
                int on = ((s_cheats.flags & CHEAT_NO_AUTO_ADV) == 0u);
                draw_text(516, y, 1.25f, on ? C_GREEN : C_MUTED, on ? "[ON ]" : "[OFF]");
            } else if (it->action == ACT_60FPS_FIELD) {
                int on = ((s_cheats.flags & CHEAT_60FPS_FIELD) != 0u);
                draw_text(516, y, 1.25f, on ? C_GREEN : C_MUTED, on ? "[ON ]" : "[OFF]");
            } else if (it->action == ACT_SAVE_BANK) {
                char bk[16];
                snprintf(bk, sizeof(bk), "[BNK%d]", (s_cheats.save_bank & 7) + 1);
                draw_text(508, y, 1.25f, s_cheats.save_bank == 0 ? C_TEAL : C_GOLD, bk);
            } else if (it->action == ACT_HAIR) {
                const char *hm = s_cheats.hair_mode == 0 ? "[NORM]" :
                                 s_cheats.hair_mode == 1 ? "[LONG]" : "[SHRT]";
                draw_text(508, y, 1.25f, C_TEAL, hm);
            } else if (it->action >= ACT_PARTY_0 && it->action <= ACT_PARTY_3) {
                static const char *pbadge[8] = {
                    "[----]", "[LUKE]", "[TEAR]", "[JADE]",
                    "[ANIS]", "[GUY ]", "[NAT ]", "[ASCH]"
                };
                uint8_t cid = game_ram_ready() ? gb(ADDR_PARTY_SLOTS + (uint32_t)(it->action - ACT_PARTY_0)) : 0u;
                if (cid > 7u) cid = 0u;
                draw_text(508, y, 1.25f, cid ? C_TEAL : C_MUTED, pbadge[cid]);
            } else {
                draw_text(512, y, 1.25f, C_TEAL, "[RUN]");
            }
            y += 22.0f;
        }
        /* Detail box */
        draw_rect(44, 340, 552, 46, C_HDR);
        draw_border(44, 340, 552, 46, 1.0f, C_TEAL);
        draw_text_fit(54, 350, 1.2f, 590.0f, C_WHITE, ovl_cheat_desc(s_cheat_cur));
        if (s_toast_ttl > 0 && s_toast[0]) {
            draw_text_fit(54, 368, 1.2f, 590.0f, C_GREEN, s_toast);
        }
    } else if (s_tab == 1) {
        /* Tab 1: Sidequest Tracker */
        int list[NUM_QUESTS];
        int cnt = build_sq_list(list);
        int done_tot = 0;
        for (int i = 0; i < NUM_QUESTS; i++) if ((s_sq_done >> i) & 1ull) done_tot++;

        const char *fnames[5] = {tr->flt_all, tr->flt_todo, tr->flt_a1, tr->flt_a2, tr->flt_a3};
        char hdr[96];
        snprintf(hdr, sizeof(hdr), "%s: %s (%d)    %s: %d/%d", tr->flt_hdr, fnames[s_sq_filter], cnt, tr->done_hdr, done_tot, NUM_QUESTS);
        draw_text_fit(48, 66, 1.15f, 592.0f, C_TEAL, hdr);

        float y = 86.0f;
        int vis = 11;
        for (int row = 0; row < vis && (s_sq_scr + row) < cnt; row++) {
            int qi = list[s_sq_scr + row];
            const Sidequest *q = &s_quests[qi];
            int done = (int)((s_sq_done >> qi) & 1ull);
            int sel = (s_sq_scr + row == s_sq_cur);
            if (sel) draw_rect(44, y - 3, 552, 20, C_SEL_BG);

            int is_auto = (int)((s_sq_auto >> qi) & 1ull);
            char line[64];
            snprintf(line, sizeof(line), "[%c] A%u %s", done ? (is_auto ? 'A' : 'X') : ' ', q->act, q->title);
            draw_text_fit(50, y, 1.18f, 510.0f, done ? C_GREEN : (sel ? C_GOLD : C_WHITE), line);
            if (q->missable && !done)      draw_text_fit(516, y, 1.08f, 592.0f, C_RED, tr->missable);
            else if (q->auto_addr && !done) draw_text(544, y, 1.1f, C_TEAL, "AUTO");
            y += 21.0f;
        }
        if (cnt == 0) {
            draw_text_fit(140, 180, 1.25f, 590.0f, C_GREEN, tr->all_done);
        }

        /* Bottom Detail Box */
        draw_rect(44, 322, 552, 66, C_HDR);
        draw_border(44, 322, 552, 66, 1.0f, C_TEAL);
        if (cnt > 0 && s_sq_cur < cnt) {
            const Sidequest *q = &s_quests[list[s_sq_cur]];
            char b1[96], b2[96], b3[96];
            snprintf(b1, sizeof(b1), "%s: %s", tr->when_lbl, q->window);
            snprintf(b2, sizeof(b2), "%s: %s", tr->where_lbl, q->loc);
            snprintf(b3, sizeof(b3), "%s: %s", tr->reward_lbl, q->reward);
            draw_text_fit(52, 330, 1.1f, 590.0f, C_GOLD,  b1);
            draw_text_fit(52, 348, 1.1f, 590.0f, C_WHITE, b2);
            draw_text_fit(52, 366, 1.1f, 590.0f, C_TEAL,  b3);
        }
    } else if (s_tab == 2) {
        /* Tab 2: Catalyst Weapons (Fell Arms) Live Stat Tracker */
        int ready = game_ram_ready();
        int awakened = 0;
        int owned_cnt = 0;
        uint32_t total_kills = 0u;
        if (ready) {
            awakened = ((!s_cheated_cores && gb(ADDR_TUTTI_CORE) > 0u) || ((s_sq_done >> 30) & 1ull)) ? 1 : 0;
            for (int i = 0; i < 6; i++) {
                if (gb(s_catalysts[i].item_addr) > 0u || ((s_sq_done >> s_catalysts[i].quest_idx) & 1ull))
                    owned_cnt++;
                total_kills += gw(ADDR_KILLS_BASE + (uint32_t)s_catalysts[i].char_idx * 4u);
            }
        }

        char st_hdr[96];
        if (!ready) {
            draw_text_fit(48, 68, 1.2f, 592.0f, C_MUTED, tr->load_save_cat);
        } else {
            snprintf(st_hdr, sizeof(st_hdr), "%s: %s   %s: %d/6   %s: %u",
                     tr->status_lbl, awakened ? tr->awakened : tr->sealed, tr->owned_lbl, owned_cnt, tr->kills_lbl, total_kills);
            draw_text_fit(48, 68, 1.15f, 592.0f, awakened ? C_GREEN : C_GOLD, st_hdr);
        }

        /* Table header */
        draw_text_fit(50, 94, 1.1f, 592.0f, C_TEAL, tr->cat_tbl_hdr);
        draw_rect(46, 108, 548, 1.0f, C_BORDER);

        float y = 118.0f;
        for (int i = 0; i < 6; i++) {
            const CatalystInfo *c = &s_catalysts[i];
            int sel = (i == s_cat_cur);
            if (sel) draw_rect(44, y - 4, 552, 28, C_SEL_BG);

            int owned = ready && (gb(c->item_addr) > 0u || ((s_sq_done >> c->quest_idx) & 1ull));
            uint32_t kills = ready ? gw(ADDR_KILLS_BASE + (uint32_t)c->char_idx * 4u) : 0u;
            uint32_t bonus = kills > 9999u ? 9999u : kills;

            char row[80];
            snprintf(row, sizeof(row), "%s  %-7s  %-15s  %5u     +%4u",
                     owned ? "[OK]" : "[--]", c->owner, c->weapon, kills, bonus);
            draw_text(48, y + 3, 1.18f, sel ? C_GOLD : (owned ? C_WHITE : C_MUTED), row);

            /* Progress bar toward 9,999 cap */
            float bx = 468.0f, by = y + 4.0f, bw = 118.0f, bh = 12.0f;
            draw_rect(bx, by, bw, bh, OVL_RGBA(18, 28, 48, 230));
            float fill = (float)bonus / 9999.0f;
            if (fill > 1.0f) fill = 1.0f;
            if (fill > 0.0f) {
                uint32_t bcol = (bonus >= 9999u) ? C_GOLD : (awakened ? C_GREEN : C_TEAL);
                draw_rect(bx + 1.0f, by + 1.0f, (bw - 2.0f) * fill, bh - 2.0f, bcol);
            }
            draw_border(bx, by, bw, bh, 1.0f, sel ? C_GOLD : C_MUTED);
            y += 32.0f;
        }

        /* Bottom Detail Box for Selected Character */
        draw_rect(44, 318, 552, 70, C_HDR);
        draw_border(44, 318, 552, 70, 1.0f, C_TEAL);
        const CatalystInfo *sc = &s_catalysts[s_cat_cur];
        if (ready) {
            uint32_t cb = ADDR_CHAR_BASE + (uint32_t)sc->char_idx * CHAR_STRIDE;
            uint32_t patk = gw(cb + OFF_PATK);
            uint32_t fatk = gw(cb + OFF_FATK);
            uint32_t kills = gw(ADDR_KILLS_BASE + (uint32_t)sc->char_idx * 4u);
            uint32_t bonus = kills > 9999u ? 9999u : kills;
            uint32_t eff_p = patk + bonus; if (eff_p > 9999u) eff_p = 9999u;
            uint32_t eff_f = fatk + bonus; if (eff_f > 9999u) eff_f = 9999u;
            char d1[96], d2[96], d3[96];
            snprintf(d1, sizeof(d1), "%s (%s)  |  %s: %u  |  %s: +%u",
                     sc->owner, sc->weapon, tr->kills_lbl, kills, tr->cat_bonus_lbl, bonus);
            snprintf(d2, sizeof(d2), "%s: %4u -> %s: %4u   |   %s: %4u -> %4u",
                     tr->cat_base_patk, patk, tr->awakened, eff_p, tr->cat_base_fatk, fatk, eff_f);
            snprintf(d3, sizeof(d3), "%s: %s", tr->loc_lbl, sc->loc);
            draw_text_fit(52, 326, 1.12f, 590.0f, C_GOLD,  d1);
            draw_text_fit(52, 346, 1.12f, 590.0f, awakened ? C_GREEN : C_WHITE, d2);
            draw_text_fit(52, 366, 1.10f, 590.0f, C_TEAL,  d3);
        } else {
            char d3[96];
            snprintf(d3, sizeof(d3), "%s (%s) - %s", sc->owner, sc->weapon, sc->loc);
            draw_text_fit(52, 346, 1.15f, 590.0f, C_WHITE, d3);
        }
    } else if (s_tab == 3) {
        /* Tab 3: Combat & Controls Upgrade (L-Hold Arte Set B + FoF Skills) */
        int ready = game_ram_ready();
        uint16_t max_uses = ready ? char_max_arte_uses(s_cbt_char) : 0u;
        int fof_ok = char_fof_unlocked(s_cbt_char);

        static const char *slot_lbl[4] = {
            "Set B  [L + O]", "Set B  [L + Up+O]",
            "Set B  [L + Dn+O]", "Set B  [L + L/R+O]"
        };

        float y = 66.0f;
        for (int r = 0; r < 9; r++) {
            int sel = (r == s_cbt_cur);
            if (sel) draw_rect(44, y - 3, 552, 22, C_SEL_BG);
            if (r == 0) {
                draw_text_fit(52, y, 1.18f, 496.0f, sel ? C_GOLD : C_WHITE, tr->cbt_setb);
                draw_text(512, y, 1.18f, s_combat.set_b_en ? C_GREEN : C_MUTED, s_combat.set_b_en ? "[ON ]" : "[OFF]");
            } else if (r == 1) {
                draw_text_fit(52, y, 1.18f, 496.0f, sel ? C_GOLD : C_WHITE, tr->cbt_fof);
                draw_text(504, y, 1.18f, s_combat.fof_free ? C_GOLD : C_TEAL, s_combat.fof_free ? "[FREE]" : "[50+ ]");
            } else if (r == 2) {
                draw_text_fit(52, y, 1.18f, 496.0f, sel ? C_GOLD : C_WHITE, tr->cbt_ai);
                const char *mlbl = (s_combat.ai_mode == 0) ? "[OFF ]" :
                                   (s_combat.ai_mode == 1) ? "[ACTV]" : "[AGGR]";
                uint32_t mcol = (s_combat.ai_mode == 0) ? C_MUTED :
                                (s_combat.ai_mode == 1) ? C_GREEN : C_GOLD;
                draw_text(504, y, 1.18f, mcol, mlbl);
            } else if (r == 3) {
                char ch_row[64], st_row[40];
                snprintf(ch_row, sizeof(ch_row), "%s:   < %s >", tr->cbt_char_lbl, s_char_names[s_cbt_char]);
                draw_text_fit(52, y, 1.18f, 348.0f, sel ? C_GOLD : C_TEAL, ch_row);
                if (ready) {
                    snprintf(st_row, sizeof(st_row), "%s:%u %s", tr->cbt_uses_lbl, max_uses, fof_ok ? "[ALT OK]" : "[50+]");
                    draw_text_fit(356, y + 1, 1.08f, 590.0f, fof_ok ? C_GREEN : C_RED, st_row);
                } else {
                    draw_text_fit(412, y + 1, 1.08f, 590.0f, C_MUTED, tr->cbt_load_save);
                }
            } else if (r >= 4 && r <= 7) {
                int slot = r - 4;
                uint16_t id = s_combat.set_b[s_cbt_char][slot];
                const ArteDef *ad = find_arte_def(s_cbt_char, id);
                const char *aname = ad ? ad->name : "Custom Arte";
                draw_text(52, y, 1.15f, sel ? C_GOLD : C_WHITE, slot_lbl[slot]);
                char val[48];
                snprintf(val, sizeof(val), "< %s >", aname);
                draw_text_fit(244, y, 1.15f, 524.0f, id == 0 ? C_MUTED : (ad && ad->is_fof ? C_GOLD : C_TEAL), val);
                if (ad && ad->is_fof) draw_text(530, y + 1, 1.08f, C_GOLD, "[ALT]");
            } else {
                draw_text_fit(52, y, 1.18f, 496.0f, sel ? C_GOLD : C_GREEN, tr->cbt_autofill);
                draw_text(512, y, 1.18f, C_TEAL, "[RUN]");
            }
            y += 26.0f;
        }

        /* Bottom Detail Box */
        draw_rect(44, 308, 552, 80, C_HDR);
        draw_border(44, 308, 552, 80, 1.0f, C_TEAL);
        draw_text_fit(52, 316, 1.08f, 590.0f, C_GOLD, tr->cbt_tip1);
        draw_text_fit(52, 336, 1.08f, 590.0f, C_WHITE, tr->cbt_tip2);
        if (s_toast_ttl > 0 && s_toast[0]) {
            draw_text_fit(52, 358, 1.15f, 590.0f, C_GREEN, s_toast);
        } else {
            draw_text_fit(52, 358, 1.08f, 590.0f, C_TEAL, tr->cbt_tip3);
        }
    }

    /* Footer controls */
    draw_text_fit(46, 400, 1.1f, 596.0f, C_MUTED,
        s_tab == 0 ? tr->ftr_t0
        : s_tab == 1 ? tr->ftr_t1
        : s_tab == 2 ? tr->ftr_t2
        : tr->ftr_t3);
}

/* --------------------------------------------------------------------------
 * Party AI Enhancement Hooks (ov1_fn_00663030 & ov1_fn_00662f60)
 *   - Only runs on AI-controlled (AUTO) party members; zero effect on player/enemies.
 *   - Mode 1 (ACTIVE): caps idle wait (+110) <= 10f, reaction cd (+11359) <= 4f,
 *     clears random idle-skip flag (+11358), and guarantees Aerial/Ground Tech.
 *   - Mode 2 (AGGRESSIVE): zero idle wait (+110 -> 0), reaction cd <= 1f,
 *     clears idle-skip flag, and guarantees Aerial/Ground Tech.
 * -------------------------------------------------------------------------- */
#ifdef TOA_TRACKERS_ONLY
extern void __real_ov1_fn_00662f60(R5900Ctx *c);
extern void __real_ov1_fn_00663030(R5900Ctx *c);
extern void __real_ov1_fn_0069b310(R5900Ctx *c);
extern void __real_fn_0028cd20(R5900Ctx *c);
extern void __real_fn_002e4c90(R5900Ctx *c);
extern void __real_ov1_fn_0067e650(R5900Ctx *c);
extern void __real_ov1_fn_0064f3c0(R5900Ctx *c);
extern void __real_ov1_fn_0064cbf0(R5900Ctx *c);
extern void __real_ov1_fn_0067bc70(R5900Ctx *c);
extern void __real_fn_00371100(R5900Ctx *c);
void __wrap_ov1_fn_00662f60(R5900Ctx *c) { __real_ov1_fn_00662f60(c); }
void __wrap_ov1_fn_00663030(R5900Ctx *c) { __real_ov1_fn_00663030(c); }
void __wrap_ov1_fn_0069b310(R5900Ctx *c) { __real_ov1_fn_0069b310(c); }
void __wrap_fn_0028cd20(R5900Ctx *c)     { __real_fn_0028cd20(c); }
void __wrap_fn_002e4c90(R5900Ctx *c)     { __real_fn_002e4c90(c); }
void __wrap_ov1_fn_0067e650(R5900Ctx *c) { __real_ov1_fn_0067e650(c); }
void __wrap_ov1_fn_0064f3c0(R5900Ctx *c) { __real_ov1_fn_0064f3c0(c); }
void __wrap_ov1_fn_0064cbf0(R5900Ctx *c) { __real_ov1_fn_0064cbf0(c); }
void __wrap_ov1_fn_0067bc70(R5900Ctx *c) { __real_ov1_fn_0067bc70(c); }
void __wrap_fn_00371100(R5900Ctx *c)     { __real_fn_00371100(c); }
#else
extern void __real_ov1_fn_00662f60(R5900Ctx *c);
extern void __real_ov1_fn_00663030(R5900Ctx *c);

void __wrap_ov1_fn_00662f60(R5900Ctx *c)
{
    uint32_t actor = (uint32_t)c->r[4].d[0];
    __real_ov1_fn_00662f60(c);
    if (!s_loaded) load_state();
    if (s_combat.ai_mode == 0u || !hle_ram) return;
    if (actor < 0x00100000u || actor >= HLE_RAM_SIZE - 11536u) return;

    int16_t max_wait = (s_combat.ai_mode >= 2u) ? 0 : 10;
    int16_t cur_wait = (int16_t)gh(actor + 110u);
    if (cur_wait > max_wait) sh_(actor + 110u, (uint16_t)max_wait);
    sb_(actor + 11358u, 0u);
}

void __wrap_ov1_fn_00663030(R5900Ctx *c)
{
    if (!s_loaded) load_state();
    if (s_combat.ai_mode == 0u || !hle_ram) {
        __real_ov1_fn_00663030(c);
        return;
    }
    uint32_t actor = (uint32_t)c->r[4].d[0];
    if (actor < 0x00100000u || actor >= HLE_RAM_SIZE - 11536u) {
        __real_ov1_fn_00663030(c);
        return;
    }

    int8_t  st     = (int8_t)gb(actor + 104u);
    uint8_t pre581 = gb(actor + 581u);

    if (st == 0) {
        int16_t max_wait = (s_combat.ai_mode >= 2u) ? 0 : 10;
        int16_t cur_wait = (int16_t)gh(actor + 110u);
        if (cur_wait > max_wait) sh_(actor + 110u, (uint16_t)max_wait);
        sb_(actor + 11358u, 0u);
    }
    uint8_t max_cd = (s_combat.ai_mode >= 2u) ? 1u : 4u;
    uint8_t cur_cd = gb(actor + 11359u);
    if (cur_cd > max_cd) sb_(actor + 11359u, max_cd);

    __real_ov1_fn_00663030(c);

    /* Override vanilla 50/50 Aerial Recovery / Ground Tech coin flip */
    if ((st == 13 || st == 14) && !(pre581 & 2u) && (gb(actor + 581u) & 2u) && gb(actor + 106u) == 0u) {
        sb_(actor + 106u, 1u);
    }
}

/* --------------------------------------------------------------------------
 * Altered Artes Upgrade (Strictly Additive Battle Combo-Cancel + Label Patch)
 *   1. ov1_fn_0069b310(actor, cur_arte, next_arte):
 *      Calls __real_ov1_fn_0069b310 first so ALL vanilla rules and AD Skills
 *      (Combo Plus, Ability Plus, Super Chain, Special, etc.) stay 100% intact.
 *      Only when stock returns 0, guarantees Base (0x04) / Arcane (0x10) ->
 *      Altered Arte (0x02000000) is allowed once per combo (used & 0xC0 == 0),
 *      enabling Normal -> Base -> Arcane -> Altered -> Mystic cleanly even
 *      when standing in an unrelated/busy FoF circle.
 *   2. fn_0028cd20(_sp_.dat loader):
 *      Replaces the 6-byte "Arte: " description prefix on Altered Artes
 *      (flags & 0x02000000) in-place with "Alt.: " (same 6-byte length).
 * -------------------------------------------------------------------------- */
extern void __real_ov1_fn_0069b310(R5900Ctx *c);
extern void __real_fn_0028cd20(R5900Ctx *c);

void __wrap_ov1_fn_0069b310(R5900Ctx *c)
{
    uint32_t actor     = (uint32_t)c->r[4].d[0];
    uint32_t cur_arte  = (uint32_t)c->r[5].d[0];
    uint32_t next_arte = (uint32_t)c->r[6].d[0];

    __real_ov1_fn_0069b310(c);
    if ((uint32_t)c->r[2].d[0] != 0u || !hle_ram) return;

    if (actor < 0x00100000u || actor >= HLE_RAM_SIZE - 0x2D00u) return;
    if (cur_arte < 0x00100000u || cur_arte >= HLE_RAM_SIZE - 0x40u) return;
    if (next_arte < 0x00100000u || next_arte >= HLE_RAM_SIZE - 0x40u) return;

    uint32_t cur_flags  = gw(cur_arte  + 0x1Cu);
    uint32_t next_flags = gw(next_arte + 0x1Cu);
    uint16_t used       = gh(actor     + 0x2B3Cu);

    /* Strictly additive: allow Base (0x04) or Arcane (0x10) -> Altered (0x02000000)
     * if neither Altered (0x40) nor Mystic (0x80) has been used in this combo. */
    if ((next_flags & 0x02000000u) != 0u &&
        (cur_flags & 0x02000020u) == 0u &&
        (cur_flags & 0x00000014u) != 0u &&
        (used & 0x00C0u) == 0u) {
        c->r[2].d[0] = 1;
    }
}

void __wrap_fn_0028cd20(R5900Ctx *c)
{
    uint32_t mgr = (uint32_t)c->r[4].d[0];
    __real_fn_0028cd20(c);
    if (!hle_ram || mgr < 0x00100000u || mgr >= HLE_RAM_SIZE - 0x10u) return;

    uint32_t base = gw(mgr + 0u);
    uint32_t recs = gw(mgr + 4u);
    if (base < 0x00100000u || base >= HLE_RAM_SIZE - 0x100u) return;
    if (recs < 0x00100000u || recs >= HLE_RAM_SIZE - 0x100u) return;

    uint32_t cnt = gw(base + 8u);
    if (cnt > 512u) cnt = 512u;
    for (uint32_t i = 0; i < cnt; i++) {
        uint32_t rec = recs + i * 0x3Cu;
        if (rec + 0x3Cu > HLE_RAM_SIZE) break;
        uint32_t flags = gw(rec + 0x1Cu);
        if ((flags & 0x02000000u) == 0u) continue;
        uint32_t dptr = gw(rec + 0x38u);
        if (dptr > 0u && dptr < 0x00100000u) dptr += base;
        if (dptr < 0x00100000u || dptr + 6u > HLE_RAM_SIZE) continue;
        char *s = (char *)(hle_ram + dptr);
        if (s[0] == 'A' && s[1] == 'r' && s[2] == 't' && s[3] == 'e' && s[4] == ':' && s[5] == ' ') {
            s[0] = 'A'; s[1] = 'l'; s[2] = 't'; s[3] = '.'; s[4] = ':'; s[5] = ' ';
        }
    }
}

/* --------------------------------------------------------------------------
 * Open All Chests in Area (SELECT + D-Pad Right)
 *   Wraps CTreasureBox::Update fn_002e4c90 (called via vtable/main_tab.o;
 *   inner fn_002e4b80 is a same-TU call inside main_045.c so ld --wrap
 *   cannot intercept it directly).
 *   When state (*(box+1644)) == 2048 (closed): grants real items/Gald,
 *   sets the real save-data chest flag (fn_00231b20), plays chime once,
 *   and lets __real_fn_002e4c90 pop all 3D chest lids open in the room.
 * -------------------------------------------------------------------------- */
extern void __real_fn_002e4c90(R5900Ctx *c);
extern void fn_00231ae0(R5900Ctx *c);
extern void fn_00231b20(R5900Ctx *c);
extern void fn_0022f1d0(R5900Ctx *c);
extern void fn_002307b0(R5900Ctx *c);
extern void fn_0027e450(R5900Ctx *c);
extern void fn_00230980(R5900Ctx *c);
extern void fn_00337fa0(R5900Ctx *c);

void __wrap_fn_002e4c90(R5900Ctx *c)
{
    if (s_open_chests_frames > 0 && hle_ram) {
        uint32_t box_va = (uint32_t)c->r[4].d[0];
        uint32_t gp     = (uint32_t)c->r[28].d[0];
        if (box_va >= 0x00100000u && box_va < HLE_RAM_SIZE - 2104u &&
            gp >= 0x00100000u && gp < HLE_RAM_SIZE &&
            gw(box_va + 1644u) == 2048u) {
            int32_t chest_id = (int32_t)gw(box_va + 2084u);
            uint32_t save_va = gw(gp - 23784u);
            if (chest_id >= 0 && save_va >= 0x00100000u && save_va < HLE_RAM_SIZE - 4096u) {
                uint64_t saved_ra = c->r[31].d[0];
                uint64_t saved_r4 = c->r[4].d[0];
                uint64_t saved_r5 = c->r[5].d[0];
                uint64_t saved_r6 = c->r[6].d[0];

                c->r[4].d[0] = (uint64_t)(int64_t)(int32_t)(save_va + 88u);
                c->r[5].d[0] = (uint64_t)(int64_t)chest_id;
                fn_00231ae0(c);
                if ((uint32_t)c->r[2].d[0] == 0u) {
                    int32_t reward = (int32_t)gw(box_va + 2088u);
                    int granted = 0;
                    if (reward >= 0) {
                        int8_t cur_cnt = (int8_t)gb(save_va + 991u + (uint32_t)reward);
                        c->r[4].d[0] = (uint64_t)(int64_t)(int32_t)(gp - 22912u);
                        fn_0022f1d0(c);
                        int16_t max_stk = (int16_t)c->r[2].d[0];
                        if (cur_cnt < max_stk) {
                            c->r[4].d[0] = (uint64_t)(int64_t)(int32_t)save_va;
                            c->r[5].d[0] = (uint64_t)(int64_t)reward;
                            c->r[6].d[0] = 1ull;
                            fn_002307b0(c);
                            s_open_chests_items++;
                            granted = 1;
                        }
                    } else {
                        uint32_t cur_gald = gw(save_va + 944u);
                        if (cur_gald < 0x05F5E100u) {
                            c->r[4].d[0] = (uint64_t)(int64_t)reward;
                            fn_0027e450(c);
                            uint32_t amt = (uint32_t)c->r[2].d[0];
                            c->r[4].d[0] = (uint64_t)(int64_t)(int32_t)save_va;
                            c->r[5].d[0] = (uint64_t)(int64_t)(int32_t)amt;
                            fn_00230980(c);
                            s_open_chests_gald += (int)amt;
                            granted = 1;
                        }
                    }
                    if (granted) {
                        c->r[4].d[0] = (uint64_t)(int64_t)(int32_t)(save_va + 88u);
                        c->r[5].d[0] = (uint64_t)(int64_t)chest_id;
                        fn_00231b20(c);
                        s_open_chests_count++;
                        if (!s_open_chests_chime) {
                            c->r[4].d[0] = 1ull;
                            fn_00337fa0(c);
                            s_open_chests_chime = 1;
                        }
                    }
                }
                c->r[4].d[0]  = saved_r4;
                c->r[5].d[0]  = saved_r5;
                c->r[6].d[0]  = saved_r6;
                c->r[31].d[0] = saved_ra;
            }
        }
    }
    __real_fn_002e4c90(c);
}

/* --------------------------------------------------------------------------
 * 100% Drop & Steal Rate (ov1_fn_0067e650 battle RNG)
 *   Only intercepts the exact enemy drop roll (ra=0x00694aa8) and steal roll
 *   (ra=0x006997cc); all other battle RNG stays 100% untouched.
 * -------------------------------------------------------------------------- */
extern void __real_ov1_fn_0067e650(R5900Ctx *c);

void __wrap_ov1_fn_0067e650(R5900Ctx *c)
{
    if (!s_loaded) load_state();
    if (s_cheats.flags & CHEAT_DROP_STEAL) {
        uint32_t ra = (uint32_t)c->r[31].d[0];
        if (ra == 0x00694aa8u || ra == 0x006997ccu) {
            c->r[2].d[0] = 0ull;
            return;
        }
    }
    __real_ov1_fn_0067e650(c);
}

/* --------------------------------------------------------------------------
 * Solo Battle Mode (ov1_fn_0064f3c0 battle init & ov1_fn_0064cbf0 battle exit)
 *   Temporarily clears active battle slots 2..4 on battle init so only Slot 1
 *   (the leader) fights, then restores slots 2..4 cleanly when battle ends.
 * -------------------------------------------------------------------------- */
extern void __real_ov1_fn_0064f3c0(R5900Ctx *c);
extern void __real_ov1_fn_0064cbf0(R5900Ctx *c);

void __wrap_ov1_fn_0064f3c0(R5900Ctx *c)
{
    if (!s_loaded) load_state();
    if ((s_cheats.flags & CHEAT_SOLO_MODE) && hle_ram && gb(ADDR_PARTY_SLOTS) != 0u) {
        if (!s_solo_saved) {
            for (int i = 0; i < 4; i++)
                s_solo_backup[i] = gb(ADDR_PARTY_SLOTS + (uint32_t)i);
            s_solo_saved = 1;
        }
        sb_(ADDR_PARTY_SLOTS + 1u, 0u);
        sb_(ADDR_PARTY_SLOTS + 2u, 0u);
        sb_(ADDR_PARTY_SLOTS + 3u, 0u);
    }
    __real_ov1_fn_0064f3c0(c);
}

void __wrap_ov1_fn_0064cbf0(R5900Ctx *c)
{
    __real_ov1_fn_0064cbf0(c);
    restore_solo_party();
}

#ifndef TOA_SMART_ITEMS_HOOK
#define TOA_SMART_ITEMS_HOOK 1
#endif

extern void __real_ov1_fn_0067bc70(R5900Ctx *c);

#if TOA_EXPANDED_AI_ITEMS_HOOK
static int ai_has_item(uint32_t id)
{
    return (id >= 1u && id <= 42u && gb(0x006D2C3Fu + id) > 0u);
}

static void ai_exec_item(uint32_t s4, uint32_t user, uint32_t target, uint32_t item_id)
{
    /* Exact body of ov1_fn_0065ed00(user, target, item_id) */
    sw_(user + 0x22Cu, target);
    sh_(user + 0x226u, (uint16_t)item_id);
    sb_(user + 0x224u, 1u);
    sb_(user + 0x225u, 0u);
    sw_(user + 0x228u, 0u);
    sw_(s4 + 12u, (s_cheats.flags & CHEAT_SMART_ITEMS) ? 30u : 180u);
}

/* Expanded AI Items: allows AI teammates (respecting Strategy -> Items) to use
 * Life Bottles on KO'd allies, Specific/Treat on party-wide low HP, Lemon/Melange/
 * Miracle/Pineapple Gels, Stone Bottles, and Panacea Bottles as status fallback. */
static int try_expanded_ai_item(uint32_t s4, uint32_t gp)
{
    if (gp < 0x00100000u || gp >= HLE_RAM_SIZE) return 0;
    if (s4 < 0x00100000u || s4 >= HLE_RAM_SIZE - 24u) return 0;
    if (gw(s4 + 8u) != 0u || gw(s4 + 12u) != 0u) return 0;
    uint32_t bmgr = gw(gp - 19984u);
    if (bmgr < 0x00100000u || bmgr >= HLE_RAM_SIZE - 0x000B0000u) return 0;
    if (gw(bmgr + 0x233Cu) != 0u) return 0;
    if (gw(bmgr + 0x2280u) & ((1u << 14) | (1u << 3))) return 0;
    if (gw(bmgr + 0x224Cu) < 120u) return 0;
    if (gw(bmgr + 0x2258u) != 0u) return 0;

    uint32_t n = gb(bmgr + 0x2290u);
    if (n == 0u) return 0;
    if (n > 4u) n = 4u;

    uint32_t act[4], hp[4], mhp[4], tp[4], mtp[4], st[4];
    uint8_t  strat[4], ai_ok[4];
    for (uint32_t i = 0; i < n; i++) {
        act[i] = 0u; hp[i] = 0u; mhp[i] = 0u; tp[i] = 0u; mtp[i] = 0u; st[i] = 0u;
        strat[i] = 0u; ai_ok[i] = 0u;
        uint32_t slot = gb(bmgr + 0x2292u + i);
        uint32_t a = bmgr + 0x99070u + slot * 0x2D10u;
        if (a < 0x00100000u || a >= HLE_RAM_SIZE - 0x300u) continue;
        uint32_t stats = gw(a + 0x2Cu);
        if (stats < 0x00100000u || stats >= HLE_RAM_SIZE - 0x20u) continue;
        act[i]   = a;
        hp[i]    = gw(stats + 4u);
        tp[i]    = gw(stats + 8u);
        mhp[i]   = gw(stats + 12u);
        mtp[i]   = gw(stats + 16u);
        strat[i] = gb(a + 0x37u); /* 0=No, 1=HP, 2=TP, 3=Status, 4=All */
        uint32_t so = gw(a + 0x30u);
        if (so >= 0x00100000u && so < HLE_RAM_SIZE - 0x80u)
            st[i] = gw(so + 0x58u) | gw(so + 0x60u);
        if (gb(a + 0x224u) != 0u) return 0; /* wait if an ally is already mid-item animation */
        ai_ok[i] = ((gb(a + 0x249u) & 7u) == 2u &&
                    gb(a + 0x24Bu) >= 3u &&
                    hp[i] > 0u) ? 1u : 0u;
    }

    /* Helper lambda-style lookup for an eligible AI user */
    uint32_t user = 0u;
    /* 1. Revive KO'd ally with Life Bottle (ID 17) */
    if (ai_has_item(17u)) {
        for (uint32_t t = 0; t < n; t++) {
            if (act[t] && mhp[t] > 0u && hp[t] == 0u) {
                for (uint32_t u = 0; u < n; u++) {
                    if (ai_ok[u] && (strat[u] == 1u || strat[u] == 4u)) {
                        ai_exec_item(s4, act[u], act[t], 17u);
                        return 1;
                    }
                }
            }
        }
    }

    /* 2. Party-wide low HP: Treat (ID 8, 60%) or Specific (ID 7, 30%) */
    if (ai_has_item(8u) || ai_has_item(7u)) {
        uint32_t low45 = 0u, low35 = 0u;
        for (uint32_t t = 0; t < n; t++) {
            if (act[t] && mhp[t] > 0u && hp[t] > 0u) {
                uint32_t pct = (hp[t] * 100u) / mhp[t];
                if (pct < 45u) low45++;
                if (pct < 35u) low35++;
            }
        }
        if (low45 >= 2u) {
            uint32_t id = (low35 >= 2u && ai_has_item(8u)) ? 8u :
                          (ai_has_item(7u) ? 7u : (ai_has_item(8u) ? 8u : 0u));
            if (id) {
                for (uint32_t u = 0; u < n; u++) {
                    if (ai_ok[u] && (strat[u] == 1u || strat[u] == 4u)) {
                        ai_exec_item(s4, act[u], act[u], id);
                        return 1;
                    }
                }
            }
        }
    }

    /* 3. Single-target critical/low HP (Lemon/Apple/Melange/Miracle Gel) */
    {   int best_t = -1; uint32_t best_pct = 35u;
        for (uint32_t t = 0; t < n; t++) {
            if (act[t] && mhp[t] > 0u && hp[t] > 0u) {
                uint32_t pct = (hp[t] * 100u) / mhp[t];
                if (pct < best_pct) { best_pct = pct; best_t = (int)t; }
            }
        }
        if (best_t >= 0) {
            uint32_t tp_pct = (mtp[best_t] > 0u) ? ((tp[best_t] * 100u) / mtp[best_t]) : 100u;
            uint32_t id = 0u;
            if (best_pct < 25u && tp_pct < 25u) {
                if (ai_has_item(6u)) id = 6u;
                else if (ai_has_item(5u)) id = 5u;
            }
            if (!id && best_pct < 30u) {
                if (ai_has_item(2u)) id = 2u;
                else if (ai_has_item(1u)) id = 1u;
                else if (ai_has_item(5u)) id = 5u;
                else if (ai_has_item(6u)) id = 6u;
            }
            if (!id) {
                if (ai_has_item(1u)) id = 1u;
                else if (ai_has_item(2u)) id = 2u;
            }
            if (id) {
                user = (ai_ok[best_t] && (strat[best_t] == 1u || strat[best_t] == 4u)) ? act[best_t] : 0u;
                if (!user) {
                    for (uint32_t u = 0; u < n; u++)
                        if (ai_ok[u] && (strat[u] == 1u || strat[u] == 4u)) { user = act[u]; break; }
                }
                if (user) { ai_exec_item(s4, user, act[best_t], id); return 1; }
            }
        }
    }

    /* 4. Status ailment cure (specific bottle or Panacea Bottle ID 20 fallback) */
    for (uint32_t t = 0; t < n; t++) {
        if (act[t] && hp[t] > 0u && (st[t] & 0x7Eu)) {
            uint32_t id = 0u;
            if ((st[t] & 0x08u) && ai_has_item(13u)) id = 13u; /* Stone */
            else if ((st[t] & 0x04u) && ai_has_item(12u)) id = 12u; /* Paralysis */
            else if ((st[t] & 0x40u) && ai_has_item(16u)) id = 16u; /* Virus */
            else if ((st[t] & 0x10u) && ai_has_item(14u)) id = 14u; /* Seal */
            else if ((st[t] & 0x20u) && ai_has_item(15u)) id = 15u; /* Weak */
            else if ((st[t] & 0x02u) && ai_has_item(11u)) id = 11u; /* Poison */
            if (!id && ai_has_item(20u)) id = 20u; /* Panacea Bottle */
            if (id) {
                user = (ai_ok[t] && (strat[t] == 3u || strat[t] == 4u)) ? act[t] : 0u;
                if (!user) {
                    for (uint32_t u = 0; u < n; u++)
                        if (ai_ok[u] && (strat[u] == 3u || strat[u] == 4u)) { user = act[u]; break; }
                }
                if (user) { ai_exec_item(s4, user, act[t], id); return 1; }
            }
        }
    }

    /* 5. Single-target low TP (Pineapple/Orange/Melange/Miracle Gel) */
    {   int best_t = -1; uint32_t best_pct = 20u;
        for (uint32_t t = 0; t < n; t++) {
            if (act[t] && hp[t] > 0u && mtp[t] > 0u) {
                uint32_t pct = (tp[t] * 100u) / mtp[t];
                if (pct < best_pct) { best_pct = pct; best_t = (int)t; }
            }
        }
        if (best_t >= 0) {
            uint32_t id = 0u;
            if (best_pct < 15u) {
                if (ai_has_item(4u)) id = 4u;
                else if (ai_has_item(3u)) id = 3u;
                else if (ai_has_item(5u)) id = 5u;
                else if (ai_has_item(6u)) id = 6u;
            } else {
                if (ai_has_item(3u)) id = 3u;
                else if (ai_has_item(4u)) id = 4u;
            }
            if (id) {
                user = (ai_ok[best_t] && (strat[best_t] == 2u || strat[best_t] == 4u)) ? act[best_t] : 0u;
                if (!user) {
                    for (uint32_t u = 0; u < n; u++)
                        if (ai_ok[u] && (strat[u] == 2u || strat[u] == 4u)) { user = act[u]; break; }
                }
                if (user) { ai_exec_item(s4, user, act[best_t], id); return 1; }
            }
        }
    }
    return 0;
}
#endif

/* Smart AI Items (No Delay) + Expanded AI Items (Life/Gels) */
void __wrap_ov1_fn_0067bc70(R5900Ctx *c)
{
    if (!s_loaded) load_state();
    uint32_t s4 = (uint32_t)c->r[4].d[0];
    uint32_t gp = (uint32_t)c->r[28].d[0];
#if TOA_SMART_ITEMS_HOOK
    if ((s_cheats.flags & CHEAT_SMART_ITEMS) && hle_ram) {
        if (gp >= 0x00100000u && gp < HLE_RAM_SIZE) {
            uint32_t bmgr = gw(gp - 19984u);
            if (bmgr >= 0x00100000u && bmgr < HLE_RAM_SIZE - 8796u) {
                if (gw(bmgr + 8792u) != 0u) sw_(bmgr + 8792u, 0u);
            }
        }
        if (s4 >= 0x00100000u && s4 < HLE_RAM_SIZE - 24u) {
            if (gw(s4 + 8u) > 1u) sw_(s4 + 8u, 1u);
            if (gw(s4 + 12u) > 15u) sw_(s4 + 12u, 15u);
        }
    }
#endif
#if TOA_EXPANDED_AI_ITEMS_HOOK
    if ((s_cheats.flags & CHEAT_EXPANDED_AI_ITEMS) && hle_ram) {
        if (try_expanded_ai_item(s4, gp)) {
            c->r[2].d[0] = 1ull;
            return;
        }
    }
#endif
    __real_ov1_fn_0067bc70(c);
#if TOA_SMART_ITEMS_HOOK
    if ((s_cheats.flags & CHEAT_SMART_ITEMS) && hle_ram) {
        if (s4 >= 0x00100000u && s4 < HLE_RAM_SIZE - 24u) {
            if (gw(s4 + 8u) > 1u) sw_(s4 + 8u, 1u);
            if (gw(s4 + 12u) > 15u) sw_(s4 + 12u, 15u);
        }
    }
#endif
}

#ifndef TOA_MULTI_TUTTI_HOOK
#define TOA_MULTI_TUTTI_HOOK 1
#endif

extern void __real_fn_00371100(R5900Ctx *c);

/* Everyone Can Equip Tutti: fn_00371100 checks if another party member already
 * has the selected C.Core equipped (returns 1 to block). When enabled and the
 * selected core is Tutti (ID 121 / 0x79), return 0 so anyone can equip it. */
void __wrap_fn_00371100(R5900Ctx *c)
{
#if TOA_MULTI_TUTTI_HOOK
    if (!s_loaded) load_state();
    if ((s_cheats.flags & CHEAT_MULTI_TUTTI) && hle_ram) {
        uint32_t a0 = (uint32_t)c->r[4].d[0];
        uint32_t a1 = (uint32_t)c->r[5].d[0];
        if (a0 >= 0x00100000u && a0 < HLE_RAM_SIZE - 0x200u) {
            uint32_t idx = gw(a0 + 168u) + a1;
            if (idx < 64u && gw(a0 + (idx << 2) + 180u) == TUTTI_CORE_ID) {
                c->r[2].d[0] = 0;
                return;
            }
        }
    }
#endif
    __real_fn_00371100(c);
}
#endif /* TOA_TRACKERS_ONLY */
#endif /* TOA_NO_OVERLAY */
