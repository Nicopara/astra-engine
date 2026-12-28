#include "astra_voxel_abi.h"
#include "astra_voxel_internal.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace {

struct Vec3d {
	double x, y, z;
};

struct Vec3f {
	float x, y, z;
};

struct ChunkKeyHash {
	size_t operator()(const AstraVoxelChunkKey &k) const noexcept {
		uint64_t h = (uint64_t)k.lod * 0x9e3779b97f4a7c15ULL;
		h ^= (uint64_t)k.cx * 0xbf58476d1ce4e5b9ULL;
		h ^= (uint64_t)k.cy * 0x94d049bb133111ebULL;
		h ^= (uint64_t)k.cz * 0x517cc1b727220a95ULL;
		return (size_t)(h ^ (h >> 30));
	}
};

struct ChunkKeyEq {
	bool operator()(const AstraVoxelChunkKey &a, const AstraVoxelChunkKey &b) const noexcept {
		return a.lod == b.lod && a.cx == b.cx && a.cy == b.cy && a.cz == b.cz;
	}
};

static inline float hash31(int64_t x, int64_t y, int64_t z, uint32_t seed) {
	uint64_t h = (uint64_t)x * 374761393ULL + (uint64_t)y * 668265263ULL + (uint64_t)z * 2147483647ULL + (uint64_t)seed * 1597334677ULL;
	h = (h ^ (h >> 13)) * 1274126177ULL;
	h ^= (h >> 16);
	return (float)(h & 0x00FFFFFFU) / (float)0x01000000U;
}

static float value_noise_3d(double x, double y, double z, uint32_t seed) {
	int64_t ix = (int64_t)std::floor(x);
	int64_t iy = (int64_t)std::floor(y);
	int64_t iz = (int64_t)std::floor(z);
	float fx = (float)(x - (double)ix);
	float fy = (float)(y - (double)iy);
	float fz = (float)(z - (double)iz);
	fx = fx * fx * (3.0f - 2.0f * fx);
	fy = fy * fy * (3.0f - 2.0f * fy);
	fz = fz * fz * (3.0f - 2.0f * fz);

	float c000 = hash31(ix, iy, iz, seed);
	float c100 = hash31(ix + 1, iy, iz, seed);
	float c010 = hash31(ix, iy + 1, iz, seed);
	float c110 = hash31(ix + 1, iy + 1, iz, seed);
	float c001 = hash31(ix, iy, iz + 1, seed);
	float c101 = hash31(ix + 1, iy, iz + 1, seed);
	float c011 = hash31(ix, iy + 1, iz + 1, seed);
	float c111 = hash31(ix + 1, iy + 1, iz + 1, seed);

	float x00 = c000 + (c100 - c000) * fx;
	float x10 = c010 + (c110 - c010) * fx;
	float x01 = c001 + (c101 - c001) * fx;
	float x11 = c011 + (c111 - c011) * fx;
	float y0 = x00 + (x10 - x00) * fy;
	float y1 = x01 + (x11 - x01) * fy;
	return (y0 + (y1 - y0) * fz) * 2.0f - 1.0f;
}

static float fbm_3d(double x, double y, double z, uint32_t seed, int octaves) {
	float sum = 0.0f;
	float amp = 0.5f;
	double freq = 1.0;
	for (int i = 0; i < octaves; ++i) {
		sum += amp * value_noise_3d(x * freq, y * freq, z * freq, seed + (uint32_t)(i * 101));
		freq *= 2.03;
		amp *= 0.5f;
	}
	return sum;
}

static inline float smooth_min(float a, float b, float k) {
	if (k <= 1e-4f) return std::min(a, b);
	float h = std::max(k - std::abs(a - b), 0.0f) / k;
	return std::min(a, b) - h * h * k * 0.25f;
}

static inline float smooth_max(float a, float b, float k) {
	return -smooth_min(-a, -b, k);
}

static inline float smoothstep01(float edge0, float edge1, float x) {
	if (std::abs(edge1 - edge0) <= 1e-6f) {
		return x >= edge0 ? 1.0f : 0.0f;
	}
	float t = std::clamp((x - edge0) / (edge1 - edge0), 0.0f, 1.0f);
	return t * t * (3.0f - 2.0f * t);
}

static float apply_edit_op(const AstraVoxelEditOp &op, float base_sdf, float natural_sdf, double wx, double wy, double wz, int32_t &mat_id) {
	float dx = (float)(wx - op.center_x);
	float dy = (float)(wy - op.center_y);
	float dz = (float)(wz - op.center_z);
	float dist = std::sqrt(dx * dx + dy * dy + dz * dz);

	if (op.kind == ASTRA_VOXEL_RESTORE_SPHERE) {
		if (dist < op.radius_m) {
			float inner_r = std::max(0.0f, op.radius_m - std::max(0.25f, op.smoothness_m));
			float blend = (op.radius_m > inner_r + 1e-4f) ? smoothstep01(op.radius_m, inner_r, dist) : 1.0f;
			float out_sdf = base_sdf + (natural_sdf - base_sdf) * blend;
			if (blend > 0.35f) {
				mat_id = 0;
			}
			return out_sdf;
		}
		return base_sdf;
	}

	float fracture = 0.0f;
	if (op.brush_profile == ASTRA_VOXEL_BRUSH_VORONOI_FRACTURE ||
		op.brush_profile == ASTRA_VOXEL_BRUSH_GEOLOGICAL_FULL) {
		fracture = value_noise_3d(wx * 0.35, wy * 0.35, wz * 0.35, op.seed) * (op.radius_m * 0.14f);
	}

	float d_sphere = dist - (op.radius_m + fracture);
	if (op.kind == ASTRA_VOXEL_CARVE_SPHERE) {
		float out_sdf = smooth_max(base_sdf, -d_sphere, op.smoothness_m);
		if (op.brush_profile == ASTRA_VOXEL_BRUSH_CRATER_EJECTA_RIM ||
			op.brush_profile == ASTRA_VOXEL_BRUSH_GEOLOGICAL_FULL) {
			float rim_band = std::exp(-std::pow((dist - op.radius_m * 1.12f) / std::max(0.5f, op.radius_m * 0.22f), 2.0f));
			out_sdf -= rim_band * (op.radius_m * 0.16f);
		}
		if (d_sphere < op.smoothness_m && op.material_id > 0) {
			mat_id = op.material_id;
		}
		return out_sdf;
	} else {
		float out_sdf = smooth_min(base_sdf, d_sphere, op.smoothness_m);
		if (d_sphere < op.smoothness_m && op.material_id > 0) {
			mat_id = op.material_id;
		}
		return out_sdf;
	}
}

static inline double capsule_segment_distance(
		double px, double py, double pz,
		double x1, double y1, double z1,
		double x2, double y2, double z2) {
	double abx = x2 - x1;
	double aby = y2 - y1;
	double abz = z2 - z1;
	double apx = px - x1;
	double apy = py - y1;
	double apz = pz - z1;
	double ab2 = abx * abx + aby * aby + abz * abz;
	double t = ab2 > 1e-12 ? (apx * abx + apy * aby + apz * abz) / ab2 : 0.0;
	t = std::clamp(t, 0.0, 1.0);
	double qx = x1 + abx * t;
	double qy = y1 + aby * t;
	double qz = z1 + abz * t;
	double dx = px - qx;
	double dy = py - qy;
	double dz = pz - qz;
	return std::sqrt(dx * dx + dy * dy + dz * dz);
}

static float apply_capsule_edit_op(const AstraVoxelCapsuleEditOp &op, float base_sdf, double wx, double wy, double wz, int32_t &mat_id) {
	double dist = capsule_segment_distance(wx, wy, wz, op.x1, op.y1, op.z1, op.x2, op.y2, op.z2);

	float fracture = 0.0f;
	if (op.brush_profile == ASTRA_VOXEL_BRUSH_VORONOI_FRACTURE ||
		op.brush_profile == ASTRA_VOXEL_BRUSH_GEOLOGICAL_FULL) {
		fracture = value_noise_3d(wx * 0.35, wy * 0.35, wz * 0.35, op.seed) * (op.radius_m * 0.14f);
	}

	float d_cap = (float)dist - (op.radius_m + fracture);
	float out_sdf = smooth_max(base_sdf, -d_cap, op.smoothness_m);
	if (d_cap < op.smoothness_m && op.material_id > 0) {
		mat_id = op.material_id;
	}
	return out_sdf;
}

static float apply_box_edit_op(const AstraVoxelBoxEditOp &op, float base_sdf, double wx, double wy, double wz, int32_t &mat_id) {
	double dx = wx - op.center_x;
	double dy = wy - op.center_y;
	double dz = wz - op.center_z;

	if (op.yaw_rad != 0.0f) {
		const double c = std::cos((double)op.yaw_rad);
		const double sn = std::sin((double)op.yaw_rad);
		const double rx = dx * c + dz * sn;
		const double rz = -dx * sn + dz * c;
		dx = rx;
		dz = rz;
	}

	const double qx = std::fabs(dx) - op.half_x;
	const double qy = std::fabs(dy) - op.half_y;
	const double qz = std::fabs(dz) - op.half_z;
	const double ox = std::max(qx, 0.0);
	const double oy = std::max(qy, 0.0);
	const double oz = std::max(qz, 0.0);
	const double outside = std::sqrt(ox * ox + oy * oy + oz * oz);
	const double inside = std::min(std::max(qx, std::max(qy, qz)), 0.0);
	const float d_box = (float)(outside + inside);

	if (op.kind == ASTRA_VOXEL_CARVE_BOX) {
		const float out_sdf = smooth_max(base_sdf, -d_box, op.smoothness_m);
		if (d_box < op.smoothness_m && op.material_id > 0) {
			mat_id = op.material_id;
		}
		return out_sdf;
	}

	const float out_sdf = smooth_min(base_sdf, d_box, op.smoothness_m);
	if (d_box < op.smoothness_m && op.material_id > 0) {
		mat_id = op.material_id;
	}
	return out_sdf;
}

struct PlanetState {
	AstraVoxelPlanetDesc desc;
	bool has_ex = false;
	AstraVoxelPlanetExDesc ex{};
	AstraVoxelBodyShapeDesc shape{ ASTRA_VOXEL_SHAPE_SPHERE, 0, 0.0f, 0.0f };
	std::vector<AstraVoxelEditOp> edits;
	std::vector<AstraVoxelCapsuleEditOp> capsule_edits;
	std::vector<AstraVoxelBoxEditOp> box_edits;
	std::unordered_map<AstraVoxelChunkKey, std::vector<size_t>, ChunkKeyHash, ChunkKeyEq> chunk_edit_indices;
	// Capsule and box edits by level-0 chunk, like chunk_edit_indices for spheres: an SDF sample applies only the
	// edits whose padded bounds cover its chunk, in the order they were made.
	std::unordered_map<AstraVoxelChunkKey, std::vector<size_t>, ChunkKeyHash, ChunkKeyEq> chunk_capsule_indices;
	std::unordered_map<AstraVoxelChunkKey, std::vector<size_t>, ChunkKeyHash, ChunkKeyEq> chunk_box_indices;
	std::unordered_map<AstraVoxelChunkKey, std::vector<AstraVoxelWaterCell>, ChunkKeyHash, ChunkKeyEq> water_chunks;
};

static std::string planet_awtr_filename(const PlanetState &st) {
	if (st.has_ex) {
		return "planet_" + std::to_string(st.ex.universe_seed)
			+ "_g" + std::to_string(st.ex.galaxy_id)
			+ "_s" + std::to_string(st.ex.sys_x) + "_" + std::to_string(st.ex.sys_y) + "_" + std::to_string(st.ex.sys_z)
			+ "_p" + std::to_string(st.ex.planet_index) + ".awtr";
	}
	return "planet_" + std::to_string(st.desc.seed) + ".awtr";
}

static std::string planet_avox_filename(const PlanetState &st) {
	if (st.has_ex) {
		return "planet_" + std::to_string(st.ex.universe_seed)
			+ "_g" + std::to_string(st.ex.galaxy_id)
			+ "_s" + std::to_string(st.ex.sys_x) + "_" + std::to_string(st.ex.sys_y) + "_" + std::to_string(st.ex.sys_z)
			+ "_p" + std::to_string(st.ex.planet_index) + ".avox";
	}
	return "planet_" + std::to_string(st.desc.seed) + ".avox";
}

static std::string planet_acaps_filename(const PlanetState &st) {
	std::string name = planet_avox_filename(st);
	name.resize(name.size() - 5);
	return name + ".acaps";
}

static std::string planet_abox_filename(const PlanetState &st) {
	std::string name = planet_avox_filename(st);
	name.resize(name.size() - 5);
	return name + ".abox";
}

static void eval_biome_climate_dir(
		const PlanetState &st,
		double ux, double uy, double uz,
		float &out_temp,
		float &out_humidity,
		float &out_continentalness) {
	uint32_t bseed = st.has_ex ? st.ex.biome_seed : (st.desc.seed ^ 0xB10E5EEDu);
	float cont_n = fbm_3d(ux * 2.4, uy * 2.4, uz * 2.4, bseed, 3);
	out_continentalness = std::clamp(cont_n * 0.5f + 0.5f, 0.0f, 1.0f);

	float lat_cold = (float)std::abs(uy); // poles are colder
	float temp_n = fbm_3d(ux * 3.1 + 11.3, uy * 3.1 - 5.7, uz * 3.1 + 2.9, bseed + 131U, 2) * 0.35f;
	float base_temp = 0.72f - lat_cold * 0.65f + temp_n;
	if (st.has_ex) {
		if (st.ex.archetype == 2) base_temp -= 0.55f;      // Ice
		else if (st.ex.archetype == 1) base_temp += 0.35f; // Desert
		else if (st.ex.archetype == 3) base_temp += 0.45f; // Volcanic
	}
	out_temp = std::clamp(base_temp, 0.0f, 1.0f);

	float hum_n = fbm_3d(ux * 3.5 - 7.1, uy * 3.5 + 4.3, uz * 3.5 - 9.2, bseed + 257U, 2) * 0.5f + 0.5f;
	if (st.has_ex && (st.ex.archetype == 1 || st.ex.archetype == 6)) hum_n *= 0.25f;
	out_humidity = std::clamp(hum_n, 0.0f, 1.0f);
}

static std::mutex g_voxel_mutex;
// Serializes astra_voxel_save_region's file writes; never held together with g_voxel_mutex's long work.
static std::mutex g_voxel_io_mutex;
static std::unordered_map<int64_t, PlanetState> g_planets;
static int64_t g_next_planet_id = 1;

// -1 = auto (reads ASTRA_VOXEL_DISABLE_HF_FAST once), 0 = force legacy 3D path, 1 = allow 2D fast path.
static std::atomic<int> g_hf_fast_path_override{ -1 };

static bool hf_fast_path_env_enabled() {
	static const bool enabled = []() {
		const char *env = std::getenv("ASTRA_VOXEL_DISABLE_HF_FAST");
		return !(env && env[0] != '\0' && env[0] != '0');
	}();
	return enabled;
}

static inline bool hf_fast_path_enabled() {
	const int ov = g_hf_fast_path_override.load(std::memory_order_relaxed);
	if (ov >= 0) {
		return ov != 0;
	}
	return hf_fast_path_env_enabled();
}

} // namespace

namespace astra_voxel_internal {

void set_heightfield_fast_path_override(int p_mode) {
	g_hf_fast_path_override.store(p_mode < 0 ? -1 : (p_mode ? 1 : 0), std::memory_order_relaxed);
}

int get_heightfield_fast_path_override() {
	return g_hf_fast_path_override.load(std::memory_order_relaxed);
}

} // namespace astra_voxel_internal

