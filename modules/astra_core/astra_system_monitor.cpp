#include "astra_system_monitor.h"

#include "core/config/engine.h"
#include "core/object/class_db.h"
#include "core/os/os.h"
#include "main/performance.h"
#include "servers/rendering/rendering_device.h"
#include "servers/rendering/rendering_server.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <vector>

#ifdef WINDOWS_ENABLED
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <dxgi1_4.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <psapi.h>

namespace {

inline uint64_t filetime_to_u64(const FILETIME &ft) {
	return (static_cast<uint64_t>(ft.dwHighDateTime) << 32) | static_cast<uint64_t>(ft.dwLowDateTime);
}

typedef HRESULT(WINAPI *PFN_CreateDXGIFactory1)(REFIID riid, void **ppFactory);
typedef PDH_STATUS(WINAPI *PFN_PdhOpenQueryW)(LPCWSTR szDataSource, DWORD_PTR dwUserData, PDH_HQUERY *phQuery);
typedef PDH_STATUS(WINAPI *PFN_PdhAddEnglishCounterW)(PDH_HQUERY hQuery, LPCWSTR szFullCounterPath, DWORD_PTR dwUserData, PDH_HCOUNTER *phCounter);
typedef PDH_STATUS(WINAPI *PFN_PdhCollectQueryData)(PDH_HQUERY hQuery);
typedef PDH_STATUS(WINAPI *PFN_PdhGetFormattedCounterArrayW)(PDH_HCOUNTER hCounter, DWORD dwFormat, LPDWORD lpdwBufferSize, LPDWORD lpdwItemCount, PPDH_FMT_COUNTERVALUE_ITEM_W ItemBuffer);
typedef PDH_STATUS(WINAPI *PFN_PdhCloseQuery)(PDH_HQUERY hQuery);

} // namespace
#endif // WINDOWS_ENABLED

AstraSystemMonitor *AstraSystemMonitor::singleton = nullptr;

AstraSystemMonitor::AstraSystemMonitor() {
	singleton = this;
	if (OS::get_singleton()) {
		cpu_cores = std::max(1, OS::get_singleton()->get_processor_count());
		cpu_name = OS::get_singleton()->get_processor_name();
	}
}

AstraSystemMonitor::~AstraSystemMonitor() {
	_shutdown_platform();
	if (singleton == this) {
		singleton = nullptr;
	}
}

void AstraSystemMonitor::_bind_methods() {
	ClassDB::bind_method(D_METHOD("set_sample_interval_ms", "ms"), &AstraSystemMonitor::set_sample_interval_ms);
	ClassDB::bind_method(D_METHOD("get_sample_interval_ms"), &AstraSystemMonitor::get_sample_interval_ms);
	ClassDB::bind_method(D_METHOD("sample", "force"), &AstraSystemMonitor::sample, DEFVAL(false));
	ClassDB::bind_method(D_METHOD("get_snapshot"), &AstraSystemMonitor::get_snapshot);

	ClassDB::bind_method(D_METHOD("get_cpu_percent"), &AstraSystemMonitor::get_cpu_percent);
	ClassDB::bind_method(D_METHOD("get_process_cpu_percent"), &AstraSystemMonitor::get_process_cpu_percent);
	ClassDB::bind_method(D_METHOD("get_gpu_percent"), &AstraSystemMonitor::get_gpu_percent);
	ClassDB::bind_method(D_METHOD("get_process_gpu_percent"), &AstraSystemMonitor::get_process_gpu_percent);
	ClassDB::bind_method(D_METHOD("get_ram_used_mb"), &AstraSystemMonitor::get_ram_used_mb);
	ClassDB::bind_method(D_METHOD("get_ram_total_mb"), &AstraSystemMonitor::get_ram_total_mb);
	ClassDB::bind_method(D_METHOD("get_process_ram_mb"), &AstraSystemMonitor::get_process_ram_mb);
	ClassDB::bind_method(D_METHOD("get_vram_used_mb"), &AstraSystemMonitor::get_vram_used_mb);
	ClassDB::bind_method(D_METHOD("get_process_vram_mb"), &AstraSystemMonitor::get_process_vram_mb);
	ClassDB::bind_method(D_METHOD("get_vram_budget_mb"), &AstraSystemMonitor::get_vram_budget_mb);
	ClassDB::bind_method(D_METHOD("get_vram_total_mb"), &AstraSystemMonitor::get_vram_total_mb);
	ClassDB::bind_method(D_METHOD("get_rd_vram_used_mb"), &AstraSystemMonitor::get_rd_vram_used_mb);
	ClassDB::bind_method(D_METHOD("get_fps"), &AstraSystemMonitor::get_fps);
	ClassDB::bind_method(D_METHOD("get_cpu_frame_ms"), &AstraSystemMonitor::get_cpu_frame_ms);
	ClassDB::bind_method(D_METHOD("get_gpu_frame_ms"), &AstraSystemMonitor::get_gpu_frame_ms);
	ClassDB::bind_method(D_METHOD("get_draw_calls"), &AstraSystemMonitor::get_draw_calls);
	ClassDB::bind_method(D_METHOD("get_cpu_name"), &AstraSystemMonitor::get_cpu_name);
	ClassDB::bind_method(D_METHOD("get_gpu_name"), &AstraSystemMonitor::get_gpu_name);
}

