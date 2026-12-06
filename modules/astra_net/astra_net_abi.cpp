#include "astra_net_abi.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace {

struct SimPacket {
	double deliver_ms = 0.0;
	uint8_t channel = 0;
	std::vector<uint8_t> data;
};

struct NetSimState {
	uint32_t rng = 0x12345678u;
	float latency_ms = 0.0f;
	float jitter_ms = 0.0f;
	float loss_pct = 0.0f;
	std::vector<SimPacket> queue;

	uint32_t next_u32() {
		uint32_t x = rng;
		x ^= x << 13;
		x ^= x >> 17;
		x ^= x << 5;
		rng = x ? x : 0x9E3779B9u;
		return rng;
	}

	float next_01() {
		return static_cast<float>(next_u32() & 0x00FFFFFFu) / static_cast<float>(0x01000000u);
	}
};

std::mutex g_sim_mutex;
std::unordered_map<int64_t, NetSimState> g_sims;
int64_t g_next_sim_id = 1;

} // namespace

int32_t astra_net_abi_version(void) {
	return 1;
}

int32_t astra_net_delta_encode(
		const uint8_t *p_baseline,
		const uint8_t *p_current,
		int32_t p_len,
		uint8_t *p_out,
		int32_t p_out_cap) {
	if (!p_current || !p_out || p_len < 0 || p_out_cap < 0) {
		return -1;
	}
	int32_t in_pos = 0;
	int32_t out_pos = 0;
	while (in_pos < p_len) {
		uint8_t xr = p_baseline ? static_cast<uint8_t>(p_current[in_pos] ^ p_baseline[in_pos]) : p_current[in_pos];
		if (xr == 0) {
			int32_t run = 1;
			while (in_pos + run < p_len && run < 128) {
				uint8_t next_xr = p_baseline ? static_cast<uint8_t>(p_current[in_pos + run] ^ p_baseline[in_pos + run]) : p_current[in_pos + run];
				if (next_xr != 0) {
					break;
				}
				run++;
			}
			if (out_pos + 1 > p_out_cap) {
				return -1;
			}
			p_out[out_pos++] = static_cast<uint8_t>(run - 1);
			in_pos += run;
		} else {
			int32_t lit = 1;
			while (in_pos + lit < p_len && lit < 128) {
				uint8_t next_xr = p_baseline ? static_cast<uint8_t>(p_current[in_pos + lit] ^ p_baseline[in_pos + lit]) : p_current[in_pos + lit];
				if (next_xr == 0) {
					// Only break literal run if at least 2 consecutive zeros follow.
					if (in_pos + lit + 1 < p_len) {
						uint8_t z2 = p_baseline ? static_cast<uint8_t>(p_current[in_pos + lit + 1] ^ p_baseline[in_pos + lit + 1]) : p_current[in_pos + lit + 1];
						if (z2 == 0) {
							break;
						}
					} else {
						break;
					}
				}
				lit++;
			}
			if (out_pos + 1 + lit > p_out_cap) {
				return -1;
			}
			p_out[out_pos++] = static_cast<uint8_t>(128 + (lit - 1));
			for (int32_t k = 0; k < lit; ++k) {
				p_out[out_pos++] = p_baseline ? static_cast<uint8_t>(p_current[in_pos + k] ^ p_baseline[in_pos + k]) : p_current[in_pos + k];
			}
			in_pos += lit;
		}
	}
	return out_pos;
}

int32_t astra_net_delta_decode(
		const uint8_t *p_baseline,
		int32_t p_baseline_len,
		const uint8_t *p_delta,
		int32_t p_delta_len,
		uint8_t *p_out,
		int32_t p_out_cap) {
	if (!p_delta || !p_out || p_delta_len < 0 || p_out_cap < 0) {
		return -1;
	}
	int32_t d_pos = 0;
	int32_t out_pos = 0;
	while (d_pos < p_delta_len) {
		uint8_t tag = p_delta[d_pos++];
		if (tag < 128) {
			int32_t run = static_cast<int32_t>(tag) + 1;
			if (out_pos + run > p_out_cap) {
				return -1;
			}
			for (int32_t k = 0; k < run; ++k) {
				uint8_t b = (p_baseline && (out_pos + k) < p_baseline_len) ? p_baseline[out_pos + k] : 0;
				p_out[out_pos + k] = b;
			}
			out_pos += run;
		} else {
			int32_t lit = static_cast<int32_t>(tag - 128) + 1;
			if (d_pos + lit > p_delta_len || out_pos + lit > p_out_cap) {
				return -1;
			}
			for (int32_t k = 0; k < lit; ++k) {
				uint8_t b = (p_baseline && (out_pos + k) < p_baseline_len) ? p_baseline[out_pos + k] : 0;
				p_out[out_pos + k] = static_cast<uint8_t>(b ^ p_delta[d_pos + k]);
			}
			d_pos += lit;
			out_pos += lit;
		}
	}
	return out_pos;
}

