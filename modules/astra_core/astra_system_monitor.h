#pragma once

#include "core/object/object.h"
#include "core/string/ustring.h"
#include "core/variant/dictionary.h"

#include <cstdint>

class AstraSystemMonitor : public Object {
	GDCLASS(AstraSystemMonitor, Object);

private:
	static AstraSystemMonitor *singleton;

	uint64_t last_sample_usec = 0;
	uint64_t min_interval_usec = 250000;

	// Cached CPU sampling state (Win32 FILETIME 64-bit)
	bool has_prev_cpu = false;
	uint64_t prev_sys_idle = 0;
	uint64_t prev_sys_kernel = 0;
	uint64_t prev_sys_user = 0;
	uint64_t prev_proc_kernel = 0;
	uint64_t prev_proc_user = 0;
	uint64_t prev_wall_usec = 0;

	// Cached native Windows handles (opaque pointers to keep windows.h out of header)
	void *dxgi_module = nullptr;
	void *dxgi_adapter3 = nullptr;
	uint64_t dxgi_adapter_luid = 0;
	bool dxgi_init_attempted = false;

	void *pdh_module = nullptr;
	void *pdh_query = nullptr;
	void *pdh_gpu_counter = nullptr;
	void *pdh_vram_adapter_counter = nullptr;
	void *pdh_vram_process_counter = nullptr;
	void *pdh_collect_fn = nullptr;
	void *pdh_get_array_fn = nullptr;
	void *pdh_close_fn = nullptr;
	bool pdh_init_attempted = false;
	bool pdh_primed = false;
	String dxgi_luid_token;

	// Cached telemetry values
	double cpu_percent = 0.0;
	double process_cpu_percent = 0.0;
	double gpu_percent = 0.0;
	double process_gpu_percent = 0.0;
	double ram_used_mb = 0.0;
	double ram_total_mb = 0.0;
	double process_ram_mb = 0.0;
	double vram_used_mb = 0.0;
	double process_vram_mb = 0.0;
	double vram_budget_mb = 0.0;
	double vram_total_mb = 0.0;
	double rd_vram_used_mb = 0.0;
	double rd_texture_mem_mb = 0.0;
	double rd_buffer_mem_mb = 0.0;
	double fps = 0.0;
	double cpu_frame_ms = 0.0;
	double gpu_frame_ms = 0.0;
	int64_t draw_calls = 0;
	int64_t primitives = 0;
	int32_t cpu_cores = 1;
	String cpu_name;
	String gpu_name;
	String gpu_vendor;

	void _ensure_platform_init();
	void _shutdown_platform();
	void _sample_platform_metrics(uint64_t p_now_usec);
	void _sample_engine_metrics();

protected:
	static void _bind_methods();

public:
	static AstraSystemMonitor *get_singleton() { return singleton; }

	AstraSystemMonitor();
	~AstraSystemMonitor();

	void set_sample_interval_ms(int32_t p_ms);
	int32_t get_sample_interval_ms() const;

	void sample(bool p_force = false);
	Dictionary get_snapshot();

	double get_cpu_percent() const { return cpu_percent; }
	double get_process_cpu_percent() const { return process_cpu_percent; }
	double get_gpu_percent() const { return gpu_percent; }
	double get_process_gpu_percent() const { return process_gpu_percent; }
	double get_ram_used_mb() const { return ram_used_mb; }
	double get_ram_total_mb() const { return ram_total_mb; }
	double get_process_ram_mb() const { return process_ram_mb; }
	double get_vram_used_mb() const { return vram_used_mb; }
	double get_process_vram_mb() const { return process_vram_mb; }
	double get_vram_budget_mb() const { return vram_budget_mb; }
	double get_vram_total_mb() const { return vram_total_mb; }
	double get_rd_vram_used_mb() const { return rd_vram_used_mb; }
	double get_fps() const { return fps; }
	double get_cpu_frame_ms() const { return cpu_frame_ms; }
	double get_gpu_frame_ms() const { return gpu_frame_ms; }
	int64_t get_draw_calls() const { return draw_calls; }
	String get_cpu_name() const { return cpu_name; }
	String get_gpu_name() const { return gpu_name; }
};
