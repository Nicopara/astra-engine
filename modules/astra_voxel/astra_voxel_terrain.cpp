/**************************************************************************/
/*  astra_voxel_terrain.cpp                                               */
/**************************************************************************/
// Procedural terrain columns: a port of a game's managed procedural terrain sampler (value-noise fBm,
// ridged fBm, pond bowls, per-archetype surface shading) that reproduces its output bit for bit.
//
// Parity rules, all of them load-bearing:
// - Every expression keeps the managed evaluation order and types. C# promotes float to double when
//   one operand is double (e.g. `centerX * MacroFrequency * 0.45` multiplies two floats, then by a double)
//   and `long + float` is a float addition; the casts below spell that out.
// - No fused multiply-add: the managed JIT never contracts. Linux builds pass -ffp-contract=off; the pragma
//   keeps this file safe in builds that do not.
// - MathF.Round rounds half to even (nearbyintf in the default rounding mode); MathF.Pow, Cos and Sin
//   call the C library, as powf, cosf and sinf do here.
// - Integer hashes wrap like C# unchecked arithmetic, so they use unsigned types.

#include "astra_voxel_abi.h"

#include <cmath>
#include <cstdint>

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC optimize("fp-contract=off")
#elif defined(__clang__)
#pragma clang fp contract(off)
#elif defined(_MSC_VER)
#pragma fp_contract(off)
#endif

#if defined(__GNUC__) || defined(__clang__)
#define ASTRA_TERRAIN_INLINE inline __attribute__((always_inline))
#elif defined(_MSC_VER)
#define ASTRA_TERRAIN_INLINE __forceinline
#else
#define ASTRA_TERRAIN_INLINE inline
#endif

namespace {

struct Rgb {
	float r, g, b;
};

// System.Math.Clamp(float, float, float): NaN passes through.
inline float clampf(float p_value, float p_min, float p_max) {
	if (p_value < p_min) {
		return p_min;
	}
	if (p_value > p_max) {
		return p_max;
	}
	return p_value;
}

inline double clampd(double p_value, double p_min, double p_max) {
	if (p_value < p_min) {
		return p_min;
	}
	if (p_value > p_max) {
		return p_max;
	}
	return p_value;
}

// System.MathF.Max / Min: NaN wins, and +0 beats -0 for Max (-0 for Min).
inline float mathf_max(float p_x, float p_y) {
	if (p_x != p_y) {
		if (std::isnan(p_x)) {
			return p_x;
		}
		return p_y < p_x ? p_x : p_y;
	}
	return std::signbit(p_y) ? p_x : p_y;
}

inline float mathf_min(float p_x, float p_y) {
	if (p_x != p_y) {
		if (std::isnan(p_x)) {
			return p_x;
		}
		return p_x < p_y ? p_x : p_y;
	}
	return std::signbit(p_x) ? p_x : p_y;
}

inline int32_t wrap_add(int32_t p_a, int32_t p_b) {
	return (int32_t)((uint32_t)p_a + (uint32_t)p_b);
}

inline int32_t wrap_mul(int32_t p_a, int32_t p_b) {
	return (int32_t)((uint32_t)p_a * (uint32_t)p_b);
}

ASTRA_TERRAIN_INLINE float hash01(int64_t p_x, int64_t p_z, int32_t p_seed) {
	uint64_t h = ((uint64_t)p_x * 374761393ull) ^ ((uint64_t)p_z * 668265263ull) ^ ((uint64_t)(int64_t)p_seed * 2246822519ull);
	h = (h ^ (h >> 13)) * 1274126177ull;
	h ^= (h >> 16);
	return (float)(h & 0xFFFFFFull) * (1.0f / 16777216.0f);
}

ASTRA_TERRAIN_INLINE float hash_noise_2d(double p_x, double p_z, int32_t p_seed) {
	const int64_t xi = (int64_t)std::floor(p_x);
	const int64_t zi = (int64_t)std::floor(p_z);
	const float fx = (float)(p_x - (double)xi);
	const float fz = (float)(p_z - (double)zi);

	const float ux = fx * fx * (3.0f - 2.0f * fx);
	const float uz = fz * fz * (3.0f - 2.0f * fz);

	const float a = hash01(xi, zi, p_seed);
	const float b = hash01(xi + 1, zi, p_seed);
	const float c = hash01(xi, zi + 1, p_seed);
	const float d = hash01(xi + 1, zi + 1, p_seed);

	const float top = a + (b - a) * ux;
	const float bot = c + (d - c) * ux;
	return (top + (bot - top) * uz) * 2.0f - 1.0f;
}

ASTRA_TERRAIN_INLINE float fbm_2d(double p_x, double p_z, int32_t p_seed, int p_octaves) {
	float sum = 0.0f;
	float amp = 0.5f;
	float norm = 0.0f;
	double freq = 1.0;
	for (int i = 0; i < p_octaves; i++) {
		sum += hash_noise_2d(p_x * freq, p_z * freq, wrap_add(p_seed, wrap_mul(i, 1013))) * amp;
		norm += amp;
		amp *= 0.5f;
		freq *= 2.03;
	}
	return norm > 0.0f ? sum / norm : 0.0f;
}

ASTRA_TERRAIN_INLINE float ridged_fbm_2d(double p_x, double p_z, int32_t p_seed, int p_octaves) {
	float sum = 0.0f;
	float amp = 0.55f;
	float weight = 1.0f;
	float norm = 0.0f;
	double freq = 1.0;
	for (int i = 0; i < p_octaves; i++) {
		float n = 1.0f - std::fabs(hash_noise_2d(p_x * freq, p_z * freq, wrap_add(p_seed, wrap_mul(i, 1619))));
		n = n * n * weight;
		weight = clampf(n * 1.85f, 0.1f, 1.0f);
		sum += n * amp;
		norm += amp;
		amp *= 0.5f;
		freq *= 2.07;
	}
	return norm > 0.0f ? sum / norm : 0.0f;
}

// The pond rim heights a call has computed, by pond cell. The managed sampler keeps a shared cache with
// the same values; here each call keeps its own, so nothing is shared between threads.
struct RimCache {
	static constexpr int SIZE = 128;
	int64_t cell_x[SIZE];
	int64_t cell_z[SIZE];
	float rim[SIZE];
	bool used[SIZE] = {};

