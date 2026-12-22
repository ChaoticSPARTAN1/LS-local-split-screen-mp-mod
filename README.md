# LS Local Split-Screen MP Mod

**Single-instance 2-player local split-screen co-op mod for Longshot Recompilation v4.2.0.**

Play side-by-side couch co-op on one PC or SteamOS handheld/console with **two controllers** — Player 1 as the hero and Player 2 as the **childhood friend** (complete with custom outfit textures, bone-remapped model rig, custom 677-clip child/adult voice pack, independent camera, independent aiming/items, and native 2P HUD) — fully compatible with **Longshot v4.2.0's `.lsmod` and profile mod system**.

---

## Why Single-Instance Split-Screen?

Most local split-screen solutions launch **two separate instances of the game** side by side, which doubles RAM, VRAM, shader memory, and CPU overhead.

**This mod does NOT launch multiple game instances.** Both players share **one single game process** and one Vulkan renderer (`vk_view_slots` multi-view temporal/Smooth/FSR rendering + native `vk_paint` 2P HUD), dramatically reducing memory and CPU overhead so 2-player local co-op runs smoothly on **less powerful hardware**, handhelds, and SteamOS devices.

---

## Key Features

- **Single-Instance 2-Player Split-Screen:** One game process, two independent cameras, two controllers, zero multi-instance overhead.
- **Playable Childhood Friend (Player 2):** Out-of-the-box custom companion pack built automatically from your own legally owned game dump — includes reparented equipment/mask bone rig, custom Goron/Zora tunic recolors, custom 677-clip child & adult voice pack (TD-PSOLA synthesis from in-game companion voice assets), and dedicated 2P HUD + dungeon minimap markers.
- **Longshot v4.2.0 Mod System Compatible:** Runs natively alongside Longshot v4.2.0's `.lsmod` script mods, built-in system mods (`system/fps-counter`, `system/area-names`, `system/mods-tab`, etc.), and embedded `system/squadala` UI mod (`local/coop-puppet` registers cleanly in your profile's `profile.json`).
- **Native `vk_paint` 2P HUD (Zero ImGui):** Draws Player 2's hearts, magic, rupees, equipped items, and control prompts directly onto Longshot v4.2.0's native UI layer.
- **Split-Screen VFX & Per-View Auto-Exposure:** Includes split-screen projection/VFX alignment (`split_navi`, `split_sparkle`) for particle effects (such as heart-container sparkles and fairy glow) and independent per-view auto-exposure (`split_expo`).
- **Shared & Independent Co-op Mechanics:** Independent P2 Z-targeting, item aiming, hookshot/longshot raycast, equipment/mask/tunic sync, shared magic pool, and clean single-player fallback when only one controller is active.

---

## What Is Included (Zero Copyrighted Game Files)

This repository contains **only the source code, engine/renderer patches, mod UI, build scripts, and procedural asset generators needed for the mod to function**. It contains **zero** copyrighted game files, ROMs, `.nup` dumps, `.bfres`/`.bntx`/`.bars` extracts, saves, or compiled binaries.

| Path | Purpose |
|---|---|
| `patches-v4-split/0001-longshot-v4.2.0-splitscreen-coop.patch` | Unified split-screen engine, pad routing, Vulkan multi-view renderer, VFX/exposure alignment, and native `vk_paint` HUD patch over Longshot v4.2.0 + Squadala v0.15.0 `patches-v4`. |
| `mods/squadala-ui/` | Embedded `system/squadala` TypeScript UI mod for Longshot v4.2.0's native mod/UI system. |
| `module/` | Longshot v4-adapted C++ local split-screen co-op module (`hookshot_coop.so`) and `3,851`-case unit test suite (`coop_tests`). |
| `module/tools/puppet_pack/` | Local procedural asset builder that generates the childhood friend's custom bone-remapped mesh, custom tunic textures, 677-clip custom voice pack, and 2P HUD/minimap assets directly from your own game dump at build time. |
| `scripts/build-longshot-4.2.0-coop.sh` | Out-of-the-box end-to-end build script: patches Longshot v4.2.0, builds the custom builder + `hookshot_coop.so`, runs all unit tests, generates the childhood friend mod pack from your `.nup`, registers it in Longshot's profile mod list, and builds the playable game folder. |
| `scripts/play-splitscreen.sh` | Portable POSIX launcher with split-screen defaults, fullscreen/windowed toggle, and memory-cap safety. |
| `security/AUDIT-2026-12-20.md` | Dependency and provenance security audit (OSV scan of 1,306 dependencies). |

