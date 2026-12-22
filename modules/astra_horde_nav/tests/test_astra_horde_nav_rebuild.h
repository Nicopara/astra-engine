#pragma once

#include "tests/test_macros.h"

#include "../astra_horde_nav_abi.h"

#include "core/os/time.h"

#include <cstring>
#include <vector>

// A recenter or obstacle change used to leave every channel without a field until a full Dijkstra rebuild ran in
// one call (up to 512 x 512 cells). Now the last field keeps steering, a recenter shifts it with the grid, and the
// rebuild can be spread over frames with the same result.
namespace TestAstraHordeNavRebuild {

static void *make_maze(int32_t p_size) {
	void *flow = astra_horde_flow_create(p_size, p_size, 2.0f, 2, 0.0f, 0.0f);
	// Walls with gaps, so the field has detours.
	for (int i = 0; i < 12; i++) {
		const float z = -p_size * 0.8f + i * p_size * 0.13f;
		const float gap_x = (i % 2 == 0) ? p_size * 0.6f : -p_size * 0.6f;
		astra_horde_flow_stamp_box(flow, -gap_x * 0.4f, z, p_size * 0.7f, 1.0f, 255);
	}
	astra_horde_flow_set_goal(flow, 0, 10.0f, 0.0f, 12.0f, 0);
	astra_horde_flow_set_goal(flow, 1, -30.0f, 0.0f, -40.0f, 0);
	return flow;
}

static std::vector<int32_t> integration(void *p_flow, int32_t p_channel) {
	int32_t n = 0;
	const int32_t *p = astra_horde_flow_integration_ptr(p_flow, p_channel, &n);
	return std::vector<int32_t>(p, p + n);
}

static std::vector<float> vectors(void *p_flow, int32_t p_channel) {
	int32_t n = 0;
	const float *p = astra_horde_flow_vectors_ptr(p_flow, p_channel, &n);
	return std::vector<float>(p, p + n * 2);
}

TEST_CASE("[AstraHordeNav] Sliced rebuild: same field as a full rebuild, at most a slice of work per call") {
	void *full = make_maze(512);
	void *sliced = make_maze(512);

	const uint64_t t0 = Time::get_singleton()->get_ticks_usec();
	REQUIRE(astra_horde_flow_rebuild_channel(full, 0, nullptr, 0) == 1);
	const double full_ms = double(Time::get_singleton()->get_ticks_usec() - t0) / 1000.0;

	int calls = 0;
	double worst_ms = 0.0;
	int32_t r = 0;
	do {
		const uint64_t c0 = Time::get_singleton()->get_ticks_usec();
		r = astra_horde_flow_rebuild_channel_sliced(sliced, 0, nullptr, 0, 16384);
		worst_ms = MAX(worst_ms, double(Time::get_singleton()->get_ticks_usec() - c0) / 1000.0);
		calls++;
		if (r == 0) {
			// Not served yet: the channel stays dirty.
			AstraHordeChannelInfo info = {};
			astra_horde_flow_get_channel_info(sliced, 0, &info);
			CHECK(info.dirty == 1);
		}
	} while (r == 0 && calls < 10000);
	REQUIRE(r == 1);
	MESSAGE(vformat("[AstraHordeNav] 512 x 512 channel: full rebuild %.2f ms in one call; sliced (16384 cells per call) %d calls, worst call %.2f ms.", full_ms, calls, worst_ms));
	CHECK(calls > 10);
	CHECK(worst_ms < full_ms * 0.5);

	CHECK(integration(full, 0) == integration(sliced, 0));
	CHECK(vectors(full, 0) == vectors(sliced, 0));
	AstraHordeChannelInfo a = {};
	AstraHordeChannelInfo b = {};
	astra_horde_flow_get_channel_info(full, 0, &a);
	astra_horde_flow_get_channel_info(sliced, 0, &b);
	CHECK(a.reachable_cell_count == b.reachable_cell_count);
	CHECK(a.reachable_cell_count > 100000);
	CHECK(b.dirty == 0);

	// Budget 0 finishes in one call.
	CHECK(astra_horde_flow_rebuild_channel_sliced(sliced, 1, nullptr, 0, 0) == 1);
	REQUIRE(astra_horde_flow_rebuild_channel(full, 1, nullptr, 0) == 1);
	CHECK(integration(full, 1) == integration(sliced, 1));

	astra_horde_flow_destroy(full);
	astra_horde_flow_destroy(sliced);
}

TEST_CASE("[AstraHordeNav] A recenter keeps the field steering, shifted with the grid") {
	void *flow = make_maze(256);
	REQUIRE(astra_horde_flow_rebuild_channel(flow, 0, nullptr, 0) == 1);

	// Points away from the goal, inside the grid before and after the move.
	const float px[3] = { 60.0f, -80.0f, 30.0f };
	const float pz[3] = { 70.0f, 20.0f, -90.0f };
	float before_x[3], before_z[3];
	for (int i = 0; i < 3; i++) {
		int32_t inside = 0;
		astra_horde_flow_sample_direction(flow, 0, px[i], pz[i], &before_x[i], &before_z[i], &inside);
		REQUIRE(inside == 1);
		CHECK((before_x[i] != 0.0f || before_z[i] != 0.0f));
	}
	const int32_t integ_before = astra_horde_flow_sample_integration(flow, 0, px[0], pz[0]);

	// Move the grid 6 cells (12 m) in x and 4 in z.
	astra_horde_flow_recenter(flow, 12.0f, 8.0f, 0);
	AstraHordeChannelInfo info = {};
	astra_horde_flow_get_channel_info(flow, 0, &info);
	CHECK(info.dirty == 1);
	for (int i = 0; i < 3; i++) {
		float dx = 0.0f, dz = 0.0f;
		int32_t inside = 0;
		astra_horde_flow_sample_direction(flow, 0, px[i], pz[i], &dx, &dz, &inside);
		REQUIRE(inside == 1);
		// Same world point, same direction as before the move (bilinear weights are the same: whole cells moved).
		CHECK(dx == doctest::Approx(before_x[i]));
		CHECK(dz == doctest::Approx(before_z[i]));
	}
	CHECK(astra_horde_flow_sample_integration(flow, 0, px[0], pz[0]) == integ_before);

	// The rebuild replaces it and clears dirty.
	CHECK(astra_horde_flow_rebuild_channel_sliced(flow, 0, nullptr, 0, 0) == 1);
	astra_horde_flow_get_channel_info(flow, 0, &info);
	CHECK(info.dirty == 0);

	astra_horde_flow_destroy(flow);
}

TEST_CASE("[AstraHordeNav] Obstacles changed during a sliced build leave the channel dirty") {
	void *flow = make_maze(128);
	REQUIRE(astra_horde_flow_rebuild_channel_sliced(flow, 0, nullptr, 0, 500) == 0);
	astra_horde_flow_stamp_circle(flow, -50.0f, -50.0f, 4.0f, 255);
	int32_t r = 0;
	for (int i = 0; i < 1000 && r == 0; i++) {
		r = astra_horde_flow_rebuild_channel_sliced(flow, 0, nullptr, 0, 500);
	}
	CHECK(r == 1);
	AstraHordeChannelInfo info = {};
	astra_horde_flow_get_channel_info(flow, 0, &info);
	CHECK(info.dirty == 1);

	// A recenter drops a build in progress; the next call starts over and finishes.
	REQUIRE(astra_horde_flow_rebuild_channel_sliced(flow, 0, nullptr, 0, 500) == 0);
	astra_horde_flow_recenter(flow, 4.0f, 0.0f, 0);
	CHECK(astra_horde_flow_rebuild_channel_sliced(flow, 0, nullptr, 0, 0) == 1);
	astra_horde_flow_get_channel_info(flow, 0, &info);
	CHECK(info.dirty == 0);

	astra_horde_flow_destroy(flow);
}

} // namespace TestAstraHordeNavRebuild
