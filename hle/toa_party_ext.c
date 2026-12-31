/* toa_party_ext.c — True Standalone Party Members Expansion (SLUS-21386, PS2RC-Vita)
 *
 * Milestone 2: Core 10-character data & record foundation via -Wl,--wrap= linker hooks:
 *   - Expands _GRUP_.DAT (base stats/growth) live in EE RAM from 7 -> 10 entries
 *     (ID 8 = Sync, ID 9 = Legretta, ID 10 = Nebilim) with zero ISO/CVM patching.
 *   - Relocates the 7-entry Arte list table (0x00538EF0) -> 10-entry table at 0x003F1800.
 *   - Initializes Record 8 (gs + 0x1DC0) with full 0x350-byte party-member structure
 *     (AD Skills, FS Chambers, Capacity Core, Equipment, Titles, Artes, Level/EXP).
 */
#ifdef TOA_PARTY_EXT_ENABLED
#include <stdio.h>
#include <string.h>
#include "hle.h"
#include "r5900_rt.h"
#include "toa_party_ext.h"

#define ORIG_ARTE_TABLE_VA  0x00538EF0u
#define ARTE_ENTRY_SIZE     0x84u  /* 1 count word + 32 Arte ID words */
#define GRUP_ENTRY_SIZE     0x54u  /* 84 bytes per character in _GRUP_.DAT */
#define CHAR_REC_STRIDE     0x350u /* 848 bytes per character record */
#define GS_CHAR_REC_OFF     0x690u /* 1680 bytes from gs to Luke (ID 1) */
#define REC_OFF_ID          18u    /* uint8_t 1-based character ID */
#define REC_OFF_ARTE_PTR    168u   /* 0xA8: pointer to Arte list entry */
#define REC_OFF_STATS_PTR   796u   /* 0x31C: pointer to _GRUP_.DAT entry */

#define NPC_MGR_OBJ_VA      0x005E5400u /* Archive/model manager object used by fn_002161c0 & ov1_fn_0069d9e0 */

extern void __real_fn_00231a30(R5900Ctx *c);
extern void __real_fn_0028c660(R5900Ctx *c);
extern void __real_fn_0028c6b0(R5900Ctx *c);
extern void __real_fn_00231520(R5900Ctx *c);
extern void __real_fn_002161c0(R5900Ctx *c);
extern void __real_ov1_fn_0069d9e0(R5900Ctx *c);
extern void __real_ov1_fn_0068b330(R5900Ctx *c);
extern void __real_ov1_fn_0068b670(R5900Ctx *c);
extern void __real_ov1_fn_00667db0(R5900Ctx *c);
extern void __real_fn_0028a0d0(R5900Ctx *c);
extern void __real_fn_0028a150(R5900Ctx *c);
extern void __real_fn_00185440(R5900Ctx *c);
extern void __real_fn_00185250(R5900Ctx *c);
extern void __real_fn_001857c0(R5900Ctx *c);
extern void __real_fn_00186698(R5900Ctx *c);
extern void fn_00294f30(R5900Ctx *c);
extern void fn_00293630(R5900Ctx *c);

static int      s_ext_ready = 0;
static uint32_t s_last_gs   = 0u;
static uint32_t s_ext_model_handle[3][2] = {{0}}; /* [0=Sync,1=Legretta,2=Nebilim][0=base,1=Hod] */
static int      s_ext_costume_idx[3]     = {0, 0, 0};
static int      s_loading_real_char_id   = 0;
static int      s_override_rec_char_id   = 0;

static const char *const s_ext_npc_paths[3][2] = {
    { "npc/boc040.npc", "npc/boc041.npc" }, /* Sync: Masked / Hod Unmasked */
    { "npc/boc020.npc", "npc/boc021.npc" }, /* Legretta: Regular / Hod Final */
    { "npc/neb00.npc",  NULL             }, /* Nebilim: Base model */
};

static int ext_archetype_id(int id_1based)
{
    if (id_1based == EXT_CHAR_SYNC)     return 5; /* Guy */
    if (id_1based == EXT_CHAR_LEGRETTA) return 2; /* Tear */
    return 3;                                     /* Jade (Nebilim) */
}

