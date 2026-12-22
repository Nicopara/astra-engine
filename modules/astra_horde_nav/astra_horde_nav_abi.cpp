#include "astra_horde_nav_abi.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <vector>

static_assert(sizeof(AstraHordeFlowInfo) == 32, "AstraHordeFlowInfo size mismatch");
static_assert(sizeof(AstraHordeChannelInfo) == 40, "AstraHordeChannelInfo size mismatch");
static_assert(sizeof(AstraHordeAgentStepIn) == 80, "AstraHordeAgentStepIn size mismatch");
static_assert(sizeof(AstraHordeAgentStepOut) == 48, "AstraHordeAgentStepOut size mismatch");

namespace {

constexpr uint8_t COST_NORMAL = 1;
constexpr uint8_t COST_IMPASSABLE = 255;
constexpr int32_t INTEGRATION_MAX = 0x7fffffff / 4;
constexpr int32_t SPATIAL_BUCKET_COUNT = 8192;
constexpr int32_t SPATIAL_BUCKET_MASK = SPATIAL_BUCKET_COUNT - 1;
constexpr float PI_F = 3.14159265358979323846f;
constexpr float TAU_F = 6.28318530717958647692f;

constexpr int NEIGH_DX[8] = { 1, -1, 0, 0, 1, 1, -1, -1 };
constexpr int NEIGH_DZ[8] = { 0, 0, 1, -1, 1, -1, 1, -1 };
constexpr int NEIGH_STEP_SCALE[8] = { 10, 10, 10, 10, 14, 14, 14, 14 };

inline float wrap_angle(float rad) {
    return std::remainderf(rad, TAU_F);
}

inline int32_t hash_cell(int32_t cx, int32_t cz) {
    uint32_t h = (static_cast<uint32_t>(cx) * 73856093u) ^ (static_cast<uint32_t>(cz) * 19349663u);
    return static_cast<int32_t>(h & static_cast<uint32_t>(SPATIAL_BUCKET_MASK));
}

struct HeapNode {
    int32_t index;
    int32_t cost;
};

struct FlowChannelState {
    int32_t channel_index = 0;
    std::vector<int32_t> integration;
    std::vector<float> flow_xy; // [x0, z0, x1, z1, ...]
    float goal_x = 0.0f;
    float goal_y = 0.0f;
    float goal_z = 0.0f;
    bool has_goal = false;
    // Needs a rebuild (goal, obstacles or grid moved). The last built field is still served meanwhile.
    bool dirty = false;
    int32_t reachable_count = 0;
    double last_build_ms = 0.0;

    // A build in progress (rebuild_channel_sliced). It writes the back buffers, with a heap of its own, and copies
    // them into integration / flow_xy when done, so samplers keep reading the last finished field (and the
    // pointers astra_horde_flow_integration_ptr / _vectors_ptr return stay valid).
    enum BuildPhase {
        BUILD_IDLE,
        BUILD_DIJKSTRA,
        BUILD_FLOW,
    };
    BuildPhase build_phase = BUILD_IDLE;
    std::vector<int32_t> build_integration;
    std::vector<float> build_flow_xy;
    std::vector<HeapNode> build_heap;
    int32_t build_row = 0;
    int32_t build_reachable = 0;
    double build_ms = 0.0;
    // Something marked the channel dirty while it was building: it stays dirty after the build is copied in.
    bool dirtied_during_build = false;
};

struct FlowFieldContext {
    int32_t width = 128;
    int32_t height = 128;
    float cell_size = 2.0f;
    float origin_x = 0.0f;
    float origin_z = 0.0f;
    int32_t impassable_count = 0;

    std::vector<uint8_t> cost_field;
    std::vector<uint8_t> recenter_scratch;
    std::vector<FlowChannelState> channels;
    std::vector<int32_t> shift_scratch_i;
    std::vector<float> shift_scratch_f;

    static void grid_origin(int32_t w, int32_t h, float cs, float cx, float cz, float &out_ox, float &out_oz) {
        out_ox = (std::floor(cx / cs) - static_cast<float>(w / 2)) * cs;
        out_oz = (std::floor(cz / cs) - static_cast<float>(h / 2)) * cs;
    }

    FlowFieldContext(int32_t w, int32_t h, float cs, int32_t ch_count, float cx, float cz) {
        width = std::clamp(w, 8, 512);
        height = std::clamp(h, 8, 512);
        cell_size = std::max(0.5f, cs);
        grid_origin(width, height, cell_size, cx, cz, origin_x, origin_z);

        const size_t total = static_cast<size_t>(width) * static_cast<size_t>(height);
        cost_field.assign(total, COST_NORMAL);
        recenter_scratch.assign(total, COST_NORMAL);

        const int32_t n_ch = std::clamp(ch_count, 1, 8);
        channels.resize(static_cast<size_t>(n_ch));
        for (int32_t i = 0; i < n_ch; ++i) {
            channels[static_cast<size_t>(i)].channel_index = i;
            channels[static_cast<size_t>(i)].integration.assign(total, INTEGRATION_MAX);
            channels[static_cast<size_t>(i)].flow_xy.assign(total * 2, 0.0f);
        }
    }

    bool world_to_cell(float wx, float wz, int32_t &cx, int32_t &cz) const {
        if (!std::isfinite(wx) || !std::isfinite(wz)) {
            cx = -1;
            cz = -1;
            return false;
        }
        cx = static_cast<int32_t>(std::floor((wx - origin_x) / cell_size));
        cz = static_cast<int32_t>(std::floor((wz - origin_z) / cell_size));
        return cx >= 0 && cx < width && cz >= 0 && cz < height;
    }

    uint8_t get_cell_cost(int32_t cx, int32_t cz) const {
        if (cx < 0 || cx >= width || cz < 0 || cz >= height) {
            return COST_IMPASSABLE;
        }
        return cost_field[static_cast<size_t>(cz) * width + cx];
    }

    bool can_step(int32_t x, int32_t z, int32_t nx, int32_t nz) const {
        if (get_cell_cost(nx, nz) == COST_IMPASSABLE) {
            return false;
        }
        if (x == nx || z == nz) {
            return true;
        }
        return get_cell_cost(nx, z) != COST_IMPASSABLE && get_cell_cost(x, nz) != COST_IMPASSABLE;
    }

    void mark_all_dirty() {
        for (auto &ch : channels) {
            if (ch.has_goal) {
                ch.dirty = true;
                if (ch.build_phase != FlowChannelState::BUILD_IDLE) {
                    ch.dirtied_during_build = true;
                }
            }
        }
    }

