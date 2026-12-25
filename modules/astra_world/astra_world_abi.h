#ifndef ASTRA_WORLD_ABI_H
#define ASTRA_WORLD_ABI_H

#include <stdint.h>

#ifdef _WIN32
#define ASTRA_WORLD_API __declspec(dllexport)
#define ASTRA_WORLD_CALL __cdecl
#else
#define ASTRA_WORLD_API __attribute__((visibility("default")))
#define ASTRA_WORLD_CALL
#endif

#ifdef __cplusplus
extern "C" {
#endif

typedef struct AstraWorldSectorCoord {
	int64_t sx;
	int64_t sy;
	int64_t sz;
} AstraWorldSectorCoord;

typedef struct AstraWorldRebaseResult {
	int32_t rebased;
	AstraWorldSectorCoord new_origin;
	float shift_x;
	float shift_y;
	float shift_z;
} AstraWorldRebaseResult;

typedef struct AstraWorldPcgPoint {
	double abs_x;
	double abs_y;
	double abs_z;
	float yaw_rad;
	float scale;
	uint32_t variant;
	uint32_t seed;
} AstraWorldPcgPoint;

typedef struct AstraWorldPlanetAddress {
	uint64_t universe_seed;
	uint32_t galaxy_id;
	int32_t sys_x;
	int32_t sys_y;
	int32_t sys_z;
	uint32_t planet_index;
} AstraWorldPlanetAddress;

typedef enum AstraWorldScaleBand {
	ASTRA_WORLD_SCALE_AUTO = 0,
	ASTRA_WORLD_SCALE_MICRO_PLANETOID = 1,
	ASTRA_WORLD_SCALE_SATELLITE = 2,
	ASTRA_WORLD_SCALE_PLANET = 3,
	ASTRA_WORLD_SCALE_GAS_GIANT = 4
} AstraWorldScaleBand;

typedef struct AstraWorldPlanetGenProfile {
	double min_radius_m;         // <= 0 uses scale_band default
	double max_radius_m;         // <= 0 uses scale_band default
	float amplitude_ratio;       // <= 0 derives from scale/archetype
	float gravity_override_mps2; // <= 0 derives from archetype/scale
	int32_t archetype_override;  // < 0 derives from seed (0..7)
	int32_t scale_band;          // AstraWorldScaleBand (0 = Auto)
} AstraWorldPlanetGenProfile;

typedef struct AstraWorldPlanetDna {
	uint64_t planet_seed;
	uint32_t terrain_seed;
	uint32_t biome_seed;
	uint32_t cave_seed;
	uint32_t scatter_seed;
	uint32_t poi_seed;
	int32_t archetype; // 0=Temperate, 1=Desert, 2=Ice, 3=Volcanic, 4=Toxic, 5=AlienLush, 6=BarrenMoon, 7=Oceanic
	double radius_m;
	float terrain_amplitude_m;
	float macro_frequency;
	float cave_strength;
	float overhang_strength;
	float sea_level_offset_m;
	float gravity_mps2;
	float atmosphere_density;
	float hazard_intensity;
	float sky_r, sky_g, sky_b;
	float fog_r, fog_g, fog_b;
	float water_r, water_g, water_b;
	float primary_r, primary_g, primary_b;
	float secondary_r, secondary_g, secondary_b;
	float deep_r, deep_g, deep_b;
} AstraWorldPlanetDna;

typedef enum AstraWorldGalaxyMorphology {
	ASTRA_WORLD_GALAXY_BARRED_SPIRAL = 0,
	ASTRA_WORLD_GALAXY_SPIRAL = 1,
	ASTRA_WORLD_GALAXY_ELLIPTICAL = 2,
	ASTRA_WORLD_GALAXY_DWARF_CLUSTER = 3,
	ASTRA_WORLD_GALAXY_RING = 4
} AstraWorldGalaxyMorphology;

typedef struct AstraWorldGalaxyProfile {
	uint64_t universe_seed;
	uint32_t galaxy_id;
	int32_t morphology;         // AstraWorldGalaxyMorphology
	float radius_ly;            // default 52850.0f (~105,700 ly diameter)
	float disk_thickness_ly;    // default 1500.0f
	float bulge_radius_ly;      // default 8000.0f
	int32_t arm_count;          // default 4
	float arm_twist;            // default 4.2f
	float bar_length_ly;        // default 13000.0f
	float cell_size_ly;         // default 16.0f
	float star_density_scale;   // default 1.0f
} AstraWorldGalaxyProfile;

typedef struct AstraWorldStarSummary {
	AstraWorldPlanetAddress address;
	double x_ly;
	double y_ly;
	double z_ly;
	float luminosity;
	float temperature_k;
	float r;
	float g;
	float b;
	int32_t star_class;   // 0=O, 1=B, 2=A, 3=F, 4=G, 5=K, 6=M
	int32_t planet_count; // 1..12
	uint32_t flags;       // bit 0 = habitable-zone candidate, bit 1 = binary/companion
} AstraWorldStarSummary;

ASTRA_WORLD_API int32_t ASTRA_WORLD_CALL astra_world_abi_version(void);

// Discrete sector floating-origin rebasing (exact integer multiples of sector_size_m)
ASTRA_WORLD_API AstraWorldRebaseResult ASTRA_WORLD_CALL astra_world_check_rebase(
		AstraWorldSectorCoord current_origin,
		float anchor_local_x,
		float anchor_local_y,
		float anchor_local_z,
		double sector_size_m,
		int32_t threshold_sectors);

ASTRA_WORLD_API void ASTRA_WORLD_CALL astra_world_abs_to_local(
		AstraWorldSectorCoord origin,
		double sector_size_m,
		double abs_x, double abs_y, double abs_z,
		float *out_x, float *out_y, float *out_z);

// Deterministic PCG sector scatter (jittered grid per sector)
ASTRA_WORLD_API int32_t ASTRA_WORLD_CALL astra_world_scatter_sector(
		int64_t sector_x,
		int64_t sector_z,
		double sector_size_m,
		int32_t grid_dim,
		float jitter_01,
		uint32_t world_seed,
		AstraWorldPcgPoint *out_points,
		int32_t max_points);

// Deterministic Anti-Xray underground buried point generator
ASTRA_WORLD_API int32_t ASTRA_WORLD_CALL astra_world_generate_underground_points(
		int64_t sector_x,
		int64_t sector_z,
		double sector_size_m,
		float min_depth_m,
		float max_depth_m,
		int32_t count,
		uint32_t world_seed,
		AstraWorldPcgPoint *out_points,
		int32_t max_points);

// Minecraft-style text/numeric seed parser -> canonical 64-bit root seed
ASTRA_WORLD_API uint64_t ASTRA_WORLD_CALL astra_world_parse_seed(const char *text_utf8);

// SplitMix64 domain-separated seed derivation
ASTRA_WORLD_API uint64_t ASTRA_WORLD_CALL astra_world_derive_seed(
		uint64_t parent_seed,
		uint64_t salt_a,
		uint64_t salt_b,
		uint64_t salt_c);

// Canonical 64-bit planet seed from NMS-style PlanetAddress
ASTRA_WORLD_API uint64_t ASTRA_WORLD_CALL astra_world_planet_address_hash(const AstraWorldPlanetAddress *addr);

// NMS-style portal code formatting/parsing: "GGGG-XXXX-YYYY-ZZZZ-PP"
ASTRA_WORLD_API int32_t ASTRA_WORLD_CALL astra_world_format_portal_code(
		const AstraWorldPlanetAddress *addr,
		char *out_buf,
		int32_t max_len);

ASTRA_WORLD_API int32_t ASTRA_WORLD_CALL astra_world_parse_portal_code(
		const char *code_utf8,
		uint64_t universe_seed,
		AstraWorldPlanetAddress *out_addr);

// Deterministic NMS Planet DNA generator
ASTRA_WORLD_API AstraWorldPlanetDna ASTRA_WORLD_CALL astra_world_generate_planet_dna(
		const AstraWorldPlanetAddress *addr);

// Parameterized Planet DNA generator supporting 10 m micro-planetoids up to 30,000 km gas giants
ASTRA_WORLD_API AstraWorldPlanetDna ASTRA_WORLD_CALL astra_world_generate_planet_dna_ex(
		const AstraWorldPlanetAddress *addr,
		const AstraWorldPlanetGenProfile *profile);

// Phase 2: Stateless Milky Way-scale galaxy density field & lazy star-cell catalog
ASTRA_WORLD_API float ASTRA_WORLD_CALL astra_world_sample_galaxy_density(
		const AstraWorldGalaxyProfile *profile,
		double x_ly,
		double y_ly,
		double z_ly);

ASTRA_WORLD_API int32_t ASTRA_WORLD_CALL astra_world_estimate_cell_star_count(
		const AstraWorldGalaxyProfile *profile,
		int32_t cell_x,
		int32_t cell_y,
		int32_t cell_z);

ASTRA_WORLD_API int32_t ASTRA_WORLD_CALL astra_world_generate_cell_stars(
		const AstraWorldGalaxyProfile *profile,
		int32_t cell_x,
		int32_t cell_y,
		int32_t cell_z,
		AstraWorldStarSummary *out_stars,
		int32_t max_stars);

ASTRA_WORLD_API int32_t ASTRA_WORLD_CALL astra_world_sample_galaxy_density_grid(
		const AstraWorldGalaxyProfile *profile,
		double min_x_ly,
		double min_z_ly,
		double step_x_ly,
		double step_z_ly,
		double y_ly,
		int32_t nx,
		int32_t nz,
		float *out_densities,
		int32_t capacity);

#ifdef __cplusplus
}
#endif

#endif // ASTRA_WORLD_ABI_H
