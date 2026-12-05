#include "astra_ai_abi.h"

#include <algorithm>
#include <cmath>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace {

constexpr float PI = 3.14159265358979323846f;
constexpr float GOLDEN_ANGLE = 2.39996322972865332f;

struct CollectiveEntry {
	AstraAiCollectiveState state;
};

static std::mutex g_ai_mutex;
static std::unordered_map<int64_t, CollectiveEntry> g_collectives;
static int64_t g_next_collective_id = 1;

static float eval_curve(const AstraAiUtilityInput &c) {
	float x = std::clamp(c.value_01, 0.0f, 1.0f);
	float slope = c.slope != 0.0f ? c.slope : 1.0f;
	float y = 0.0f;
	switch (c.curve_type) {
		case ASTRA_CURVE_QUADRATIC:
			y = std::pow(std::clamp(x + c.offset, 0.0f, 1.0f), std::max(0.1f, slope));
			break;
		case ASTRA_CURVE_LOGISTIC: {
			float k = std::clamp(slope * 6.0f, 0.5f, 20.0f);
			float shifted = (x - (0.5f + c.offset)) * k;
			y = 1.0f / (1.0f + std::exp(-shifted));
			break;
		}
		case ASTRA_CURVE_INVERSE:
			y = 1.0f - std::clamp(x * slope + c.offset, 0.0f, 1.0f);
			break;
		default: // ASTRA_CURVE_LINEAR
			y = std::clamp(x * slope + c.offset, 0.0f, 1.0f);
			break;
	}
	return std::clamp(y, 0.0f, 1.0f);
}

} // namespace