    // Moves every channel's last finished field by the same cell offset as the cost field, so agents keep
    // steering after a recenter until the rebuild is done. Cells shifted in from outside have no direction.
    // A build in progress is dropped: its cell indices refer to the old origin.
    void shift_channel_fields(int32_t dx, int32_t dz) {
        const size_t total = static_cast<size_t>(width) * static_cast<size_t>(height);
        shift_scratch_i.resize(total);
        shift_scratch_f.resize(total * 2);
        const int32_t start_x = std::max<int32_t>(0, -dx);
        const int32_t copy_len = width - std::abs(dx);
        const int32_t start_z = std::max<int32_t>(0, -dz);
        const int32_t end_z = std::min<int32_t>(height, height - dz);
        for (auto &ch : channels) {
            ch.build_phase = FlowChannelState::BUILD_IDLE;
            ch.dirtied_during_build = false;
            std::fill(shift_scratch_i.begin(), shift_scratch_i.end(), INTEGRATION_MAX);
            std::fill(shift_scratch_f.begin(), shift_scratch_f.end(), 0.0f);
            if (copy_len > 0) {
                for (int32_t z = start_z; z < end_z; ++z) {
                    const size_t src_off = static_cast<size_t>(z + dz) * width + start_x + dx;
                    const size_t dst_off = static_cast<size_t>(z) * width + start_x;
                    std::memcpy(&shift_scratch_i[dst_off], &ch.integration[src_off], static_cast<size_t>(copy_len) * sizeof(int32_t));
                    std::memcpy(&shift_scratch_f[dst_off * 2], &ch.flow_xy[src_off * 2], static_cast<size_t>(copy_len) * 2 * sizeof(float));
                }
            }
            // Copied back rather than swapped, so the exported field pointers stay valid.
            std::memcpy(ch.integration.data(), shift_scratch_i.data(), total * sizeof(int32_t));
            std::memcpy(ch.flow_xy.data(), shift_scratch_f.data(), total * 2 * sizeof(float));
        }
    }

    void clear_obstacles() {
        std::fill(cost_field.begin(), cost_field.end(), COST_NORMAL);
        impassable_count = 0;
        mark_all_dirty();
    }

    void set_cell_cost(int32_t cx, int32_t cz, uint8_t cost) {
        if (cx < 0 || cx >= width || cz < 0 || cz >= height) {
            return;
        }
        const size_t idx = static_cast<size_t>(cz) * width + cx;
        const uint8_t prev = cost_field[idx];
        const uint8_t next = (cost == 0) ? COST_NORMAL : cost;
        if (prev == next) {
            return;
        }
        if (prev == COST_IMPASSABLE) {
            impassable_count--;
        }
        if (next == COST_IMPASSABLE) {
            impassable_count++;
        }
        cost_field[idx] = next;
        mark_all_dirty();
    }

    void recenter(float center_x, float center_z, bool clear_obs) {
        if (!std::isfinite(center_x) || !std::isfinite(center_z)) {
            return;
        }
        float new_ox = 0.0f;
        float new_oz = 0.0f;
        grid_origin(width, height, cell_size, center_x, center_z, new_ox, new_oz);
        const float delta_x = (new_ox - origin_x) / cell_size;
        const float delta_z = (new_oz - origin_z) / cell_size;

        if (clear_obs || std::abs(delta_x) >= static_cast<float>(width) || std::abs(delta_z) >= static_cast<float>(height)) {
            const int32_t jump_x = static_cast<int32_t>(std::round(delta_x));
            const int32_t jump_z = static_cast<int32_t>(std::round(delta_z));
            if (jump_x != 0 || jump_z != 0) {
                shift_channel_fields(jump_x, jump_z);
            }
            origin_x = new_ox;
            origin_z = new_oz;
            clear_obstacles();
            return;
        }

        const int32_t dx = static_cast<int32_t>(std::round(delta_x));
        const int32_t dz = static_cast<int32_t>(std::round(delta_z));
        if (dx == 0 && dz == 0) {
            return;
        }

        std::fill(recenter_scratch.begin(), recenter_scratch.end(), COST_NORMAL);
        const int32_t start_x = std::max<int32_t>(0, -dx);
        const int32_t copy_len = width - std::abs(dx);
        const int32_t start_z = std::max<int32_t>(0, -dz);
        const int32_t end_z = std::min<int32_t>(height, height - dz);
        if (copy_len > 0) {
            for (int32_t z = start_z; z < end_z; ++z) {
                const size_t src_off = static_cast<size_t>(z + dz) * width + start_x + dx;
                const size_t dst_off = static_cast<size_t>(z) * width + start_x;
                std::memcpy(&recenter_scratch[dst_off], &cost_field[src_off], static_cast<size_t>(copy_len));
            }
        }
        cost_field.swap(recenter_scratch);
        int32_t imp = 0;
        for (uint8_t c : cost_field) {
            if (c == COST_IMPASSABLE) {
                imp++;
            }
        }
        impassable_count = imp;
        shift_channel_fields(dx, dz);
        origin_x = new_ox;
        origin_z = new_oz;
        mark_all_dirty();
    }

    int32_t stamp_circle(float wx, float wz, float radius_meters, uint8_t cost) {
        if (!std::isfinite(wx) || !std::isfinite(wz) || !std::isfinite(radius_meters) || radius_meters <= 0.0f) {
            return 0;
        }
        const float r = std::max(cell_size * 0.5f, radius_meters);
        const float r_sq = r * r;
        const int32_t min_x = std::clamp(static_cast<int32_t>(std::floor((wx - r - origin_x) / cell_size)), 0, width - 1);
        const int32_t max_x = std::clamp(static_cast<int32_t>(std::floor((wx + r - origin_x) / cell_size)), 0, width - 1);
        const int32_t min_z = std::clamp(static_cast<int32_t>(std::floor((wz - r - origin_z) / cell_size)), 0, height - 1);
        const int32_t max_z = std::clamp(static_cast<int32_t>(std::floor((wz + r - origin_z) / cell_size)), 0, height - 1);

        int32_t modified = 0;
        for (int32_t z = min_z; z <= max_z; ++z) {
            const float cz_w = origin_z + (static_cast<float>(z) + 0.5f) * cell_size;
            const float dz = cz_w - wz;
            for (int32_t x = min_x; x <= max_x; ++x) {
                const float cx_w = origin_x + (static_cast<float>(x) + 0.5f) * cell_size;
                const float dx = cx_w - wx;
                if (dx * dx + dz * dz <= r_sq) {
                    set_cell_cost(x, z, cost);
                    modified++;
                }
            }
        }
        if (modified > 0) {
            mark_all_dirty();
        }
        return modified;
    }

    int32_t stamp_box(float cx, float cz, float hx, float hz, uint8_t cost) {
        if (!std::isfinite(cx) || !std::isfinite(cz) || !std::isfinite(hx) || !std::isfinite(hz) || hx < 0.0f || hz < 0.0f) {
            return 0;
        }
        if (cx + hx < origin_x || cz + hz < origin_z ||
            cx - hx >= origin_x + static_cast<float>(width) * cell_size ||
            cz - hz >= origin_z + static_cast<float>(height) * cell_size) {
            return 0;
        }
        const int32_t min_x = std::clamp(static_cast<int32_t>(std::floor((cx - hx - origin_x) / cell_size)), 0, width - 1);
        const int32_t max_x = std::clamp(static_cast<int32_t>(std::floor((cx + hx - origin_x) / cell_size)), 0, width - 1);
        const int32_t min_z = std::clamp(static_cast<int32_t>(std::floor((cz - hz - origin_z) / cell_size)), 0, height - 1);
        const int32_t max_z = std::clamp(static_cast<int32_t>(std::floor((cz + hz - origin_z) / cell_size)), 0, height - 1);

        int32_t modified = 0;
        for (int32_t z = min_z; z <= max_z; ++z) {
            for (int32_t x = min_x; x <= max_x; ++x) {
                set_cell_cost(x, z, cost);
                modified++;
            }
        }
        if (modified > 0) {
            mark_all_dirty();
        }
        return modified;
    }

