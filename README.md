## Tales of the Abyss — PS Vita Port v1.0.2

### What's New in v1.0.2
- **Full Spanish (`ES`) & Italian (`IT`) Translation Support:** Native ELF, font, VWF, and text hooks for the community Spanish (`toa-spa`) and Italian (**BottegaPixel v1.1**) fan translations. Supports both single pre-patched `toa.iso` drop-in and side-by-side `ux0:data/toa/lang/es/` & `lang/it/` switching without replacing your English base files. (See the updated README for full patching and installation instructions.)
- **Expanded AI Items (Life/Gels):** New Combat toggle that lets AI-controlled party members use Life Bottles on KO'd allies, multi-target Treats/Specifics when multiple allies are low, Gels for HP/TP recovery, and status cures (Stone/specific bottles + Panacea fallback), while respecting each character's in-game Strategy → Items setting.
- **New Cheats & QoL (`SELECT + L`):**
  - **Party 1 HP (Restores on OFF):** Drops party to 1 HP and snapshots/restores original HP when toggled back off.
  - **Reset Party to Lv.1 (Keep Stats):** Resets level/EXP to 1 while keeping stats and C.Core bonuses (ideal for Tutti re-leveling).
  - **Reset Party to Lv.1 (True Reset):** Restores authentic `_GRUP_.DAT` base stats, clears C.Core bonuses, and recalculates equipment totals cleanly.
- **Battle Performance (Wave 38 — Ongoing):** Further CPU/render optimizations lifting active 4-party combat into the ~43–48+ FPS range. **We're still actively working on pushing battle performance closer to a locked 60 FPS** — towns, fields, dungeons, and the Overworld already run at full-speed 30 FPS, and heavy 4-party combat / spell bursts remain our primary optimization focus for the next release.

### Previous Releases
- **v1.0.1:** Multi-language overlay (`EN`/`ES`/`FR`/`DE`/`IT`/`PT`) with Vita system language auto-detect and fan-translation override loader (`lang/`, `patch/`, `movies/<code>/`), new **Cheats & QoL** tab with 8 save banks, Windows drag-and-drop `scripts/convert_fmvs.bat`, overworld/visual accuracy fixes, and audio + performance improvements.
- **v1.0:** Initial testing release — native `960x544` GXM backend with multi-core skinning/geometry offload, full streaming audio/voices/SFX/MIDI and `SceAvPlayer` FMV playback, full-speed 30 FPS towns/fields/dungeons/Overworld, zero-config extracted or single `toa.iso` loading, `SELECT + R` cutscene fast-forward, and the `SELECT + L` Overlay (Sidequest Tracker, Devil Arms Tracker, and Combat tab with Smart AI & Arte Set B).

## Credits

- Port & testing by **YoGfsBf**, developed in collaboration with **Google Gemini**.
- Built with [VitaSDK](https://vitasdk.org/).