namespace {

static float eval_planet_sdf_unlocked(const PlanetState &st, double wx, double wy, double wz, int32_t *out_mat) {
	const auto &d = st.desc;
	double dx = wx - d.center_x;
	double dy = wy - d.center_y;
	double dz = wz - d.center_z;

	float sdf = 0.0f;
	int32_t mat = 1;

	if (st.shape.shape == ASTRA_VOXEL_SHAPE_SPHERE) {
		double r = std::sqrt(dx * dx + dy * dy + dz * dz);
		double inv_r = r > 1e-6 ? 1.0 / r : 1.0;
		double ux = dx * inv_r;
		double uy = dy * inv_r;
		double uz = dz * inv_r;

		const bool is_micro = d.radius_m < 2000.0;
		const double scale_ratio = is_micro ? std::clamp(d.radius_m / 2000.0, 0.005, 1.0) : 1.0;

		double noise_scale = std::max(1.0, d.radius_m * (double)std::max(1e-5f, d.macro_frequency));
		if (d.radius_m < 500.0) {
			noise_scale = std::clamp(noise_scale, 2.5, 16.0);
		}
		float h = fbm_3d(ux * noise_scale, uy * noise_scale, uz * noise_scale, d.seed, 4);

		float temp = 0.5f, humidity = 0.5f, continentalness = 0.5f;
		float overhang = 0.0f;
		if (st.has_ex) {
			eval_biome_climate_dir(st, ux, uy, uz, temp, humidity, continentalness);
			// Ridged mountain peaks modulated by continentalness
			float ridge = 1.0f - std::abs(fbm_3d(ux * noise_scale * 1.9, uy * noise_scale * 1.9, uz * noise_scale * 1.9, d.seed + 409U, 3));
			float cont_bias = (continentalness - 0.45f) * 0.65f;
			h = h * 0.55f + (ridge * ridge - 0.35f) * 0.45f + cont_bias;
			if (st.ex.overhang_strength > 0.01f) {
				double overhang_freq = is_micro ? (0.018 * std::clamp(2000.0 / d.radius_m, 1.0, 20.0)) : 0.018;
				overhang = fbm_3d(wx * overhang_freq, wy * overhang_freq, wz * overhang_freq, d.seed ^ 0x9E37U, 3)
					* (st.ex.overhang_strength * d.terrain_amplitude_m * 0.22f);
				if (is_micro) {
					float max_overhang = (float)d.radius_m * 0.15f;
					overhang = std::clamp(overhang, -max_overhang, max_overhang);
				}
			}
		}

		double surf_r = d.radius_m + (double)h * (double)d.terrain_amplitude_m + (double)overhang;
		sdf = (float)(r - surf_r);

		float stratum_depth = is_micro ? std::max(0.8f, 8.0f * (float)scale_ratio) : 8.0f;
		mat = (sdf < -stratum_depth) ? 2 : 1; // 1 = regolith/topsoil, 2 = bedrock
		if (st.has_ex && mat == 1) {
			float sea_r = (float)d.radius_m + st.ex.sea_level_offset_m;
			float beach_band = is_micro ? std::max(0.5f, 3.5f * (float)scale_ratio) : 3.5f;
			if (temp < 0.24f) {
				mat = 4; // Snow / Ice
			} else if ((float)r < sea_r + beach_band || (temp > 0.72f && humidity < 0.30f)) {
				mat = 3; // Sand / Sediment
			}
		}

		uint32_t cseed = st.has_ex ? st.ex.cave_seed : (d.seed + 777U);
		float cave_min_depth = is_micro ? std::max(0.5f, 1.5f * (float)scale_ratio) : 1.5f;
		float cave_max_depth = is_micro ? std::min((float)d.radius_m * 0.55f, std::max(3.5f, 140.0f * (float)scale_ratio)) : 140.0f;
		if (d.cave_strength > 0.01f && sdf < -cave_min_depth && sdf > -cave_max_depth) {
			double cave_freq = is_micro ? (0.045 * std::clamp(2000.0 / d.radius_m, 1.0, 12.0)) : 0.045;
			float cave_carve_scale = is_micro ? std::max(2.5f, 18.0f * (float)scale_ratio) : 18.0f;
			float cave_n = value_noise_3d(wx * cave_freq, wy * cave_freq, wz * cave_freq, cseed);
			float thresh = 0.68f - std::clamp(d.cave_strength, 0.0f, 1.0f) * 0.25f;
			if (cave_n > thresh) {
				float cave_sdf = (cave_n - thresh) * cave_carve_scale;
				sdf = std::max(sdf, cave_sdf);
			}
			float deep_thresh = is_micro ? std::max(2.0f, 28.0f * (float)scale_ratio) : 28.0f;
			if (st.has_ex && sdf < -deep_thresh) {
				// Deep cavernous chambers + ore pockets
				double deep_freq = is_micro ? (0.022 * std::clamp(2000.0 / d.radius_m, 1.0, 12.0)) : 0.022;
				float deep_carve_scale = is_micro ? std::max(3.0f, 26.0f * (float)scale_ratio) : 26.0f;
				float deep_n = fbm_3d(wx * deep_freq, wy * deep_freq, wz * deep_freq, cseed ^ 0x55AAU, 2);
				if (deep_n > 0.38f) {
					sdf = std::max(sdf, (deep_n - 0.38f) * deep_carve_scale);
				}
				double ore_freq = is_micro ? (0.14 * std::clamp(2000.0 / d.radius_m, 1.0, 6.0)) : 0.14;
				float ore_n = value_noise_3d(wx * ore_freq, wy * ore_freq, wz * ore_freq, cseed + 991U);
				if (ore_n > 0.78f && sdf < 0.0f) {
					mat = 5; // Deep Ore / Crystal
				}
			}
		}
	} else {
		double base_sdf = 0.0;
		double ref_r = 10.0;

		switch (st.shape.shape) {
			case ASTRA_VOXEL_SHAPE_CAPSULE: {
				double half_len = std::max(0.0, (double)st.shape.param_a);
				double tube_r = std::max(1.0, (double)st.shape.param_b);
				double cy = std::clamp(dy, -half_len, half_len);
				double qy = dy - cy;
				base_sdf = std::sqrt(dx * dx + qy * qy + dz * dz) - tube_r;
				ref_r = tube_r;
				break;
			}
			case ASTRA_VOXEL_SHAPE_DISK: {
				double disk_r = std::max(1.0, (double)st.shape.param_a);
				double half_thick = std::max(0.5, (double)st.shape.param_b);
				double r_xz = std::sqrt(dx * dx + dz * dz);
				double d_r = r_xz - disk_r;
				double d_y = std::abs(dy) - half_thick;
				base_sdf = std::min(std::max(d_r, d_y), 0.0)
					+ std::sqrt(std::max(d_r, 0.0) * std::max(d_r, 0.0) + std::max(d_y, 0.0) * std::max(d_y, 0.0));
				ref_r = std::min(disk_r, half_thick * 2.0);
				break;
			}
			case ASTRA_VOXEL_SHAPE_TORUS: {
				double major_r = std::max(2.0, (double)st.shape.param_a);
				double minor_r = std::max(0.5, std::min(major_r * 0.9, (double)st.shape.param_b));
				double r_xz = std::sqrt(dx * dx + dz * dz);
				double qx = r_xz - major_r;
				base_sdf = std::sqrt(qx * qx + dy * dy) - minor_r;
				ref_r = minor_r;
				break;
			}
			case ASTRA_VOXEL_SHAPE_HOLLOW_SHELL: {
				double outer_r = std::max(2.0, (double)st.shape.param_a);
				double thickness = std::clamp((double)st.shape.param_b, 0.5, outer_r - 1.0);
				double inner_r = outer_r - thickness;
				double r = std::sqrt(dx * dx + dy * dy + dz * dz);
				base_sdf = std::max(r - outer_r, inner_r - r);
				ref_r = thickness * 0.5;
				break;
			}
			default: {
				double r = std::sqrt(dx * dx + dy * dy + dz * dz);
				base_sdf = r - std::max(1.0, d.radius_m);
				ref_r = std::max(1.0, d.radius_m);
				break;
			}
		}

		// Subtle radius-relative fBM surface relief so exotic satellites have organic terrain without collapsing thin features.
		double inv_ref = 1.0 / std::max(1.0, ref_r);
		double nfreq = std::clamp((double)std::max(1e-5f, d.macro_frequency) * std::max(1.0, ref_r), 0.5, 8.0) * inv_ref;
		float h = fbm_3d(dx * nfreq, dy * nfreq, dz * nfreq, d.seed, 4);
		double max_amp = ref_r * 0.25;
		double amp = std::min((double)std::max(0.0f, d.terrain_amplitude_m), max_amp);
		sdf = (float)(base_sdf - (double)h * amp);

		const double scale_ratio = std::clamp(ref_r / 2000.0, 0.005, 1.0);
		float stratum_depth = std::max(0.8f, 8.0f * (float)scale_ratio);
		mat = (sdf < -stratum_depth) ? 2 : 1;

		if (d.cave_strength > 0.01f && sdf < -std::max(0.5f, 1.5f * (float)scale_ratio) && sdf > -(float)(ref_r * 0.8)) {
			uint32_t cseed = st.has_ex ? st.ex.cave_seed : (d.seed + 777U);
			double cave_freq = 0.045 * std::clamp(2000.0 / std::max(1.0, ref_r), 1.0, 12.0);
			float cave_carve_scale = std::max(2.5f, 18.0f * (float)scale_ratio);
			float cave_n = value_noise_3d(wx * cave_freq, wy * cave_freq, wz * cave_freq, cseed);
			float thresh = 0.68f - std::clamp(d.cave_strength, 0.0f, 1.0f) * 0.25f;
			if (cave_n > thresh) {
				sdf = std::max(sdf, (cave_n - thresh) * cave_carve_scale);
			}
		}
	}

	double cs0 = (double)std::max(4, d.chunk_span) * (double)std::max(0.25f, d.base_voxel_size_m);
	AstraVoxelChunkKey key0{
		0,
		(int64_t)std::floor(wx / cs0),
		(int64_t)std::floor(wy / cs0),
		(int64_t)std::floor(wz / cs0),
	};
	const float natural_sdf = sdf;
	const int32_t natural_mat = mat;
	auto it = st.chunk_edit_indices.find(key0);
	if (it != st.chunk_edit_indices.end()) {
		for (size_t idx : it->second) {
			sdf = apply_edit_op(st.edits[idx], sdf, natural_sdf, wx, wy, wz, mat);
			if (mat == 0) {
				mat = natural_mat;
			}
		}
	}

	auto cap_it = st.chunk_capsule_indices.find(key0);
	if (cap_it != st.chunk_capsule_indices.end()) {
		for (size_t idx : cap_it->second) {
			sdf = apply_capsule_edit_op(st.capsule_edits[idx], sdf, wx, wy, wz, mat);
		}
	}

	auto box_it = st.chunk_box_indices.find(key0);
	if (box_it != st.chunk_box_indices.end()) {
		for (size_t idx : box_it->second) {
			sdf = apply_box_edit_op(st.box_edits[idx], sdf, wx, wy, wz, mat);
		}
	}

	if (out_mat) {
		*out_mat = mat;
	}
	return sdf;
}

static Vec3f eval_gradient_unlocked(const PlanetState &st, double wx, double wy, double wz, float eps) {
	float gx = eval_planet_sdf_unlocked(st, wx + eps, wy, wz, nullptr) - eval_planet_sdf_unlocked(st, wx - eps, wy, wz, nullptr);
	float gy = eval_planet_sdf_unlocked(st, wx, wy + eps, wz, nullptr) - eval_planet_sdf_unlocked(st, wx, wy - eps, wz, nullptr);
	float gz = eval_planet_sdf_unlocked(st, wx, wy, wz + eps, nullptr) - eval_planet_sdf_unlocked(st, wx, wy, wz - eps, nullptr);
	float len = std::sqrt(gx * gx + gy * gy + gz * gz);
	if (len < 1e-6f) {
		return { 0.0f, 1.0f, 0.0f };
	}
	return { gx / len, gy / len, gz / len };
}

static float eval_cavity_ao_unlocked(const PlanetState &st, double wx, double wy, double wz, Vec3f n, float step_m) {
	float ao = 1.0f;
	for (int tap = 1; tap <= 4; ++tap) {
		float dist = (float)tap * step_m * 0.75f;
		float s = eval_planet_sdf_unlocked(st, wx + n.x * dist, wy + n.y * dist, wz + n.z * dist, nullptr);
		if (s < dist * 0.7f) {
			ao -= (dist * 0.7f - std::max(0.0f, s)) / (dist * 4.5f);
		}
	}
	return std::clamp(ao, 0.15f, 1.0f);
}

// Level-0 chunks an edit can change, in the chunk grid of eval_planet_sdf_unlocked's key0.
struct ChunkRange {
	int64_t x0, x1, y0, y1, z0, z1;
	bool overlaps(const ChunkRange &o) const {
		return x0 <= o.x1 && o.x0 <= x1 && y0 <= o.y1 && o.y0 <= y1 && z0 <= o.z1 && o.z0 <= z1;
	}
	ChunkRange clipped(const ChunkRange &o) const {
		return { std::max(x0, o.x0), std::min(x1, o.x1), std::max(y0, o.y0), std::min(y1, o.y1), std::max(z0, o.z0), std::min(z1, o.z1) };
	}
};

static double level0_chunk_m(const PlanetState &st) {
	return (double)std::max(4, st.desc.chunk_span) * (double)std::max(0.25f, st.desc.base_voxel_size_m);
}

static ChunkRange chunk_range_of_box(double cs0, double min_x, double min_y, double min_z, double max_x, double max_y, double max_z) {
	return {
		(int64_t)std::floor(min_x / cs0), (int64_t)std::floor(max_x / cs0),
		(int64_t)std::floor(min_y / cs0), (int64_t)std::floor(max_y / cs0),
		(int64_t)std::floor(min_z / cs0), (int64_t)std::floor(max_z / cs0),
	};
}

static ChunkRange sphere_edit_range(double cs0, const AstraVoxelEditOp &op) {
	double pad = (double)op.radius_m + (double)op.smoothness_m + cs0 * 0.25;
	return chunk_range_of_box(cs0, op.center_x - pad, op.center_y - pad, op.center_z - pad, op.center_x + pad, op.center_y + pad, op.center_z + pad);
}

// A capsule changes the SDF only within radius (plus up to 14 % fracture noise) + smoothness of its segment; a
// quarter chunk more, as for spheres.
static ChunkRange capsule_edit_range(double cs0, const AstraVoxelCapsuleEditOp &op) {
	double pad = (double)op.radius_m * 1.15 + (double)op.smoothness_m + cs0 * 0.25;
	return chunk_range_of_box(cs0,
			std::min(op.x1, op.x2) - pad, std::min(op.y1, op.y2) - pad, std::min(op.z1, op.z2) - pad,
			std::max(op.x1, op.x2) + pad, std::max(op.y1, op.y2) + pad, std::max(op.z1, op.z2) + pad);
}

// The half-diagonal bounds the box under any yaw.
static ChunkRange box_edit_range(double cs0, const AstraVoxelBoxEditOp &op) {
	double half = std::sqrt((double)op.half_x * op.half_x + (double)op.half_y * op.half_y + (double)op.half_z * op.half_z);
	double pad = half + (double)op.smoothness_m + cs0 * 0.25;
	return chunk_range_of_box(cs0, op.center_x - pad, op.center_y - pad, op.center_z - pad, op.center_x + pad, op.center_y + pad, op.center_z + pad);
}

using ChunkIndex = std::unordered_map<AstraVoxelChunkKey, std::vector<size_t>, ChunkKeyHash, ChunkKeyEq>;

static void index_range(ChunkIndex &r_index, const ChunkRange &p_range, size_t p_edit_idx) {
	for (int64_t cz = p_range.z0; cz <= p_range.z1; ++cz) {
		for (int64_t cy = p_range.y0; cy <= p_range.y1; ++cy) {
			for (int64_t cx = p_range.x0; cx <= p_range.x1; ++cx) {
				r_index[AstraVoxelChunkKey{ 0, cx, cy, cz }].push_back(p_edit_idx);
			}
		}
	}
}

static void index_edit_to_chunks(PlanetState &st, size_t edit_idx) {
	index_range(st.chunk_edit_indices, sphere_edit_range(level0_chunk_m(st), st.edits[edit_idx]), edit_idx);
}

static void index_capsule_to_chunks(PlanetState &st, size_t edit_idx) {
	index_range(st.chunk_capsule_indices, capsule_edit_range(level0_chunk_m(st), st.capsule_edits[edit_idx]), edit_idx);
}

static void index_box_to_chunks(PlanetState &st, size_t edit_idx) {
	index_range(st.chunk_box_indices, box_edit_range(level0_chunk_m(st), st.box_edits[edit_idx]), edit_idx);
}

// Copies what SDF samples inside [min, max] read from a planet: its descriptors and the edits whose chunk range
// overlaps the level-0 chunks the box touches, re-indexed for those chunks only, in their original order. For any
// point inside the box, eval_planet_sdf_unlocked on the copy finds exactly the edits it finds on the planet, so the
// result is the same. Holds g_voxel_mutex only for the copy: meshing then runs without it, and other threads
// (the main thread's edits and queries, other chunk meshes) don't wait for it.
static bool snapshot_planet_region(int64_t planet_id, double min_x, double min_y, double min_z, double max_x, double max_y, double max_z, PlanetState &r_out) {
	std::lock_guard<std::mutex> lock(g_voxel_mutex);
	auto it = g_planets.find(planet_id);
	if (it == g_planets.end()) {
		return false;
	}
	const PlanetState &st = it->second;
	r_out.desc = st.desc;
	r_out.has_ex = st.has_ex;
	r_out.ex = st.ex;
	r_out.shape = st.shape;
	const double cs0 = level0_chunk_m(st);
	const ChunkRange region = chunk_range_of_box(cs0, min_x, min_y, min_z, max_x, max_y, max_z);
	for (const AstraVoxelEditOp &op : st.edits) {
		const ChunkRange r = sphere_edit_range(cs0, op);
		if (r.overlaps(region)) {
			r_out.edits.push_back(op);
			index_range(r_out.chunk_edit_indices, r.clipped(region), r_out.edits.size() - 1);
		}
	}
	for (const AstraVoxelCapsuleEditOp &op : st.capsule_edits) {
		const ChunkRange r = capsule_edit_range(cs0, op);
		if (r.overlaps(region)) {
			r_out.capsule_edits.push_back(op);
			index_range(r_out.chunk_capsule_indices, r.clipped(region), r_out.capsule_edits.size() - 1);
		}
	}
	for (const AstraVoxelBoxEditOp &op : st.box_edits) {
		const ChunkRange r = box_edit_range(cs0, op);
		if (r.overlaps(region)) {
			r_out.box_edits.push_back(op);
			index_range(r_out.chunk_box_indices, r.clipped(region), r_out.box_edits.size() - 1);
		}
	}
	return true;
}

} // namespace