    static inline void heap_push(std::vector<HeapNode> &heap, int32_t idx, int32_t cost) {
        heap.push_back({ idx, cost });
        std::push_heap(heap.begin(), heap.end(), [](const HeapNode &a, const HeapNode &b) {
            return a.cost > b.cost;
        });
    }

    static inline bool heap_pop(std::vector<HeapNode> &heap, int32_t &out_idx, int32_t &out_cost) {
        if (heap.empty()) {
            return false;
        }
        std::pop_heap(heap.begin(), heap.end(), [](const HeapNode &a, const HeapNode &b) {
            return a.cost > b.cost;
        });
        const HeapNode top = heap.back();
        heap.pop_back();
        out_idx = top.index;
        out_cost = top.cost;
        return true;
    }

    // Full rebuild in one call: the sliced build with no budget.
    bool rebuild_channel(int32_t ch_idx, const float *extra_goals_xyz, int32_t extra_goal_count) {
        if (ch_idx < 0 || ch_idx >= static_cast<int32_t>(channels.size()) || !channels[static_cast<size_t>(ch_idx)].has_goal) {
            return false;
        }
        // A full rebuild restarts from the current goals, even if a sliced one was under way.
        channels[static_cast<size_t>(ch_idx)].build_phase = FlowChannelState::BUILD_IDLE;
        return rebuild_channel_sliced(ch_idx, extra_goals_xyz, extra_goal_count, 0) == 1;
    }

    // Advances the channel's build by about p_max_cells cells of work (0: to the end). Starts one if none is
    // running (the goals are read then). Returns 1 when the build finished and its field is now served, 0 while it
    // is still running, -1 for a bad channel or one without a goal. The result is the full rebuild's, cell for
    // cell. Channels build independently (each has its own heap and buffers), so different channels may build
    // on different threads as long as nothing changes the grid meanwhile.
    int32_t rebuild_channel_sliced(int32_t ch_idx, const float *extra_goals_xyz, int32_t extra_goal_count, int32_t p_max_cells) {
        if (ch_idx < 0 || ch_idx >= static_cast<int32_t>(channels.size())) {
            return -1;
        }
        FlowChannelState &ch = channels[static_cast<size_t>(ch_idx)];
        if (!ch.has_goal) {
            return -1;
        }
        const size_t total = static_cast<size_t>(width) * static_cast<size_t>(height);
        int64_t budget = p_max_cells > 0 ? p_max_cells : INT64_MAX;
        const auto t0 = std::chrono::steady_clock::now();

        if (ch.build_phase == FlowChannelState::BUILD_IDLE) {
            ch.build_integration.assign(total, INTEGRATION_MAX);
            ch.build_flow_xy.resize(total * 2);
            ch.build_heap.clear();
            ch.build_heap.reserve(total / 2 + 64);
            ch.build_row = 0;
            ch.build_reachable = 0;
            ch.build_ms = 0.0;
            ch.dirtied_during_build = false;

            auto enqueue_goal = [&](float gx, float gz) {
                int32_t x = 0;
                int32_t z = 0;
                if (!world_to_cell(gx, gz, x, z)) {
                    return;
                }
                int32_t index = z * width + x;
                if (cost_field[static_cast<size_t>(index)] == COST_IMPASSABLE) {
                    for (int n = 0; n < 4; ++n) {
                        const int32_t nx = x + NEIGH_DX[n];
                        const int32_t nz = z + NEIGH_DZ[n];
                        if (get_cell_cost(nx, nz) == COST_IMPASSABLE) {
                            continue;
                        }
                        index = nz * width + nx;
                        break;
                    }
                }
                if (cost_field[static_cast<size_t>(index)] == COST_IMPASSABLE || ch.build_integration[static_cast<size_t>(index)] == 0) {
                    return;
                }
                ch.build_integration[static_cast<size_t>(index)] = 0;
                heap_push(ch.build_heap, index, 0);
            };

            enqueue_goal(ch.goal_x, ch.goal_z);
            if (extra_goals_xyz != nullptr && extra_goal_count > 0) {
                for (int32_t i = 0; i < extra_goal_count; ++i) {
                    enqueue_goal(extra_goals_xyz[i * 3 + 0], extra_goals_xyz[i * 3 + 2]);
                }
            }
            ch.build_phase = FlowChannelState::BUILD_DIJKSTRA;
        }

        if (ch.build_phase == FlowChannelState::BUILD_DIJKSTRA) {
            int32_t current = 0;
            int32_t cost = 0;
            while (budget > 0 && heap_pop(ch.build_heap, current, cost)) {
                budget--;
                if (ch.build_integration[static_cast<size_t>(current)] != cost) {
                    continue;
                }
                const int32_t x = current % width;
                const int32_t z = current / width;
                const int32_t cur_cell_cost = std::max<int32_t>(1, static_cast<int32_t>(cost_field[static_cast<size_t>(current)]));
                for (int n = 0; n < 8; ++n) {
                    const int32_t nx = x + NEIGH_DX[n];
                    const int32_t nz = z + NEIGH_DZ[n];
                    if (!can_step(x, z, nx, nz)) {
                        continue;
                    }
                    const int32_t next = nz * width + nx;
                    const int32_t candidate = cost + cur_cell_cost * NEIGH_STEP_SCALE[n];
                    if (candidate >= ch.build_integration[static_cast<size_t>(next)]) {
                        continue;
                    }
                    ch.build_integration[static_cast<size_t>(next)] = candidate;
                    heap_push(ch.build_heap, next, candidate);
                }
            }
            if (ch.build_heap.empty()) {
                ch.build_phase = FlowChannelState::BUILD_FLOW;
            }
        }

        if (ch.build_phase == FlowChannelState::BUILD_FLOW) {
            while (budget > 0 && ch.build_row < height) {
                const int32_t z = ch.build_row++;
                budget -= width;
                const int32_t row = z * width;
                for (int32_t x = 0; x < width; ++x) {
                    const int32_t idx = row + x;
                    const size_t uidx = static_cast<size_t>(idx);
                    int32_t best_val = ch.build_integration[uidx];
                    if (best_val >= INTEGRATION_MAX) {
                        ch.build_flow_xy[uidx * 2 + 0] = 0.0f;
                        ch.build_flow_xy[uidx * 2 + 1] = 0.0f;
                        continue;
                    }
                    ch.build_reachable++;
                    if (best_val == 0) {
                        ch.build_flow_xy[uidx * 2 + 0] = 0.0f;
                        ch.build_flow_xy[uidx * 2 + 1] = 0.0f;
                        continue;
                    }

                    int32_t best_dx = 0;
                    int32_t best_dz = 0;
                    for (int n = 0; n < 8; ++n) {
                        const int32_t nx = x + NEIGH_DX[n];
                        const int32_t nz = z + NEIGH_DZ[n];
                        if (!can_step(x, z, nx, nz)) {
                            continue;
                        }
                        const int32_t n_idx = nz * width + nx;
                        const int32_t nv = ch.build_integration[static_cast<size_t>(n_idx)] +
                                std::max<int32_t>(1, static_cast<int32_t>(cost_field[static_cast<size_t>(n_idx)])) * NEIGH_STEP_SCALE[n] - 1;
                        if (nv < best_val) {
                            best_val = nv;
                            best_dx = NEIGH_DX[n];
                            best_dz = NEIGH_DZ[n];
                        }
                    }

                    const float fdx = static_cast<float>(best_dx);
                    const float fdz = static_cast<float>(best_dz);
                    const float len_sq = fdx * fdx + fdz * fdz;
                    if (len_sq > 1e-6f) {
                        const float inv_len = 1.0f / std::sqrt(len_sq);
                        ch.build_flow_xy[uidx * 2 + 0] = fdx * inv_len;
                        ch.build_flow_xy[uidx * 2 + 1] = fdz * inv_len;
                    } else {
                        ch.build_flow_xy[uidx * 2 + 0] = 0.0f;
                        ch.build_flow_xy[uidx * 2 + 1] = 0.0f;
                    }
                }
            }
        }

        const auto t1 = std::chrono::steady_clock::now();
        ch.build_ms += std::chrono::duration<double, std::milli>(t1 - t0).count();
        if (ch.build_phase != FlowChannelState::BUILD_FLOW || ch.build_row < height) {
            return 0;
        }

        // Done: copy into the served field (copied, not swapped: the exported pointers stay valid).
        std::memcpy(ch.integration.data(), ch.build_integration.data(), total * sizeof(int32_t));
        std::memcpy(ch.flow_xy.data(), ch.build_flow_xy.data(), total * 2 * sizeof(float));
        ch.reachable_count = ch.build_reachable;
        ch.last_build_ms = ch.build_ms;
        ch.dirty = ch.dirtied_during_build;
        ch.dirtied_during_build = false;
        ch.build_phase = FlowChannelState::BUILD_IDLE;
        return 1;
    }