	static int slot(int64_t p_x, int64_t p_z) {
		uint64_t h = (uint64_t)p_x * 0x9E3779B97F4A7C15ull ^ (uint64_t)p_z * 0xC2B2AE3D27D4EB4Full;
		return (int)((h >> 32) & (SIZE - 1));
	}

	bool find(int64_t p_x, int64_t p_z, float &r_rim) const {
		int s = slot(p_x, p_z);
		for (int probe = 0; probe < SIZE; probe++) {
			const int i = (s + probe) & (SIZE - 1);
			if (!used[i]) {
				return false;
			}
			if (cell_x[i] == p_x && cell_z[i] == p_z) {
				r_rim = rim[i];
				return true;
			}
		}
		return false;
	}

	void add(int64_t p_x, int64_t p_z, float p_rim) {
		int s = slot(p_x, p_z);
		for (int probe = 0; probe < SIZE / 2; probe++) {
			const int i = (s + probe) & (SIZE - 1);
			if (!used[i]) {
				used[i] = true;
				cell_x[i] = p_x;
				cell_z[i] = p_z;
				rim[i] = p_rim;
				return;
			}
		}
		// Full enough: the value is recomputed next time, which gives the same result.
	}
};

// What eval_pond_bowl decides for one pond cell. It depends on the cell alone, and a chunk's columns fall in
// a handful of cells, so a call keeps the last few instead of hashing and sampling the continent per column.
struct PondCell {
	int64_t cell_x = 0;
	int64_t cell_z = 0;
	bool valid = false;
	bool has_pond = false;
	float center_x = 0.0f;
	float center_z = 0.0f;
	float radius = 0.0f;
	float bowl_depth = 0.0f;
};

class Terrain {
public:
	int32_t seed = 0;
	int32_t archetype = 0;
	float mountain_amplitude = 0.0f;
	float macro_frequency = 0.0f;
	float sea_level = 0.0f;
	Rgb primary = {}, secondary = {}, deep = {}, water = {};
	RimCache rims;
	static constexpr int POND_CELL_SLOTS = 16;
	PondCell pond_cells[POND_CELL_SLOTS];

