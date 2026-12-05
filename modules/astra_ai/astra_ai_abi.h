#ifndef ASTRA_AI_ABI_H
#define ASTRA_AI_ABI_H

#include <stdint.h>

#ifdef _WIN32
#define ASTRA_AI_API __declspec(dllexport)
#define ASTRA_AI_CALL __cdecl
#else
#define ASTRA_AI_API __attribute__((visibility("default")))
#define ASTRA_AI_CALL
#endif

#ifdef __cplusplus
extern "C" {
#endif

// Modality-agnostic sensory bitmask (supports humanoids, animals, aliens, blobs)
enum AstraAiSenseMask {
	ASTRA_SENSE_VISUAL = 1 << 0,
	ASTRA_SENSE_AUDITORY = 1 << 1,
	ASTRA_SENSE_THERMAL = 1 << 2,
	ASTRA_SENSE_SEISMIC = 1 << 3,
	ASTRA_SENSE_OLFACTORY = 1 << 4,
	ASTRA_SENSE_PHEROMONE = 1 << 5,
	ASTRA_SENSE_ELEMENTAL = 1 << 6, // Fire, frost, electric hazards (e.g. HL3 Blob)
};

enum AstraAiUtilityCurve {
	ASTRA_CURVE_LINEAR = 0,
	ASTRA_CURVE_QUADRATIC = 1,
	ASTRA_CURVE_LOGISTIC = 2,
	ASTRA_CURVE_INVERSE = 3,
};

enum AstraAiCollectiveArchetype {
	ASTRA_COLLECTIVE_TACTICAL_SQUAD = 0,
	ASTRA_COLLECTIVE_PACK_OR_HERD = 1,
	ASTRA_COLLECTIVE_HIVE_SUPERORGANISM = 2,
};

enum AstraAiLodTier {
	ASTRA_AI_LOD_FULL_60HZ = 0,
	ASTRA_AI_LOD_MID_15HZ = 1,
	ASTRA_AI_LOD_FAR_2HZ = 2,
	ASTRA_AI_LOD_VIRTUALIZED = 3,
};

typedef struct AstraAiUtilityInput {
	float value_01;
	float weight;
	float slope;
	float offset;
	int32_t curve_type;
} AstraAiUtilityInput;

typedef struct AstraAiStimulus {
	int64_t source_id;
	uint32_t sense_mask;
	float x, y, z;
	float intensity;
	float radius_m;
	float concealment_01; // 0 = fully exposed, 1 = hidden (foliage/light/weather)
	int32_t is_hazard;    // 1 for fire/electric/predator threat
} AstraAiStimulus;

typedef struct AstraAiSensorProfile {
	float x, y, z;
	float fwd_x, fwd_y, fwd_z;
	uint32_t sense_mask;
	float range_m;
	float fov_cos;          // -1.0 for 360-degree omnidirectional senses
	float sensitivity;
} AstraAiSensorProfile;

typedef struct AstraAiPerceptResult {
	int64_t best_source_id;
	uint32_t detected_mask;
	float awareness_01;
	float hazard_intensity;
	float target_x, target_y, target_z;
	float hazard_x, hazard_y, hazard_z;
} AstraAiPerceptResult;

typedef struct AstraAiEqsQuery {
	float origin_x, origin_y, origin_z;
	float threat_x, threat_y, threat_z;
	float hazard_x, hazard_y, hazard_z;
	float min_radius_m;
	float max_radius_m;
	float preferred_dist_m;
	float flank_weight;
	float cover_away_weight;
	float hazard_avoid_weight;
	int32_t is_3d_spherical; // 0 = 2D XZ ring, 1 = 3D spherical shell (flyers/aliens/blobs)
	int32_t ring_samples;
} AstraAiEqsQuery;

typedef struct AstraAiEqsCandidate {
	float x, y, z;
	float score;
} AstraAiEqsCandidate;

typedef struct AstraAiCollectiveState {
	int64_t collective_id;
	int32_t archetype;
	int32_t member_count;
	int32_t active_attack_tokens;
	int32_t max_attack_tokens;
	float alert_level_01;
	float fear_contagion_01;
	float shared_target_x, shared_target_y, shared_target_z;
	float total_biomass;     // For Hive/Superorganism split-merge (e.g. HL3 Blob)
	int32_t sub_entity_count;
} AstraAiCollectiveState;

ASTRA_AI_API int32_t ASTRA_AI_CALL astra_ai_abi_version(void);

ASTRA_AI_API float ASTRA_AI_CALL astra_ai_evaluate_utility(
		const AstraAiUtilityInput *considerations,
		int32_t count);

ASTRA_AI_API void ASTRA_AI_CALL astra_ai_evaluate_perception(
		const AstraAiSensorProfile *sensor,
		const AstraAiStimulus *stimuli,
		int32_t stimulus_count,
		AstraAiPerceptResult *out_result);

ASTRA_AI_API int32_t ASTRA_AI_CALL astra_ai_query_eqs(
		const AstraAiEqsQuery *query,
		AstraAiEqsCandidate *out_candidates,
		int32_t max_candidates);

ASTRA_AI_API int32_t ASTRA_AI_CALL astra_ai_compute_lod_tier(
		float dist_to_player_m,
		float full_radius_m,
		float mid_radius_m,
		float far_radius_m);

ASTRA_AI_API int64_t ASTRA_AI_CALL astra_ai_create_collective(
		int32_t archetype,
		int32_t max_attack_tokens,
		float initial_biomass);

ASTRA_AI_API void ASTRA_AI_CALL astra_ai_destroy_collective(int64_t collective_id);
ASTRA_AI_API void ASTRA_AI_CALL astra_ai_clear_collectives(void);

ASTRA_AI_API int32_t ASTRA_AI_CALL astra_ai_collective_try_acquire_token(int64_t collective_id);
ASTRA_AI_API void ASTRA_AI_CALL astra_ai_collective_release_token(int64_t collective_id);

ASTRA_AI_API void ASTRA_AI_CALL astra_ai_collective_report_stimulus(
		int64_t collective_id,
		float target_x, float target_y, float target_z,
		float alert_boost,
		float fear_boost);

ASTRA_AI_API int32_t ASTRA_AI_CALL astra_ai_collective_try_split(
		int64_t collective_id,
		float min_biomass_per_split,
		int32_t max_sub_entities);

ASTRA_AI_API int32_t ASTRA_AI_CALL astra_ai_collective_merge(
		int64_t collective_id,
		float absorbed_biomass);

ASTRA_AI_API int32_t ASTRA_AI_CALL astra_ai_collective_get_state(
		int64_t collective_id,
		AstraAiCollectiveState *out_state);

#ifdef __cplusplus
}
#endif

#endif // ASTRA_AI_ABI_H
