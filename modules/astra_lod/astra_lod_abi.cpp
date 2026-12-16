#include "astra_lod_abi.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <mutex>
#include <thread>
#include <unordered_map>
#include <vector>

namespace {

constexpr float PI_F = 3.14159265358979323846f;
constexpr float TAU_F = 6.28318530717958647692f;
constexpr float RAD_TO_DEG = 180.0f / PI_F;

inline uint64_t pack_tile_key(int32_t tx, int32_t tz) {
	return (static_cast<uint64_t>(static_cast<uint32_t>(tx)) << 32) | static_cast<uint32_t>(tz);
}

struct TerrainTileData {
	int32_t resolution = 0;
	std::vector<float> heights;
};

struct TerrainCacheState {
	float tile_size = 128.0f;
	std::unordered_map<uint64_t, TerrainTileData> tiles;
};

struct FoliageEntry {
	float x;
	float z;
	float radius;
	float concealment;
};

struct FoliageGridState {
	float cell_size = 16.0f;
	std::unordered_map<uint64_t, std::vector<FoliageEntry>> buckets;
};

std::unordered_map<int64_t, TerrainCacheState *> g_terrain_caches;
int64_t g_next_cache_id = 1;

std::unordered_map<int64_t, FoliageGridState *> g_foliage_grids;
int64_t g_next_grid_id = 1;

bool sample_cache_internal(const TerrainCacheState *cache, float wx, float wz, float &out_y, float &out_nx, float &out_ny, float &out_nz) {
	if (!cache || cache->tile_size <= 0.01f) {
		return false;
	}
	float ts = cache->tile_size;
	int32_t tx = static_cast<int32_t>(std::floor(wx / ts));
	int32_t tz = static_cast<int32_t>(std::floor(wz / ts));
	auto it = cache->tiles.find(pack_tile_key(tx, tz));
	if (it == cache->tiles.end() || it->second.resolution < 2) {
		return false;
	}
	const TerrainTileData &tile = it->second;
	int32_t res = tile.resolution;
	if (static_cast<int32_t>(tile.heights.size()) < res * res) {
		return false;
	}

	float u = std::clamp((wx - static_cast<float>(tx) * ts) / ts, 0.0f, 1.0f) * static_cast<float>(res - 1);
	float v = std::clamp((wz - static_cast<float>(tz) * ts) / ts, 0.0f, 1.0f) * static_cast<float>(res - 1);

	int32_t x0 = std::min(static_cast<int32_t>(u), res - 2);
	int32_t z0 = std::min(static_cast<int32_t>(v), res - 2);
	float fx = u - static_cast<float>(x0);
	float fz = v - static_cast<float>(z0);

	float h00 = tile.heights[z0 * res + x0];
	float h10 = tile.heights[z0 * res + (x0 + 1)];
	float h01 = tile.heights[(z0 + 1) * res + x0];
	float h11 = tile.heights[(z0 + 1) * res + (x0 + 1)];

	float h0 = h00 + (h10 - h00) * fx;
	float h1 = h01 + (h11 - h01) * fx;
	out_y = h0 + (h1 - h0) * fz;

	float cell_m = ts / static_cast<float>(res - 1);
	float dhdx = ((h10 - h00) * (1.0f - fz) + (h11 - h01) * fz) / std::max(cell_m, 0.001f);
	float dhdz = ((h01 - h00) * (1.0f - fx) + (h11 - h10) * fx) / std::max(cell_m, 0.001f);

	float nx = -dhdx;
	float ny = 1.0f;
	float nz = -dhdz;
	float len = std::sqrt(nx * nx + ny * ny + nz * nz);
	if (len > 0.0001f) {
		out_nx = nx / len;
		out_ny = ny / len;
		out_nz = nz / len;
	} else {
		out_nx = 0.0f;
		out_ny = 1.0f;
		out_nz = 0.0f;
	}
	return true;
}

// ---------------------------------------------------------------------------
// Per-element math shared by the serial and the parallel entry points. Both call
// these helpers, so their results cannot drift apart.
// ---------------------------------------------------------------------------

struct EvalContext {
	float proj_scale;
	float hyst;
};

EvalContext make_eval_context(const AstraLodEvalParams &params) {
	float vp_h = std::max(1.0f, params.viewport_height_px);
	float tan_half = std::max(0.05f, params.tan_half_fov);
	float bias = std::clamp(params.lod_bias_scale, 0.25f, 3.0f);
	EvalContext ctx;
	ctx.proj_scale = (vp_h / (2.0f * tan_half)) * bias;
	ctx.hyst = std::clamp(params.hysteresis_ratio, 0.0f, 0.45f);
	return ctx;
}

// Screen-size LOD evaluation with hysteresis for one entity. Returns 1 when the tier changed.
int32_t evaluate_one(const AstraLodEvalInput &in, AstraLodEvalOutput &out, const AstraLodEvalParams &params, const EvalContext &ctx) {
	if (!in.enabled) {
		out.new_tier = in.current_tier;
		out.distance_sq = 0.0f;
		out.screen_size_px = 0.0f;
		out.changed = 0;
		return 0;
	}

	float dx = in.pos_x - params.cam_x;
	float dy = in.pos_y - params.cam_y;
	float dz = in.pos_z - params.cam_z;
	float dist_sq = dx * dx + dy * dy + dz * dz;
	float dist = std::max(0.25f, std::sqrt(dist_sq));
	float px = (std::max(0.05f, in.radius) * 2.0f * ctx.proj_scale) / dist;

	int32_t cur = std::clamp(in.current_tier, 0, 4);
	int32_t next = 4;
	if (px >= params.tier0_px) {
		next = 0;
	} else if (px >= params.tier1_px) {
		next = 1;
	} else if (px >= params.tier2_px) {
		next = 2;
	} else if (px >= params.tier3_px) {
		next = 3;
	}

	if (next != cur && ctx.hyst > 0.001f) {
		float thresh = 0.0f;
		if (next < cur) {
			// Promoting to higher detail: require crossing threshold * (1 + hyst)
			if (next == 0) thresh = params.tier0_px * (1.0f + ctx.hyst);
			else if (next == 1) thresh = params.tier1_px * (1.0f + ctx.hyst);
			else if (next == 2) thresh = params.tier2_px * (1.0f + ctx.hyst);
			else if (next == 3) thresh = params.tier3_px * (1.0f + ctx.hyst);
			if (px < thresh) {
				next = cur;
			}
		} else {
			// Demoting to lower detail: require dropping below threshold * (1 - hyst)
			if (cur == 0) thresh = params.tier0_px * (1.0f - ctx.hyst);
			else if (cur == 1) thresh = params.tier1_px * (1.0f - ctx.hyst);
			else if (cur == 2) thresh = params.tier2_px * (1.0f - ctx.hyst);
			else if (cur == 3) thresh = params.tier3_px * (1.0f - ctx.hyst);
			if (px > thresh) {
				next = cur;
			}
		}
	}

	out.new_tier = next;
	out.distance_sq = dist_sq;
	out.screen_size_px = px;
	out.changed = (next != cur) ? 1 : 0;
	return out.changed;
}

// Writes one packed impostor instance (16 floats) to dst.
void pack_one(const AstraImpostorPackInput &in, const AstraImpostorPackParams &params, int32_t angles, float *dst) {
	float duration = std::max(0.05f, in.clip_duration);
	float cycle = in.anim_time / duration;
	float phase = cycle - std::floor(cycle);

	float px = in.pos_x;
	float py = in.pos_y;
	float pz = in.pos_z;
	float yaw = 0.0f;
	float data_r = phase;
	float data_g = static_cast<float>(in.row_index);
	float data_b = in.yaw;
	float data_a = 0.0f;

	if (params.crowd_mode) {
		py += params.pivot_offset_y;
		float lx = params.cam_x - px;
		float ly = params.cam_y - py;
		float lz = params.cam_z - pz;
		float horiz = std::sqrt(lx * lx + lz * lz);
		yaw = std::atan2(lx, lz);
		float turns = (yaw - in.yaw) / TAU_F;
		float exact_angle = (turns - std::floor(turns)) * static_cast<float>(angles);
		int32_t band = std::min(angles - 1, static_cast<int32_t>(exact_angle));
		float blend = std::clamp(exact_angle - static_cast<float>(band), 0.0f, 0.99f);
		int32_t elevation = (params.elevations > 1 && std::atan2(ly, horiz) >= params.pitch_threshold) ? 1 : 0;
		float dist = std::sqrt(std::max(0.0f, in.distance_sq));
		float fade = params.fade_width > 0.0f
				? std::clamp(std::min(dist - params.near_distance, params.far_distance - dist) / params.fade_width, 0.0625f, 1.0f)
				: 1.0f;
		int32_t tint = static_cast<int32_t>(std::fmod(std::abs(px * 5.3f + pz * 11.7f), 8.0f));

		data_r = static_cast<float>(band + elevation * 16 + in.row_index * 64);
		data_g = phase;
		data_b = fade;
		data_a = static_cast<float>(tint) + blend;
	}

	const float *m = params.to_local_m44;

	// Matrix4x4.CreateRotationY(yaw) * toLocal (row-major)
	float c = std::cos(yaw);
	float s = std::sin(yaw);
	// R_y row0: ( c, 0, -s, 0)
	// R_y row1: ( 0, 1,  0, 0)
	// R_y row2: ( s, 0,  c, 0)
	// R_y row3: (px, py, pz, 1)
	float l11 = c * m[0] - s * m[8];
	float l12 = c * m[1] - s * m[9];
	float l13 = c * m[2] - s * m[10];

	float l21 = m[4];
	float l22 = m[5];
	float l23 = m[6];

	float l31 = s * m[0] + c * m[8];
	float l32 = s * m[1] + c * m[9];
	float l33 = s * m[2] + c * m[10];

	float l41 = px * m[0] + py * m[4] + pz * m[8] + m[12];
	float l42 = px * m[1] + py * m[5] + pz * m[9] + m[13];
	float l43 = px * m[2] + py * m[6] + pz * m[10] + m[14];

	dst[0] = l11;  dst[1] = l21;  dst[2] = l31;  dst[3] = l41;
	dst[4] = l12;  dst[5] = l22;  dst[6] = l32;  dst[7] = l42;
	dst[8] = l13;  dst[9] = l23;  dst[10] = l33; dst[11] = l43;
	dst[12] = data_r; dst[13] = data_g; dst[14] = data_b; dst[15] = data_a;
}

// ---------------------------------------------------------------------------
// Worker pool behind the parallel entry points.
//
// The calling thread always takes part, so a parallel call runs on workers + 1 threads. The pool is
// created on first use and never joined: its threads only wait on a condition variable, so there is
// nothing to do at shutdown and no static destruction order to get wrong.
// ---------------------------------------------------------------------------

constexpr int32_t kMaxParallelRanges = 16; // At most 8 workers plus the calling thread.
constexpr int32_t kMinItemsPerRange = 1024;
// Below these counts the whole call runs on the calling thread: evaluate is about 6 ns per input and
// pack about 27 ns, and waking the pool costs roughly 25 us.
constexpr int32_t kEvaluateParallelMinCount = 4096;
constexpr int32_t kPackParallelMinCount = 2048;

struct ParallelPool {
	std::vector<std::thread> workers;
	std::mutex mutex;
	std::condition_variable published; // Workers: a job is available.
	std::condition_variable finished; // Caller: every range of the job is done.
	std::condition_variable released; // Caller: the previous job is done, a new one may be published.
	bool busy = false;
	uint64_t job = 0;
	int32_t range_count = 0;
	void *context = nullptr;
	void (*invoke)(void *context, int32_t range) = nullptr;
	std::atomic<int32_t> next{ 0 };
	std::atomic<int32_t> pending{ 0 };
};

ParallelPool &parallel_pool() {
	static ParallelPool *pool = [] {
		ParallelPool *created = new ParallelPool();
		uint32_t hardware = std::thread::hardware_concurrency();
		uint32_t count = std::min(8u, hardware > 1u ? hardware - 1u : 1u);
		created->workers.reserve(count);
		for (uint32_t i = 0; i < count; ++i) {
			created->workers.emplace_back([created] {
				uint64_t seen = 0;
				for (;;) {
					std::unique_lock<std::mutex> lock(created->mutex);
					created->published.wait(lock, [&] { return created->job != seen; });
					seen = created->job;
					void *context = created->context;
					auto invoke = created->invoke;
					int32_t ranges = created->range_count;
					// The first range is claimed under the mutex: a job cannot finish and be replaced
					// while one of its ranges is still unclaimed, so the context copied above stays valid.
					int32_t range = created->next.fetch_add(1);
					lock.unlock();

					while (range < ranges) {
						invoke(context, range);
						if (created->pending.fetch_sub(1) == 1) {
							std::lock_guard<std::mutex> done(created->mutex);
							created->finished.notify_all();
							break;
						}
						range = created->next.fetch_add(1);
					}
				}
			});
		}
		return created;
	}();
	return *pool;
}

// Splits [0, count) into whole ranges of at least min_items_per_range, one per available thread at most.
int32_t plan_ranges(int32_t count, int32_t min_items_per_range, int32_t *begins, int32_t *ends) {
	ParallelPool &pool = parallel_pool();
	int32_t limit = std::min<int32_t>(kMaxParallelRanges, static_cast<int32_t>(pool.workers.size()) + 1);
	int32_t ranges = std::max(1, std::min(limit, count / std::max(1, min_items_per_range)));
	for (int32_t range = 0; range < ranges; ++range) {
		begins[range] = count * range / ranges;
		ends[range] = count * (range + 1) / ranges;
	}
	return ranges;
}

// Runs fn(range) for every range in [0, range_count). The calling thread joins the workers, and the
// function returns once every range is done. One job at a time: a second caller waits for the first.
template <typename Fn>
void run_ranges(int32_t range_count, Fn &&fn) {
	ParallelPool &pool = parallel_pool();
	if (range_count <= 1 || pool.workers.empty()) {
		for (int32_t range = 0; range < range_count; ++range) {
			fn(range);
		}
		return;
	}

	{
		std::unique_lock<std::mutex> lock(pool.mutex);
		pool.released.wait(lock, [&] { return !pool.busy; });
		pool.busy = true;
		pool.range_count = range_count;
		pool.context = &fn;
		// The entry points never throw. The guard only keeps the pending count consistent if one ever does.
		pool.invoke = [](void *context, int32_t range) {
#ifdef __cpp_exceptions
			try {
				(*static_cast<Fn *>(context))(range);
			} catch (...) {
			}
#else
			(*static_cast<Fn *>(context))(range);
#endif
		};
		pool.next.store(0);
		pool.pending.store(range_count);
		++pool.job;
	}
	pool.published.notify_all();

	int32_t range;
	while ((range = pool.next.fetch_add(1)) < range_count) {
		pool.invoke(pool.context, range);
		if (pool.pending.fetch_sub(1) == 1) {
			std::lock_guard<std::mutex> done(pool.mutex);
			pool.finished.notify_all();
			break;
		}
	}

	{
		std::unique_lock<std::mutex> lock(pool.mutex);
		pool.finished.wait(lock, [&] { return pool.pending.load() == 0; });
		pool.busy = false;
	}
	pool.released.notify_all();
}

} // namespace