	float sample_height(double p_abs_x, double p_abs_z) {
		const double sx = p_abs_x * (double)macro_frequency;
		const double sz = p_abs_z * (double)macro_frequency;

		const float continent = fbm_2d(sx * 0.45, sz * 0.45, seed, 3);
		const float ridges = ridged_fbm_2d(sx * 1.15, sz * 1.15, wrap_add(seed, 7919), 5);
		const float micro = fbm_2d(p_abs_x * 0.012, p_abs_z * 0.012, wrap_add(seed, 15485), 2);

		const float land_mask = clampf((continent + 0.18f) * 1.35f, -0.35f, 1.0f);
		float h = raw_height_from_noise(land_mask, ridges, micro);

		int64_t pond_cell_x, pond_cell_z;
		float center_x, center_z, radius, bowl_depth;
		if (eval_pond_bowl(p_abs_x, p_abs_z, pond_cell_x, pond_cell_z, center_x, center_z, radius, bowl_depth)) {
			const float dx = (float)(p_abs_x - (double)center_x);
			const float dz = (float)(p_abs_z - (double)center_z);
			const float dist = std::sqrt(dx * dx + dz * dz);
			const float outer = radius + 6.0f;
			if (dist < outer) {
				const float rim_ref_y = pond_rim_height_cached(pond_cell_x, pond_cell_z, center_x, center_z, radius);
				const float t = clampf(dist / radius, 0.0f, 1.0f);
				const float inner = 1.0f - t * t * (3.0f - 2.0f * t);
				const float target_bowl_y = rim_ref_y - bowl_depth * inner;
				float weight = dist <= radius ? 1.0f : (1.0f - clampf((dist - radius) / 6.0f, 0.0f, 1.0f));
				weight = weight * weight * (3.0f - 2.0f * weight);
				h = h + (mathf_min(h, target_bowl_y) - h) * weight;
			}
		}
		// Hand-authored stamps are managed callbacks: callers with stamps use the managed sampler.
		return h;
	}

