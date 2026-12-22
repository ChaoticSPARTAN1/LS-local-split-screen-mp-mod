# Third-Party Notices & Legal Attribution

## Independent Non-Commercial Mod — Zero Copyrighted Game Assets
This repository (**LS Local Split-Screen MP Mod**, by **ChaoticSPARTAN1**) contains only source code, unified patches, UI scripts, build scripts, and local procedural asset-generation tools.

- It contains **zero** copyrighted retail game assets, `.nup` dumps, RomFS extracts, `.bfres` models, `.bntx` textures, `.bars` audio archives, voice recordings, save files, or compiled game binaries.
- Users must supply their own legally obtained game dump locally at build time.
- All trademarks, character names, and game titles belong to their respective owners. This project is an independent community mod and is not affiliated with, endorsed by, or sponsored by any game publisher.

## Upstream Open-Source Projects & Licenses

### 1. Squadala (`oot-remake-multiplayer`)
- **Upstream Repository:** https://github.com/daurosk/oot-remake-multiplayer
- **Version Referenced:** `v0.15.0`
- **License:** GNU General Public License v3.0 or later (`GPL-3.0-or-later`)
- **Usage:** `module/` and `mods/squadala-ui/` extend and adapt Squadala's co-op module, puppet pack builder, and Longshot v4 UI system mod with local single-instance split-screen support. In strict compliance with GPL-3.0-or-later (including Section 7), `module/` and `mods/squadala-ui/` remain governed solely by [`LICENSE`](LICENSE) (`GPL-3.0-or-later`) with no additional restrictions. ChaoticSPARTAN1's separate original files (`patches-v4-split/`, `scripts/`, `README.md`, `THIRD-PARTY-NOTICES.md`, `security/`) are licensed under [`LICENSE-MITNC.txt`](LICENSE-MITNC.txt) (`MITNC-1.0`).

### 2. Longshot Recompilation
- **Upstream Repository:** https://github.com/MagicBeanDev/Longshot
- **Version Referenced:** `v4.2.0` (commit `2843429fdafdd77a169afefc09841704d680a788`)
- **Usage:** `patches-v4-split/0001-longshot-v4.2.0-splitscreen-coop.patch` is distributed as an auditable unified patch applied locally to the user's own checkout of Longshot v4.2.0 (after Squadala `patches-v4`). Longshot source code and release binaries are not redistributed in this repository and remain subject to their upstream license.

### 3. Build & Runtime Python/System Dependencies (Installed Separately by User)
- **NumPy** (BSD-3-Clause), **Pillow** (MIT-CMU), **python-zstandard** (BSD-3-Clause)
- **CMake**, **Ninja**, **GCC/Clang**, **SDL2**, **Vulkan** — installed separately by the user under their respective licenses.