int32_t ASTRA_LOD_CALL astra_lod_abi_version(void) {
	return 1;
}

int32_t ASTRA_LOD_CALL astra_lod_evaluate_batch(
		const AstraLodEvalInput *inputs,
		AstraLodEvalOutput *outputs,
		int32_t count,
		const AstraLodEvalParams *params) {
	if (!inputs || !outputs || !params || count <= 0) {
		return 0;
	}

	EvalContext ctx = make_eval_context(*params);

	int32_t churn = 0;
	for (int32_t i = 0; i < count; ++i) {
		churn += evaluate_one(inputs[i], outputs[i], *params, ctx);
	}
	return churn;
}

void ASTRA_LOD_CALL astra_lod_budget_step(
		AstraLodBudgetState *state,
		const AstraLodBudgetParams *params) {
	if (!state || !params || params->dt <= 0.0f) {
		return;
	}

	float dt = params->dt;
	float target_fps = std::clamp(params->target_fps, 30.0f, 240.0f);
	state->target_ms = 1000.0f / target_fps;

	float alpha = std::clamp(dt * 6.0f, 0.02f, 0.35f);
	state->smoothed_ms = state->smoothed_ms + (params->measured_ms - state->smoothed_ms) * alpha;

	if (!params->enable_scaler) {
		state->lod_bias_scale = 1.0f;
		state->shadow_cascade_interval = 4;
		state->dynamic_render_scale = params->max_render_scale;
		return;
	}

	float upper = state->target_ms * 1.06f;
	float lower = state->target_ms * 0.86f;
	if (state->smoothed_ms > upper) {
		float pressure = std::clamp((state->smoothed_ms - upper) / state->target_ms, 0.2f, 2.0f);
		state->lod_bias_scale -= params->scale_down_rate * pressure * dt;
	} else if (state->smoothed_ms < lower) {
		state->lod_bias_scale += params->scale_up_rate * dt;
	}
	state->lod_bias_scale = std::clamp(state->lod_bias_scale, params->min_bias, params->max_bias);

	state->shadow_cascade_interval = state->lod_bias_scale < 0.72f ? 8 : (state->lod_bias_scale < 0.90f ? 6 : 4);
	float denom = std::max(0.05f, 1.0f - params->min_bias);
	float t = std::clamp((state->lod_bias_scale - params->min_bias) / denom, 0.0f, 1.0f);
	float raw_scale = params->min_render_scale + (params->max_render_scale - params->min_render_scale) * t;
	state->dynamic_render_scale = std::round(raw_scale * 100.0f) / 100.0f;
}