int      toa_party_ext_ready(void)   { return s_ext_ready; }
uint32_t toa_party_ext_gs_addr(void) { return s_last_gs; }
uint32_t toa_party_ext_rec_va(int id_1based) {
    if (id_1based < 8 || id_1based > EXT_NUM_CHARS) return 0u;
    return EXT_CHAR_REC_VA + (uint32_t)(id_1based - 8) * CHAR_REC_STRIDE;
}
uint32_t toa_party_ext_model_handle(int id_1based) {
    if (id_1based < 8 || id_1based > EXT_NUM_CHARS) return 0u;
    int idx = id_1based - 8;
    int cidx = s_ext_costume_idx[idx] ? 1 : 0;
    uint32_t h = s_ext_model_handle[idx][cidx];
    return h ? h : s_ext_model_handle[idx][0];
}

/* Curated verified SLUS-21386 Arte IDs for Sync (ID 8), Legretta (ID 9), Nebilim (ID 10) */
static const uint32_t s_sync_artes[] = {
    136, /* Demon Fang */
    138, /* Crescent Strike */
    140, /* Tiger Blade */
    148, /* Tempest */
    146, /* Beast */
    137, /* Infernal Torrent */
    141, /* Dragon Tempest */
    88,  /* Thunder Blade */
    84,  /* Splash */
    216, /* Akashic Torment */
};

static const uint32_t s_legretta_artes[] = {
    48,  /* Nightmare */
    56,  /* Eclair de Larmes */
    58,  /* Holy Lance */
    50,  /* Healing Circle */
    60,  /* First Aid */
    88,  /* Thunder Blade */
    57,  /* Flamme Rouge */
    59,  /* Cluster Raid */
    37,  /* Frozen Hammer */
    209, /* Prism Ballet */
};

static const uint32_t s_nebilim_artes[] = {
    90,  /* Explosion */
    86,  /* Icicle Rain */
    89,  /* Divine Saber */
    84,  /* Splash */
    88,  /* Thunder Blade */
    199, /* Time Stop */
    229, /* Big Bang */
    254, /* Indignation */
    230, /* Fragmented End */
    231, /* Nebilim Mystic Arte */
};

static void write_arte_entry(int id_1based, const uint32_t *ids, int count)
{
    uint32_t dst = EXT_ARTE_TABLE_VA + (uint32_t)(id_1based - 1) * ARTE_ENTRY_SIZE;
    memset(hle_ram + (dst & (HLE_RAM_SIZE - 1)), 0, ARTE_ENTRY_SIZE);
    if (count > 32) count = 32;
    sw_(dst, (uint32_t)count);
    for (int i = 0; i < count; i++)
        sw_(dst + 4u + (uint32_t)i * 4u, ids[i]);
}

static void setup_ext_tables(uint32_t gp)
{
    if (!hle_ram) return;

    /* 1. Relocate 7 original Arte list entries -> 10-entry table at 0x003F1800 */
    memcpy(hle_ram + (EXT_ARTE_TABLE_VA & (HLE_RAM_SIZE - 1)),
           hle_ram + (ORIG_ARTE_TABLE_VA & (HLE_RAM_SIZE - 1)),
           7u * ARTE_ENTRY_SIZE);

    write_arte_entry(EXT_CHAR_SYNC,     s_sync_artes,     (int)(sizeof(s_sync_artes) / 4));
    write_arte_entry(EXT_CHAR_LEGRETTA, s_legretta_artes, (int)(sizeof(s_legretta_artes) / 4));
    write_arte_entry(EXT_CHAR_NEBILIM,  s_nebilim_artes,  (int)(sizeof(s_nebilim_artes) / 4));

    /* 2. Expand _GRUP_.DAT (base stats/growth) from 7 -> 10 entries at 0x003F1D40 */
    uint32_t orig_grup = gw(gp + (uint32_t)-22876);
    if (orig_grup >= 0x00100000u && orig_grup < HLE_RAM_SIZE - 7u * GRUP_ENTRY_SIZE) {
        uint8_t *dst = hle_ram + (EXT_GRUP_TABLE_VA & (HLE_RAM_SIZE - 1));
        const uint8_t *src = hle_ram + (orig_grup & (HLE_RAM_SIZE - 1));
        if (orig_grup != EXT_GRUP_TABLE_VA)
            memcpy(dst, src, 7u * GRUP_ENTRY_SIZE);
        /* Seed base growth curves from matching archetypes:
         *   ID 8 Sync     <- Guy  (index 4)
         *   ID 9 Legretta <- Tear (index 1)
         *   ID 10 Nebilim <- Jade (index 2) */
        memcpy(dst + 7u * GRUP_ENTRY_SIZE, dst + 4u * GRUP_ENTRY_SIZE, GRUP_ENTRY_SIZE);
        memcpy(dst + 8u * GRUP_ENTRY_SIZE, dst + 1u * GRUP_ENTRY_SIZE, GRUP_ENTRY_SIZE);
        memcpy(dst + 9u * GRUP_ENTRY_SIZE, dst + 2u * GRUP_ENTRY_SIZE, GRUP_ENTRY_SIZE);
        sw_(gp + (uint32_t)-22876, EXT_GRUP_TABLE_VA);
    }

    s_ext_ready = 1;
}