void AstraSystemMonitor::set_sample_interval_ms(int32_t p_ms) {
	int32_t clamped = CLAMP(p_ms, 50, 5000);
	min_interval_usec = static_cast<uint64_t>(clamped) * 1000ULL;
}

int32_t AstraSystemMonitor::get_sample_interval_ms() const {
	return static_cast<int32_t>(min_interval_usec / 1000ULL);
}

void AstraSystemMonitor::_ensure_platform_init() {
#ifdef WINDOWS_ENABLED
	if (!dxgi_init_attempted) {
		dxgi_init_attempted = true;
		HMODULE mod = LoadLibraryW(L"dxgi.dll");
		dxgi_module = mod;
		if (mod) {
			PFN_CreateDXGIFactory1 create_factory = reinterpret_cast<PFN_CreateDXGIFactory1>(reinterpret_cast<void *>(GetProcAddress(mod, "CreateDXGIFactory1")));
			if (create_factory) {
				IDXGIFactory4 *factory = nullptr;
				if (SUCCEEDED(create_factory(__uuidof(IDXGIFactory4), reinterpret_cast<void **>(&factory))) && factory) {
					String target_name = gpu_name.to_lower();
					IDXGIAdapter1 *best_adapter = nullptr;
					SIZE_T best_vram = 0;
					for (UINT i = 0;; ++i) {
						IDXGIAdapter1 *cand = nullptr;
						if (factory->EnumAdapters1(i, &cand) == DXGI_ERROR_NOT_FOUND) {
							break;
						}
						DXGI_ADAPTER_DESC1 desc{};
						if (SUCCEEDED(cand->GetDesc1(&desc))) {
							if ((desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) == 0) {
								String cand_name = String(desc.Description).to_lower();
								if (!target_name.is_empty() && (cand_name == target_name || cand_name.contains(target_name) || target_name.contains(cand_name))) {
									if (best_adapter) {
										best_adapter->Release();
									}
									best_adapter = cand;
									best_vram = desc.DedicatedVideoMemory;
									dxgi_adapter_luid = (static_cast<uint64_t>(static_cast<uint32_t>(desc.AdapterLuid.HighPart)) << 32) | static_cast<uint32_t>(desc.AdapterLuid.LowPart);
									break;
								}
								if (desc.DedicatedVideoMemory > best_vram || best_adapter == nullptr) {
									if (best_adapter) {
										best_adapter->Release();
									}
									best_adapter = cand;
									best_vram = desc.DedicatedVideoMemory;
									dxgi_adapter_luid = (static_cast<uint64_t>(static_cast<uint32_t>(desc.AdapterLuid.HighPart)) << 32) | static_cast<uint32_t>(desc.AdapterLuid.LowPart);
									continue;
								}
							}
						}
						cand->Release();
					}
					if (best_adapter) {
						DXGI_ADAPTER_DESC1 best_desc{};
						if (SUCCEEDED(best_adapter->GetDesc1(&best_desc))) {
							char luid_buf[48] = {};
							snprintf(luid_buf, sizeof(luid_buf), "luid_0x%08x_0x%08x",
									static_cast<uint32_t>(best_desc.AdapterLuid.HighPart),
									static_cast<uint32_t>(best_desc.AdapterLuid.LowPart));
							dxgi_luid_token = String(luid_buf).to_lower();
						}
						IDXGIAdapter3 *adapter3 = nullptr;
						if (SUCCEEDED(best_adapter->QueryInterface(__uuidof(IDXGIAdapter3), reinterpret_cast<void **>(&adapter3))) && adapter3) {
							dxgi_adapter3 = adapter3;
							vram_total_mb = static_cast<double>(best_vram) / (1024.0 * 1024.0);
						}
						best_adapter->Release();
					}
					factory->Release();
				}
			}
		}
	}

	if (!pdh_init_attempted) {
		pdh_init_attempted = true;
		HMODULE mod = LoadLibraryW(L"pdh.dll");
		pdh_module = mod;
		if (mod) {
			PFN_PdhOpenQueryW open_fn = reinterpret_cast<PFN_PdhOpenQueryW>(reinterpret_cast<void *>(GetProcAddress(mod, "PdhOpenQueryW")));
			PFN_PdhAddEnglishCounterW add_fn = reinterpret_cast<PFN_PdhAddEnglishCounterW>(reinterpret_cast<void *>(GetProcAddress(mod, "PdhAddEnglishCounterW")));
			PFN_PdhCollectQueryData collect_fn = reinterpret_cast<PFN_PdhCollectQueryData>(reinterpret_cast<void *>(GetProcAddress(mod, "PdhCollectQueryData")));
			PFN_PdhGetFormattedCounterArrayW get_array_fn = reinterpret_cast<PFN_PdhGetFormattedCounterArrayW>(reinterpret_cast<void *>(GetProcAddress(mod, "PdhGetFormattedCounterArrayW")));
			PFN_PdhCloseQuery close_fn = reinterpret_cast<PFN_PdhCloseQuery>(reinterpret_cast<void *>(GetProcAddress(mod, "PdhCloseQuery")));
			if (open_fn && add_fn && collect_fn && get_array_fn && close_fn) {
				PDH_HQUERY query = nullptr;
				if (open_fn(nullptr, 0, &query) == ERROR_SUCCESS && query) {
					PDH_HCOUNTER gpu_counter = nullptr;
					if (add_fn(query, L"\\GPU Engine(*)\\Utilization Percentage", 0, &gpu_counter) == ERROR_SUCCESS) {
						pdh_gpu_counter = gpu_counter;
					}
					PDH_HCOUNTER vram_adapter_counter = nullptr;
					if (add_fn(query, L"\\GPU Adapter Memory(*)\\Dedicated Usage", 0, &vram_adapter_counter) == ERROR_SUCCESS) {
						pdh_vram_adapter_counter = vram_adapter_counter;
					}
					PDH_HCOUNTER vram_proc_counter = nullptr;
					if (add_fn(query, L"\\GPU Process Memory(*)\\Local Usage", 0, &vram_proc_counter) == ERROR_SUCCESS) {
						pdh_vram_process_counter = vram_proc_counter;
					}
					if (pdh_gpu_counter || pdh_vram_adapter_counter || pdh_vram_process_counter) {
						pdh_query = query;
						pdh_collect_fn = reinterpret_cast<void *>(collect_fn);
						pdh_get_array_fn = reinterpret_cast<void *>(get_array_fn);
						pdh_close_fn = reinterpret_cast<void *>(close_fn);
						if (collect_fn(query) == ERROR_SUCCESS) {
							pdh_primed = true;
						}
					} else {
						close_fn(query);
					}
				}
			}
		}
	}
#endif
}