int32_t ASTRA_LOD_CALL astra_lod_pack_impostors(
		const AstraImpostorPackInput *inputs,
		int32_t count,
		const AstraImpostorPackParams *params,
		float *out_buffer,
		int32_t max_instances) {
	if (!inputs || !params || !out_buffer || count <= 0 || max_instances <= 0) {
		return 0;
	}

	const AstraImpostorPackParams &p = *params;
	const int32_t angles = std::max(1, p.angles);

	int32_t written = 0;
	for (int32_t idx = 0; idx < count; ++idx) {
		const AstraImpostorPackInput &in = inputs[idx];
		if (!in.eligible) {
			continue;
		}
		if (written >= max_instances) {
			break;
		}
		pack_one(in, p, angles, out_buffer + written * 16);
		++written;
	}
	return written;
}

// ---------------------------------------------------------------------------
// Parallel entry points. They produce the same outputs, in the same order, as the
// serial functions above. Small requests run on the calling thread alone, because
// waking the pool costs more than the work.
// ---------------------------------------------------------------------------

int32_t ASTRA_LOD_CALL astra_lod_evaluate_batch_parallel(
		const AstraLodEvalInput *inputs,
		AstraLodEvalOutput *outputs,
		int32_t count,
		const AstraLodEvalParams *params) {
	if (!inputs || !outputs || !params || count <= 0) {
		return 0;
	}
	if (count < kEvaluateParallelMinCount) {
		return astra_lod_evaluate_batch(inputs, outputs, count, params);
	}

	int32_t begins[kMaxParallelRanges];
	int32_t ends[kMaxParallelRanges];
	int32_t changed[kMaxParallelRanges] = {};
	const EvalContext ctx = make_eval_context(*params);
	const int32_t ranges = plan_ranges(count, kMinItemsPerRange, begins, ends);

	run_ranges(ranges, [&](int32_t range) {
		int32_t churn = 0;
		for (int32_t i = begins[range]; i < ends[range]; ++i) {
			churn += evaluate_one(inputs[i], outputs[i], *params, ctx);
		}
		changed[range] = churn;
	});

	int32_t churn = 0;
	for (int32_t range = 0; range < ranges; ++range) {
		churn += changed[range];
	}
	return churn;
}