extern "C" {

ASTRA_VOXEL_API int32_t ASTRA_VOXEL_CALL astra_voxel_abi_version(void) {
	return 4;
}

ASTRA_VOXEL_API int64_t ASTRA_VOXEL_CALL astra_voxel_create_planet(const AstraVoxelPlanetDesc *desc) {
	if (!desc) return 0;
	std::lock_guard<std::mutex> lock(g_voxel_mutex);
	int64_t id = g_next_planet_id++;
	PlanetState st;
	st.desc = *desc;
	if (st.desc.chunk_span < 4) st.desc.chunk_span = 16;
	if (st.desc.base_voxel_size_m <= 0.05f) st.desc.base_voxel_size_m = 1.0f;
	if (st.desc.radius_m <= 0.0) st.desc.radius_m = 6371000.0;
	else if (st.desc.radius_m < 10.0) st.desc.radius_m = 10.0;
	g_planets.emplace(id, std::move(st));
	return id;
}

ASTRA_VOXEL_API void ASTRA_VOXEL_CALL astra_voxel_update_planet(int64_t planet_id, const AstraVoxelPlanetDesc *desc) {
	if (!desc || planet_id <= 0) return;
	std::lock_guard<std::mutex> lock(g_voxel_mutex);
	auto it = g_planets.find(planet_id);
	if (it != g_planets.end()) {
		it->second.desc = *desc;
	}
}

ASTRA_VOXEL_API int64_t ASTRA_VOXEL_CALL astra_voxel_create_planet_ex(const AstraVoxelPlanetExDesc *desc) {
	if (!desc) return 0;
	std::lock_guard<std::mutex> lock(g_voxel_mutex);
	int64_t id = g_next_planet_id++;
	PlanetState st;
	st.desc = desc->base;
	if (st.desc.chunk_span < 4) st.desc.chunk_span = 16;
	if (st.desc.base_voxel_size_m <= 0.05f) st.desc.base_voxel_size_m = 1.0f;
	if (st.desc.radius_m <= 0.0) st.desc.radius_m = 6371000.0;
	else if (st.desc.radius_m < 10.0) st.desc.radius_m = 10.0;
	st.has_ex = true;
	st.ex = *desc;
	st.ex.base = st.desc;
	g_planets.emplace(id, std::move(st));
	return id;
}

ASTRA_VOXEL_API void ASTRA_VOXEL_CALL astra_voxel_update_planet_ex(int64_t planet_id, const AstraVoxelPlanetExDesc *desc) {
	if (!desc || planet_id <= 0) return;
	std::lock_guard<std::mutex> lock(g_voxel_mutex);
	auto it = g_planets.find(planet_id);
	if (it != g_planets.end()) {
		it->second.desc = desc->base;
		it->second.has_ex = true;
		it->second.ex = *desc;
	}
}

ASTRA_VOXEL_API int32_t ASTRA_VOXEL_CALL astra_voxel_set_planet_shape(int64_t planet_id, const AstraVoxelBodyShapeDesc *shape) {
	if (planet_id <= 0 || !shape || shape->shape < ASTRA_VOXEL_SHAPE_SPHERE || shape->shape > ASTRA_VOXEL_SHAPE_HOLLOW_SHELL) {
		return 0;
	}
	std::lock_guard<std::mutex> lock(g_voxel_mutex);
	auto it = g_planets.find(planet_id);
	if (it == g_planets.end()) {
		return 0;
	}
	it->second.shape = *shape;
	return 1;
}

ASTRA_VOXEL_API int32_t ASTRA_VOXEL_CALL astra_voxel_sample_biome(
		int64_t planet_id,
		double world_x,
		double world_y,
		double world_z,
		float *out_temperature,
		float *out_humidity,
		float *out_continentalness) {
	std::lock_guard<std::mutex> lock(g_voxel_mutex);
	auto it = g_planets.find(planet_id);
	if (it == g_planets.end()) return 0;
	const PlanetState &st = it->second;
	double dx = world_x - st.desc.center_x;
	double dy = world_y - st.desc.center_y;
	double dz = world_z - st.desc.center_z;
	double r = std::sqrt(dx * dx + dy * dy + dz * dz);
	double inv_r = r > 1e-6 ? 1.0 / r : 1.0;
	float t = 0.5f, h = 0.5f, c = 0.5f;
	eval_biome_climate_dir(st, dx * inv_r, dy * inv_r, dz * inv_r, t, h, c);
	if (out_temperature) *out_temperature = t;
	if (out_humidity) *out_humidity = h;
	if (out_continentalness) *out_continentalness = c;
	if (t < 0.24f) return 4; // Cryo / Polar
	if (c < 0.35f) return 3; // Basin / Ocean
	if (t > 0.72f && h < 0.30f) return 2; // Canyon / Mesa
	if (c > 0.70f) return 1; // Highlands / Peaks
	return 0; // Plains / Lush
}

ASTRA_VOXEL_API void ASTRA_VOXEL_CALL astra_voxel_destroy_planet(int64_t planet_id) {
	std::lock_guard<std::mutex> lock(g_voxel_mutex);
	g_planets.erase(planet_id);
}

ASTRA_VOXEL_API void ASTRA_VOXEL_CALL astra_voxel_clear_planets(void) {
	std::lock_guard<std::mutex> lock(g_voxel_mutex);
	g_planets.clear();
}

ASTRA_VOXEL_API float ASTRA_VOXEL_CALL astra_voxel_evaluate_sdf(
		int64_t planet_id,
		double world_x,
		double world_y,
		double world_z,
		int32_t *out_material_id) {
	std::lock_guard<std::mutex> lock(g_voxel_mutex);
	auto it = g_planets.find(planet_id);
	if (it == g_planets.end()) {
		if (out_material_id) *out_material_id = 0;
		return 1000.0f;
	}
	return eval_planet_sdf_unlocked(it->second, world_x, world_y, world_z, out_material_id);
}

ASTRA_VOXEL_API int32_t ASTRA_VOXEL_CALL astra_voxel_apply_edit(
		int64_t planet_id,
		const AstraVoxelEditOp *op,
		AstraVoxelChunkKey *out_touched_chunks,
		int32_t max_touched) {
	if (!op || planet_id <= 0) return 0;
	std::lock_guard<std::mutex> lock(g_voxel_mutex);
	auto it = g_planets.find(planet_id);
	if (it == g_planets.end()) return 0;

	PlanetState &st = it->second;
	size_t idx = st.edits.size();
	st.edits.push_back(*op);
	index_edit_to_chunks(st, idx);

	double cs0 = (double)st.desc.chunk_span * (double)st.desc.base_voxel_size_m;
	double pad = (double)op->radius_m + (double)op->smoothness_m + cs0 * 0.25;
	int64_t x0 = (int64_t)std::floor((op->center_x - pad) / cs0);
	int64_t x1 = (int64_t)std::floor((op->center_x + pad) / cs0);
	int64_t y0 = (int64_t)std::floor((op->center_y - pad) / cs0);
	int64_t y1 = (int64_t)std::floor((op->center_y + pad) / cs0);
	int64_t z0 = (int64_t)std::floor((op->center_z - pad) / cs0);
	int64_t z1 = (int64_t)std::floor((op->center_z + pad) / cs0);

	int32_t written = 0;
	for (int64_t cz = z0; cz <= z1; ++cz) {
		for (int64_t cy = y0; cy <= y1; ++cy) {
			for (int64_t cx = x0; cx <= x1; ++cx) {
				if (out_touched_chunks && written < max_touched) {
					out_touched_chunks[written] = AstraVoxelChunkKey{ 0, cx, cy, cz };
				}
				written++;
			}
		}
	}
	return written;
}

ASTRA_VOXEL_API int32_t ASTRA_VOXEL_CALL astra_voxel_apply_box_edit(
		int64_t planet_id,
		const AstraVoxelBoxEditOp *op,
		AstraVoxelChunkKey *out_touched_chunks,
		int32_t max_touched) {
	if (!op || planet_id <= 0) return 0;
	std::lock_guard<std::mutex> lock(g_voxel_mutex);
	auto it = g_planets.find(planet_id);
	if (it == g_planets.end()) return 0;

	PlanetState &st = it->second;
	st.box_edits.push_back(*op);
	index_box_to_chunks(st, st.box_edits.size() - 1);

	double cs0 = (double)std::max(4, st.desc.chunk_span) * (double)std::max(0.25f, st.desc.base_voxel_size_m);
	double pad = (double)std::max(op->half_x, std::max(op->half_y, op->half_z)) + (double)op->smoothness_m + cs0 * 0.25;
	double min_x = op->center_x - pad;
	double max_x = op->center_x + pad;
	double min_y = op->center_y - pad;
	double max_y = op->center_y + pad;
	double min_z = op->center_z - pad;
	double max_z = op->center_z + pad;

	int64_t x0 = (int64_t)std::floor(min_x / cs0);
	int64_t x1 = (int64_t)std::floor(max_x / cs0);
	int64_t y0 = (int64_t)std::floor(min_y / cs0);
	int64_t y1 = (int64_t)std::floor(max_y / cs0);
	int64_t z0 = (int64_t)std::floor(min_z / cs0);
	int64_t z1 = (int64_t)std::floor(max_z / cs0);

	int32_t count = 0;
	for (int64_t cx = x0; cx <= x1; ++cx) {
		for (int64_t cy = y0; cy <= y1; ++cy) {
			for (int64_t cz = z0; cz <= z1; ++cz) {
				if (out_touched_chunks && count < max_touched) {
					out_touched_chunks[count] = AstraVoxelChunkKey{ 0, cx, cy, cz };
				}
				count++;
			}
		}
	}
	return count;
}

ASTRA_VOXEL_API int32_t ASTRA_VOXEL_CALL astra_voxel_apply_capsule_edit(
		int64_t planet_id,
		const AstraVoxelCapsuleEditOp *op,
		AstraVoxelChunkKey *out_touched_chunks,
		int32_t max_touched) {
	if (!op || planet_id <= 0) return 0;
	std::lock_guard<std::mutex> lock(g_voxel_mutex);
	auto it = g_planets.find(planet_id);
	if (it == g_planets.end()) return 0;

	PlanetState &st = it->second;
	st.capsule_edits.push_back(*op);
	index_capsule_to_chunks(st, st.capsule_edits.size() - 1);

	double cs0 = (double)std::max(4, st.desc.chunk_span) * (double)std::max(0.25f, st.desc.base_voxel_size_m);
	double pad = (double)op->radius_m + (double)op->smoothness_m + cs0 * 0.25;
	double min_x = std::min(op->x1, op->x2) - pad;
	double max_x = std::max(op->x1, op->x2) + pad;
	double min_y = std::min(op->y1, op->y2) - pad;
	double max_y = std::max(op->y1, op->y2) + pad;
	double min_z = std::min(op->z1, op->z2) - pad;
	double max_z = std::max(op->z1, op->z2) + pad;

	int64_t x0 = (int64_t)std::floor(min_x / cs0);
	int64_t x1 = (int64_t)std::floor(max_x / cs0);
	int64_t y0 = (int64_t)std::floor(min_y / cs0);
	int64_t y1 = (int64_t)std::floor(max_y / cs0);
	int64_t z0 = (int64_t)std::floor(min_z / cs0);
	int64_t z1 = (int64_t)std::floor(max_z / cs0);

	int32_t written = 0;
	for (int64_t cz = z0; cz <= z1; ++cz) {
		for (int64_t cy = y0; cy <= y1; ++cy) {
			for (int64_t cx = x0; cx <= x1; ++cx) {
				if (out_touched_chunks && written < max_touched) {
					out_touched_chunks[written] = AstraVoxelChunkKey{ 0, cx, cy, cz };
				}
				written++;
			}
		}
	}
	return written;
}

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
		int32_t max_heightmap_samples) {
	if (out_vert_count) *out_vert_count = 0;
	if (out_index_count) *out_index_count = 0;
	if (out_collider_float_count) *out_collider_float_count = 0;

	// A chunk of N cells per side arrives as N + 2 padded samples, one per cell centre including
	// the border cells. The mesh puts one cell between every neighbouring pair of samples, so it
	// meshes N + 1 cells per side (one per chunk corner) and its heightmap has N + 1 samples per
	// side. Every size below follows desc->padded_side instead of assuming 16 cells (side 18).
	constexpr int32_t kMinPaddedSide = 18; // 16 cells per side
	constexpr int32_t kMaxPaddedSide = 66; // 64 cells per side; also sizes the fixed-size skirt arrays

	if (!desc || desc->padded_side < kMinPaddedSide || desc->padded_side > kMaxPaddedSide ||
			!desc->heights || !desc->material_ids || !desc->packed_rgb8 ||
			!out_verts || !out_indices || max_verts <= 0 || max_indices <= 0 || desc->voxel_size_m <= 0.0f) {
		return 0;
	}

	const int32_t side = desc->padded_side; // padded samples per side (N + 2)
	const int32_t cells_xz = side - 1; // cells meshed per side, one per chunk corner (N + 1)
	const int32_t heightmap_side = side - 1; // heightmap samples per side, one per chunk corner (N + 1)
	const int32_t chunk_cells = side - 2; // cells per side of the chunk itself (N)

	// Output capacities are checked before anything is written, so a rejected call leaves every
	// caller buffer untouched and reports zero counts. An output that was asked for must have room
	// for at least its smallest useful result; larger outputs stop at the end of their buffer.
	if (desc->extract_heightmap != 0 &&
			(!out_heightmap || max_heightmap_samples < heightmap_side * heightmap_side)) {
		return 0;
	}
	if (desc->extract_collider_faces != 0 &&
			(!out_collider_xyz || max_collider_floats < 9)) {
		return 0;
	}

	const float step = desc->voxel_size_m;
	const int32_t lod = std::clamp(desc->lod, 0, 6);
	const double origin_x = (double)desc->cx * (double)chunk_cells * (double)step;
	const double origin_z = (double)desc->cz * (double)chunk_cells * (double)step;
	const double bounds_min_x = origin_x - (double)step;
	const double bounds_max_x = origin_x + (double)cells_xz * (double)step;
	const double bounds_min_z = origin_z - (double)step;
	const double bounds_max_z = origin_z + (double)cells_xz * (double)step;

	std::vector<AstraVoxelEditOp> edits;
	std::vector<AstraVoxelCapsuleEditOp> capsules;
	if (desc->planet_id > 0) {
		std::lock_guard<std::mutex> lock(g_voxel_mutex);
		auto it = g_planets.find(desc->planet_id);
		if (it != g_planets.end()) {
			const PlanetState &st = it->second;
			for (const AstraVoxelEditOp &op : st.edits) {
				double pad = (double)op.radius_m + (double)op.smoothness_m + 2.0;
				if ((double)op.center_x + pad < bounds_min_x || (double)op.center_x - pad > bounds_max_x) continue;
				if ((double)op.center_z + pad < bounds_min_z || (double)op.center_z - pad > bounds_max_z) continue;
				edits.push_back(op);
			}
			for (const AstraVoxelCapsuleEditOp &cap : st.capsule_edits) {
				double pad = (double)cap.radius_m + (double)cap.smoothness_m + 2.0;
				double cap_min_x = std::min(cap.x1, cap.x2) - pad;
				double cap_max_x = std::max(cap.x1, cap.x2) + pad;
				double cap_min_z = std::min(cap.z1, cap.z2) - pad;
				double cap_max_z = std::max(cap.z1, cap.z2) + pad;
				if (cap_max_x < bounds_min_x || cap_min_x > bounds_max_x) continue;
				if (cap_max_z < bounds_min_z || cap_min_z > bounds_max_z) continue;
				capsules.push_back(cap);
			}
		}
	}

	float min_h = desc->heights[0];
	float max_h = desc->heights[0];
	for (int32_t i = 1; i < side * side; ++i) {
		min_h = std::min(min_h, desc->heights[i]);
		max_h = std::max(max_h, desc->heights[i]);
	}
	for (const AstraVoxelEditOp &op : edits) {
		float pad = op.radius_m + op.smoothness_m + 2.0f;
		min_h = std::min(min_h, (float)op.center_y - pad);
		max_h = std::max(max_h, (float)op.center_y + pad);
	}
	for (const AstraVoxelCapsuleEditOp &cap : capsules) {
		float pad = cap.radius_m + cap.smoothness_m + 2.0f;
		min_h = std::min(min_h, (float)std::min(cap.y1, cap.y2) - pad);
		max_h = std::max(max_h, (float)std::max(cap.y1, cap.y2) + pad);
	}

	float v_step = std::max(1.0f, step * 0.75f);
	float pad_meters = std::max(5.0f, v_step * 3.0f);
	float y_base = std::floor((min_h - pad_meters) / v_step) * v_step;
	float y_top = std::ceil((max_h + pad_meters) / v_step) * v_step;
	int64_t y_corners = std::clamp<int64_t>((int64_t)std::ceil((y_top - y_base) / v_step) + 1, 4, 96);
	if (y_corners == 96) {
		v_step = std::max(v_step, (y_top - y_base) / 95.0f);
	}

	auto height_node = [&](int32_t ix, int32_t iz) -> float {
		ix = std::clamp(ix, 0, side - 1);
		iz = std::clamp(iz, 0, side - 1);
		return desc->heights[(size_t)(iz * side + ix)];
	};
	auto color_at = [&](int32_t ix, int32_t iz) -> uint32_t {
		ix = std::clamp(ix, 0, side - 1);
		iz = std::clamp(iz, 0, side - 1);
		return desc->packed_rgb8[(size_t)(iz * side + ix)];
	};

	static const int32_t edges[12][2][3] = {
		{ { 0, 0, 0 }, { 1, 0, 0 } }, { { 0, 1, 0 }, { 1, 1, 0 } }, { { 0, 0, 1 }, { 1, 0, 1 } }, { { 0, 1, 1 }, { 1, 1, 1 } },
		{ { 0, 0, 0 }, { 0, 1, 0 } }, { { 1, 0, 0 }, { 1, 1, 0 } }, { { 0, 0, 1 }, { 0, 1, 1 } }, { { 1, 0, 1 }, { 1, 1, 1 } },
		{ { 0, 0, 0 }, { 0, 0, 1 } }, { { 1, 0, 0 }, { 1, 0, 1 } }, { { 0, 1, 0 }, { 0, 1, 1 } }, { { 1, 1, 0 }, { 1, 1, 1 } }
	};

	const int64_t cells_y = y_corners - 1;
	int32_t v_count = 0;
	int32_t i_count = 0;
	int32_t collider_floats = 0;
	const bool collect_collider = desc->extract_collider_faces != 0 && out_collider_xyz != nullptr && max_collider_floats >= 9;

	// Each "room left" test is written as a subtraction so that it cannot overflow int32.
	auto push_collider_tri = [&](const AstraVoxelVertex &a, const AstraVoxelVertex &b, const AstraVoxelVertex &c) {
		if (!collect_collider || max_collider_floats - collider_floats < 9) return;
		float *dst = out_collider_xyz + collider_floats;
		dst[0] = a.px; dst[1] = a.py; dst[2] = a.pz;
		dst[3] = b.px; dst[4] = b.py; dst[5] = b.pz;
		dst[6] = c.px; dst[7] = c.py; dst[8] = c.pz;
		collider_floats += 9;
	};
	auto emit_tri = [&](int32_t a, int32_t b, int32_t c, bool add_collider) {
		if (a < 0 || b < 0 || c < 0) return;
		if (max_indices - i_count < 3) return;
		out_indices[i_count++] = a;
		out_indices[i_count++] = b;
		out_indices[i_count++] = c;
		if (add_collider) {
			push_collider_tri(out_verts[a], out_verts[b], out_verts[c]);
		}
	};
	auto emit_quad = [&](int32_t a, int32_t b, int32_t c, int32_t d, float nrm_x, float nrm_y, float nrm_z, bool add_collider) {
		if (a < 0 || b < 0 || c < 0 || d < 0) return;
		if (i_count + 6 > max_indices) return;
		if (max_indices - i_count < 6) return;
		const AstraVoxelVertex &p0 = out_verts[a];
		const AstraVoxelVertex &p1 = out_verts[b];
		const AstraVoxelVertex &p2 = out_verts[c];
		float e1x = p2.px - p0.px, e1y = p2.py - p0.py, e1z = p2.pz - p0.pz;
		float e2x = p1.px - p0.px, e2y = p1.py - p0.py, e2z = p1.pz - p0.pz;
		float cx_ = e1y * e2z - e1z * e2y;
		float cy_ = e1z * e2x - e1x * e2z;
		float cz_ = e1x * e2y - e1y * e2x;
		bool flip = (cx_ * nrm_x + cy_ * nrm_y + cz_ * nrm_z) < 0.0f;
		if (!flip) {
			emit_tri(a, b, c, add_collider);
			emit_tri(a, c, d, add_collider);
		} else {
			emit_tri(a, c, b, add_collider);
			emit_tri(a, d, c, add_collider);
		}
	};
	auto emit_surface_quad = [&](int32_t a, int32_t b, int32_t c, int32_t d) {
		float nx = 0.0f, ny = 0.0f, nz = 0.0f;
		const int32_t ids[4] = { a, b, c, d };
		for (int32_t idx : ids) {
			if (idx < 0) continue;
			nx += out_verts[idx].nx;
			ny += out_verts[idx].ny;
			nz += out_verts[idx].nz;
		}
		float nl = std::sqrt(nx * nx + ny * ny + nz * nz);
		if (nl > 1e-6f) {
			nx /= nl;
			ny /= nl;
			nz /= nl;
		} else {
			nx = 0.0f;
			ny = 1.0f;
			nz = 0.0f;
		}
		emit_quad(a, b, c, d, nx, ny, nz, true);
	};

	// Fast 2D column path for unedited chunks with no overhang noise anywhere in the chunk.
	// It produces bit-identical output (vertex/index/collider order, normals, colors, UVs, skirts,
	// heightmap, and buffer-limit truncation) without allocating or filling the 3D SDF grid.
	bool use_fast_path = edits.empty() && capsules.empty() && hf_fast_path_enabled() &&
			std::isfinite(min_h) && std::isfinite(max_h) && std::isfinite(v_step) &&
			std::isfinite(y_base) && std::isfinite(y_top) && v_step > 0.0f &&
			std::abs((double)y_base) < 1e12 && std::abs((double)y_top) < 1e12;
	if (use_fast_path) {
		for (int32_t i = 0; i < side * side; ++i) {
			const float h = desc->heights[i];
			if (!std::isfinite(h) || std::abs((double)h) >= 1e12) {
				use_fast_path = false;
				break;
			}
		}
	}
	if (use_fast_path && lod <= 2) {
		const float two_step = 2.0f * step;
		const float slope_guard = 0.3499f * two_step;
		const float slope_guard_sq = slope_guard * slope_guard;
		for (int32_t gz = 0; gz < side && use_fast_path; ++gz) {
			const int32_t zm = std::max(0, gz - 1);
			const int32_t zp = std::min(side - 1, gz + 1);
			const float *row_c = desc->heights + (size_t)gz * (size_t)side;
			const float *row_m = desc->heights + (size_t)zm * (size_t)side;
			const float *row_p = desc->heights + (size_t)zp * (size_t)side;
			for (int32_t gx = 0; gx < side; ++gx) {
				const int32_t xm = std::max(0, gx - 1);
				const int32_t xp = std::min(side - 1, gx + 1);
				const float dhx = row_c[xp] - row_c[xm];
				const float dhz = row_p[gx] - row_m[gx];
				const float d2 = dhx * dhx + dhz * dhz;
				if (!(d2 < slope_guard_sq)) {
					const float slope_mag = std::sqrt(d2) / two_step;
					if (!std::isfinite(slope_mag) || std::clamp((slope_mag - 0.35f) * 1.4f, 0.0f, 1.0f) > 0.001f) {
						use_fast_path = false;
						break;
					}
				}
			}
		}
	}

	if (use_fast_path) {
		static const float kByteToFloat[256] = {
			#define ASTRA_B2F16(o) \
				(float)((o) + 0) / 255.0f, (float)((o) + 1) / 255.0f, (float)((o) + 2) / 255.0f, (float)((o) + 3) / 255.0f, \
				(float)((o) + 4) / 255.0f, (float)((o) + 5) / 255.0f, (float)((o) + 6) / 255.0f, (float)((o) + 7) / 255.0f, \
				(float)((o) + 8) / 255.0f, (float)((o) + 9) / 255.0f, (float)((o) + 10) / 255.0f, (float)((o) + 11) / 255.0f, \
				(float)((o) + 12) / 255.0f, (float)((o) + 13) / 255.0f, (float)((o) + 14) / 255.0f, (float)((o) + 15) / 255.0f
			ASTRA_B2F16(0), ASTRA_B2F16(16), ASTRA_B2F16(32), ASTRA_B2F16(48),
			ASTRA_B2F16(64), ASTRA_B2F16(80), ASTRA_B2F16(96), ASTRA_B2F16(112),
			ASTRA_B2F16(128), ASTRA_B2F16(144), ASTRA_B2F16(160), ASTRA_B2F16(176),
			ASTRA_B2F16(192), ASTRA_B2F16(208), ASTRA_B2F16(224), ASTRA_B2F16(240)
			#undef ASTRA_B2F16
		};
		constexpr int32_t kMaxCols = kMaxPaddedSide * kMaxPaddedSide;
		constexpr int32_t kMaxCells = (kMaxPaddedSide - 1) * (kMaxPaddedSide - 1);
		constexpr int32_t kMaxY = 96;
		const int32_t yc = (int32_t)y_corners;
		const int32_t cy_count = (int32_t)cells_y;
		const double wy_base = (double)y_base;
		const double dv_step = (double)v_step;
		const float *heights = desc->heights;
		const uint8_t *materials = desc->material_ids;
		const uint32_t *colors = desc->packed_rgb8;

		auto sdf_at_y = [&](int32_t gy, double col_h) -> float {
			return (float)((wy_base + (double)gy * dv_step) - col_h);
		};

		// First layer gy in [0, yc] where sdf(gx, gy, gz) >= 0.0f.
		uint8_t col_k[kMaxCols];
		for (int32_t i = 0; i < side * side; ++i) {
			const double h = (double)heights[i];
			int32_t k = (int32_t)std::ceil((h - wy_base) / dv_step);
			k = std::clamp(k, 0, yc);
			while (k > 0 && sdf_at_y(k - 1, h) >= 0.0f) {
				--k;
			}
			while (k < yc && sdf_at_y(k, h) < 0.0f) {
				++k;
			}
			col_k[i] = (uint8_t)k;
		}

		// Per-cell vertical range [lo, hi] of active layers (cells with at least one crossing edge).
		// Empty cells store lo = 1, hi = 0.
		uint8_t col_cy_lo[kMaxCells];
		uint8_t col_cy_hi[kMaxCells];
		int32_t col_vert_base[kMaxCells];
		int32_t layer_counts[kMaxY] = {};
		int32_t total_active = 0;

		for (int32_t cz = 0; cz < cells_xz; ++cz) {
			const uint8_t *krow0 = col_k + (size_t)cz * (size_t)side;
			const uint8_t *krow1 = krow0 + side;
			for (int32_t cx = 0; cx < cells_xz; ++cx) {
				const int32_t k00 = krow0[cx];
				const int32_t k10 = krow0[cx + 1];
				const int32_t k01 = krow1[cx];
				const int32_t k11 = krow1[cx + 1];
				const int32_t min_k = std::min(std::min(k00, k10), std::min(k01, k11));
				const int32_t max_k = std::max(std::max(k00, k10), std::max(k01, k11));
				const int32_t ci = cz * cells_xz + cx;
				if (min_k >= yc || max_k <= 0) {
					col_cy_lo[ci] = 1;
					col_cy_hi[ci] = 0;
					col_vert_base[ci] = -1;
					continue;
				}
				const int32_t lo = std::max<int32_t>(0, min_k - 1);
				const int32_t hi = std::min<int32_t>(cy_count - 1, max_k - 1);
				col_cy_lo[ci] = (uint8_t)lo;
				col_cy_hi[ci] = (uint8_t)hi;
				col_vert_base[ci] = total_active;
				total_active += (hi - lo + 1);
				for (int32_t cy = lo; cy <= hi; ++cy) {
					layer_counts[cy]++;
				}
			}
		}

		// Prefix sums to visit active cells in exact (cy, cz, cx) order.
		int32_t layer_offsets[kMaxY + 1];
		layer_offsets[0] = 0;
		for (int32_t cy = 0; cy < cy_count; ++cy) {
			layer_offsets[cy + 1] = layer_offsets[cy] + layer_counts[cy];
		}

		int32_t active_vert_ids_stack[kMaxCells];
		std::vector<int32_t> active_vert_ids_heap;
		int32_t *active_vert_ids = active_vert_ids_stack;
		uint16_t ordered_stack[kMaxCells];
		std::vector<uint16_t> ordered_heap;
		uint16_t *ordered = ordered_stack;

		if (total_active > kMaxCells) {
			active_vert_ids_heap.assign((size_t)total_active, -1);
			active_vert_ids = active_vert_ids_heap.data();
			ordered_heap.resize((size_t)total_active);
			ordered = ordered_heap.data();
		} else {
			std::fill_n(active_vert_ids_stack, total_active, -1);
		}

		int32_t layer_cursor[kMaxY];
		std::copy_n(layer_offsets, cy_count, layer_cursor);
		for (int32_t cz = 0; cz < cells_xz; ++cz) {
			const int32_t row_base = cz * cells_xz;
			for (int32_t cx = 0; cx < cells_xz; ++cx) {
				const int32_t ci = row_base + cx;
				const int32_t lo = col_cy_lo[ci];
				const int32_t hi = col_cy_hi[ci];
				const uint16_t packed = (uint16_t)((cz << 8) | cx);
				for (int32_t cy = lo; cy <= hi; ++cy) {
					ordered[layer_cursor[cy]++] = packed;
				}
			}
		}

		bool verts_full = false;
		for (int32_t cy = 0; cy < cy_count && !verts_full; ++cy) {
			const int32_t beg = layer_offsets[cy];
			const int32_t end = layer_offsets[cy + 1];
			if (beg == end) {
				continue;
			}
			const double wy0 = wy_base + (double)cy * dv_step;
			const double wy1 = wy_base + (double)(cy + 1) * dv_step;
			const int32_t ym = std::max(0, cy - 1);
			const int32_t yp = std::min(yc - 1, cy + 1);
			const double wym = wy_base + (double)ym * dv_step;
			const double wyp = wy_base + (double)yp * dv_step;
			const float fcy = (float)cy;
			const float fcy1 = (float)(cy + 1);

			for (int32_t oi = beg; oi < end; ++oi) {
				if (v_count >= max_verts) {
					verts_full = true;
					break;
				}
				const uint32_t pk = ordered[oi];
				const int32_t cz = (int32_t)(pk >> 8);
				const int32_t cx = (int32_t)(pk & 0xFFu);
				const int32_t ci = cz * cells_xz + cx;
				const size_t hidx = (size_t)(cz * side + cx);

				const float h00 = heights[hidx];
				const float h10 = heights[hidx + 1];
				const float h01 = heights[hidx + side];
				const float h11 = heights[hidx + side + 1];

				// Scalar corner SDFs keep all 8 values in registers while preserving exact edge order 0..11.
				const float s000 = (float)(wy0 - (double)h00);
				const float s100 = (float)(wy0 - (double)h10);
				const float s001 = (float)(wy0 - (double)h01);
				const float s101 = (float)(wy0 - (double)h11);
				const float s010 = (float)(wy1 - (double)h00);
				const float s110 = (float)(wy1 - (double)h10);
				const float s011 = (float)(wy1 - (double)h01);
				const float s111 = (float)(wy1 - (double)h11);
				const bool n000 = s000 < 0.0f, n100 = s100 < 0.0f, n001 = s001 < 0.0f, n101 = s101 < 0.0f;
				const bool n010 = s010 < 0.0f, n110 = s110 < 0.0f, n011 = s011 < 0.0f, n111 = s111 < 0.0f;

				const float fcx = (float)cx;
				const float fcz = (float)cz;
				Vec3f accum{ 0.0f, 0.0f, 0.0f };
				int32_t cross_count = 0;
				auto add_edge = [&](float s0, bool b0, float s1, bool b1, float x0, float y0, float z0, float dx, float dy, float dz) {
					if (b0 == b1) return;
					const float t = std::clamp(s0 / (s0 - s1), 0.02f, 0.98f);
					accum.x += x0 + dx * t;
					accum.y += y0 + dy * t;
					accum.z += z0 + dz * t;
					cross_count++;
				};
				add_edge(s000, n000, s100, n100, fcx, fcy, fcz, 1.0f, 0.0f, 0.0f);
				add_edge(s010, n010, s110, n110, fcx, fcy1, fcz, 1.0f, 0.0f, 0.0f);
				add_edge(s001, n001, s101, n101, fcx, fcy, fcz + 1.0f, 1.0f, 0.0f, 0.0f);
				add_edge(s011, n011, s111, n111, fcx, fcy1, fcz + 1.0f, 1.0f, 0.0f, 0.0f);
				add_edge(s000, n000, s010, n010, fcx, fcy, fcz, 0.0f, 1.0f, 0.0f);
				add_edge(s100, n100, s110, n110, fcx + 1.0f, fcy, fcz, 0.0f, 1.0f, 0.0f);
				add_edge(s001, n001, s011, n011, fcx, fcy, fcz + 1.0f, 0.0f, 1.0f, 0.0f);
				add_edge(s101, n101, s111, n111, fcx + 1.0f, fcy, fcz + 1.0f, 0.0f, 1.0f, 0.0f);
				add_edge(s000, n000, s001, n001, fcx, fcy, fcz, 0.0f, 0.0f, 1.0f);
				add_edge(s100, n100, s101, n101, fcx + 1.0f, fcy, fcz, 0.0f, 0.0f, 1.0f);
				add_edge(s010, n010, s011, n011, fcx, fcy1, fcz, 0.0f, 0.0f, 1.0f);
				add_edge(s110, n110, s111, n111, fcx + 1.0f, fcy1, fcz, 0.0f, 0.0f, 1.0f);
				if (cross_count == 0) continue;

				const float fnx = accum.x / (float)cross_count;
				const float fny = accum.y / (float)cross_count;
				const float fnz = accum.z / (float)cross_count;
				const float px = (fnx - 0.5f) * step;
				float py = y_base + fny * v_step;
				const float pz = (fnz - 0.5f) * step;

				const int32_t xm = std::max(0, cx - 1), xp = std::min(side - 1, cx + 1);
				const int32_t zm = std::max(0, cz - 1), zp = std::min(side - 1, cz + 1);
				float gx = (float)(wy0 - (double)heights[(size_t)(cz * side + xp)]) - (float)(wy0 - (double)heights[(size_t)(cz * side + xm)]);
				float gy = (float)(wyp - (double)h00) - (float)(wym - (double)h00);
				float gz = (float)(wy0 - (double)heights[(size_t)(zp * side + cx)]) - (float)(wy0 - (double)heights[(size_t)(zm * side + cx)]);
				const float glen = std::sqrt(gx * gx + gy * gy + gz * gz);
				if (glen < 1e-6f) {
					gx = 0.0f;
					gy = 1.0f;
					gz = 0.0f;
				} else {
					gx /= glen;
					gy /= glen;
					gz /= glen;
				}

				const float fx = std::clamp(fnx - fcx, 0.0f, 1.0f);
				const float fz = std::clamp(fnz - fcz, 0.0f, 1.0f);
				const uint32_t c00 = colors[hidx];
				const uint32_t c10 = colors[hidx + 1];
				const uint32_t c01 = colors[hidx + side];
				const uint32_t c11 = colors[hidx + side + 1];
				float cr, cg, cb;
				if (c00 == c10 && c00 == c01 && c00 == c11) {
					cr = kByteToFloat[(c00 >> 16) & 0xFFu];
					cg = kByteToFloat[(c00 >> 8) & 0xFFu];
					cb = kByteToFloat[c00 & 0xFFu];
				} else {
					const float r00 = kByteToFloat[(c00 >> 16) & 0xFFu];
					const float g00 = kByteToFloat[(c00 >> 8) & 0xFFu];
					const float b00 = kByteToFloat[c00 & 0xFFu];
					const float r10 = kByteToFloat[(c10 >> 16) & 0xFFu];
					const float g10 = kByteToFloat[(c10 >> 8) & 0xFFu];
					const float b10 = kByteToFloat[c10 & 0xFFu];
					const float r01 = kByteToFloat[(c01 >> 16) & 0xFFu];
					const float g01 = kByteToFloat[(c01 >> 8) & 0xFFu];
					const float b01 = kByteToFloat[c01 & 0xFFu];
					const float r11 = kByteToFloat[(c11 >> 16) & 0xFFu];
					const float g11 = kByteToFloat[(c11 >> 8) & 0xFFu];
					const float b11 = kByteToFloat[c11 & 0xFFu];
					const float r0 = r00 + (r10 - r00) * fx;
					const float g0 = g00 + (g10 - g00) * fx;
					const float b0 = b00 + (b10 - b00) * fx;
					const float r1 = r01 + (r11 - r01) * fx;
					const float g1 = g01 + (g11 - g01) * fx;
					const float b1 = b01 + (b11 - b01) * fx;
					cr = r0 + (r1 - r0) * fz;
					cg = g0 + (g1 - g0) * fz;
					cb = b0 + (b1 - b0) * fz;
				}

				const float exact_h = h00 * (1.0f - fx) * (1.0f - fz) + h10 * fx * (1.0f - fz) +
						h01 * (1.0f - fx) * fz + h11 * fx * fz;
				if (lod >= 1 || std::abs(py - exact_h) <= 1.25f) {
					py = exact_h;
				}

				int32_t mat_id = (int32_t)materials[hidx];
				if (mat_id <= 0) {
					mat_id = (int32_t)materials[hidx + 1];
					if (mat_id <= 0) {
						mat_id = (int32_t)materials[hidx + side];
						if (mat_id <= 0) {
							mat_id = (int32_t)materials[hidx + side + 1];
						}
					}
				}

				AstraVoxelVertex &v = out_verts[v_count];
				v.px = px;
				v.py = py;
				v.pz = pz;
				v.nx = gx;
				v.ny = gy;
				v.nz = gz;
				v.r = cr;
				v.g = cg;
				v.b = cb;
				v.a = 1.0f;
				v.u = (float)lod;
				v.v = (float)mat_id;
				active_vert_ids[col_vert_base[ci] + (cy - col_cy_lo[ci])] = v_count++;
			}
		}

		auto get_cv = [&](int32_t x, int32_t y, int32_t z) -> int32_t {
			const int32_t ci = z * cells_xz + x;
			const int32_t lo = col_cy_lo[ci];
			const int32_t hi = col_cy_hi[ci];
			if (y < lo || y > hi) {
				return -1;
			}
			return active_vert_ids[col_vert_base[ci] + (y - lo)];
		};

		constexpr int32_t kEdgeStackCap = 4096;
		uint16_t edge_stack[kEdgeStackCap];
		std::vector<uint16_t> edge_heap;

		// Loop 1: X-edges in exact (gy, gz, gx) order.
		{
			int32_t ecnt[kMaxY] = {};
			int32_t total_e = 0;
			const int32_t gy_max = yc - 2;
			for (int32_t gz = 1; gz < side - 1; ++gz) {
				const uint8_t *kr = col_k + (size_t)gz * (size_t)side;
				for (int32_t gx = 0; gx < side - 1; ++gx) {
					const int32_t k0 = kr[gx];
					const int32_t k1 = kr[gx + 1];
					if (k0 == k1) continue;
					const int32_t lo = std::max<int32_t>(1, std::min(k0, k1));
					const int32_t hi = std::min<int32_t>(gy_max, std::max(k0, k1) - 1);
					for (int32_t gy = lo; gy <= hi; ++gy) {
						ecnt[gy]++;
						total_e++;
					}
				}
			}
			if (total_e > 0) {
				int32_t eoff[kMaxY + 1];
				eoff[0] = 0;
				for (int32_t gy = 0; gy < yc; ++gy) {
					eoff[gy + 1] = eoff[gy] + ecnt[gy];
				}
				uint16_t *ebuf = edge_stack;
				if (total_e > kEdgeStackCap) {
					edge_heap.resize((size_t)total_e);
					ebuf = edge_heap.data();
				}
				int32_t ecur[kMaxY];
				std::copy_n(eoff, yc, ecur);
				for (int32_t gz = 1; gz < side - 1; ++gz) {
					const uint8_t *kr = col_k + (size_t)gz * (size_t)side;
					for (int32_t gx = 0; gx < side - 1; ++gx) {
						const int32_t k0 = kr[gx];
						const int32_t k1 = kr[gx + 1];
						if (k0 == k1) continue;
						const int32_t lo = std::max<int32_t>(1, std::min(k0, k1));
						const int32_t hi = std::min<int32_t>(gy_max, std::max(k0, k1) - 1);
						const uint16_t packed = (uint16_t)((gz << 8) | gx);
						for (int32_t gy = lo; gy <= hi; ++gy) {
							ebuf[ecur[gy]++] = packed;
						}
					}
				}
				for (int32_t gy = 1; gy <= gy_max; ++gy) {
					for (int32_t ei = eoff[gy]; ei < eoff[gy + 1]; ++ei) {
						const uint32_t packed = ebuf[ei];
						const int32_t gz = (int32_t)(packed >> 8);
						const int32_t gx = (int32_t)(packed & 0xFFu);
						emit_surface_quad(
								get_cv(gx, gy - 1, gz - 1),
								get_cv(gx, gy, gz - 1),
								get_cv(gx, gy, gz),
								get_cv(gx, gy - 1, gz));
					}
				}
			}
		}

		// Loop 2: Y-edges in exact (gy, gz, gx) order (at most one crossing per column).
		{
			int32_t ecnt[kMaxY] = {};
			int32_t total_e = 0;
			const int32_t gy_max = yc - 2;
			for (int32_t gz = 1; gz < side - 1; ++gz) {
				const uint8_t *kr = col_k + (size_t)gz * (size_t)side;
				for (int32_t gx = 1; gx < side - 1; ++gx) {
					const int32_t k = kr[gx];
					if (k >= 1 && k <= yc - 1) {
						ecnt[k - 1]++;
						total_e++;
					}
				}
			}
			if (total_e > 0) {
				int32_t eoff[kMaxY + 1];
				eoff[0] = 0;
				for (int32_t gy = 0; gy < yc; ++gy) {
					eoff[gy + 1] = eoff[gy] + ecnt[gy];
				}
				int32_t ecur[kMaxY];
				std::copy_n(eoff, yc, ecur);
				for (int32_t gz = 1; gz < side - 1; ++gz) {
					const uint8_t *kr = col_k + (size_t)gz * (size_t)side;
					for (int32_t gx = 1; gx < side - 1; ++gx) {
						const int32_t k = kr[gx];
						if (k >= 1 && k <= yc - 1) {
							edge_stack[ecur[k - 1]++] = (uint16_t)((gz << 8) | gx);
						}
					}
				}
				for (int32_t gy = 0; gy <= gy_max; ++gy) {
					for (int32_t ei = eoff[gy]; ei < eoff[gy + 1]; ++ei) {
						const uint32_t packed = edge_stack[ei];
						const int32_t gz = (int32_t)(packed >> 8);
						const int32_t gx = (int32_t)(packed & 0xFFu);
						emit_surface_quad(
								get_cv(gx - 1, gy, gz - 1),
								get_cv(gx, gy, gz - 1),
								get_cv(gx, gy, gz),
								get_cv(gx - 1, gy, gz));
					}
				}
			}
		}

		// Loop 3: Z-edges in exact (gy, gz, gx) order.
		{
			int32_t ecnt[kMaxY] = {};
			int32_t total_e = 0;
			const int32_t gy_max = yc - 2;
			for (int32_t gz = 0; gz < side - 1; ++gz) {
				const uint8_t *kr0 = col_k + (size_t)gz * (size_t)side;
				const uint8_t *kr1 = kr0 + side;
				for (int32_t gx = 1; gx < side - 1; ++gx) {
					const int32_t k0 = kr0[gx];
					const int32_t k1 = kr1[gx];
					if (k0 == k1) continue;
					const int32_t lo = std::max<int32_t>(1, std::min(k0, k1));
					const int32_t hi = std::min<int32_t>(gy_max, std::max(k0, k1) - 1);
					for (int32_t gy = lo; gy <= hi; ++gy) {
						ecnt[gy]++;
						total_e++;
					}
				}
			}
			if (total_e > 0) {
				int32_t eoff[kMaxY + 1];
				eoff[0] = 0;
				for (int32_t gy = 0; gy < yc; ++gy) {
					eoff[gy + 1] = eoff[gy] + ecnt[gy];
				}
				uint16_t *ebuf = edge_stack;
				if (total_e > kEdgeStackCap) {
					edge_heap.resize((size_t)total_e);
					ebuf = edge_heap.data();
				}
				int32_t ecur[kMaxY];
				std::copy_n(eoff, yc, ecur);
				for (int32_t gz = 0; gz < side - 1; ++gz) {
					const uint8_t *kr0 = col_k + (size_t)gz * (size_t)side;
					const uint8_t *kr1 = kr0 + side;
					for (int32_t gx = 1; gx < side - 1; ++gx) {
						const int32_t k0 = kr0[gx];
						const int32_t k1 = kr1[gx];
						if (k0 == k1) continue;
						const int32_t lo = std::max<int32_t>(1, std::min(k0, k1));
						const int32_t hi = std::min<int32_t>(gy_max, std::max(k0, k1) - 1);
						const uint16_t packed = (uint16_t)((gz << 8) | gx);
						for (int32_t gy = lo; gy <= hi; ++gy) {
							ebuf[ecur[gy]++] = packed;
						}
					}
				}
				for (int32_t gy = 1; gy <= gy_max; ++gy) {
					for (int32_t ei = eoff[gy]; ei < eoff[gy + 1]; ++ei) {
						const uint32_t packed = ebuf[ei];
						const int32_t gz = (int32_t)(packed >> 8);
						const int32_t gx = (int32_t)(packed & 0xFFu);
						emit_surface_quad(
								get_cv(gx - 1, gy - 1, gz),
								get_cv(gx, gy - 1, gz),
								get_cv(gx, gy, gz),
								get_cv(gx - 1, gy, gz));
					}
				}
			}
		}
	} else {

	std::vector<float> sdf_grid((size_t)(y_corners * side * side));
	std::vector<int32_t> mat_grid((size_t)(y_corners * side * side));
	std::vector<uint8_t> edit_grid((size_t)(y_corners * side * side));
	auto gidx = [side](int32_t gx, int32_t gy, int32_t gz) -> size_t {
		return (size_t)((gy * side + gz) * side + gx);
	};

	for (int32_t gy = 0; gy < y_corners; ++gy) {
		double wy = (double)y_base + (double)gy * (double)v_step;
		for (int32_t gz = 0; gz < side; ++gz) {
			double wz = origin_z + ((double)gz - 0.5) * (double)step;
			for (int32_t gx = 0; gx < side; ++gx) {
				double wx = origin_x + ((double)gx - 0.5) * (double)step;
				float base_sdf = (float)(wy - (double)desc->heights[(size_t)(gz * side + gx)]);

				if (lod <= 2 && std::abs(base_sdf) < 7.0f) {
					float dhx = height_node(gx + 1, gz) - height_node(gx - 1, gz);
					float dhz = height_node(gx, gz + 1) - height_node(gx, gz - 1);
					float slope_mag = std::sqrt(dhx * dhx + dhz * dhz) / (2.0f * step);
					float overhang_mask = std::clamp((slope_mag - 0.35f) * 1.4f, 0.0f, 1.0f) *
							std::max(0.0f, 1.0f - std::abs(base_sdf) / 7.0f);
					if (overhang_mask > 0.001f) {
						float noise_01 = 0.5f * (value_noise_3d(wx * 0.045, wy * 0.055, wz * 0.045, desc->seed) + 1.0f);
						base_sdf += (noise_01 - 0.5f) * 3.6f * overhang_mask;
					}
				}

				const float natural_sdf = base_sdf;
				int32_t edited_mat = 0;
				for (const AstraVoxelEditOp &op : edits) {
					base_sdf = apply_edit_op(op, base_sdf, natural_sdf, wx, wy, wz, edited_mat);
				}
				for (const AstraVoxelCapsuleEditOp &cap : capsules) {
					base_sdf = apply_capsule_edit_op(cap, base_sdf, wx, wy, wz, edited_mat);
				}

				size_t gi = gidx(gx, gy, gz);
				sdf_grid[gi] = base_sdf;
				mat_grid[gi] = edited_mat > 0 ? edited_mat : (int32_t)desc->material_ids[(size_t)(gz * side + gx)];
				edit_grid[gi] = (edited_mat > 0 || std::abs(base_sdf - natural_sdf) > 0.01f) ? 1 : 0;
			}
		}
	}

	std::vector<int32_t> cell_vert((size_t)(cells_xz * cells_xz * cells_y), -1);
	auto cidx = [cells_xz](int32_t cx, int32_t cy, int32_t cz) -> size_t {
		return (size_t)((cy * cells_xz + cz) * cells_xz + cx);
	};

	bool verts_full = false;
	for (int64_t cy = 0; cy < cells_y && !verts_full; ++cy) {
		for (int32_t cz = 0; cz < cells_xz && !verts_full; ++cz) {
			for (int32_t cx = 0; cx < cells_xz; ++cx) {
				Vec3f accum{ 0.0f, 0.0f, 0.0f };
				int32_t cross_count = 0;
				for (int32_t e = 0; e < 12; ++e) {
					int32_t x0 = cx + edges[e][0][0], y0 = (int32_t)cy + edges[e][0][1], z0 = cz + edges[e][0][2];
					int32_t x1 = cx + edges[e][1][0], y1 = (int32_t)cy + edges[e][1][1], z1 = cz + edges[e][1][2];
					float s0 = sdf_grid[gidx(x0, y0, z0)];
					float s1 = sdf_grid[gidx(x1, y1, z1)];
					if ((s0 < 0.0f) == (s1 < 0.0f)) continue;
					float t = std::clamp(s0 / (s0 - s1), 0.02f, 0.98f);
					accum.x += (float)x0 + ((float)x1 - (float)x0) * t;
					accum.y += (float)y0 + ((float)y1 - (float)y0) * t;
					accum.z += (float)z0 + ((float)z1 - (float)z0) * t;
					cross_count++;
				}
				if (cross_count == 0) continue;
				if (v_count >= max_verts) {
					verts_full = true;
					break;
				}

				float fnx = accum.x / (float)cross_count;
				float fny = accum.y / (float)cross_count;
				float fnz = accum.z / (float)cross_count;
				float px = (fnx - 0.5f) * step;
				float py = y_base + fny * v_step;
				float pz = (fnz - 0.5f) * step;

				int32_t xm = std::max(0, cx - 1), xp = std::min(side - 1, cx + 1);
				int32_t ym = std::max(0, (int32_t)cy - 1), yp = std::min((int32_t)y_corners - 1, (int32_t)cy + 1);
				int32_t zm = std::max(0, cz - 1), zp = std::min(side - 1, cz + 1);
				float gx = sdf_grid[gidx(xp, (int32_t)cy, cz)] - sdf_grid[gidx(xm, (int32_t)cy, cz)];
				float gy = sdf_grid[gidx(cx, yp, cz)] - sdf_grid[gidx(cx, ym, cz)];
				float gz = sdf_grid[gidx(cx, (int32_t)cy, zp)] - sdf_grid[gidx(cx, (int32_t)cy, zm)];
				float glen = std::sqrt(gx * gx + gy * gy + gz * gz);
				if (glen < 1e-6f) {
					gx = 0.0f;
					gy = 1.0f;
					gz = 0.0f;
				} else {
					gx /= glen;
					gy /= glen;
					gz /= glen;
				}

				float fx = std::clamp(fnx - (float)cx, 0.0f, 1.0f);
				float fz = std::clamp(fnz - (float)cz, 0.0f, 1.0f);
				uint32_t c00 = color_at(cx, cz);
				uint32_t c10 = color_at(cx + 1, cz);
				uint32_t c01 = color_at(cx, cz + 1);
				uint32_t c11 = color_at(cx + 1, cz + 1);
				float r00 = (float)((c00 >> 16) & 0xFFu) / 255.0f;
				float g00 = (float)((c00 >> 8) & 0xFFu) / 255.0f;
				float b00 = (float)(c00 & 0xFFu) / 255.0f;
				float r10 = (float)((c10 >> 16) & 0xFFu) / 255.0f;
				float g10 = (float)((c10 >> 8) & 0xFFu) / 255.0f;
				float b10 = (float)(c10 & 0xFFu) / 255.0f;
				float r01 = (float)((c01 >> 16) & 0xFFu) / 255.0f;
				float g01 = (float)((c01 >> 8) & 0xFFu) / 255.0f;
				float b01 = (float)(c01 & 0xFFu) / 255.0f;
				float r11 = (float)((c11 >> 16) & 0xFFu) / 255.0f;
				float g11 = (float)((c11 >> 8) & 0xFFu) / 255.0f;
				float b11 = (float)(c11 & 0xFFu) / 255.0f;
				float r0 = r00 + (r10 - r00) * fx;
				float g0 = g00 + (g10 - g00) * fx;
				float b0 = b00 + (b10 - b00) * fx;
				float r1 = r01 + (r11 - r01) * fx;
				float g1 = g01 + (g11 - g01) * fx;
				float b1 = b01 + (b11 - b01) * fx;
				float cr = r0 + (r1 - r0) * fz;
				float cg = g0 + (g1 - g0) * fz;
				float cb = b0 + (b1 - b0) * fz;

				float h00 = height_node(cx, cz);
				float h10 = height_node(cx + 1, cz);
				float h01 = height_node(cx, cz + 1);
				float h11 = height_node(cx + 1, cz + 1);
				float exact_h = h00 * (1.0f - fx) * (1.0f - fz) + h10 * fx * (1.0f - fz) +
						h01 * (1.0f - fx) * fz + h11 * fx * fz;
				bool cell_has_edit = false;
				for (int32_t dz = 0; dz <= 1 && !cell_has_edit; ++dz) {
					for (int32_t dy = 0; dy <= 1 && !cell_has_edit; ++dy) {
						for (int32_t dx = 0; dx <= 1; ++dx) {
							if (edit_grid[gidx(cx + dx, (int32_t)cy + dy, cz + dz)]) {
								cell_has_edit = true;
								break;
							}
						}
					}
				}
				if (!cell_has_edit && (lod >= 1 || std::abs(py - exact_h) <= 1.25f)) {
					py = exact_h;
				}

				int32_t mat_id = mat_grid[gidx(cx, (int32_t)cy, cz)];
				if (mat_id <= 0) {
					for (int32_t dz = 0; dz <= 1 && mat_id <= 0; ++dz) {
						for (int32_t dy = 0; dy <= 1 && mat_id <= 0; ++dy) {
							for (int32_t dx = 0; dx <= 1; ++dx) {
								int32_t m = mat_grid[gidx(cx + dx, (int32_t)cy + dy, cz + dz)];
								if (m > 0) {
									mat_id = m;
									break;
								}
							}
						}
					}
				}

				AstraVoxelVertex &v = out_verts[v_count];
				v.px = px;
				v.py = py;
				v.pz = pz;
				v.nx = gx;
				v.ny = gy;
				v.nz = gz;
				v.r = cr;
				v.g = cg;
				v.b = cb;
				v.a = 1.0f;
				v.u = (float)lod;
				v.v = (float)mat_id;
				cell_vert[cidx(cx, (int32_t)cy, cz)] = v_count++;
			}
		}
	}

	for (int32_t gy = 1; gy < (int32_t)y_corners - 1; ++gy) {
		for (int32_t gz = 1; gz < side - 1; ++gz) {
			for (int32_t gx = 0; gx < side - 1; ++gx) {
				float s0 = sdf_grid[gidx(gx, gy, gz)];
				float s1 = sdf_grid[gidx(gx + 1, gy, gz)];
				if ((s0 < 0.0f) == (s1 < 0.0f)) continue;
				emit_surface_quad(
						cell_vert[cidx(gx, gy - 1, gz - 1)],
						cell_vert[cidx(gx, gy, gz - 1)],
						cell_vert[cidx(gx, gy, gz)],
						cell_vert[cidx(gx, gy - 1, gz)]);
			}
		}
	}

	for (int32_t gy = 0; gy < (int32_t)y_corners - 1; ++gy) {
		for (int32_t gz = 1; gz < side - 1; ++gz) {
			for (int32_t gx = 1; gx < side - 1; ++gx) {
				float s0 = sdf_grid[gidx(gx, gy, gz)];
				float s1 = sdf_grid[gidx(gx, gy + 1, gz)];
				if ((s0 < 0.0f) == (s1 < 0.0f)) continue;
				emit_surface_quad(
						cell_vert[cidx(gx - 1, gy, gz - 1)],
						cell_vert[cidx(gx, gy, gz - 1)],
						cell_vert[cidx(gx, gy, gz)],
						cell_vert[cidx(gx - 1, gy, gz)]);
			}
		}
	}

	for (int32_t gy = 1; gy < (int32_t)y_corners - 1; ++gy) {
		for (int32_t gz = 0; gz < side - 1; ++gz) {
			for (int32_t gx = 1; gx < side - 1; ++gx) {
				float s0 = sdf_grid[gidx(gx, gy, gz)];
				float s1 = sdf_grid[gidx(gx, gy, gz + 1)];
				if ((s0 < 0.0f) == (s1 < 0.0f)) continue;
				emit_surface_quad(
						cell_vert[cidx(gx - 1, gy - 1, gz)],
						cell_vert[cidx(gx, gy - 1, gz)],
						cell_vert[cidx(gx, gy, gz)],
						cell_vert[cidx(gx - 1, gy, gz)]);
			}
		}
	}

	} // end legacy 3D surface nets path

	if (lod > 0) {
		float skirt_drop = std::min(4.5f, step * 0.9f);
		auto skirt_normal = [&](int32_t bx, int32_t bz, float &out_x, float &out_y, float &out_z) {
			float dhx = (height_node(bx + 1, bz) - height_node(bx - 1, bz)) / (2.0f * step);
			float dhz = (height_node(bx, bz + 1) - height_node(bx, bz - 1)) / (2.0f * step);
			float nx = -dhx, ny = 1.0f, nz = -dhz;
			float nl = std::sqrt(nx * nx + ny * ny + nz * nz);
			if (nl < 1e-6f) {
				nx = 0.0f; ny = 1.0f; nz = 0.0f;
			} else {
				nx /= nl; ny /= nl; nz /= nl;
			}
			float bx2 = nx * 0.12f, by2 = (ny * 0.12f) + 1.0f, bz2 = nz * 0.12f;
			float bl = std::sqrt(bx2 * bx2 + by2 * by2 + bz2 * bz2);
			out_x = bx2 / bl;
			out_y = by2 / bl;
			out_z = bz2 / bl;
		};

		for (int32_t edge = 0; edge < 4; ++edge) {
			// One entry per cell along the edge; the largest supported chunk has kMaxPaddedSide - 1 cells.
			int32_t top_ids[kMaxPaddedSide - 1];
			int32_t bot_ids[kMaxPaddedSide - 1];
			int32_t edge_mats[kMaxPaddedSide - 1];
			for (int32_t i = 0; i < cells_xz; ++i) {
				top_ids[i] = -1;
				bot_ids[i] = -1;
				int32_t cx_c = 0, cz_c = 0;
				if (edge == 0) {
					cx_c = 0; cz_c = i;
				} else if (edge == 1) {
					cx_c = cells_xz - 1; cz_c = i;
				} else if (edge == 2) {
					cx_c = i; cz_c = 0;
				} else {
					cx_c = i; cz_c = cells_xz - 1;
				}
				float corner_h = 0.25f * (height_node(cx_c, cz_c) + height_node(cx_c + 1, cz_c) +
						height_node(cx_c, cz_c + 1) + height_node(cx_c + 1, cz_c + 1));
				float px = (float)cx_c * step;
				float pz = (float)cz_c * step;
				float nrm_x, nrm_y, nrm_z;
				skirt_normal(cx_c, cz_c, nrm_x, nrm_y, nrm_z);
				int32_t mat_id = (int32_t)desc->material_ids[(size_t)(cz_c * side + cx_c)];
				edge_mats[i] = mat_id;
				uint32_t rgb = color_at(cx_c, cz_c);
				float cr = (float)((rgb >> 16) & 0xFFu) / 255.0f;
				float cg = (float)((rgb >> 8) & 0xFFu) / 255.0f;
				float cb = (float)(rgb & 0xFFu) / 255.0f;

				if (max_verts - v_count < 2) continue;
				AstraVoxelVertex &vt = out_verts[v_count];
				vt.px = px;
				vt.py = corner_h;
				vt.pz = pz;
				vt.nx = nrm_x;
				vt.ny = nrm_y;
				vt.nz = nrm_z;
				vt.r = cr;
				vt.g = cg;
				vt.b = cb;
				vt.a = 1.0f;
				vt.u = (float)lod;
				vt.v = (float)mat_id;
				top_ids[i] = v_count++;

				AstraVoxelVertex &vb = out_verts[v_count];
				vb.px = px;
				vb.py = corner_h - skirt_drop;
				vb.pz = pz;
				vb.nx = nrm_x;
				vb.ny = nrm_y;
				vb.nz = nrm_z;
				vb.r = cr;
				vb.g = cg;
				vb.b = cb;
				vb.a = 1.0f;
				vb.u = (float)lod;
				vb.v = (float)mat_id;
				bot_ids[i] = v_count++;
			}

			float out_x = 0.0f, out_z = 0.0f;
			if (edge == 0) out_x = -1.0f;
			else if (edge == 1) out_x = 1.0f;
			else if (edge == 2) out_z = -1.0f;
			else out_z = 1.0f;

			for (int32_t i = 0; i + 1 < cells_xz; ++i) {
				if (top_ids[i] < 0 || top_ids[i + 1] < 0 || bot_ids[i] < 0 || bot_ids[i + 1] < 0) continue;
				if (edge_mats[i] == 0 && edge_mats[i + 1] == 0) continue;
				emit_quad(top_ids[i], top_ids[i + 1], bot_ids[i + 1], bot_ids[i], out_x, 0.0f, out_z, false);
			}
		}
	}

	if (desc->extract_heightmap != 0 && out_heightmap != nullptr && max_heightmap_samples >= heightmap_side * heightmap_side) {
		for (int32_t gz = 0; gz < heightmap_side; ++gz) {
			for (int32_t gx = 0; gx < heightmap_side; ++gx) {
				float hgt = 0.25f * (desc->heights[(size_t)(gz * side + gx)] +
						desc->heights[(size_t)(gz * side + gx + 1)] +
						desc->heights[(size_t)((gz + 1) * side + gx)] +
						desc->heights[(size_t)((gz + 1) * side + gx + 1)]);
				double wx = origin_x + (double)gx * (double)step;
				double wz = origin_z + (double)gz * (double)step;
				const float natural_hgt = hgt;
				for (const AstraVoxelEditOp &op : edits) {
					if (op.kind == ASTRA_VOXEL_RESTORE_SPHERE) {
						double dx = wx - op.center_x;
						double dz = wz - op.center_z;
						double horiz2 = dx * dx + dz * dz;
						double r2 = (double)op.radius_m * (double)op.radius_m;
						if (horiz2 >= r2) continue;
						hgt = hgt + (natural_hgt - hgt) * smoothstep01(op.radius_m,
								std::max(0.0f, op.radius_m - std::max(0.25f, op.smoothness_m)),
								(float)std::sqrt(horiz2));
						continue;
					}
					if (op.kind != ASTRA_VOXEL_CARVE_SPHERE) continue;
					double dx = wx - op.center_x;
					double dz = wz - op.center_z;
					double horiz2 = dx * dx + dz * dz;
					double r2 = (double)op.radius_m * (double)op.radius_m;
					if (horiz2 >= r2) continue;
					double bottom = op.center_y - std::sqrt(r2 - horiz2);
					if ((float)bottom < hgt && (float)(op.center_y + op.radius_m) > hgt) {
						hgt = (float)bottom;
					}
				}
				for (const AstraVoxelCapsuleEditOp &cap : capsules) {
					double abx = (double)cap.x2 - (double)cap.x1;
					double abz = (double)cap.z2 - (double)cap.z1;
					double ab2 = abx * abx + abz * abz;
					double t = ab2 > 1e-12 ? ((wx - (double)cap.x1) * abx + (wz - (double)cap.z1) * abz) / ab2 : 0.0;
					t = std::clamp(t, 0.0, 1.0);
					double qx = (double)cap.x1 + abx * t;
					double qz = (double)cap.z1 + abz * t;
					double dx = wx - qx;
					double dz = wz - qz;
					double horiz2 = dx * dx + dz * dz;
					double r2 = (double)cap.radius_m * (double)cap.radius_m;
					if (horiz2 >= r2) continue;
					double qy = (double)cap.y1 + ((double)cap.y2 - (double)cap.y1) * t;
					double bottom = qy - std::sqrt(r2 - horiz2);
					if ((float)bottom < hgt && (float)(qy + (double)cap.radius_m) > hgt) {
						hgt = (float)bottom;
					}
				}
				out_heightmap[(size_t)(gz * heightmap_side + gx)] = hgt;
			}
		}
	}

	if (out_vert_count) *out_vert_count = v_count;
	if (out_index_count) *out_index_count = i_count;
	if (out_collider_float_count) *out_collider_float_count = collider_floats;
	return 1;
}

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
		int32_t *out_index_count) {
	if (out_vert_count) *out_vert_count = 0;
	if (out_index_count) *out_index_count = 0;
	if (!out_verts || !out_indices || max_verts <= 0 || max_indices <= 0) return 0;

	AstraVoxelPlanetDesc desc;
	{
		std::lock_guard<std::mutex> lock(g_voxel_mutex);
		auto it = g_planets.find(planet_id);
		if (it == g_planets.end()) return 0;
		desc = it->second.desc;
	}

	int clamped_lod = std::clamp(lod, 0, 6);
	int span = std::clamp(desc.chunk_span, 4, 24);
	float vox = desc.base_voxel_size_m * (float)(1 << clamped_lod);
	double chunk_m = (double)span * (double)vox;
	double origin_x = (double)cx * chunk_m;
	double origin_y = (double)cy * chunk_m;
	double origin_z = (double)cz * chunk_m;

	// Every sample below lies within the grid's corners plus 3 voxels: gradients reach 0.35 voxel past a vertex
	// and cavity AO 2.25 voxels along its normal.
	const double margin = 3.0 * (double)vox;
	PlanetState st;
	if (!snapshot_planet_region(planet_id, origin_x - margin, origin_y - margin, origin_z - margin,
				origin_x + chunk_m + margin, origin_y + chunk_m + margin, origin_z + chunk_m + margin, st)) {
		return 0;
	}

	// Sample (span + 1)^3 grid corners (+1 border for watertight LOD seams)
	int gs = span + 1;
	std::vector<float> sdf_grid((size_t)(gs * gs * gs));
	std::vector<int32_t> mat_grid((size_t)(gs * gs * gs));
	auto gidx = [gs](int x, int y, int z) -> size_t {
		return (size_t)((z * gs + y) * gs + x);
	};

	bool has_pos = false;
	bool has_neg = false;
	for (int z = 0; z < gs; ++z) {
		for (int y = 0; y < gs; ++y) {
			for (int x = 0; x < gs; ++x) {
				int32_t m = 1;
				float s = eval_planet_sdf_unlocked(st, origin_x + x * vox, origin_y + y * vox, origin_z + z * vox, &m);
				sdf_grid[gidx(x, y, z)] = s;
				mat_grid[gidx(x, y, z)] = m;
				if (s >= 0.0f) has_pos = true;
				else has_neg = true;
			}
		}
	}

	if (!has_pos || !has_neg) {
		return 1; // Empty or completely solid chunk (0 triangles)
	}

	int cells = span;
	std::vector<int32_t> cell_vert((size_t)(cells * cells * cells), -1);
	auto cidx = [cells](int x, int y, int z) -> size_t {
		return (size_t)((z * cells + y) * cells + x);
	};

	int32_t v_count = 0;
	static const int edges[12][2][3] = {
		{ {0,0,0}, {1,0,0} }, { {0,1,0}, {1,1,0} }, { {0,0,1}, {1,0,1} }, { {0,1,1}, {1,1,1} },
		{ {0,0,0}, {0,1,0} }, { {1,0,0}, {1,1,0} }, { {0,0,1}, {0,1,1} }, { {1,0,1}, {1,1,1} },
		{ {0,0,0}, {0,0,1} }, { {1,0,0}, {1,0,1} }, { {0,1,0}, {0,1,1} }, { {1,1,0}, {1,1,1} }
	};

	for (int z = 0; z < cells; ++z) {
		for (int y = 0; y < cells; ++y) {
			for (int x = 0; x < cells; ++x) {
				Vec3f accum{ 0, 0, 0 };
				int cross_count = 0;
				int32_t dom_mat = mat_grid[gidx(x, y, z)];
				for (int e = 0; e < 12; ++e) {
					int x0 = x + edges[e][0][0], y0 = y + edges[e][0][1], z0 = z + edges[e][0][2];
					int x1 = x + edges[e][1][0], y1 = y + edges[e][1][1], z1 = z + edges[e][1][2];
					float s0 = sdf_grid[gidx(x0, y0, z0)];
					float s1 = sdf_grid[gidx(x1, y1, z1)];
					if ((s0 < 0.0f) == (s1 < 0.0f)) continue;
					float t = std::clamp(s0 / (s0 - s1), 0.0f, 1.0f);
					accum.x += (float)x0 + ((float)x1 - (float)x0) * t;
					accum.y += (float)y0 + ((float)y1 - (float)y0) * t;
					accum.z += (float)z0 + ((float)z1 - (float)z0) * t;
					cross_count++;
				}
				if (cross_count == 0) continue;
				if (v_count >= max_verts) break;

				float lx = (accum.x / (float)cross_count) * vox;
				float ly = (accum.y / (float)cross_count) * vox;
				float lz = (accum.z / (float)cross_count) * vox;

				if (mesher_mode == ASTRA_VOXEL_DUAL_CONTOURING_QEF) {
					// Single-step QEF gradient projection onto SDF zero-isosurface, clamped to cell
					double wx = origin_x + lx, wy = origin_y + ly, wz = origin_z + lz;
					float s_mid = eval_planet_sdf_unlocked(st, wx, wy, wz, nullptr);
					Vec3f n = eval_gradient_unlocked(st, wx, wy, wz, vox * 0.25f);
					lx = std::clamp(lx - n.x * s_mid, (float)x * vox, (float)(x + 1) * vox);
					ly = std::clamp(ly - n.y * s_mid, (float)y * vox, (float)(y + 1) * vox);
					lz = std::clamp(lz - n.z * s_mid, (float)z * vox, (float)(z + 1) * vox);
				}

				double wx = origin_x + lx;
				double wy = origin_y + ly;
				double wz = origin_z + lz;
				Vec3f normal = eval_gradient_unlocked(st, wx, wy, wz, vox * 0.35f);
				float ao = eval_cavity_ao_unlocked(st, wx, wy, wz, normal, vox);

				// Radial up alignment for biome slope weight
				double rx = wx - st.desc.center_x, ry = wy - st.desc.center_y, rz = wz - st.desc.center_z;
				double rlen = std::max(1.0, std::sqrt(rx * rx + ry * ry + rz * rz));
				float up_dot = std::clamp((float)((rx * normal.x + ry * normal.y + rz * normal.z) / rlen), 0.0f, 1.0f);

				AstraVoxelVertex &v = out_verts[v_count];
				v.px = lx;
				v.py = ly;
				v.pz = lz;
				v.nx = normal.x;
				v.ny = normal.y;
				v.nz = normal.z;
				v.r = (float)dom_mat * 0.25f;
				v.g = up_dot;
				v.b = ao;
				v.a = 1.0f;
				v.u = (float)(wx * 0.1);
				v.v = (float)(wz * 0.1);
				cell_vert[cidx(x, y, z)] = v_count++;
			}
		}
	}

	int32_t i_count = 0;
	auto emit_quad = [&](int32_t a, int32_t b, int32_t c, int32_t d, bool flip) {
		if (a < 0 || b < 0 || c < 0 || d < 0) return;
		if (i_count + 6 > max_indices) return;
		if (!flip) {
			out_indices[i_count++] = a; out_indices[i_count++] = b; out_indices[i_count++] = c;
			out_indices[i_count++] = a; out_indices[i_count++] = c; out_indices[i_count++] = d;
		} else {
			out_indices[i_count++] = a; out_indices[i_count++] = c; out_indices[i_count++] = b;
			out_indices[i_count++] = a; out_indices[i_count++] = d; out_indices[i_count++] = c;
		}
	};

	for (int z = 1; z < cells; ++z) {
		for (int y = 1; y < cells; ++y) {
			for (int x = 1; x < cells; ++x) {
				float s0 = sdf_grid[gidx(x, y, z)];
				// X-edge -> YZ quad
				if (x + 1 < gs) {
					float sx = sdf_grid[gidx(x + 1, y, z)];
					if ((s0 < 0.0f) != (sx < 0.0f)) {
						emit_quad(
							cell_vert[cidx(x, y - 1, z - 1)],
							cell_vert[cidx(x, y, z - 1)],
							cell_vert[cidx(x, y, z)],
							cell_vert[cidx(x, y - 1, z)],
							s0 < 0.0f);
					}
				}
				// Y-edge -> XZ quad
				if (y + 1 < gs) {
					float sy = sdf_grid[gidx(x, y + 1, z)];
					if ((s0 < 0.0f) != (sy < 0.0f)) {
						emit_quad(
							cell_vert[cidx(x - 1, y, z - 1)],
							cell_vert[cidx(x - 1, y, z)],
							cell_vert[cidx(x, y, z)],
							cell_vert[cidx(x, y, z - 1)],
							s0 < 0.0f);
					}
				}
				// Z-edge -> XY quad
				if (z + 1 < gs) {
					float sz = sdf_grid[gidx(x, y, z + 1)];
					if ((s0 < 0.0f) != (sz < 0.0f)) {
						emit_quad(
							cell_vert[cidx(x - 1, y - 1, z)],
							cell_vert[cidx(x, y - 1, z)],
							cell_vert[cidx(x, y, z)],
							cell_vert[cidx(x - 1, y, z)],
							s0 < 0.0f);
					}
				}
			}
		}
	}

	if (out_vert_count) *out_vert_count = v_count;
	if (out_index_count) *out_index_count = i_count;
	return 1;
}