    bool can_traverse(float x0, float z0, float x1, float z1) const {
        int32_t x = 0;
        int32_t z = 0;
        int32_t tx = 0;
        int32_t tz = 0;
        if (!world_to_cell(x0, z0, x, z) || !world_to_cell(x1, z1, tx, tz)) {
            return false;
        }
        const float dx = x1 - x0;
        const float dz = z1 - z0;
        const float dist = std::sqrt(dx * dx + dz * dz);
        const int32_t steps = std::max<int32_t>(1, static_cast<int32_t>(std::ceil(dist / (cell_size * 0.45f))));
        for (int32_t i = 1; i <= steps; ++i) {
            const float t = static_cast<float>(i) / static_cast<float>(steps);
            const float wx = x0 + dx * t;
            const float wz = z0 + dz * t;
            int32_t nx = 0;
            int32_t nz = 0;
            if (!world_to_cell(wx, wz, nx, nz) || !can_step(x, z, nx, nz)) {
                return false;
            }
            x = nx;
            z = nz;
        }
        return true;
    }

    void sample_direction(int32_t ch_idx, float wx, float wz, float &out_dx, float &out_dz, bool &out_inside) const {
        int32_t x = 0;
        int32_t z = 0;
        out_inside = world_to_cell(wx, wz, x, z);
        if (!out_inside || ch_idx < 0 || ch_idx >= static_cast<int32_t>(channels.size())) {
            out_dx = 0.0f;
            out_dz = 0.0f;
            return;
        }
        const FlowChannelState &ch = channels[static_cast<size_t>(ch_idx)];
        // A dirty channel still serves its last finished field until the rebuild replaces it.
        if (!ch.has_goal) {
            out_dx = 0.0f;
            out_dz = 0.0f;
            return;
        }
        const int32_t current = z * width + x;
        const float cell_x = ch.flow_xy[static_cast<size_t>(current) * 2 + 0];
        const float cell_z = ch.flow_xy[static_cast<size_t>(current) * 2 + 1];
        if ((cell_x == 0.0f && cell_z == 0.0f) || cost_field[static_cast<size_t>(current)] == COST_IMPASSABLE) {
            out_dx = 0.0f;
            out_dz = 0.0f;
            return;
        }

        const float fx = std::clamp((wx - origin_x) / cell_size - 0.5f, 0.0f, static_cast<float>(width - 1));
        const float fz = std::clamp((wz - origin_z) / cell_size - 0.5f, 0.0f, static_cast<float>(height - 1));
        const int32_t x0 = static_cast<int32_t>(fx);
        const int32_t z0 = static_cast<int32_t>(fz);
        const int32_t x1 = std::min(x0 + 1, width - 1);
        const int32_t z1 = std::min(z0 + 1, height - 1);
        const float tx = fx - static_cast<float>(x0);
        const float tz = fz - static_cast<float>(z0);

        const size_t i00 = static_cast<size_t>(z0 * width + x0) * 2;
        const size_t i10 = static_cast<size_t>(z0 * width + x1) * 2;
        const size_t i01 = static_cast<size_t>(z1 * width + x0) * 2;
        const size_t i11 = static_cast<size_t>(z1 * width + x1) * 2;

        const float low_x = ch.flow_xy[i00 + 0] + (ch.flow_xy[i10 + 0] - ch.flow_xy[i00 + 0]) * tx;
        const float low_z = ch.flow_xy[i00 + 1] + (ch.flow_xy[i10 + 1] - ch.flow_xy[i00 + 1]) * tx;
        const float high_x = ch.flow_xy[i01 + 0] + (ch.flow_xy[i11 + 0] - ch.flow_xy[i01 + 0]) * tx;
        const float high_z = ch.flow_xy[i01 + 1] + (ch.flow_xy[i11 + 1] - ch.flow_xy[i01 + 1]) * tx;

        const float bx = low_x + (high_x - low_x) * tz;
        const float bz = low_z + (high_z - low_z) * tz;
        const float b_len_sq = bx * bx + bz * bz;
        if (b_len_sq < 1e-4f || (cell_x * bx + cell_z * bz) <= 0.0f) {
            out_dx = cell_x;
            out_dz = cell_z;
            return;
        }
        const float inv_len = 1.0f / std::sqrt(b_len_sq);
        const float nx = bx * inv_len;
        const float nz = bz * inv_len;
        if (can_traverse(wx, wz, wx + nx * cell_size * 0.5f, wz + nz * cell_size * 0.5f)) {
            out_dx = nx;
            out_dz = nz;
        } else {
            out_dx = cell_x;
            out_dz = cell_z;
        }
    }
};

struct SpatialRecord {
    int32_t entity_id;
    float pos_x;
    float pos_z;
    float vel_x;
    float vel_z;
    float radius;
    bool is_static_obstacle;
};

struct SpatialHashContext {
    std::vector<int32_t> bucket_heads;
    std::vector<int32_t> next_entry;
    std::vector<SpatialRecord> records;
    float cell_size = 2.5f;
    float inv_cell_size = 0.4f;
    float max_radius = 0.0f;
    int32_t count = 0;