int32_t ASTRA_LOD_CALL astra_lod_pack_impostors_parallel(
		const AstraImpostorPackInput *inputs,
		int32_t count,
		const AstraImpostorPackParams *params,
		float *out_buffer,
		int32_t max_instances) {
	if (!inputs || !params || !out_buffer || count <= 0 || max_instances <= 0) {
		return 0;
	}
	if (count < kPackParallelMinCount) {
		return astra_lod_pack_impostors(inputs, count, params, out_buffer, max_instances);
	}

	const AstraImpostorPackParams &p = *params;
	const int32_t angles = std::max(1, p.angles);

	// Pass 1: count the eligible inputs per range, then turn the counts into start offsets.
	// An offset is the position its first packed instance has in the serial output.
	int32_t begins[kMaxParallelRanges];
	int32_t ends[kMaxParallelRanges];
	int32_t offsets[kMaxParallelRanges] = {};
	const int32_t ranges = plan_ranges(count, kMinItemsPerRange, begins, ends);

	run_ranges(ranges, [&](int32_t range) {
		int32_t eligible = 0;
		for (int32_t i = begins[range]; i < ends[range]; ++i) {
			if (inputs[i].eligible) {
				++eligible;
			}
		}
		offsets[range] = eligible;
	});

	int32_t total = 0;
	for (int32_t range = 0; range < ranges; ++range) {
		int32_t eligible = offsets[range];
		offsets[range] = total;
		total += eligible;
	}

	// Pass 2: each range writes its eligible inputs at its own offset. A range stops at
	// max_instances, exactly as the serial loop does.
	run_ranges(ranges, [&](int32_t range) {
		int32_t written = offsets[range];
		for (int32_t i = begins[range]; i < ends[range]; ++i) {
			if (!inputs[i].eligible) {
				continue;
			}
			if (written >= max_instances) {
				break;
			}
			pack_one(inputs[i], p, angles, out_buffer + written * 16);
			++written;
		}
	});

	return std::min(total, max_instances);
}