ASTRA_VOXEL_API int32_t ASTRA_VOXEL_CALL astra_voxel_set_water_chunk(
		int64_t planet_id,
		int64_t cx,
		int64_t cy,
		int64_t cz,
		const AstraVoxelWaterCell *cells,
		int32_t cell_count) {
	if (planet_id <= 0) return 0;
	std::lock_guard<std::mutex> lock(g_voxel_mutex);
	auto it = g_planets.find(planet_id);
	if (it == g_planets.end()) return 0;

	PlanetState &st = it->second;
	AstraVoxelChunkKey key{ 0, cx, cy, cz };
	if (!cells || cell_count <= 0) {
		st.water_chunks.erase(key);
		return 1;
	}

	bool any_wet = false;
	for (int32_t i = 0; i < cell_count; ++i) {
		if (cells[i].depth_m > 0.0005f) {
			any_wet = true;
			break;
		}
	}
	if (!any_wet) {
		st.water_chunks.erase(key);
		return 1;
	}

	std::vector<AstraVoxelWaterCell> &dst = st.water_chunks[key];
	dst.assign(cells, cells + cell_count);
	return cell_count;
}

ASTRA_VOXEL_API int32_t ASTRA_VOXEL_CALL astra_voxel_get_water_chunk(
		int64_t planet_id,
		int64_t cx,
		int64_t cy,
		int64_t cz,
		AstraVoxelWaterCell *out_cells,
		int32_t max_cells) {
	if (planet_id <= 0) return -1;
	std::lock_guard<std::mutex> lock(g_voxel_mutex);
	auto it = g_planets.find(planet_id);
	if (it == g_planets.end()) return -1;

	AstraVoxelChunkKey key{ 0, cx, cy, cz };
	auto wit = it->second.water_chunks.find(key);
	if (wit == it->second.water_chunks.end()) return 0;

	int32_t count = (int32_t)wit->second.size();
	if (out_cells && max_cells > 0) {
		int32_t copy_n = std::min(count, max_cells);
		std::memcpy(out_cells, wit->second.data(), (size_t)copy_n * sizeof(AstraVoxelWaterCell));
	}
	return count;
}