    SpatialHashContext(float cs, int32_t cap) {
        bucket_heads.assign(SPATIAL_BUCKET_COUNT, -1);
        configure(cs, cap);
    }

    void configure(float cs, int32_t cap) {
        cell_size = std::max(0.5f, cs);
        inv_cell_size = 1.0f / cell_size;
        const int32_t clamped = std::clamp(cap, 64, 16384);
        if (static_cast<int32_t>(records.size()) != clamped) {
            records.resize(static_cast<size_t>(clamped));
            next_entry.resize(static_cast<size_t>(clamped));
        }
        clear();
    }

    void clear() {
        std::fill(bucket_heads.begin(), bucket_heads.end(), -1);
        count = 0;
        max_radius = 0.0f;
    }

    bool insert(int32_t entity_id, float px, float pz, float vx, float vz, float radius, bool is_static) {
        if (count >= static_cast<int32_t>(records.size())) {
            return false;
        }
        const int32_t idx = count++;
        const float clamped_r = std::clamp(radius, 0.0f, cell_size * 6.0f);
        records[static_cast<size_t>(idx)] = { entity_id, px, pz, vx, vz, clamped_r, is_static };
        max_radius = std::max(max_radius, clamped_r);

        const int32_t cx = static_cast<int32_t>(std::floor(px * inv_cell_size));
        const int32_t cz = static_cast<int32_t>(std::floor(pz * inv_cell_size));
        const int32_t bucket = hash_cell(cx, cz);
        next_entry[static_cast<size_t>(idx)] = bucket_heads[static_cast<size_t>(bucket)];
        bucket_heads[static_cast<size_t>(bucket)] = idx;
        return true;
    }