static void bind_record_ext(uint32_t rec_va, int id_1based, uint32_t gp)
{
    if (id_1based < 1 || id_1based > EXT_NUM_CHARS) return;
    uint32_t idx = (uint32_t)(id_1based - 1);
    uint32_t arte_ptr  = EXT_ARTE_TABLE_VA + idx * ARTE_ENTRY_SIZE;
    uint32_t grup_base = gw(gp + (uint32_t)-22876);
    uint32_t stats_ptr = grup_base + idx * GRUP_ENTRY_SIZE;
    sw_(rec_va + REC_OFF_ARTE_PTR,  arte_ptr);
    sw_(rec_va + REC_OFF_STATS_PTR, stats_ptr);
}

static int ext_id_from_rec_va(uint32_t rec_va)
{
    if (rec_va >= EXT_CHAR_REC_VA && rec_va < EXT_CHAR_REC_VA + 3u * CHAR_REC_STRIDE &&
        ((rec_va - EXT_CHAR_REC_VA) % CHAR_REC_STRIDE) == 0u)
        return 8 + (int)((rec_va - EXT_CHAR_REC_VA) / CHAR_REC_STRIDE);
    return 0;
}

static void ensure_ext_rec_intact(R5900Ctx *c, int ext_id)
{
    if (!s_ext_ready || ext_id < 8 || ext_id > EXT_NUM_CHARS) return;
    uint32_t rec_va = toa_party_ext_rec_va(ext_id);
    uint32_t gp     = (uint32_t)c->r[28].d[0];
    uint32_t exp_arte = EXT_ARTE_TABLE_VA + (uint32_t)(ext_id - 1) * ARTE_ENTRY_SIZE;
    if (gb(rec_va + REC_OFF_ID) != (uint8_t)ext_id || gw(rec_va + REC_OFF_ARTE_PTR) != exp_arte) {
        /* Save-file load zeroed our standalone slot (e.g. vanilla 8th slot) — re-init cleanly */
        uint64_t saved_a0 = c->r[4].d[0];
        uint64_t saved_a1 = c->r[5].d[0];
        c->r[4].d[0] = (uint64_t)rec_va;
        c->r[5].d[0] = (uint64_t)ext_id;
        void __wrap_fn_0028c6b0(R5900Ctx *c);
        __wrap_fn_0028c6b0(c);
        c->r[4].d[0] = saved_a0;
        c->r[5].d[0] = saved_a1;
        LOG("EXT_PARTY: restored wiped rec id=%d @ %08x (arte=%08x stats=%08x)\n",
            ext_id, rec_va, gw(rec_va + REC_OFF_ARTE_PTR), gw(rec_va + REC_OFF_STATS_PTR));
    } else {
        bind_record_ext(rec_va, ext_id, gp);
    }
}

/* Wrap fn_0028c660(rec_va): always run original for IDs 1..7, then bind extended tables */
void __wrap_fn_0028c660(R5900Ctx *c)
{
    uint32_t rec_va = (uint32_t)c->r[4].d[0];
    uint32_t gp     = (uint32_t)c->r[28].d[0];
    int ext_id = ext_id_from_rec_va(rec_va);
    if (s_ext_ready && ext_id >= 8) {
        ensure_ext_rec_intact(c, ext_id);
        return;
    }
    int id = (int)gb(rec_va + REC_OFF_ID);
    if (s_ext_ready && id >= 8 && id <= EXT_NUM_CHARS) {
        bind_record_ext(rec_va, id, gp);
        return;
    }
    __real_fn_0028c660(c);
    if (s_ext_ready && id >= 1 && id <= 7)
        bind_record_ext(rec_va, id, gp);
}