ASTRA_VOXEL_API int32_t ASTRA_VOXEL_CALL astra_voxel_get_water_chunk_count(int64_t planet_id) {
	if (planet_id <= 0) return 0;
	std::lock_guard<std::mutex> lock(g_voxel_mutex);
	auto it = g_planets.find(planet_id);
	if (it == g_planets.end()) return 0;
	return (int32_t)it->second.water_chunks.size();
}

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
		int32_t *out_index_count) {
	if (out_vert_count) *out_vert_count = 0;
	if (out_index_count) *out_index_count = 0;
	if (!out_verts || !out_indices || max_verts <= 0 || max_indices <= 0 || planet_id <= 0) return 0;

	std::lock_guard<std::mutex> lock(g_voxel_mutex);
	auto it = g_planets.find(planet_id);
	if (it == g_planets.end()) return 0;
	const PlanetState &st = it->second;

	int base_span = std::clamp(st.desc.chunk_span, 4, 24);
	int scale = 1 << std::clamp(lod, 0, 6);
	float vox = st.desc.base_voxel_size_m * (float)scale;
	double chunk_m = (double)base_span * (double)vox;
	double origin_x = (double)cx * chunk_m;
	double origin_y = (double)cy * chunk_m;
	double origin_z = (double)cz * chunk_m;

	// Helper sampling LOD0 water column cells across overlapping chunks.
	auto sample_water_cell = [&](int64_t gx, int64_t gz, int64_t target_cy, AstraVoxelWaterCell &out_cell) -> bool {
		int64_t wcx = (gx >= 0) ? (gx / base_span) : ((gx - base_span + 1) / base_span);
		int64_t wcz = (gz >= 0) ? (gz / base_span) : ((gz - base_span + 1) / base_span);
		int lx = (int)(gx - wcx * base_span);
		int lz = (int)(gz - wcz * base_span);
		for (int64_t dy = -1; dy <= 1; ++dy) {
			AstraVoxelChunkKey key{ 0, wcx, target_cy + dy, wcz };
			auto wit = st.water_chunks.find(key);
			if (wit == st.water_chunks.end() || (int)wit->second.size() < base_span * base_span) continue;
			const AstraVoxelWaterCell &c = wit->second[(size_t)(lz * base_span + lx)];
			if (c.depth_m > 0.001f) {
				out_cell = c;
				return true;
			}
		}
		return false;
	};

	const int gs = base_span + 1;
	std::vector<float> corner_surf((size_t)(gs * gs), 0.0f);
	std::vector<float> corner_depth((size_t)(gs * gs), 0.0f);
	std::vector<float> corner_flow((size_t)(gs * gs), 0.0f);
	std::vector<uint8_t> corner_wet((size_t)(gs * gs), 0);

	int64_t gx0 = cx * (int64_t)base_span * (int64_t)scale;
	int64_t gz0 = cz * (int64_t)base_span * (int64_t)scale;
	int64_t base_cy = cy * (int64_t)scale;

	bool any_wet = false;
	for (int z = 0; z < gs; ++z) {
		for (int x = 0; x < gs; ++x) {
			float surf_sum = 0.0f;
			float depth_sum = 0.0f;
			float flow_sum = 0.0f;
			int wet_nbr = 0;
			int64_t cgx = gx0 + (int64_t)x * (int64_t)scale;
			int64_t cgz = gz0 + (int64_t)z * (int64_t)scale;
			for (int oz = -1; oz <= 0; ++oz) {
				for (int ox = -1; ox <= 0; ++ox) {
					AstraVoxelWaterCell wc{};
					if (sample_water_cell(cgx + ox * (int64_t)scale, cgz + oz * (int64_t)scale, base_cy, wc)) {
						surf_sum += wc.surface_offset_m;
						depth_sum += wc.depth_m;
						flow_sum += wc.flow_speed;
						wet_nbr++;
					}
				}
			}
			size_t idx = (size_t)(z * gs + x);
			if (wet_nbr > 0) {
				corner_surf[idx] = surf_sum / (float)wet_nbr;
				corner_depth[idx] = depth_sum / (float)wet_nbr;
				corner_flow[idx] = flow_sum / (float)wet_nbr;
				corner_wet[idx] = 1;
				any_wet = true;
			}
		}
	}

	if (!any_wet) {
		return 1;
	}

	std::vector<int32_t> vert_ids((size_t)(gs * gs), -1);
	int32_t v_count = 0;
	for (int z = 0; z < gs; ++z) {
		for (int x = 0; x < gs; ++x) {
			size_t idx = (size_t)(z * gs + x);
			if (!corner_wet[idx]) continue;

			// Determine if this corner touches any dry neighbor -> shoreline skirt
			bool is_shore = false;
			if (x == 0 || x == gs - 1 || z == 0 || z == gs - 1) {
				// Leave border corners evaluated cleanly
			} else {
				is_shore = (!corner_wet[idx - 1] || !corner_wet[idx + 1] || !corner_wet[idx - gs] || !corner_wet[idx + gs]);
			}

			double wx = origin_x + (double)x * (double)vox;
			double wz = origin_z + (double)z * (double)vox;
			// Guess radial direction using chunk center Y; refine on sphere radius.
			double mid_y = origin_y + chunk_m * 0.5;
			double rx = wx - st.desc.center_x;
			double ry = mid_y - st.desc.center_y;
			double rz = wz - st.desc.center_z;
			double rlen = std::max(1.0, std::sqrt(rx * rx + ry * ry + rz * rz));
			double target_r = st.desc.radius_m + (double)corner_surf[idx];
			double inv_r = 1.0 / rlen;
			double px = st.desc.center_x + rx * inv_r * target_r;
			double py = st.desc.center_y + ry * inv_r * target_r;
			double pz = st.desc.center_z + rz * inv_r * target_r;

			// Clip/bias shore skirt slightly beneath terrain SDF so there are no waterline pinhole gaps.
			float terrain_s = eval_planet_sdf_unlocked(st, px, py, pz, nullptr);
			float shore_foam = (is_shore || corner_depth[idx] < 0.75f || terrain_s < 0.25f) ? 1.0f : 0.0f;

			if (v_count >= max_verts) break;
			AstraVoxelVertex &v = out_verts[v_count];
			v.px = (float)(px - origin_x);
			v.py = (float)(py - origin_y);
			v.pz = (float)(pz - origin_z);
			v.nx = (float)(rx * inv_r);
			v.ny = (float)(ry * inv_r);
			v.nz = (float)(rz * inv_r);
			v.r = std::clamp(corner_depth[idx] / 8.0f, 0.0f, 1.0f);
			v.g = std::clamp(corner_flow[idx] / 5.0f, 0.0f, 1.0f);
			v.b = shore_foam;
			v.a = std::clamp(corner_depth[idx] / 1.5f, 0.15f, 1.0f);
			v.u = (float)(wx * 0.1);
			v.v = (float)(wz * 0.1);
			vert_ids[idx] = v_count++;
		}
	}

	int32_t i_count = 0;
	for (int z = 0; z < base_span; ++z) {
		for (int x = 0; x < base_span; ++x) {
			size_t i00 = (size_t)(z * gs + x);
			size_t i10 = i00 + 1;
			size_t i01 = i00 + gs;
			size_t i11 = i01 + 1;
			int32_t a = vert_ids[i00], b = vert_ids[i10], c = vert_ids[i11], d = vert_ids[i01];
			if (a < 0 || b < 0 || c < 0 || d < 0) continue;
			if (i_count + 6 > max_indices) break;
			// Verify water plane sits vertically inside this chunk slice [0, chunk_m) for single-chunk ownership.
			float py_avg = 0.25f * (out_verts[a].py + out_verts[b].py + out_verts[c].py + out_verts[d].py);
			if (py_avg < 0.0f || py_avg >= (float)chunk_m) continue;

			out_indices[i_count++] = a; out_indices[i_count++] = b; out_indices[i_count++] = c;
			out_indices[i_count++] = a; out_indices[i_count++] = c; out_indices[i_count++] = d;
		}
	}

	if (out_vert_count) *out_vert_count = v_count;
	if (out_index_count) *out_index_count = i_count;
	return 1;
}

