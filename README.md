# Tales of the Abyss — PS Vita Port (Testing Release)

A native PS Vita static recompilation port of **Tales of the Abyss** (US PS2, `SLUS-21386`), built with VitaSDK and a custom PS2 HLE/GXM graphics, audio, and input runtime.

> **Status:** Active testing release. Towns, fields, dungeons, and the Overworld run at full-speed 30 FPS on stock PS Vita clocks (`444/222/222/166 MHz`) at native `960x544`. **Locked 60 FPS in battles is still actively being worked on** — standard battles run smoothly, while heavy 4-party combat and spell bursts are our top optimization focus for upcoming releases.

> **Disclaimer:** **No copyrighted game files, BIOS files, or PS2 assets are included in this repository.** You must supply your own legally dumped North American PS2 copy of *Tales of the Abyss* (`SLUS-21386`).

---

## Features

- **Native 960x544 rendering** via custom GXM backend with multi-core skinning/geometry offload.
- **Performance:** Full-speed 30 FPS at 100% native movement speed in towns, fields, dungeons, and the Overworld; battles target 60 FPS (actively being optimized — Wave 38 lifted active 4-party combat into the ~43–48+ FPS range, with further CPU/render passes in progress).
- **Full Audio & FMVs:** Streaming BGM/voices, SFX, MIDI playback, and hardware-accelerated H.264/AAC FMVs via `SceAvPlayer`.
- **In-Game Overlay Menu (`SELECT + L`):**
  - **Cheats & QoL:** Optional gameplay toggles, **Party 1 HP (Restores on OFF)**, **Reset Party to Lv.1** (both **Keep Stats** for Tutti re-leveling and **True Lv.1 Reset** with authentic base stats), 8 save banks (`ux0:data/toa/cheats.dat`), and language selector.
  - **Sidequest Tracker:** Chronological tracker for 36 missable sidequests (auto-syncs progress from RAM and saves manual checkmarks to `ux0:data/toa/sidequests.dat`).
  - **Devil Arms (Catalyst Weapons) Tracker:** Live stat and kill-count tracker for all Catalyst Weapons.
  - **Combat:** Smart AI modes, **Expanded AI Items (Life/Gels)** (AI uses Life Bottles, multi-target Treats/Specifics, Gels, and status cures respecting each character's Strategy), Arte Set B (`L2`/`R2` second shortcut set), and combat QoL settings (`ux0:data/toa/combat.dat`).
- **Multi-Language & Fan-Translation Support:**
  - **Full Spanish (`ES`) & Italian (`IT`) game support** with native font/VWF/text hooks for the community Spanish translation (`toa-spa`) and Italian translation (**BottegaPixel v1.1**).
  - **6 built-in Overlay UI languages** (`EN`, `ES`, `FR`, `DE`, `IT`, `PT`) — auto-detected from your PS Vita system language, or switchable anytime in the overlay (`Triangle`).
  - See [Installing Spanish & Italian Translations](#installing-spanish--italian-translations) below for step-by-step patching and setup instructions.

---

## Required Game Files (User-Supplied)

You have **two** zero-config options using your own legally dumped North American PS2 copy of *Tales of the Abyss* (`SLUS-21386`). **No `args.txt`, `discmap.txt`, `iso_meta.bin`, or IRX files are required.**

### Option A — Extracted Files (Recommended)
Extract `SLUS_213.86` and all 9 `TO7*.CVM` archives from your `SLUS-21386` ISO into `ux0:data/toa/`:

```text
ux0:data/toa/
├── SLUS_213.86
├── TO7BGM.CVM
├── TO7BTL.CVM
├── TO7EV.CVM
├── TO7FIELD.CVM
├── TO7MAP.CVM
├── TO7MOV.CVM
├── TO7NPC.CVM
├── TO7ROOT.CVM
├── TO7SE.CVM
└── movies/
    ├── AS_001.mp4
    └── ... (transcoded from TO7MOV.CVM)
```

### Option B — Single ISO
Copy your unmodified (or pre-patched) `SLUS-21386` ISO directly to `ux0:data/toa/toa.iso` (plus `ux0:data/toa/movies/*.mp4` for FMV cutscenes). Both `SLUS_213.86` and the ISO9660 file layout are read automatically from `toa.iso`.

### Converting FMV Cutscenes

The Vita plays cutscenes natively via `SceAvPlayer` using H.264/AAC `.mp4` files transcoded from your `TO7MOV.CVM` (or directly from your `SLUS-21386` `.iso`). *(FMVs are optional to boot — if `ux0:data/toa/movies/` is empty, cutscenes skip cleanly.)*

- **Windows (Drag-and-Drop — No Python or WSL Required):**
  1. Download `scripts/convert_fmvs.bat` (also attached to the GitHub Release).
  2. Drag and drop your `TO7MOV.CVM` **or** `SLUS-21386` `.iso` directly onto `convert_fmvs.bat`. (If `ffmpeg` isn't installed yet, it offers to install it automatically via `winget` or lets you drop `ffmpeg.exe` in the same folder.)
  3. Copy the generated `movies/` folder to `ux0:data/toa/movies/` on your PS Vita.

- **Linux / macOS / WSL2:**
  ```bash
  bash scripts/convert_fmvs.sh /path/to/TO7MOV.CVM ./movies
  ```
  Then copy the generated `movies/*.mp4` files to `ux0:data/toa/movies/` on your Vita (or pass `--upload` with `VITA_IP=<your-vita-ip>` to push over VitaShell FTP).

---

## Installing Spanish & Italian Translations

Full in-game text, font, and VWF (variable-width font) support is built in for **Spanish (`es`)** and **Italian (`it`)**. *(No translation patches or copyrighted game files are included in this repository — download the patches from their respective community pages and apply them to your own clean US `SLUS-21386` ISO.)*

### Step 1 — Patch Your Clean US `SLUS-21386` ISO

Start with an unmodified North American `SLUS-21386` ISO (`4,048,191,488` bytes, CRC32 `17988AFA`):

- **Spanish (`es`):**
  1. Download the community Spanish translation patcher (`toa-spa`).
  2. Run `toa-spa.exe` and point it at your clean US `SLUS-21386` ISO to generate a patched Spanish ISO (e.g., `toa-spa.iso`). *(If you also want Spanish-subtitled FMVs, include the optional `toa-spa-movies.pak` during patching.)*
- **Italian (`it` — BottegaPixel v1.1):**
  1. Download the **BottegaPixel v1.1** `.xdelta` patch.
  2. Apply it to your clean US `SLUS-21386` ISO using [Delta Patcher](https://github.com/marco-calautti/DeltaPatcher) (GUI) or `xdelta3` from the command line:
     ```bash
     xdelta3 -d -s clean_us_slus21386.iso bottegapixel_v1.1.xdelta toa-ita.iso
     ```

### Step 2 — Choose How to Install on Your PS Vita

You have **two ways** to load a translated game on your Vita:

#### Option 1 — Single Pre-Patched ISO (Simplest for One Language)
Best if you only plan to play in Spanish **or** Italian.

1. Rename your patched ISO (`toa-spa.iso` or `toa-ita.iso`) to `toa.iso` and copy it to `ux0:data/toa/toa.iso`. *(If you previously copied loose English `SLUS_213.86` or `TO7*.CVM` files into `ux0:data/toa/`, remove them so they don't shadow `toa.iso`.)*
2. *(Optional)* Drag and drop your patched `toa.iso` onto `scripts/convert_fmvs.bat` (or run `convert_fmvs.sh`) and copy the resulting `.mp4` files to `ux0:data/toa/movies/`.
3. Launch the game. The runtime automatically detects the Spanish or Italian `SLUS_213.86` inside `toa.iso`, activates the matching font/VWF hooks, and reads the modified ISO9660 layout at startup.

#### Option 2 — Side-by-Side Language Packs (Switch Between EN / ES / IT Without Swapping ISOs)
Best if you want to keep English as your base and switch to Spanish or Italian from the in-game overlay without replacing your base files.

1. Keep your clean US English files (`SLUS_213.86` + all 9 `TO7*.CVM`) in `ux0:data/toa/`.
2. Open your patched Spanish or Italian ISO (with 7-Zip, UltraISO, or similar) and extract the **8 modified files** into `ux0:data/toa/lang/es/` (for Spanish) or `ux0:data/toa/lang/it/` (for Italian):
   ```text
   ux0:data/toa/lang/es/   (or ux0:data/toa/lang/it/)
   ├── SLUS_213.86
   ├── TO7BTL.CVM
   ├── TO7EV.CVM
   ├── TO7FIELD.CVM
   ├── TO7MAP.CVM
   ├── TO7NPC.CVM
   ├── TO7ROOT.CVM
   └── TO7SE.CVM
   ```
   *(You do **not** need to copy `TO7BGM.CVM` or `TO7MOV.CVM` into `lang/<code>/` — the runtime automatically falls back to your root `ux0:data/toa/` copies, saving ~1.4 GB per language.)*
3. *(Optional localized FMVs)* Place subtitled `.mp4` cutscenes in `ux0:data/toa/movies/es/` or `ux0:data/toa/movies/it/`. Any cutscene not present there falls back to `ux0:data/toa/movies/`.
4. **Activating the language:**
   - If your Vita's system language is already Spanish or Italian (and no `ux0:data/toa/lang.cfg` exists), it loads automatically on first launch.
   - Otherwise, open the Overlay Menu (`SELECT + L`), press `Triangle` (or choose **Language** in the Cheats tab) until `ES` or `IT` is selected (saved to `ux0:data/toa/lang.cfg`), then **close and relaunch the game** so the translated `SLUS_213.86` and `.CVM` archives load at boot.

*(Advanced: You can also drop individual `.CVM` overrides into `ux0:data/toa/patch/` to override stock archives globally regardless of language.)*

---

## Installation

1. Copy `SLUS_213.86` + all 9 `TO7*.CVM` files (or a single `toa.iso`) to `ux0:data/toa/`, and transcoded `.mp4` movies to `ux0:data/toa/movies/`.
2. *(Optional)* Follow [Installing Spanish & Italian Translations](#installing-spanish--italian-translations) above if playing in Spanish or Italian.
3. Install the `.vpk` using **VitaShell**.
4. Launch **Tales of the Abyss** from the LiveArea. (If any required file is missing, an on-screen message will tell you what's needed.)

---

## Controls

| Action | PS Vita Input |
| :--- | :--- |
| Standard PS2 Buttons | D-Pad, Left/Right Sticks, Face Buttons, `L`/`R`, `START`, `SELECT` |
| `L2` / `R2` | Rear Touchpad (upper-left / upper-right) |
| **Open In-Game Overlay Menu** (Cheats, Sidequests, Devil Arms, Combat) | `SELECT + L` |
| **Cutscene Fast-Forward / Turbo** | Hold `SELECT + R` |

Inside the Overlay Menu:
- `L` / `R` — Switch between **Cheats**, **Sidequests**, **Devil Arms**, and **Combat** tabs
- `D-Pad Up/Down` — Navigate list
- `Square` — Cycle Sidequest filter (All / Todo / Act 1 / Act 2 / Act 3)
- `Triangle` — Cycle Overlay & Language Pack (`EN` / `ES` / `FR` / `DE` / `IT` / `PT`)
- `Cross` — Toggle option / check or uncheck sidequest
- `Circle` or `SELECT + L` — Close overlay

---

## Known Issues (Actively Being Worked On)

This is an active testing release — here's what we already know about and are actively fixing:

- **Battle 60 FPS (Work in Progress):** We are still actively working on pushing battle performance closer to a locked 60 FPS. Lighter battles run smoothly, while active 4-party fights (~43–48 FPS) and heavy multi-spell bursts still dip on stock clocks and are the main focus of upcoming optimization waves.
- **Minor visual / effect edge cases:** A few rare dungeon/field transparency and effect edge cases are still being tracked down and polished.
- **FMV conversion required:** Cutscenes must be pre-transcoded to Vita-compatible `.mp4` files using `scripts/convert_fmvs.bat` (Windows) or `scripts/convert_fmvs.sh` (Linux/macOS/WSL2); direct `.SFD` playback isn't supported.

---

## Reporting Issues

If you run into a visual glitch, audio issue, softlock, or crash during testing, please open a GitHub Issue with:
1. Where in the game it happened (area, battle, cutscene, or menu).
2. A screenshot if it's visual.
3. Your `ux0:data/toa/rc_log.txt` from the affected session.

---

## Repository Structure

- `hle/` — Custom PS Vita HLE runtime (GXM 3D/2D graphics, audio mixer, pad/touch input, memory card, FMV player, and Trackers overlay).
- `scripts/convert_fmvs.bat` — Windows drag-and-drop script to extract `.SFD` videos from user-supplied `TO7MOV.CVM` or `SLUS-21386` `.iso` and transcode them to Vita-compatible `.mp4`.
- `scripts/convert_fmvs.sh` — Linux/macOS/WSL2 script to extract `.SFD` videos from user-supplied `TO7MOV.CVM` and transcode them to Vita-compatible `.mp4`.

---

## Release History

- **v1.0.2 (Upcoming):** Full Spanish (`toa-spa`) & Italian (**BottegaPixel v1.1**) in-game ELF/font/VWF/text support with patching & setup guide, **Expanded AI Items (Life/Gels)**, **Party 1 HP (Restores on OFF)**, both **Reset Party to Lv.1** options (**Keep Stats** and **True Reset**), and Wave 38 battle performance gains (locked 60 FPS battles remain actively in progress).
- **v1.0.1:** Multi-language overlay (`EN`/`ES`/`FR`/`DE`/`IT`/`PT`) & fan-translation asset loader, **Cheats & QoL** tab with 8 save banks, Windows drag-and-drop `scripts/convert_fmvs.bat`, overworld/visual fixes, and audio + performance improvements.
- **v1.0:** Initial testing release — native `960x544` GXM port with multi-core offload, full audio + `SceAvPlayer` FMVs, full-speed 30 FPS towns/fields/dungeons/Overworld, zero-config extracted or single `toa.iso` loading, `SELECT + R` turbo, and the `SELECT + L` Overlay (Sidequests, Devil Arms, Combat / Smart AI / Arte Set B).

---

## Credits

- Port & testing by **YoGfsBf**, developed in collaboration with **Google Gemini**.
- Built with [VitaSDK](https://vitasdk.org/).
