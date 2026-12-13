# astra_vehicle (managed only)

The pure vehicle core for the game project: parts, constructs, mating, snap search and stats, as Arch 3.0.0 ECS data and plain `System.Numerics` code. It has no Godot types.

- **Managed only.** There is no C++ side: no `config.py`, `register_types.h` or `SCsub`. The engine's `is_module` check in `methods.py` requires all three, so it skips this folder.
- **Source.** Copied on 2026-12-13 from the game's `Game/Vehicles/Core` and `Game/Vehicles/Ecs`. The game references this assembly now, and its own copies were removed.
- **Build.** `dotnet build managed/Astra.Vehicle.csproj`. It is not built as part of the engine.