ASTRA_VOXEL_API int32_t ASTRA_VOXEL_CALL astra_voxel_save_region(
		int64_t planet_id,
		const char *directory_utf8) {
	if (!directory_utf8 || planet_id <= 0) return 0;
	// Copy under the planet lock, write without it: file I/O no longer blocks meshing, edits and queries. Saves
	// are serialized among themselves so that two never write the same files at once.
	std::lock_guard<std::mutex> io_lock(g_voxel_io_mutex);
	PlanetState st;
	{
		std::lock_guard<std::mutex> lock(g_voxel_mutex);
		auto it = g_planets.find(planet_id);
		if (it == g_planets.end()) return 0;
		const PlanetState &live = it->second;
		if (live.edits.empty() && live.capsule_edits.empty() && live.box_edits.empty() && live.water_chunks.empty()) {
			return 0; // Unmodified terrain and dry basins = 0 bytes on disk!
		}
		st.desc = live.desc;
		st.has_ex = live.has_ex;
		st.ex = live.ex;
		st.edits = live.edits;
		st.capsule_edits = live.capsule_edits;
		st.box_edits = live.box_edits;
		st.water_chunks = live.water_chunks;
	}

	std::error_code ec;
	std::filesystem::path dir(directory_utf8);
	std::filesystem::create_directories(dir, ec);

	int32_t saved_items = 0;
	if (!st.edits.empty()) {
		std::filesystem::path file_path = dir / planet_avox_filename(st);
		std::ofstream ofs(file_path, std::ios::binary | std::ios::trunc);
		if (ofs.is_open()) {
			const char magic[4] = { 'A', 'V', 'O', 'X' };
			uint32_t version = 1;
			uint32_t count = (uint32_t)st.edits.size();
			ofs.write(magic, 4);
			ofs.write(reinterpret_cast<const char *>(&version), sizeof(version));
			ofs.write(reinterpret_cast<const char *>(&count), sizeof(count));
			ofs.write(reinterpret_cast<const char *>(st.edits.data()), (std::streamsize)(count * sizeof(AstraVoxelEditOp)));
			if (ofs.good()) saved_items += (int32_t)count;
		}
	}

	if (!st.capsule_edits.empty()) {
		std::filesystem::path capsule_path = dir / planet_acaps_filename(st);
		std::ofstream cfs(capsule_path, std::ios::binary | std::ios::trunc);
		if (cfs.is_open()) {
			const char magic[4] = { 'A', 'C', 'A', 'P' };
			uint32_t version = 1;
			uint32_t ccount = (uint32_t)st.capsule_edits.size();
			cfs.write(magic, 4);
			cfs.write(reinterpret_cast<const char *>(&version), sizeof(version));
			cfs.write(reinterpret_cast<const char *>(&ccount), sizeof(ccount));
			cfs.write(reinterpret_cast<const char *>(st.capsule_edits.data()), (std::streamsize)(ccount * sizeof(AstraVoxelCapsuleEditOp)));
			if (cfs.good()) saved_items += (int32_t)ccount;
		}
	}

	if (!st.box_edits.empty()) {
		std::filesystem::path box_path = dir / planet_abox_filename(st);
		std::ofstream bfs(box_path, std::ios::binary | std::ios::trunc);
		if (bfs.is_open()) {
			const char magic[4] = { 'A', 'B', 'O', 'X' };
			uint32_t version = 1;
			uint32_t bcount = (uint32_t)st.box_edits.size();
			bfs.write(magic, 4);
			bfs.write(reinterpret_cast<const char *>(&version), sizeof(version));
			bfs.write(reinterpret_cast<const char *>(&bcount), sizeof(bcount));
			bfs.write(reinterpret_cast<const char *>(st.box_edits.data()), (std::streamsize)(bcount * sizeof(AstraVoxelBoxEditOp)));
			if (bfs.good()) saved_items += (int32_t)bcount;
		}
	}

	if (!st.water_chunks.empty()) {
		std::filesystem::path water_path = dir / planet_awtr_filename(st);
		std::ofstream wfs(water_path, std::ios::binary | std::ios::trunc);
		if (wfs.is_open()) {
			const char magic[4] = { 'A', 'W', 'T', 'R' };
			uint32_t version = 1;
			uint32_t wcount = (uint32_t)st.water_chunks.size();
			wfs.write(magic, 4);
			wfs.write(reinterpret_cast<const char *>(&version), sizeof(version));
			wfs.write(reinterpret_cast<const char *>(&wcount), sizeof(wcount));
			for (const auto &kv : st.water_chunks) {
				uint32_t cell_n = (uint32_t)kv.second.size();
				wfs.write(reinterpret_cast<const char *>(&kv.first), sizeof(AstraVoxelChunkKey));
				wfs.write(reinterpret_cast<const char *>(&cell_n), sizeof(cell_n));
				if (cell_n > 0) {
					wfs.write(reinterpret_cast<const char *>(kv.second.data()), (std::streamsize)(cell_n * sizeof(AstraVoxelWaterCell)));
				}
			}
			if (wfs.good()) saved_items += (int32_t)wcount;
		}
	}
	return saved_items;
}