int64_t ASTRA_LOD_CALL astra_lod_terrain_create_cache(float tile_size_meters) {
	int64_t id = g_next_cache_id++;
	TerrainCacheState *c = new TerrainCacheState();
	c->tile_size = std::max(1.0f, tile_size_meters);
	g_terrain_caches[id] = c;
	return id;
}

void ASTRA_LOD_CALL astra_lod_terrain_destroy_cache(int64_t cache_id) {
	auto it = g_terrain_caches.find(cache_id);
	if (it != g_terrain_caches.end()) {
		delete it->second;
		g_terrain_caches.erase(it);
	}
}

void ASTRA_LOD_CALL astra_lod_terrain_set_tile(
		int64_t cache_id,
		int32_t tile_x,
		int32_t tile_z,
		int32_t resolution,
		const float *heights) {
	auto it = g_terrain_caches.find(cache_id);
	if (it == g_terrain_caches.end() || !heights || resolution < 2) {
		return;
	}
	TerrainTileData &td = it->second->tiles[pack_tile_key(tile_x, tile_z)];
	td.resolution = resolution;
	td.heights.assign(heights, heights + static_cast<size_t>(resolution) * resolution);
}

void ASTRA_LOD_CALL astra_lod_terrain_remove_tile(int64_t cache_id, int32_t tile_x, int32_t tile_z) {
	auto it = g_terrain_caches.find(cache_id);
	if (it != g_terrain_caches.end()) {
		it->second->tiles.erase(pack_tile_key(tile_x, tile_z));
	}
}

