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

} // extern "C"
