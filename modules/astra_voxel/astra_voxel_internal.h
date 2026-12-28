#pragma once

// Internal C++ hooks for tests and benchmarks. Not part of the C ABI (astra_voxel_abi.h)
// and not exported under astra_*.
namespace astra_voxel_internal {

// -1 = auto (reads ASTRA_VOXEL_DISABLE_HF_FAST once), 0 = force legacy 3D path, 1 = allow 2D fast path.
void set_heightfield_fast_path_override(int p_mode);
int get_heightfield_fast_path_override();

} // namespace astra_voxel_internal