/* Wrap fn_0028c6b0(rec_va, char_id): initializes full 0x350 character record */
void __wrap_fn_0028c6b0(R5900Ctx *c)
{
    uint32_t rec_va = (uint32_t)c->r[4].d[0];
    uint32_t gp     = (uint32_t)c->r[28].d[0];
    int id          = (int)(int32_t)c->r[5].d[0];

    if (s_ext_ready && id >= 8 && id <= EXT_NUM_CHARS) {
        /* Let original initializer populate all 0x350 fields safely using archetype ID,
         * then stamp the true ID (8/9/10) and bind our relocated 10-entry tables. */
        int template_id = (id == EXT_CHAR_SYNC) ? 5 : (id == EXT_CHAR_LEGRETTA) ? 2 : 3;
        uint64_t saved_a1 = c->r[5].d[0];
        c->r[5].d[0] = (uint64_t)(int64_t)template_id;
        __real_fn_0028c6b0(c);
        c->r[5].d[0] = saved_a1;
        sb_(rec_va + REC_OFF_ID, (uint8_t)id);
        bind_record_ext(rec_va, id, gp);
        /* Unlock all curated Artes in the 32-bit learned bitmask (+176) for IDs 8..10 */
        uint32_t aptr = gw(rec_va + REC_OFF_ARTE_PTR);
        uint32_t acnt = (aptr >= 0x00010000u && aptr < HLE_RAM_SIZE - 4u) ? gw(aptr) : 0u;
        if (acnt > 0u && acnt <= 32u)
            sw_(rec_va + 176u, (acnt == 32u) ? 0xFFFFFFFFu : ((1u << acnt) - 1u));
        return;
    }

    __real_fn_0028c6b0(c);
    if (s_ext_ready && id >= 1 && id <= 7)
        bind_record_ext(rec_va, id, gp);
}

/* Wrap fn_00231a30(gs): initializes all party records (1..7 + standalone Record 8) */
void __wrap_fn_00231a30(R5900Ctx *c)
{
    uint32_t gs = (uint32_t)c->r[4].d[0];
    uint32_t gp = (uint32_t)c->r[28].d[0];
    s_last_gs = gs;

    __real_fn_00231a30(c);

    setup_ext_tables(gp);

    /* Re-bind IDs 1..7 to the relocated 10-entry tables */
    for (int id = 1; id <= 7; id++) {
        uint32_t rec_va = gs + GS_CHAR_REC_OFF + (uint32_t)(id - 1) * CHAR_REC_STRIDE;
        bind_record_ext(rec_va, id, gp);
    }

    /* Initialize all 3 standalone extra records (Sync=8, Legretta=9, Nebilim=10) in HLE low RAM */
    uint64_t saved_a0 = c->r[4].d[0];
    uint64_t saved_a1 = c->r[5].d[0];
    for (int id = 8; id <= EXT_NUM_CHARS; id++) {
        uint32_t rva = toa_party_ext_rec_va(id);
        c->r[4].d[0] = (uint64_t)rva;
        c->r[5].d[0] = (uint64_t)id;
        __wrap_fn_0028c6b0(c);
    }
    c->r[4].d[0] = saved_a0;
    c->r[5].d[0] = saved_a1;

    uint32_t r8 = toa_party_ext_rec_va(EXT_CHAR_SYNC);
    LOG("EXT_PARTY: Milestone 2 active! gs=%08x rec8..10=%08x..%08x arte=%08x stats=%08x\n",
        gs, r8, toa_party_ext_rec_va(EXT_CHAR_NEBILIM),
        gw(r8 + REC_OFF_ARTE_PTR), gw(r8 + REC_OFF_STATS_PTR));
}

/* =========================================================================
 * Milestone 3: Record Getter, .NPC Model Loader & Battle Motion/Model Hooks
 * ========================================================================= */

uint32_t toa_party_ext_model_handle_ex(int id_1based, int costume_idx)
{
    if (id_1based < 8 || id_1based > EXT_NUM_CHARS) return 0u;
    return s_ext_model_handle[id_1based - 8][costume_idx ? 1 : 0];
}

int toa_party_ext_get_costume(int id_1based)
{
    if (id_1based < 8 || id_1based > EXT_NUM_CHARS) return 0;
    return s_ext_costume_idx[id_1based - 8];
}

void toa_party_ext_set_costume(int id_1based, int costume_idx)
{
    if (id_1based < 8 || id_1based > EXT_NUM_CHARS) return;
    if (id_1based == EXT_CHAR_NEBILIM) costume_idx = 0;
    s_ext_costume_idx[id_1based - 8] = costume_idx ? 1 : 0;
}

int toa_party_ext_get_battle_slot(int slot_0to3)
{
    if (!s_ext_ready || !s_last_gs || slot_0to3 < 0 || slot_0to3 > 3) return 0;
    return (int)gb(s_last_gs + 1633u + (uint32_t)slot_0to3);
}