ASTRA_VOXEL_API int32_t ASTRA_VOXEL_CALL astra_voxel_load_region(
		int64_t planet_id,
		const char *directory_utf8) {
	if (!directory_utf8 || planet_id <= 0) return 0;
	std::lock_guard<std::mutex> lock(g_voxel_mutex);
	auto it = g_planets.find(planet_id);
	if (it == g_planets.end()) return 0;

	PlanetState &st = it->second;
	int32_t loaded_items = 0;

	std::filesystem::path file_path = std::filesystem::path(directory_utf8) / planet_avox_filename(st);
	std::ifstream ifs(file_path, std::ios::binary);
	if (ifs.is_open()) {
		char magic[4] = {};
		uint32_t version = 0;
		uint32_t count = 0;
		ifs.read(magic, 4);
		ifs.read(reinterpret_cast<char *>(&version), sizeof(version));
		ifs.read(reinterpret_cast<char *>(&count), sizeof(count));
		if (ifs.good() && std::memcmp(magic, "AVOX", 4) == 0 && version == 1 && count <= 1000000U) {
			st.edits.resize(count);
			ifs.read(reinterpret_cast<char *>(st.edits.data()), (std::streamsize)(count * sizeof(AstraVoxelEditOp)));
			if (ifs.good()) {
				st.chunk_edit_indices.clear();
				for (size_t i = 0; i < st.edits.size(); ++i) {
					index_edit_to_chunks(st, i);
				}
				loaded_items += (int32_t)count;
			} else {
				st.edits.clear();
			}
		}
	}

	std::filesystem::path capsule_path = std::filesystem::path(directory_utf8) / planet_acaps_filename(st);
	std::ifstream cfs(capsule_path, std::ios::binary);
	if (cfs.is_open()) {
		char magic[4] = {};
		uint32_t version = 0;
		uint32_t ccount = 0;
		cfs.read(magic, 4);
		cfs.read(reinterpret_cast<char *>(&version), sizeof(version));
		cfs.read(reinterpret_cast<char *>(&ccount), sizeof(ccount));
		if (cfs.good() && std::memcmp(magic, "ACAP", 4) == 0 && version == 1 && ccount <= 1000000U) {
			st.capsule_edits.resize(ccount);
			cfs.read(reinterpret_cast<char *>(st.capsule_edits.data()), (std::streamsize)(ccount * sizeof(AstraVoxelCapsuleEditOp)));
			st.chunk_capsule_indices.clear();
			if (cfs.good()) {
				for (size_t i = 0; i < st.capsule_edits.size(); ++i) {
					index_capsule_to_chunks(st, i);
				}
				loaded_items += (int32_t)ccount;
			} else {
				st.capsule_edits.clear();
			}
		}
	}

	std::filesystem::path box_path = std::filesystem::path(directory_utf8) / planet_abox_filename(st);
	std::ifstream bfs(box_path, std::ios::binary);
	if (bfs.is_open()) {
		char magic[4] = {};
		uint32_t version = 0;
		uint32_t bcount = 0;
		bfs.read(magic, 4);
		bfs.read(reinterpret_cast<char *>(&version), sizeof(version));
		bfs.read(reinterpret_cast<char *>(&bcount), sizeof(bcount));
		if (bfs.good() && std::memcmp(magic, "ABOX", 4) == 0 && version == 1 && bcount <= 1000000U) {
			st.box_edits.resize(bcount);
			bfs.read(reinterpret_cast<char *>(st.box_edits.data()), (std::streamsize)(bcount * sizeof(AstraVoxelBoxEditOp)));
			st.chunk_box_indices.clear();
			if (bfs.good()) {
				for (size_t i = 0; i < st.box_edits.size(); ++i) {
					index_box_to_chunks(st, i);
				}
				loaded_items += (int32_t)bcount;
			} else {
				st.box_edits.clear();
			}
		}
	}

	std::filesystem::path water_path = std::filesystem::path(directory_utf8) / planet_awtr_filename(st);
	std::ifstream wfs(water_path, std::ios::binary);
	if (wfs.is_open()) {
		char magic[4] = {};
		uint32_t version = 0;
		uint32_t wcount = 0;
		wfs.read(magic, 4);
		wfs.read(reinterpret_cast<char *>(&version), sizeof(version));
		wfs.read(reinterpret_cast<char *>(&wcount), sizeof(wcount));
		if (wfs.good() && std::memcmp(magic, "AWTR", 4) == 0 && version == 1 && wcount <= 1000000U) {
			st.water_chunks.clear();
			for (uint32_t i = 0; i < wcount; ++i) {
				AstraVoxelChunkKey key{};
				uint32_t cell_n = 0;
				wfs.read(reinterpret_cast<char *>(&key), sizeof(key));
				wfs.read(reinterpret_cast<char *>(&cell_n), sizeof(cell_n));
				if (!wfs.good() || cell_n > 4096U) {
					st.water_chunks.clear();
					break;
				}
				std::vector<AstraVoxelWaterCell> cells(cell_n);
				if (cell_n > 0) {
					wfs.read(reinterpret_cast<char *>(cells.data()), (std::streamsize)(cell_n * sizeof(AstraVoxelWaterCell)));
				}
				if (!wfs.good()) {
					st.water_chunks.clear();
					break;
				}
				st.water_chunks[key] = std::move(cells);
			}
			loaded_items += (int32_t)st.water_chunks.size();
		}
	}
	return loaded_items;
}

