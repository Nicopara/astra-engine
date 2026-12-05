#pragma once

#include <stdint.h>

#ifdef __cplusplus
#define ASTRA_ATMO_EXTERN extern "C"
#else
#define ASTRA_ATMO_EXTERN extern
#endif

#if defined(_WIN32)
#define ASTRA_ATMO_API ASTRA_ATMO_EXTERN __declspec(dllexport)
#define ASTRA_ATMO_CALL __cdecl
#else
#define ASTRA_ATMO_API ASTRA_ATMO_EXTERN __attribute__((visibility("default")))
#define ASTRA_ATMO_CALL
#endif

#ifdef __cplusplus
extern "C" {
#endif

enum AstraPlanetAtmoPreset {
	ASTRA_ATMO_EARTH = 0,
	ASTRA_ATMO_MARS = 1,
	ASTRA_ATMO_TITAN = 2,
	ASTRA_ATMO_MOON = 3,
	ASTRA_ATMO_CUSTOM = 4,
};

typedef struct AstraPlanetAtmoDesc {
	float center_x;
	float center_y;
	float center_z;
	float radius_m;
	float atmo_thickness_m;
	float surface_pressure_pa;
	float surface_temp_k;
	float surface_gravity_mps2;
	float molar_mass_kg_mol;
	float adiabatic_gamma;
	float rayleigh_scale;
	float mie_haze;
	float ozone_strength;
	float rot_axis_x;
	float rot_axis_y;
	float rot_axis_z;
	float equatorial_wind_mps;
	int32_t preset;
} AstraPlanetAtmoDesc;

typedef struct AstraAtmoSample {
	int64_t planet_id;
	float altitude_m;
	float up_x;
	float up_y;
	float up_z;
	float pressure_pa;
	float density_kg_m3;
	float temperature_k;
	float speed_of_sound_mps;
	float wind_x;
	float wind_y;
	float wind_z;
	float rayleigh_density;
	float mie_density;
	float ozone_density;
} AstraAtmoSample;

typedef struct AstraAeroInput {
	float pos_x;
	float pos_y;
	float pos_z;
	float vel_x;
	float vel_y;
	float vel_z;
	float drag_coeff;
	float area_m2;
	float nose_radius_m;
} AstraAeroInput;

typedef struct AstraAeroOutput {
	float drag_x;
	float drag_y;
	float drag_z;
	float mach_number;
	float dynamic_pressure_pa;
	float heat_flux_w_m2;
	float plasma_intensity_01;
	float altitude_m;
} AstraAeroOutput;

ASTRA_ATMO_API int32_t ASTRA_ATMO_CALL astra_atmo_abi_version(void);
ASTRA_ATMO_API void ASTRA_ATMO_CALL astra_atmo_desc_preset(int32_t preset, AstraPlanetAtmoDesc *out_desc);

ASTRA_ATMO_API int64_t ASTRA_ATMO_CALL astra_atmo_create_planet(const AstraPlanetAtmoDesc *desc);
ASTRA_ATMO_API void ASTRA_ATMO_CALL astra_atmo_update_planet(int64_t planet_id, const AstraPlanetAtmoDesc *desc);
ASTRA_ATMO_API void ASTRA_ATMO_CALL astra_atmo_destroy_planet(int64_t planet_id);
ASTRA_ATMO_API void ASTRA_ATMO_CALL astra_atmo_clear_planets(void);

ASTRA_ATMO_API int32_t ASTRA_ATMO_CALL astra_atmo_sample_point(
		float world_x,
		float world_y,
		float world_z,
		AstraAtmoSample *out_sample);

ASTRA_ATMO_API void ASTRA_ATMO_CALL astra_atmo_compute_aero_batch(
		const AstraAeroInput *inputs,
		AstraAeroOutput *outputs,
		int32_t count);

#ifdef __cplusplus
}
#endif