int toa_party_ext_set_battle_slot(int slot_0to3, int id_1based)
{
    if (!s_ext_ready || !s_last_gs || slot_0to3 < 0 || slot_0to3 > 3) return 0;
    if (id_1based < 1 || id_1based > EXT_NUM_CHARS) return 0;
    if (id_1based >= 8) {
        /* Sync base HP/TP/Level from Luke (ID 1) if still uninitialized/LV1 for testing */
        uint32_t luke = s_last_gs + GS_CHAR_REC_OFF;
        uint32_t rec  = toa_party_ext_rec_va(id_1based);
        if (gb(rec + 0x13u) <= 1 && gb(luke + 0x13u) > 1) {
            sb_(rec + 0x13u, gb(luke + 0x13u));       /* Level */
            sh_(rec + 0x18u, gh(luke + 0x18u));       /* Cur HP */
            sh_(rec + 0x1Cu, gh(luke + 0x1Cu));       /* Max HP */
            sh_(rec + 0x1Au, gh(luke + 0x1Au));       /* Cur TP */
            sh_(rec + 0x1Eu, gh(luke + 0x1Eu));       /* Max TP */
        }
    }
    sb_(s_last_gs + 1633u + (uint32_t)slot_0to3, (uint8_t)id_1based);
    return 1;
}

/* Wrap fn_00231520(gs, char_id): returns 0x350 character record VA for IDs 1..10 */
void __wrap_fn_00231520(R5900Ctx *c)
{
    int id = s_override_rec_char_id ? s_override_rec_char_id : (int)(int32_t)c->r[5].d[0];
    if (s_ext_ready && id >= 8 && id <= EXT_NUM_CHARS) {
        c->r[2].d[0] = (uint64_t)(int64_t)(int32_t)toa_party_ext_rec_va(id);
        return;
    }
    __real_fn_00231520(c);
}

static uint32_t load_ext_npc_model(R5900Ctx *c, const char *path)
{
    if (!hle_ram || !path) return 0u;
    size_t len = strlen(path);
    if (len >= 60) return 0u;
    memcpy(hle_ram + (EXT_STR_VA & (HLE_RAM_SIZE - 1)), path, len + 1);

    uint64_t saved_r2 = c->r[2].d[0];
    uint64_t saved_r4 = c->r[4].d[0];
    uint64_t saved_r5 = c->r[5].d[0];
    uint64_t saved_r6 = c->r[6].d[0];
    uint64_t saved_ra = c->r[31].d[0];

    c->r[4].d[0] = (uint64_t)NPC_MGR_OBJ_VA;
    c->r[5].d[0] = (uint64_t)EXT_STR_VA;
    c->r[6].d[0] = 1ull;
    fn_00294f30(c);
    uint32_t handle = (uint32_t)c->r[2].d[0];

    c->r[2].d[0]  = saved_r2;
    c->r[4].d[0]  = saved_r4;
    c->r[5].d[0]  = saved_r5;
    c->r[6].d[0]  = saved_r6;
    c->r[31].d[0] = saved_ra;
    return handle;
}

/* Wrap fn_002161c0(): load the 7 vanilla party .NPC models, then Sync/Legretta/Nebilim + Hod alts */
void __wrap_fn_002161c0(R5900Ctx *c)
{
    __real_fn_002161c0(c);

    for (int i = 0; i < 3; i++) {
        s_ext_model_handle[i][0] = load_ext_npc_model(c, s_ext_npc_paths[i][0]);
        s_ext_model_handle[i][1] = s_ext_npc_paths[i][1] ? load_ext_npc_model(c, s_ext_npc_paths[i][1]) : 0u;
    }
    LOG("EXT_PARTY: Milestone 3 models loaded sync=%08x/%08x leg=%08x/%08x neb=%08x\n",
        s_ext_model_handle[0][0], s_ext_model_handle[0][1],
        s_ext_model_handle[1][0], s_ext_model_handle[1][1],
        s_ext_model_handle[2][0]);
}

/* Wrap ov1_fn_00667db0(actor, slot, char_id): keep +0x2D3C/+0x2D5C in-bounds via archetype
 * while feeding real record (fn_00231520) and real 3D model (ov1_fn_0069d9e0) for IDs 8..10 */