ASTRA_VOXEL_API int32_t ASTRA_VOXEL_CALL astra_voxel_get_edit_count(int64_t planet_id) {
	std::lock_guard<std::mutex> lock(g_voxel_mutex);
	auto it = g_planets.find(planet_id);
	if (it == g_planets.end()) return 0;
	return (int32_t)(it->second.edits.size() + it->second.capsule_edits.size() + it->second.box_edits.size());
}

ASTRA_VOXEL_API int32_t ASTRA_VOXEL_CALL astra_voxel_sample_sdf_grid(
		int64_t planet_id,
		double box_min_x, double box_min_y, double box_min_z,
		float step_x, float step_y, float step_z,
		int32_t nx, int32_t ny, int32_t nz,
		const float *terrain_heights_xz,
		int32_t heights_stride_x,
		float *out_sdf) {
	if (!out_sdf || nx <= 0 || ny <= 0 || nz <= 0) return 0;
	if (terrain_heights_xz && heights_stride_x <= 0) return 0;

	// Copy what the samples read, then sample without the lock. The height-field path applies every edit to
	// every sample (it has no chunk index), so it copies them all; the planet path copies the box's region.
	PlanetState snapshot;
	const PlanetState *st = nullptr;
	if (terrain_heights_xz) {
		std::lock_guard<std::mutex> lock(g_voxel_mutex);
		auto it = g_planets.find(planet_id);
		if (it != g_planets.end()) {
			snapshot.edits = it->second.edits;
			snapshot.capsule_edits = it->second.capsule_edits;
			snapshot.box_edits = it->second.box_edits;
			st = &snapshot;
		}
	} else {
		const double max_x = box_min_x + (double)(nx - 1) * (double)step_x;
		const double max_y = box_min_y + (double)(ny - 1) * (double)step_y;
		const double max_z = box_min_z + (double)(nz - 1) * (double)step_z;
		if (snapshot_planet_region(planet_id, std::min(box_min_x, max_x), std::min(box_min_y, max_y), std::min(box_min_z, max_z),
					std::max(box_min_x, max_x), std::max(box_min_y, max_y), std::max(box_min_z, max_z), snapshot)) {
			st = &snapshot;
		}
	}

	for (int32_t iz = 0; iz < nz; ++iz) {
		double wz = box_min_z + (double)iz * (double)step_z;
		for (int32_t iy = 0; iy < ny; ++iy) {
			double wy = box_min_y + (double)iy * (double)step_y;
			for (int32_t ix = 0; ix < nx; ++ix) {
				double wx = box_min_x + (double)ix * (double)step_x;
				float sdf;
				if (terrain_heights_xz) {
					float h = terrain_heights_xz[(size_t)iz * (size_t)heights_stride_x + ix];
					sdf = (float)(wy - (double)h);
					if (st) {
						const float natural_sdf = sdf;
						const int32_t natural_mat = 0;
						int32_t mat = 0;
						for (const AstraVoxelEditOp &op : st->edits) {
							sdf = apply_edit_op(op, sdf, natural_sdf, wx, wy, wz, mat);
							if (mat == 0) {
								mat = natural_mat;
							}
						}
						for (const AstraVoxelCapsuleEditOp &cap : st->capsule_edits) {
							sdf = apply_capsule_edit_op(cap, sdf, wx, wy, wz, mat);
						}
						for (const AstraVoxelBoxEditOp &box : st->box_edits) {
							sdf = apply_box_edit_op(box, sdf, wx, wy, wz, mat);
						}
					}
				} else {
					sdf = st ? eval_planet_sdf_unlocked(*st, wx, wy, wz, nullptr) : 1000.0f;
				}
				out_sdf[((size_t)iz * ny + iy) * nx + ix] = sdf;
			}
		}
	}
	return nx * ny * nz;
}

ASTRA_VOXEL_API int32_t ASTRA_VOXEL_CALL astra_voxel_scatter_chunk_grass(
		int64_t planet_id,
		int32_t lod,
		int64_t cx,
		int64_t cy,
		int64_t cz,
		float density_scale,
		AstraVoxelGrassInstance *out_instances,
		int32_t max_instances) {
	if (!out_instances || max_instances <= 0 || planet_id <= 0) return 0;

	PlanetState st;
	{
		std::lock_guard<std::mutex> lock(g_voxel_mutex);
		auto it = g_planets.find(planet_id);
		if (it == g_planets.end()) return 0;
		st.desc = it->second.desc;
		st.has_ex = it->second.has_ex;
		st.ex = it->second.ex;
		st.shape = it->second.shape;
	}
	float archetype_prob = 0.92f;
	if (st.has_ex) {
		switch (st.ex.archetype) {
			case 2: // Ice
			case 3: // Volcanic
			case 6: // BarrenMoon
				return 0;
			case 1: // Desert
			case 4: // Toxic
				archetype_prob = 0.28f;
				break;
			default:
				archetype_prob = 0.92f;
				break;
		}
	}

	float prob = std::clamp(archetype_prob * std::max(0.05f, density_scale), 0.0f, 1.0f);
	if (prob <= 0.001f) return 0;

	int span = std::clamp(st.desc.chunk_span, 4, 32);
	float vox = std::max(0.25f, st.desc.base_voxel_size_m) * (float)(1 << std::clamp(lod, 0, 5));
	double chunk_m = (double)span * (double)vox;
	double origin_x = (double)cx * chunk_m;
	double origin_y = (double)cy * chunk_m;
	double origin_z = (double)cz * chunk_m;

	int gs = span + 2;
	{
		// Grid corners span + 1 voxels out; gradients 0.35 voxel past a point inside a cell.
		const double margin = 2.0 * (double)vox;
		const double extent = (double)(gs - 1) * (double)vox;
		if (!snapshot_planet_region(planet_id, origin_x - margin, origin_y - margin, origin_z - margin,
					origin_x + extent + margin, origin_y + extent + margin, origin_z + extent + margin, st)) {
			return 0;
		}
	}
	std::vector<float> sdf(gs * gs * gs);
	std::vector<int32_t> mat(gs * gs * gs);
	auto gidx = [gs](int x, int y, int z) -> size_t {
		return (size_t)((z * gs + y) * gs + x);
	};

	for (int z = 0; z < gs; ++z) {
		for (int y = 0; y < gs; ++y) {
			for (int x = 0; x < gs; ++x) {
				int32_t m = 1;
				float s = eval_planet_sdf_unlocked(st, origin_x + x * vox, origin_y + y * vox, origin_z + z * vox, &m);
				sdf[gidx(x, y, z)] = s;
				mat[gidx(x, y, z)] = m;
			}
		}
	}

	double sea_r = st.has_ex ? (st.desc.radius_m + (double)st.ex.sea_level_offset_m) : (st.desc.radius_m - 10.0);
	uint32_t gseed = st.desc.seed ^ 0x47524153U;
	int32_t count = 0;

	for (int z = 0; z < span && count < max_instances; ++z) {
		for (int y = 0; y < span && count < max_instances; ++y) {
			for (int x = 0; x < span && count < max_instances; ++x) {
				float s0 = sdf[gidx(x, y, z)];
				// Check surface crossing along +X, +Y, or +Z
				float sx = sdf[gidx(x + 1, y, z)];
				float sy = sdf[gidx(x, y + 1, z)];
				float sz = sdf[gidx(x, y, z + 1)];
				bool cx_hit = (s0 < 0.0f) != (sx < 0.0f);
				bool cy_hit = (s0 < 0.0f) != (sy < 0.0f);
				bool cz_hit = (s0 < 0.0f) != (sz < 0.0f);
				if (!cx_hit && !cy_hit && !cz_hit) continue;

				int32_t cell_mat = mat[gidx(x, y, z)];
				if (cell_mat != 1) continue; // SurfaceTopsoil only

				float h0 = hash31((int64_t)cx * span + x, (int64_t)cy * span + y, (int64_t)cz * span + z, gseed);
				if (h0 > prob) continue;

				float jx = hash31(x + 17, y + 31, z + 47, gseed ^ 0x1111U);
				float jy = hash31(x + 53, y + 71, z + 89, gseed ^ 0x2222U);
				float jz = hash31(x + 97, y + 11, z + 13, gseed ^ 0x3333U);
				float lx = ((float)x + 0.15f + jx * 0.70f) * vox;
				float ly = ((float)y + 0.15f + jy * 0.70f) * vox;
				float lz = ((float)z + 0.15f + jz * 0.70f) * vox;

				double wx = origin_x + lx;
				double wy = origin_y + ly;
				double wz = origin_z + lz;

				// Project onto exact SDF zero-surface along gradient
				int32_t surf_mat = 1;
				float s_pt = eval_planet_sdf_unlocked(st, wx, wy, wz, &surf_mat);
				if (surf_mat != 1) continue;
				Vec3f n = eval_gradient_unlocked(st, wx, wy, wz, vox * 0.35f);
				lx -= n.x * s_pt;
				ly -= n.y * s_pt;
				lz -= n.z * s_pt;
				wx = origin_x + lx;
				wy = origin_y + ly;
				wz = origin_z + lz;

				double rx = wx - st.desc.center_x, ry = wy - st.desc.center_y, rz = wz - st.desc.center_z;
				double r = std::sqrt(rx * rx + ry * ry + rz * rz);
				if (r < sea_r) continue;
				double inv_r = r > 1e-6 ? 1.0 / r : 1.0;
				float up_dot = (float)((rx * n.x + ry * n.y + rz * n.z) * inv_r);
				if (up_dot < 0.70f) continue;

				AstraVoxelGrassInstance &inst = out_instances[count++];
				inst.px = lx;
				inst.py = ly;
				inst.pz = lz;
				inst.nx = n.x;
				inst.ny = n.y;
				inst.nz = n.z;
				inst.scale = 0.85f + hash31(x, y, z, gseed ^ 0x4444U) * 0.65f;
				inst.tint = hash31(x + 3, y + 5, z + 7, gseed ^ 0x5555U);
				inst.seed = (uint32_t)(h0 * 4294967295.0f);
			}
		}
	}
	return count;
}

} // extern "C"