void ASTRA_LOD_CALL astra_lod_terrain_clear_cache(int64_t cache_id) {
	auto it = g_terrain_caches.find(cache_id);
	if (it != g_terrain_caches.end()) {
		it->second->tiles.clear();
	}
}

int32_t ASTRA_LOD_CALL astra_lod_terrain_sample(
		int64_t cache_id,
		float world_x,
		float world_z,
		float *out_y,
		float *out_nx,
		float *out_ny,
		float *out_nz) {
	auto it = g_terrain_caches.find(cache_id);
	if (it == g_terrain_caches.end()) {
		return 0;
	}
	float y = 0.0f, nx = 0.0f, ny = 1.0f, nz = 0.0f;
	if (!sample_cache_internal(it->second, world_x, world_z, y, nx, ny, nz)) {
		return 0;
	}
	if (out_y) *out_y = y;
	if (out_nx) *out_nx = nx;
	if (out_ny) *out_ny = ny;
	if (out_nz) *out_nz = nz;
	return 1;
}

int32_t ASTRA_LOD_CALL astra_lod_ground_snap_batch(
		int64_t cache_id,
		const AstraGroundSnapInput *inputs,
		AstraGroundSnapOutput *outputs,
		int32_t count) {
	auto it = g_terrain_caches.find(cache_id);
	if (it == g_terrain_caches.end() || !inputs || !outputs || count <= 0) {
		return 0;
	}
	const TerrainCacheState *cache = it->second;
	int32_t snapped = 0;

	for (int32_t i = 0; i < count; ++i) {
		const AstraGroundSnapInput &in = inputs[i];
		AstraGroundSnapOutput &out = outputs[i];
		if (!in.enabled) {
			out.hit = 0;
			out.out_y = in.pos_y;
			continue;
		}
		float gy = 0.0f, nx = 0.0f, ny = 1.0f, nz = 0.0f;
		if (!sample_cache_internal(cache, in.pos_x, in.pos_z, gy, nx, ny, nz)) {
			out.hit = 0;
			out.out_y = in.pos_y;
			continue;
		}
		out.hit = 1;
		out.ground_y = gy;
		out.normal_x = nx;
		out.normal_y = ny;
		out.normal_z = nz;
		out.slope_degrees = std::acos(std::clamp(ny, -1.0f, 1.0f)) * RAD_TO_DEG;

		float target_y = gy + in.height_offset;
		if (in.smooth_speed <= 0.01f) {
			out.out_y = target_y;
		} else {
			float alpha = 1.0f - std::exp(-in.smooth_speed * std::min(in.dt, 0.25f));
			out.out_y = in.pos_y + (target_y - in.pos_y) * alpha;
		}
		snapped++;
	}
	return snapped;
}