void __wrap_ov1_fn_00667db0(R5900Ctx *c)
{
    int real_id = (int)(int32_t)c->r[6].d[0];
    if (s_ext_ready && real_id >= 8 && real_id <= EXT_NUM_CHARS) {
        ensure_ext_rec_intact(c, real_id);
        uint64_t saved_a2 = c->r[6].d[0];
        s_override_rec_char_id = real_id;
        s_loading_real_char_id = real_id;
        c->r[6].d[0] = (uint64_t)(int64_t)ext_archetype_id(real_id);
        __real_ov1_fn_00667db0(c);
        c->r[6].d[0] = saved_a2;
        s_override_rec_char_id = 0;
        s_loading_real_char_id = 0;
        return;
    }
    __real_ov1_fn_00667db0(c);
}

/* Wrap ov1_fn_0069d9e0(char_id): resolve battle 3D model from NPC manager handle */
void __wrap_ov1_fn_0069d9e0(R5900Ctx *c)
{
    int id = s_loading_real_char_id ? s_loading_real_char_id : (int)(int32_t)c->r[4].d[0];
    if (s_ext_ready && id >= 8 && id <= EXT_NUM_CHARS) {
        uint32_t handle = toa_party_ext_model_handle(id);
        if (handle) {
            c->r[4].d[0] = (uint64_t)NPC_MGR_OBJ_VA;
            c->r[5].d[0] = (uint64_t)handle;
            c->r[6].d[0] = 0ull;
            fn_00293630(c);
            return;
        }
    }
    __real_ov1_fn_0069d9e0(c);
}

/* Shared helper for the only 2 battle functions that read the 7x11 motion table (0x006C2030) */
static void run_with_motion_archetype(R5900Ctx *c, void (*real_fn)(R5900Ctx *))
{
    uint32_t gp   = (uint32_t)c->r[28].d[0];
    uint32_t bmgr = gw(gp + (uint32_t)-19984);
    uint32_t gs   = gw(gp + (uint32_t)-23784);
    if (s_ext_ready && bmgr >= 0x00100000u && bmgr < HLE_RAM_SIZE - 0x2000u &&
        gs >= 0x00100000u && gs < HLE_RAM_SIZE - 0x2000u) {
        uint32_t slot = gw(bmgr + 1556u);
        if (slot < 4u) {
            uint8_t real_id = gb(gs + 1633u + slot);
            if (real_id >= 8u && real_id <= EXT_NUM_CHARS) {
                s_loading_real_char_id = (int)real_id;
                sb_(gs + 1633u + slot, (uint8_t)ext_archetype_id((int)real_id));
                real_fn(c);
                sb_(gs + 1633u + slot, real_id);
                s_loading_real_char_id = 0;
                return;
            }
        }
    }
    real_fn(c);
}

void __wrap_ov1_fn_0068b330(R5900Ctx *c) { run_with_motion_archetype(c, __real_ov1_fn_0068b330); }
void __wrap_ov1_fn_0068b670(R5900Ctx *c) { run_with_motion_archetype(c, __real_ov1_fn_0068b670); }

int toa_party_ext_try_load_motion(uint32_t dst_va, uint32_t *out_size)
{
    if (!hle_ram || s_loading_real_char_id < 8 || s_loading_real_char_id > EXT_NUM_CHARS)
        return 0;
    static const char *const k_paths[3] = {
        "ux0:data/toa/btl_sync.bin",
        "ux0:data/toa/btl_legretta.bin",
        "ux0:data/toa/btl_nebilim.bin",
    };
    const char *path = k_paths[s_loading_real_char_id - 8];
    FILE *f = fopen(path, "rb");
    if (!f) {
        LOG("EXT_PARTY: motion file missing (%s), falling back to archetype\n", path);
        return 0;
    }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint32_t off = dst_va & (HLE_RAM_SIZE - 1);
    if (sz <= 0 || (uint32_t)sz > 0x00200000u || off + (uint32_t)sz > HLE_RAM_SIZE) {
        fclose(f);
        return 0;
    }
    size_t rd = fread(hle_ram + off, 1, (size_t)sz, f);
    fclose(f);
    if (rd != (size_t)sz) return 0;
    if (out_size) *out_size = (uint32_t)sz;
    LOG("EXT_PARTY: loaded retargeted motion %s (%u B) -> %08x\n", path, (uint32_t)sz, dst_va);
    return 1;
}

/* Safe guards for fn_0028a0d0(rec_va, arte_id) & fn_0028a150(rec_va, arte_id, val):
 * Prevents infinite loop if a caller passes a bogus rec_va/arte_ptr (count > 64)
 * and prevents guest BREAK 0x0d when a caller queries an Arte ID outside ID 8..10's list.
 * Core party members (IDs 1..7) with valid arte_ptr run __real_* completely untouched. */
