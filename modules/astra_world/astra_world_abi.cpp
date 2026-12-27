#include "astra_world_abi.h"

#include <algorithm>
#include <cerrno>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

constexpr float TWO_PI = 6.28318530717958647692f;

static inline uint32_t hash_u32(uint64_t a, uint64_t b, uint64_t c, uint32_t seed) {
	uint64_t h = a * 0x9e3779b97f4a7c15ULL ^ b * 0xbf58476d1ce4e5b9ULL ^ c * 0x94d049bb133111ebULL ^ (uint64_t)seed * 0x517cc1b727220a95ULL;
	h = (h ^ (h >> 30)) * 0xbf58476d1ce4e5b9ULL;
	h = (h ^ (h >> 27)) * 0x94d049bb133111ebULL;
	h ^= (h >> 31);
	return (uint32_t)(h & 0xFFFFFFFFU);
}

static inline float hash_f01(uint32_t h) {
	return (float)(h & 0x00FFFFFFU) / (float)0x01000000U;
}

static inline uint64_t splitmix64(uint64_t x) {
	x += 0x9e3779b97f4a7c15ULL;
	x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
	x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
	return x ^ (x >> 31);
}

static inline float rand_range(uint64_t &rng, float lo, float hi) {
	rng = splitmix64(rng);
	float t = (float)((rng >> 40) & 0xFFFFFFULL) / (float)0x1000000ULL;
	return lo + t * (hi - lo);
}

static inline void set_rgb(float &r, float &g, float &b, float rv, float gv, float bv) {
	r = rv;
	g = gv;
	b = bv;
}

static void apply_archetype_palette(AstraWorldPlanetDna &dna) {
	switch (dna.archetype) {
		case 0: // Temperate
			set_rgb(dna.sky_r, dna.sky_g, dna.sky_b, 0.28f, 0.62f, 0.96f);
			set_rgb(dna.fog_r, dna.fog_g, dna.fog_b, 0.55f, 0.78f, 0.95f);
			set_rgb(dna.water_r, dna.water_g, dna.water_b, 0.08f, 0.42f, 0.72f);
			set_rgb(dna.primary_r, dna.primary_g, dna.primary_b, 0.24f, 0.64f, 0.30f);
			set_rgb(dna.secondary_r, dna.secondary_g, dna.secondary_b, 0.46f, 0.34f, 0.22f);
			set_rgb(dna.deep_r, dna.deep_g, dna.deep_b, 0.28f, 0.30f, 0.34f);
			break;
		case 1: // Desert
			set_rgb(dna.sky_r, dna.sky_g, dna.sky_b, 0.92f, 0.68f, 0.42f);
			set_rgb(dna.fog_r, dna.fog_g, dna.fog_b, 0.95f, 0.78f, 0.56f);
			set_rgb(dna.water_r, dna.water_g, dna.water_b, 0.18f, 0.55f, 0.58f);
			set_rgb(dna.primary_r, dna.primary_g, dna.primary_b, 0.86f, 0.66f, 0.36f);
			set_rgb(dna.secondary_r, dna.secondary_g, dna.secondary_b, 0.68f, 0.36f, 0.22f);
			set_rgb(dna.deep_r, dna.deep_g, dna.deep_b, 0.36f, 0.24f, 0.20f);
			break;
		case 2: // Ice
			set_rgb(dna.sky_r, dna.sky_g, dna.sky_b, 0.52f, 0.80f, 0.98f);
			set_rgb(dna.fog_r, dna.fog_g, dna.fog_b, 0.78f, 0.90f, 0.99f);
			set_rgb(dna.water_r, dna.water_g, dna.water_b, 0.15f, 0.55f, 0.78f);
			set_rgb(dna.primary_r, dna.primary_g, dna.primary_b, 0.88f, 0.94f, 0.99f);
			set_rgb(dna.secondary_r, dna.secondary_g, dna.secondary_b, 0.46f, 0.68f, 0.86f);
			set_rgb(dna.deep_r, dna.deep_g, dna.deep_b, 0.22f, 0.32f, 0.46f);
			break;
		case 3: // Volcanic
			set_rgb(dna.sky_r, dna.sky_g, dna.sky_b, 0.42f, 0.16f, 0.12f);
			set_rgb(dna.fog_r, dna.fog_g, dna.fog_b, 0.58f, 0.24f, 0.16f);
			set_rgb(dna.water_r, dna.water_g, dna.water_b, 0.98f, 0.32f, 0.05f);
			set_rgb(dna.primary_r, dna.primary_g, dna.primary_b, 0.18f, 0.16f, 0.18f);
			set_rgb(dna.secondary_r, dna.secondary_g, dna.secondary_b, 0.42f, 0.18f, 0.12f);
			set_rgb(dna.deep_r, dna.deep_g, dna.deep_b, 0.85f, 0.26f, 0.08f);
			break;
		case 4: // Toxic
			set_rgb(dna.sky_r, dna.sky_g, dna.sky_b, 0.48f, 0.74f, 0.24f);
			set_rgb(dna.fog_r, dna.fog_g, dna.fog_b, 0.60f, 0.82f, 0.32f);
			set_rgb(dna.water_r, dna.water_g, dna.water_b, 0.42f, 0.85f, 0.18f);
			set_rgb(dna.primary_r, dna.primary_g, dna.primary_b, 0.45f, 0.68f, 0.24f);
			set_rgb(dna.secondary_r, dna.secondary_g, dna.secondary_b, 0.34f, 0.40f, 0.28f);
			set_rgb(dna.deep_r, dna.deep_g, dna.deep_b, 0.22f, 0.28f, 0.20f);
			break;
		case 5: // AlienLush
			set_rgb(dna.sky_r, dna.sky_g, dna.sky_b, 0.34f, 0.78f, 0.86f);
			set_rgb(dna.fog_r, dna.fog_g, dna.fog_b, 0.66f, 0.52f, 0.88f);
			set_rgb(dna.water_r, dna.water_g, dna.water_b, 0.12f, 0.72f, 0.68f);
			set_rgb(dna.primary_r, dna.primary_g, dna.primary_b, 0.22f, 0.76f, 0.62f);
			set_rgb(dna.secondary_r, dna.secondary_g, dna.secondary_b, 0.58f, 0.32f, 0.74f);
			set_rgb(dna.deep_r, dna.deep_g, dna.deep_b, 0.24f, 0.26f, 0.38f);
			break;
		case 6: // BarrenMoon
			set_rgb(dna.sky_r, dna.sky_g, dna.sky_b, 0.04f, 0.05f, 0.08f);
			set_rgb(dna.fog_r, dna.fog_g, dna.fog_b, 0.12f, 0.13f, 0.16f);
			set_rgb(dna.water_r, dna.water_g, dna.water_b, 0.20f, 0.22f, 0.26f);
			set_rgb(dna.primary_r, dna.primary_g, dna.primary_b, 0.54f, 0.54f, 0.56f);
			set_rgb(dna.secondary_r, dna.secondary_g, dna.secondary_b, 0.36f, 0.36f, 0.40f);
			set_rgb(dna.deep_r, dna.deep_g, dna.deep_b, 0.22f, 0.22f, 0.25f);
			break;
		default: // Oceanic
			set_rgb(dna.sky_r, dna.sky_g, dna.sky_b, 0.18f, 0.66f, 0.98f);
			set_rgb(dna.fog_r, dna.fog_g, dna.fog_b, 0.46f, 0.82f, 0.96f);
			set_rgb(dna.water_r, dna.water_g, dna.water_b, 0.04f, 0.54f, 0.82f);
			set_rgb(dna.primary_r, dna.primary_g, dna.primary_b, 0.84f, 0.78f, 0.56f);
			set_rgb(dna.secondary_r, dna.secondary_g, dna.secondary_b, 0.26f, 0.62f, 0.44f);
			set_rgb(dna.deep_r, dna.deep_g, dna.deep_b, 0.16f, 0.26f, 0.36f);
			break;
	}
}

} // namespace