void AstraSystemMonitor::_shutdown_platform() {
#ifdef WINDOWS_ENABLED
	if (pdh_query && pdh_close_fn) {
		reinterpret_cast<PFN_PdhCloseQuery>(pdh_close_fn)(static_cast<PDH_HQUERY>(pdh_query));
	}
	pdh_query = nullptr;
	pdh_gpu_counter = nullptr;
	pdh_vram_adapter_counter = nullptr;
	pdh_vram_process_counter = nullptr;
	pdh_collect_fn = nullptr;
	pdh_get_array_fn = nullptr;
	pdh_close_fn = nullptr;
	if (pdh_module) {
		FreeLibrary(static_cast<HMODULE>(pdh_module));
		pdh_module = nullptr;
	}

	if (dxgi_adapter3) {
		static_cast<IDXGIAdapter3 *>(dxgi_adapter3)->Release();
		dxgi_adapter3 = nullptr;
	}
	if (dxgi_module) {
		FreeLibrary(static_cast<HMODULE>(dxgi_module));
		dxgi_module = nullptr;
	}
#endif
}

void AstraSystemMonitor::_sample_engine_metrics() {
	if (Engine::get_singleton()) {
		fps = Engine::get_singleton()->get_frames_per_second();
	}
	if (RenderingServer::get_singleton()) {
		if (gpu_name.is_empty()) {
			gpu_name = RenderingServer::get_singleton()->get_video_adapter_name();
			gpu_vendor = RenderingServer::get_singleton()->get_video_adapter_vendor();
		}
	}
	if (Performance *perf = Performance::get_singleton()) {
		cpu_frame_ms = perf->get_monitor(Performance::TIME_PROCESS) * 1000.0;
		draw_calls = static_cast<int64_t>(perf->get_monitor(Performance::RENDER_TOTAL_DRAW_CALLS_IN_FRAME));
		primitives = static_cast<int64_t>(perf->get_monitor(Performance::RENDER_TOTAL_PRIMITIVES_IN_FRAME));
		rd_vram_used_mb = perf->get_monitor(Performance::RENDER_VIDEO_MEM_USED) / (1024.0 * 1024.0);
		rd_texture_mem_mb = perf->get_monitor(Performance::RENDER_TEXTURE_MEM_USED) / (1024.0 * 1024.0);
		rd_buffer_mem_mb = perf->get_monitor(Performance::RENDER_BUFFER_MEM_USED) / (1024.0 * 1024.0);
	}
	if (RenderingDevice *rd = RenderingDevice::get_singleton()) {
		uint32_t ts_count = rd->get_captured_timestamps_count();
		if (ts_count >= 2) {
			uint64_t start_ns = rd->get_captured_timestamp_gpu_time(0);
			uint64_t end_ns = rd->get_captured_timestamp_gpu_time(ts_count - 1);
			if (end_ns >= start_ns) {
				gpu_frame_ms = static_cast<double>(end_ns - start_ns) / 1000000.0;
			}
		} else if (fps > 0.0) {
			gpu_frame_ms = 0.0;
		}
	}
}