void __wrap_fn_0028a0d0(R5900Ctx *c)
{
    uint32_t rec_va  = (uint32_t)c->r[4].d[0];
    uint32_t arte_id = (uint32_t)c->r[5].d[0];
    uint32_t ra      = (uint32_t)c->r[31].d[0];
    static int s_bad_logs = 0;

    if (!hle_ram || rec_va < 0x00010000u || rec_va >= HLE_RAM_SIZE - CHAR_REC_STRIDE) {
        if (s_bad_logs < 16) {
            s_bad_logs++;
            LOG("EXT_PARTY: fn_0028a0d0 BAD_REC rec=%08x arte=%u ra=%08x\n", rec_va, arte_id, ra);
        }
        c->r[2].d[0] = 0ull;
        return;
    }

    int id = (int)gb(rec_va + REC_OFF_ID);
    uint32_t arte_ptr = gw(rec_va + REC_OFF_ARTE_PTR);
    uint32_t cnt = (arte_ptr >= 0x00010000u && arte_ptr < HLE_RAM_SIZE - 4u) ? gw(arte_ptr) : 0xFFFFFFFFu;

    if (cnt == 0u || cnt > 64u) {
        if (s_bad_logs < 16) {
            s_bad_logs++;
            LOG("EXT_PARTY: fn_0028a0d0 BAD_PTR rec=%08x id=%d arte_ptr=%08x cnt=%08x arte=%u ra=%08x\n",
                rec_va, id, arte_ptr, cnt, arte_id, ra);
        }
        c->r[2].d[0] = 0ull;
        return;
    }

    if (id >= 8 && id <= EXT_NUM_CHARS) {
        for (uint32_t i = 0; i < cnt; i++) {
            if (gw(arte_ptr + 4u + i * 4u) == arte_id) {
                uint32_t mask = gw(rec_va + 176u);
                c->r[2].d[0] = (uint64_t)(mask & (1u << (i & 31u)));
                return;
            }
        }
        if (s_bad_logs < 16) {
            s_bad_logs++;
            LOG("EXT_PARTY: fn_0028a0d0 miss id=%d rec=%08x arte=%u ra=%08x\n", id, rec_va, arte_id, ra);
        }
        c->r[2].d[0] = 0ull;
        return;
    }

    __real_fn_0028a0d0(c);
}

void __wrap_fn_0028a150(R5900Ctx *c)
{
    uint32_t rec_va  = (uint32_t)c->r[4].d[0];
    uint32_t arte_id = (uint32_t)c->r[5].d[0];
    uint32_t ra      = (uint32_t)c->r[31].d[0];
    static int s_bad_logs2 = 0;

    if (!hle_ram || rec_va < 0x00010000u || rec_va >= HLE_RAM_SIZE - CHAR_REC_STRIDE) {
        c->r[2].d[0] = 0ull;
        return;
    }

    int id = (int)gb(rec_va + REC_OFF_ID);
    uint32_t arte_ptr = gw(rec_va + REC_OFF_ARTE_PTR);
    uint32_t cnt = (arte_ptr >= 0x00010000u && arte_ptr < HLE_RAM_SIZE - 4u) ? gw(arte_ptr) : 0xFFFFFFFFu;

    if (cnt == 0u || cnt > 64u) {
        if (s_bad_logs2 < 16) {
            s_bad_logs2++;
            LOG("EXT_PARTY: fn_0028a150 BAD_PTR rec=%08x id=%d arte_ptr=%08x cnt=%08x arte=%u ra=%08x\n",
                rec_va, id, arte_ptr, cnt, arte_id, ra);
        }
        return;
    }

    if (id >= 8 && id <= EXT_NUM_CHARS) {
        for (uint32_t i = 0; i < cnt; i++) {
            if (gw(arte_ptr + 4u + i * 4u) == arte_id) {
                __real_fn_0028a150(c);
                return;
            }
        }
        return;
    }

    __real_fn_0028a150(c);
}

/* Guard for RenderWare RtAnimInterpolatorAddAnimTime (fn_00185440) and its outer callers
 * inside main_010.c (fn_00185250, fn_001857c0, fn_00186698).
 * Prevents infinite loop at L_00185588 if an animation's node count does not match
 * the live RpHAnimHierarchy's numNodes, and logs the exact mismatch so we can fix it. */
