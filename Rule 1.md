Core Layer Principles
1. Strict Layer Separation: ⁠engine/core/⁠ must remain independent of graphics APIs (Vulkan, DX12, WebGPU) and UI frameworks.
2. Data-Oriented Mindset: Prefer flat, cache-friendly data structures and ECS patterns suitable for large-scale worlds.
3. One Task Per Step: Implement only the single requested module or feature per step. Keep interfaces minimal and clear.
4. No Secrets in Repo: Never commit API keys, tokens, or credentials.