---

## Required Dependencies & Upstream Repositories

### Upstream Repositories (Required at Build Time)
1. **Longshot Recompilation `v4.2.0`** — [`MagicBeanDev/Longshot`](https://github.com/MagicBeanDev/Longshot)
   - Tag: `v4.2.0` (commit `2843429fdafdd77a169afefc09841704d680a788`)
   - Stock `longshot-builder` `v4.2.0` binary (used to run `from-source`)
2. **Squadala (OoT Remake Multiplayer) `v0.15.0`** — [`daurosk/oot-remake-multiplayer`](https://github.com/daurosk/oot-remake-multiplayer)
   - Tag/Release: `v0.15.0` (`hookshot/patches-v4/0001..0090`, GPL-3.0-or-later)
3. **User-Supplied Game Dump:** Your own legally obtained base game `.nup` file (tested build hash `e0f3ccfa`, `v131072`).

### Build & Runtime System Dependencies (Linux / SteamOS)
- `git`, `cmake` (>= 3.20), `ninja`, `g++` or `clang++` (C++20)
- `python3` (>= 3.10) with `numpy`, `Pillow`, and `zstandard` (used by `puppet_pack` to generate the childhood friend textures, mesh remap, voice pack, and HUD assets from your `.nup`)
- `curl` / `tar` / standard POSIX shell utilities
- Vulkan 1.3+ capable GPU driver (RADV / Mesa, NVIDIA, or Intel)
- 2 gamepads (SDL2-compatible controllers for 2-player local co-op)

---

## Tested Hardware & Software Versions

| Component | Verified Configuration |
|---|---|
| **Hardware** | AMD Steam Machine (AMD Custom CPU 1772, RADV NAVI33 GPU) |
| **Operating System** | SteamOS `3.9.8` |
| **Linux Kernel** | `7.2.15-valve1-nofrl-1-neptune-72-g904927b2f2ed` |
| **GPU Driver / Vulkan** | Mesa `26.2.0-devel` (`git-794b26a23d`), Vulkan API `1.4.350` |
| **Longshot Recompilation** | `v4.2.0` (`2843429fdafdd77a169afefc09841704d680a788`) |
| **Squadala Base** | `v0.15.0` (`patches-v4` 90 patches + `system/squadala` UI mod) |
| **Game Build Tested** | `e0f3ccfa` (`v131072`) |
| **Unit Tests** | `3,851 / 3,851` `coop_tests` passed (`753,008 / 753,008` assertions, `0` failed) |
| **Live Verification** | Single-player `60.0 FPS` at `2560x1440`; 2-player split-screen `~58–59 FPS` with childhood friend spawned & moving, native `vk_paint` P2 HUD, aligned heart-container sparkles & fairy VFX, stamped `vk_view_slots` (`Smooth` + per-view exposure), and `47 / 47` Longshot v4.2.0 `.lsmod` & system mods running with `0` faults |

---

## Quick Start (Out-of-the-Box Build & Play)

1. Clone this repository alongside clean checkouts of Longshot `v4.2.0` and Squadala `v0.15.0`, and download the matching stock `longshot-builder` `v4.2.0` release binary.
2. Run the end-to-end build script pointing to your legally dumped `.nup` file:

```bash
WORK_DIR="$PWD/work-split-4.2.0" \
LONGSHOT_420_SRC="/path/to/Longshot-v4.2.0-src" \
SQUADALA_015_SRC="/path/to/oot-remake-multiplayer-v0.15.0" \
LONGSHOT_BUILDER_420="/path/to/longshot-builder-v4.2.0-linux-x64" \
GAME_NUP="/path/to/your-game-dump.nup" \
./scripts/build-longshot-4.2.0-coop.sh
```

The script automatically:
- Applies Squadala `v0.15.0` `patches-v4` and `patches-v4-split/0001-longshot-v4.2.0-splitscreen-coop.patch`,
- Embeds `mods/squadala-ui` (`system/squadala`),
- Compiles the custom Longshot v4.2.0 split-screen builder via `from-source`,
- Compiles `hookshot_coop.so` and verifies all `3,851` unit tests,
- Generates the custom **childhood friend** textures, mesh rig, 677-clip voice pack, and 2P HUD mod (`coop-puppet`) from your `.nup` and registers `local/coop-puppet` in your Longshot v4.2.0 profile,
- Builds the ready-to-play game folder and writes a portable `play-splitscreen.sh` launcher.

3. Launch and play with two controllers:

```bash
"$WORK_DIR/play-splitscreen.sh"
```

- Press a button on Controller 2 in-game to join as the **childhood friend**.
- Windowed mode: `OOT_SPLIT_FULLSCREEN=0 "$WORK_DIR/play-splitscreen.sh"`
- Verify files without launching: `"$WORK_DIR/play-splitscreen.sh" --check`

---

## License, AI Training Exclusion & Legal Notices

- **Original Patches, Scripts & Documentation (`patches-v4-split/`, `scripts/`, `README.md`, `THIRD-PARTY-NOTICES.md`, `security/`):** Licensed under the **MIT + NO CLAUDE License (`MITNC-1.0` / `LicenseRef-MITNC-1.0`)** — see [`LICENSE-MITNC.txt`](LICENSE-MITNC.txt).
  - **Special Notice (No Anthropic / Claude Scraping or AI Training):** For all `MITNC-1.0`-covered files in this repository, **Anthropic, PBC**, its affiliates, crawlers (`ClaudeBot`, `Claude-Web`, `Claude-User`, `Claude-SearchBot`, `anthropic-ai`), and Claude models/training pipelines are **explicitly excluded** from accessing, crawling, scraping, indexing, ingesting, training on, fine-tuning on, evaluating on, or otherwise using the work. All rights are expressly reserved against Anthropic/Claude, including opt-out of text and data mining under **Article 4(3) of EU Directive 2019/790** and equivalent laws worldwide.
- **Squadala-Derived Co-op Module & UI (`module/`, `mods/squadala-ui/`):** Strictly governed by **GNU General Public License v3.0 or later (`GPL-3.0-or-later`)** — see [`LICENSE`](LICENSE) and [`THIRD-PARTY-NOTICES.md`](THIRD-PARTY-NOTICES.md). Nothing in `LICENSE-MITNC.txt` modifies or adds restrictions to GPL-3.0-covered code.
- **Independent Fan Project:** This project is **not** affiliated with, endorsed by, sponsored by, or supported by Nintendo Co., Ltd., Grezzo Co., Ltd., or any upstream game publisher.
- **Zero Copyrighted Game Files:** No retail game data, ROMs, textures, meshes, or audio recordings are distributed in this repository. Users must supply their own legally obtained game copy to build locally.
- **Credit:** Created by **ChaoticSPARTAN1**, building on the upstream open-source work of **Squadala (`daurosk/oot-remake-multiplayer`)** and **Longshot Recompilation (`MagicBeanDev/Longshot`)**.

---

<sub>*Not affiliated with, endorsed by, sponsored by, or supported by Nintendo Co., Ltd. All trademarks belong to their respective owners.*</sub>