    void query_separation(
            int32_t self_entity_id,
            float self_x,
            float self_z,
            float sep_radius,
            int32_t max_neighbors,
            float &out_sep_x,
            float &out_sep_z,
            float &out_align_vx,
            float &out_align_vz,
            int32_t &out_count) const {
        const int32_t center_x = static_cast<int32_t>(std::floor(self_x * inv_cell_size));
        const int32_t center_z = static_cast<int32_t>(std::floor(self_z * inv_cell_size));
        const float clamped_sep = std::clamp(sep_radius, 0.0f, cell_size * 6.0f);
        const int32_t cell_range = std::max<int32_t>(1, static_cast<int32_t>(std::ceil((clamped_sep + max_radius) * inv_cell_size)));

        float sep_sum_x = 0.0f;
        float sep_sum_z = 0.0f;
        float vel_sum_x = 0.0f;
        float vel_sum_z = 0.0f;
        int32_t checked = 0;
        int32_t align_count = 0;

        for (int32_t dz = -cell_range; dz <= cell_range && checked < max_neighbors; ++dz) {
            const int32_t nz = center_z + dz;
            for (int32_t dx = -cell_range; dx <= cell_range && checked < max_neighbors; ++dx) {
                const int32_t nx_cell = center_x + dx;
                const int32_t bucket = hash_cell(nx_cell, nz);
                int32_t idx = bucket_heads[static_cast<size_t>(bucket)];

                while (idx >= 0 && checked < max_neighbors) {
                    const SpatialRecord &other = records[static_cast<size_t>(idx)];
                    idx = next_entry[static_cast<size_t>(idx)];

                    if (other.entity_id == self_entity_id ||
                        static_cast<int32_t>(std::floor(other.pos_x * inv_cell_size)) != nx_cell ||
                        static_cast<int32_t>(std::floor(other.pos_z * inv_cell_size)) != nz) {
                        continue;
                    }

                    const float combined_r = clamped_sep + other.radius;
                    const float rx = self_x - other.pos_x;
                    const float rz = self_z - other.pos_z;
                    const float dist_sq = rx * rx + rz * rz;
                    const float max_dist_sq = combined_r * combined_r;
                    if (dist_sq >= max_dist_sq) {
                        continue;
                    }

                    checked++;
                    const float weight = other.is_static_obstacle ? 2.5f : 1.0f;
                    if (dist_sq < 1e-5f) {
                        const float angle = static_cast<float>((self_entity_id * 73856093) & 255) * (TAU_F / 256.0f);
                        sep_sum_x += std::cos(angle) * weight;
                        sep_sum_z += std::sin(angle) * weight;
                    } else {
                        const float dist = std::sqrt(dist_sq);
                        const float push = ((combined_r - dist) / combined_r) * weight;
                        const float inv_dist = 1.0f / dist;
                        sep_sum_x += rx * inv_dist * push;
                        sep_sum_z += rz * inv_dist * push;
                    }

                    if (!other.is_static_obstacle) {
                        vel_sum_x += other.vel_x;
                        vel_sum_z += other.vel_z;
                        align_count++;
                    }
                }
            }
        }

        out_sep_x = sep_sum_x;
        out_sep_z = sep_sum_z;
        if (align_count > 0) {
            const float inv_a = 1.0f / static_cast<float>(align_count);
            out_align_vx = vel_sum_x * inv_a;
            out_align_vz = vel_sum_z * inv_a;
        } else {
            out_align_vx = 0.0f;
            out_align_vz = 0.0f;
        }
        out_count = checked;
    }
};

void eval_one_agent(
        const FlowFieldContext *flow,
        const SpatialHashContext *spatial,
        const AstraHordeAgentStepIn &in,
        AstraHordeAgentStepOut &out) {
    std::memset(&out, 0, sizeof(out));
    if (flow == nullptr || in.flow_channel < 0 || in.flow_channel >= static_cast<int32_t>(flow->channels.size())) {
        out.new_pos_x = in.pos_x;
        out.new_pos_z = in.pos_z;
        out.new_yaw = in.yaw;
        return;
    }

    const FlowChannelState &ch = flow->channels[static_cast<size_t>(in.flow_channel)];
    if (!ch.has_goal) {
        out.new_pos_x = in.pos_x;
        out.new_pos_z = in.pos_z;
        out.new_yaw = in.yaw;
        out.valid = 0;
        return;
    }

    const float eff_dt = std::clamp(in.dt, 0.0001f, 0.20f);
    const float to_goal_x = ch.goal_x - in.pos_x;
    const float to_goal_z = ch.goal_z - in.pos_z;
    const float goal_dist = std::sqrt(to_goal_x * to_goal_x + to_goal_z * to_goal_z);
    out.last_goal_distance = goal_dist;

    const float stop_r = std::max(0.25f, in.arrival_stop_radius);
    const float arrival_factor = (goal_dist <= stop_r)
            ? 0.0f
            : std::clamp((goal_dist - stop_r) / std::max(stop_r, 1.5f), 0.0f, 1.0f);
    out.arrived_at_goal = (goal_dist <= stop_r) ? 1 : 0;

    float flow_dx = 0.0f;
    float flow_dz = 0.0f;
    if (arrival_factor > 0.001f) {
        bool inside = false;
        flow->sample_direction(in.flow_channel, in.pos_x, in.pos_z, flow_dx, flow_dz, inside);
    }

    float sep_x = 0.0f;
    float sep_z = 0.0f;
    float align_vx = 0.0f;
    float align_vz = 0.0f;
    int32_t neigh_count = 0;
    if (in.allow_spatial_query != 0 && spatial != nullptr) {
        const float sep_r = in.separation_radius > 0.1f ? in.separation_radius : 1.35f;
        const int32_t max_n = std::clamp(in.max_neighbors, 2, 32);
        spatial->query_separation(
                in.entity_id,
                in.pos_x,
                in.pos_z,
                sep_r,
                max_n,
                sep_x,
                sep_z,
                align_vx,
                align_vz,
                neigh_count);
    }
    out.neighbor_count = std::min<int32_t>(neigh_count, 255);

    const float max_spd = in.max_speed > 0.1f ? in.max_speed : 4.6f;
    const float flow_scale = max_spd * arrival_factor * in.flow_weight;
    const float sep_scale = max_spd * in.separation_weight * in.global_sep_mult;
    float desired_vx = flow_dx * flow_scale + sep_x * sep_scale;
    float desired_vz = flow_dz * flow_scale + sep_z * sep_scale;

    if (neigh_count > 0 && arrival_factor > 0.05f) {
        const float align_w = in.alignment_weight * in.global_align_mult;
        if (align_w > 0.001f) {
            desired_vx += (align_vx - in.vel_x) * align_w;
            desired_vz += (align_vz - in.vel_z) * align_w;
        }
    }

    const float desired_len_sq = desired_vx * desired_vx + desired_vz * desired_vz;
    if (desired_len_sq > max_spd * max_spd) {
        const float scale = max_spd / std::sqrt(desired_len_sq);
        desired_vx *= scale;
        desired_vz *= scale;
    }

    const float accel = in.acceleration > 0.1f ? in.acceleration : 14.0f;
    const float dv_x = desired_vx - in.vel_x;
    const float dv_z = desired_vz - in.vel_z;
    const float max_dv = accel * eff_dt;
    const float dv_len_sq = dv_x * dv_x + dv_z * dv_z;
    float new_vx = desired_vx;
    float new_vz = desired_vz;
    if (dv_len_sq > max_dv * max_dv) {
        const float scale = max_dv / std::sqrt(dv_len_sq);
        new_vx = in.vel_x + dv_x * scale;
        new_vz = in.vel_z + dv_z * scale;
    }

    float next_x = in.pos_x + new_vx * eff_dt;
    float next_z = in.pos_z + new_vz * eff_dt;
    if (!flow->can_traverse(in.pos_x, in.pos_z, next_x, next_z)) {
        const bool x_ok = (new_vx != 0.0f) && flow->can_traverse(in.pos_x, in.pos_z, next_x, in.pos_z);
        const bool z_ok = (new_vz != 0.0f) && flow->can_traverse(in.pos_x, in.pos_z, in.pos_x, next_z);
        if (x_ok && (!z_ok || std::abs(new_vx) >= std::abs(new_vz))) {
            new_vz = 0.0f;
        } else if (z_ok) {
            new_vx = 0.0f;
        } else {
            new_vx = 0.0f;
            new_vz = 0.0f;
        }
        next_x = in.pos_x + new_vx * eff_dt;
        next_z = in.pos_z + new_vz * eff_dt;
    }

    const float inv_dt = 1.0f / std::max(eff_dt, 0.001f);
    const float ax = (new_vx - in.vel_x) * inv_dt;
    const float az = (new_vz - in.vel_z) * inv_dt;
    const float cos_y = std::cos(in.yaw);
    const float sin_y = std::sin(in.yaw);
    out.local_accel_x = ax * cos_y - az * sin_y;
    out.local_accel_z = ax * sin_y + az * cos_y;

    out.new_vel_x = new_vx;
    out.new_vel_z = new_vz;
    out.new_pos_x = (in.integrate_transform != 0) ? next_x : in.pos_x;
    out.new_pos_z = (in.integrate_transform != 0) ? next_z : in.pos_z;
    out.new_yaw = in.yaw;
    out.angular_vel_y = 0.0f;

    if (in.integrate_transform != 0) {
        const float speed_sq = new_vx * new_vx + new_vz * new_vz;
        if (speed_sq > 0.04f) {
            const float target_yaw = std::atan2(new_vx, new_vz);
            const float diff = wrap_angle(target_yaw - in.yaw);
            const float max_turn = (in.turn_speed_rad > 0.1f ? in.turn_speed_rad : 9.0f) * eff_dt;
            const float applied = std::clamp(diff, -max_turn, max_turn);
            out.new_yaw = wrap_angle(in.yaw + applied);
            out.angular_vel_y = applied * inv_dt;
        }
    }
    out.valid = 1;
}

} // namespace

uint32_t ASTRA_HORDE_CALL astra_horde_abi_version(void) {
    // Still 1: astra_horde_flow_rebuild_channel_sliced was added without changing any existing entry point, and
    // the managed binding accepts only version 1 (a bump would silently drop it to its managed fallback).
    return 1u;
}

void *ASTRA_HORDE_CALL astra_horde_flow_create(
        int32_t width,
        int32_t height,
        float cell_size,
        int32_t channel_count,
        float center_x,
        float center_z) {
    return new FlowFieldContext(width, height, cell_size, channel_count, center_x, center_z);
}

void ASTRA_HORDE_CALL astra_horde_flow_destroy(void *handle) {
    delete static_cast<FlowFieldContext *>(handle);
}

void ASTRA_HORDE_CALL astra_horde_flow_recenter(void *handle, float center_x, float center_z, int32_t clear_obstacles) {
    if (auto *ctx = static_cast<FlowFieldContext *>(handle)) {
        ctx->recenter(center_x, center_z, clear_obstacles != 0);
    }
}

void ASTRA_HORDE_CALL astra_horde_flow_clear_obstacles(void *handle) {
    if (auto *ctx = static_cast<FlowFieldContext *>(handle)) {
        ctx->clear_obstacles();
    }
}

void ASTRA_HORDE_CALL astra_horde_flow_set_cell_cost(void *handle, int32_t cx, int32_t cz, uint8_t cost) {
    if (auto *ctx = static_cast<FlowFieldContext *>(handle)) {
        ctx->set_cell_cost(cx, cz, cost);
    }
}

