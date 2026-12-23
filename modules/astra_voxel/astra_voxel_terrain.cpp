#include "astra_voxel_abi.h"

extern "C" ASTRA_VOXEL_API int32_t ASTRA_VOXEL_CALL astra_voxel_generate_terrain_columns(
		const AstraVoxelTerrainColumnsDesc *desc,
		float *out_heights,
		uint8_t *out_material_ids,
		uint32_t *out_packed_rgb8,
		int32_t capacity) {
	(void)desc;
	(void)out_heights;
	(void)out_material_ids;
	(void)out_packed_rgb8;
	(void)capacity;
	return 0;
}