void AstraSystemMonitor::_sample_platform_metrics(uint64_t p_now_usec) {
#ifdef WINDOWS_ENABLED
	// 1. CPU Utilization (System + Process)
	FILETIME sys_idle_ft{}, sys_kernel_ft{}, sys_user_ft{};
	FILETIME proc_create_ft{}, proc_exit_ft{}, proc_kernel_ft{}, proc_user_ft{};
	if (GetSystemTimes(&sys_idle_ft, &sys_kernel_ft, &sys_user_ft) &&
			GetProcessTimes(GetCurrentProcess(), &proc_create_ft, &proc_exit_ft, &proc_kernel_ft, &proc_user_ft)) {
		uint64_t sys_idle = filetime_to_u64(sys_idle_ft);
		uint64_t sys_kernel = filetime_to_u64(sys_kernel_ft);
		uint64_t sys_user = filetime_to_u64(sys_user_ft);
		uint64_t proc_kernel = filetime_to_u64(proc_kernel_ft);
		uint64_t proc_user = filetime_to_u64(proc_user_ft);

		if (has_prev_cpu && p_now_usec > prev_wall_usec) {
			uint64_t d_idle = sys_idle >= prev_sys_idle ? (sys_idle - prev_sys_idle) : 0;
			uint64_t d_kernel = sys_kernel >= prev_sys_kernel ? (sys_kernel - prev_sys_kernel) : 0;
			uint64_t d_user = sys_user >= prev_sys_user ? (sys_user - prev_sys_user) : 0;
			uint64_t d_total = d_kernel + d_user;
			if (d_total > 0) {
				uint64_t busy = d_total > d_idle ? (d_total - d_idle) : 0;
				cpu_percent = std::clamp((static_cast<double>(busy) / static_cast<double>(d_total)) * 100.0, 0.0, 100.0);
			}

			uint64_t d_proc = (proc_kernel >= prev_proc_kernel ? (proc_kernel - prev_proc_kernel) : 0) +
					(proc_user >= prev_proc_user ? (proc_user - prev_proc_user) : 0);
			uint64_t wall_100ns = (p_now_usec - prev_wall_usec) * 10ULL;
			if (wall_100ns > 0) {
				double proc_pct = (static_cast<double>(d_proc) / (static_cast<double>(wall_100ns) * static_cast<double>(cpu_cores))) * 100.0;
				process_cpu_percent = std::clamp(proc_pct, 0.0, 100.0);
			}
		}

		prev_sys_idle = sys_idle;
		prev_sys_kernel = sys_kernel;
		prev_sys_user = sys_user;
		prev_proc_kernel = proc_kernel;
		prev_proc_user = proc_user;
		prev_wall_usec = p_now_usec;
		has_prev_cpu = true;
	}

	// 2. Physical RAM & Process Working Set
	MEMORYSTATUSEX mem_status{};
	mem_status.dwLength = sizeof(mem_status);
	if (GlobalMemoryStatusEx(&mem_status)) {
		ram_total_mb = static_cast<double>(mem_status.ullTotalPhys) / (1024.0 * 1024.0);
		uint64_t used_bytes = mem_status.ullTotalPhys >= mem_status.ullAvailPhys ? (mem_status.ullTotalPhys - mem_status.ullAvailPhys) : 0;
		ram_used_mb = static_cast<double>(used_bytes) / (1024.0 * 1024.0);
	}
	PROCESS_MEMORY_COUNTERS_EX pmc{};
	pmc.cb = sizeof(pmc);
	if (GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&pmc), sizeof(pmc))) {
		process_ram_mb = static_cast<double>(pmc.WorkingSetSize) / (1024.0 * 1024.0);
	}

	// 3. DXGI Local VRAM Usage & Budget
	double dxgi_vram_used_mb = 0.0;
	if (dxgi_adapter3) {
		DXGI_QUERY_VIDEO_MEMORY_INFO vmi{};
		if (SUCCEEDED(static_cast<IDXGIAdapter3 *>(dxgi_adapter3)->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &vmi))) {
			dxgi_vram_used_mb = static_cast<double>(vmi.CurrentUsage) / (1024.0 * 1024.0);
			vram_budget_mb = static_cast<double>(vmi.Budget) / (1024.0 * 1024.0);
		}
	}

	// 4. PDH GPU Engine Utilization % & Adapter/Process Dedicated VRAM (LUID + PID filtered)
	double pdh_sys_vram_mb = 0.0;
	double pdh_proc_vram_mb = 0.0;
	const String pid_token = "pid_" + itos(static_cast<int64_t>(GetCurrentProcessId())) + "_";
	if (pdh_query && pdh_collect_fn && pdh_get_array_fn) {
		PFN_PdhCollectQueryData collect_fn = reinterpret_cast<PFN_PdhCollectQueryData>(pdh_collect_fn);
		PFN_PdhGetFormattedCounterArrayW get_array_fn = reinterpret_cast<PFN_PdhGetFormattedCounterArrayW>(pdh_get_array_fn);
		if (collect_fn(static_cast<PDH_HQUERY>(pdh_query)) == ERROR_SUCCESS) {
			if (!pdh_primed) {
				pdh_primed = true;
			} else if (pdh_gpu_counter) {
				DWORD buf_size = 0;
				DWORD item_count = 0;
				PDH_STATUS st = get_array_fn(static_cast<PDH_HCOUNTER>(pdh_gpu_counter), PDH_FMT_DOUBLE, &buf_size, &item_count, nullptr);
				if (st == static_cast<PDH_STATUS>(PDH_MORE_DATA) && buf_size > 0) {
					std::vector<uint8_t> buf(buf_size);
					PDH_FMT_COUNTERVALUE_ITEM_W *items = reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W *>(buf.data());
					if (get_array_fn(static_cast<PDH_HCOUNTER>(pdh_gpu_counter), PDH_FMT_DOUBLE, &buf_size, &item_count, items) == ERROR_SUCCESS) {
						double sum_3d = 0.0, sum_compute = 0.0, sum_any = 0.0;
						double proc_3d = 0.0, proc_compute = 0.0, proc_any = 0.0;
						for (DWORD i = 0; i < item_count; ++i) {
							if (items[i].FmtValue.CStatus != ERROR_SUCCESS && items[i].FmtValue.CStatus != PDH_CSTATUS_NEW_DATA) {
								continue;
							}
							String inst = items[i].szName ? String::utf16(reinterpret_cast<const char16_t *>(items[i].szName)).to_lower() : String();
							if (!dxgi_luid_token.is_empty() && !inst.contains(dxgi_luid_token)) {
								continue;
							}
							const bool is_self = inst.contains(pid_token);
							double val = std::max(0.0, items[i].FmtValue.doubleValue);
							if (inst.contains("engtype_3d")) {
								sum_3d += val;
								if (is_self) proc_3d += val;
							} else if (inst.contains("engtype_compute")) {
								sum_compute += val;
								if (is_self) proc_compute += val;
							} else if (!inst.contains("engtype_copy") && !inst.contains("engtype_video")) {
								sum_any += val;
								if (is_self) proc_any += val;
							}
						}
						gpu_percent = std::clamp(std::max(sum_3d, std::max(sum_compute, sum_any)), 0.0, 100.0);
						process_gpu_percent = std::clamp(std::max(proc_3d, std::max(proc_compute, proc_any)), 0.0, gpu_percent);
					}
				}
			}

			auto read_pdh_mem_mb = [&](void *p_counter, bool p_filter_pid) -> double {
				if (!p_counter) {
					return 0.0;
				}
				DWORD buf_size = 0;
				DWORD item_count = 0;
				PDH_STATUS st = get_array_fn(static_cast<PDH_HCOUNTER>(p_counter), PDH_FMT_LARGE, &buf_size, &item_count, nullptr);
				if (st != static_cast<PDH_STATUS>(PDH_MORE_DATA) || buf_size == 0) {
					return 0.0;
				}
				std::vector<uint8_t> buf(buf_size);
				PDH_FMT_COUNTERVALUE_ITEM_W *items = reinterpret_cast<PDH_FMT_COUNTERVALUE_ITEM_W *>(buf.data());
				if (get_array_fn(static_cast<PDH_HCOUNTER>(p_counter), PDH_FMT_LARGE, &buf_size, &item_count, items) != ERROR_SUCCESS) {
					return 0.0;
				}
				double total_bytes = 0.0;
				for (DWORD i = 0; i < item_count; ++i) {
					if (items[i].FmtValue.CStatus != ERROR_SUCCESS && items[i].FmtValue.CStatus != PDH_CSTATUS_NEW_DATA) {
						continue;
					}
					String inst = items[i].szName ? String::utf16(reinterpret_cast<const char16_t *>(items[i].szName)).to_lower() : String();
					if (!dxgi_luid_token.is_empty() && !inst.contains(dxgi_luid_token)) {
						continue;
					}
					if (p_filter_pid && !inst.contains(pid_token)) {
						continue;
					}
					if (items[i].FmtValue.largeValue > 0) {
						total_bytes += static_cast<double>(items[i].FmtValue.largeValue);
					}
				}
				return total_bytes / (1024.0 * 1024.0);
			};

			pdh_sys_vram_mb = read_pdh_mem_mb(pdh_vram_adapter_counter, false);
			pdh_proc_vram_mb = read_pdh_mem_mb(pdh_vram_process_counter, true);
		}
	}

	if (process_gpu_percent <= 0.01 && gpu_frame_ms > 0.0 && fps > 0.0) {
		const double frame_budget_ms = 1000.0 / fps;
		process_gpu_percent = std::clamp((gpu_frame_ms / frame_budget_ms) * 100.0, 0.0, 100.0);
		gpu_percent = std::max(gpu_percent, process_gpu_percent);
	}

	process_vram_mb = pdh_proc_vram_mb > 0.0 ? pdh_proc_vram_mb : (dxgi_vram_used_mb > 0.0 ? dxgi_vram_used_mb : rd_vram_used_mb);
	vram_used_mb = std::max(pdh_sys_vram_mb, std::max(process_vram_mb, dxgi_vram_used_mb));
	if (vram_total_mb > 1.0) {
		vram_used_mb = std::min(vram_used_mb, vram_total_mb);
		process_vram_mb = std::min(process_vram_mb, vram_used_mb);
	}
