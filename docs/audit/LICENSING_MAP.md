# FM Engine — Licensing & Provenance Map (Phase 0)

> **Not legal advice.** This document is an engineering inventory created to prepare FM Engine for formal legal review before commercial/proprietary release. **No `LICENSE`, `THIRD_PARTY_NOTICES.md`, or source header files have been modified in Phase 0.**

Full per-file classification CSV (359 files): [`data/licensing_inventory.csv`](data/licensing_inventory.csv).

## 1. Category Breakdown (359 `engine/` + `shared/` files)

| Category | Files | Recommended Handling |
|---|---:|---|
| `FM_ORIGINAL_PROPRIETARY_CANDIDATE` | **200** | Candidate for proprietary FM Engine commercial license header *(confirm original authorship per file)* |
| `GODOT_MIT_DERIVED` | **80** | Must retain Godot Engine MIT license notice + upstream path/commit attribution |
| `FM_ORIGINAL_WITH_GODOT_REF` | **37** | Mentions Godot (likely UX/API concept reference); verify no copied code before applying proprietary header |
| `FLAGGED_PROPRIETARY_CLAIM` | **22** | **P0 Review Required** — comment text says `"ported from"` proprietary engine (Unreal / Unity / Chaos / Wwise / FMOD) |
| `PERMISSIVE_OSS_PORT` | **13** | Record exact upstream license notice (`tinygltf`, `stb`, `miniaudio`, `glm`, `EnTT`, `ImGui`, etc.) |
| `CRAFT_DUAL_MIT_APACHE` | **7** | Dual MIT OR Apache-2.0 (`MaterialCraft` / `TextureCraft` bridges & ports; ArtCraft trademarks excluded) |

## 2. Critical Conflicts in Root License Files (P0)

1. **`LICENSE` internal contradiction (lines 1–33)**
   - Grants unrestricted standard **MIT License** (which explicitly permits commercial use, modification, and sublicensing) to the software, then adds a sentence restricting original FM Engine code to *"FM Engine Commercial License for commercial use, or MIT for non-commercial use"*.
   - **Required fix (after legal sign-off):** Separate repository-level proprietary license terms from third-party/Godot MIT sub-licenses using explicit directory/file manifests and SPDX headers (`LicenseRef-FM-Commercial` vs. `MIT` vs. `MIT OR Apache-2.0`).
2. **`THIRD_PARTY_NOTICES.md` overly broad closing sentence (line 92)**
   - Currently states: *"Users and developers are free to use, modify, and distribute FM Engine and its compiled standalone `.exe` binaries in accordance with these open-source terms."*
   - **Required fix:** Clarify that open-source terms apply **only** to listed third-party components and Godot/Craft-derived files, not to original proprietary FM Engine code.
3. **Incomplete Godot attribution list**
   - `LICENSE` enumerates **7** Godot-derived files, while **141** files mention Godot (**80** explicitly indicate ported/derived from Godot). All derived files must be listed with upstream paths/commits.

## 3. All 22 Flagged `"ported from"` Proprietary-Engine Claims

Each file below must be audited by the author to confirm whether it is **(a)** an independent clean-room implementation inspired only by public documentation (reword comment accurately and keep clean ownership) or **(b)** derived from proprietary source (must be replaced/rewritten):

| File | Mentioned References |
|---|---|
| `engine/asset/AssetLoader.h` | Godot; Unreal; Unity |
| `engine/audio/AudioOcclusionSystem.h` | Unreal; FMOD; Wwise |
| `engine/audio/MusicSystem.h` | Godot; Unity; FMOD |
| `engine/core/DebugConsole.h` | Godot; Unreal; Unity |
| `engine/core/DedicatedServer.h` | Unreal; Unity; Source engine |
| `engine/core/Localization.h` | Godot; Unreal; Unity |
| `engine/core/MemoryProfiler.h` | Godot; Unreal; Unity |
| `engine/core/ReplicationGraph.h` | Unreal; Unity; Mirror |
| `engine/core/SceneManagerSystem.h` | Godot; Unreal; Unity |
| `engine/core/UndoRedoSystem.h` | Godot; Unreal |
| `engine/debug/DebugVisualizer.h` | Godot; Unreal; Unity |
| `engine/ecs/EntitySerialization.h` | Godot; Unreal; Unity |
| `engine/material/MaterialInstance.h` | Godot; Unreal; Unity |
| `engine/physics/ChaosPhysics.h` | Godot; Unreal; Bullet; Chaos |
| `engine/physics/RagdollDestruction.h` | Godot; Unreal; Bullet; Chaos |
| `engine/physics/SceneQuery.h` | Godot; Unreal; Bullet |
| `engine/rendering/AdvancedParticleSystem.h` | Godot; Unreal; Unity |
| `engine/rendering/Upscaling.h` | Unreal; Unity; FidelityFX; DLSS |
| `engine/rendering/VirtualShadowMap.h` | Unreal; Unity |
| `engine/scripting/ScriptVM.h` | Godot; Unreal; Lua |
| `engine/ui/UICanvas.h` | Godot; Unreal; Unity |
| `engine/world/WorldPartition.h` | Godot; Unreal; Unity |

## 4. Recommended Header Manifest Structure (Post-Approval)

| Ownership Zone | License Header | Notice Requirement |
|---|---|---|
| Original FM Engine core/tools/UI | Proprietary (`LicenseRef-FM-Commercial`) | Copyright © FM Engine owner |
| Godot-derived modules | `SPDX-License-Identifier: MIT` | Retain Godot Engine copyright + upstream path/commit |
| MaterialCraft / TextureCraft bridges | `SPDX-License-Identifier: MIT OR Apache-2.0` | Retain ArtCraft `LICENSE*`, `NOTICE`, `ATTRIBUTION.md`; no trademarks |
| Third-party vendored headers/libs | Original upstream license (`BSD-3-Clause`, `MIT`, `Apache-2.0`, `OFL-1.1`) | Pin exact commit SHA / version in `THIRD_PARTY_NOTICES.md` |
