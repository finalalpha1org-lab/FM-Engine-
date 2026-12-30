# Audit references: versions, commits, licences

Collected 2026-12-25 from the GitHub REST API (`repos/<r>`, `repos/<r>/releases/latest`,
`repos/<r>/commits/<tag>`, the licence file of each repository) and from the official
Unity and Unreal documentation sites. "Commit" is the commit the release tag
pointed to on that date (12-character prefix).

**How these references may be used.**

- Open-source code is a design and behaviour reference. Vendoring or porting it
  is allowed only under its licence, with attribution recorded in
  `THIRD_PARTY_NOTICES.md` (proposed in the roadmap, phase 0).
- Unity and Unreal are proprietary. Only their public documentation is used,
  and only for concepts and terminology.
- No Unity or Unreal source code, and no copyrighted documentation text, may
  enter this repository.

## Open-source engines (architecture benchmarks)

| Project | Release | Commit | Licence | Used for |
|---|---|---|---|---|
| [Godot](https://github.com/godotengine/godot) | 4.8-stable (2026-12-10) | `6b1d9928daae` | MIT | FM's primary porting source; working checkout used so far: `1d0a6fe` (master, 2026-12-22). Layout: `core/ servers/ scene/ modules/ drivers/ platform/ editor/ main/` |
| [Bevy](https://github.com/bevyengine/bevy) | v0.20.1 (2026-10-28) | `a0577b5c6a7b` | Apache-2.0 / MIT | Crate-per-subsystem modularity (about 60 `crates/bevy_*`), ECS-first scheduling, render extract phase |
| [O3DE](https://github.com/o3de/o3de) | 2610.0 (2026-11-20) | `b6122815be0e` | Apache-2.0 or MIT (choice) | `Code/Framework` (AzCore, AzFramework, AzNetworking, AzToolsFramework) plus optional **Gems** for features (Atom, PhysX, MiniAudio, RecastNavigation, Multiplayer…) |
| [Filament](https://github.com/google/filament) | v1.82.0 (2026-12-14) | `7784a775b8cc` | Apache-2.0 | PBR reference, material system, backends |
| [bgfx](https://github.com/bkaradzic/bgfx) | (no releases; master) | n/a | BSD-2-Clause | Cross-API renderer abstraction |
| [Diligent Engine](https://github.com/DiligentGraphics/DiligentEngine) | v2.5.6 (2024-09-02) | n/a | Apache-2.0 | Modern RHI design (D3D12/Vulkan/Metal/WebGPU) |

## Focused libraries (candidates to depend on, by domain)

| Domain | Project | Release | Commit | Licence |
|---|---|---|---|---|
| Platform / window / input / gamepad | [SDL3](https://github.com/libsdl-org/SDL) | release-3.4.22 (2026-12-01) | `4efb4a0d95e8` | Zlib |
| 3D physics | [Jolt Physics](https://github.com/jrouwe/JoltPhysics) | v5.7.0 (2026-11-14) | `cf16769bb0ed` | MIT |
| 2D physics | [Box2D](https://github.com/erincatto/box2d) | v3.2.0 (2026-10-19) | `178495ba3569` | MIT |
| 3D physics (legacy) | [Bullet3](https://github.com/bulletphysics/bullet3) | 3.25 (2022-04-24) | n/a | Zlib (except Extras) |
| Audio device + decoding | [miniaudio](https://github.com/mackron/miniaudio) | 0.11.26 (2026-10-31) | `877ea4a7c260` | Public domain or MIT-0 (choice) |
| glTF | [cgltf](https://github.com/jkuhlmann/cgltf) | v1.15 (2025-02-09) | `360db1a95480` | MIT |
| glTF (fast, C++17) | [fastgltf](https://github.com/spnda/fastgltf) | v1.0.3 (2026-12-20) | `9a4233aec7d4` | MIT |
| glTF (current FM reference) | [tinygltf](https://github.com/syoyo/tinygltf) | v3.1.0 (2026-11-07) | n/a | MIT |
| FBX | [ufbx](https://github.com/ufbx/ufbx) | (no releases) | n/a | MIT or public domain |
| Images | [stb](https://github.com/nothings/stb) | (no releases) | n/a | MIT or public domain |
| GPU textures | [KTX-Software](https://github.com/KhronosGroup/KTX-Software) | v4.4.2 (2025-10-04) | `4d6fc70eaf62` | Apache-2.0 |
| GPU textures | [basis_universal](https://github.com/BinomialLLC/basis_universal) | v2_50_final_snapshot (2026-12-22) | n/a | Apache-2.0 |
| Mesh processing / LOD | [meshoptimizer](https://github.com/zeux/meshoptimizer) | v1.3 (2026-09-25) | `9e1f07b159d3` | MIT |
| ECS | [EnTT](https://github.com/skypjack/entt) | v4.0.0 (2026-07-23) | `85c6bba01404` | MIT |
| ECS | [flecs](https://github.com/SanderMertens/flecs) | v4.2.0 (2026-11-04) | `6566d4b7bdc5` | MIT |
| Navigation | [Recast/Detour](https://github.com/recastnavigation/recastnavigation) | v1.6.0 (2023-05-21) | `6dc1667f5803` | Zlib |
| WebGPU implementation | [Dawn](https://github.com/google/dawn) | v20261223.164059 | n/a | BSD-3-Clause |
| WebGPU implementation | [wgpu-native](https://github.com/gfx-rs/wgpu-native) | v29.0.1.1 (2026-06-23) | n/a | Apache-2.0 / MIT |
| Vulkan memory | [VulkanMemoryAllocator](https://github.com/GPUOpen-LibrariesAndSDKs/VulkanMemoryAllocator) | v3.5.0 (2026-10-26) | `0f1a757da579` | MIT |
| Vulkan headers (compile check used in this audit) | [Vulkan-Headers](https://github.com/KhronosGroup/Vulkan-Headers) | main | `b32b336` (2026-12-18) | Apache-2.0 / MIT |
| Shaders | [Slang](https://github.com/shader-slang/slang) | v2026.24.2 (2026-12-18) | `b657bfa72633` | Apache-2.0 WITH LLVM-exception |
| Shaders | [glslang](https://github.com/KhronosGroup/glslang) | 16.7.0 (2026-12-01) | n/a | BSD-3 / mixed (see LICENSE.txt) |
| Shaders | [SPIRV-Cross](https://github.com/KhronosGroup/SPIRV-Cross) | main | n/a | Apache-2.0 |
| Upscaling | [AMD FidelityFX SDK](https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK) | v2.4.0 (2026-10-28) | n/a | Samples MIT; check `Kits/FidelityFX/docs/license.md` for each component |
| Upscaling | [NVIDIA Streamline](https://github.com/NVIDIA-RTX/Streamline) | v2.14.16 (2026-10-16) | n/a | NVIDIA proprietary licence. Optional plugin only; never vendor it into the MIT tree |
| Text shaping | [HarfBuzz](https://github.com/harfbuzz/harfbuzz) | 15.2.0 (2026-11-19) | `ed51d202cfd0` | Old MIT |
| SDF fonts | [msdfgen](https://github.com/Chlumsky/msdfgen) | v1.13.1 (2026-11-11) | n/a | MIT |
| Scripting | [Luau](https://github.com/luau-lang/luau) | 0.751 (2026-12-18) | `658989e5a686` | MIT |
| Tools UI | [Dear ImGui](https://github.com/ocornut/imgui) | v1.93.1 (2026-11-26) | `1ddd7ee13d12` | MIT |
| Profiling | [Tracy](https://github.com/wolfpld/tracy) | v0.15.1 (2026-12-18) | `460c346d4ffa` | BSD-3-Clause |
| Logging | [spdlog](https://github.com/gabime/spdlog) | v1.17.0 (2026-01-04) | n/a | MIT |
| Networking | [GameNetworkingSockets](https://github.com/ValveSoftware/GameNetworkingSockets) | v1.6.1 (2026-10-03) | `d534c19aa760` | BSD-3-Clause |
| Networking | [ENet](https://github.com/lsalzman/enet) | (no releases) | n/a | MIT |
| Testing | [doctest](https://github.com/doctest/doctest) | v2.5.3 (2026-07-06) | `2d0a9359a60c` | MIT |
| Testing | [Catch2](https://github.com/catchorg/Catch2) | v3.16.1 | n/a | BSL-1.0 |
| Testing | [GoogleTest](https://github.com/google/googletest) | v1.18.0 | n/a | BSD-3-Clause |

## Official proprietary-engine documentation (concepts only)

| Topic | Source | Concept taken |
|---|---|---|
| Module system | [Unreal Engine Modules (UE 5.8)](https://dev.epicgames.com/documentation/en-us/unreal-engine/unreal-engine-modules), [Unreal Build Tool (UE 5.9)](https://dev.epicgames.com/documentation/unreal-engine/unreal-build-tool-in-unreal-engine?lang=en-US) | Each module has Public/Private folders, declared dependencies, and only modules in the dependency chain are compiled |
| Render graph | [Render Dependency Graph (UE 5.9)](https://dev.epicgames.com/documentation/en-us/unreal-engine/render-dependency-graph-in-unreal-engine) | Setup and execute timelines, transient resource aliasing, pass culling, split barriers, validation |
| Large worlds | [World Partition (UE 5.9)](https://dev.epicgames.com/documentation/en-us/unreal-engine/world-partition-in-unreal-engine) | One persistent level split into grid cells, streamed by distance from streaming sources |
| Testing | [Automation Test Framework (UE 5.8)](https://dev.epicgames.com/documentation/en-us/unreal-engine/automation-test-framework-in-unreal-engine) | Unit, feature and smoke tiers; smoke tests finish within 1 s |
| Render pipeline | [Unity SRP fundamentals (6.5)](https://docs.unity3d.com/6000.5/Documentation/Manual/scriptable-render-pipeline-introduction.html) | Thin scriptable layer; render-pipeline asset and instance; commands deferred until Submit |
| ECS | [Unity Entities archetypes (6.4)](https://docs.unity3d.com/Packages/com.unity.entities@6.4/manual/concepts-archetypes.html) | 16 KiB chunks per archetype, tightly packed arrays, swap-remove |
| Asset pipeline | [Unity Asset Database contents (6000.2)](https://docs.unity3d.com/6000.2/Documentation/Manual/asset-database-contents.html) | Source asset to cached artifact; GUID in sidecar metadata; dependency-tracked reimport |

## Design-only references (no code copied)

| Area | Source | Licence | What FM took (behaviour only) |
|---|---|---|---|
| FM Flow blueprints | [Godot Orchestrator](https://github.com/CraterCrash/godot-orchestrator) | Apache-2.0 | Exec (white) wires step imperatively; data wires are pure and pulled lazily when an exec node needs an input; node groups collapse to a reusable function-like node |
| Node-editor UX | [Rete.js](https://github.com/retejs/rete), [LiteGraph.js](https://github.com/jagenjo/litegraph.js), [BaklavaJS](https://github.com/newcat/baklavajs), [React Flow](https://github.com/xyflow/xyflow), [imgui-node-editor](https://github.com/thedmd/imgui-node-editor), [QtNodes](https://github.com/paceholder/nodeeditor) | MIT | Drag-wire-into-space quick add, palette search, box select, frame-all, pinch zoom |
| FM Layered PBR | Microfacet BRDF (GGX/Trowbridge-Reitz, height-correlated Smith, Schlick Fresnel), Karis analytic env-BRDF; periodic gradient/value noise and Worley cells | published papers | Tileable integer-period noise, relief-driven edge/cavity masks, per-cell anti-repetition variation |

## Ported algorithms (code adapted, licence notice kept in the file header)

| Area | FM file | Source | Licence | What was ported |
|---|---|---|---|---|
| SPH fluid (FluidVolume3D) | `engine/rendering/SPHFluid3D.h` | [SebLague/Fluid-Sim](https://github.com/SebLague/Fluid-Sim) @ `4717b72` (`Assets/Scripts/Simulation/Compute/FluidSim.compute`, `FluidMaths3D.hlsl`, `FluidSim.cs`, `Spawner3D.cs`), © 2023 Sebastian Lague | MIT | HLSL compute kernels ported to C++20: step order (external forces → predicted positions → spatial sort → density/near-density → pressure → Poly6 viscosity → integrate + box collision in local space), normalised SpikyPow2/SpikyPow3 kernels, isolated-particle drag, trapped-air × kinetic-energy foam spawning, spray/foam/bubble classification, scene defaults (h 0.2, ρ₀ 630, k 288, k_near 2.25, 3 iterations/frame). FM additions: dense-grid neighbour search with hash fallback, cached neighbour lists, deterministic PCG RNG, NaN guard |
| SPH framework | `engine/rendering/SPHFluid3D.h` | Müller, Charypar, Gross — *Particle-Based Fluid Simulation for Interactive Applications*, SCA 2003; Clavet, Beaudoin, Poulin — *Particle-based Viscoelastic Fluid Simulation*, SCA 2005 (double-density relaxation) | published papers | SPH density/pressure/viscosity formulation; near-density anti-clustering term |
| FFT ocean (Water3D) | `engine/rendering/OceanFFT.h` | [2Retr0/GodotOceanWaves](https://github.com/2Retr0/GodotOceanWaves) @ `a171446` (`assets/shaders/compute/spectrum_compute.glsl`, `spectrum_modulate.glsl`, `fft_unpack.glsl`, `wave_generator.gd`, `water.gdshader`), © 2024 Ethan Truong | MIT | GLSL compute → C++20: JONSWAP α and fetch-limited peak, TMA (Kitaigorodskii) depth attenuation, finite-depth dispersion, Longuet-Higgins normalised Hasselmann spreading + swell, detail damping, h0/conj(h0(−k)) packing, per-frame modulation + 2-D FFT of height/choppy/derivative fields, Jacobian whitecap foam with grow/decay, cascade summation; water/foam colours and SSS term in the web water shader. **FM deviations (documented, tested):** energy-consistent amplitude `E|h0|² = E(k)dk²/2` (reference yields 4× m0), disjoint per-cascade wavenumber bands (reference double-counts overlap), peak saturated at Pierson-Moskowitz `0.855 g/U`, whitecap 0.85 + λ 1.3 calibrated to Monahan coverage. `tests/ocean_fft_test.cpp` checks variance = ∫S(ω)dω within ±20% and coverage ≈1 % at 10 m/s |
| Ocean spectrum theory | `engine/rendering/OceanFFT.h` | Tessendorf — *Simulating Ocean Water* (SIGGRAPH course 2001); Horvath — *Empirical Directional Wave Spectra for Computer Graphics* (DigiPro 2015); Monahan & O'Muircheartaigh 1980 | published papers | FFT synthesis, choppy displacement λ, TMA/JONSWAP + directional spreading, whitecap coverage law |