extern "C" {

ASTRA_AI_API int32_t ASTRA_AI_CALL astra_ai_abi_version(void) {
	return 1;
}

ASTRA_AI_API float ASTRA_AI_CALL astra_ai_evaluate_utility(
		const AstraAiUtilityInput *considerations,
		int32_t count) {
	if (!considerations || count <= 0) return 0.0f;
	float weighted_sum = 0.0f;
	float total_weight = 0.0f;
	for (int32_t i = 0; i < count; ++i) {
		float w = std::max(0.0f, considerations[i].weight);
		if (w <= 0.0f) continue;
		weighted_sum += eval_curve(considerations[i]) * w;
		total_weight += w;
	}
	if (total_weight <= 1e-6f) return 0.0f;
	return std::clamp(weighted_sum / total_weight, 0.0f, 1.0f);
}

ASTRA_AI_API void ASTRA_AI_CALL astra_ai_evaluate_perception(
		const AstraAiSensorProfile *sensor,
		const AstraAiStimulus *stimuli,
		int32_t stimulus_count,
		AstraAiPerceptResult *out_result) {
	if (!out_result) return;
	*out_result = AstraAiPerceptResult{};
	if (!sensor || !stimuli || stimulus_count <= 0) return;

	float fx = sensor->fwd_x, fy = sensor->fwd_y, fz = sensor->fwd_z;
	float flen = std::sqrt(fx * fx + fy * fy + fz * fz);
	if (flen > 1e-5f) {
		fx /= flen; fy /= flen; fz /= flen;
	} else {
		fx = 0.0f; fy = 0.0f; fz = -1.0f;
	}

	float max_range = std::max(0.1f, sensor->range_m);
	float sens = std::max(0.05f, sensor->sensitivity);

	float best_target_score = 0.0f;
	float best_hazard_score = 0.0f;

	for (int32_t i = 0; i < stimulus_count; ++i) {
		const AstraAiStimulus &st = stimuli[i];
		uint32_t shared_mask = sensor->sense_mask & st.sense_mask;
		if (shared_mask == 0) continue;

		float dx = st.x - sensor->x;
		float dy = st.y - sensor->y;
		float dz = st.z - sensor->z;
		float dist = std::sqrt(dx * dx + dy * dy + dz * dz);
		float eff_range = max_range + std::max(0.0f, st.radius_m);
		if (dist > eff_range) continue;

		if (sensor->fov_cos > -0.99f && dist > 1e-3f) {
			float dot = (dx * fx + dy * fy + dz * fz) / dist;
			if (dot < sensor->fov_cos) continue;
		}

		float dist_factor = 1.0f - std::clamp(dist / eff_range, 0.0f, 1.0f);
		float conceal = (shared_mask & ASTRA_SENSE_VISUAL) ? std::clamp(st.concealment_01, 0.0f, 1.0f) : 0.0f;
		float score = std::clamp(st.intensity * dist_factor * sens * (1.0f - conceal), 0.0f, 1.0f);
		if (score <= 0.001f) continue;

		out_result->detected_mask |= shared_mask;
		if (st.is_hazard != 0) {
			if (score > best_hazard_score) {
				best_hazard_score = score;
				out_result->hazard_intensity = score;
				out_result->hazard_x = st.x;
				out_result->hazard_y = st.y;
				out_result->hazard_z = st.z;
			}
		} else {
			if (score > best_target_score) {
				best_target_score = score;
				out_result->best_source_id = st.source_id;
				out_result->awareness_01 = score;
				out_result->target_x = st.x;
				out_result->target_y = st.y;
				out_result->target_z = st.z;
			}
		}
	}
}

ASTRA_AI_API int32_t ASTRA_AI_CALL astra_ai_query_eqs(
		const AstraAiEqsQuery *query,
		AstraAiEqsCandidate *out_candidates,
		int32_t max_candidates) {
	if (!query || !out_candidates || max_candidates <= 0) return 0;

	int samples = std::clamp(query->ring_samples > 0 ? query->ring_samples : 16, 4, 64);
	float r_min = std::max(0.5f, query->min_radius_m);
	float r_max = std::max(r_min + 0.5f, query->max_radius_m);
	float r_mid = 0.5f * (r_min + r_max);

	float tx = query->origin_x - query->threat_x;
	float ty = query->origin_y - query->threat_y;
	float tz = query->origin_z - query->threat_z;
	float tlen = std::sqrt(tx * tx + ty * ty + tz * tz);
	float away_x = tlen > 1e-4f ? tx / tlen : 0.0f;
	float away_y = tlen > 1e-4f ? ty / tlen : 0.0f;
	float away_z = tlen > 1e-4f ? tz / tlen : 1.0f;

	std::vector<AstraAiEqsCandidate> cands;
	cands.reserve((size_t)samples);

	for (int i = 0; i < samples; ++i) {
		float cx = query->origin_x;
		float cy = query->origin_y;
		float cz = query->origin_z;
		float rad = (i % 2 == 0) ? r_max : r_mid;

		if (query->is_3d_spherical != 0) {
			float y_unit = 1.0f - (2.0f * ((float)i + 0.5f) / (float)samples);
			float r_xy = std::sqrt(std::max(0.0f, 1.0f - y_unit * y_unit));
			float theta = GOLDEN_ANGLE * (float)i;
			cx += std::cos(theta) * r_xy * rad;
			cy += y_unit * rad;
			cz += std::sin(theta) * r_xy * rad;
		} else {
			float angle = (2.0f * PI * (float)i) / (float)samples;
			cx += std::cos(angle) * rad;
			cz += std::sin(angle) * rad;
		}

		float dx_t = cx - query->threat_x;
		float dy_t = cy - query->threat_y;
		float dz_t = cz - query->threat_z;
		float d_threat = std::sqrt(dx_t * dx_t + dy_t * dy_t + dz_t * dz_t);
		float dist_score = 1.0f - std::clamp(std::abs(d_threat - query->preferred_dist_m) / std::max(1.0f, r_max), 0.0f, 1.0f);

		float dir_x = d_threat > 1e-4f ? dx_t / d_threat : 0.0f;
		float dir_y = d_threat > 1e-4f ? dy_t / d_threat : 0.0f;
		float dir_z = d_threat > 1e-4f ? dz_t / d_threat : 1.0f;
		float align_away = dir_x * away_x + dir_y * away_y + dir_z * away_z;
		float flank_score = 1.0f - std::abs(align_away);
		float cover_score = 0.5f * (align_away + 1.0f);

		float hx = cx - query->hazard_x;
		float hy = cy - query->hazard_y;
		float hz = cz - query->hazard_z;
		float d_hazard = std::sqrt(hx * hx + hy * hy + hz * hz);
		float hazard_score = std::clamp(d_hazard / std::max(1.0f, r_max), 0.0f, 1.0f);

		float total = dist_score
			+ flank_score * std::max(0.0f, query->flank_weight)
			+ cover_score * std::max(0.0f, query->cover_away_weight)
			+ hazard_score * std::max(0.0f, query->hazard_avoid_weight);

		cands.push_back(AstraAiEqsCandidate{ cx, cy, cz, total });
	}

	std::sort(cands.begin(), cands.end(), [](const AstraAiEqsCandidate &a, const AstraAiEqsCandidate &b) {
		return a.score > b.score;
	});

	int32_t out_n = std::min(max_candidates, (int32_t)cands.size());
	for (int32_t i = 0; i < out_n; ++i) {
		out_candidates[i] = cands[(size_t)i];
	}
	return out_n;
}

ASTRA_AI_API int32_t ASTRA_AI_CALL astra_ai_compute_lod_tier(
		float dist_to_player_m,
		float full_radius_m,
		float mid_radius_m,
		float far_radius_m) {
	if (dist_to_player_m <= full_radius_m) return ASTRA_AI_LOD_FULL_60HZ;
	if (dist_to_player_m <= mid_radius_m) return ASTRA_AI_LOD_MID_15HZ;
	if (dist_to_player_m <= far_radius_m) return ASTRA_AI_LOD_FAR_2HZ;
	return ASTRA_AI_LOD_VIRTUALIZED;
}

ASTRA_AI_API int64_t ASTRA_AI_CALL astra_ai_create_collective(
		int32_t archetype,
		int32_t max_attack_tokens,
		float initial_biomass) {
	std::lock_guard<std::mutex> lock(g_ai_mutex);
	int64_t id = g_next_collective_id++;
	CollectiveEntry entry{};
	entry.state.collective_id = id;
	entry.state.archetype = archetype;
	entry.state.member_count = 1;
	entry.state.max_attack_tokens = std::max(1, max_attack_tokens);
	entry.state.total_biomass = std::max(1.0f, initial_biomass);
	entry.state.sub_entity_count = 1;
	g_collectives.emplace(id, entry);
	return id;
}

ASTRA_AI_API void ASTRA_AI_CALL astra_ai_destroy_collective(int64_t collective_id) {
	std::lock_guard<std::mutex> lock(g_ai_mutex);
	g_collectives.erase(collective_id);
}

ASTRA_AI_API void ASTRA_AI_CALL astra_ai_clear_collectives(void) {
	std::lock_guard<std::mutex> lock(g_ai_mutex);
	g_collectives.clear();
}

ASTRA_AI_API int32_t ASTRA_AI_CALL astra_ai_collective_try_acquire_token(int64_t collective_id) {
	std::lock_guard<std::mutex> lock(g_ai_mutex);
	auto it = g_collectives.find(collective_id);
	if (it == g_collectives.end()) return 0;
	auto &st = it->second.state;
	if (st.active_attack_tokens >= st.max_attack_tokens) return 0;
	st.active_attack_tokens++;
	return 1;
}

ASTRA_AI_API void ASTRA_AI_CALL astra_ai_collective_release_token(int64_t collective_id) {
	std::lock_guard<std::mutex> lock(g_ai_mutex);
	auto it = g_collectives.find(collective_id);
	if (it == g_collectives.end()) return;
	auto &st = it->second.state;
	if (st.active_attack_tokens > 0) st.active_attack_tokens--;
}

ASTRA_AI_API void ASTRA_AI_CALL astra_ai_collective_report_stimulus(
		int64_t collective_id,
		float target_x, float target_y, float target_z,
		float alert_boost,
		float fear_boost) {
	std::lock_guard<std::mutex> lock(g_ai_mutex);
	auto it = g_collectives.find(collective_id);
	if (it == g_collectives.end()) return;
	auto &st = it->second.state;
	st.shared_target_x = target_x;
	st.shared_target_y = target_y;
	st.shared_target_z = target_z;
	st.alert_level_01 = std::clamp(st.alert_level_01 + alert_boost, 0.0f, 1.0f);
	st.fear_contagion_01 = std::clamp(st.fear_contagion_01 + fear_boost, 0.0f, 1.0f);
}

ASTRA_AI_API int32_t ASTRA_AI_CALL astra_ai_collective_try_split(
		int64_t collective_id,
		float min_biomass_per_split,
		int32_t max_sub_entities) {
	std::lock_guard<std::mutex> lock(g_ai_mutex);
	auto it = g_collectives.find(collective_id);
	if (it == g_collectives.end()) return 0;
	auto &st = it->second.state;
	int32_t next_count = st.sub_entity_count + 1;
	if (next_count > std::max(1, max_sub_entities)) return 0;
	if (st.total_biomass / (float)next_count < std::max(0.1f, min_biomass_per_split)) return 0;
	st.sub_entity_count = next_count;
	st.member_count = std::max(st.member_count, st.sub_entity_count);
	return st.sub_entity_count;
}

ASTRA_AI_API int32_t ASTRA_AI_CALL astra_ai_collective_merge(
		int64_t collective_id,
		float absorbed_biomass) {
	std::lock_guard<std::mutex> lock(g_ai_mutex);
	auto it = g_collectives.find(collective_id);
	if (it == g_collectives.end()) return 0;
	auto &st = it->second.state;
	if (st.sub_entity_count > 1) st.sub_entity_count--;
	st.total_biomass = std::max(0.0f, st.total_biomass + std::max(0.0f, absorbed_biomass));
	st.member_count = std::max(1, st.sub_entity_count);
	return st.sub_entity_count;
}

ASTRA_AI_API int32_t ASTRA_AI_CALL astra_ai_collective_get_state(
		int64_t collective_id,
		AstraAiCollectiveState *out_state) {
	if (!out_state) return 0;
	std::lock_guard<std::mutex> lock(g_ai_mutex);
	auto it = g_collectives.find(collective_id);
	if (it == g_collectives.end()) return 0;
	*out_state = it->second.state;
	return 1;
}

} // extern "C"