	void sample_surface_color(float p_height, uint8_t &r_mat, uint32_t &r_rgb) const {
		const float elev = p_height - sea_level;
		const float amp = mathf_max(1.0f, mountain_amplitude + 48.0f + 7.5f);
		const float t = clampf(elev / amp, 0.0f, 1.0f);
		const float depth = clampf(-elev / (amp * 0.35f), 0.0f, 1.0f);

		const float tint = 0.5f + 0.5f * hash_noise_2d((double)p_height * 0.021, (double)p_height * 0.007, wrap_add(seed, 4211));
		const float veins = 0.5f + 0.5f * hash_noise_2d((double)p_height * 0.083, (double)p_height * 0.031, wrap_add(seed, 9011));

		Rgb col;
		uint8_t mat = MAT_LOWLAND;

		switch (archetype) {
			case 1:
				if (elev <= 0.25f) {
					col = mix(water, deep, depth * 0.8f);
					mat = MAT_WATER;
				} else if (t < 0.30f) {
					col = mix(primary, secondary, tint * 0.55f);
					mat = MAT_SAND;
				} else if (t < 0.72f) {
					col = mix(primary, lightened(secondary, 0.08f), veins * 0.5f);
					mat = MAT_LOWLAND;
				} else {
					col = mix(secondary, deep, clampf((t - 0.72f) * 2.2f, 0.0f, 1.0f));
					mat = MAT_ROCK;
				}
				break;
			case 2:
				if (elev <= 0.5f) {
					col = lerp(mix(water, deep, depth * 0.6f), primary, 0.15f);
					mat = MAT_ICE;
				} else if (t < 0.16f) {
					col = mix(secondary, primary, tint);
					mat = MAT_ICE;
				} else {
					col = lerp(mix(primary, secondary, tint * 0.35f), lightened(primary, 0.5f), clampf((t - 0.16f) * 1.5f, 0.0f, 1.0f));
					mat = MAT_SNOW;
				}
				break;
			case 3:
				if (elev <= 0.4f || (veins < 0.22f && t < 0.45f)) {
					col = mix(primary, lightened(primary, 0.25f), veins);
					mat = MAT_LAVA;
				} else if (t < 0.55f) {
					col = mix(secondary, deep, tint * 0.5f);
					mat = MAT_ROCK;
				} else {
					col = mix(secondary, deep, clampf((t - 0.55f) * 1.8f, 0.0f, 1.0f));
					mat = MAT_HIGHLAND;
				}
				break;
			case 4:
				if (elev <= 0.3f) {
					col = mix(deep, water, (1.0f - depth) * 0.8f);
					mat = MAT_WATER;
				} else if (t < 0.18f) {
					col = mix(water, primary, tint * 0.6f);
					mat = MAT_SAND;
				} else if (t < 0.60f) {
					col = mix(primary, secondary, tint * 0.45f);
					mat = MAT_LOWLAND;
				} else {
					col = mix(secondary, deep, clampf((t - 0.60f) * 2.0f, 0.0f, 1.0f));
					mat = MAT_ROCK;
				}
				break;
			case 5:
				if (elev <= 0.3f) {
					col = mix(deep, water, (1.0f - depth) * 0.85f);
					mat = MAT_WATER;
				} else if (t < 0.14f) {
					col = mix(secondary, primary, 0.4f + tint * 0.3f);
					mat = MAT_SAND;
				} else if (t < 0.62f) {
					col = mix(primary, darkened(primary, 0.2f), tint);
					mat = MAT_LOWLAND;
				} else if (t < 0.86f) {
					col = mix(secondary, deep, tint * 0.5f);
					mat = MAT_HIGHLAND;
				} else {
					col = mix(secondary, lightened(primary, 0.4f), 0.5f);
					mat = MAT_SNOW;
				}
				break;
			case 6: {
				const float crater = hash_noise_2d((double)p_height * 0.006, (double)p_height * 0.013, wrap_add(seed, 7331));
				const float rim = clampf(crater * 0.5f + 0.5f, 0.0f, 1.0f);
				if (crater < -0.45f) {
					col = mix(deep, secondary, rim);
					mat = MAT_REGOLITH;
				} else if (t < 0.5f) {
					col = mix(secondary, primary, rim * 0.5f + tint * 0.2f);
					mat = MAT_REGOLITH;
				} else {
					col = mix(primary, lightened(primary, 0.15f), rim);
					mat = MAT_HIGHLAND;
				}
				break;
			}
			case 7:
				if (elev <= 0.4f) {
					col = mix(deep, water, clampf(1.0f - depth, 0.0f, 1.0f));
					mat = depth > 0.55f ? MAT_DEEP_WATER : MAT_WATER;
				} else if (t < 0.05f) {
					col = mix(lightened(water, 0.1f), primary, tint * 0.6f);
					mat = MAT_SAND;
				} else {
					col = mix(primary, secondary, tint * 0.5f);
					mat = MAT_LOWLAND;
				}
				break;
			case 0:
			default:
				if (elev <= 0.35f) {
					col = mix(deep, water, clampf(1.0f - depth, 0.0f, 1.0f));
					mat = depth > 0.5f ? MAT_DEEP_WATER : MAT_WATER;
				} else if (t < 0.03f) {
					col = mix(secondary, primary, 0.35f + tint * 0.3f);
					mat = MAT_SAND;
				} else if (t < 0.18f) {
					col = mix(primary, secondary, tint * 0.35f);
					mat = MAT_LOWLAND;
				} else if (t < 0.55f) {
					col = mix(primary, secondary, 0.35f + veins * 0.4f);
					mat = MAT_HIGHLAND;
				} else if (t < 0.80f) {
					col = mix(secondary, deep, clampf((t - 0.55f) * 2.4f, 0.0f, 1.0f));
					mat = MAT_ROCK;
				} else {
					col = mix(secondary, lightened(primary, 0.5f), clampf((t - 0.80f) * 2.5f, 0.0f, 1.0f));
					mat = MAT_SNOW;
				}
				break;
		}

		r_mat = mat;
		r_rgb = ((uint32_t)to_byte(col.r) << 16) | ((uint32_t)to_byte(col.g) << 8) | (uint32_t)to_byte(col.b);
	}

private:
	static constexpr uint8_t MAT_DEEP_WATER = 0;
	static constexpr uint8_t MAT_WATER = 1;
	static constexpr uint8_t MAT_SAND = 2;
	static constexpr uint8_t MAT_LOWLAND = 3;
	static constexpr uint8_t MAT_HIGHLAND = 4;
	static constexpr uint8_t MAT_ROCK = 5;
	static constexpr uint8_t MAT_SNOW = 6;
	static constexpr uint8_t MAT_LAVA = 7;
	static constexpr uint8_t MAT_REGOLITH = 8;
	static constexpr uint8_t MAT_ICE = 9;

	static constexpr double POND_CELL_SPAN = 120.0;

	// Godot.Color.Lerp: from + (to - from) * weight per channel, in float.
	static Rgb lerp(const Rgb &p_a, const Rgb &p_b, float p_w) {
		return Rgb{ p_a.r + ((p_b.r - p_a.r) * p_w), p_a.g + ((p_b.g - p_a.g) * p_w), p_a.b + ((p_b.b - p_a.b) * p_w) };
	}

