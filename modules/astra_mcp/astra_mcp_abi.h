#pragma once

#include <stdint.h>

#ifdef __cplusplus
#define ASTRA_MCP_EXTERN extern "C"
#else
#define ASTRA_MCP_EXTERN extern
#endif

#if defined(_WIN32)
#define ASTRA_MCP_API ASTRA_MCP_EXTERN __declspec(dllexport)
#define ASTRA_MCP_CALL __cdecl
#else
#define ASTRA_MCP_API ASTRA_MCP_EXTERN __attribute__((visibility("default")))
#define ASTRA_MCP_CALL
#endif

typedef enum AstraMcpNativeResult {
    ASTRA_MCP_OK = 0,
    ASTRA_MCP_WRONG_THREAD = 1,
    ASTRA_MCP_INVALID_ARGUMENT = 2,
    ASTRA_MCP_INVALID_OBJECT = 3,
    ASTRA_MCP_BUFFER_TOO_SMALL = 4,
    ASTRA_MCP_UNAVAILABLE = 5,
    ASTRA_MCP_ENCODE_FAILED = 6
} AstraMcpNativeResult;

// Exact size: 120 bytes. Caller sets struct_size = sizeof(AstraMcpTelemetrySnapshot).
typedef struct AstraMcpTelemetrySnapshot {
    uint32_t struct_size;
    uint32_t reserved;
    double fps;
    uint64_t process_frames;
    uint64_t physics_frames;
    uint64_t object_count;
    uint64_t node_count;
    uint64_t orphan_node_count;
    uint64_t static_mem_bytes;
    uint64_t static_mem_max_bytes;
    uint64_t draw_calls_in_frame;
    uint64_t primitives_in_frame;
    uint64_t objects_in_frame;
    uint64_t video_mem_bytes;
    uint64_t texture_mem_bytes;
    uint64_t buffer_mem_bytes;
} AstraMcpTelemetrySnapshot;

// Exact size: 72 bytes.
typedef struct AstraMcpClassHistogramEntry {
    char class_name[64];
    uint32_t instance_count;
    uint32_t orphan_count;
} AstraMcpClassHistogramEntry;

// Exact size: 24 bytes. format: 0 = PNG, 1 = WebP.
typedef struct AstraMcpViewportCaptureInfo {
    int32_t width;
    int32_t height;
    uint32_t byte_length;
    uint32_t format;
    uint64_t reserved;
} AstraMcpViewportCaptureInfo;

ASTRA_MCP_API uint32_t ASTRA_MCP_CALL astra_mcp_abi_version(void);

ASTRA_MCP_API int32_t ASTRA_MCP_CALL astra_mcp_get_telemetry(
        AstraMcpTelemetrySnapshot *out_snapshot);

ASTRA_MCP_API int32_t ASTRA_MCP_CALL astra_mcp_get_class_histogram(
        AstraMcpClassHistogramEntry *out_entries,
        int32_t max_entries,
        int32_t *out_written_count,
        uint64_t *out_total_objects);

ASTRA_MCP_API int32_t ASTRA_MCP_CALL astra_mcp_capture_viewport(
        uint64_t viewport_instance_id,
        uint32_t format,
        float webp_quality,
        uint8_t *out_buffer,
        uint32_t buffer_capacity,
        AstraMcpViewportCaptureInfo *out_info);

ASTRA_MCP_API int32_t ASTRA_MCP_CALL astra_mcp_get_node_subtree_stats(
        uint64_t root_node_instance_id,
        uint32_t *out_total_nodes,
        uint32_t *out_max_depth,
        uint32_t *out_hidden_nodes);
