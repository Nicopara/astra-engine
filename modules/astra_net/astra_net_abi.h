#pragma once

#include <stdint.h>

#if defined(_WIN32)
#define ASTRA_NET_API __declspec(dllexport)
#else
#define ASTRA_NET_API __attribute__((visibility("default")))
#endif

extern "C" {

ASTRA_NET_API int32_t astra_net_abi_version(void);

// XOR-RLE delta compression for equal-length ECS snapshot buffers.
// Returns encoded byte length, or -1 on invalid arguments / buffer overflow.
ASTRA_NET_API int32_t astra_net_delta_encode(
		const uint8_t *p_baseline,
		const uint8_t *p_current,
		int32_t p_len,
		uint8_t *p_out,
		int32_t p_out_cap);

ASTRA_NET_API int32_t astra_net_delta_decode(
		const uint8_t *p_baseline,
		int32_t p_baseline_len,
		const uint8_t *p_delta,
		int32_t p_delta_len,
		uint8_t *p_out,
		int32_t p_out_cap);

// Smallest-three 32-bit unit quaternion packing (2-bit max index + 3x10-bit signed).
ASTRA_NET_API uint32_t astra_net_quantize_quat(float x, float y, float z, float w);
ASTRA_NET_API void astra_net_dequantize_quat(uint32_t p_packed, float *p_x, float *p_y, float *p_z, float *p_w);

// Deterministic C++ network simulator (artificial latency, jitter, packet loss %).
ASTRA_NET_API int64_t astra_net_sim_create(uint32_t p_seed);
ASTRA_NET_API void astra_net_sim_destroy(int64_t p_sim_id);
ASTRA_NET_API void astra_net_sim_configure(int64_t p_sim_id, float p_latency_ms, float p_jitter_ms, float p_loss_pct);
ASTRA_NET_API int32_t astra_net_sim_enqueue(int64_t p_sim_id, double p_now_ms, uint8_t p_channel, const uint8_t *p_data, int32_t p_len);
ASTRA_NET_API int32_t astra_net_sim_poll(int64_t p_sim_id, double p_now_ms, uint8_t *p_out_channel, uint8_t *p_out_data, int32_t p_out_cap);

// Optional ClientVersion / ServerVersion compatibility check (returns 1 if non-empty and equal, 0 otherwise).
ASTRA_NET_API int32_t astra_net_check_version(const char *p_client_version, const char *p_server_version);

} // extern "C"
