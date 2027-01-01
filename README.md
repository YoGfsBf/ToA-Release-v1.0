# Tales of the Abyss — PS Vita Port (Testing Release)

A native PS Vita static recompilation port of **Tales of the Abyss** (US PS2, `SLUS-21386`), built with VitaSDK and a custom PS2 HLE/GXM graphics, audio, and input runtime.

> **Status:** Active testing release. Battles run at ~60 FPS and towns, fields, dungeons, and the Overworld run at full-speed 30 FPS on stock PS Vita clocks (`444/222/222/166 MHz`) at native `960x544`.

> **Disclaimer:** **No copyrighted game files, BIOS files, or PS2 assets are included in this repository.** You must supply your own legally dumped North American PS2 copy of *Tales of the Abyss* (`SLUS-21386`).

---

## Features

- **Native 960x544 rendering** via custom GXM backend with multi-core skinning/geometry offload.
- **Performance:** ~53–60 FPS in battles; 30 FPS at 100% native movement speed in towns, fields, dungeons, and the Overworld.
- **Full Audio & FMVs:** Streaming BGM/voices, SFX, MIDI playback, and hardware-accelerated H.264/AAC FMVs via `SceAvPlayer`.
- **In-Game Trackers Overlay (`SELECT + L`):**
  - **Sidequest Tracker:** Chronological tracker for 36 missable sidequests (auto-syncs progress from RAM and saves manual checkmarks to `ux0:data/toa/sidequests.dat`).
  - **Devil Arms (Catalyst Weapons) Tracker:** Live stat and kill-count tracker for all Catalyst Weapons.
  - *(No cheat menus or gameplay-altering overrides are enabled in release builds.)*

---

## Required Game Files (User-Supplied)

Extract the following `.CVM` archives from your US PS2 `SLUS-21386` ISO and copy them to `ux0:data/toa/` on your PS Vita:

```text
ux0:data/toa/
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

### Converting FMV Cutscenes

The Vita plays cutscenes natively via `SceAvPlayer` using H.264/AAC `.mp4` files transcoded from your `TO7MOV.CVM`. On Linux/WSL2/macOS with `python3` and `ffmpeg` installed:

```bash
bash scripts/convert_fmvs.sh /path/to/TO7MOV.CVM ./movies
```

Then copy the generated `movies/*.mp4` files to `ux0:data/toa/movies/` on your Vita (or pass `--upload` with `VITA_IP=<your-vita-ip>` to push over VitaShell FTP).

---

## Installation

1. Copy all required `.CVM` files to `ux0:data/toa/` and transcoded `.mp4` movies to `ux0:data/toa/movies/`.
2. Install the `.vpk` using **VitaShell**.
3. Launch **Tales of the Abyss** from the LiveArea.

---

## Controls

| Action | PS Vita Input |
| :--- | :--- |
| Standard PS2 Buttons | D-Pad, Left/Right Sticks, Face Buttons, `L`/`R`, `START`, `SELECT` |
| `L2` / `R2` | Rear Touchpad (upper-left / upper-right) |
| **Open Trackers Overlay** (Sidequests & Devil Arms) | `SELECT + L` |
| **Cutscene Fast-Forward / Turbo** | Hold `SELECT + R` |

Inside the Trackers Overlay:
- `L` / `R` — Switch between **Sidequests** and **Devil Arms** tabs
- `D-Pad Up/Down` — Navigate list
- `Square` — Cycle Sidequest filter (All / Todo / Act 1 / Act 2 / Act 3)
- `Cross` — Check/uncheck sidequest
- `Circle` or `SELECT + L` — Close overlay

---

## Reporting Issues

If you run into a visual glitch, audio issue, softlock, or crash during testing, please open a GitHub Issue with:
1. Where in the game it happened (area, battle, cutscene, or menu).
2. A screenshot if it's visual.
3. Your `ux0:data/toa/rc_log.txt` from the affected session.

---

## Repository Structure

- `hle/` — Custom PS Vita HLE runtime (GXM 3D/2D graphics, audio mixer, pad/touch input, memory card, FMV player, and Trackers overlay).
- `scripts/convert_fmvs.sh` — Extracts `.SFD` videos from user-supplied `TO7MOV.CVM` and transcodes them to Vita-compatible `.mp4`.

---

## Credits

- Port & testing by **YoGfsBf**, developed in collaboration with **Google Gemini**.
- Built with [VitaSDK](https://vitasdk.org/).
