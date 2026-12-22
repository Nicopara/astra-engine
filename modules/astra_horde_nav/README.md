# astra_horde_nav — Native Horde Flow-Field & Spatial Crowd Module

Engine-level C++17 native ABI + Unity-style C# SDK (`Astra.HordeNav`) for large-scale crowd navigation:

- **C++ Native ABI (`astra_horde_nav_abi.h` / `.cpp`)**
  - Multi-channel 2D Dijkstra integration & vector flow fields (`8..512` grid cells, up to `8` goal channels, zero per-rebuild heap allocations).
  - A dirty channel (new goal, obstacle change, recenter) keeps steering with its last finished field; a recenter shifts the fields with the grid. `astra_horde_flow_rebuild_channel_sliced(handle, channel, goals, count, max_cells)` (managed: `AstraFlowField.RebuildChannelSliced`) spreads a rebuild over calls with the full rebuild's result; each channel has its own heap and buffers.
  - Lock-free open-chaining 2D spatial hash grid (`8192` buckets, up to `16384` records) for O(1) neighbor separation & alignment.
  - Fused C++ crowd steering evaluator (`astra_horde_eval_agent_steer` / `astra_horde_eval_agents_batch`) with impassable wall-sliding, local-space acceleration, and yaw integration.
- **Unity-Style C# API (`managed/Astra.HordeNav.csproj`)**
  - `AstraHordeNav.CreateFlowField(...)`, `AstraHordeNav.CreateSpatialHash(...)`, `AstraHordeNav.EvaluateAgentSteer(...)`, `AstraHordeNav.EvaluateAgentsBatch(...)`.
  - Automatic managed fallback (`ASTRA_DISABLE_HORDE_NATIVE=1` or when native exports are absent) preserving 100% API parity in standalone `.NET 10` tests.