static int rtanim_check_and_block(uint32_t interp, const char *tag)
{
    static int s_anim_logs = 0;
    static int s_seen_once = 0;
    if (!hle_ram || interp < 0x00010000u || interp >= HLE_RAM_SIZE - 80u) return 0;

    uint32_t anim       = gw(interp + 0u);
    uint32_t pNext      = gw(interp + 8u);
    uint32_t nodeStride = gw(interp + 36u);
    uint32_t kfSize     = gw(interp + 40u);
    uint32_t numNodes   = gw(interp + 44u);
    if (anim < 0x00010000u || anim >= HLE_RAM_SIZE - 24u ||
        numNodes == 0u || numNodes > 128u || kfSize == 0u || kfSize > 128u ||
        nodeStride < 8u || nodeStride > 256u)
        return 0;

    uint32_t numFrames = gw(anim + 4u);
    uint32_t pFrames   = gw(anim + 16u);
    uint32_t endFrames = pFrames + numFrames * kfSize;
    if (pFrames < 0x00010000u || pFrames >= HLE_RAM_SIZE - kfSize) return 0;

    if (!s_seen_once) {
        s_seen_once = 1;
        LOG("EXT_PARTY: rtanim_guard active (%s interp=%08x numNodes=%u kfSize=%u nodeStride=%u)\n",
            tag, interp, numNodes, kfSize, nodeStride);
    }

    /* 1. Verify t==0 keyframe count matches numNodes */
    uint32_t t0 = 0;
    for (uint32_t k = 0; k < numFrames && k < 96u; k++) {
        if (pFrames + k * kfSize + 8u >= HLE_RAM_SIZE) break;
        if (gw(pFrames + k * kfSize + 4u) == 0u) t0++;
        else break;
    }

    int mismatch = 0;
    uint32_t bad_kf = pNext, bad_prev = 0u;
    if (numFrames > numNodes && t0 != numNodes) {
        mismatch = 2;
    } else if (pNext >= pFrames && pNext < endFrames && pNext < HLE_RAM_SIZE - 8u) {
        /* 2. Simulate the full L_00185588 chain from pNext..endFrames */
        uint32_t cur_next[128];
        for (uint32_t i = 0; i < numNodes; i++)
            cur_next[i] = gw(interp + 76u + i * nodeStride + 4u);
        uint32_t kf = pNext;
        uint32_t steps = 0;
        while (kf < endFrames && kf < HLE_RAM_SIZE - 8u && steps < 1024u) {
            uint32_t prev = gw(kf + 0u);
            int found = -1;
            for (uint32_t i = 0; i < numNodes; i++) {
                if (cur_next[i] == prev) { found = (int)i; break; }
            }
            if (found < 0) {
                mismatch = 1;
                bad_kf = kf;
                bad_prev = prev;
                break;
            }
            cur_next[found] = kf;
            kf += kfSize;
            steps++;
        }
    }

    if (mismatch) {
        if (s_anim_logs < 16) {
            s_anim_logs++;
            LOG("EXT_PARTY: RtAnim MISMATCH(%s,%d) interp=%08x anim=%08x numNodes=%u anim_t0=%u numFrames=%u pFrames=%08x bad_kf=%08x bad_prev=%08x\n",
                tag, mismatch, interp, anim, numNodes, t0, numFrames, pFrames, bad_kf, bad_prev);
        }
        sw_(interp + 8u, endFrames);
        return 1;
    }
    return 0;
}

void __wrap_fn_00185440(R5900Ctx *c)
{
    if (rtanim_check_and_block((uint32_t)c->r[4].d[0], "add")) { c->r[2].d[0] = 1ull; return; }
    __real_fn_00185440(c);
}

void __wrap_fn_00185250(R5900Ctx *c)
{
    if (rtanim_check_and_block((uint32_t)c->r[4].d[0], "set")) { c->r[2].d[0] = 1ull; return; }
    __real_fn_00185250(c);
}

void __wrap_fn_001857c0(R5900Ctx *c)
{
    if (rtanim_check_and_block((uint32_t)c->r[4].d[0], "sub")) { c->r[2].d[0] = 1ull; return; }
    __real_fn_001857c0(c);
}

void __wrap_fn_00186698(R5900Ctx *c)
{
    if (rtanim_check_and_block((uint32_t)c->r[4].d[0], "settime")) { c->r[2].d[0] = 1ull; return; }
    __real_fn_00186698(c);
}
#else
typedef int toa_party_ext_shelved_dummy;
#endif /* TOA_PARTY_EXT_ENABLED */
