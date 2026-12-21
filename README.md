<div align="center">
  <img src="./assets/logo.png" width="140" alt="ArgonClient Logo" />
  <h1>ArgonClient</h1>
  <p>Custom Windows x64 DDNet client built on DDNet 20.1 / TClient 10.9.0 / BestClient 3.0 with physics protection, combat assists, bundled <code>ddnet-ai</code> bots, TAS tools, and EN/RU UI switching.</p>
  <p>
    <a href="https://github.com/HOKOKRTET/ArgonClient/releases/tag/v1.1.0">Download v1.1.0 (<code>ArgonClient.zip</code>)</a>
  </p>
</div>

---

## Download & Quick Start

1. Download **`ArgonClient.zip`** from [**Releases**](https://github.com/HOKOKRTET/ArgonClient/releases/tag/v1.1.0).
2. Extract the archive anywhere and run `ArgonClient.exe`.
3. **Optional (AI bots):** install **Node.js 24+**. The release archive already bundles `ddnet-ai/` with `node_modules/`, so no `npm install` is required.

On launch, `ArgonClient` automatically looks for the bundled bot bridge at:
1. `<exeDir>\ddnet-ai\src\bot\ipcBridge.ts`
2. `<exeDir>\..\ddnet-ai\src\bot\ipcBridge.ts`

---

## Language Support (EN / RU)

The **Argon** settings tab automatically follows the client language (`cl_languagefile`):
- **English** for English and all other non-Cyrillic language files (tab names, card titles, subtitles, and tooltips).
- **Russian** when `russian`, `ukrainian`, or `belarusian` is selected.

---

## Argon Settings Tabs

Open **Settings → Argon** (supports `Ctrl+F` search). There are 6 tabs:

### 1. Protection
- **Auto Unfreeze & Aled (Physics Protection)** — Master Auto Unfreeze, Self Auto Unfreeze (laser ricochet prediction), Auto Aled, Avoid Freeze Protection (edge braking + hook-pull compensation), Ignore Freeze Near Start, Unfreeze Prediction Ticks, Auto Unfreeze Friends, dedicated hold keys.
- **Dummy & Team Assists** — Dummy Unfreeze Assist, Main Tee Assists Dummy, Dummy Walk & Jump Assist, Dummy Hook Save, Dummy Auto Reset.
- **Hazard Protection & Precision Steps** — Kill on Freeze (with delay), Safe Walk, Quick Stop (with Ground Only), Pixel Walk (configurable speed), Auto Jump Save.
- **Rocketgun Save** — Auto Rocketgun Save for Self and Dummy with dedicated keys.

### 2. Combat
- **Master Aimbot & Target Tracking** — Master Aimbot, Global Silent Aim, Wall Check (line-of-sight), Ignore Friends / War prioritize, FOV controls.
- **Combat Movement & Hook Controls** — Ghost Move, Hook Aimbot, and related movement/hook assists.
- **Weapon Aimbot Configuration** — per-weapon aimbot settings.
- **Blocker Bot & Bodyguard Defense** — bundled `ddnet-ai` bots for **Main**, **Dummy**, and **3rd Bot** (UDP) with 5 modes:
  - `0` — Guard / Bodyguard
  - `1` — Full Map Fight
  - `2` — Left WB
  - `3` — Right WB
  - `4` — Auto WB
  - Engine toggle: **Stable** (standard DDNet-AI search) vs **Experimental** (extra freeze-edge search), shared across main and dummy; plus Finish Block Target, Strong 1v1, Auto Respawn, and Bodyguard controls.
- **Block PvP Assist (Copy Love Box)** — Edge Guard Assist, DDNet-AI 2-tick Freeze Shield for manual movement, and related PvP helpers.

### 3. Visuals
- Player Prediction
- Module List & Tactical Overlays
- Tee Glow & Cosmetic Accessories
- Weapon Trajectory & Projectiles
- Bullet Lines & HUD Tracers
- Rainbow Tee & Chroma Visuals
- Minecraft & CS Cheat Visuals
- Extended Cyber Visuals & HUD

### 4. Automation
- Dummy Fly & Autopilot Systems
- Special Movement & Autopilots
- Multi-Dummy Profiles (1–4 Dummies)
- Chat Automation & Emotes
- Anti-AFK & Voting Automation

### 5. TAS (`argon_tas`)
- Recording & Playback
- Part System
- Manual Step & Timing
- Auto Rewind, Forward & Pause
- Path & HUD Visuals
- Hotkeys & Records Manager
- Optimize & Fake Aim
- God Mode

### 6. Info
- ArgonClient Author & Developer card
- Discord Rich Presence (RPC)
- Unified War & Teams System

---

## In-Game Chat Commands

Prefix commands with `!`, `/`, or `.`:

| Command | Action |
|---|---|
| `!wb left` / `!lwb` | Set DDNet-AI mode to **Left WB** (`2`) |
| `!wb right` / `!rwb` | Set DDNet-AI mode to **Right WB** (`3`) |
| `!wb auto` | Set DDNet-AI mode to **Auto WB** (`4`) |
| `!wb off` / `!wb map` / `!wb all` / `!roam` / `!fullmap` | Set DDNet-AI mode to **Full Map Fight** (`1`) |
| `!guard` / `!bodyguard` | Set DDNet-AI mode to **Bodyguard** (`0`) |
| `!ai [main\|dummy\|3\|bot3] <cmd>` | Send a command to the active `ddnet-ai` bot slot(s) (defaults to `where`) |

Common `ddnet-ai` subcommands: `where`, `stats`, `mode <fight|passive|hold>`, `target <name>`, `goto ...`, `stop`, `wb ...`, `war` / `friend` / `ignore` / `clanWar` / `clanFriend`, `help`.

---

## Screenshots

<div align="center">
  <img src="./assets/menu.png" width="100%" alt="ArgonClient Menu" />
</div>

---

## What's New in v1.1.0

- Fixed `ddnet-ai` combat & freeze-edge regression (restored `sealedHandsOff = 0`, removed aggressive post-planner hook/hammer override near sealed tees, reverted planner freeze checks while keeping multi-partner 3-bot teamwork).
- Portable `ddnet-ai/` discovery relative to `ArgonClient.exe` and bundled `ddnet-ai/` + `node_modules/` in `ArgonClient.zip`.
- Automatic EN / RU UI switching inside the **Argon** settings tab.
- Cleaned `!wb` notification strings (English-only labels).

---

## Build from Source

Requires standard DDNet build dependencies (CMake, MSVC on Windows, etc.). The client target is `game-client` (outputs `ArgonClient.exe`).

```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release --target game-client
```

For AI bot support when running a source build, keep the repository's `ddnet-ai/` directory next to the executable (or one directory above it), install dependencies inside `ddnet-ai/` if needed, and make sure **Node.js 24+** is on `PATH`.