	static Rgb mix(const Rgb &p_a, const Rgb &p_b, float p_w) {
		return lerp(p_a, p_b, clampf(p_w, 0.0f, 1.0f));
	}

	static Rgb lightened(const Rgb &p_c, float p_amount) {
		Rgb r = p_c;
		r.r += (1.0f - r.r) * p_amount;
		r.g += (1.0f - r.g) * p_amount;
		r.b += (1.0f - r.b) * p_amount;
		return r;
	}

	static Rgb darkened(const Rgb &p_c, float p_amount) {
		Rgb r = p_c;
		r.r *= 1.0f - p_amount;
		r.g *= 1.0f - p_amount;
		r.b *= 1.0f - p_amount;
		return r;
	}

	// (byte)Math.Clamp((int)MathF.Round(channel * 255f), 0, 255), half to even.
	static uint8_t to_byte(float p_channel) {
		const float r = std::nearbyint(p_channel * 255.0f);
		if (!(r > 0.0f)) {
			return 0;
		}
		if (r >= 255.0f) {
			return 255;
		}
		return (uint8_t)(int)r;
	}

	float raw_height_from_noise(float p_land_mask, float p_ridges, float p_micro) const {
		if (p_land_mask <= 0.0f) {
			return sea_level + p_land_mask * 140.0f;
		}
		const float plains = p_land_mask * 48.0f;
		const float peaks = std::pow(clampf(p_ridges, 0.0f, 1.0f), 2.1f) * mountain_amplitude * clampf(p_land_mask * 1.15f, 0.0f, 1.0f);
		return sea_level + plains + peaks + p_micro * 7.5f;
	}

	float raw_height(double p_abs_x, double p_abs_z) const {
		const double sx = p_abs_x * (double)macro_frequency;
		const double sz = p_abs_z * (double)macro_frequency;
		const float continent = fbm_2d(sx * 0.45, sz * 0.45, seed, 3);
		const float ridges = ridged_fbm_2d(sx * 1.15, sz * 1.15, wrap_add(seed, 7919), 5);
		const float micro = fbm_2d(p_abs_x * 0.012, p_abs_z * 0.012, wrap_add(seed, 15485), 2);
		const float land_mask = clampf((continent + 0.18f) * 1.35f, -0.35f, 1.0f);
		return raw_height_from_noise(land_mask, ridges, micro);
	}

	bool eval_pond_bowl(double p_abs_x, double p_abs_z, int64_t &r_cell_x, int64_t &r_cell_z, float &r_center_x, float &r_center_z, float &r_radius, float &r_bowl_depth) {
		const int64_t cx = (int64_t)std::floor(p_abs_x / POND_CELL_SPAN);
		const int64_t cz = (int64_t)std::floor(p_abs_z / POND_CELL_SPAN);
		r_cell_x = cx;
		r_cell_z = cz;
		PondCell &cell = pond_cells[(((uint64_t)cx * 31u) ^ (uint64_t)cz) & (POND_CELL_SLOTS - 1)];
		if (!cell.valid || cell.cell_x != cx || cell.cell_z != cz) {
			cell.valid = true;
			cell.cell_x = cx;
			cell.cell_z = cz;
			cell.has_pond = eval_pond_cell(cx, cz, cell.center_x, cell.center_z, cell.radius, cell.bowl_depth);
		}
		r_center_x = cell.center_x;
		r_center_z = cell.center_z;
		r_radius = cell.radius;
		r_bowl_depth = cell.bowl_depth;
		return cell.has_pond;
	}

	bool eval_pond_cell(int64_t cx, int64_t cz, float &r_center_x, float &r_center_z, float &r_radius, float &r_bowl_depth) const {

		// The managed sampler guarantees a pond next to the world spawn.
		if (cx == 0 && cz == -1) {
			r_center_x = 34.0f;
			r_center_z = -30.0f;
			r_radius = 18.0f;
			r_bowl_depth = 4.8f;
			return true;
		}

		const float prob = hash01(cx, cz, wrap_add(seed, 8817));
		if (prob < 0.45f) {
			r_center_x = 0.0f;
			r_center_z = 0.0f;
			r_radius = 0.0f;
			r_bowl_depth = 0.0f;
			return false;
		}

		const float jx = 0.28f + hash01(cx, cz, wrap_add(seed, 9103)) * 0.44f;
		const float jz = 0.28f + hash01(cx, cz, wrap_add(seed, 9521)) * 0.44f;
		// C#: (cx + jx) is a float addition (long converted to float), then a double multiply.
		r_center_x = (float)((double)((float)cx + jx) * POND_CELL_SPAN);
		r_center_z = (float)((double)((float)cz + jz) * POND_CELL_SPAN);
		r_radius = 13.0f + hash01(cx, cz, wrap_add(seed, 9973)) * 10.0f;
		r_bowl_depth = 4.2f + hash01(cx, cz, wrap_add(seed, 10459)) * 2.6f;

		// C#: centerX * MacroFrequency is a float product, then a double multiply by 0.45.
		const float c_continent = fbm_2d((double)(r_center_x * macro_frequency) * 0.45, (double)(r_center_z * macro_frequency) * 0.45, seed, 3);
		if (c_continent < -0.10f) {
			r_center_x = 0.0f;
			r_center_z = 0.0f;
			r_radius = 0.0f;
			r_bowl_depth = 0.0f;
			return false;
		}
		return true;
	}

