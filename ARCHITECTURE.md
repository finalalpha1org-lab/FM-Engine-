# FM Engine — Core Architecture & AI Agent Rules

## Planned Directory Structure
```text
FM-Engine/
├── GOAL.md
├── ARCHITECTURE.md
├── ROADMAP.md
├── archive/
├── engine/
│   ├── core/        # Memory, math, logging, engine loop (no graphics API calls)
│   ├── platform/    # OS windowing, input, file I/O, platform abstraction
│   ├── rhi/         # Render Hardware Interface (future Vulkan / DX12 / WebGPU)
│   ├── ecs/         # Data-oriented Entity Component System
│   └── physics/     # Physics & collision module
├── editor/          # Scene & world editor tools (Web & PC)
└── shared/          # Common scene/project data formats