uint8_t ASTRA_HORDE_CALL astra_horde_flow_get_cell_cost(void *handle, int32_t cx, int32_t cz) {
    if (const auto *ctx = static_cast<const FlowFieldContext *>(handle)) {
        return ctx->get_cell_cost(cx, cz);
    }
    return COST_IMPASSABLE;
}

int32_t ASTRA_HORDE_CALL astra_horde_flow_stamp_circle(void *handle, float world_x, float world_z, float radius_meters, uint8_t cost) {
    if (auto *ctx = static_cast<FlowFieldContext *>(handle)) {
        return ctx->stamp_circle(world_x, world_z, radius_meters, cost);
    }
    return 0;
}

int32_t ASTRA_HORDE_CALL astra_horde_flow_stamp_box(void *handle, float center_x, float center_z, float half_x, float half_z, uint8_t cost) {
    if (auto *ctx = static_cast<FlowFieldContext *>(handle)) {
        return ctx->stamp_box(center_x, center_z, half_x, half_z, cost);
    }
    return 0;
}

int32_t ASTRA_HORDE_CALL astra_horde_flow_stamp_height_samples(
        void *handle,
        const float *height_c,
        const float *height_r,
        const float *height_f,
        int32_t total_cells,
        float max_walkable_slope_deg,
        int32_t steep_extra_cost) {
    auto *ctx = static_cast<FlowFieldContext *>(handle);
    if (ctx == nullptr || height_c == nullptr || height_r == nullptr || height_f == nullptr) {
        return 0;
    }
    const int32_t expected = ctx->width * ctx->height;
    if (total_cells < expected) {
        return 0;
    }
    const float max_tan = std::tan(std::clamp(max_walkable_slope_deg, 10.0f, 80.0f) * (PI_F / 180.0f));
    const float warn_tan = max_tan * 0.65f;
    const float inv_step = 1.0f / ctx->cell_size;
    int32_t painted = 0;

    for (int32_t z = 0; z < ctx->height; ++z) {
        for (int32_t x = 0; x < ctx->width; ++x) {
            const int32_t idx = z * ctx->width + x;
            const float hc = height_c[idx];
            const float hr = height_r[idx];
            const float hf = height_f[idx];
            const float slope = std::max(std::abs(hr - hc), std::abs(hf - hc)) * inv_step;
            if (slope >= max_tan) {
                ctx->set_cell_cost(x, z, COST_IMPASSABLE);
                painted++;
            } else if (slope >= warn_tan) {
                const uint8_t rough = static_cast<uint8_t>(std::clamp<int32_t>(COST_NORMAL + steep_extra_cost, 2, 250));
                if (ctx->get_cell_cost(x, z) < rough) {
                    ctx->set_cell_cost(x, z, rough);
                }
                painted++;
            }
        }
    }
    if (painted > 0) {
        ctx->mark_all_dirty();
    }
    return painted;
}

void ASTRA_HORDE_CALL astra_horde_flow_set_goal(
        void *handle,
        int32_t channel,
        float world_x,
        float world_y,
        float world_z,
        int32_t rebuild_now) {
    auto *ctx = static_cast<FlowFieldContext *>(handle);
    if (ctx == nullptr || channel < 0 || channel >= static_cast<int32_t>(ctx->channels.size())) {
        return;
    }
    if (!std::isfinite(world_x) || !std::isfinite(world_y) || !std::isfinite(world_z)) {
        return;
    }
    FlowChannelState &ch = ctx->channels[static_cast<size_t>(channel)];
    ch.goal_x = world_x;
    ch.goal_y = world_y;
    ch.goal_z = world_z;
    ch.has_goal = true;
    ch.dirty = true;
    if (rebuild_now != 0) {
        ctx->rebuild_channel(channel, nullptr, 0);
    }
}

int32_t ASTRA_HORDE_CALL astra_horde_flow_rebuild_channel(
        void *handle,
        int32_t channel,
        const float *extra_goals_xyz,
        int32_t extra_goal_count) {
    if (auto *ctx = static_cast<FlowFieldContext *>(handle)) {
        return ctx->rebuild_channel(channel, extra_goals_xyz, extra_goal_count) ? 1 : 0;
    }
    return 0;
}

int32_t ASTRA_HORDE_CALL astra_horde_flow_rebuild_channel_sliced(
        void *handle,
        int32_t channel,
        const float *extra_goals_xyz,
        int32_t extra_goal_count,
        int32_t max_cells) {
    if (auto *ctx = static_cast<FlowFieldContext *>(handle)) {
        return ctx->rebuild_channel_sliced(channel, extra_goals_xyz, extra_goal_count, max_cells);
    }
    return -1;
}

void ASTRA_HORDE_CALL astra_horde_flow_sample_direction(
        void *handle,
        int32_t channel,
        float world_x,
        float world_z,
        float *out_dir_x,
        float *out_dir_z,
        int32_t *out_inside_grid) {
    float dx = 0.0f;
    float dz = 0.0f;
    bool inside = false;
    if (const auto *ctx = static_cast<const FlowFieldContext *>(handle)) {
        ctx->sample_direction(channel, world_x, world_z, dx, dz, inside);
    }
    if (out_dir_x != nullptr) *out_dir_x = dx;
    if (out_dir_z != nullptr) *out_dir_z = dz;
    if (out_inside_grid != nullptr) *out_inside_grid = inside ? 1 : 0;
}

int32_t ASTRA_HORDE_CALL astra_horde_flow_sample_integration(void *handle, int32_t channel, float world_x, float world_z) {
    const auto *ctx = static_cast<const FlowFieldContext *>(handle);
    if (ctx == nullptr || channel < 0 || channel >= static_cast<int32_t>(ctx->channels.size())) {
        return INTEGRATION_MAX;
    }
    const FlowChannelState &ch = ctx->channels[static_cast<size_t>(channel)];
    int32_t cx = 0;
    int32_t cz = 0;
    if (!ctx->world_to_cell(world_x, world_z, cx, cz)) {
        return INTEGRATION_MAX;
    }
    return ch.integration[static_cast<size_t>(cz) * ctx->width + cx];
}

int32_t ASTRA_HORDE_CALL astra_horde_flow_can_traverse(void *handle, float x0, float z0, float x1, float z1) {
    if (const auto *ctx = static_cast<const FlowFieldContext *>(handle)) {
        return ctx->can_traverse(x0, z0, x1, z1) ? 1 : 0;
    }
    return 0;
}

int32_t ASTRA_HORDE_CALL astra_horde_flow_get_info(void *handle, AstraHordeFlowInfo *out_info) {
    const auto *ctx = static_cast<const FlowFieldContext *>(handle);
    if (ctx == nullptr || out_info == nullptr) {
        return 0;
    }
    out_info->width = ctx->width;
    out_info->height = ctx->height;
    out_info->cell_size = ctx->cell_size;
    out_info->origin_x = ctx->origin_x;
    out_info->origin_z = ctx->origin_z;
    out_info->channel_count = static_cast<int32_t>(ctx->channels.size());
    out_info->impassable_count = ctx->impassable_count;
    out_info->reserved = 0;
    return 1;
}