uint32_t astra_net_quantize_quat(float x, float y, float z, float w) {
	float len = std::sqrt(x * x + y * y + z * z + w * w);
	if (len > 1e-6f) {
		float inv = 1.0f / len;
		x *= inv;
		y *= inv;
		z *= inv;
		w *= inv;
	} else {
		x = 0.0f;
		y = 0.0f;
		z = 0.0f;
		w = 1.0f;
	}

	float c[4] = { x, y, z, w };
	uint32_t max_idx = 0;
	float max_abs = std::fabs(c[0]);
	for (uint32_t i = 1; i < 4; ++i) {
		float a = std::fabs(c[i]);
		if (a > max_abs) {
			max_abs = a;
			max_idx = i;
		}
	}
	float sign = c[max_idx] < 0.0f ? -1.0f : 1.0f;
	constexpr float kInvSqrt2 = 0.70710678f;

	uint32_t packed = (max_idx & 0x3u) << 30;
	int shift = 20;
	for (uint32_t i = 0; i < 4; ++i) {
		if (i == max_idx) {
			continue;
		}
		float v = std::clamp((c[i] * sign) / kInvSqrt2, -1.0f, 1.0f);
		uint32_t q = static_cast<uint32_t>(std::lround((v * 0.5f + 0.5f) * 1023.0f)) & 0x3FFu;
		packed |= (q << shift);
		shift -= 10;
	}
	return packed;
}

void astra_net_dequantize_quat(uint32_t p_packed, float *p_x, float *p_y, float *p_z, float *p_w) {
	uint32_t max_idx = (p_packed >> 30) & 0x3u;
	constexpr float kInvSqrt2 = 0.70710678f;
	float c[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
	float sum_sq = 0.0f;
	int shift = 20;
	for (uint32_t i = 0; i < 4; ++i) {
		if (i == max_idx) {
			continue;
		}
		uint32_t q = (p_packed >> shift) & 0x3FFu;
		float v = (static_cast<float>(q) / 1023.0f * 2.0f - 1.0f) * kInvSqrt2;
		c[i] = v;
		sum_sq += v * v;
		shift -= 10;
	}
	c[max_idx] = std::sqrt(std::max(0.0f, 1.0f - sum_sq));
	if (p_x) *p_x = c[0];
	if (p_y) *p_y = c[1];
	if (p_z) *p_z = c[2];
	if (p_w) *p_w = c[3];
}

int64_t astra_net_sim_create(uint32_t p_seed) {
	std::lock_guard<std::mutex> lock(g_sim_mutex);
	int64_t id = g_next_sim_id++;
	NetSimState st;
	st.rng = p_seed ? p_seed : 0xCAFEBABEu;
	g_sims.emplace(id, std::move(st));
	return id;
}

void astra_net_sim_destroy(int64_t p_sim_id) {
	std::lock_guard<std::mutex> lock(g_sim_mutex);
	g_sims.erase(p_sim_id);
}

void astra_net_sim_configure(int64_t p_sim_id, float p_latency_ms, float p_jitter_ms, float p_loss_pct) {
	std::lock_guard<std::mutex> lock(g_sim_mutex);
	auto it = g_sims.find(p_sim_id);
	if (it == g_sims.end()) return;
	it->second.latency_ms = std::max(0.0f, p_latency_ms);
	it->second.jitter_ms = std::max(0.0f, p_jitter_ms);
	it->second.loss_pct = std::clamp(p_loss_pct, 0.0f, 100.0f);
}

int32_t astra_net_sim_enqueue(int64_t p_sim_id, double p_now_ms, uint8_t p_channel, const uint8_t *p_data, int32_t p_len) {
	if (!p_data || p_len <= 0) return -1;
	std::lock_guard<std::mutex> lock(g_sim_mutex);
	auto it = g_sims.find(p_sim_id);
	if (it == g_sims.end()) return -1;

	NetSimState &st = it->second;
	if (st.loss_pct > 0.0f && (st.next_01() * 100.0f) < st.loss_pct) {
		return 0; // Simulated packet drop
	}
	float jitter = st.jitter_ms > 0.0f ? (st.next_01() * 2.0f - 1.0f) * st.jitter_ms : 0.0f;
	double deliver = p_now_ms + std::max(0.0, static_cast<double>(st.latency_ms + jitter));

	SimPacket pkt;
	pkt.deliver_ms = deliver;
	pkt.channel = p_channel;
	pkt.data.assign(p_data, p_data + p_len);
	st.queue.push_back(std::move(pkt));
	return 1;
}

int32_t astra_net_sim_poll(int64_t p_sim_id, double p_now_ms, uint8_t *p_out_channel, uint8_t *p_out_data, int32_t p_out_cap) {
	if (!p_out_data || p_out_cap <= 0) return -1;
	std::lock_guard<std::mutex> lock(g_sim_mutex);
	auto it = g_sims.find(p_sim_id);
	if (it == g_sims.end()) return -1;

	NetSimState &st = it->second;
	int best_idx = -1;
	double best_time = p_now_ms;
	for (int i = 0; i < static_cast<int>(st.queue.size()); ++i) {
		if (st.queue[i].deliver_ms <= best_time) {
			best_time = st.queue[i].deliver_ms;
			best_idx = i;
		}
	}
	if (best_idx < 0) return 0;

	SimPacket pkt = std::move(st.queue[best_idx]);
	st.queue.erase(st.queue.begin() + best_idx);
	int32_t copy_len = static_cast<int32_t>(pkt.data.size());
	if (copy_len > p_out_cap) return -1;

	if (p_out_channel) *p_out_channel = pkt.channel;
	std::memcpy(p_out_data, pkt.data.data(), copy_len);
	return copy_len;
}

int32_t astra_net_check_version(const char *p_client_version, const char *p_server_version) {
	if (!p_client_version || !p_server_version || p_client_version[0] == '\0' || p_server_version[0] == '\0') {
		return 0;
	}
	return std::strcmp(p_client_version, p_server_version) == 0 ? 1 : 0;
}
