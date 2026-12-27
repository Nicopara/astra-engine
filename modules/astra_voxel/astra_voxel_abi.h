#ifndef ASTRA_VOXEL_ABI_H
#define ASTRA_VOXEL_ABI_H

#include <stdint.h>

#ifdef _WIN32
#define ASTRA_VOXEL_API __declspec(dllexport)
#define ASTRA_VOXEL_CALL __cdecl
#else
#define ASTRA_VOXEL_API __attribute__((visibility("default")))
#define ASTRA_VOXEL_CALL
#endif

#ifdef __cplusplus
extern "C" {
#endif

enum AstraVoxelMesherMode {
	ASTRA_VOXEL_SURFACE_NETS = 0,
	ASTRA_VOXEL_DUAL_CONTOURING_QEF = 1,
};

enum AstraVoxelEditKind {
	ASTRA_VOXEL_CARVE_SPHERE = 0,
	ASTRA_VOXEL_ADD_SPHERE = 1,
	ASTRA_VOXEL_RESTORE_SPHERE = 2,
	ASTRA_VOXEL_ADD_BOX = 3,
	ASTRA_VOXEL_CARVE_BOX = 4,
};

enum AstraVoxelBrushProfile {
	ASTRA_VOXEL_BRUSH_SMOOTH = 0,
	ASTRA_VOXEL_BRUSH_VORONOI_FRACTURE = 1,
	ASTRA_VOXEL_BRUSH_CRATER_EJECTA_RIM = 2,
	ASTRA_VOXEL_BRUSH_GEOLOGICAL_FULL = 3,
};

enum AstraVoxelBodyShape {
	ASTRA_VOXEL_SHAPE_SPHERE = 0,
	ASTRA_VOXEL_SHAPE_CAPSULE = 1,      // param_a = half_length_m, param_b = tube_radius_m
	ASTRA_VOXEL_SHAPE_DISK = 2,         // param_a = disk_radius_m, param_b = half_thickness_m
	ASTRA_VOXEL_SHAPE_TORUS = 3,        // param_a = major_radius_m, param_b = minor_radius_m
	ASTRA_VOXEL_SHAPE_HOLLOW_SHELL = 4, // param_a = outer_radius_m, param_b = shell_thickness_m (inner_r = outer - thickness)
};

typedef struct AstraVoxelBodyShapeDesc {
	int32_t shape;    // AstraVoxelBodyShape (0..4)
	int32_t reserved; // must be 0
	float param_a;    // half_length / disk_radius / major_radius / outer_radius (meters)
	float param_b;    // tube_radius / half_thickness / minor_radius / shell_thickness (meters)
} AstraVoxelBodyShapeDesc;

typedef struct AstraVoxelPlanetDesc {
	double center_x;
	double center_y;
	double center_z;
	double radius_m;
	float terrain_amplitude_m;
	float macro_frequency;
	float cave_strength;
	float base_voxel_size_m;
	int32_t chunk_span;
	uint32_t seed;
} AstraVoxelPlanetDesc;

typedef struct AstraVoxelPlanetExDesc {
	AstraVoxelPlanetDesc base;
	uint64_t universe_seed;
	uint32_t galaxy_id;
	int32_t sys_x;
	int32_t sys_y;
	int32_t sys_z;
	uint32_t planet_index;
	uint32_t biome_seed;
	uint32_t cave_seed;
	float overhang_strength;
	float sea_level_offset_m;
	int32_t archetype;
} AstraVoxelPlanetExDesc;

typedef struct AstraVoxelEditOp {
	double center_x;
	double center_y;
	double center_z;
	float radius_m;
	float smoothness_m;
	int32_t kind;
	int32_t brush_profile;
	int32_t material_id;
	uint32_t seed;
} AstraVoxelEditOp;

typedef struct AstraVoxelChunkKey {
	int32_t lod;
	int64_t cx;
	int64_t cy;
	int64_t cz;
} AstraVoxelChunkKey;

typedef struct AstraVoxelCapsuleEditOp {
	double x1, y1, z1;
	double x2, y2, z2;
	float radius_m;
	float smoothness_m;
	int32_t brush_profile;
	int32_t material_id;
	uint32_t seed;
} AstraVoxelCapsuleEditOp;

typedef struct AstraVoxelBoxEditOp {
	double center_x;
	double center_y;
	double center_z;
	double half_x;
	double half_y;
	double half_z;
	float yaw_rad;
	float smoothness_m;
	int32_t kind;
	int32_t brush_profile;
	int32_t material_id;
	uint32_t seed;
} AstraVoxelBoxEditOp;

typedef struct AstraVoxelHeightfieldChunkDesc {
	int64_t planet_id;
	int32_t lod;
	int64_t cx;
	int64_t cz;
	float voxel_size_m;
	uint32_t seed;
	int32_t padded_side;
	const float *heights;
	const uint8_t *material_ids;
	const uint32_t *packed_rgb8;
	int32_t extract_collider_faces;
	int32_t extract_heightmap;
} AstraVoxelHeightfieldChunkDesc;

typedef struct AstraVoxelVertex {
	float px, py, pz;
	float nx, ny, nz;
	float r, g, b, a;
	float u, v;
} AstraVoxelVertex;

typedef struct AstraVoxelGrassInstance {
	float px, py, pz;
	float nx, ny, nz;
	float scale;
	float tint;
	uint32_t seed;
} AstraVoxelGrassInstance;

typedef struct AstraVoxelWaterCell {
	float surface_offset_m;
	float depth_m;
	float flow_speed;
	uint32_t flags;
} AstraVoxelWaterCell;

// Procedural terrain columns: height, material and packed 0xRRGGBB colour per (x, z) sample.
// Sample (i, j) sits at x = origin_x + ((first_x + i) + offset) * step, z likewise, and is written at
// index j * count_x + i. The noise, pond bowls and per-archetype shading match the game's managed
// procedural terrain sampler bit for bit (see modules/astra_voxel/tests/test_astra_voxel_terrain.h).
typedef struct AstraVoxelTerrainColumnsDesc {
	int32_t seed;
	int32_t archetype;
	float mountain_amplitude; // already clamped to [10, 4000]
	float macro_frequency; // already clamped to [0.00002, 0.005]
	float terrain_sea_level; // the terrain's own sea level (heights and shading)
	float sampler_sea_level; // a height within 0.25 m of it is raised to at least this - 28 m
	float primary_rgb[3];
	float secondary_rgb[3];
	float deep_rgb[3];
	float water_rgb[3];
	double origin_x;
	double origin_z;
	double step;
	double offset;
	int32_t first_x;
	int32_t first_z;
	int32_t count_x;
	int32_t count_z;
} AstraVoxelTerrainColumnsDesc;

ASTRA_VOXEL_API int32_t ASTRA_VOXEL_CALL astra_voxel_abi_version(void);
ASTRA_VOXEL_API int64_t ASTRA_VOXEL_CALL astra_voxel_create_planet(const AstraVoxelPlanetDesc *desc);
ASTRA_VOXEL_API void ASTRA_VOXEL_CALL astra_voxel_update_planet(int64_t planet_id, const AstraVoxelPlanetDesc *desc);
ASTRA_VOXEL_API int64_t ASTRA_VOXEL_CALL astra_voxel_create_planet_ex(const AstraVoxelPlanetExDesc *desc);
ASTRA_VOXEL_API void ASTRA_VOXEL_CALL astra_voxel_update_planet_ex(int64_t planet_id, const AstraVoxelPlanetExDesc *desc);
ASTRA_VOXEL_API int32_t ASTRA_VOXEL_CALL astra_voxel_set_planet_shape(int64_t planet_id, const AstraVoxelBodyShapeDesc *shape);
ASTRA_VOXEL_API int32_t ASTRA_VOXEL_CALL astra_voxel_sample_biome(
		int64_t planet_id,
		double world_x,
		double world_y,
		double world_z,
		float *out_temperature,
		float *out_humidity,
		float *out_continentalness);
ASTRA_VOXEL_API void ASTRA_VOXEL_CALL astra_voxel_destroy_planet(int64_t planet_id);
ASTRA_VOXEL_API void ASTRA_VOXEL_CALL astra_voxel_clear_planets(void);

ASTRA_VOXEL_API float ASTRA_VOXEL_CALL astra_voxel_evaluate_sdf(
		int64_t planet_id,
		double world_x,
		double world_y,
		double world_z,
		int32_t *out_material_id);

ASTRA_VOXEL_API int32_t ASTRA_VOXEL_CALL astra_voxel_apply_edit(
		int64_t planet_id,
		const AstraVoxelEditOp *op,
		AstraVoxelChunkKey *out_touched_chunks,
		int32_t max_touched);

ASTRA_VOXEL_API int32_t ASTRA_VOXEL_CALL astra_voxel_apply_box_edit(
		int64_t planet_id,
		const AstraVoxelBoxEditOp *op,
		AstraVoxelChunkKey *out_touched_chunks,
		int32_t max_touched);

ASTRA_VOXEL_API int32_t ASTRA_VOXEL_CALL astra_voxel_apply_capsule_edit(
		int64_t planet_id,
		const AstraVoxelCapsuleEditOp *op,
		AstraVoxelChunkKey *out_touched_chunks,
		int32_t max_touched);

ASTRA_VOXEL_API int32_t ASTRA_VOXEL_CALL astra_voxel_mesh_heightfield_chunk(
		const AstraVoxelHeightfieldChunkDesc *desc,
		AstraVoxelVertex *out_verts,
		int32_t max_verts,
		int32_t *out_vert_count,
		int32_t *out_indices,
		int32_t max_indices,
		int32_t *out_index_count,
		float *out_collider_xyz,
		int32_t max_collider_floats,
		int32_t *out_collider_float_count,
		float *out_heightmap,
		int32_t max_heightmap_samples);

ASTRA_VOXEL_API int32_t ASTRA_VOXEL_CALL astra_voxel_sample_sdf_grid(
		int64_t planet_id,
		double box_min_x, double box_min_y, double box_min_z,
		float step_x, float step_y, float step_z,
		int32_t nx, int32_t ny, int32_t nz,
		const float *terrain_heights_xz,
		int32_t heights_stride_x,
		float *out_sdf);

ASTRA_VOXEL_API int32_t ASTRA_VOXEL_CALL astra_voxel_mesh_chunk(
		int64_t planet_id,
		int32_t lod,
		int64_t cx,
		int64_t cy,
		int64_t cz,
		int32_t mesher_mode,
		AstraVoxelVertex *out_verts,
		int32_t max_verts,
		int32_t *out_indices,
		int32_t max_indices,
		int32_t *out_vert_count,
		int32_t *out_index_count);

ASTRA_VOXEL_API int32_t ASTRA_VOXEL_CALL astra_voxel_save_region(
		int64_t planet_id,
		const char *directory_utf8);

ASTRA_VOXEL_API int32_t ASTRA_VOXEL_CALL astra_voxel_load_region(
		int64_t planet_id,
		const char *directory_utf8);

ASTRA_VOXEL_API int32_t ASTRA_VOXEL_CALL astra_voxel_get_edit_count(int64_t planet_id);

ASTRA_VOXEL_API int32_t ASTRA_VOXEL_CALL astra_voxel_set_water_chunk(
		int64_t planet_id,
		int64_t cx,
		int64_t cy,
		int64_t cz,
		const AstraVoxelWaterCell *cells,
		int32_t cell_count);

ASTRA_VOXEL_API int32_t ASTRA_VOXEL_CALL astra_voxel_get_water_chunk(
		int64_t planet_id,
		int64_t cx,
		int64_t cy,
		int64_t cz,
		AstraVoxelWaterCell *out_cells,
		int32_t max_cells);

ASTRA_VOXEL_API int32_t ASTRA_VOXEL_CALL astra_voxel_get_water_chunk_count(int64_t planet_id);

ASTRA_VOXEL_API int32_t ASTRA_VOXEL_CALL astra_voxel_mesh_water_chunk(
		int64_t planet_id,
		int32_t lod,
		int64_t cx,
		int64_t cy,
		int64_t cz,
		AstraVoxelVertex *out_verts,
		int32_t max_verts,
		int32_t *out_indices,
		int32_t max_indices,
		int32_t *out_vert_count,
		int32_t *out_index_count);

ASTRA_VOXEL_API int32_t ASTRA_VOXEL_CALL astra_voxel_scatter_chunk_grass(
		int64_t planet_id,
		int32_t lod,
		int64_t cx,
		int64_t cy,
		int64_t cz,
		float density_scale,
		AstraVoxelGrassInstance *out_instances,
		int32_t max_instances);

// Fills count_x * count_z samples. Thread-safe and reentrant: it reads only its arguments and keeps no
// state between calls. Returns the number of samples written, or 0 if the arguments are invalid or a
// buffer holds fewer than count_x * count_z samples.
ASTRA_VOXEL_API int32_t ASTRA_VOXEL_CALL astra_voxel_generate_terrain_columns(
		const AstraVoxelTerrainColumnsDesc *desc,
		float *out_heights,
		uint8_t *out_material_ids,
		uint32_t *out_packed_rgb8,
		int32_t capacity);

#ifdef __cplusplus
}
#endif

#endif // ASTRA_VOXEL_ABI_H