	float pond_rim_height(float p_center_x, float p_center_z, float p_radius) const {
		float min_rim = 3.40282347e+38f;
		for (int i = 0; i < 8; i++) {
			const float ang = (float)i * (3.14159265f * 0.25f);
			const float y = raw_height((double)(p_center_x + std::cos(ang) * p_radius), (double)(p_center_z + std::sin(ang) * p_radius));
			if (y < min_rim) {
				min_rim = y;
			}
		}
		return min_rim;
	}

	float pond_rim_height_cached(int64_t p_cell_x, int64_t p_cell_z, float p_center_x, float p_center_z, float p_radius) {
		float rim;
		if (rims.find(p_cell_x, p_cell_z, rim)) {
			return rim;
		}
		rim = pond_rim_height(p_center_x, p_center_z, p_radius);
		rims.add(p_cell_x, p_cell_z, rim);
		return rim;
	}
};

inline Rgb rgb_of(const float *p_rgb) {
	return Rgb{ p_rgb[0], p_rgb[1], p_rgb[2] };
}

} // namespace

extern "C" ASTRA_VOXEL_API int32_t ASTRA_VOXEL_CALL astra_voxel_generate_terrain_columns(
		const AstraVoxelTerrainColumnsDesc *desc,
		float *out_heights,
		uint8_t *out_material_ids,
		uint32_t *out_packed_rgb8,
		int32_t capacity) {
	if (!desc || !out_heights || !out_material_ids || !out_packed_rgb8) {
		return 0;
	}
	if (desc->count_x <= 0 || desc->count_z <= 0 || desc->count_x > 65536 || desc->count_z > 65536) {
		return 0;
	}
	const int64_t count = (int64_t)desc->count_x * (int64_t)desc->count_z;
	if (count > INT32_MAX || count > (int64_t)capacity || !(desc->step > 0.0) || !std::isfinite(desc->step) ||
			!std::isfinite(desc->origin_x) || !std::isfinite(desc->origin_z) || !std::isfinite(desc->offset)) {
		return 0;
	}

	Terrain terrain;
	terrain.seed = desc->seed;
	terrain.archetype = desc->archetype;
	terrain.mountain_amplitude = desc->mountain_amplitude;
	terrain.macro_frequency = desc->macro_frequency;
	terrain.sea_level = desc->terrain_sea_level;
	terrain.primary = rgb_of(desc->primary_rgb);
	terrain.secondary = rgb_of(desc->secondary_rgb);
	terrain.deep = rgb_of(desc->deep_rgb);
	terrain.water = rgb_of(desc->water_rgb);
	const float sampler_sea = desc->sampler_sea_level;

	for (int32_t j = 0; j < desc->count_z; j++) {
		const double wz = desc->origin_z + ((double)(desc->first_z + j) + desc->offset) * desc->step;
		const int64_t row = (int64_t)j * desc->count_x;
		for (int32_t i = 0; i < desc->count_x; i++) {
			const double wx = desc->origin_x + ((double)(desc->first_x + i) + desc->offset) * desc->step;
			float h = terrain.sample_height(wx, wz);
			if (h - sampler_sea <= 0.25f) {
				h = mathf_max(sampler_sea - 28.0f, h);
			}
			uint8_t mat;
			uint32_t rgb;
			terrain.sample_surface_color(h, mat, rgb);
			out_heights[row + i] = h;
			out_material_ids[row + i] = mat;
			out_packed_rgb8[row + i] = rgb;
		}
	}
	return (int32_t)count;
}