#endif
}

void AstraSystemMonitor::sample(bool p_force) {
	uint64_t now = OS::get_singleton() ? OS::get_singleton()->get_ticks_usec() : 0;
	if (!p_force && last_sample_usec != 0 && now >= last_sample_usec && (now - last_sample_usec) < min_interval_usec) {
		return;
	}
	last_sample_usec = now;

	_sample_engine_metrics();
	_ensure_platform_init();
	_sample_platform_metrics(now);
}

Dictionary AstraSystemMonitor::get_snapshot() {
	sample(false);
	Dictionary d;
	d["fps"] = fps;
	d["cpu_percent"] = cpu_percent;
	d["process_cpu_percent"] = process_cpu_percent;
	d["gpu_percent"] = gpu_percent;
	d["process_gpu_percent"] = process_gpu_percent;
	d["ram_used_mb"] = ram_used_mb;
	d["ram_total_mb"] = ram_total_mb;
	d["process_ram_mb"] = process_ram_mb;
	d["vram_used_mb"] = vram_used_mb;
	d["process_vram_mb"] = process_vram_mb;
	d["vram_budget_mb"] = vram_budget_mb;
	d["vram_total_mb"] = vram_total_mb;
	d["rd_vram_used_mb"] = rd_vram_used_mb;
	d["rd_texture_mem_mb"] = rd_texture_mem_mb;
	d["rd_buffer_mem_mb"] = rd_buffer_mem_mb;
	d["cpu_frame_ms"] = cpu_frame_ms;
	d["gpu_frame_ms"] = gpu_frame_ms;
	d["draw_calls"] = draw_calls;
	d["primitives"] = primitives;
	d["cpu_cores"] = cpu_cores;
	d["cpu_name"] = cpu_name;
	d["gpu_name"] = gpu_name;
	d["gpu_vendor"] = gpu_vendor;
	return d;
}