int64_t ASTRA_LOD_CALL astra_lod_foliage_create_grid(float cell_size_meters) {
	int64_t id = g_next_grid_id++;
	FoliageGridState *g = new FoliageGridState();
	g->cell_size = std::max(1.0f, cell_size_meters);
	g_foliage_grids[id] = g;
	return id;
}

void ASTRA_LOD_CALL astra_lod_foliage_destroy_grid(int64_t grid_id) {
	auto it = g_foliage_grids.find(grid_id);
	if (it != g_foliage_grids.end()) {
		delete it->second;
		g_foliage_grids.erase(it);
	}
}

void ASTRA_LOD_CALL astra_lod_foliage_clear_grid(int64_t grid_id) {
	auto it = g_foliage_grids.find(grid_id);
	if (it != g_foliage_grids.end()) {
		it->second->buckets.clear();
	}
}

void ASTRA_LOD_CALL astra_lod_foliage_insert(int64_t grid_id, float world_x, float world_z, float radius, float concealment) {
	auto it = g_foliage_grids.find(grid_id);
	if (it == g_foliage_grids.end()) {
		return;
	}
	FoliageGridState *g = it->second;
	int32_t cx = static_cast<int32_t>(std::floor(world_x / g->cell_size));
	int32_t cz = static_cast<int32_t>(std::floor(world_z / g->cell_size));
	g->buckets[pack_tile_key(cx, cz)].push_back(FoliageEntry{ world_x, world_z, std::max(0.1f, radius), std::clamp(concealment, 0.0f, 1.0f) });
}

float ASTRA_LOD_CALL astra_lod_foliage_sample_concealment(int64_t grid_id, float world_x, float world_z, float max_concealment) {
	auto it = g_foliage_grids.find(grid_id);
	if (it == g_foliage_grids.end()) {
		return 0.0f;
	}
	const FoliageGridState *g = it->second;
	int32_t cx = static_cast<int32_t>(std::floor(world_x / g->cell_size));
	int32_t cz = static_cast<int32_t>(std::floor(world_z / g->cell_size));
	float best = 0.0f;
	for (int32_t dz = -1; dz <= 1; ++dz) {
		for (int32_t dx = -1; dx <= 1; ++dx) {
			auto bit = g->buckets.find(pack_tile_key(cx + dx, cz + dz));
			if (bit == g->buckets.end()) {
				continue;
			}
			for (const FoliageEntry &e : bit->second) {
				float rx = world_x - e.x;
				float rz = world_z - e.z;
				float d2 = rx * rx + rz * rz;
				float r2 = e.radius * e.radius;
				if (d2 <= r2) {
					float t = 1.0f - (std::sqrt(d2) / e.radius);
					best = std::max(best, e.concealment * std::clamp(t * 1.4f, 0.0f, 1.0f));
				}
			}
		}
	}
	return std::min(best, max_concealment);
}
