#ifndef TOA_PARTY_EXT_H
#define TOA_PARTY_EXT_H

#include <stdint.h>

/* True Standalone Extra Party Members (IDs 8..10)
 *   ID 8  = Sync     (Unlocks after Final Sync in Hod/Eldrant; 2 Title-tied costumes)
 *   ID 9  = Legretta (Unlocks after Final Legretta in Hod/Eldrant; 2 Title-tied costumes)
 *   ID 10 = Nebilim  (Unlocks after Mt. Roneal Nebilim fight; 1 base model)
 */
#define EXT_CHAR_SYNC     8
#define EXT_CHAR_LEGRETTA 9
#define EXT_CHAR_NEBILIM  10
#define EXT_NUM_CHARS     10

/* Relocated 10-entry tables + standalone extra records (IDs 8..10) in HLE-owned low EE RAM
 * (0x000F0000..0x000F7FFF: above HLE_INTR_STACK_TOP, below HLE_FAKE_SERVER, untouched by game) */
#define EXT_ARTE_TABLE_VA 0x000F1000u /* 10 x 0x84 = 0x528 bytes (0x0F1000..0x0F1527) */
#define EXT_GRUP_TABLE_VA 0x000F1600u /* 10 x 0x54 = 0x348 bytes (0x0F1600..0x0F1947) */
#define EXT_CHAR_REC_VA   0x000F2000u /*  3 x 0x350 = 0x9F0 bytes for IDs 8..10 (Sync, Legretta, Nebilim) */
#define EXT_STR_VA        0x000F2A00u /* Scratch string buffer in HLE low EE RAM for .npc paths */

int      toa_party_ext_ready(void);
uint32_t toa_party_ext_gs_addr(void);
uint32_t toa_party_ext_rec_va(int id_1based);
uint32_t toa_party_ext_model_handle(int id_1based);
uint32_t toa_party_ext_model_handle_ex(int id_1based, int costume_idx);
int      toa_party_ext_get_costume(int id_1based);
void     toa_party_ext_set_costume(int id_1based, int costume_idx);
int      toa_party_ext_get_battle_slot(int slot_0to3);
int      toa_party_ext_set_battle_slot(int slot_0to3, int id_1based);

#endif /* TOA_PARTY_EXT_H */