extern "C" {

ASTRA_WORLD_API int32_t ASTRA_WORLD_CALL astra_world_abi_version(void) {
	return 2;
}

ASTRA_WORLD_API AstraWorldRebaseResult ASTRA_WORLD_CALL astra_world_check_rebase(
		AstraWorldSectorCoord current_origin,
		float anchor_local_x,
		float anchor_local_y,
		float anchor_local_z,
		double sector_size_m,
		int32_t threshold_sectors) {
	AstraWorldRebaseResult res{};
	res.new_origin = current_origin;
	double sec = std::clamp(sector_size_m, 16.0, 4096.0);
	double thresh = (double)std::max(1, threshold_sectors) * sec;

	int64_t dx = std::abs((double)anchor_local_x) >= thresh ? (int64_t)std::floor((double)anchor_local_x / sec) : 0;
	int64_t dy = std::abs((double)anchor_local_y) >= thresh ? (int64_t)std::floor((double)anchor_local_y / sec) : 0;
	int64_t dz = std::abs((double)anchor_local_z) >= thresh ? (int64_t)std::floor((double)anchor_local_z / sec) : 0;

	if (dx == 0 && dy == 0 && dz == 0) {
		return res;
	}

	res.rebased = 1;
	res.new_origin.sx += dx;
	res.new_origin.sy += dy;
	res.new_origin.sz += dz;
	res.shift_x = (float)(-(double)dx * sec);
	res.shift_y = (float)(-(double)dy * sec);
	res.shift_z = (float)(-(double)dz * sec);
	return res;
}

ASTRA_WORLD_API void ASTRA_WORLD_CALL astra_world_abs_to_local(
		AstraWorldSectorCoord origin,
		double sector_size_m,
		double abs_x, double abs_y, double abs_z,
		float *out_x, float *out_y, float *out_z) {
	double sec = std::clamp(sector_size_m, 16.0, 4096.0);
	if (out_x) *out_x = (float)(abs_x - (double)origin.sx * sec);
	if (out_y) *out_y = (float)(abs_y - (double)origin.sy * sec);
	if (out_z) *out_z = (float)(abs_z - (double)origin.sz * sec);
}

ASTRA_WORLD_API int32_t ASTRA_WORLD_CALL astra_world_scatter_sector(
		int64_t sector_x,
		int64_t sector_z,
		double sector_size_m,
		int32_t grid_dim,
		float jitter_01,
		uint32_t world_seed,
		AstraWorldPcgPoint *out_points,
		int32_t max_points) {
	if (!out_points || max_points <= 0 || grid_dim <= 0) return 0;

	int dim = std::clamp(grid_dim, 1, 64);
	double sec = std::clamp(sector_size_m, 16.0, 4096.0);
	double cell = sec / (double)dim;
	float jit = std::clamp(jitter_01, 0.0f, 0.95f);

	double base_x = (double)sector_x * sec;
	double base_z = (double)sector_z * sec;

	int32_t written = 0;
	for (int z = 0; z < dim && written < max_points; ++z) {
		for (int x = 0; x < dim && written < max_points; ++x) {
			uint32_t h0 = hash_u32((uint64_t)sector_x, (uint64_t)sector_z, (uint64_t)(z * dim + x), world_seed);
			uint32_t h1 = hash_u32(h0, (uint64_t)x, (uint64_t)z, world_seed ^ 0xA5A5A5A5U);

			float ox = 0.5f + (hash_f01(h0) - 0.5f) * jit;
			float oz = 0.5f + (hash_f01(h1) - 0.5f) * jit;

			AstraWorldPcgPoint &pt = out_points[written++];
			pt.abs_x = base_x + ((double)x + (double)ox) * cell;
			pt.abs_y = 0.0;
			pt.abs_z = base_z + ((double)z + (double)oz) * cell;
			pt.yaw_rad = hash_f01(h0 ^ h1) * TWO_PI;
			pt.scale = 0.75f + hash_f01(h1 >> 4) * 0.55f;
			pt.variant = h0 & 7U;
			pt.seed = h0;
		}
	}
	return written;
}

ASTRA_WORLD_API int32_t ASTRA_WORLD_CALL astra_world_generate_underground_points(
		int64_t sector_x,
		int64_t sector_z,
		double sector_size_m,
		float min_depth_m,
		float max_depth_m,
		int32_t count,
		uint32_t world_seed,
		AstraWorldPcgPoint *out_points,
		int32_t max_points) {
	if (!out_points || max_points <= 0 || count <= 0) return 0;

	int n = std::min(count, max_points);
	double sec = std::clamp(sector_size_m, 16.0, 4096.0);
	float d_min = std::max(0.5f, min_depth_m);
	float d_max = std::max(d_min + 0.5f, max_depth_m);
	double base_x = (double)sector_x * sec;
	double base_z = (double)sector_z * sec;

	for (int i = 0; i < n; ++i) {
		uint32_t h0 = hash_u32((uint64_t)sector_x, (uint64_t)sector_z, (uint64_t)i, world_seed ^ 0x55AA55AAU);
		uint32_t h1 = hash_u32(h0, (uint64_t)i, 0x1337ULL, world_seed);

		AstraWorldPcgPoint &pt = out_points[i];
		pt.abs_x = base_x + (double)hash_f01(h0) * sec;
		pt.abs_y = -(double)(d_min + hash_f01(h0 ^ h1) * (d_max - d_min));
		pt.abs_z = base_z + (double)hash_f01(h1) * sec;
		pt.yaw_rad = hash_f01(h0 >> 3) * TWO_PI;
		pt.scale = 0.8f + hash_f01(h1 >> 3) * 0.5f;
		pt.variant = h1 & 3U;
		pt.seed = h0;
	}
	return n;
}

ASTRA_WORLD_API uint64_t ASTRA_WORLD_CALL astra_world_parse_seed(const char *text_utf8) {
	if (!text_utf8) return 0x9e3779b97f4a7c15ULL;
	while (*text_utf8 && std::isspace((unsigned char)*text_utf8)) ++text_utf8;
	if (!*text_utf8) return 0x9e3779b97f4a7c15ULL;

	// Trim trailing whitespace length
	size_t len = std::strlen(text_utf8);
	while (len > 0 && std::isspace((unsigned char)text_utf8[len - 1])) --len;
	if (len == 0) return 0x9e3779b97f4a7c15ULL;

	// Minecraft-style: numeric strings map directly to 64-bit integer
	char buf[64];
	if (len < sizeof(buf)) {
		std::memcpy(buf, text_utf8, len);
		buf[len] = '\0';
		char *end_ptr = nullptr;
		errno = 0;
		long long sval = std::strtoll(buf, &end_ptr, 10);
		if (errno == 0 && end_ptr == buf + len) {
			return (uint64_t)sval;
		}
		errno = 0;
		unsigned long long uval = std::strtoull(buf, &end_ptr, 10);
		if (errno == 0 && end_ptr == buf + len) {
			return (uint64_t)uval;
		}
	}

	// FNV-1a 64-bit + SplitMix64 avalanche for arbitrary text seeds
	uint64_t h = 14695981039346656037ULL;
	for (size_t i = 0; i < len; ++i) {
		h ^= (uint8_t)text_utf8[i];
		h *= 1099511628211ULL;
	}
	return splitmix64(h);
}

ASTRA_WORLD_API uint64_t ASTRA_WORLD_CALL astra_world_derive_seed(
		uint64_t parent_seed,
		uint64_t salt_a,
		uint64_t salt_b,
		uint64_t salt_c) {
	uint64_t s = splitmix64(parent_seed ^ (salt_a * 0x9e3779b97f4a7c15ULL));
	s = splitmix64(s ^ (salt_b * 0xbf58476d1ce4e5b9ULL));
	return splitmix64(s ^ (salt_c * 0x94d049bb133111ebULL));
}

ASTRA_WORLD_API uint64_t ASTRA_WORLD_CALL astra_world_planet_address_hash(const AstraWorldPlanetAddress *addr) {
	if (!addr) return 0;
	uint64_t s = splitmix64(addr->universe_seed ^ ((uint64_t)addr->galaxy_id * 0x517cc1b727220a95ULL));
	s = astra_world_derive_seed(s, (uint64_t)(uint32_t)addr->sys_x, (uint64_t)(uint32_t)addr->sys_y, (uint64_t)(uint32_t)addr->sys_z);
	return splitmix64(s ^ ((uint64_t)addr->planet_index * 0xd6e8feb86659fd93ULL));
}

ASTRA_WORLD_API int32_t ASTRA_WORLD_CALL astra_world_format_portal_code(
		const AstraWorldPlanetAddress *addr,
		char *out_buf,
		int32_t max_len) {
	if (!addr || !out_buf || max_len < 24) return 0;
	uint16_t g = (uint16_t)(addr->galaxy_id & 0xFFFFU);
	uint16_t x = (uint16_t)(int16_t)std::clamp(addr->sys_x, -32768, 32767);
	uint16_t y = (uint16_t)(int16_t)std::clamp(addr->sys_y, -32768, 32767);
	uint16_t z = (uint16_t)(int16_t)std::clamp(addr->sys_z, -32768, 32767);
	uint8_t p = (uint8_t)(addr->planet_index & 0xFFU);
	int n = std::snprintf(out_buf, (size_t)max_len, "%04X-%04X-%04X-%04X-%02X", g, x, y, z, p);
	return n > 0 ? n : 0;
}

ASTRA_WORLD_API int32_t ASTRA_WORLD_CALL astra_world_parse_portal_code(
		const char *code_utf8,
		uint64_t universe_seed,
		AstraWorldPlanetAddress *out_addr) {
	if (!code_utf8 || !out_addr) return 0;
	char hex[20] = {};
	int hi = 0;
	for (const char *p = code_utf8; *p; ++p) {
		if (*p == '-' || std::isspace((unsigned char)*p)) continue;
		if (!std::isxdigit((unsigned char)*p) || hi >= 18) return 0;
		hex[hi++] = *p;
	}
	if (hi != 18) return 0;

	auto parse_hex_u16 = [](const char *s) -> uint16_t {
		char tmp[5] = { s[0], s[1], s[2], s[3], '\0' };
		return (uint16_t)std::strtoul(tmp, nullptr, 16);
	};
	char ptmp[3] = { hex[16], hex[17], '\0' };
	out_addr->universe_seed = universe_seed;
	out_addr->galaxy_id = (uint32_t)parse_hex_u16(hex + 0);
	out_addr->sys_x = (int32_t)(int16_t)parse_hex_u16(hex + 4);
	out_addr->sys_y = (int32_t)(int16_t)parse_hex_u16(hex + 8);
	out_addr->sys_z = (int32_t)(int16_t)parse_hex_u16(hex + 12);
	out_addr->planet_index = (uint32_t)std::strtoul(ptmp, nullptr, 16);
	return 1;
}

ASTRA_WORLD_API AstraWorldPlanetDna ASTRA_WORLD_CALL astra_world_generate_planet_dna(
		const AstraWorldPlanetAddress *addr) {
	AstraWorldPlanetDna dna{};
	uint64_t pseed = astra_world_planet_address_hash(addr);
	dna.planet_seed = pseed;
	dna.terrain_seed = (uint32_t)(astra_world_derive_seed(pseed, 1, 0, 0) & 0xFFFFFFFFULL);
	dna.biome_seed   = (uint32_t)(astra_world_derive_seed(pseed, 2, 0, 0) & 0xFFFFFFFFULL);
	dna.cave_seed    = (uint32_t)(astra_world_derive_seed(pseed, 3, 0, 0) & 0xFFFFFFFFULL);
	dna.scatter_seed = (uint32_t)(astra_world_derive_seed(pseed, 4, 0, 0) & 0xFFFFFFFFULL);
	dna.poi_seed     = (uint32_t)(astra_world_derive_seed(pseed, 5, 0, 0) & 0xFFFFFFFFULL);

	uint64_t rng = splitmix64(pseed ^ 0xA1B2C3D4E5F60718ULL);
	dna.archetype = (int32_t)((rng >> 16) % 8ULL);

	dna.radius_m = (double)rand_range(rng, 1600.0f, 5200.0f);
	if (dna.archetype == 6) dna.radius_m *= 0.65; // BarrenMoon

	dna.terrain_amplitude_m = rand_range(rng, 85.0f, 340.0f);
	dna.macro_frequency = rand_range(rng, 0.00035f, 0.0014f);
	dna.cave_strength = rand_range(rng, 0.25f, 0.85f);
	dna.overhang_strength = rand_range(rng, 0.15f, 0.75f);
	dna.sea_level_offset_m = (dna.archetype == 7) ? rand_range(rng, 12.0f, 45.0f)
		: (dna.archetype == 1 || dna.archetype == 6) ? -250.0f
		: rand_range(rng, -25.0f, 15.0f);

	dna.gravity_mps2 = (dna.archetype == 6) ? rand_range(rng, 2.5f, 5.5f) : rand_range(rng, 7.5f, 13.5f);
	dna.atmosphere_density = (dna.archetype == 6) ? rand_range(rng, 0.02f, 0.15f) : rand_range(rng, 0.65f, 1.35f);
	dna.hazard_intensity = (dna.archetype == 0 || dna.archetype == 5) ? rand_range(rng, 0.0f, 0.25f) : rand_range(rng, 0.35f, 1.0f);

	apply_archetype_palette(dna);
	return dna;
}

ASTRA_WORLD_API AstraWorldPlanetDna ASTRA_WORLD_CALL astra_world_generate_planet_dna_ex(
		const AstraWorldPlanetAddress *addr,
		const AstraWorldPlanetGenProfile *profile) {
	if (!profile) {
		return astra_world_generate_planet_dna(addr);
	}

	AstraWorldPlanetDna dna{};
	uint64_t pseed = astra_world_planet_address_hash(addr);
	dna.planet_seed = pseed;
	dna.terrain_seed = (uint32_t)(astra_world_derive_seed(pseed, 1, 0, 0) & 0xFFFFFFFFULL);
	dna.biome_seed   = (uint32_t)(astra_world_derive_seed(pseed, 2, 0, 0) & 0xFFFFFFFFULL);
	dna.cave_seed    = (uint32_t)(astra_world_derive_seed(pseed, 3, 0, 0) & 0xFFFFFFFFULL);
	dna.scatter_seed = (uint32_t)(astra_world_derive_seed(pseed, 4, 0, 0) & 0xFFFFFFFFULL);
	dna.poi_seed     = (uint32_t)(astra_world_derive_seed(pseed, 5, 0, 0) & 0xFFFFFFFFULL);

	uint64_t rng = splitmix64(pseed ^ 0xA1B2C3D4E5F60718ULL);
	dna.archetype = (profile->archetype_override >= 0)
		? (profile->archetype_override % 8)
		: (int32_t)((rng >> 16) % 8ULL);

	double min_r = 1600.0;
	double max_r = 5200.0;
	switch (profile->scale_band) {
		case ASTRA_WORLD_SCALE_MICRO_PLANETOID:
			min_r = 15.0;
			max_r = 250.0;
			break;
		case ASTRA_WORLD_SCALE_SATELLITE:
			min_r = 500.0;
			max_r = 200000.0;
			break;
		case ASTRA_WORLD_SCALE_PLANET:
			min_r = 200000.0;
			max_r = 15000000.0;
			break;
		case ASTRA_WORLD_SCALE_GAS_GIANT:
			min_r = 15000000.0;
			max_r = 30000000.0;
			break;
		default: // ASTRA_WORLD_SCALE_AUTO
			if (profile->min_radius_m > 0.0 && profile->max_radius_m <= 0.0) {
				min_r = profile->min_radius_m;
				max_r = profile->min_radius_m;
			} else if (profile->max_radius_m > 0.0 && profile->min_radius_m <= 0.0) {
				min_r = profile->max_radius_m;
				max_r = profile->max_radius_m;
			}
			break;
	}

	if (profile->min_radius_m > 0.0) {
		min_r = profile->min_radius_m;
	}
	if (profile->max_radius_m > 0.0) {
		max_r = profile->max_radius_m;
	}
	min_r = std::clamp(min_r, 10.0, 30000000.0);
	max_r = std::clamp(max_r, min_r, 30000000.0);

	float r_t = rand_range(rng, 0.0f, 1.0f);
	dna.radius_m = min_r + (double)r_t * (max_r - min_r);
	if (dna.archetype == 6 && profile->min_radius_m <= 0.0 && profile->max_radius_m <= 0.0) {
		dna.radius_m = std::max(10.0, dna.radius_m * 0.65);
	}

	if (profile->amplitude_ratio > 0.0f) {
		dna.terrain_amplitude_m = (float)(dna.radius_m * (double)profile->amplitude_ratio);
	} else if (dna.radius_m < 500.0) {
		dna.terrain_amplitude_m = std::max(1.2f, (float)dna.radius_m * rand_range(rng, 0.06f, 0.16f));
	} else if (dna.radius_m < 10000.0) {
		dna.terrain_amplitude_m = (float)dna.radius_m * rand_range(rng, 0.03f, 0.08f);
	} else {
		dna.terrain_amplitude_m = std::min(25000.0f, (float)dna.radius_m * rand_range(rng, 0.004f, 0.02f));
	}

	if (dna.radius_m < 2000.0) {
		dna.macro_frequency = rand_range(rng, 2.2f, 4.8f) / (float)dna.radius_m;
	} else {
		dna.macro_frequency = rand_range(rng, 0.00025f, 0.0014f);
	}

	dna.cave_strength = rand_range(rng, 0.25f, 0.85f);
	dna.overhang_strength = rand_range(rng, 0.15f, 0.75f);

	float sea_base = (dna.archetype == 7) ? rand_range(rng, 12.0f, 45.0f)
		: (dna.archetype == 1 || dna.archetype == 6) ? -250.0f
		: rand_range(rng, -25.0f, 15.0f);
	if (dna.radius_m < 2000.0) {
		sea_base *= (float)(dna.radius_m / 3000.0);
	}
	dna.sea_level_offset_m = sea_base;

	if (profile->gravity_override_mps2 > 0.0f) {
		dna.gravity_mps2 = profile->gravity_override_mps2;
	} else if (profile->scale_band == ASTRA_WORLD_SCALE_GAS_GIANT || dna.radius_m >= 15000000.0) {
		dna.gravity_mps2 = rand_range(rng, 14.0f, 26.0f);
	} else {
		dna.gravity_mps2 = (dna.archetype == 6) ? rand_range(rng, 2.5f, 5.5f) : rand_range(rng, 7.5f, 13.5f);
	}

	dna.atmosphere_density = (dna.archetype == 6) ? rand_range(rng, 0.02f, 0.15f) : rand_range(rng, 0.65f, 1.35f);
	dna.hazard_intensity = (dna.archetype == 0 || dna.archetype == 5) ? rand_range(rng, 0.0f, 0.25f) : rand_range(rng, 0.35f, 1.0f);

	apply_archetype_palette(dna);
	return dna;
}

static AstraWorldGalaxyProfile sanitize_galaxy_profile(const AstraWorldGalaxyProfile *profile) {
	AstraWorldGalaxyProfile p{};
	if (profile) {
		p = *profile;
	} else {
		p.universe_seed = 0x9e3779b97f4a7c15ULL;
		p.galaxy_id = 0;
		p.morphology = ASTRA_WORLD_GALAXY_BARRED_SPIRAL;
	}
	if (p.morphology < ASTRA_WORLD_GALAXY_BARRED_SPIRAL || p.morphology > ASTRA_WORLD_GALAXY_RING) {
		p.morphology = ASTRA_WORLD_GALAXY_BARRED_SPIRAL;
	}
	p.radius_ly = (p.radius_ly <= 0.0f) ? 52850.0f : std::max(p.radius_ly, 100.0f);
	p.disk_thickness_ly = (p.disk_thickness_ly <= 0.0f) ? 1500.0f : std::max(p.disk_thickness_ly, 50.0f);
	p.bulge_radius_ly = (p.bulge_radius_ly <= 0.0f) ? 8000.0f : std::max(p.bulge_radius_ly, 50.0f);
	p.arm_count = (p.arm_count <= 0) ? 4 : std::clamp(p.arm_count, 1, 12);
	p.arm_twist = (p.arm_twist <= 0.0f) ? 4.2f : p.arm_twist;
	p.bar_length_ly = (p.bar_length_ly <= 0.0f) ? 13000.0f : p.bar_length_ly;
	p.cell_size_ly = (p.cell_size_ly <= 0.0f) ? 16.0f : std::max(p.cell_size_ly, 0.25f);
	p.star_density_scale = (p.star_density_scale <= 0.0f) ? 1.0f : std::clamp(p.star_density_scale, 0.01f, 10.0f);
	return p;
}

static inline double smoothstep_d(double edge0, double edge1, double x) {
	if (edge1 <= edge0) return x >= edge1 ? 1.0 : 0.0;
	double t = std::clamp((x - edge0) / (edge1 - edge0), 0.0, 1.0);
	return t * t * (3.0 - 2.0 * t);
}

static float sample_galaxy_density_impl(const AstraWorldGalaxyProfile &p, double x_ly, double y_ly, double z_ly) {
	const double radius = (double)p.radius_ly;
	const double max_r = radius * 1.15;
	const double r_xz_sq = x_ly * x_ly + z_ly * z_ly;
	const double r_xz = std::sqrt(r_xz_sq);
	if (r_xz >= max_r) {
		return 0.0f;
	}

	const double bulge_r = (double)p.bulge_radius_ly;
	const double thickness = (double)p.disk_thickness_ly;
	const bool is_3d_spheroid = (p.morphology == ASTRA_WORLD_GALAXY_ELLIPTICAL || p.morphology == ASTRA_WORLD_GALAXY_DWARF_CLUSTER);
	const double y_limit = is_3d_spheroid ? max_r : std::max(thickness * 6.0, bulge_r * 2.0);
	if (std::abs(y_ly) >= y_limit) {
		return 0.0f;
	}

	const double taper = (1.0 - smoothstep_d(radius * 0.90, max_r, r_xz)) *
		(1.0 - smoothstep_d(y_limit * 0.75, y_limit, std::abs(y_ly)));
	if (taper <= 0.0) {
		return 0.0f;
	}

	const uint64_t gal_hash = splitmix64(p.universe_seed ^ ((uint64_t)p.galaxy_id * 0x517cc1b727220a95ULL));
	const double galaxy_phase = (double)((gal_hash >> 40) & 0xFFFFFFULL) / (double)0x1000000ULL * (double)TWO_PI;
	const double r_3d = std::sqrt(r_xz_sq + y_ly * y_ly);

	double raw = 0.0;
	if (p.morphology == ASTRA_WORLD_GALAXY_ELLIPTICAL) {
		const double a = radius * 0.35;
		const double b = radius * 0.24;
		const double c = radius * 0.30;
		const double r_ell = std::sqrt((x_ly * x_ly) / (a * a) + (y_ly * y_ly) / (b * b) + (z_ly * z_ly) / (c * c));
		raw = std::exp(-std::pow(r_ell, 0.75) * 1.8);
	} else if (p.morphology == ASTRA_WORLD_GALAXY_DWARF_CLUSTER) {
		const double core_r = radius * 0.28;
		const double base_d = std::exp(-r_3d / core_r);
		const double clump_freq = 4.5 / std::max(core_r, 1.0);
		const double clump = 0.65 + 0.35 * std::sin(x_ly * clump_freq + galaxy_phase) *
			std::cos(z_ly * clump_freq - galaxy_phase * 0.5) *
			std::cos(y_ly * clump_freq * 1.3);
		raw = base_d * std::clamp(clump, 0.2, 1.2);
	} else {
		// Disk morphologies: BarredSpiral (0), Spiral (1), Ring (4)
		const double bulge_d = std::exp(-0.5 * (r_xz_sq / (bulge_r * bulge_r * 0.25) + (y_ly * y_ly) / (bulge_r * bulge_r * 0.12)));
		const double disk_vertical = std::exp(-std::abs(y_ly) / (thickness * 0.45));
		const double disk_radial = std::exp(-r_xz / (radius * 0.32));
		const double halo = 0.04 * std::exp(-r_3d / (radius * 0.45));

		if (p.morphology == ASTRA_WORLD_GALAXY_RING) {
			const double ring_r = radius * 0.62;
			const double ring_w = std::max(radius * 0.12, 100.0);
			const double ring_d = std::exp(-0.5 * ((r_xz - ring_r) / ring_w) * ((r_xz - ring_r) / ring_w));
			raw = std::max(bulge_d * 0.65, ring_d * disk_vertical * 0.85 + 0.08 * disk_radial * disk_vertical) + halo;
		} else {
			double bar_d = 0.0;
			if (p.morphology == ASTRA_WORLD_GALAXY_BARRED_SPIRAL) {
				const double ca = std::cos(galaxy_phase);
				const double sa = std::sin(galaxy_phase);
				const double bx = x_ly * ca + z_ly * sa;
				const double bz = -x_ly * sa + z_ly * ca;
				const double bar_half = std::max((double)p.bar_length_ly * 0.5, 100.0);
				const double bar_width = std::max(bulge_r * 0.35, 100.0);
				bar_d = std::exp(-0.5 * ((bx * bx) / (bar_half * bar_half) + (bz * bz) / (bar_width * bar_width) +
					(y_ly * y_ly) / (thickness * thickness * 0.5)));
			}

			const double theta = std::atan2(z_ly, x_ly) - galaxy_phase;
			const double log_r = std::log(1.0 + r_xz / std::max(bulge_r * 0.5, 100.0));
			const double arm_phase = (double)p.arm_count * (theta - (double)p.arm_twist * log_r);
			const double arm_wave = 0.5 + 0.5 * std::cos(arm_phase);
			const double arm_factor = arm_wave * arm_wave;
			const double arm_start = (p.morphology == ASTRA_WORLD_GALAXY_BARRED_SPIRAL) ? bulge_r * 0.35 : bulge_r * 0.15;
			const double arm_blend = smoothstep_d(arm_start, bulge_r * 0.95, r_xz);
			const double disk_with_arms = disk_radial * (0.28 + 0.72 * ((1.0 - arm_blend) + arm_blend * (0.18 + 0.82 * arm_factor)));

			raw = std::max(bulge_d * 0.95, bar_d * 0.85) + disk_with_arms * disk_vertical * 0.72 + halo;
		}
	}

	const double scaled = raw * taper * (double)p.star_density_scale;
	return (float)std::clamp(scaled, 0.0, 1.0);
}

static int32_t estimate_cell_star_count_impl(const AstraWorldGalaxyProfile &p, int32_t cell_x, int32_t cell_y, int32_t cell_z) {
	const double cell = (double)p.cell_size_ly;
	const double cx = ((double)cell_x + 0.5) * cell;
	const double cy = ((double)cell_y + 0.5) * cell;
	const double cz = ((double)cell_z + 0.5) * cell;
	const float density = sample_galaxy_density_impl(p, cx, cy, cz);
	if (density <= 0.0005f) {
		return 0;
	}

	const uint64_t gal_hash = splitmix64(p.universe_seed ^ ((uint64_t)p.galaxy_id * 0x517cc1b727220a95ULL));
	const uint64_t cell_hash = astra_world_derive_seed(
		gal_hash,
		(uint64_t)(uint32_t)cell_x,
		(uint64_t)(uint32_t)cell_y,
		(uint64_t)(uint32_t)cell_z);
	const float u01 = (float)((cell_hash >> 40) & 0xFFFFFFULL) / (float)0x1000000ULL;
	const float scaled = density * 48.0f * p.star_density_scale;
	if (scaled < 1.0f) {
		return (u01 < scaled) ? 1 : 0;
	}
	return std::clamp((int32_t)std::floor(scaled + u01), 0, 128);
}

ASTRA_WORLD_API float ASTRA_WORLD_CALL astra_world_sample_galaxy_density(
		const AstraWorldGalaxyProfile *profile,
		double x_ly,
		double y_ly,
		double z_ly) {
	const AstraWorldGalaxyProfile p = sanitize_galaxy_profile(profile);
	return sample_galaxy_density_impl(p, x_ly, y_ly, z_ly);
}

ASTRA_WORLD_API int32_t ASTRA_WORLD_CALL astra_world_estimate_cell_star_count(
		const AstraWorldGalaxyProfile *profile,
		int32_t cell_x,
		int32_t cell_y,
		int32_t cell_z) {
	const AstraWorldGalaxyProfile p = sanitize_galaxy_profile(profile);
	return estimate_cell_star_count_impl(p, cell_x, cell_y, cell_z);
}

ASTRA_WORLD_API int32_t ASTRA_WORLD_CALL astra_world_generate_cell_stars(
		const AstraWorldGalaxyProfile *profile,
		int32_t cell_x,
		int32_t cell_y,
		int32_t cell_z,
		AstraWorldStarSummary *out_stars,
		int32_t max_stars) {
	if (!out_stars || max_stars <= 0) {
		return 0;
	}
	const AstraWorldGalaxyProfile p = sanitize_galaxy_profile(profile);
	const int32_t total = estimate_cell_star_count_impl(p, cell_x, cell_y, cell_z);
	const int32_t n = std::min(total, max_stars);
	const double cell = (double)p.cell_size_ly;

	for (int32_t i = 0; i < n; ++i) {
		AstraWorldPlanetAddress addr{};
		addr.universe_seed = p.universe_seed;
		addr.galaxy_id = p.galaxy_id;
		addr.sys_x = cell_x;
		addr.sys_y = cell_y;
		addr.sys_z = cell_z;
		addr.planet_index = (uint32_t)i;

		uint64_t rng = astra_world_planet_address_hash(&addr);

		AstraWorldStarSummary &star = out_stars[i];
		star.address = addr;
		star.x_ly = ((double)cell_x + (double)rand_range(rng, 0.0f, 1.0f)) * cell;
		star.y_ly = ((double)cell_y + (double)rand_range(rng, 0.0f, 1.0f)) * cell;
		star.z_ly = ((double)cell_z + (double)rand_range(rng, 0.0f, 1.0f)) * cell;

		const float spec_roll = rand_range(rng, 0.0f, 1.0f);
		if (spec_roll < 0.002f) {
			star.star_class = 0; // O
			star.temperature_k = rand_range(rng, 30000.0f, 45000.0f);
			star.luminosity = rand_range(rng, 10000.0f, 80000.0f);
			set_rgb(star.r, star.g, star.b, 0.58f, 0.72f, 1.00f);
		} else if (spec_roll < 0.012f) {
			star.star_class = 1; // B
			star.temperature_k = rand_range(rng, 10500.0f, 28000.0f);
			star.luminosity = rand_range(rng, 25.0f, 1000.0f);
			set_rgb(star.r, star.g, star.b, 0.68f, 0.80f, 1.00f);
		} else if (spec_roll < 0.042f) {
			star.star_class = 2; // A
			star.temperature_k = rand_range(rng, 7500.0f, 10000.0f);
			star.luminosity = rand_range(rng, 5.0f, 25.0f);
			set_rgb(star.r, star.g, star.b, 0.85f, 0.90f, 1.00f);
		} else if (spec_roll < 0.112f) {
			star.star_class = 3; // F
			star.temperature_k = rand_range(rng, 6000.0f, 7400.0f);
			star.luminosity = rand_range(rng, 1.5f, 5.0f);
			set_rgb(star.r, star.g, star.b, 0.98f, 0.96f, 0.88f);
		} else if (spec_roll < 0.252f) {
			star.star_class = 4; // G
			star.temperature_k = rand_range(rng, 5200.0f, 5950.0f);
			star.luminosity = rand_range(rng, 0.6f, 1.5f);
			set_rgb(star.r, star.g, star.b, 1.00f, 0.93f, 0.74f);
		} else if (spec_roll < 0.482f) {
			star.star_class = 5; // K
			star.temperature_k = rand_range(rng, 3700.0f, 5150.0f);
			star.luminosity = rand_range(rng, 0.1f, 0.6f);
			set_rgb(star.r, star.g, star.b, 1.00f, 0.76f, 0.48f);
		} else {
			star.star_class = 6; // M
			star.temperature_k = rand_range(rng, 2400.0f, 3650.0f);
			star.luminosity = rand_range(rng, 0.002f, 0.1f);
			set_rgb(star.r, star.g, star.b, 1.00f, 0.52f, 0.32f);
		}

		rng = splitmix64(rng);
		star.planet_count = 1 + (int32_t)(rng % 12ULL);

		const float hab_prob = (star.star_class >= 3 && star.star_class <= 5) ? 0.35f : (star.star_class == 6 ? 0.08f : 0.02f);
		const float hab_roll = rand_range(rng, 0.0f, 1.0f);
		const float bin_roll = rand_range(rng, 0.0f, 1.0f);
		star.flags = ((hab_roll < hab_prob) ? 1U : 0U) | ((bin_roll < 0.25f) ? 2U : 0U);
	}
	return n;
}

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
		int32_t capacity) {
	if (!out_densities || nx <= 0 || nz <= 0 || capacity <= 0) {
		return 0;
	}
	const AstraWorldGalaxyProfile p = sanitize_galaxy_profile(profile);
	int32_t written = 0;
	for (int32_t iz = 0; iz < nz && written < capacity; ++iz) {
		const double z = min_z_ly + (double)iz * step_z_ly;
		for (int32_t ix = 0; ix < nx && written < capacity; ++ix) {
			const double x = min_x_ly + (double)ix * step_x_ly;
			out_densities[written++] = sample_galaxy_density_impl(p, x, y_ly, z);
		}
	}
	return written;
}

} // extern "C"