int32_t ASTRA_HORDE_CALL astra_horde_flow_get_channel_info(void *handle, int32_t channel, AstraHordeChannelInfo *out_info) {
    const auto *ctx = static_cast<const FlowFieldContext *>(handle);
    if (ctx == nullptr || out_info == nullptr || channel < 0 || channel >= static_cast<int32_t>(ctx->channels.size())) {
        return 0;
    }
    const FlowChannelState &ch = ctx->channels[static_cast<size_t>(channel)];
    out_info->channel_index = ch.channel_index;
    out_info->has_goal = ch.has_goal ? 1 : 0;
    out_info->dirty = ch.dirty ? 1 : 0;
    out_info->reachable_cell_count = ch.reachable_count;
    out_info->goal_x = ch.goal_x;
    out_info->goal_y = ch.goal_y;
    out_info->goal_z = ch.goal_z;
    out_info->reserved = 0.0f;
    out_info->last_build_ms = ch.last_build_ms;
    return 1;
}

const uint8_t *ASTRA_HORDE_CALL astra_horde_flow_cost_ptr(void *handle, int32_t *out_cell_count) {
    const auto *ctx = static_cast<const FlowFieldContext *>(handle);
    if (ctx == nullptr) {
        if (out_cell_count) *out_cell_count = 0;
        return nullptr;
    }
    if (out_cell_count) *out_cell_count = static_cast<int32_t>(ctx->cost_field.size());
    return ctx->cost_field.data();
}

const int32_t *ASTRA_HORDE_CALL astra_horde_flow_integration_ptr(void *handle, int32_t channel, int32_t *out_cell_count) {
    const auto *ctx = static_cast<const FlowFieldContext *>(handle);
    if (ctx == nullptr || channel < 0 || channel >= static_cast<int32_t>(ctx->channels.size())) {
        if (out_cell_count) *out_cell_count = 0;
        return nullptr;
    }
    const auto &integ = ctx->channels[static_cast<size_t>(channel)].integration;
    if (out_cell_count) *out_cell_count = static_cast<int32_t>(integ.size());
    return integ.data();
}

const float *ASTRA_HORDE_CALL astra_horde_flow_vectors_ptr(void *handle, int32_t channel, int32_t *out_vec_count) {
    const auto *ctx = static_cast<const FlowFieldContext *>(handle);
    if (ctx == nullptr || channel < 0 || channel >= static_cast<int32_t>(ctx->channels.size())) {
        if (out_vec_count) *out_vec_count = 0;
        return nullptr;
    }
    const auto &vec = ctx->channels[static_cast<size_t>(channel)].flow_xy;
    if (out_vec_count) *out_vec_count = static_cast<int32_t>(vec.size() / 2);
    return vec.data();
}

void *ASTRA_HORDE_CALL astra_horde_spatial_create(float cell_size, int32_t capacity) {
    return new SpatialHashContext(cell_size, capacity);
}

void ASTRA_HORDE_CALL astra_horde_spatial_destroy(void *handle) {
    delete static_cast<SpatialHashContext *>(handle);
}

void ASTRA_HORDE_CALL astra_horde_spatial_configure(void *handle, float cell_size, int32_t capacity) {
    if (auto *ctx = static_cast<SpatialHashContext *>(handle)) {
        ctx->configure(cell_size, capacity);
    }
}

void ASTRA_HORDE_CALL astra_horde_spatial_clear(void *handle) {
    if (auto *ctx = static_cast<SpatialHashContext *>(handle)) {
        ctx->clear();
    }
}

int32_t ASTRA_HORDE_CALL astra_horde_spatial_insert(
        void *handle,
        int32_t entity_id,
        float pos_x,
        float pos_z,
        float vel_x,
        float vel_z,
        float radius,
        int32_t is_static_obstacle) {
    if (auto *ctx = static_cast<SpatialHashContext *>(handle)) {
        return ctx->insert(entity_id, pos_x, pos_z, vel_x, vel_z, radius, is_static_obstacle != 0) ? 1 : 0;
    }
    return 0;
}

int32_t ASTRA_HORDE_CALL astra_horde_spatial_get_count(void *handle) {
    if (const auto *ctx = static_cast<const SpatialHashContext *>(handle)) {
        return ctx->count;
    }
    return 0;
}

void ASTRA_HORDE_CALL astra_horde_spatial_query_separation(
        void *handle,
        int32_t self_entity_id,
        float self_x,
        float self_z,
        float sep_radius,
        int32_t max_neighbors,
        float *out_sep_x,
        float *out_sep_z,
        float *out_align_vx,
        float *out_align_vz,
        int32_t *out_neighbor_count) {
    float sx = 0.0f;
    float sz = 0.0f;
    float avx = 0.0f;
    float avz = 0.0f;
    int32_t cnt = 0;
    if (const auto *ctx = static_cast<const SpatialHashContext *>(handle)) {
        ctx->query_separation(self_entity_id, self_x, self_z, sep_radius, max_neighbors, sx, sz, avx, avz, cnt);
    }
    if (out_sep_x) *out_sep_x = sx;
    if (out_sep_z) *out_sep_z = sz;
    if (out_align_vx) *out_align_vx = avx;
    if (out_align_vz) *out_align_vz = avz;
    if (out_neighbor_count) *out_neighbor_count = cnt;
}

int32_t ASTRA_HORDE_CALL astra_horde_eval_agent_steer(
        void *flow_handle,
        void *spatial_handle,
        const AstraHordeAgentStepIn *in_agent,
        AstraHordeAgentStepOut *out_agent) {
    if (flow_handle == nullptr || in_agent == nullptr || out_agent == nullptr) {
        return 0;
    }
    eval_one_agent(
            static_cast<const FlowFieldContext *>(flow_handle),
            static_cast<const SpatialHashContext *>(spatial_handle),
            *in_agent,
            *out_agent);
    return out_agent->valid;
}

int32_t ASTRA_HORDE_CALL astra_horde_eval_agents_batch(
        void *flow_handle,
        void *spatial_handle,
        const AstraHordeAgentStepIn *in_agents,
        AstraHordeAgentStepOut *out_agents,
        int32_t count) {
    if (flow_handle == nullptr || in_agents == nullptr || out_agents == nullptr || count <= 0) {
        return 0;
    }
    const auto *flow = static_cast<const FlowFieldContext *>(flow_handle);
    const auto *spatial = static_cast<const SpatialHashContext *>(spatial_handle);
    int32_t valid_count = 0;
    for (int32_t i = 0; i < count; ++i) {
        eval_one_agent(flow, spatial, in_agents[i], out_agents[i]);
        if (out_agents[i].valid != 0) {
            valid_count++;
        }
    }
    return valid_count;
}
