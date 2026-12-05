# Astra Euphoria (`astra_euphoria`)

Native C++17 active-ragdoll solver ABI + managed `Astra.Euphoria` runtime and MCP 2.0 (`2026-07-28`) + Code Mode 2.0 integration for Ad Astra Engine.

## Contents
- `astra_euphoria_abi.h` / `astra_euphoria_abi.cpp`: Exported C ABI (`astra_euphoria_*`) for:
  - Batched 20-joint Swing-Twist PD + angular-velocity feed-forward + soft-limit repulsion (`astra_euphoria_solve_swing_twist_batch`)
  - Bottom-up 21-body subtree Gravity Compensation (`astra_euphoria_solve_gravity_comp`)
  - Whole-body COM, COM velocity, and Capture-Point kinesthetics (`astra_euphoria_compute_kinesthetics`)
- `managed/Astra.Euphoria.csproj`: Managed `Astra.Euphoria` assembly (`native_v1` + `managed_fallback` parity), 21-body/20-joint `EuphoriaRigTopology`, `EuphoriaSwingTwistSolver`, `EuphoriaGravityCompSolver`, `EuphoriaKinesthetics`, `EuphoriaBvhRecorder`, and `AstraEuphoriaMcp` (MCP 2.0 + Code Mode 2.0).
- `tests/AstraEuphoriaTests.csproj`: Parity, solver, BVH, and MCP 2.0 test suite.
