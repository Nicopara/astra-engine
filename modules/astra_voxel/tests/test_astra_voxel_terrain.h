#pragma once

#include "tests/test_macros.h"

#include "../astra_voxel_abi.h"

#include "core/os/os.h"
#include "core/os/thread.h"

#include <cstring>
#include <vector>

// astra_voxel_generate_terrain_columns is a port of a game's managed procedural terrain sampler (value-noise
// fBm, ridged fBm, pond bowls, per-archetype surface shading). The digests below were computed by running the
// game's own compiled C# sampler over the same bodies and grids; the port must reproduce them bit for bit.
namespace TestAstraVoxelTerrain {

struct GoldenBody {
	int32_t seed;
	int32_t archetype;
	float amplitude;
	float macro_frequency;
	float terrain_sea_level;
	float sampler_sea_level;
	float primary[3];
	float secondary[3];
	float deep[3];
	float water[3];
};

struct GoldenGrid {
	double origin_x;
	double origin_z;
	double step;
	double offset;
	int32_t first_x;
	int32_t first_z;
	int32_t count_x;
	int32_t count_z;
};

// body: seed, archetype, amplitude, macro frequency, terrain sea level, sampler sea level, primary, secondary, deep, water
static const GoldenBody golden_bodies[] = {
	{ 133742, 0, 720.0f, 0.00035f, 0.0f, 0.0f, { 0.49f, 0.8f, 0.13f }, { 0.49f, 0.51f, 0.54f }, { 0.28f, 0.3f, 0.34f }, { 0.14f, 0.74f, 0.94f } },
	{ 141661, 1, 775.0f, 0.00039f, 0.0f, 0.0f, { 0.46f, 0.75f, 0.19f }, { 0.49f, 0.53f, 0.54f }, { 0.28f, 0.3f, 0.32f }, { 0.14f, 0.74f, 0.89f } },
	{ 149580, 2, 830.0f, 0.00043f, -3.0f, 12.5f, { 0.43f, 0.7f, 0.25f }, { 0.49f, 0.55f, 0.54f }, { 0.28f, 0.3f, 0.3f }, { 0.14f, 0.74f, 0.84f } },
	{ 157499, 3, 885.0f, 0.00046999997f, 0.0f, 0.0f, { 0.4f, 0.65f, 0.31f }, { 0.49f, 0.57f, 0.54f }, { 0.28f, 0.3f, 0.28f }, { 0.14f, 0.74f, 0.78999996f } },
	{ 165418, 4, 940.0f, 0.00051f, 0.0f, 0.0f, { 0.37f, 0.6f, 0.37f }, { 0.49f, 0.59f, 0.54f }, { 0.28f, 0.3f, 0.26f }, { 0.14f, 0.74f, 0.74f } },
	{ 173337, 5, 995.0f, 0.00055f, 0.0f, 0.0f, { 0.34000003f, 0.55f, 0.42999998f }, { 0.49f, 0.61f, 0.54f }, { 0.28f, 0.3f, 0.24000001f }, { 0.14f, 0.74f, 0.69f } },
	{ 181256, 6, 1050.0f, 0.00058999995f, 0.0f, 0.0f, { 0.31f, 0.5f, 0.48999998f }, { 0.49f, 0.63f, 0.54f }, { 0.28f, 0.3f, 0.22f }, { 0.14f, 0.74f, 0.64f } },
	{ 189175, 7, 1105.0f, 0.00062999997f, 0.0f, 0.0f, { 0.28000003f, 0.45000002f, 0.54999995f }, { 0.49f, 0.65f, 0.54f }, { 0.28f, 0.3f, 0.2f }, { 0.14f, 0.74f, 0.59000003f } },
	{ 197094, 8, 1160.0f, 0.00067f, 0.0f, 0.0f, { 0.25f, 0.4f, 0.61f }, { 0.49f, 0.66999996f, 0.54f }, { 0.28f, 0.3f, 0.18f }, { 0.14f, 0.74f, 0.53999996f } },
	{ -77, 0, 4000.0f, 0.005f, 25.0f, 25.0f, { 0.1f, 0.9f, 0.2f }, { 0.7f, 0.6f, 0.5f }, { 0.2f, 0.1f, 0.3f }, { 0.0f, 0.5f, 1.0f } },
	{ 7, 7, 10.0f, 2E-05f, 0.0f, 0.0f, { 1.0f, 1.0f, 1.0f }, { 0.0f, 0.0f, 0.0f }, { 0.5f, 0.5f, 0.5f }, { 0.25f, 0.75f, 1.0f } },
};

static const GoldenGrid golden_grids[] = {
	{ 32, -32, 1, 0.5, -1, -1, 34, 34 },
	{ -3328, -3680, 1, 0.5, -1, -1, 34, 34 },
	{ -3584, -3584, 4, 0.5, -1, -1, 34, 34 },
	{ 674656, -450912, 1, 0.5, -1, -1, 34, 34 },
	{ 2998272, -2004480, 16, 0.5, -1, -1, 34, 34 },
	{ 10000032, -9999968, 2, 0.5, -1, -1, 34, 34 },
	{ -2000, -2000, 61.7, 0, 0, 0, 65, 65 },
	{ -3, 7.25, 0.75, 0, 0, 0, 65, 3 },
};

// FNV-1a 64 of heights (little-endian float bits), then material ids, then packed colours (little-endian), per body x grid.
static const uint64_t golden_digests[] = {
	0x13085AEB7DAB5559ull, 0xAF9D101C14D71C54ull, 0x21F13440B3DAB0CFull, 0xB44F7D52A07C9C31ull, 0xFA91B4D2B0B7AC61ull, 0x72EA8DE545FCE084ull, 0xA15465F960026950ull, 0x3BF2C6BA327C716Full,
	0x9489AD1EE38C7F9Aull, 0x2E0FEA7E722A50E0ull, 0x61F22E6DAC03D6A1ull, 0xA7C211D07217D383ull, 0xE0743DF396F66B48ull, 0x9163C3872F175F47ull, 0x58F0E27DD9170D4Aull, 0x70B6D57977935571ull,
	0x2DC393E6521F1820ull, 0x8F65737452DA80E1ull, 0x351B35221571ABD9ull, 0x5518C8837D1C5A16ull, 0xCFCB4B8ABCCA2014ull, 0x2569339D2F719EABull, 0x463C818A6C484F43ull, 0xDD74A2F6A437598Full,
	0x58BBDDB0A9673679ull, 0xE5B074070FA0CF15ull, 0xB3851421133E2519ull, 0xD78FBA83E6F09AE2ull, 0x760041AA12E63E48ull, 0x1BA7355BBC2DB80Bull, 0x933A70B69CC69DB0ull, 0xFC38600926E4BA90ull,
	0x92E5DB627BB55533ull, 0xCE1E008155A8B7B0ull, 0x8D6CF1A8A8FA5A34ull, 0x10D7CE9E6B3819CBull, 0xE4510CEA61AADA6Bull, 0xFC86716B33EB7926ull, 0x3118DAA67990FB6Aull, 0x9238FC2616DC6A60ull,
	0x721D8F8399D8801Eull, 0x3CDBCB065B80485Eull, 0xE429D69D026098D3ull, 0x82EE2CD1473DE784ull, 0xC2D501BC794B4269ull, 0x09C616889AEBA0D9ull, 0xDAB7C48D407C13E5ull, 0x8B4305F9E6CC322Dull,
	0xABB3B83592811085ull, 0xB580D0FF4F8D4F6Full, 0xCAB6D6DBE34A5B31ull, 0xB32FD19A84161256ull, 0x17F8537039767581ull, 0xF9C8FC1DC1E53595ull, 0x055479A9EA7EF85Eull, 0xD28FE8EE33D84592ull,
	0x115789EFC99BEBDFull, 0xE4C3358763322F71ull, 0x3E6DF980823C6728ull, 0x8100BAE0AE34B713ull, 0x2B40AE21C9D60CCFull, 0x0FF32DBB8D2B91A2ull, 0xBF5A61D49AAA7797ull, 0x4CB56F25A29EC3CAull,
	0x11114C673E302274ull, 0x1A110E88D27EFF5Eull, 0xFA3CEC2835E8409Cull, 0x539F5B69F074EB3Dull, 0xBED16BE87DAD294Bull, 0xA11BBD7C17DAE071ull, 0x0D53A722221CD6E3ull, 0x12B8A9E4F286E45Full,
	0x31DE793744A613BDull, 0xE3703FEEAE3F617Dull, 0xC440C6E8C27BD84Dull, 0x36F6E9D889E72E5Cull, 0xC4FCCEBC0C9DF020ull, 0x5D01C38BA28F4571ull, 0x8B549DE81E3727EBull, 0x00C6DBAB7E46AEE7ull,
	0x1B57699FA9A6CD55ull, 0x1B57699FA9A6CD55ull, 0x1B57699FA9A6CD55ull, 0xD6CB8F587F2CD566ull, 0x21D18C90A5D12D7Aull, 0x150AD549EF426C7Dull, 0xF8DDAC68FFC33126ull, 0x2DC5EFFF98D03D26ull,
};

static AstraVoxelTerrainColumnsDesc make_desc(const GoldenBody &p_body, const GoldenGrid &p_grid) {
	AstraVoxelTerrainColumnsDesc d = {};
	d.seed = p_body.seed;
	d.archetype = p_body.archetype;
	d.mountain_amplitude = p_body.amplitude;
	d.macro_frequency = p_body.macro_frequency;
	d.terrain_sea_level = p_body.terrain_sea_level;
	d.sampler_sea_level = p_body.sampler_sea_level;
	for (int i = 0; i < 3; i++) {
		d.primary_rgb[i] = p_body.primary[i];
		d.secondary_rgb[i] = p_body.secondary[i];
		d.deep_rgb[i] = p_body.deep[i];
		d.water_rgb[i] = p_body.water[i];
	}
	d.origin_x = p_grid.origin_x;
	d.origin_z = p_grid.origin_z;
	d.step = p_grid.step;
	d.offset = p_grid.offset;
	d.first_x = p_grid.first_x;
	d.first_z = p_grid.first_z;
	d.count_x = p_grid.count_x;
	d.count_z = p_grid.count_z;
	return d;
}

static uint64_t fnv(const void *p_data, size_t p_bytes, uint64_t p_hash) {
	const uint8_t *b = (const uint8_t *)p_data;
	for (size_t i = 0; i < p_bytes; i++) {
		p_hash ^= b[i];
		p_hash *= 1099511628211ull;
	}
	return p_hash;
}

static uint64_t generate_digest(const AstraVoxelTerrainColumnsDesc &p_desc, int32_t *r_written = nullptr) {
	const int32_t n = p_desc.count_x * p_desc.count_z;
	std::vector<float> heights(n);
	std::vector<uint8_t> materials(n);
	std::vector<uint32_t> colors(n);
	const int32_t written = astra_voxel_generate_terrain_columns(&p_desc, heights.data(), materials.data(), colors.data(), n);
	if (r_written) {
		*r_written = written;
	}
	uint64_t h = 14695981039346656037ull;
	h = fnv(heights.data(), heights.size() * sizeof(float), h);
	h = fnv(materials.data(), materials.size(), h);
	h = fnv(colors.data(), colors.size() * sizeof(uint32_t), h);
	return h;
}

static constexpr int BODY_COUNT = (int)(sizeof(golden_bodies) / sizeof(golden_bodies[0]));
static constexpr int GRID_COUNT = (int)(sizeof(golden_grids) / sizeof(golden_grids[0]));
static_assert(BODY_COUNT * GRID_COUNT == (int)(sizeof(golden_digests) / sizeof(golden_digests[0])), "one digest per body and grid");

TEST_CASE("[AstraVoxel] Terrain columns are bit-identical to the managed generator") {
	int matched = 0;
	for (int b = 0; b < BODY_COUNT; b++) {
		for (int g = 0; g < GRID_COUNT; g++) {
			const AstraVoxelTerrainColumnsDesc desc = make_desc(golden_bodies[b], golden_grids[g]);
			int32_t written = 0;
			const uint64_t digest = generate_digest(desc, &written);
			CHECK_MESSAGE(written == desc.count_x * desc.count_z, "body ", b, " grid ", g, " wrote ", written, " samples");
			if (digest == golden_digests[b * GRID_COUNT + g]) {
				matched++;
			} else {
				MESSAGE("body ", b, " grid ", g, " digest differs from the managed generator");
			}
		}
	}
	CHECK_MESSAGE(matched == BODY_COUNT * GRID_COUNT, matched, " of ", BODY_COUNT * GRID_COUNT, " cases match");
}

TEST_CASE("[AstraVoxel] Terrain columns refuse invalid arguments") {
	AstraVoxelTerrainColumnsDesc desc = make_desc(golden_bodies[0], golden_grids[0]);
	std::vector<float> heights(34 * 34);
	std::vector<uint8_t> materials(34 * 34);
	std::vector<uint32_t> colors(34 * 34);
	CHECK(astra_voxel_generate_terrain_columns(nullptr, heights.data(), materials.data(), colors.data(), 34 * 34) == 0);
	CHECK(astra_voxel_generate_terrain_columns(&desc, nullptr, materials.data(), colors.data(), 34 * 34) == 0);
	CHECK(astra_voxel_generate_terrain_columns(&desc, heights.data(), nullptr, colors.data(), 34 * 34) == 0);
	CHECK(astra_voxel_generate_terrain_columns(&desc, heights.data(), materials.data(), nullptr, 34 * 34) == 0);
	CHECK(astra_voxel_generate_terrain_columns(&desc, heights.data(), materials.data(), colors.data(), 34 * 34 - 1) == 0);
	desc.count_x = 0;
	CHECK(astra_voxel_generate_terrain_columns(&desc, heights.data(), materials.data(), colors.data(), 34 * 34) == 0);
	desc = make_desc(golden_bodies[0], golden_grids[0]);
	desc.step = 0.0;
	CHECK(astra_voxel_generate_terrain_columns(&desc, heights.data(), materials.data(), colors.data(), 34 * 34) == 0);
	desc = make_desc(golden_bodies[0], golden_grids[0]);
	CHECK(astra_voxel_generate_terrain_columns(&desc, heights.data(), materials.data(), colors.data(), 34 * 34) == 34 * 34);
}

struct ThreadRun {
	int body = 0;
	uint64_t digests[GRID_COUNT] = {};
};

static void thread_generate(void *p_userdata) {
	ThreadRun *run = (ThreadRun *)p_userdata;
	for (int repeat = 0; repeat < 4; repeat++) {
		for (int g = 0; g < GRID_COUNT; g++) {
			run->digests[g] = generate_digest(make_desc(golden_bodies[run->body], golden_grids[g]));
		}
	}
}

TEST_CASE("[AstraVoxel] Terrain columns are reentrant across threads") {
	ThreadRun runs[4];
	Thread threads[4];
	for (int t = 0; t < 4; t++) {
		runs[t].body = (t * 3) % BODY_COUNT;
		threads[t].start(thread_generate, &runs[t]);
	}
	for (int t = 0; t < 4; t++) {
		threads[t].wait_to_finish();
	}
	for (int t = 0; t < 4; t++) {
		for (int g = 0; g < GRID_COUNT; g++) {
			CHECK(runs[t].digests[g] == golden_digests[runs[t].body * GRID_COUNT + g]);
		}
	}
}

TEST_CASE("[AstraVoxel] Terrain columns microbenchmark") {
	// The same chunks as the managed benchmark: padded 32-cell LOD 0 chunks of body 0, after a warm-up.
	std::vector<float> heights(34 * 34);
	std::vector<uint8_t> materials(34 * 34);
	std::vector<uint32_t> colors(34 * 34);
	GoldenGrid grid = { 0, 0, 1, 0.5, -1, -1, 34, 34 };
	auto chunk = [&](int cx, int cz) {
		grid.origin_x = cx * 32.0;
		grid.origin_z = cz * 32.0;
		const AstraVoxelTerrainColumnsDesc desc = make_desc(golden_bodies[0], grid);
		astra_voxel_generate_terrain_columns(&desc, heights.data(), materials.data(), colors.data(), 34 * 34);
	};
	for (int i = 0; i < 400; i++) {
		chunk(i % 40, i / 40);
	}
	const int chunks = 2000;
	const uint64_t t0 = OS::get_singleton()->get_ticks_usec();
	for (int i = 0; i < chunks; i++) {
		chunk(100 + i % 50, -200 - i / 50);
	}
	const double us = double(OS::get_singleton()->get_ticks_usec() - t0) / chunks;
	MESSAGE("native: ", us, " us per padded LOD 0 chunk (34x34 columns), ", us * 1000.0 / (34 * 34), " ns per column");
	CHECK(us > 0.0);
}

} // namespace TestAstraVoxelTerrain
