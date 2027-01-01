# Tales of the Abyss — PS Vita Port (Testing Release)

A native PS Vita static recompilation port of **Tales of the Abyss** (US PS2, `SLUS-21386`), built with VitaSDK and a custom PS2 HLE/GXM graphics, audio, and input runtime.

> **Status:** Active testing release. Battles run at ~60 FPS and towns, fields, dungeons, and the Overworld run at full-speed 30 FPS on stock PS Vita clocks (`444/222/222/166 MHz`) at native `960x544`.

> **Disclaimer:** **No copyrighted game files, BIOS files, or PS2 assets are included in this repository.** You must supply your own legally dumped North American PS2 copy of *Tales of the Abyss* (`SLUS-21386`).

---

## Features

- **Native 960x544 rendering** via custom GXM backend with multi-core skinning/geometry offload.
- **Performance:** ~53–60 FPS in battles; 30 FPS at 100% native movement speed in towns, fields, dungeons, and the Overworld.
- **Full Audio & FMVs:** Streaming BGM/voices, SFX, MIDI playback, and hardware-accelerated H.264/AAC FMVs via `SceAvPlayer`.
- **In-Game Overlay Menu (`SELECT + L`):**
  - **Cheats & QoL:** Optional gameplay toggles, save banks (`ux0:data/toa/cheats.dat`), and quality-of-life options.
  - **Sidequest Tracker:** Chronological tracker for 36 missable sidequests (auto-syncs progress from RAM and saves manual checkmarks to `ux0:data/toa/sidequests.dat`).
  - **Devil Arms (Catalyst Weapons) Tracker:** Live stat and kill-count tracker for all Catalyst Weapons.
  - **Combat:** Smart AI modes, Arte Set B (`L2`/`R2` second shortcut set), and combat QoL settings (`ux0:data/toa/combat.dat`).

- **Multi-Language & Fan-Translation Support:**
  - **6 built-in Trackers Overlay languages** (`EN`, `ES`, `FR`, `DE`, `IT`, `PT`) — auto-detected from your PS Vita system language, with an in-overlay language toggle (`SELECT + L`).
  - **4 ways to load fan translations / localized assets** (see [Language Packs & Fan Translations](#language-packs--fan-translations) below).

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

## Language Packs & Fan Translations

The Trackers Overlay (`SELECT + L`) includes **6 built-in languages** (`en`, `es`, `fr`, `de`, `it`, `pt`), auto-detected from your Vita's system language. For fan-translated game text, voices, or localized FMVs, all 4 override methods are supported:

1. **Per-language `.CVM` overrides:** Place translated `.CVM` files in `ux0:data/toa/lang/<code>/` (e.g., `ux0:data/toa/lang/es/TO7EV.CVM`). Automatically selected when your active language matches `<code>`.
2. **Global patch overrides:** Place translated `.CVM` files in `ux0:data/toa/patch/` (e.g., `ux0:data/toa/patch/TO7EV.CVM`) to override stock archives regardless of system language.
3. **Pre-patched ISO (`toa.iso`):** Drop a fan-translated `toa.iso` into `ux0:data/toa/toa.iso` — the runtime syncs modified ISO9660 LSNs and file sizes live at startup.
4. **Localized FMV cutscenes:** Place subtitled/dubbed cutscenes in `ux0:data/toa/movies/<code>/<STEM>.mp4` (e.g., `ux0:data/toa/movies/es/AS_001.mp4`); the player falls back to `ux0:data/toa/movies/<STEM>.mp4` if a localized clip isn't present.

---

## Installation

1. Copy `SLUS_213.86` + all 9 `TO7*.CVM` files (or a single `toa.iso`) to `ux0:data/toa/`, and transcoded `.mp4` movies to `ux0:data/toa/movies/`.
2. Install the `.vpk` using **VitaShell**.
3. Launch **Tales of the Abyss** from the LiveArea. (If any required file is missing, an on-screen message will tell you what's needed.)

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
- `Cross` — Check/uncheck sidequest
- `Circle` or `SELECT + L` — Close overlay

---

## Known Issues (Actively Being Worked On)

This is an active testing release — here's what we already know about and are actively fixing:

- **4-party battle performance:** Heavy 4-character boss battles with complex spell effects (e.g., Nebilim) can dip into the ~38–45 FPS range on stock clocks; standard battles run ~53–60 FPS.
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

## Credits

- Port & testing by **YoGfsBf**, developed in collaboration with **Google Gemini**.
- Built with [VitaSDK](https://vitasdk.org/).
